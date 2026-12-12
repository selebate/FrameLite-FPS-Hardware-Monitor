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
        if (!nvml_) return;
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

    Samples sample(Mask mask) {
        Samples out;
        constexpr Mask gpuBits=bit(GpuLoad)|bit(GpuTemp)|bit(GpuWatts)|bit(VramUsed)|bit(GpuFreq)|bit(VramFreq)|bit(FanSpeed);
        constexpr Mask abBits=bit(CpuFreq)|bit(CpuWatts)|bit(CpuTemp)|bit(CpuPeak)|bit(GpuVolts);
        constexpr Mask extra=bit(CpuVolts)|bit(SocVolts)|bit(CpuEff)|bit(RamFreq)|bit(RamHot)|
            bit(Dimm1)|bit(Dimm2)|bit(Dimm3)|bit(Dimm4)|bit(VramTemp);
        auto wanted=[&](SensorId id){return (mask&bit(id))!=0;};
        if(wanted(CpuLoad)){
            double percent=cpuPercent();
            if(percent>=0)out.data[CpuLoad]={percent,Origin::Windows};
        }
        if(mask & (bit(RamLoad)|bit(RamUsed)|bit(RamFree))){
            MEMORYSTATUSEX ram{}; ram.dwLength=sizeof(ram);
            if(GlobalMemoryStatusEx(&ram)&&ram.ullTotalPhys&&ram.ullAvailPhys<=ram.ullTotalPhys){
                double used=double(ram.ullTotalPhys-ram.ullAvailPhys);
                if(wanted(RamUsed))out.data[RamUsed]={used/1073741824.0,Origin::Windows};
                if(wanted(RamLoad))out.data[RamLoad]={100.0*used/double(ram.ullTotalPhys),Origin::Windows};
                if(wanted(RamFree))out.data[RamFree]={double(ram.ullAvailPhys)/1073741824.0,Origin::Windows};
            }
        }
        if(wanted(CpuWatts)){
            const double watts=meter_.sample();
            if(watts>=0)out.data[CpuWatts]={watts,Origin::Energy};
        }else meter_.close();
        // Native providers first. No other monitor is required for these.
        nvLive_.sample(out,mask);
        pawn_.cpu(out,mask);
        pawn_.table(out,mask);
        Mask fromAb=mask&abBits;
        for(int i=0;i<SensorCount;++i)if(out.data[i].valid())fromAb&=~bit(SensorId(i));
        if(fromAb)applyAfterburner(out,fromAb,ab_.sample());
        Mask missing=mask&(abBits|extra);
        for(int i=0;i<SensorCount;++i)if(out.data[i].valid())missing&=~bit(SensorId(i));
        if(missing)applyHwInfo(out,missing,hwi_.sample());
        // Prefer an already available SPD reading over a second bus transaction.
        pawn_.memory(out,mask);
        if(wanted(CpuFreq)&&!out.data[CpuFreq].valid()){
            double mhz=cpuClock_.sample();
            if(mhz>0)out.data[CpuFreq]={mhz,Origin::WindowsEstimate};
        }else cpuClock_.close();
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
