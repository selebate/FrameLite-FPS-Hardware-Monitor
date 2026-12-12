#pragma once

#include <windows.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <cmath>

#pragma comment(lib, "pdh.lib")

namespace fl {
namespace energy_detail {
inline double watts(const PDH_FMT_COUNTERVALUE& value) noexcept {
    if (value.CStatus != PDH_CSTATUS_VALID_DATA && value.CStatus != PDH_CSTATUS_NEW_DATA) return -1;
    // Energy Meter's PERF_AVERAGE_BULK Power counter is in milliwatts.
    // A powered-on package should not read zero or return a rollover spike.
    const double mw = value.doubleValue;
    return std::isfinite(mw) && mw > 0 && mw < 10000000.0 ? mw * .001 : -1;
}
} // namespace energy_detail

// Package 0 only. The per-core counters are part of the package, and _Total
// can include other domains. Let Windows calculate the average between polls.
class EnergyMeter {
    PDH_HQUERY query_ = nullptr;
    PDH_HCOUNTER package_ = nullptr;
    ULONGLONG retryAfter_ = 0;
    bool primed_ = false;

    bool open() noexcept {
        return PdhOpenQueryW(nullptr, 0, &query_) == ERROR_SUCCESS &&
               PdhAddEnglishCounterW(query_, LR"(\Energy Meter(RAPL_Package0_PKG)\Power)",
                                     0, &package_) == ERROR_SUCCESS;
    }

public:
    EnergyMeter() = default;
    EnergyMeter(const EnergyMeter&) = delete;
    EnergyMeter& operator=(const EnergyMeter&) = delete;
    ~EnergyMeter() { close(); }
    bool primed() const noexcept { return primed_; }
    void resetBaseline() noexcept { primed_ = false; }

    void close() noexcept {
        if (query_) PdhCloseQuery(query_);
        query_ = nullptr;
        package_ = nullptr;
        retryAfter_ = 0;
        primed_ = false;
    }

    // Call on one worker at about 1 Hz. Never wait here to obtain a second
    // sample, and never substitute a previous value after a counter failure.
    double sample() noexcept {
        if (!query_ && GetTickCount64() < retryAfter_) return -1;
        if ((!query_ && !open()) || PdhCollectQueryData(query_) != ERROR_SUCCESS) {
            close();
            retryAfter_ = GetTickCount64() + 30000;
            return -1;
        }
        if (!primed_) { primed_ = true; return -1; }
        PDH_FMT_COUNTERVALUE value{};
        if (PdhGetFormattedCounterValue(package_, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100,
                                        nullptr, &value) != ERROR_SUCCESS) return -1;
        return energy_detail::watts(value);
    }
};
} // namespace fl
