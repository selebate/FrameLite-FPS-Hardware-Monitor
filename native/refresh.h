#pragma once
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
    unsigned display() const {return displayMs?displayMs:defaultMs;}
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
               "\r\nHardwareMs="+std::to_string(hardwareMs)+"\r\n";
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
           PickSource, Stop, Access, Period60, Period120, Period300, CancelRates, ApplyRates, ExportNow, RateControls };
    static constexpr unsigned rates[PresetCount]={100,250,500,1000,2000,5000,250,500,1000,2000,3000,5000};
    bool open=false;
    int hover=-1,focus=-1,pressed=-1;
    int source=0,period=1;
    std::wstring frame,hardware;
    void begin(const RefreshPrefs& saved,int savedSource=0,int savedPeriod=1){
        *this=RefreshPanel{};
        open=true;source=savedSource;period=savedPeriod;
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
        return {ms==RefreshPrefs::defaultMs?0:ms,value(1)};
    }
    bool changed(const RefreshPrefs& saved,int savedSource,int savedPeriod) const {
        return value(0)!=saved.display()||value(1)!=saved.hardwareMs||
               period!=savedPeriod||source!=savedSource;
    }
    void choose(int id){
        if(id==ResetRates)frame=hardware=std::to_wstring(RefreshPrefs::defaultMs);
        else if(id>=DisplayFirst&&id<HardwareFirst)frame=std::to_wstring(rates[id]);
        else if(id>=HardwareFirst&&id<PresetCount)hardware=std::to_wstring(rates[id]);
        else if(id>=Period60&&id<=Period300)period=id-Period60;
    }
    static constexpr bool enabled(int id,bool collecting){
        if(id==PickSource)return !collecting;
        if(id==Stop)return collecting;
        return id>=0&&id<RateControls;
    }
    static constexpr RateBox field(int row){return {725,456+96*row,100,34};}
    static constexpr RateBox box(int id){
        if(id>=DisplayFirst&&id<PresetCount)return {249+(id%6)*73,456+96*(id/6),66,34};
        switch(id){
        case ExportNow:  return {741,74,134,36};
        case ResetRates: return {744,388,120,30};
        case CancelRates:return {642,650,102,34};
        case ApplyRates: return {752,650,122,34};
        case PickSource: return {647,176,210,34};
        case Stop:       return {527,176,102,34};
        case Access:     return {741,244,116,34};
        case Period60:case Period120:case Period300:
            return {557+102*(id-Period60),312,96,34};
        default:return {};
        }
    }
    static int hit(int x,int y){
        for(int i=0;i<RateControls;++i)if(box(i).contains(x,y))return i;
        return -1;
    }
};
} // namespace fl
