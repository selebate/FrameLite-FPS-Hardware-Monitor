#pragma once
#include <algorithm>
#include <cstdint>

namespace fl {
// Update on a chart sample, never on mouse hovers or partial paint requests.
// Bins are milliseconds. Large stalls should expand the plot immediately.
class ChartAxis {
    int held_=0;
    uint64_t session_=0, lastHigh_=0;
    static int ceiling(double peak){
        constexpr int levels[]={20,40,50,100,200,500,1000,2000,5000,10000,
            20000,50000,100000,200000,500000,1000000,2000000,5000000};
        for(int level:levels)if(peak<=level)return level;
        // Even UINT32_MAX microseconds fit the final bucket.
        return levels[sizeof(levels)/sizeof(levels[0])-1];
    }
public:
    int limit(double peak)const{return std::max(held_,ceiling(peak));}
    void update(const double (&bins)[120],uint64_t now,uint64_t session){
        const double peak=*std::max_element(bins,bins+120);
        const int target=peak>0?ceiling(peak):0;
        if(session!=session_||!target||target>=held_){
            session_=session;held_=target;lastHigh_=now;
            return;
        }
        // Leave 5% headroom on the lower scale and wait out brief dips.
        // The delay is measured from the last high sample so a long user
        // refresh interval does not impose a second full interval of lag.
        const int lower=ceiling(peak*1.05);
        if(lower>=held_)lastHigh_=now;
        else if(now-lastHigh_>=2000){held_=lower;lastHigh_=now;}
    }
};
} // namespace fl
