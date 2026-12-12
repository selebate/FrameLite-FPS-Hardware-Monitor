#include "sensor_editor.h"
#include "hardware.h"
#include <cstdio>
#include <cstdlib>
using namespace fl;
static void check(bool ok,const char* label) {
    if(!ok){std::fprintf(stderr,"Failed: %s\n",label);std::exit(1);}
}
using E=SensorEditor;

// Validate both ends of each hit rectangle, including the final partially
// populated row. Moving to a new column count must not leave a stale slot.
static void checkSlots(const E& e) {
    const int n=int(e.draft.frames.size());
    for(int j=0;j<n+e.shown();++j) {
        const bool frame=j<n;
        const int slot=frame?E::Right+j:E::HardwareRight+j-n;
        auto b=e.box(slot);
        check(b.w>0&&b.h>0&&b.x>=415&&b.x+b.w<=855&&b.y>=182&&b.y+b.h<=395,"preview bounds");
        check(e.hit(b.x,b.y)==slot&&e.hit(b.x+b.w-1,b.y+b.h-1)==slot,"preview hit test");
        check(e.pos(slot)==(frame?j:e.first+j-n),"preview index");
    }
    if(e.slot()>=0)check(e.enabled(e.slot())&&e.pos(e.slot())==e.active,"selected preview slot");
}

static void frameChoices(const SensorPrefs& p) {
    E e;e.begin(p);
    check(e.group==E::AllTab&&e.isFrame()&&e.count()==4&&e.draft.frames==p.frames,"starts in all with FPS selected");
    check(e.matched==int(FrameCount)+int(SensorCount)&&e.available()==E::Rows,"entire catalogue");
    check(e.slot()==E::Right&&e.hit(470,201)==E::Right&&e.hit(580,201)==E::Right+1,"frame preview columns");
    checkSlots(e);
    e.change(e.FramesTab);
    check(e.available()==FrameCount&&e.preview()==0,"disabled hardware not polled on frame page");
    e.change(e.Clear);
    check(!e.draft.hasOverlay()&&e.count()==0&&e.draft.order==p.order,"all FPS off, hardware retained");
    auto zero=SensorPrefs::decode(e.draft.encode());
    check(zero.frames.empty()&&!zero.enabled&&!zero.hudWidth()&&!zero.hudHeight(),"empty frame set survives load");
    zero.enabled=true;
    check(zero.hasOverlay()&&zero.hudHeight()==114&&zero.frameHeight()==0,"hardware-only");
    e.change(e.Left+Fps01);e.change(e.Left+FpsNow);e.change(e.Up);
    e.change(e.Left+FrameMs);
    check(e.draft.frames==std::vector<FrameId>{FpsNow,Fps01,FrameMs},"FPS ordering");
    auto custom=SensorPrefs::decode(e.draft.encode());
    check(!custom.enabled&&custom.frames==e.draft.frames&&custom.hudHeight()==36,"FPS independent of hardware");
    e.change(e.Left+Fps1);e.change(e.Left+LongestMs);e.change(e.Left+FpsAverage);
    check(e.count()==6&&e.draft.frameHeight()==60&&e.draft.frameCols()==3,"two rows");
    checkSlots(e);
    for(int i=0;i<6;++i)e.change(e.Remove);
    check(e.count()==0&&e.active==0&&!e.enabled(e.Remove),"remove all");
    e.change(e.Defaults);
    check(!e.changed(p),"defaults restored");
}

static void catalogue(const SensorPrefs& p) {
    E e;e.begin(p);
    check(e.preview()==(bit(GpuLoad)|bit(GpuTemp)|bit(GpuWatts)|bit(VramUsed)|bit(GpuFreq)),
          "all page samples only visible devices when hardware disabled");
    e.change(e.NextList);
    check(e.offset==E::Rows&&e.first==0,"left scroll independent");
    e.change(e.PrevList);
    check(!e.offset&&!e.enabled(e.PrevList),"return to catalogue start");
    e.change(e.CpuTab);
    e.filter(L" gPu.MeMTeMp ");
    check(e.group==E::AllTab&&!e.offset&&e.available()==1&&e.id(0)==VramTemp,"search ignores case and whitespace");
    check(e.preview()==bit(VramTemp)&&e.hit(75,236)==E::Left&&e.hit(75,272)==-1,"filtered preview and hit");
    e.filter(L"显 存温度");
    e.change(e.Left);
    check(e.draft.enabled&&e.draft.order[4]==VramTemp&&e.active==4&&e.changed(p),"adding hardware auto-enables it");
    e.change(e.Up);e.change(e.Two);
    check(e.draft.columns==2&&e.draft.order[3]==VramTemp&&e.draft.order[6]==RamUsed,"reorder while filtered");
    checkSlots(e);
    e.filter(L"核心 16 有效");
    check(e.available()==1&&e.id(0)==EffectiveLast,"per-core search");
    e.filter(L"no-such-device");
    check(e.available()==0&&e.hit(75,236)<0&&e.preview()==e.draft.mask(),"empty search retains selected hardware");
    e.change(e.SelectedTab);
    check(e.query.empty()&&e.available()==11&&e.matched==11,"selected catalogue");
    for(int i=0;i<e.available();++i)check(e.checked(e.key(i)),"selected contains unchecked row");
    e.change(e.Left);
    check(e.matched==10&&!e.draft.frameVisible(FpsNow)&&e.isFrame(),"deselecting rebuilds selected catalogue");
    const auto savedFrames=e.draft.frames;
    e.change(e.HardwareRight+1);
    check(!e.isFrame()&&e.active==1,"switch from frame to hardware preview");
    e.moveTo(0);
    check(e.draft.frames==savedFrames&&e.draft.order.front()==GpuTemp,"hardware drag preserves frame order");
    const auto sensors=e.draft.order;
    e.change(e.Right+1);e.moveTo(0);
    check(e.isFrame()&&e.draft.frames.front()==Fps01&&e.draft.order==sensors,"frame drag preserves hardware order");
    e.change(e.Hardware);
    check(!e.draft.hasHardware()&&!e.shown()&&e.draft.order==sensors,"master switch preserves hidden choices");
    e.begin(p);
    check(!e.changed(p)&&e.query.empty()&&e.group==E::AllTab,"cancel restores original preferences");
}

