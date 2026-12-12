#include "sensor_worker.h"
#include <atomic>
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
template<class Check>
void until(Check ready, const char* reason, int timeout = 1500) {
    const auto begin = Clock::now();
    while (!ready()) {
        check(elapsed(begin) < timeout, reason);
        Sleep(2);
    }
}
template<class Worker>
Time sample(Worker& worker, SensorId expected, int timeout = 1500) {
    Samples value;
    until([&]{ return worker.read(value); }, "new sample timeout", timeout);
    auto at = Clock::now();
    check(value.data[expected].source == Origin::Windows && value.data[expected].value > 0,
          "expected Windows RAM counter");
    for (int i = 0; i < SensorCount; ++i)
        check(i == expected || !value.data[i].valid(), "mask isolation");
    check(!worker.read(value) && value.data[expected].valid(), "no duplicate or output mutation");
    return at;
}
template<class Worker>
void quiet(Worker& worker, int ms) {
    Samples sample;
    auto begin = Clock::now();
    do {
        check(!worker.read(sample), "unexpected early sample or stale notification");
        Sleep(2);
    } while (elapsed(begin) < ms);
}

// A driver call remains in progress past the old 500 ms detach boundary.
// The UI must be able to request a pause and a new mask without waiting for
// the call or creating another owner of the driver.
struct TestBackend {
    static inline std::atomic<int> opens{}, closes{}, calls{}, supplements{};
    static inline std::atomic<bool> stall{};
    static inline std::atomic<DWORD> threadId{};
    TestBackend() {
        check(opens==closes, "only one active driver owner");
        ++opens;
        if(!threadId)threadId=GetCurrentThreadId();
        check(threadId==GetCurrentThreadId(),"no new thread after idle release");
    }
    ~TestBackend(){
        check(threadId==GetCurrentThreadId(),"same thread releases driver");
        ++closes;
    }
    void resetDeltas(Mask) {}
    Samples sample(Mask mask, unsigned period, Mask* warm) {
        ++calls;
        check(period==10000,"backend receives selected interval");
        while(stall) Sleep(2);
        Samples out{};
        for(auto id:{RamUsed,RamFree})if(mask&bit(id))out.data[id]={12,Origin::Windows};
        *warm=mask&(bit(CpuLoad)|bit(CpuFreq)|bit(CpuWatts));
        return out;
    }
    void windowsDeltas(Samples& value,Mask mask) {
        ++supplements;
        check(mask==(bit(CpuLoad)|bit(CpuFreq)|bit(CpuWatts)),"supplement excludes RAM and drivers");
        for(auto id:{CpuLoad,CpuFreq,CpuWatts})value.data[id]={1,Origin::Windows};
    }
};

void testLifecycle() {
    using Driver=TestBackend;
    SensorSampler<Driver,350> worker;
    Driver::stall=true;
    worker.start(bit(RamUsed),10000,nullptr);
    until([]{return Driver::calls==1;},"first driver call");
    const auto pause=Clock::now();
    worker.start(0,10000,nullptr);
    worker.start(bit(RamFree),10000,nullptr);
    check(elapsed(pause)<250,"pause and resume never wait on a driver");
    quiet(worker,560);
    check(Driver::opens==1&&Driver::calls==1,"stalled reader is the only owner");
    Driver::stall=false;
    sample(worker,RamFree); // stale RamUsed must not be published
    worker.start(0,10000,nullptr);
    quiet(worker,70);
    worker.start(bit(RamUsed),10000,nullptr);
    sample(worker,RamUsed);
    check(Driver::opens==1&&Driver::calls==3,"reuse driver after short pause");
    constexpr Mask all=bit(RamFree)|bit(CpuLoad)|bit(CpuWatts)|bit(CpuFreq);
    worker.start(all,10000,nullptr);
    const auto first=sample(worker,RamFree);
    Samples s;
    until([&]{return worker.read(s);},"delta supplement");
    check(elapsed(first)>=165&&elapsed(first)<1100,"long interval quick warm-up");
    check(s.data[RamFree].valid()&&s.data[CpuLoad].valid()&&s.data[CpuFreq].valid()&&
          s.data[CpuWatts].valid(),"merge only supplemental CPU readings");
    check(Driver::calls==4&&Driver::supplements==1,"no extra full hardware poll");
    worker.start(0,10000,nullptr);
    until([]{return Driver::closes==1;},"release idle driver");
    quiet(worker,90);
    check(Driver::calls==4,"no samples during idle");
    worker.start(bit(RamUsed),10000,nullptr);
    sample(worker,RamUsed);
    check(Driver::opens==2,"reopen on existing worker");
    Driver::stall=true;
    worker.start(bit(RamFree),10000,nullptr);
    until([]{return Driver::calls==6;},"final driver call");
    std::thread release([]{Sleep(575);Driver::stall=false;});
    worker.stop();
    check(Driver::closes==2,"stop waits for final driver release without detach");
    release.join();
    std::puts("Slow driver, pause/resume, stale sample, idle release, CPU-only supplement and shutdown passed.");
}

void testColdStart() {
    SensorsWorker worker;
    constexpr Mask mask=bit(RamUsed)|bit(CpuLoad);
    worker.start(bit(RamUsed),10000,nullptr);
    sample(worker,RamUsed);
    for(int pass=0;pass<2;++pass) {
        worker.start(mask,10000,nullptr);
        auto baseline=sample(worker,RamUsed);
        Samples s;
        until([&]{return worker.read(s);},"Windows CPU usage warm-up");
        auto delay=elapsed(baseline);
        check(delay>=165&&delay<1100&&s.data[CpuLoad].source==Origin::Windows&&
              s.data[CpuLoad].value>=0&&s.data[CpuLoad].value<=100&&s.data[RamUsed].valid(),
              "valid Windows CPU load on first follow-up");
        std::printf("Windows CPU load (10000 ms period) valid after %lld ms.\n",delay);
        worker.start(0,10000,nullptr);
        quiet(worker,30);
    }
}
} // namespace

// Console only. Neither a native window nor the other sensor providers are needed.
int main() {
    testLifecycle();
    testColdStart();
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
    // A standby backoff is reversible on the same worker and sensor mask.
    const RefreshPrefs prefs{0,250};
    worker.start(used,prefs.hardwarePeriod(true),nullptr);
    quiet(worker,450);
    const auto resume=Clock::now();
    worker.start(used,prefs.hardwarePeriod(false),nullptr);
    auto resumed=sample(worker,RamUsed);
    check(elapsed(resume,resumed)<500,"capture wakes a sleeping standby sampler");
    worker.start(used, 800, nullptr);
    quiet(worker, 430);
    Time slow = sample(worker, RamUsed);
    check(elapsed(resumed, slow) >= 700 && elapsed(resumed, slow) < 1300, "slower period on same thread");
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
    std::printf("Standby to capture switched in %lld ms.\n",elapsed(resume,resumed));
    std::printf("RAM only: 60000->250 ms = %lld ms, four periods = %lld ms, "
                "250->800 ms = %lld ms, stop = %lld ms. All checks passed.\n",
                elapsed(first,fast),elapsed(fast,last),elapsed(resumed,slow),stopMs);
}
