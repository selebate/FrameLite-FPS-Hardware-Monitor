#include "cpuclock.h"
#include <algorithm>
#include <chrono>
#include <cstdio>

namespace {
double read(PDH_HCOUNTER counter) {
    PDH_FMT_COUNTERVALUE v{};
    if (!counter || PdhGetFormattedCounterValue(counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100,
        nullptr, &v) != ERROR_SUCCESS || v.CStatus > PDH_CSTATUS_NEW_DATA) return 0;
    return v.doubleValue;
}
}

int main() {
    using Clock = std::chrono::steady_clock;
    struct PowerInfo { ULONG number, maxMHz, currentMHz, limitMHz, maxIdle, currentIdle; };
    std::vector<PowerInfo> power(GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
    if (power.empty()) return 2;
    const auto status = CallNtPowerInformation(ProcessorInformation, nullptr, 0, power.data(),
                                               static_cast<ULONG>(power.size() * sizeof(PowerInfo)));
    std::printf("ProcessorInformation=0x%08lx count=%zu maxMHz=%lu currentMHz=%lu\n",
                status, power.size(), power.front().maxMHz, power.front().currentMHz);
    PDH_HQUERY q = nullptr;
    PDH_HCOUNTER perf = nullptr, freq = nullptr;
    const auto open = PdhOpenQueryW(nullptr, 0, &q);
    const auto perfStatus = PdhAddEnglishCounterW(q, LR"(\Processor Information(_Total)\% Processor Performance)", 0, &perf);
    const auto freqStatus = PdhAddEnglishCounterW(q, LR"(\Processor Information(_Total)\Processor Frequency)", 0, &freq);
    std::printf("PDH query=0x%08lx perf=0x%08lx freq=0x%08lx\n", open, perfStatus, freqStatus);
    fl::CpuClock cpu;
    double low = 1e9, high = 0;
    int valid = 0;
    for (int i = 0; i < 7; ++i) {
        if (i) Sleep(1000);
        const auto before = Clock::now();
        const double mhz = cpu.sample();
        const double us = std::chrono::duration<double, std::micro>(Clock::now() - before).count();
        const auto collection = PdhCollectQueryData(q);
        std::printf("sample=%d estimate=%.2f MHz cost=%.1f us, PDH=0x%08lx performance=%.3f%% frequency=%.2f MHz\n",
                    i, mhz, us, collection, read(perf), read(freq));
        if (i == 0 && mhz != 0) return 3;
        if (mhz > 0) { low = std::min(low, mhz); high = std::max(high, mhz); ++valid; }
        if (!i && (collection != ERROR_SUCCESS || perfStatus != ERROR_SUCCESS)) break;
    }
    if (q) PdhCloseQuery(q);
    cpu.close();
    cpu.close();
    if (valid && cpu.sample() != 0) return 4;
    std::printf("valid=%d min=%.2f max=%.2f MHz\n", valid, valid ? low : 0, high);
    return valid < 2 ? 1 : (high > low ? 0 : 5);
}
