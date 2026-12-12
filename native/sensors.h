#pragma once
#include "refresh.h"
#include "hud_style.h"
#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace fl {
enum SensorId {
    CpuLoad, CpuFreq, CpuVolts, CpuWatts, CpuTemp, CpuEff, SocVolts, CpuPeak,
    Ccd1, Ccd2, CoreFirst, CoreLast=CoreFirst+15, EffectiveFirst, EffectiveLast=EffectiveFirst+15,
    RamUsed, RamLoad, RamFree, RamHot, Dimm1, Dimm2, Dimm3, Dimm4, RamFreq,
    GpuLoad, GpuTemp, GpuWatts, VramUsed, GpuFreq, GpuVolts, VramFreq, FanSpeed, VramTemp,
    SensorCount
};
enum class Origin { None, Windows, NVML, AB, HWiNFO, WindowsEstimate, Energy, Pawn, NvApi };
enum FrameId { FpsNow, Fps1, Fps01, FpsAverage, FrameMs, LongestMs, FrameCount };
struct FrameDef {
    const char* key;
    const wchar_t *title, *label;
};
constexpr FrameDef frameDefs[]={
    {"fps",L"实时 FPS",L"FPS"},
    {"low1",L"1% Low",L"1% LOW"},
    {"low01",L"0.1% Low",L"0.1% LOW"},
    {"avg",L"记录平均 FPS",L"记录平均 FPS"},
    {"ms",L"近期平均帧时间",L"帧时间 (ms)"},
    {"worst",L"窗口最长帧",L"最长帧 (ms)"}
};
static_assert(_countof(frameDefs)==FrameCount);
struct SensorDef {
    const char* key;
    const wchar_t *name, *shortName, *format, *unavailable;
};
constexpr SensorDef definitions[] = {
    {"cpu.usage", L"CPU 占用", L"CPU", L"%.1f%%", L"Windows"},
    {"cpu.clock", L"CPU 频率", L"CPU 频率", L"%.0f MHz", L"需 AB / HWiNFO"},
    {"cpu.voltage", L"CPU 核心电压", L"CPU 电压", L"%.3f V", L"需 HWiNFO"},
    {"cpu.power", L"CPU 封装功耗", L"CPU 功耗", L"%.1f W", L"等待能源计量"},
    {"cpu.temp", L"CPU 温度", L"CPU 温度", L"%.1f °C", L"需 AB / HWiNFO"},
    {"cpu.effective", L"CPU 平均有效频率", L"有效频率", L"%.0f MHz", L"需 HWiNFO"},
    {"cpu.soc", L"CPU SoC 电压", L"SoC 电压", L"%.3f V", L"需 HWiNFO"},
    {"cpu.peak", L"最高核心频率", L"最高频率", L"%.0f MHz", L"需 AB / HWiNFO"},
    {"cpu.ccd1", L"CCD1 温度", L"CCD1 温度", L"%.1f °C", L"需 PawnIO"},
    {"cpu.ccd2", L"CCD2 温度", L"CCD2 温度", L"%.1f °C", L"需 PawnIO"},
    {"core1.clock", L"核心 1 频率", L"核1 频率", L"%.0f MHz", L"需 PawnIO"},
    {"core2.clock", L"核心 2 频率", L"核2 频率", L"%.0f MHz", L"需 PawnIO"},
    {"core3.clock", L"核心 3 频率", L"核3 频率", L"%.0f MHz", L"需 PawnIO"},
    {"core4.clock", L"核心 4 频率", L"核4 频率", L"%.0f MHz", L"需 PawnIO"},
    {"core5.clock", L"核心 5 频率", L"核5 频率", L"%.0f MHz", L"需 PawnIO"},
    {"core6.clock", L"核心 6 频率", L"核6 频率", L"%.0f MHz", L"需 PawnIO"},
    {"core7.clock", L"核心 7 频率", L"核7 频率", L"%.0f MHz", L"需 PawnIO"},
    {"core8.clock", L"核心 8 频率", L"核8 频率", L"%.0f MHz", L"需 PawnIO"},
    {"core9.clock", L"核心 9 频率", L"核9 频率", L"%.0f MHz", L"需 PawnIO"},
    {"core10.clock", L"核心 10 频率", L"核10 频率", L"%.0f MHz", L"需 PawnIO"},
    {"core11.clock", L"核心 11 频率", L"核11 频率", L"%.0f MHz", L"需 PawnIO"},
    {"core12.clock", L"核心 12 频率", L"核12 频率", L"%.0f MHz", L"需 PawnIO"},
    {"core13.clock", L"核心 13 频率", L"核13 频率", L"%.0f MHz", L"需 PawnIO"},
    {"core14.clock", L"核心 14 频率", L"核14 频率", L"%.0f MHz", L"需 PawnIO"},
    {"core15.clock", L"核心 15 频率", L"核15 频率", L"%.0f MHz", L"需 PawnIO"},
    {"core16.clock", L"核心 16 频率", L"核16 频率", L"%.0f MHz", L"需 PawnIO"},
    {"core1.eff", L"核心 1 有效频率", L"核1 有效", L"%.0f MHz", L"需 PawnIO"},
    {"core2.eff", L"核心 2 有效频率", L"核2 有效", L"%.0f MHz", L"需 PawnIO"},
    {"core3.eff", L"核心 3 有效频率", L"核3 有效", L"%.0f MHz", L"需 PawnIO"},
    {"core4.eff", L"核心 4 有效频率", L"核4 有效", L"%.0f MHz", L"需 PawnIO"},
    {"core5.eff", L"核心 5 有效频率", L"核5 有效", L"%.0f MHz", L"需 PawnIO"},
    {"core6.eff", L"核心 6 有效频率", L"核6 有效", L"%.0f MHz", L"需 PawnIO"},
    {"core7.eff", L"核心 7 有效频率", L"核7 有效", L"%.0f MHz", L"需 PawnIO"},
    {"core8.eff", L"核心 8 有效频率", L"核8 有效", L"%.0f MHz", L"需 PawnIO"},
    {"core9.eff", L"核心 9 有效频率", L"核9 有效", L"%.0f MHz", L"需 PawnIO"},
    {"core10.eff", L"核心 10 有效频率", L"核10 有效", L"%.0f MHz", L"需 PawnIO"},
    {"core11.eff", L"核心 11 有效频率", L"核11 有效", L"%.0f MHz", L"需 PawnIO"},
    {"core12.eff", L"核心 12 有效频率", L"核12 有效", L"%.0f MHz", L"需 PawnIO"},
    {"core13.eff", L"核心 13 有效频率", L"核13 有效", L"%.0f MHz", L"需 PawnIO"},
    {"core14.eff", L"核心 14 有效频率", L"核14 有效", L"%.0f MHz", L"需 PawnIO"},
    {"core15.eff", L"核心 15 有效频率", L"核15 有效", L"%.0f MHz", L"需 PawnIO"},
    {"core16.eff", L"核心 16 有效频率", L"核16 有效", L"%.0f MHz", L"需 PawnIO"},
    {"ram.used", L"已用物理内存", L"已用内存", L"%.1f GiB", L"Windows"},
    {"ram.usage", L"物理内存占用", L"内存占用", L"%.1f%%", L"Windows"},
    {"ram.free", L"可用物理内存", L"可用内存", L"%.1f GiB", L"Windows"},
    {"ram.hottest", L"内存最高温度", L"内存最高", L"%.1f °C", L"需 HWiNFO"},
    {"ram.dimm1", L"内存条 1 温度", L"DIMM 1", L"%.1f °C", L"需 HWiNFO"},
    {"ram.dimm2", L"内存条 2 温度", L"DIMM 2", L"%.1f °C", L"需 HWiNFO"},
    {"ram.dimm3", L"内存条 3 温度", L"DIMM 3", L"%.1f °C", L"需 HWiNFO"},
    {"ram.dimm4", L"内存条 4 温度", L"DIMM 4", L"%.1f °C", L"需 HWiNFO"},
    {"ram.clock", L"内存时钟", L"内存时钟", L"%.0f MHz", L"需 HWiNFO"},
    {"gpu.usage", L"GPU 占用", L"GPU", L"%.0f%%", L"需 NVIDIA"},
    {"gpu.temp", L"GPU 温度", L"GPU 温度", L"%.0f °C", L"需 NVIDIA"},
    {"gpu.power", L"GPU 功耗", L"GPU 功耗", L"%.1f W", L"需 NVIDIA"},
    {"gpu.memory", L"已用显存", L"显存", L"%.1f GiB", L"需 NVIDIA"},
    {"gpu.clock", L"GPU 核心频率", L"GPU 频率", L"%.0f MHz", L"需 NVIDIA"},
    {"gpu.voltage", L"GPU 核心电压", L"GPU 电压", L"%.3f V", L"暂无读数"},
    {"gpu.memclock", L"显存时钟", L"显存时钟", L"%.0f MHz", L"需 NVIDIA"},
    {"gpu.fan", L"GPU 风扇转速", L"GPU 风扇", L"%.0f%%", L"需 NVIDIA"},
    {"gpu.memtemp", L"显存温度", L"显存温度", L"%.1f °C", L"暂无读数"}
};
static_assert(SensorCount == _countof(definitions) && SensorCount < 64);
using Mask = uint64_t;
constexpr Mask bit(SensorId id){ return Mask{1}<<static_cast<unsigned>(id); }
constexpr Mask allSensors=(Mask{1}<<SensorCount)-1;
constexpr Mask coreClocks=bit(EffectiveFirst)-bit(CoreFirst);
constexpr Mask effectiveClocks=bit(RamUsed)-bit(EffectiveFirst);
constexpr Mask dimmBits=bit(RamHot)|bit(Dimm1)|bit(Dimm2)|bit(Dimm3)|bit(Dimm4);
constexpr Mask zenTemperatureBits=bit(CpuTemp)|bit(Ccd1)|bit(Ccd2);
constexpr Mask coreBits=coreClocks|effectiveClocks|bit(CpuPeak)|bit(CpuEff)|bit(CpuFreq);
struct SensorValue {
    double value=0;
    Origin source=Origin::None;
    bool valid() const { return source!=Origin::None; }
    std::wstring display(SensorId id) const {
        if(!valid()) return L"—";
        wchar_t s[64]{};
        swprintf_s(s,definitions[id].format,value);
        return source==Origin::WindowsEstimate ? std::wstring(L"≈ ")+s : std::wstring(s);
    }
};
struct Samples {
    std::array<SensorValue,SensorCount> data{};
    bool hwinfo=false,ab=false,temperatureDenied=false;
    unsigned pmVersion=0;
    HRESULT busStatus=S_OK,tableStatus=S_OK;
    bool any() const {for(const auto& a:data) if(a.valid())return true;return false;}
    const wchar_t* provider(SensorId id) const {
        switch(data[id].source){
            case Origin::Windows:return L"Windows";
            case Origin::WindowsEstimate:return L"Windows 估算";
            case Origin::Energy:return L"Windows 能耗";
            case Origin::Pawn:return L"PawnIO";
            case Origin::NvApi:return L"NVAPI";
            case Origin::AB:return L"Afterburner";
            case Origin::NVML:return L"NVIDIA";
            case Origin::HWiNFO:return L"HWiNFO";
            default:
                if(temperatureDenied&&((coreBits|zenTemperatureBits|dimmBits|bit(CpuVolts)|bit(SocVolts)|bit(RamFreq))&bit(id)))return L"需管理员权限";
                if(id>=Dimm1&&id<=Dimm4&&data[Dimm1].valid())return L"未检测到";
                if(hwinfo && std::wstring_view(definitions[id].unavailable).find(L"HWiNFO")!=std::wstring_view::npos)
                    return L"未提供读数";
                return definitions[id].unavailable;
        }
    }
};

