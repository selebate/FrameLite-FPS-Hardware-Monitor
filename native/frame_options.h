#pragma once
namespace fl {

enum class MarkerMode : unsigned char { Off, Native, Game, Pc };

struct FrameOptions {
    bool nativeRate=false,displayRate=false,gameLatency=false,pcLatency=false;
    MarkerMode markerMode()const{
        return pcLatency?MarkerMode::Pc:gameLatency?MarkerMode::Game:
               nativeRate?MarkerMode::Native:MarkerMode::Off;
    }
    bool markers()const{return markerMode()!=MarkerMode::Off;}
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
