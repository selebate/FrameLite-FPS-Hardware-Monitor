#pragma once

#include <windows.h>
#include <cstdint>
#include <cstring>
#include <string>
#include "sensors.h"
#include "sensor_sources.h"
#include "cpuclock.h"
#include "energy.h"
#include "gpu_extra.h"
#include "nvidia_live.h"
#include "zen_temperature.h"

namespace fl {
namespace hardware_detail {
// Use WDDM, including render-only adapters on hybrid laptops. If enumeration
// is inconclusive, let the driver decide. All returned handles must be closed.
inline bool nvidiaPossible() noexcept {
    D3DKMT_ADAPTERINFO adapters[32]{};
    D3DKMT_ENUMADAPTERS2 list{};
    list.NumAdapters = _countof(adapters);
    list.pAdapters = adapters;
    bool possible = D3DKMTEnumAdapters2(&list) < 0 || !list.NumAdapters ||
                    list.NumAdapters > _countof(adapters);
    for (const auto& item : adapters) if (item.hAdapter) {
        D3DKMT_QUERY_DEVICE_IDS ids{};
        if (!possible && (gpu_extra::query(item.hAdapter, KMTQAITYPE_PHYSICALADAPTERDEVICEIDS, ids) < 0 ||
            !ids.DeviceIds.VendorID || ids.DeviceIds.VendorID == 0x10de)) possible = true;
        D3DKMT_CLOSEADAPTER close{item.hAdapter};
        D3DKMTCloseAdapter(&close);
    }
    return possible;
}
} // namespace hardware_detail

// Only the sampling thread touches this object. No initialization overhead when
// sensors are disabled. A failed NVML query does not affect Windows counters.
class Hardware {
    using U64 = std::uint64_t;
    struct Utilization { unsigned gpu, memory; };
    struct Memory { U64 total, free, used; };
    using Status = int (*)();
    using Device = int (*)(unsigned, void**);
    using ReadUtil = int (*)(void*, Utilization*);
    using ReadTemperature = int (*)(void*, unsigned, unsigned*);
    using ReadPower = int (*)(void*, unsigned*);
    using ReadMemory = int (*)(void*, Memory*);

    using ReadClock = int (*)(void*, unsigned, unsigned*);
    using ReadFan = int (*)(void*, unsigned*);
    ReadClock clock_ = nullptr;
    ReadFan fan_ = nullptr;
    bool initialized_ = false;
    ULONGLONG retryGpu_ = 0;
    ULONGLONG nextAdapterCheck_ = 0;
    bool nvidiaPossible_ = true;
    Afterburner ab_;
    HwInfo hwi_;
    CpuClock cpuClock_;
    EnergyMeter meter_;
    GpuExtra gpuExtra_;
    PawnSensors pawn_;
    NvidiaLive nvLive_;
    U64 oldIdle_ = 0, oldTotal_ = 0;
    HMODULE nvml_ = nullptr;
    void* device_ = nullptr;
    Status shutdown_ = nullptr;
    ReadUtil utilization_ = nullptr;
    ReadTemperature temperature_ = nullptr;
    ReadPower power_ = nullptr;
    ReadMemory memory_ = nullptr;

    template<class T> T symbol(const char* name) const noexcept {
        return reinterpret_cast<T>(GetProcAddress(nvml_, name));
    }

    void releaseGpu() noexcept {
        if (initialized_) shutdown_();
        if (nvml_) FreeLibrary(nvml_);
        initialized_ = false;
        nvml_ = nullptr;
        device_ = nullptr;
        shutdown_ = nullptr;
        utilization_ = nullptr;
        temperature_ = nullptr;
        power_ = nullptr;
        memory_ = nullptr;
        clock_ = nullptr;
        fan_ = nullptr;
    }

