#pragma once
#include <windows.h>
#include <shlobj.h>
#include <bcrypt.h>
#include <intrin.h>
#include <cstdint>
#include <string>
#include <vector>
#include <cstring>
#include "sensors.h"
#include "zen_clocks.h"
#include "spd_temperature.h"

#pragma comment(lib, "uuid.lib")

namespace fl {
namespace pawn_detail {
inline std::wstring libraryPath() {
    PWSTR root = nullptr;
    // FrameLite is x64. Resolve the installed system folder, never PATH or
    // an application-supplied override, even when Program Files was relocated.
    if (FAILED(SHGetKnownFolderPath(FOLDERID_ProgramFiles, 0, nullptr, &root))) return {};
    std::wstring path(root);
    CoTaskMemFree(root);
    return path.empty() ? path : path + L"\\PawnIO\\PawnIOLib.dll";
}

// Full hardware polls already follow the selected interval. Debounce extra
// mask changes from the editor. Leave room for scheduler and tick jitter so a
// 250/500/1000 ms poll does not routinely reuse the previous interval.
inline bool tableDue(uint64_t now, uint64_t lastStart, unsigned period) {
    const auto gate = std::clamp(period, 250u, 1000u);
    return !lastStart || now - lastStart >= gate - 32u;
}
} // namespace pawn_detail

// Fixed sensors on AMD Granite Ridge. The device must
// already be available. No driver installation or service configuration.
class ZenTemperature {
    enum class Module {Cpu,Memory,PowerTable};
    Module module_=Module::Cpu;
    bool validated_=false;
    unsigned tableVersion_=0;
    friend class PawnSensors;
    explicit ZenTemperature(Module m):module_(m){}
    using Open=HRESULT (WINAPI*)(PHANDLE);
    using Load=HRESULT (WINAPI*)(HANDLE,const UCHAR*,SIZE_T);
    using Read=HRESULT (WINAPI*)(HANDLE,PCSTR,const ULONG64*,SIZE_T,PULONG64,SIZE_T,PSIZE_T);
    using Close=HRESULT (WINAPI*)(HANDLE);
    HMODULE library_=nullptr;
    HANDLE device_=nullptr, bus_=nullptr;
    Close close_=nullptr;
    Read read_=nullptr;
    ULONGLONG retry_=0;
    const char* stage_="idle";
    HRESULT last_=S_OK;

    static bool compatible(){
        int info[4]{};
        __cpuid(info,0);
        if(info[1]!=0x68747541 || info[3]!=0x69746e65 || info[2]!=0x444d4163)return false;
        __cpuid(info,1);
        unsigned family=((info[0]>>8)&15)+((info[0]>>20)&255);
        unsigned model=((info[0]>>4)&15)|((info[0]>>12)&240);
        return family==0x1A && model==0x44;
    }