// Keep sensor keys in the INI independent of the presentation. Each device
// starts on a fresh row; its first occurrence determines the order of groups.
inline constexpr int deviceOf(SensorId id){return id>=GpuLoad?2:id>=RamUsed?1:0;}
inline const wchar_t* deviceLabel(SensorId id){
    constexpr const wchar_t* names[]={L"CPU",L"RAM",L"GPU"};
    return names[deviceOf(id)];
}
struct DeviceRows {
    std::array<SensorId,SensorCount> items{};
    std::array<int,SensorCount> rowOf{};
    std::array<int,SensorCount+1> begin{};
    int rows=0,columns=0,groups=0;

    DeviceRows()=default;
    DeviceRows(const std::vector<SensorId>& order,int limit){
        limit=std::clamp(limit,2,4);
        bool seen[3]{};
        int used=0;
        for(auto head:order){
            const int device=deviceOf(head);
            if(seen[device])continue;
            seen[device]=true;++groups;
            int col=0;
            for(auto id:order){
                if(deviceOf(id)!=device)continue;
                if(!col)begin[rows++]=used;
                items[used]=id;
                rowOf[used++]=rows-1;
                columns=std::max(columns,++col);
                if(col==limit)col=0;
            }
        }
        begin[rows]=used;
    }
    int count()const{return begin[rows];}
    int groupBegin(int i)const{
        while(i>0&&deviceOf(items[i-1])==deviceOf(items[i]))--i;
        return i;
    }
    int groupEnd(int i)const{
        while(i+1<count()&&deviceOf(items[i+1])==deviceOf(items[i]))++i;
        return i+1;
    }
    int find(SensorId id)const{
        auto pos=std::find(items.begin(),items.begin()+count(),id);
        return pos==items.begin()+count()?-1:int(pos-items.begin());
    }
};

