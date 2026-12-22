#include "frame_channels.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>
using namespace fl;

constexpr DWORD pid=47,thread=13;
constexpr uint64_t hz=1000000,chain=982;
constexpr FrameOptions all{true,true,true,true};

static void schema(){
    // TraceLogging metadata: length + flags + event name + scalar fields.
    auto metadata=[](const char* name,int width){
        std::string bytes(3,0);
        bytes.append(name).push_back(0);
        if(width){
            bytes.append("Marker").push_back(0);bytes.push_back(8);
            bytes.append("FrameID").push_back(0);bytes.push_back(char(width));
        }
        bytes[0]=char(bytes.size());return bytes;
    };
    auto raw=metadata("PCLStatsEvent",10);
    assert(raw.size()==34);
    uint32_t payload[]{4,3,1};
    Submission s{};
    assert(pcl::decode(raw,payload,12,s)&&s.kind==EventKind::Native&&s.chain==0x100000003ull);
    assert(!pcl::decode(raw,payload,8,s));
    assert(!pcl::decode(raw.substr(0,33),payload,12,s));
    assert(!pcl::decode(metadata("OtherEvent",10),payload,12,s));
    assert(!pcl::decode(metadata("PCLStatsEvent",9),payload,12,s));
    assert(pcl::decode(metadata("ReflexStatsEvent",8),payload,8,s)&&s.chain==3);
    for(auto type:{1,2,3,6,7,9,11,12,100}){
        payload[0]=type;assert(!pcl::decode(raw,payload,12,s));
    }
    for(auto name:{"PCLStatsInput","ReflexStatsInput"})
        assert(pcl::decode(metadata(name,0),nullptr,0,s)&&s.kind==EventKind::Input);
    EVENT_RECORD record{};EVENT_HEADER_EXTENDED_DATA_ITEM ext{};
    ext.ExtType=EVENT_HEADER_EXT_TYPE_EVENT_SCHEMA_TL;ext.DataPtr=uintptr_t(raw.data());ext.DataSize=USHORT(raw.size());
    record.ExtendedData=&ext;record.ExtendedDataCount=1;
    record.EventHeader.ProcessId=pid;record.EventHeader.ThreadId=thread;record.EventHeader.TimeStamp.QuadPart=80000;
    record.UserData=payload;record.UserDataLength=12;
    pcl::Queue q;
    for(auto mode:{MarkerMode::Off,MarkerMode::Native,MarkerMode::Game,MarkerMode::Pc}){
        q.select(mode);
        for(auto type:{0,4,5,8,11}){payload[0]=type;q.receive(&q,&record);}
        int count=0;
        q.drain([&](const Submission& event){
            ++count;
            if(mode==MarkerMode::Native)assert(event.kind==EventKind::Native);
            if(mode==MarkerMode::Game)assert(event.kind==EventKind::Native||event.kind==EventKind::Simulation);
        });
        assert(count==(mode==MarkerMode::Off?0:mode==MarkerMode::Native?1:mode==MarkerMode::Game?2:4));
        q.drain([](const Submission&){assert(false);});
    }
    for(auto type:{0,4,5,8,11}){payload[0]=type;q.receive(&q,&record);}
    EventKind expected[]={EventKind::Simulation,EventKind::Native,EventKind::PresentEnd,EventKind::Ping};
    int n=0;
    q.drain([&](const Submission& e){
        assert(n<4&&e.pid==pid&&e.thread==thread&&e.time==80000&&e.kind==expected[n]&&e.chain==0x100000003ull);
        ++n;
    });
    assert(n==4);
    payload[0]=4;
    for(int i=0;i<8200;++i)q.receive(&q,&record);
    bool gap=false;
    q.drain([&](const Submission& e){if(e.kind==EventKind::LostMarkers)gap=true;else assert(gap);});
    assert(gap);
}
static Submission show(uint64_t start,int extra=0,DWORD tid=thread){
    return {pid,chain,start+14000+extra,false,EventKind::Shown,tid,start+8100+extra};
}
static void send(FrameChannels& c,uint64_t start,uint64_t id,bool input=false){
    if(input)c.receive({pid,0,start-2000,false,EventKind::Input,9});
    c.receive({pid,id,start,false,EventKind::Simulation,9});
    if(input)c.receive({pid,id,start+100,false,EventKind::Ping,9});
    c.receive({pid,id,start+8000,false,EventKind::Native,thread});
    c.receive({pid,id,start+8100,false,EventKind::Native,thread}); // duplicate
    c.receive({pid,id,start+8300,false,EventKind::PresentEnd,thread});
}
static void closeTo(double a,double b){assert(std::abs(a-b)<1e-8);}
static void empty(FrameDetails d){assert(!d.nativeMs&&!d.displayMs&&!d.gameMs&&!d.pcMs);}
static void streams(){
    FrameChannels c;c.begin(pid,hz,10000,all);c.bind(chain);
    send(c,500,77);c.receive(show(500));
    c.receive({pid+1,77,30000,false,EventKind::Native,thread});
    empty(c.read(35000));
    for(unsigned i=0;i<80;++i){
        uint64_t start=50000+i*20000;
        send(c,start,0x100000001ull+i,i%10==0);
        auto other=show(start,1000);other.chain=0;
        c.receive(other);c.receive(show(start));c.receive(show(start,10000));
        c.settle(start+26000);
    }
    auto d=c.read(1700000);
    closeTo(d.nativeMs,20);closeTo(d.displayMs,10); // 50 native, 100 displayed
    closeTo(d.gameMs,8);closeTo(d.pcMs,16);
    c.select({true,false,true,false});d=c.read(1700000);
    closeTo(d.nativeMs,20);closeTo(d.gameMs,8);
    assert(!d.displayMs&&!d.pcMs&&!c.wantsDisplay(1700000));
    c.select(all);d=c.read(1700000);
    assert(!d.displayMs&&!d.pcMs&&d.nativeMs&&d.gameMs);
    empty(c.read(3800000));
    c.bind(chain+1);empty(c.read(1700000));
    c.begin(pid,hz,1,all);c.bind(chain);
    send(c,50000,1);send(c,70000,2);
    c.receive(show(50000));c.receive(show(70000));
    d=c.read(90000);
    closeTo(d.nativeMs,20);closeTo(d.displayMs,20);closeTo(d.gameMs,8);closeTo(d.pcMs,0);
    c.receive({0,0,0,true,EventKind::LostMarkers});
    d=c.read(90000);
    assert(!d.gameMs&&!d.nativeMs&&!d.pcMs&&d.displayMs);
    auto gap=show(70000);gap.gap=true;c.receive(gap);empty(c.read(90000));
    c.begin(pid,hz,1,{});c.bind(chain);send(c,50000,1,true);send(c,70000,2);
    c.receive(show(50000));c.receive(show(70000));
    assert(!c.wantsDisplay(80000));empty(c.read(95000));
}
static void matching(){
    FrameChannels c;
    FrameOptions pc{false,false,false,true};
    c.begin(pid,hz,1,pc);c.bind(chain);
    assert(!c.wantsDisplay(1000));
    send(c,50000,0,true);
    assert(c.wantsDisplay(51000)&&!c.wantsDisplay(5100000));
    c.receive(show(50000,0,thread+1));empty(c.read(80000));
    c.receive(show(50000,1500));empty(c.read(80000)); // outside the marked call
    c.begin(pid,hz,1,pc);c.bind(chain);
    send(c,50000,1,true);send(c,70000,2);
    c.receive(show(70000));closeTo(c.read(90000).pcMs,36); // dropped tagged frame
    c.begin(pid,hz,1,pc);c.bind(chain);
    send(c,50000,1,true);c.receive(show(50000));
    c.receive(show(70000));c.settle(85000); // display trace runs ahead
    send(c,70000,2);
    closeTo(c.read(90000).pcMs,16);
    c.begin(pid,hz,1,{false,true,false,false});c.bind(chain);
    assert(c.wantsDisplay(1));
    c.receive(show(50000));c.receive(show(60000));c.receive(show(60000));
    auto d=c.read(90000);closeTo(d.displayMs,10);assert(!d.nativeMs&&!d.gameMs&&!d.pcMs);
    c.receive(show(4000000));empty(c.read(4100000));
    c.begin(pid,hz,1,{true,false,false,false});c.bind(chain);
    c.receive({pid,1,50000,false,EventKind::Native,thread});
    c.receive({pid,2,60000,false,EventKind::Native,thread});
    d=c.read(70000);closeTo(d.nativeMs,10);assert(!d.displayMs&&!d.pcMs&&!d.gameMs&&!c.wantsDisplay(70000));
}
static void delivery(){
    FrameChannels c;c.begin(pid,hz,1,all);c.bind(chain);
    send(c,50000,1,true);send(c,70000,2);
    c.receive(show(50000));c.receive(show(70000));
    c.settle(2700000);
    auto d=c.read(2750000);
    closeTo(d.nativeMs,20);closeTo(d.displayMs,20);closeTo(d.gameMs,8);closeTo(d.pcMs,16);
    c.settle(3800000);
    send(c,90000,3);c.settle(4600000);
    d=c.read(4750000);
    closeTo(d.nativeMs,20);closeTo(d.gameMs,8);
    assert(!d.displayMs&&!d.pcMs); // fresh markers do not extend other channels
    c.settle(6800000);empty(c.read(6800001));
}
int main(){
    schema();streams();matching();delivery();
    std::puts("Frame channels: TraceLogging schemas, native vs displayed 1x/2x, matching, gaps, expiry and absent signals passed.");
}
