#pragma once

#include <windows.h>
#include <intrin.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace fl {

struct ClockValues {
    double averageMHz = 0, peakMHz = 0, effectiveMHz = -1;
    std::array<double, 16> coreMHz{}, effectiveCoreMHz{};
    ClockValues() { effectiveCoreMHz.fill(-1); }
};

namespace zen_clock_detail {

// Family 1Ah hardware P-state snapshot. Zen 5 uses a 12-bit FID in 5 MHz steps.
inline double currentMHz(uint64_t status) noexcept {
    const auto mhz = static_cast<unsigned>(status & 0xfff) * 5u;
    return mhz > 0 && mhz < 10000 ? double(mhz) : 0;
}

// One baseline per logical processor. Dividing APERF by elapsed wall time
// includes halted intervals. Dividing by MPERF would only measure active time.
struct Counter {
    uint64_t cycles = 0;
    int64_t ticks = 0;
    bool primed = false;

    double update(uint64_t next, int64_t stamp, int64_t hz) noexcept {
        if (next == UINT64_MAX || stamp < 0 || hz <= 0) { primed = false; return -1; }
        const bool valid = primed && stamp > ticks && next >= cycles && next != 0;
        const uint64_t delta = next - cycles;
        const int64_t dt = stamp - ticks;
        cycles = next;
        ticks = stamp;
        primed = true;
        if (!valid) return -1;
        const double seconds = static_cast<double>(dt) / static_cast<double>(hz);
        if (seconds > 120) return -1; // re-prime after a suspended sampler
        const double mhz = static_cast<double>(delta) / (seconds * 1e6);
        return mhz < 10000.0 ? mhz : -1;
    }
};

// Only this worker thread moves. Save its original group and mask once per
// sweep. Restore even when a callback throws or a later bind fails.
class Affinity {
    GROUP_AFFINITY original_{};
    bool changed_ = false;
public:
    Affinity() = default;
    Affinity(const Affinity&) = delete;
    Affinity& operator=(const Affinity&) = delete;
    ~Affinity() { restore(); }
    bool bind(WORD group, KAFFINITY bit) noexcept {
        GROUP_AFFINITY one{};
        one.Group = group;
        one.Mask = bit;
        if (!SetThreadGroupAffinity(GetCurrentThread(), &one, changed_ ? nullptr : &original_)) return false;
        changed_ = true;
        PROCESSOR_NUMBER actual{};
        GetCurrentProcessorNumberEx(&actual);
        return actual.Group == group && (KAFFINITY(1) << actual.Number) == bit;
    }
    bool restore() noexcept {
        if (!changed_) return true;
        if (!SetThreadGroupAffinity(GetCurrentThread(), &original_, nullptr)) return false;
        changed_ = false;
        return true;
    }
};

struct Core {
    WORD group = 0;
    KAFFINITY mask = 0;
    Counter threads[2]{};
};

inline KAFFINITY firstBit(KAFFINITY mask) noexcept { return mask & (~mask + 1); }

// A 9950X3D fits in one Windows processor group with at most two SMT siblings
// per physical core. Discover the sibling masks rather than assuming LP pairs.
inline unsigned topology(std::array<Core, 16>& cores) {
    int id[4]{};
    __cpuid(id, 0);
    if (id[1] != 0x68747541 || id[3] != 0x69746e65 || id[2] != 0x444d4163) return 0;
    __cpuid(id, 1);
    const unsigned family = ((id[0] >> 8) & 15) + ((id[0] >> 20) & 255);
    const unsigned model = ((id[0] >> 4) & 15) | ((id[0] >> 12) & 240);
    if (family != 0x1a || model != 0x44 || GetActiveProcessorGroupCount() != 1) return 0;

    DWORD bytes = 0;
    GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &bytes);
    if (!bytes || bytes > 1024 * 1024) return 0;
    std::vector<BYTE> storage(bytes);
    using Info = SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX;
    if (!GetLogicalProcessorInformationEx(RelationProcessorCore,
                                         reinterpret_cast<Info*>(storage.data()), &bytes)) return 0;
    unsigned count = 0;
    KAFFINITY seen = 0;
    for (DWORD at = 0; at < bytes;) {
        const auto* record = reinterpret_cast<const Info*>(storage.data() + at);
        constexpr auto minimum = offsetof(Info, Processor) + sizeof(PROCESSOR_RELATIONSHIP);
        if (bytes - at < minimum || record->Size < minimum || record->Size > bytes - at ||
            record->Relationship != RelationProcessorCore || record->Processor.GroupCount != 1 ||
            count == cores.size()) return 0;
        const auto& group = record->Processor.GroupMask[0];
        const auto mask = group.Mask, rest = mask & (mask - 1);
        if (!mask || (mask & seen) || (rest & (rest - 1))) return 0;
        seen |= mask;
        cores[count++] = {group.Group, mask, {}};
        at += record->Size;
    }
    std::sort(cores.begin(), cores.begin() + count, [](const Core& a, const Core& b) {
        return firstBit(a.mask) < firstBit(b.mask);
    });
    return count;
}

} // namespace zen_clock_detail