// Margins are reserved in logical pixels before drawing. Varying a reading
// never shifts another column or changes the game window's footprint.
struct HudMetrics {
    int pad,device,cell,framePitch,frameStep,rowStep,gap,inset;
};
struct SensorPrefs {
    RefreshPrefs refresh;
    HudStyle style;
    int source=0,period=1,spacing=1;
    const HudMetrics& geometry()const{
        static constexpr HudMetrics layouts[]={
            {4,36,108,94,22,19,5,6},
            {6,40,118,98,24,22,7,8},
            {8,44,132,108,26,25,9,10}
        };
        return layouts[std::clamp(spacing,0,2)];
    }
    bool enabled=false;
    int columns=3;
    std::vector<SensorId> order={GpuLoad,GpuTemp,GpuWatts,VramUsed,CpuLoad,RamUsed};
    std::vector<FrameId> frames={FpsNow,Fps1,Fps01,FpsAverage};
    bool frameVisible(FrameId id) const {return std::find(frames.begin(),frames.end(),id)!=frames.end();}
    Mask mask() const {Mask result=0;for(auto id:order)result|=bit(id);return result;}
    int index(SensorId id) const {
        auto it=std::find(order.begin(),order.end(),id);
        return it==order.end() ? -1 : static_cast<int>(it-order.begin());
    }
    void move(int from,int to){
        if(from<0||to<0||from>=int(order.size())||to>=int(order.size())||from==to)return;
        auto id=order[from];order.erase(order.begin()+from);order.insert(order.begin()+to,id);
    }
    int rows() const {return DeviceRows(order,columns).rows;}
    int frameCols() const {return frames.size()>4?3:int(frames.size());}
    int frameRows()const{return frames.empty()?0:frames.size()>4?2:1;}
    int frameHeight()const{
        auto& g=geometry();
        return frames.empty()?0:2*g.pad+frameRows()*g.frameStep;
    }
    bool hasHardware()const{return enabled&&!order.empty();}
    bool hasOverlay()const{return hasHardware()||!frames.empty();}
    int hudWidth()const{
        if(!hasOverlay())return 0;
        auto& g=geometry();
        int pitch=g.framePitch+((frameVisible(FrameMs)||frameVisible(LongestMs))?12:0);
        int hw=hasHardware()?DeviceRows(order,columns).columns*g.cell+g.device:0;
        return 2*g.pad+std::max(frameCols()*pitch,hw);
    }
    int hudHeight()const{
        if(!hasHardware())return frameHeight();
        auto& g=geometry();
        DeviceRows layout(order,columns);
        return 2*g.pad+frameRows()*g.frameStep+layout.rows*g.rowStep+
               (layout.groups-(frames.empty()?1:0))*g.gap;
    }

