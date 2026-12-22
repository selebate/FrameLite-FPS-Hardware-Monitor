#pragma once

#include <windows.h>
#include <evntcons.h>
#include <atomic>
#include "frame_options.h"
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string_view>
#include <vector>

namespace fl {
// Only Submit is fed to PresentFrames or the CSV. A marker uses chain for
// its full frame ID. Shown carries both the display and submit timestamps.
enum class EventKind : uint8_t { Submit, Simulation, Native, PresentEnd, Ping, Input, Shown, LostMarkers };
struct Submission {
    DWORD pid;
    uint64_t chain,time;
    bool gap;
    EventKind kind=EventKind::Submit;
    DWORD thread=0;
    uint64_t submit=0;
};
namespace pcl {
inline constexpr GUID provider{0x0d216f06,0x82a6,0x4d49,{0xbc,0x4f,0x8f,0x38,0xae,0x56,0xef,0xab}};

// Reflex/Streamline emits self-describing TraceLogging events. Event ID alone
// is not unique. Check schema and payload together, including the field widths,
// without TDH lookups or per-event allocation on the capture thread.
inline bool decode(std::string_view schema,const void* data,size_t bytes,Submission& out){
    if(schema.size()<4)return false;
    uint16_t length=0;
    std::memcpy(&length,schema.data(),sizeof(length));
    if(length!=schema.size())return false;
    schema.remove_prefix(2);
    for(int i=0;;++i){
        if(schema.empty()||i==4)return false;
        auto tag=uint8_t(schema.front());schema.remove_prefix(1);
        if(!(tag&0x80))break;
    }
    const auto end=schema.find('\0');
    if(end==schema.npos)return false;
    auto name=schema.substr(0,end);schema.remove_prefix(end+1);
    if(name=="PCLStatsInput"||name=="ReflexStatsInput"){
        out.kind=EventKind::Input;out.chain=0;
        return true;
    }
    if(name!="PCLStatsEvent"&&name!="ReflexStatsEvent")return false;
    // TraceLogging scalar types UINT32 (8) and UINT64 (10).
    constexpr char fields[]="Marker\0\x08" "FrameID\0";
    if(!data||schema.size()!=sizeof(fields)||std::memcmp(schema.data(),fields,sizeof(fields)-1))return false;
    const int width=schema.back()==10?8:schema.back()==8?4:0;
    if(!width||bytes!=4u+unsigned(width))return false;
    uint32_t marker=0;
    std::memcpy(&marker,data,4);
    switch(marker){
        case 0:out.kind=EventKind::Simulation;break;
        case 4:out.kind=EventKind::Native;break;
        case 5:out.kind=EventKind::PresentEnd;break;
        case 8:out.kind=EventKind::Ping;break;
        default:return false; // e.g. out-of-band generated presents
    }
    out.chain=0;
    std::memcpy(&out.chain,static_cast<const char*>(data)+4,width);
    return true;
}

class Queue {
    std::mutex lock_;
    std::atomic<MarkerMode> mode_{MarkerMode::Off};
    std::atomic<bool> ready_{false};
    std::vector<Submission> pending_,batch_;
    static constexpr size_t bound=8192;
    bool overflow_=false;
public:
    void select(MarkerMode mode){mode_.store(mode,std::memory_order_relaxed);}
    static void receive(void* context,EVENT_RECORD* record){
        auto& self=*static_cast<Queue*>(context);
        const auto mode=self.mode_.load(std::memory_order_relaxed);
        if(mode==MarkerMode::Off)return;
        const auto& h=record->EventHeader;
        if(!h.ProcessId||h.TimeStamp.QuadPart<=0||!record->ExtendedData)return;
        for(USHORT i=0;i<record->ExtendedDataCount;++i){
            const auto& d=record->ExtendedData[i];
            if(d.ExtType!=EVENT_HEADER_EXT_TYPE_EVENT_SCHEMA_TL||!d.DataPtr)continue;
            Submission item{h.ProcessId,0,uint64_t(h.TimeStamp.QuadPart),false,EventKind::Input,h.ThreadId};
            if(decode({reinterpret_cast<const char*>(uintptr_t(d.DataPtr)),d.DataSize},
                      record->UserData,record->UserDataLength,item)){
                // Frame cadence needs PresentStart only. Don't enqueue
                // timing, ping or input data until that metric is requested.
                if(mode!=MarkerMode::Pc&&item.kind!=EventKind::Native&&
                   !(mode==MarkerMode::Game&&item.kind==EventKind::Simulation))return;
                std::lock_guard<std::mutex> guard(self.lock_);
                if(self.pending_.size()>=bound){self.pending_.clear();self.overflow_=true;}
                self.pending_.push_back(item);
                self.ready_.store(true,std::memory_order_release);
            }
            break;
        }
    }
    template<class F> void drain(F callback){
        if(!ready_.load(std::memory_order_acquire))return;
        bool gap;
        {
            std::lock_guard<std::mutex> guard(lock_);
            batch_.clear();
            batch_.swap(pending_);
            gap=overflow_;overflow_=false;
            ready_.store(false,std::memory_order_relaxed);
        }
        if(gap)callback(Submission{0,0,0,true,EventKind::LostMarkers});
        for(const auto& s:batch_)callback(s);
    }
};
} // namespace pcl
} // namespace fl
