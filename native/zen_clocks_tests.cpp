// No driver, device or register calls. The fake readers run on the test's own
// thread and use the OS clock to emulate independent logical CPU counters.
#include "zen_clocks.h"
#include <cassert>
#include <cmath>
#include <cstdio>

namespace {
using namespace fl;
using namespace fl::zen_clock_detail;

void calculations() {
    assert(currentMHz(860) == 4300);
    assert(currentMHz(0x12345000u | 1131) == 5655);
    assert(currentMHz(0) == 0 && currentMHz(UINT64_MAX) == 0);
    assert(firstBit(0x8080) == 0x80);
    assert(firstBit(KAFFINITY(1) << 42) == (KAFFINITY(1) << 42));
    Counter c;
    constexpr int64_t hz = 10000000;
    // A core running at 4 GHz for 25% of a second contributes 1000 MHz over
    // that interval. A fully halted interval is valid and contributes zero.
    assert(c.update(500, 0, hz) == -1);
    assert(c.update(1000000500, hz, hz) == 1000);
    assert(c.update(1000000500, 2 * hz, hz) == 0);
    assert(c.update(2000000500, 2 * hz + hz / 4, hz) == 4000);
    assert(c.update(100, 3 * hz, hz) == -1); // counter reset
    assert(c.update(4500000100, 4 * hz, hz) == 4500);
    assert(c.update(4500000100, 4 * hz, hz) == -1); // no elapsed interval
    assert(c.update(45500000100, 5 * hz, hz) == -1); // implausible jump
    assert(c.update(45500000100, 130 * hz, hz) == -1);
    assert(c.update(UINT64_MAX, 131 * hz, hz) == -1);
    assert(c.update(1000, 132 * hz, hz) == -1);
    assert(c.update(1200, 133 * hz, 0) == -1);
    Counter longWindow;
    assert(longWindow.update(1000, 0, hz) < 0);
    assert(longWindow.update(300000001000ULL, 60 * hz, hz) == 5000);
}

GROUP_AFFINITY getAffinity() {
    GROUP_AFFINITY a{};
    assert(GetThreadGroupAffinity(GetCurrentThread(), &a));
    return a;
}
void checkAffinity(const GROUP_AFFINITY& expected) {
    const auto actual = getAffinity();
    assert(actual.Group == expected.Group && actual.Mask == expected.Mask);
}

void mockSweep() {
    const auto original = getAffinity();
    std::array<Core, 16> cores{};
    const unsigned n = topology(cores);
    if (!n) {
        std::puts("No supported Zen 5 topology here. Pure conversion tests only.");
        return;
    }
    KAFFINITY expectedLogical = 0, expectedPhysical = 0, awake = 0;
    double expected = 0;
    for (unsigned i = 0; i < n; ++i) {
        expectedLogical |= cores[i].mask;
        expectedPhysical |= firstBit(cores[i].mask);
        awake |= firstBit(cores[i].mask);
        expected += firstBit(cores[i].mask) == cores[i].mask ? 2000 : 1000;
    }
    expected /= n;
    LARGE_INTEGER start{}, freq{};
    QueryPerformanceCounter(&start);
    QueryPerformanceFrequency(&freq);
    KAFFINITY pstateHits = 0, aperfHits = 0;
    auto fakePstate = [&](uint64_t& status) {
        const auto bit = KAFFINITY(1) << GetCurrentProcessorNumber();
        pstateHits |= bit;
        status = bit == firstBit(expectedPhysical) ? 1130 : 1000;
        return true;
    };
    auto fakeAperf = [&](uint64_t& counter) {
        const auto bit = KAFFINITY(1) << GetCurrentProcessorNumber();
        aperfHits |= bit;
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        const double seconds = double(now.QuadPart - start.QuadPart) / double(freq.QuadPart);
        counter = 100000 + ((awake & bit) ? static_cast<uint64_t>(seconds * 2.0e9) : 0);
        return true;
    };
    ZenClocks sample;
    auto c = sample.sample(false, false, fakePstate, fakeAperf);
    assert(!pstateHits && !aperfHits && !c.peakMHz && c.effectiveMHz == -1);
    c = sample.sample(true, true, fakePstate, fakeAperf);
    checkAffinity(original);
    assert(pstateHits == expectedPhysical && aperfHits == expectedLogical);
    assert(c.peakMHz == 5650 && c.averageMHz == 5000.0 + 650.0 / n);
    assert(c.effectiveMHz == -1 && c.effectiveCoreMHz[0] == -1);
    pstateHits = aperfHits = 0;
    c = sample.sample(true, true, fakePstate, fakeAperf);
    assert(!pstateHits && !aperfHits && c.peakMHz == 5650 && c.effectiveMHz == -1);
    Sleep(250);
    pstateHits = aperfHits = 0;
    LARGE_INTEGER before{}, after{};
    QueryPerformanceCounter(&before);
    c = sample.sample(false, true, fakePstate, fakeAperf);
    QueryPerformanceCounter(&after);
    checkAffinity(original);
    assert(!pstateHits && aperfHits == expectedLogical && c.averageMHz == 0);
    assert(std::abs(c.effectiveMHz - expected) < 15);
    for (unsigned i = 0; i < n; ++i) {
        const double mhz = firstBit(cores[i].mask) == cores[i].mask ? 2000 : 1000;
        assert(std::abs(c.effectiveCoreMHz[i] - mhz) < 50);
    }
    std::printf("Synthetic %u cores, logical mask 0x%llx, effective %.3f MHz, affinity sweep %.1f us\n",
                n, static_cast<unsigned long long>(expectedLogical), c.effectiveMHz,
                double(after.QuadPart - before.QuadPart) * 1e6 / double(freq.QuadPart));
    aperfHits = 0;
    c = sample.sample(true, false, fakePstate, fakeAperf);
    assert(!aperfHits && c.effectiveMHz == -1);
    c = sample.sample(true, true, fakePstate, fakeAperf);
    assert(c.effectiveMHz == -1);
    Sleep(50);
    auto missing = [&](uint64_t& value) {
        return (KAFFINITY(1) << GetCurrentProcessorNumber()) != firstBit(expectedLogical) && fakeAperf(value);
    };
    c = sample.sample(false, true, fakePstate, missing);
    assert(c.effectiveMHz == -1 && c.effectiveCoreMHz[0] == -1);
    Sleep(540);
    c = sample.sample(false, true, fakePstate, fakeAperf);
    assert(c.effectiveMHz == -1);
    Sleep(540);
    c = sample.sample(false, true, fakePstate, fakeAperf);
    assert(std::abs(c.effectiveMHz - expected) < 15);
    sample.clear();
    c = sample.sample(false, true, fakePstate, fakeAperf);
    assert(c.effectiveMHz == -1);
    auto fail = [](uint64_t&) -> bool { throw 7; };
    try { sample.sample(true, false, fail, fakeAperf); assert(false); }
    catch (int x) { assert(x == 7); }
    checkAffinity(original);
}
} // namespace

int main() {
    calculations();
    mockSweep();
    std::puts("Zen clock tests passed. No hardware reader was loaded.");
}
