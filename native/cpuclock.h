#pragma once

#include <windows.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <powerbase.h>
#include <vector>

#pragma comment(lib, "pdh.lib")
#pragma comment(lib, "powrprof.lib")

namespace fl {

// Active-time performance estimate across all logical processors. Nominal MHz
// is only a scale factor. Never publish it on its own as a live measurement.
class CpuClock {
    // PROCESSOR_POWER_INFORMATION is documented, but not declared by this SDK.
    struct PowerInfo {
        ULONG number, maxMHz, currentMHz, limitMHz, maxIdle, currentIdle;
    };

    PDH_HQUERY query_ = nullptr;
    PDH_HCOUNTER performance_ = nullptr;
    double nominalMHz_ = 0;
    ULONGLONG retryAfter_ = 0;
    bool primed_ = false;

    static double nominal() {
        const DWORD count = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
        if (!count || count > 65535) return 0;
        std::vector<PowerInfo> power(count);
        if (CallNtPowerInformation(ProcessorInformation, nullptr, 0, power.data(),
                                   static_cast<ULONG>(count * sizeof(PowerInfo))) != 0) return 0;
        const ULONG mhz = power.front().maxMHz;
        // The aggregate performance percentage needs a common nominal clock.
        for (const auto& core : power) if (core.maxMHz != mhz) return 0;
        return mhz;
    }

    bool open() {
        nominalMHz_ = nominal();
        if (nominalMHz_ <= 0 || PdhOpenQueryW(nullptr, 0, &query_) != ERROR_SUCCESS) return false;
        return PdhAddEnglishCounterW(query_,
            LR"(\Processor Information(_Total)\% Processor Performance)", 0, &performance_) == ERROR_SUCCESS;
    }

public:
    CpuClock() = default;
    CpuClock(const CpuClock&) = delete;
    CpuClock& operator=(const CpuClock&) = delete;
    ~CpuClock() { close(); }
    bool primed() const noexcept { return primed_; }
    void resetBaseline() noexcept { primed_ = false; }

    void close() noexcept {
        if (query_) PdhCloseQuery(query_);
        query_ = nullptr;
        performance_ = nullptr;
        nominalMHz_ = 0;
        retryAfter_ = 0;
        primed_ = false;
    }

    // Call from one worker, roughly once per second. No wait on the first sample.
    double sample() {
        if (!query_ && GetTickCount64() < retryAfter_) return 0;
        if ((!query_ && !open()) || PdhCollectQueryData(query_) != ERROR_SUCCESS) {
            close();
            retryAfter_ = GetTickCount64() + 30000;
            return 0;
        }
        if (!primed_) { primed_ = true; return 0; }
        PDH_FMT_COUNTERVALUE value{};
        // Boost legitimately exceeds 100% of the nominal frequency.
        if (PdhGetFormattedCounterValue(performance_, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100,
                                        nullptr, &value) != ERROR_SUCCESS ||
            (value.CStatus != PDH_CSTATUS_VALID_DATA && value.CStatus != PDH_CSTATUS_NEW_DATA)) return 0;
        const double mhz = nominalMHz_ * value.doubleValue / 100.0;
        return mhz > 0 && mhz < 20000 ? mhz : 0;
    }
};

} // namespace fl