    void startGpu() noexcept {
        wchar_t path[MAX_PATH];
        constexpr wchar_t file[] = L"\\nvml.dll";
        const UINT n = GetSystemDirectoryW(path, MAX_PATH);
        if (!n || n > MAX_PATH - sizeof(file) / sizeof(wchar_t)) return;
        std::memcpy(path + n, file, sizeof(file));
        nvml_ = LoadLibraryExW(path, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!nvml_) {
            if (GetLastError() == ERROR_MOD_NOT_FOUND) retryGpu_ = GetTickCount64() + 300000;
            return;
        }
        const auto init = symbol<Status>("nvmlInit_v2");
        shutdown_ = symbol<Status>("nvmlShutdown");
        const auto lookup = symbol<Device>("nvmlDeviceGetHandleByIndex_v2");
        initialized_ = init && shutdown_ && lookup && init() == 0;
        if (!initialized_ || lookup(0, &device_) != 0 || !device_) {
            releaseGpu();
            return;
        }
        utilization_ = symbol<ReadUtil>("nvmlDeviceGetUtilizationRates");
        temperature_ = symbol<ReadTemperature>("nvmlDeviceGetTemperature");
        power_ = symbol<ReadPower>("nvmlDeviceGetPowerUsage");
        memory_ = symbol<ReadMemory>("nvmlDeviceGetMemoryInfo");
        clock_ = symbol<ReadClock>("nvmlDeviceGetClockInfo");
        fan_ = symbol<ReadFan>("nvmlDeviceGetFanSpeed");
    }

    static U64 ticks(FILETIME time) noexcept {
        return (U64(time.dwHighDateTime) << 32) | time.dwLowDateTime;
    }

    double cpuPercent() noexcept {
        FILETIME idleTime{}, kernelTime{}, userTime{};
        if (!GetSystemTimes(&idleTime, &kernelTime, &userTime)) return -1;
        // Windows includes the idle interval in its kernel counter.
        const U64 total = ticks(kernelTime) + ticks(userTime), idle = ticks(idleTime);
        const U64 elapsed = total - oldTotal_, unused = idle - oldIdle_;
        const bool ok = oldTotal_ && total > oldTotal_ && idle >= oldIdle_ && unused <= elapsed;
        oldTotal_ = total;
        oldIdle_ = idle;
        return ok ? 100.0 * double(elapsed - unused) / double(elapsed) : -1.0;
    }

public:
    Hardware() = default;
    Hardware(const Hardware&) = delete;
    Hardware& operator=(const Hardware&) = delete;
    ~Hardware() { releaseGpu(); }

    // Keep driver sessions alive across brief pauses, but never mix unmonitored
    // time into usage, energy or effective-frequency averages.
    void resetDeltas(Mask removed) {
        if (removed & bit(CpuLoad)) oldTotal_ = oldIdle_ = 0;
        if (removed & bit(CpuWatts)) meter_.resetBaseline();
        if (removed & bit(CpuFreq)) cpuClock_.resetBaseline();
        if (removed & (bit(CpuEff) | effectiveClocks)) pawn_.resetClocks();
    }

    // Return only counters that successfully established a new baseline. A
    // follow-up read uses this path alone, preserving all unrelated readings.
    Mask windowsDeltas(Samples& out, Mask mask) {
        Mask warming = 0;
        if (mask & bit(CpuLoad)) {
            const bool cold = !oldTotal_;
            const double percent = cpuPercent();
            if (percent >= 0) out.data[CpuLoad] = {percent, Origin::Windows};
            if (cold && oldTotal_) warming |= bit(CpuLoad);
        }
        if (mask & bit(CpuWatts)) {
            const bool cold = !meter_.primed();
            const double watts = meter_.sample();
            if (watts >= 0) out.data[CpuWatts] = {watts, Origin::Energy};
            if (cold && meter_.primed()) warming |= bit(CpuWatts);
        }
        if (mask & bit(CpuFreq)) {
            const bool cold = !cpuClock_.primed();
            const double mhz = cpuClock_.sample();
            if (mhz > 0) out.data[CpuFreq] = {mhz, Origin::WindowsEstimate};
            if (cold && cpuClock_.primed()) warming |= bit(CpuFreq);
        }
        return warming;
    }