class ZenClocks {
    std::array<zen_clock_detail::Core, 16> cores_{};
    unsigned count_ = 0;
    int64_t hz_ = 0;
    bool initialized_ = false;
    unsigned lastRequest_ = 0;
    ULONGLONG lastStart_ = 0;
    ClockValues cached_;

public:
    void clear() noexcept {
        cores_ = {};
        count_ = 0;
        hz_ = 0;
        initialized_ = false;
        lastRequest_ = 0;
        lastStart_ = 0;
        cached_ = {};
    }

    // Both callbacks perform a single fixed read on the calling logical CPU.
    // The driver and the choice of counters belong to the caller.
    template<class P, class A>
    ClockValues sample(bool wantCurrent, bool wantEffective, P readPstate, A readAperf) {
        using namespace zen_clock_detail;
        const unsigned request = (wantCurrent ? 1u : 0u) | (wantEffective ? 2u : 0u);
        if (!request) { if (initialized_) clear(); return {}; }
        // Moving a reader across all 32 LPs can wake parked cores. Cap only
        // this sweep at 2 Hz; other sensors keep their independent cadence.
        const auto start = GetTickCount64();
        if (request == lastRequest_ && start - lastStart_ < 500) return cached_;
        ClockValues result;
        if (!initialized_) {
            count_ = topology(cores_);
            LARGE_INTEGER freq{};
            if (QueryPerformanceFrequency(&freq)) hz_ = freq.QuadPart;
            initialized_ = true;
        }
        if (!count_) return result;
        Affinity affinity;
        double sum = 0, peak = 0, effectiveSum = 0;
        unsigned validCurrent = 0, validEffective = 0;
        for (unsigned i = 0; i < count_; ++i) {
            auto& core = cores_[i];
            if (!wantEffective) { core.threads[0] = {}; core.threads[1] = {}; }
            unsigned siblings = 0;
            double effective = 0;
            bool complete = wantEffective;
            for (auto mask = core.mask; mask; mask &= mask - 1) {
                const unsigned index = siblings++;
                if (index && !wantEffective) break;
                auto& counter = core.threads[index];
                if (!affinity.bind(core.group, firstBit(mask))) {
                    counter = {};
                    complete = false;
                    continue;
                }
                uint64_t raw = 0;
                if (wantCurrent && !index && readPstate(raw)) {
                    const auto mhz = currentMHz(raw);
                    if (mhz > 0) {
                        result.coreMHz[i] = mhz;
                        sum += mhz;
                        if (mhz > peak) peak = mhz;
                        ++validCurrent;
                    }
                }
                if (!wantEffective) break;
                LARGE_INTEGER before{}, after{};
                raw = 0;
                if (!QueryPerformanceCounter(&before) || !readAperf(raw) || !QueryPerformanceCounter(&after)) {
                    counter = {};
                    complete = false;
                    continue;
                }
                const auto stamp = before.QuadPart + (after.QuadPart - before.QuadPart) / 2;
                const auto mhz = counter.update(raw, stamp, hz_);
                if (mhz < 0) complete = false;
                else effective += mhz;
            }
            // Equal weight per physical core, and equal weight per sibling in a
            // core. Do not turn a missing logical processor into a zero reading.
            if (complete && siblings) {
                result.effectiveCoreMHz[i] = effective / siblings;
                effectiveSum += result.effectiveCoreMHz[i];
                ++validEffective;
            }
        }
        if (!affinity.restore()) { clear(); return {}; }
        if (validCurrent == count_) {
            result.averageMHz = sum / count_;
            result.peakMHz = peak;
        }
        if (validEffective == count_) result.effectiveMHz = effectiveSum / count_;
        lastRequest_ = request;
        lastStart_ = start;
        cached_ = result;
        return result;
    }
};

} // namespace fl