static SensorPrefs allHardware(const SensorPrefs& p) {
    E e;e.begin(p);
    e.change(e.CpuTab);
    e.change(e.Clear);
    check(e.enabled(e.Enable)&&!e.count()&&!e.enabled(e.Hardware)&&!e.enabled(e.Clear),"can save frame-only display");
    check(e.draft.frames==p.frames&&!e.draft.enabled,"clear hardware keeps frame order");
    for(int group:{E::CpuTab,E::RamTab,E::GpuTab}){
        e.change(group);
        int visited=0;
        for(;;) {
            // The final page clamps to the last full screen, which may overlap
            // the previous page. Select each catalogue entry exactly once.
            for(int i=visited-e.offset;i<e.available();++i) {
                int id=e.hit(75,E::Top+i*E::Step+8);
                check(id==E::Left+i,"left hit test");
                check((e.preview()&bit(e.id(i)))!=0,"visible page preview");
                check(e.draft.index(e.id(i))<0,"distinct catalogue row");
                e.change(id);
                ++visited;
            }
            if(!e.enabled(E::NextList))break;
            e.change(E::NextList);
        }
        check(visited==e.matched,"all category rows visited");
    }
    check(e.count()==SensorCount&&e.draft.mask()==allSensors&&e.draft.enabled,"all items");
    e.change(e.Two);
    e.change(e.Hardware);
    check(e.draft.hudHeight()==36&&!e.enabled(e.Remove)&&!e.shown(),"disabled compact HUD");
    e.change(e.Hardware);
    check(e.draft.rows()==31&&e.draft.hudHeight()>=390,"tall layout");
    checkSlots(e);
    // A drop on another device moves the full block, including wrapped rows.
    e.moveTo(0);
    check(e.draft.order[0]==GpuLoad&&e.draft.order[8]==VramTemp&&e.active==8,"whole GPU group first");
    e.moveTo(0);check(e.draft.order[0]==VramTemp,"move first within GPU");
    e.change(e.Down);check(e.draft.order[1]==VramTemp,"move down");
    e.change(e.Up);e.change(e.Remove);check(e.count()==SensorCount-1&&e.draft.order[0]==GpuLoad,"remove");
    e.change(e.NextPage);
    check(e.first>0&&e.offset==0&&e.shown()==e.hwRows()*e.cols(),"preview scroll independent");
    e.change(e.PrevPage);
    check(e.first==0,"preview page back");
    for(int cols=2;cols<=4;++cols){
        e.change(e.Two+cols-2);
        check(e.draft.columns==cols,"column switch");
        e.scroll(200);
        check(!e.enabled(e.NextPage)&&e.first+e.shown()==e.count(),"last page");
        checkSlots(e);
        e.scroll(-200);
        check(e.first==0&&!e.enabled(e.PrevPage),"first page");
        checkSlots(e);
    }
    return e.draft;
}

