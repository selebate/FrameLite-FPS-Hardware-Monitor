// Optional, standalone A/B benchmark. To use another revision, put its
// native/stats.h in build/baseline_stats.h before compiling. From project root:
//   .\native\compile.ps1 -Source tests\low_bench.cpp -Output build\lowbench.exe -Console
//   .\build\lowbench.exe
// This file is not included in the app or the normal test build.
#include <windows.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <vector>

#define fl legacy
#if __has_include("../build/baseline_stats.h")
#include "../build/baseline_stats.h"
constexpr auto baseline="build/baseline_stats.h";
#elif __has_include("baseline_stats.h")
#include "baseline_stats.h"
constexpr auto baseline="baseline_stats.h";
#else
#error "Copy the previous native/stats.h to build/baseline_stats.h"
#endif
#undef fl
#include "stats.h"

namespace {
using Clock=std::chrono::steady_clock;
constexpr int rounds=5, measuredSeconds=20;
using Times=std::array<double,rounds>;

// The two implementations consume the same integer intervals in the same
// batches. Time advances only in the trace; there is no waiting or live capture.
struct Trace {
    int hz, window, refresh;
    std::vector<uint32_t> frames;
    std::vector<size_t> cuts;
    Trace(int nominalHz,int seconds,int displayMs):hz(nominalHz),window(seconds),refresh(displayMs){
        uint32_t seed=0xb2e1d901u;
        auto next=[&](){seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;return seed;};
        const uint32_t period=1000000u/hz;
        const size_t batches=measuredSeconds*1000/refresh;
        uint64_t end=uint64_t(window)*1000000,now=0;
        for(size_t i=0;i<=batches;++i){
            while(now<end){
                uint32_t us=period-period/12+next()%(period/6+1);
                if(next()%(hz*4)==0)us+=12000+next()%36000;
                frames.push_back(us);
                now+=us;
            }
            cuts.push_back(frames.size());
            end+=refresh*1000u;
        }
    }
};

template<class Stats,class Reading>
__declspec(noinline) double replay(const Trace& t,bool full,std::vector<Reading>& out){
    Stats s(t.window);
    size_t i=0;
    while(i<t.cuts.front())s.add(t.frames[i++]);
    out[0]=s.read(true,full,true);
    // Exclude generation, filling the sliding window, diagnostics and comparison.
    // Include ingestion, aggregation, live reads and writing the result snapshot.
    auto begin=Clock::now();
    for(size_t batch=1;batch<t.cuts.size();++batch){
        while(i<t.cuts[batch])s.add(t.frames[i++]);
        out[batch]=s.read(true,full,true);
    }
    return std::chrono::duration<double,std::micro>(Clock::now()-begin).count()/measuredSeconds;
}

// Check the visible readings and all chart bins outside the timed region.
void compare(const Trace& t,bool full,int round,size_t i,const legacy::Reading& a,const fl::Reading& b){
    auto check=[&](const char* field,double before,double after,int bin=-1){
        if(before==after)return;
        std::fprintf(stderr,
            "MISMATCH %d Hz, %d s, %d ms, full=%d, round=%d, read=%zu, %s (bin=%d) %.17g -> %.17g\n",
            t.hz,t.window,t.refresh,int(full),round+1,i,field,bin,before,after);
        std::exit(1);
    };
    check("game.count",a.game.count,b.game.count);
    check("game.fps",a.game.fps,b.game.fps);
    check("game.one",a.game.one,b.game.one);
    check("game.tenth",a.game.tenth,b.game.tenth);
    check("game.meanMs",a.game.meanMs,b.game.meanMs);
    check("count",a.count,b.count);
    check("seconds",a.seconds,b.seconds);
    check("average",a.average,b.average);
    check("worstMs",a.worstMs,b.worstMs);
    for(int k=0;k<120;++k)check("peaks",a.peaks[k],b.peaks[k],k);
}

double median(Times t){
    std::sort(t.begin(),t.end());
    return t[rounds/2];
}

size_t measure(const Trace& t,bool full){
    Times oldTimes{},newTimes{};
    std::vector<legacy::Reading> oldData(t.cuts.size());
    std::vector<fl::Reading> newData(t.cuts.size());
    for(int round=0;round<rounds;++round){
        auto before=[&](){oldTimes[round]=replay<legacy::Stats>(t,full,oldData);};
        auto after=[&](){newTimes[round]=replay<fl::Stats>(t,full,newData);};
        if(round%2){after();before();}else{before();after();}
        for(size_t i=0;i<t.cuts.size();++i)compare(t,full,round,i,oldData[i],newData[i]);
    }
    double a=median(oldTimes),b=median(newTimes);
    std::printf("%4d   %4d   %4d   %-5s   %7zu   %10.2f   %10.2f   %+7.2f%%\n",
        t.hz,t.window,t.refresh,full?"panel":"HUD",t.cuts.back()-t.cuts.front(),a,b,(1-b/a)*100.);
    return t.cuts.size()*rounds;
}
}

int main(){
    SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
    std::printf("Baseline: %s\n",baseline);
    std::printf("Synthetic one-second window, %d alternating rounds, median elapsed us per trace second, "
                "%d measured seconds after filling window.\n",rounds,measuredSeconds);
    std::puts("Stats only, no ETW, sensors, drawing, or game FPS measurement.");
    std::puts("  Hz   win_s     ms   view     frames     old_us/s     new_us/s     saved");
    size_t checks=0;
    for(int hz:{240,500})for(int refresh:{1000,100}){
        Trace t(hz,hz==240?120:300,refresh);
        checks+=measure(t,true);
        checks+=measure(t,false);
    }
    std::printf("PASS: %zu snapshot pairs matched exactly, including all 120 peak bins.\n",checks);
}
