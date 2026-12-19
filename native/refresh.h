#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>

namespace fl {
// Display cadence and sensor acquisition are independent of the frame source.
struct RefreshPrefs {
    static constexpr unsigned minDisplay=100, minHardware=250, maximum=60000;
    static constexpr unsigned defaultMs=1000;
    unsigned displayMs=0; // Existing files use zero for the default display cadence.
    unsigned hardwareMs=defaultMs;
    unsigned lowSeconds=1;
    static constexpr unsigned lowOptions[]={1,10,30,60};
    unsigned display() const {return displayMs?displayMs:defaultMs;}
    // Standby is a runtime policy, never written into the user's preferences.
    unsigned hardwarePeriod(bool idleHome)const{
        return idleHome&&hardwareMs<5000u?5000u:hardwareMs;
    }
    static constexpr unsigned pumpPeriod(unsigned normal,bool idleHome,bool exporting,bool candidate){
        // Check the next foreground candidate just after the 350 ms debounce.
        return !idleHome||exporting?normal:candidate?360u:500u;
    }
    template<class Char>
    static unsigned parse(std::basic_string_view<Char> value,unsigned minValue){
        if(value.empty()||value.size()>5)return 0;
        unsigned ms=0;
        for(auto c:value){
            if(c<'0'||c>'9')return 0;
            ms=10*ms+unsigned(c-'0');
        }
        return ms>=minValue&&ms<=maximum?ms:0;
    }
    bool decodeLine(std::string_view row){
        if(row.substr(0,11)=="LowSeconds="){
            auto sec=parse(row.substr(11),1);
            lowSeconds=1;
            for(auto option:lowOptions)if(option==sec)lowSeconds=sec;
            return true;
        }
        if(row.substr(0,10)=="DisplayMs="){
            displayMs=parse(row.substr(10),minDisplay);return true;
        }
        if(row.substr(0,11)=="HardwareMs="){
            auto ms=parse(row.substr(11),minHardware);hardwareMs=ms?ms:defaultMs;return true;
        }
        return false;
    }
    std::string encode() const{
        return "\r\n[Refresh]\r\nDisplayMs="+std::to_string(displayMs)+
               "\r\nHardwareMs="+std::to_string(hardwareMs)+"\r\nLowSeconds="+std::to_string(lowSeconds)+"\r\n";
    }
};

// Keep phase against the previous deadline. A delayed UI tick never triggers
// several refreshes in a row to catch up with intervals that have already passed.
inline uint64_t nextRefresh(uint64_t previous,uint64_t now,unsigned interval){
    if(!previous||previous>now)return now+interval;
    return now+(interval-(now-previous)%interval);
}

struct RateBox {
    int x,y,w,h;
    bool contains(int px,int py) const {return px>=x&&px<x+w&&py>=y&&py<y+h;}
};
struct RefreshPanel {
    enum { DisplayFirst=0, HardwareFirst=6, PresetCount=12, ResetRates=PresetCount,
           PickSource, Stop, Access, Low1, Low10, Low30, Low60, Period60, Period120, Period300, CancelRates, ApplyRates, ExportNow, Sources, RateControls };
    static constexpr unsigned rates[PresetCount]={100,250,500,1000,2000,5000,250,500,1000,2000,3000,5000};
    bool open=false;
    int hover=-1,focus=-1,pressed=-1;
    int source=0,period=1;
    unsigned lowSeconds=1;
    std::wstring frame,hardware;
    void begin(const RefreshPrefs& saved,int savedSource=0,int savedPeriod=1){
        *this=RefreshPanel{};
        open=true;source=savedSource;period=savedPeriod;lowSeconds=saved.lowSeconds;
        frame=std::to_wstring(saved.display());
        hardware=std::to_wstring(saved.hardwareMs);
    }
    unsigned value(int row) const{
        return row==0?RefreshPrefs::parse<wchar_t>(frame,RefreshPrefs::minDisplay)
                     :RefreshPrefs::parse<wchar_t>(hardware,RefreshPrefs::minHardware);
    }
    bool valid() const{return value(0)&&value(1);}
    RefreshPrefs result() const{
        const auto ms=value(0);
        return {ms==RefreshPrefs::defaultMs?0:ms,value(1),lowSeconds};
    }
    bool changed(const RefreshPrefs& saved,int savedSource,int savedPeriod) const {
        return value(0)!=saved.display()||value(1)!=saved.hardwareMs||
               lowSeconds!=saved.lowSeconds||period!=savedPeriod||source!=savedSource;
    }
    void choose(int id){
        if(id==ResetRates)frame=hardware=std::to_wstring(RefreshPrefs::defaultMs);
        else if(id>=DisplayFirst&&id<HardwareFirst)frame=std::to_wstring(rates[id]);
        else if(id>=HardwareFirst&&id<PresetCount)hardware=std::to_wstring(rates[id]);
        else if(id>=Period60&&id<=Period300)period=id-Period60;
        else if(id>=Low1&&id<=Low60)lowSeconds=RefreshPrefs::lowOptions[id-Low1];
    }
    static constexpr bool enabled(int id,bool collecting){
        if(id==PickSource)return !collecting;
        if(id==Stop)return collecting;
        return id>=0&&id<RateControls;
    }
    // All control rectangles, including the native EDITs, share this layout
    // with the painted cards. Keep substantial controls at their native size.
    static constexpr RateBox card(int which,int w=900,int h=700){
        constexpr int margin=25,top=124,gap=18,bottom=83;
        int width=w-2*margin,height=h-top-bottom;
        if(w>=1200){
            int left=(width-gap)/2;
            return which?RateBox{margin+left+gap,top,width-gap-left,height}:
                         RateBox{margin,top,left,height};
        }
        int upper=(height-gap+3)/2;
        return which?RateBox{margin,top+upper+gap,width,height-upper-gap}:
                     RateBox{margin,top,width,upper};
    }
    static constexpr int heading(int which,int w,int h){
        return which||card(0,w,h).h>=350?44:35;
    }
    static constexpr int center(int which,int row,int w,int h){
        auto b=card(which,w,h);
        int head=heading(which,w,h);
        return b.y+head+(b.h-head)*(row*2+1)/(which?4:8);
    }
    static constexpr bool stacked(int which,int w,int h){
        return card(which,w,h).h>=(which?350:410);
    }
    static constexpr RateBox field(int row,int w=900,int h=700){
        auto b=card(1,w,h);
        int offset=stacked(1,w,h)?11:b.w<820?0:-17;
        return {b.x+b.w-150,center(1,row,w,h)+offset,100,34};
    }
    static constexpr RateBox box(int id,int w=900,int h=700){
        auto timing=card(1,w,h);
        if(id>=DisplayFirst&&id<PresetCount){
            auto edit=field(id/6,w,h);
            if(timing.w>=820&&!stacked(1,w,h))
                return {edit.x-476+(id%6)*73,edit.y,66,34};
            int x=timing.x+20;
            int step=(edit.x-x-18)/6;
            return {x+(id%6)*step,edit.y,step-5,34};
        }
        auto capture=card(0,w,h);
        bool stack=stacked(0,w,h);
        int left=capture.x+20,right=capture.x+capture.w-18;
        int row=id==Access?1:id>=Low1&&id<=Low60?2:id>=Period60&&id<=Period300?3:0;
        int y=center(0,row,w,h)+(stack?10:-17);
        switch(id){
        case ExportNow:  return {w-159,74,134,36};
        case Sources:    return {capture.x+capture.w-131,capture.y+(heading(0,w,h)-30)/2,120,30};
        case ResetRates: return {timing.x+timing.w-131,timing.y+7,120,30};
        case CancelRates:return {w-258,h-50,102,34};
        case ApplyRates: return {w-148,h-50,122,34};
        case PickSource: return {stack?left:right-210,y,stack?268:210,34};
        case Stop:       return {stack?left+280:right-330,y,102,34};
        case Access:     return {stack?left:right-116,y,116,34};
        case Low1:case Low10:case Low30:case Low60:{
            int step=stack?std::min(117,(right-left)/4):77;
            return {(stack?left:right-302)+(id-Low1)*step,y,step-6,34};
        }
        case Period60:case Period120:case Period300:{
            int step=stack?std::min(156,(right-left)/3):102;
            return {(stack?left:right-300)+(id-Period60)*step,y,step-6,34};
        }
        default:return {};
        }
    }
    static int hit(int x,int y,int w=900,int h=700){
        for(int i=0;i<RateControls;++i)if(box(i,w,h).contains(x,y))return i;
        return -1;
    }
};
} // namespace fl