    // Store stable keys, not enumeration indexes. Unknown and repeated keys are ignored.
    std::string encode() const {
        std::string out="[Hardware]\r\nEnabled=";
        out+=enabled && !order.empty() ? "1" : "0";
        out+="\r\nColumns="+std::to_string(columns)+"\r\nOrder=";
        for(size_t i=0;i<order.size();++i){if(i)out+=",";out+=definitions[order[i]].key;}
        out+="\r\n\r\n[Frames]\r\nMetrics=";
        for(size_t i=0;i<frames.size();++i){if(i)out+=",";out+=frameDefs[frames[i]].key;}
        return out+"\r\n"+refresh.encode()+"\r\n[Capture]\r\nSource="+std::to_string(source)+
            "\r\nPeriodIndex="+std::to_string(period)+"\r\n"+style.encode()+
            "HudSpacing="+std::to_string(spacing)+"\r\n";
    }
    static SensorPrefs decode(std::string_view text) {
        SensorPrefs p;
        while(!text.empty()){
            size_t lineEnd=text.find('\n');
            auto row=text.substr(0,lineEnd);
            text.remove_prefix(lineEnd==text.npos?text.size():lineEnd+1);
            if(!row.empty()&&row.back()=='\r')row.remove_suffix(1);
            if(p.refresh.decodeLine(row)||p.style.decodeLine(row))continue;
            auto option=[&](std::string_view key,int maximum,int& dest){
                if(row.size()==key.size()+1&&row.substr(0,key.size())==key&&
                   row.back()>='0'&&row.back()<='0'+maximum)dest=row.back()-'0';
            };
            option("HudSpacing=",2,p.spacing);option("PeriodIndex=",2,p.period);option("Source=",2,p.source);
            if(row=="Enabled=1")p.enabled=true;
            if(row=="Enabled=0")p.enabled=false;
            if(row.substr(0,8)=="Metrics="){
                p.frames.clear();row.remove_prefix(8);
                while(!row.empty()){
                    size_t comma=row.find(',');
                    auto name=row.substr(0,comma);
                    row.remove_prefix(comma==row.npos?row.size():comma+1);
                    for(int i=0;i<FrameCount;++i)if(name==frameDefs[i].key&&!p.frameVisible(FrameId(i)))
                        p.frames.push_back(FrameId(i));
                }
                continue;
            }
            if(row.size()==9 && row.substr(0,8)=="Columns=" && row[8]>='2' && row[8]<='4')p.columns=row[8]-'0';
            if(row.substr(0,6)!="Order=")continue;
            p.order.clear();row.remove_prefix(6);
            while(!row.empty()){
                size_t comma=row.find(',');
                auto token=row.substr(0,comma);
                row.remove_prefix(comma==row.npos?row.size():comma+1);
                for(int i=0;i<SensorCount;++i)if(token==definitions[i].key && p.index(SensorId(i))<0)
                    p.order.push_back(SensorId(i));
            }
        }
        if(p.order.empty())p.enabled=false;
        return p;
    }
    static std::wstring file(){
        wchar_t path[32768]{};
        DWORD n=GetModuleFileNameW(nullptr,path,_countof(path));
        if(!n||n>=_countof(path))return {};
        std::wstring s(path,n);
        s.resize(s.find_last_of(L'\\')+1);
        return s+L"FrameLite.ini";
    }
    static SensorPrefs load(const std::wstring& path=file()){
        HANDLE h=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr);
        if(h==INVALID_HANDLE_VALUE)return {};
        char buffer[4096];DWORD n=0;
        bool ok=ReadFile(h,buffer,sizeof(buffer),&n,nullptr)!=FALSE;
        CloseHandle(h);
        return ok && n<sizeof(buffer)?decode({buffer,n}):SensorPrefs{};
    }
    bool save(const std::wstring& path=file()) const {
        if(path.empty())return false;
        std::wstring temporary=path+L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";
        HANDLE h=CreateFileW(temporary.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(h==INVALID_HANDLE_VALUE)return false;
        auto content=encode();DWORD n=0;
        bool ok=WriteFile(h,content.data(),DWORD(content.size()),&n,nullptr)&&n==content.size()&&FlushFileBuffers(h);
        CloseHandle(h);
        if(ok&&MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))return true;
        DeleteFileW(temporary.c_str());
        return false;
    }
};
} // namespace fl
