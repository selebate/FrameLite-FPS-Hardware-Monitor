#pragma once
namespace fl {

struct FrameOptions {
    bool nativeRate=false,displayRate=false,gameLatency=false,pcLatency=false;
    bool markers()const{return nativeRate||gameLatency||pcLatency;}
    bool any()const{return markers()||displayRate;}
    bool operator==(const FrameOptions& o)const{
        return nativeRate==o.nativeRate&&displayRate==o.displayRate&&
               gameLatency==o.gameLatency&&pcLatency==o.pcLatency;
    }
};

// Zero denotes a missing measurement. No fixed frame-generation multiplier
// or inferred input timestamp is used for these metrics.
struct FrameDetails {
    double nativeMs=0,displayMs=0,gameMs=0,pcMs=0;
};
}
