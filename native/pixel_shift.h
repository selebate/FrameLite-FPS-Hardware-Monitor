#pragma once
#include <windows.h>
#include <algorithm>
#include <cstdint>

namespace fl {

// This state lives in the renderer, never in the saved placement. Adjacent
// points (including the wrap) differ by exactly one physical pixel.
class PixelShift {
    static constexpr POINT route_[]={
        { 0, 0},{ 1, 0},{ 2, 0},{ 2, 1},{ 2, 2},{ 1, 2},
        { 1, 1},{ 0, 1},{ 0, 2},{-1, 2},{-2, 2},{-2, 1},
        {-1, 1},{-1, 0},{-2, 0},{-2,-1},{-1,-1},{-1,-2},
        { 0,-2},{ 1,-2},{ 2,-2},{ 2,-1},{ 1,-1},{ 0,-1}
    };
    unsigned index_=0;
    uint64_t due_=0,remaining_=interval;
    // Fold the path at the edges instead of breaching the saved margins.
    static LONG axis(LONG base,LONG from,LONG to,int size,int pad,LONG delta){
        const int64_t space=int64_t(to)-from-size;
        if(space<=0)return base;
        int64_t margin=std::clamp<int64_t>(pad,0,space/2);
        int64_t lo=from+margin,hi=to-margin-size;
        if(hi<=lo)return base;
        int64_t value=int64_t(base)+delta;
        if(value<lo)value=2*lo-value;
        if(value>hi)value=2*hi-value;
        return LONG(std::clamp(value,lo,hi));
    }
public:
    static constexpr uint64_t interval=120000;
    static constexpr unsigned steps=_countof(route_);
    POINT offset()const{return route_[index_];}
    POINT position(POINT anchor,RECT screen,SIZE extent,int inset)const{
        auto d=offset();
        return {axis(anchor.x,screen.left,screen.right,extent.cx,inset,d.x),
                axis(anchor.y,screen.top,screen.bottom,extent.cy,inset,d.y)};
    }
    // Use the existing capture pump. Hidden time does not count. A late
    // wake (e.g. resume from sleep) never produces a burst of catch-up moves.
    bool advance(uint64_t now,bool enabled,bool visible){
        if(!enabled){
            if(!due_&&!index_&&remaining_==interval)return false;
            bool moved=index_!=0;
            *this={};
            return moved;
        }
        if(!visible){
            if(due_)remaining_=now<due_?due_-now:interval;
            due_=0;
            return false;
        }
        if(!due_)due_=now+remaining_;
        if(now<due_)return false;
        index_=(index_+1)%steps;
        due_=now+interval;
        return true;
    }
};
} // namespace fl
