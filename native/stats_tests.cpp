#include "stats.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numeric>
#include <random>
#include <thread>

namespace {
using fl::GameReading;
using fl::Reading;
using fl::Stats;
using fl::ReadOptions;
using Values = std::vector<uint32_t>;

void check(bool pass, const char* label) {
    if (!pass) {
        std::fprintf(stderr, "FAILED: %s\n", label);
        std::exit(1);
    }
}
void near(double actual, double expected, const char* label) {
    if (!(std::abs(actual - expected) < 1e-8)) {
        std::fprintf(stderr, "%s: got %.12f, expected %.12f\n", label, actual, expected);
        std::exit(1);
    }
}
void expect(GameReading r, int n, double mean, int fps, int one, int tenth) {
    near(r.count, n, "recent sample count");
    near(r.meanMs, mean, "recent mean frame time");
    near(r.fps, fps, "recent FPS");
    near(r.one, one, "recent 1%");
    near(r.tenth, tenth, "recent 0.1%");
}

void boundaries() {
    Stats s(1);
    s.add(0);
    check(s.read(true).stale && s.frames().empty(), "empty state");
    expect(s.read(true).game, 0, 1000, 1, 1, 1);
    s.add(16000);
    expect(s.read(true, false).game, 1, 16, 63, 63, 63); // 62.5 rounds up.
    s.add(99999);
    expect(s.read(true).game, 1, 16, 63, 63, 63); // not yet time for a new tick
    expect(s.read(false).game, 2, 57.9995, 17, 10, 10);
    s.add(1);
    expect(s.read(true, false).game, 3, 116.0 / 3, 26, 10, 10);
    s.add(900000);
    expect(s.read(false).game, 4, 254, 4, 1, 1); // exactly one second old
    check(s.frames() == Values{99999, 1, 900000}, "strict long-window boundary");
    s.add(1);
    expect(s.read(false).game, 4, 250.00025, 4, 1, 1); // oldest expired by 1 us
    s.add(2100000);
    expect(s.read(true).game, 1, 2100, 0, 0, 0);
    s.clear();
    check(s.frames().empty() && !s.read(false).count, "clear");
    expect(s.read(false).game, 0, 1000, 1, 1, 1);
    for (int i = 0; i < 219; ++i) s.add(i == 82 ? 91000 : 4167);
    expect(s.read(false).game, 219, (91 + 218 * 4.167) / 219, 219, 21, 11);
    const auto lastBatch=s.read(true,false,true);
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    const auto delayed=s.read(true,false,true);
    check(!delayed.stale&&delayed.game.count==lastBatch.game.count&&delayed.game.fps==lastBatch.game.fps&&
          delayed.game.one==lastBatch.game.one&&delayed.game.tenth==lastBatch.game.tenth,
          "an ETW batch delay keeps the most recent measurements");
    check(!s.read(true,false,false).game.count,"non-batched input still expires after one second");
    std::this_thread::sleep_for(std::chrono::milliseconds(950));
    const auto idle = s.read(true);
    check(idle.stale, "stale after two seconds");
    const auto expired=s.read(true,false,true);
    check(expired.stale&&!expired.game.count,"stale ETW capture expires without inventing samples");
    expect(idle.game, 0, 1000, 1, 1, 1);
    expect(s.read(false).game, 219, (91 + 218 * 4.167) / 219, 219, 21, 11);
    s.add(4167); // the idle read must not remove frames from a delayed batch
    check(s.read(false).game.count == 220, "retained across idle read");
}

void tailSizes() {
    Stats s;
    const int sizes[] = {99, 100, 199, 200, 299, 1000, 1999, 2000};
    const int ones[] = {125, 125, 125, 167, 167, 658, 1011, 1042};
    int sum = 0;
    for (int n = 1, j = 0; n <= 2000; ++n) {
        const uint32_t us = n == 9 ? 4000 : n == 67 ? 8000 : 400;
        sum += us;
        s.add(us);
        if (n != sizes[j]) continue;
        const double mean = sum / (1000.0 * n);
        expect(s.read(false, false).game, n, mean, static_cast<int>(std::round(1000 / mean)),
               ones[j], n < 2000 ? 125 : 167);
        ++j;
    }
}

void tailOrder(){
    // Guard the in-place second selection against ties, ordered inputs and
    // odd/even heap lengths around each divisor and powers of two.
    std::mt19937 rng(1222);
    for(unsigned n:{299u,300u,400u,501u,999u,1000u,1999u,2000u,3001u,
                    4095u,7999u,8000u,8192u,15999u,16000u,32768u}){
        Values input(n);
        for(auto& v:input)v=250+rng()%2201;
        for(int pattern=0;pattern<5;++pattern){
            if(pattern==1)std::sort(input.begin(),input.end());
            if(pattern==2)std::reverse(input.begin(),input.end());
            if(pattern==3)for(auto& v:input)v=400+(rng()%7)*160;
            if(pattern==4)std::fill(input.begin(),input.end(),1280);
            Stats s;
            for(auto v:input)s.add(v);
            Values sorted=input;
            std::sort(sorted.rbegin(),sorted.rend());
            auto tail=[&](size_t divisor){
                auto k=(std::max)(size_t{1},sorted.size()/divisor);
                auto sum=std::accumulate(sorted.begin(),sorted.begin()+k,uint64_t{});
                return int(std::round(1e6*k/double(sum)));
            };
            const auto r=s.read(false,ReadOptions{false,false,true,60}).game;
            check(r.one==tail(100)&&r.tenth==tail(1000),"both Low tails match sorted samples");
            check(s.frames()==input,"tail selection does not reorder the export");
        }
    }
}

void selectableLows(){
    Stats s(120);
    Values source;
    for(int i=0;i<22000;++i){
        uint32_t us=i%777==0?40900:i%111==0?12300:4010+(i%3);
        s.add(us);source.push_back(us);
    }
    auto original=s.frames();
    for(int step=0;step<2;step++){
        auto fast=s.read(false);
        for(unsigned seconds:{60u,1u,30u,10u,1u,0u,11u}){
            Values sample;uint64_t sum=0;
            for(auto i=source.rbegin();i!=source.rend()&&sum<=1000000ull*(fl::validLowSeconds(seconds)?seconds:1);++i){
                sample.push_back(*i);sum+=*i;
            }
            std::sort(sample.rbegin(),sample.rend());
            auto tail=[&](size_t divisor){
                const size_t n=(std::max)(size_t(1),sample.size()/divisor);
                auto us=std::accumulate(sample.begin(),sample.begin()+n,uint64_t(0));
                return int(std::round(1000000.*n/double(us)));
            };
            const auto actual=s.read(false,ReadOptions{false,false,true,seconds});
            expect(actual.game,fast.game.count,fast.game.meanMs,fast.game.fps,tail(100),tail(1000));
            const auto live=s.read(true,ReadOptions{false,false,true,seconds},true);
            const auto cached=s.read(true,ReadOptions{false,false,true,seconds},true);
            check(live.game.one==cached.game.one&&live.game.tenth==cached.game.tenth,"stable Low snapshots");
            check(s.frames()==original,"selecting a Low window preserves all exported intervals");
        }
        s.clear();source.clear();
        for(int j=0;j<40;++j){s.add(10000);source.push_back(10000);}
        original=s.frames();
    }
    s.clear();
    for(int i=0;i<1000;++i)s.add(i==99?80000:10000);
    for(unsigned sec:{1u,60u,1u,30u,1u}){
        auto live=s.read(true,ReadOptions{false,false,true,sec},true);
        check(live.game.fps==100&&live.game.one==(sec==1?100:59)&&live.game.tenth==(sec==1?100:13),
              "switching the Low period invalidates only the Low cache");
    }
    // One full 60 s CSV and an inclusive 60 s Low snapshot have different
    // boundaries. Check the oldest frame even after several compactions.
    Stats edge(60);
    for(int i=0;i<50000;++i)edge.add(10000);
    edge.add(100000);
    for(int i=0;i<6000;++i)edge.add(10000);
    check(edge.read(false,ReadOptions{false,false,true,60}).game.tenth==40&&edge.frames().size()==6000,
          "60 s boundary counted exactly once in Low with independent CSV length");
    for(int i=0;i<9;++i)edge.add(10000);
    check(edge.read(true,ReadOptions{false,false,true,60},true).game.tenth==40,"last completed source tick");
    edge.add(10000);
    check(edge.read(true,ReadOptions{false,false,true,60},true).game.tenth==100,"expiration of the 60 s outlier");
    std::puts("Low windows: 1/10/30/60 s, full-sort reference, live changes, cold start and CSV isolation passed.");
}

void spike() {
    Stats s;
    for (int i = 1; i <= 999; ++i) s.add(10000);
    s.add(310000);
    const auto r = s.read(false);
    expect(r.game,71,1010.0/71,70,3,3);
    near(r.average, 1000 / 10.3, "average");
    near(r.worstMs, 310, "longest frame");
    for(int flags=0;flags<8;++flags){
        ReadOptions requested{bool(flags&1),bool(flags&2),bool(flags&4)};
        auto selected=s.read(false,requested);
        expect(selected.game,71,1010.0/71,70,requested.lows?3:0,requested.lows?3:0);
        near(selected.worstMs,requested.worst?310:0,"optional longest frame");
        near(selected.peaks[119],requested.chart?310:0,"optional frame chart");
        near(selected.average,r.average,"record average independent of HUD options");
    }
    near(r.peaks[119], 310, "latest peak");
    near(r.peaks[118], 0, "empty bin");
    near(r.peaks[116], 10, "prior peak");
    for(int i=0;i<100;++i)s.add(10000);
    expect(s.read(false).game,101,1310.0/101,77,3,3);
    s.add(10000);
    const auto cleared=s.read(false);
    expect(cleared.game,101,10,100,100,100);
    near(cleared.worstMs,310,"expired short-window spike still affects recording");
    near(cleared.peaks[109],310,"spike remains in twelve-second plot");
}

// Compute a reference from the entire input transcript by timestamp and full sorting.
void replay() {
    Stats s(4);
    Values all;
    std::mt19937 rng(20261212);
    for (int i = 0; i < 50000; ++i) {
        uint32_t us = i < 12000 ? 125 + rng() % 501 : 500 + rng() % 8001;
        if (i == 15000 || i == 42000) us = 300000;
        s.add(us);
        all.push_back(us);
        if (i % 197 && i != 49999) continue;
        uint64_t age = 0, shortTime = 0;
        Values recent, window;
        for (auto it = all.rbegin(); it != all.rend() && age < 4000000; ++it) {
            if (age <= 1000000) { recent.push_back(*it); shortTime += *it; }
            window.push_back(*it);
            age += *it;
        }
        check(s.frames() == Values(window.rbegin(), window.rend()), "chronological export");
        std::sort(recent.rbegin(), recent.rend());
        const auto tailRate = [&](size_t count) {
            const auto sum = std::accumulate(recent.begin(), recent.begin() + count, uint64_t{});
            return static_cast<int>(std::round(1e6 * count / static_cast<double>(sum)));
        };
        const size_t m = recent.size(), n = window.size();
        const auto a = s.read(false, false);
        expect(a.game, static_cast<int>(m), static_cast<double>(shortTime) / (1000 * m),
               tailRate(m), tailRate((std::max)(size_t{1}, m / 100)), tailRate((std::max)(size_t{1}, m / 1000)));
        const Reading b = s.read(false);
        check(a.count == b.count && b.count == static_cast<int>(n), "count after compaction");
        near(a.average, b.average, "HUD average");
        near(a.seconds, static_cast<double>(age) / 1e6, "window duration");
        expect(b.game,a.game.count,a.game.meanMs,a.game.fps,a.game.one,a.game.tenth);
        near(b.worstMs,*std::max_element(window.begin(),window.end())/1000.0,"rolling max");
    }
}
} // namespace