    Samples sample(Mask mask, unsigned intervalMs=1000, Mask* warm=nullptr) {
        Samples out;
        constexpr Mask gpuBits=bit(GpuLoad)|bit(GpuTemp)|bit(GpuWatts)|bit(VramUsed)|bit(GpuFreq)|bit(VramFreq)|bit(FanSpeed);
        constexpr Mask abBits=bit(CpuFreq)|bit(CpuWatts)|bit(CpuTemp)|bit(CpuPeak)|bit(GpuVolts);
        constexpr Mask extra=bit(CpuVolts)|bit(SocVolts)|bit(CpuEff)|bit(RamFreq)|bit(RamHot)|
            bit(Dimm1)|bit(Dimm2)|bit(Dimm3)|bit(Dimm4)|bit(VramTemp);
        auto wanted=[&](SensorId id){return (mask&bit(id))!=0;};
        if(!wanted(CpuLoad))oldTotal_=oldIdle_=0;
        if(!wanted(CpuWatts))meter_.close();
        Mask warming=windowsDeltas(out,mask&(bit(CpuLoad)|bit(CpuWatts)));
        if(mask & (bit(RamLoad)|bit(RamUsed)|bit(RamFree))){
            MEMORYSTATUSEX ram{}; ram.dwLength=sizeof(ram);
            if(GlobalMemoryStatusEx(&ram)&&ram.ullTotalPhys&&ram.ullAvailPhys<=ram.ullTotalPhys){
                double used=double(ram.ullTotalPhys-ram.ullAvailPhys);
                if(wanted(RamUsed))out.data[RamUsed]={used/1073741824.0,Origin::Windows};
                if(wanted(RamLoad))out.data[RamLoad]={100.0*used/double(ram.ullTotalPhys),Origin::Windows};
                if(wanted(RamFree))out.data[RamFree]={double(ram.ullAvailPhys)/1073741824.0,Origin::Windows};
            }
        }
        // Native providers first. No other monitor is required for these.
        if((mask&(gpuBits|bit(GpuVolts)|bit(VramTemp)))&&GetTickCount64()>=nextAdapterCheck_){
            nvidiaPossible_=hardware_detail::nvidiaPossible();
            // Cache a negative result, with an occasional check for hotplug.
            nextAdapterCheck_=nvidiaPossible_?UINT64_MAX:GetTickCount64()+300000;
        }
        if(nvidiaPossible_)nvLive_.sample(out,mask);
        pawn_.cpu(out,mask);
        pawn_.table(out,mask,intervalMs);
        Mask fromAb=mask&abBits;
        for(int i=0;i<SensorCount;++i)if(out.data[i].valid())fromAb&=~bit(SensorId(i));
        if(fromAb)applyAfterburner(out,fromAb,ab_.sample());
        Mask missing=mask&(abBits|extra);
        for(int i=0;i<SensorCount;++i)if(out.data[i].valid())missing&=~bit(SensorId(i));
        if(missing)applyHwInfo(out,missing,hwi_.sample());
        // Prefer an already available SPD reading over a second bus transaction.
        pawn_.memory(out,mask);
        if(wanted(CpuFreq)&&!out.data[CpuFreq].valid()){
            warming|=windowsDeltas(out,bit(CpuFreq));
        }else cpuClock_.close();
        if(warm)*warm=warming;
        if(!nvidiaPossible_)return out;
        bool needsGpu=(mask&gpuBits)||(wanted(VramTemp)&&!out.data[VramTemp].valid());
        if(needsGpu&&!device_&&GetTickCount64()>=retryGpu_){
            releaseGpu();
            retryGpu_=GetTickCount64()+15000;
            startGpu();
        }
        if(!needsGpu&&nvml_){releaseGpu();retryGpu_=0;}
        if ((mask&gpuBits)&&device_) {
            Utilization util{};
            Memory memory{};
            unsigned value=0;
            if(wanted(GpuLoad)&&utilization_&&utilization_(device_,&util)==0&&util.gpu<=100)
                out.data[GpuLoad]={double(util.gpu),Origin::NVML};
            if(wanted(GpuTemp)&&temperature_&&temperature_(device_,0,&value)==0&&value<=160)
                out.data[GpuTemp]={double(value),Origin::NVML};
            if(wanted(GpuWatts)&&power_&&power_(device_,&value)==0)
                out.data[GpuWatts]={value/1000.0,Origin::NVML};
            if(wanted(VramUsed)&&memory_&&memory_(device_,&memory)==0&&memory.used<=memory.total)
                out.data[VramUsed]={double(memory.used)/1073741824.0,Origin::NVML};
            if(wanted(GpuFreq)&&clock_&&clock_(device_,0,&value)==0)
                out.data[GpuFreq]={double(value),Origin::NVML};
            if(wanted(VramFreq)&&clock_&&clock_(device_,2,&value)==0)
                out.data[VramFreq]={double(value),Origin::NVML};
            if(wanted(FanSpeed)&&fan_&&fan_(device_,&value)==0)
                out.data[FanSpeed]={double(value),Origin::NVML};
        }
        gpuExtra_.sample(out,mask,nvml_,device_);
        return out;
    }
};

} // namespace fl