    static bool verify(HANDLE file, const char* digest,std::vector<BYTE>& bytes){
        LARGE_INTEGER size{};
        if(file==INVALID_HANDLE_VALUE || !GetFileSizeEx(file,&size)||size.QuadPart<=0||size.QuadPart>1048576)return false;
        bytes.resize(static_cast<size_t>(size.QuadPart));
        DWORD n=0;
        if(!ReadFile(file,bytes.data(),DWORD(bytes.size()),&n,nullptr)||n!=bytes.size())return false;
        BCRYPT_ALG_HANDLE provider=nullptr;
        if(BCryptOpenAlgorithmProvider(&provider,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0)return false;
        BYTE hash[32]{};
        NTSTATUS rc=BCryptHash(provider,nullptr,0,bytes.data(),n,hash,sizeof(hash));
        BCryptCloseAlgorithmProvider(provider,0);
        if(rc<0)return false;
        const char* hex="0123456789ABCDEF";
        for(unsigned i=0;i<32;i++)
            if(digest[i*2]!=hex[hash[i]>>4]||digest[i*2+1]!=hex[hash[i]&15])return false;
        return true;
    }
    bool init(){
        stage_="cpu";
        if(!compatible())return false;
        stage_="module_file";
        wchar_t path[32768]{};
        DWORD n=GetModuleFileNameW(nullptr,path,_countof(path));
        if(!n||n>=_countof(path))return false;
        std::wstring module(path,n);
        module.resize(module.find_last_of(L'\\')+1);
        module+=L"vendor\\PawnIO\\";
        const char* sha;
        switch(module_){
        case Module::Memory: module+=L"SmbusPIIX4.bin";
            sha="91F9B4B1C39E3D399CE48477A89D8F6BD3E58A2241064A4DAEC3A1513DFF56E5";break;
        case Module::PowerTable: module+=L"RyzenSMU.bin";
            sha="301D9CA397108E09F31BFBD5AC4C9BB4F352A5DE68532C32DB3BA7DDCDE93450";break;
        default: module+=L"AMDFamily17.bin";
            sha="DAE74615761B78BDF064DFB3E136252DDCC6FC727D88F14738D0E5800D427A91";break;
        }
        std::vector<BYTE> blob,libraryFile;
        auto f=CreateFileW(module.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
        if(f==INVALID_HANDLE_VALUE)return false;
        bool ok=verify(f,sha,blob);
        CloseHandle(f);
        if(!ok)return false;
        // Only load the checked, installed x64 library. Never search the working directory.
        stage_="library";
        const auto lib=pawn_detail::libraryPath();
        if(lib.empty())return false;
        f=CreateFileW(lib.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
        if(f==INVALID_HANDLE_VALUE)return false;
        if(verify(f,"D71F62627D66983BB9F5B1C269F27BCD8C1B8A46E794377A6330F84C198F4443",libraryFile))
            library_=LoadLibraryExW(lib.c_str(),nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        CloseHandle(f);
        if(!library_)return false;
        auto open=reinterpret_cast<Open>(GetProcAddress(library_,"pawnio_open"));
        auto load=reinterpret_cast<Load>(GetProcAddress(library_,"pawnio_load"));
        read_=reinterpret_cast<Read>(GetProcAddress(library_,"pawnio_execute"));
        close_=reinterpret_cast<Close>(GetProcAddress(library_,"pawnio_close"));
        if(!open||!load||!read_||!close_)return false;
        HANDLE handle=nullptr;
        stage_="device_permission";
        last_=open(&handle);
        if(FAILED(last_)||!handle||handle==INVALID_HANDLE_VALUE)return false;
        device_=handle;
        stage_="signed_module";
        last_=load(device_,blob.data(),blob.size());
        if(FAILED(last_))return false;
        // The module's documented bus mutex coordinates readers in other programs.
        stage_="bus_mutex";
        bus_=CreateMutexExW(nullptr,module_==Module::Memory?L"Global\\Access_SMBUS.HTP.Method":L"Global\\Access_PCI",0,SYNCHRONIZE|MUTEX_MODIFY_STATE);
        if(!bus_)last_=HRESULT_FROM_WIN32(GetLastError());
        return bus_!=nullptr;
    }
public:
    ZenTemperature()=default;
    ZenTemperature(const ZenTemperature&)=delete;
    ZenTemperature& operator=(const ZenTemperature&)=delete;
    ~ZenTemperature(){close();}
    const char* stage()const{return stage_;}
    HRESULT status()const{return last_;}
    void close(){
        validated_=false;
        if(bus_)CloseHandle(bus_);
        if(device_&&close_)close_(device_);
        if(library_)FreeLibrary(library_);
        bus_=device_=nullptr;library_=nullptr;read_=nullptr;close_=nullptr;
    }
    static bool decode(uint64_t raw,double& degrees){
        if(!raw||raw>=0xffffffffu)return false;
        const bool offset=(raw&0x80000)!=0||(raw&0x30000)==0x30000;
        const double t=double(raw>>21)*0.125-(offset?49.0:0.0);
        if(!(t>0 && t<130))return false;
        degrees=t;
        return true;
    }
    static bool decodeCcd(uint64_t raw,double& degrees){
        if(raw>=0xffffffff || !(raw&0x800u))return false;
        double t=double(raw&0x7ff)*0.125-49.0;
        if(t<=0||t>=130)return false;
        degrees=t;return true;
    }
private:
    bool ensure(){
        if(device_)return true;
        auto now=GetTickCount64();
        if(now<retry_)return false;
        if(init())return true;
        close();retry_=now+60000;return false;
    }
    struct Lock {
        HANDLE owned=nullptr;
        Lock()=default;
        Lock(const Lock&)=delete;
        Lock& operator=(const Lock&)=delete;
        bool acquire(HANDLE h){
            if(owned)return h==owned;
            DWORD rc=WaitForSingleObject(h,8);
            if(rc==WAIT_ABANDONED)ReleaseMutex(h);
            if(rc==WAIT_OBJECT_0)owned=h;
            return owned!=nullptr;
        }
        ~Lock(){if(owned)ReleaseMutex(owned);}
    };
    bool temperature(SensorId which,double& degrees){
        if(module_!=Module::Cpu || !ensure())return false;
        Lock bus;
        if(!bus.acquire(bus_))return false;
        ULONG64 input;
        switch(which){
            case CpuTemp:input=0x59800;break;
            case Ccd1:input=0x59b08;break;
            case Ccd2:input=0x59b0c;break;
            default:return false;
        }
        ULONG64 raw=0;SIZE_T count=0;
        stage_="temperature";
        last_=read_(device_,"ioctl_read_smn",&input,1,&raw,1,&count);
        if(FAILED(last_)||count!=1)return false;
        return which==CpuTemp?decode(raw,degrees):decodeCcd(raw,degrees);
    }
    bool clockCounter(bool effective,uint64_t& value){
        if(module_!=Module::Cpu||!device_)return false;
        const ULONG64 field=effective?0xC00000E8ull:0xC0010293ull;
        SIZE_T count=0;
        last_=read_(device_,"ioctl_read_msr",&field,1,&value,1,&count);
        return SUCCEEDED(last_)&&count==1;
    }
    // The module performs normal SMBus read transactions. No quick writes,
    // SPD data/page writes, sensor enable, clock programming or port changes.
    bool spdRead(Lock& guard,unsigned addr,unsigned reg,bool word,uint16_t& result){
        if(module_!=Module::Memory||addr<0x50||addr>0x57||
            (word?reg!=0x31:(reg!=0&&reg!=1&&reg!=5&&reg!=0x1a)))return false;
        if(!ensure()||!guard.acquire(bus_))return false;
        SIZE_T count=0;
        if(!validated_){
            ULONG64 identity[3]{};
            last_=read_(device_,"ioctl_identity",nullptr,0,identity,3,&count);
            if(FAILED(last_)||count!=3||uint32_t(identity[2])!=0x790b1022||!identity[1])return false;
            validated_=true;
        }
        const ULONG64 request[4]={addr,1,reg,word?3ull:2ull};
        ULONG64 reply=0;
        last_=read_(device_,"ioctl_smbus_xfer",request,4,&reply,1,&count);
        if(FAILED(last_)||count!=1||reply>(word?0xffffu:0xffu))return false;
        result=uint16_t(reply);
        return true;
    }
    // Ask firmware for the typed PM telemetry snapshot only. Never accept a
    // caller-provided table address, mailbox command or arbitrary offset.
    bool powerTable(double& soc,double& memory,double& vcore){
        if(module_!=Module::PowerTable||!ensure())return false;
        Lock bus;
        if(!bus.acquire(bus_))return false;
        SIZE_T count=0;
        if(!validated_){
            ULONG64 info[2]{};
            last_=read_(device_,"ioctl_resolve_pm_table",nullptr,0,info,2,&count);
            if(FAILED(last_)||count!=2||!info[1])return false;
            tableVersion_=unsigned(info[0]);validated_=true;
        }
        if(tableVersion_!=0x00621202&&tableVersion_!=0x00620205)return false;
        last_=read_(device_,"ioctl_update_pm_table",nullptr,0,nullptr,0,&count);
        if(FAILED(last_))return false;
        // No PM table scan: the last field used on this board is CPU PPT at
        // index 277. Firmware revisions use different slots for PPT and VDD.
        ULONG64 words[139]{};
        last_=read_(device_,"ioctl_read_pm_table",nullptr,0,words,_countof(words),&count);
        if(FAILED(last_)||count!=_countof(words))return false;
        float metric[278]{};
        static_assert(sizeof(words)==sizeof(metric));
        std::memcpy(metric,words,sizeof(words));
        return decodeTable(tableVersion_,metric,soc,memory,vcore);
    }
public:
    // Granite Ridge desktop 0x00620205 is distinct from 0x00621202.
    // Source: LibreHardwareMonitor PR 2653, Ryzen 9 9950X3D comparison.
    // 275 is the VDDCR VDD rail for this revision only, never a per-core VID.
    static bool decodeTable(unsigned version,const float (&v)[278],
                            double& soc,double& memory,double& vcore){
        soc=memory=vcore=0;
        if(version!=0x00620205&&version!=0x00621202)return false;
        const bool desktop=version==0x00620205;
        const float ppt=v[desktop?277:1];
        if(!(v[11]>0&&v[11]<130&&ppt>0&&ppt<1000))return false;
        if(desktop&&!(v[10]>=50&&v[10]<=125&&v[2]>0&&v[2]<1500))return false;
        if(v[54]>0.2f&&v[54]<2.0f)soc=v[54];
        if(v[79]>=400&&v[79]<8000)memory=v[79];
        if(desktop&&v[275]>0.2f&&v[275]<1.9f)vcore=v[275];
        return soc>0||memory>0||vcore>0;
    }
    bool sample(double& degrees){return temperature(CpuTemp,degrees);}
};

class PawnSensors {
    using Z=ZenTemperature;
    Z cpu_,ram_{Z::Module::Memory},smu_{Z::Module::PowerTable};
    ZenClocks clocks_;
    SpdTemperature dimms_;
    uint64_t tableStart_=0,retryTable_=0;
    double soc_=0,mem_=0,vcore_=0;
public:
    void resetClocks(){clocks_.clear();}
    void cpu(Samples& out,Mask mask){
        if(!(mask&(zenTemperatureBits|coreBits))){
            clocks_.clear();cpu_.close();return;
        }
        if(!cpu_.ensure()){
            out.temperatureDenied=cpu_.status()==E_ACCESSDENIED;
            return;
        }
        for(auto id:{CpuTemp,Ccd1,Ccd2}){
            double t=0;
            if((mask&bit(id))&&cpu_.temperature(id,t))out.data[id]={t,Origin::Pawn};
        }
        auto c=clocks_.sample((mask&(bit(CpuFreq)|bit(CpuPeak)|coreClocks))!=0,
                             (mask&(bit(CpuEff)|effectiveClocks))!=0,
                             [&](uint64_t& v){return cpu_.clockCounter(false,v);},
                             [&](uint64_t& v){return cpu_.clockCounter(true,v);});
        auto put=[&](SensorId id,double value,bool effective=false){
            if((mask&bit(id))&&(value>0||(effective&&value==0)))out.data[id]={value,Origin::Pawn};
        };
        put(CpuFreq,c.averageMHz);put(CpuPeak,c.peakMHz);put(CpuEff,c.effectiveMHz,true);
        for(unsigned i=0;i<16;++i){
            put(SensorId(CoreFirst+i),c.coreMHz[i]);
            put(SensorId(EffectiveFirst+i),c.effectiveCoreMHz[i],true);
        }
    }
    void memory(Samples& out,Mask mask){
        if(!(mask&dimmBits)){ram_.close();dimms_.clear();return;}
        Z::Lock lock;
        dimms_.sample(out,mask,[&](unsigned address,unsigned reg,bool word,uint16_t& reply){
            return ram_.spdRead(lock,address,reg,word,reply);
        });
        if(ram_.status()==E_ACCESSDENIED)out.temperatureDenied=true;
        out.busStatus=ram_.status();
    }
    void table(Samples& out,Mask mask,unsigned intervalMs=1000){
        if(!(mask&(bit(CpuVolts)|bit(SocVolts)|bit(RamFreq)))){
            smu_.close();tableStart_=retryTable_=0;soc_=mem_=vcore_=0;return;
        }
        auto now=GetTickCount64();
        if(now>=retryTable_&&pawn_detail::tableDue(now,tableStart_,intervalMs)){
            tableStart_=now;
            soc_=mem_=vcore_=0;
            bool good=smu_.powerTable(soc_,mem_,vcore_);
            retryTable_=good?0:GetTickCount64()+60000;
        }
        if(smu_.status()==E_ACCESSDENIED)out.temperatureDenied=true;
        out.pmVersion=smu_.tableVersion_;
        out.tableStatus=smu_.status();
        if(vcore_>0&&(mask&bit(CpuVolts))&&!out.data[CpuVolts].valid())out.data[CpuVolts]={vcore_,Origin::Pawn};
        if(soc_>0&&(mask&bit(SocVolts))&&!out.data[SocVolts].valid())out.data[SocVolts]={soc_,Origin::Pawn};
        if(mem_>0&&(mask&bit(RamFreq))&&!out.data[RamFreq].valid())out.data[RamFreq]={mem_,Origin::Pawn};
    }
    unsigned tableVersion()const{return smu_.tableVersion_;}
};
} // namespace fl