int main() {
    {
        Stats window(120);
        check(!window.hasFrames(),"new snapshot empty");
        window.add(81000);
        for(int j=0;j<9000;++j)window.add(10000);
        const auto before=window.read(false);
        check(window.hasFrames()&&before.worstMs==81,"full window spike");
        window.setWindow(60);
        const auto after=window.read(false);
        check(after.count==6000&&after.worstMs==10&&before.game.fps==after.game.fps&&
              after.game.count==before.game.count&&window.frames().size()==6000,"shorten window and invalidate cached stats");
        window.setWindow(300);
        check(window.read(false).count==6000,"no fabricated history on expansion");
        window.add(12500);
        check(window.read(false).count==6001,"keep recording after resize");
        window.clear();check(!window.hasFrames(),"clear retained samples");
    }
    {
        // A batch may cross several ticks. A trailing spike belongs to the
        // next tick and must not enter the previous snapshot on a late read.
        Stats delayed;
        for(int i=0;i<241;++i)delayed.add(4000);
        delayed.add(28000);
        auto onlyFPS=delayed.read(true,ReadOptions{false,false,false},true);
        check(onlyFPS.game.fps==250&&!onlyFPS.game.one&&!onlyFPS.game.tenth,"lazy FPS-only read");
        auto held=delayed.read(true,false,true);
        check(held.game.fps==250&&held.game.one==250&&held.game.tenth==250,"preserve latest completed tick");
        check(delayed.read(false).game.tenth==36,"stop includes incomplete tick");
        delayed.add(28000);delayed.add(8000);
        auto ties=delayed.read(true,false,true);
        check(ties.game.one==36&&ties.game.tenth==36,"both equal maxima counted");
        delayed.clear();
        for(int i=0;i<200;++i)delayed.add(i==17?14000:4000);
        const auto drop=delayed.read(false);
        check(drop.game.one==111&&drop.game.tenth==71,"exact two-frame tail at 200");
    }
    selectableLows();
    tailSizes();
    tailOrder();
    spike();
    replay();
    boundaries();
    std::puts("Native statistics passed: first frame, 100ms ticks, inclusive 1s, empty, 219/21/11, tails, 50k replay.");
}