int main(int argc,char** argv) {
    SensorPrefs p;
    check(!p.enabled && p.order.size()==6,"legacy defaults");
    frameChoices(p);
    catalogue(p);
    auto old=SensorPrefs::decode("[Hardware]\nEnabled=1\nColumns=3\nOrder=gpu.usage,gpu.temp,gpu.power,gpu.memory,cpu.usage,ram.used,cpu.clock\n");
    check(old.frames==p.frames&&old.order.size()==7&&old.order.back()==CpuFreq&&old.enabled,"migrate existing 7-item selection");
    old.frames={FpsNow,Fps1,Fps01};
    old.order.insert(old.order.end(),{GpuFreq,FanSpeed,CpuWatts});
    check(old.hudWidth()==406&&old.hudHeight()==145,"three frame and ten hardware metrics");
    auto multi=SensorPrefs::decode("Metrics=low01,low01,missing,fps,ms\nShowNote=0\n");
    check(multi.frames==std::vector<FrameId>{Fps01,FpsNow,FrameMs}&&multi.encode().find("ShowNote=")==std::string::npos,"frame key validation");
    {
        auto mixed=old;
        mixed.order={GpuLoad,CpuFreq,CpuWatts,CpuLoad,GpuTemp,GpuWatts,VramUsed,RamUsed,GpuFreq,FanSpeed};
        E e;e.begin(mixed);
        check(!e.changed(mixed)&&e.draft.order==mixed.order,"viewing a legacy order never rewrites it");
        check(e.layout.rows==4&&e.layout.items[6]==CpuFreq&&e.layout.items[9]==RamUsed,"mixed saved profile");
        e.change(e.CpuTab);
        check(e.active==6&&e.slot()==E::HardwareRight+6,"CPU tab selects the first CPU");
        e.change(e.Up);
        check(e.draft.order[0]==CpuFreq&&e.draft.order[1]==CpuWatts&&e.draft.order[2]==CpuLoad&&e.draft.order[3]==GpuLoad,"promote CPU intact");
        e.change(e.Four);
        checkSlots(e);
        auto b=e.box(E::HardwareRight+2);
        check(e.hit(b.x+104,b.y+4)<0,"no hit in padding at the end of CPU row");
        e.change(e.HardwareRight+3);e.moveTo(4);
        check(e.draft.order[3]==GpuTemp&&e.draft.order[4]==GpuLoad,"move within group");
        e.change(e.Two);e.scroll(20);
        check(e.shownRows()==5&&e.first+e.shown()==10,"last preview row with group padding");
        checkSlots(e);
        e.change(e.HardwareRight+e.shown()-1);
        e.change(e.Remove);check(e.layout.rows==5&&e.draft.index(RamUsed)<0,"remove final item of group");
        checkSlots(e);
    }
    {
        E e;e.begin(old);e.locate(FrameCount+int(CpuWatts));
        check(e.group==E::CpuTab&&e.activeKey()==FrameCount+int(CpuWatts),"shortcut from overview selects CPU item");
        e.change(E::SelectedTab);
        for(int i=0;i<e.matched;++i)check(e.keys[i]==(i<3?int(e.draft.frames[i]):FrameCount+int(e.layout.items[i-3])),"selected list in HUD order");
        e.moveTo(0);
        check(e.keys[3]==FrameCount+int(CpuLoad),"group move updates selected list");
        e.locate(Fps01);
        check(e.isFrame()&&e.active==2&&e.group==E::FramesTab,"shortcut from frame metric");
        for(int i=0;i<3;++i){
            e.change(E::Compact+i);
            check(e.draft.spacing==i&&SensorPrefs::decode(e.draft.encode()).spacing==i,"spacing persistence");
            checkSlots(e);
        }
    }
    const auto all=allHardware(p);
    auto copy=SensorPrefs::decode(all.encode());
    check(copy.enabled && copy.columns==4 && copy.order==all.order,"settings roundtrip");
    auto bad=SensorPrefs::decode("Enabled=1\nColumns=0\nOrder=cpu.clock,not-real,ram.used,cpu.clock,\n");
    check(bad.columns==3 && bad.order==std::vector<SensorId>{CpuFreq,RamUsed},"unknown key and duplicate");
    const auto path=SensorPrefs::file()+L".test-"+std::to_wstring(GetCurrentProcessId());
    check(copy.save(path),"save");
    check(SensorPrefs::load(path).order==copy.order&&SensorPrefs::load(path).frames==copy.frames,"read back order");
    check(p.save(path)&&!SensorPrefs::load(path).enabled,"update master switch");
    DeleteFileW(path.c_str());
    Hardware hw;
    auto ram=hw.sample(bit(RamUsed)|bit(RamLoad));
    for(int i=0;i<SensorCount;++i)
        check(ram.data[i].valid()==(i==RamUsed||i==RamLoad),"selective sampling");
    std::puts("Settings: search, 66-item catalogue, preview ranges, drag order, compact HUD, persistence and selected-only sampling passed.");
    if(argc==2&&std::string_view(argv[1])=="--live"){
        hw.sample(allSensors);Sleep(1150);
        auto s=hw.sample(allSensors);
        std::printf("AB connected %d, HWiNFO connected %d\n",s.ab,s.hwinfo);
        for(int i=0;i<SensorCount;++i) {
            const auto& v=s.data[i];
            if(v.valid())std::printf("%-16s %.3f (source %d)\n",definitions[i].key,v.value,int(v.source));
            else std::printf("%-16s unavailable\n",definitions[i].key);
        }
        return s.data[CpuLoad].valid() && s.data[RamLoad].valid()?0:1;
    }
    return 0;
}
