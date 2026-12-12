#include "sensor_worker.h"
#include <cstdio>
#include <cstdlib>

namespace {
using namespace fl;
using Clock = std::chrono::steady_clock;
using Time = Clock::time_point;

void check(bool pass, const char* name) {
    if (!pass) { std::fprintf(stderr, "FAILED: %s\n", name); std::exit(1); }
}
long long elapsed(Time from, Time to = Clock::now()) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(to - from).count();
}
Time sample(SensorsWorker& worker, SensorId expected, int timeout = 1500) {
    const auto begin = Clock::now();
    Samples value;
    while (!worker.read(value)) {
        check(elapsed(begin) < timeout, "new sample timeout");
        Sleep(2);
    }
    auto at = Clock::now();
    check(value.data[expected].source == Origin::Windows && value.data[expected].value > 0,
          "expected Windows RAM counter");
    for (int i = 0; i < SensorCount; ++i)
        check(i == expected || !value.data[i].valid(), "mask isolation");
    check(!worker.read(value) && value.data[expected].valid(), "no duplicate or output mutation");
    return at;
}
void quiet(SensorsWorker& worker, int ms) {
    Samples sample;
    auto begin = Clock::now();
    do {
        check(!worker.read(sample), "unexpected early sample or stale notification");
        Sleep(2);
    } while (elapsed(begin) < ms);
}
} // namespace

// Console only. Neither a native window nor the other sensor providers are needed.
int main() {
    constexpr Mask used = bit(RamUsed), freeRam = bit(RamFree);
    SensorsWorker worker;
    worker.start(0, 250, nullptr);
    quiet(worker, 60);
    worker.start(used, 60000, nullptr);
    Time first = sample(worker, RamUsed);
    worker.start(used, 60000, nullptr);
    quiet(worker, 120);
    worker.start(used, 250, nullptr);
    Time fast = sample(worker, RamUsed);
    check(elapsed(first, fast) >= 190 && elapsed(first, fast) < 800, "interrupt 60 second wait");
    Time last = fast;
    for (int i = 0; i < 4; ++i) {
        worker.start(used, 250, nullptr);
        auto next = sample(worker, RamUsed);
        check(elapsed(last, next) >= 140, "no burst after unchanged start");
        last = next;
    }
    check(elapsed(fast,last) >= 900 && elapsed(fast,last) < 1400, "250 ms schedule");
    worker.start(used, 800, nullptr);
    quiet(worker, 430);
    Time slow = sample(worker, RamUsed);
    check(elapsed(last, slow) >= 700 && elapsed(last, slow) < 1300, "slower period on same thread");
    worker.start(used, 0, nullptr);
    Time minimum = sample(worker, RamUsed);
    check(elapsed(slow, minimum) >= 175, "clamped interval");
    Sleep(360); // leave the old mask's next version unread
    worker.start(freeRam, 60000, nullptr);
    sample(worker, RamFree);
    quiet(worker, 90);
    Time stopping = Clock::now();
    worker.stop();
    auto stopMs = elapsed(stopping);
    check(stopMs < 500, "interruptible stop");
    worker.stop();
    quiet(worker, 60);
    worker.start(used, 60000, nullptr);
    sample(worker, RamUsed);
    worker.start(0, 500, nullptr);
    quiet(worker, 80);
    std::printf("RAM only: 60000->250 ms = %lld ms, four periods = %lld ms, "
                "250->800 ms = %lld ms, stop = %lld ms. All checks passed.\n",
                elapsed(first,fast),elapsed(fast,last),elapsed(last,slow),stopMs);
}
