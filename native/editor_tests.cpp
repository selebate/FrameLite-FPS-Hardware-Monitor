#include "sensor_editor.h"
#include "hardware.h"
#include "chart_axis.h"
#include <cstdio>
#include <cstdlib>
using namespace fl;
static void check(bool ok,const char* label) {
    if(!ok){std::fprintf(stderr,"Failed: %s\n",label);std::exit(1);}
}
using E=SensorEditor;

static void bilingualMetrics(const SensorPrefs& p){
    E editor;
    editor.begin(p);
    Samples samples;
    auto latin=[](std::wstring_view s){
        return !s.empty()&&s.find_first_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ")!=s.npos&&
               std::none_of(s.begin(),s.end(),[](wchar_t c){return c>=0x3400&&c<=0x9fff;});
    };
    auto only=[&](const wchar_t* search,SensorId id){
        editor.filter(search);
        check(editor.matched==1&&editor.key(0)==FrameCount+int(id),"bilingual sensor search");
    };
    for(auto language:{Language::Chinese,Language::English}){
        setLanguage(language);
        only(L" vRaM    temperature",VramTemp);
        only(L"显存 温度",VramTemp);
        only(L"GPU memory clock",VramFreq);
        only(L"RAM clock",RamFreq);
        only(L"CPU power",CpuWatts);
        only(L"核心 16 有效",EffectiveLast);
        only(L"CPU core 16 effective clock",EffectiveLast);
        only(L"Core 16 frequency",CoreLast);
        only(L"cpu.usage",CpuLoad);
        editor.filter(L"RAM");
        check(editor.matched==GpuLoad-RamUsed,"RAM search excludes VRAM and frame time");
        for(auto phrase:{L"内存温度",L"RAM temp"}){
            editor.filter(phrase);
            check(editor.matched==5&&editor.id(0)==RamHot&&editor.id(4)==Dimm4,"RAM temperature group");
        }
        editor.filter(L"1% Low");
        check(editor.matched==1&&editor.key(0)==Fps1,"one percent excludes point-one percent");
        editor.filter(L"0.1% Low");
        check(editor.matched==1&&editor.key(0)==Fps01,"point-one percent");
        for(int i=0;i<FrameCount;++i){
            auto f=FrameId(i);
            editor.filter(frameName(f));
            check(std::find(editor.keys,editor.keys+editor.matched,i)!=editor.keys+editor.matched,"frame names searchable");
            if(english())check(latin(frameName(f))&&latin(frameLabel(f)),"frame translated");
        }
        for(int i=0;i<SensorCount;++i){
            auto id=SensorId(i);
            editor.filter(sensorName(id));
            check(std::find(editor.keys,editor.keys+editor.matched,FrameCount+i)!=editor.keys+editor.matched,"sensor names searchable");
            if(english())check(latin(sensorName(id))&&latin(sensorShort(id))&&latin(samples.provider(id)),"sensor and fallback translated");
        }
        check(editor.draft.encode()==p.encode(),"search does not rewrite keys, order or settings");
    }
    samples.temperatureDenied=true;
    check(latin(samples.provider(CpuTemp)),"English access hint");
    samples.data[CpuFreq]={4123,Origin::WindowsEstimate};
    check(latin(samples.provider(CpuFreq))&&samples.data[CpuFreq].display(CpuFreq)==L"≈ 4123 MHz","estimated source and unit");
    setLanguage(Language::Chinese);
    check(std::wstring_view(samples.provider(CpuTemp))==L"需管理员权限"&&
          std::wstring_view(sensorName(VramTemp))==L"显存温度","Chinese labels restored");
}

static void chartScale(){
    double bins[120]{};
    ChartAxis axis;
    auto scale=[&](double ms,uint64_t now,uint64_t session=1){
        bins[79]=ms;
        axis.update(bins,now,session);
        return axis.limit(ms);
    };
    check(scale(16.67,0)==20&&scale(24.8,100)==40,"soft ceiling and immediate expansion");
    check(scale(19.99,3200)==40&&scale(20.01,3300)==40,"no flapping across a tier boundary");
    check(scale(17,3400)==40&&scale(17,5299)==40&&scale(17,5300)==20,"delayed contraction");
    check(scale(44,5500)==50&&scale(89,5600)==100&&scale(161,5700)==200,"midrange bands");
    check(scale(4294967.295,5800)==5000000,"full uint32 frame interval remains visible");
    check(scale(10,5900,2)==20,"new capture forgets previous peak");
    check(scale(420,6000,2)==500&&scale(0,6100,2)==20,"clear resets axis");
}

static void scrollBar(const SensorPrefs& p){
    E e;e.begin(p);
    const auto b=e.thumb();
    check(b.h>0&&e.hit(b.x,b.y)==E::ScrollBar&&e.hit(E::track.x-1,b.y)==E::Left,"thumb separate from sensor");
    check(!e.beginScrollBar(b.y+b.h-1)&&e.offset==0,"grab does not jump");
    check(e.dragScrollBar(1000)&&!e.enabled(E::NextList),"thumb reaches final catalogue entry");
    check(e.thumb().y+e.thumb().h==E::track.y+E::track.h,"thumb and track bottom coincide");
    check(!e.beginScrollBar(e.thumb().y)&&e.dragScrollBar(-30)&&e.offset==0,"drag above top");
    check(e.beginScrollBar(E::track.y+E::track.h/2)&&e.offset>0&&e.enabled(E::NextList),"track click seeks");
    for(int group:{E::AllTab,E::CpuTab}){
        e.change(group);
        for(int i=0;i<=e.matched-E::Rows;++i){
            e.scrollList(i-e.offset);
            auto t=e.thumb();
            check(!e.beginScrollBar(t.y)&&!e.beginScrollBar(t.y+t.h-1)&&e.offset==i,"all grip positions stable");
        }
    }
    check(!e.changed(p)&&e.first==0,"list scroll preserves selection, order and preview");
    e.change(E::FramesTab);
    check(!e.thumb().h&&e.hit(b.x,b.y)==E::Left&&!e.dragScrollBar(500),"short catalogue has no scroll bar");
}

// Re-walk the game HUD fields for the preview slice. A hit cell includes
// any device badge before that field and the outer padding at either end.
static void checkStrip(const E& e){
    const auto& s=e.strip;
    const auto p=e.stripPage();
    const int frames=int(e.draft.frames.size());
    check(s.count==frames+(e.draft.hasHardware()?e.layout.count():0)&&
          s.start>=0&&s.start<=s.end&&s.end<=s.count,"strip viewport range");
    check(e.enabled(E::PrevPage)==(s.start>0)&&e.enabled(E::NextPage)==(s.end<s.count),"strip arrows");
    check(p.singleRow&&p.style==e.draft.style&&p.spacing==e.draft.spacing,"strip preview inherits style");
    auto scale=[&](int n){return MulDiv(n,p.style.size,13);};
    auto b=s.bar;
    check(b.w==scale(p.hudWidth())&&b.h==scale(p.hudHeight())&&b.w<=480,"strip follows game HUD size");
    int i=s.start,left=b.x;
    p.stripLayout([&](int key,int x,int width,bool chip){
        check(i<s.end,"no extra strip cells");
        int id=e.stripSlot(i);
        int expected=i<frames?int(e.draft.frames[i]):FrameCount+int(e.layout.items[i-frames]);
        check(key==expected&&e.keyAt(id)==expected&&e.pos(id)==(i<frames?i:i-frames),"strip display order");
        check(chip==(i>=frames&&(i==s.start||i==frames||
               deviceOf(e.layout.items[i-frames])!=deviceOf(e.layout.items[i-frames-1]))),"strip badge at device boundary");
        auto cell=e.box(id);
        int end=i+1==s.end?b.x+b.w:b.x+scale(x+width);
        check(cell.x==left&&cell.x+cell.w==end&&cell.w>0&&cell.y<=b.y&&
              cell.y+cell.h>=b.y+b.h,"whole strip field is selectable");
        check(e.hit(cell.x,cell.y)==id&&e.hit(end-1,cell.y+cell.h-1)==id,"strip hit edges");
        left=end;++i;
    });
    check(i==s.end&&left==b.x+b.w,"strip contains exactly the displayed fields");
    if(s.count)check(s.start<s.end&&e.hit(b.x-1,b.y)<0&&e.hit(b.x+b.w,b.y)<0,"strip excludes outer margins");
    else check(!p.hasOverlay()&&!s.overflow()&&!b.w&&!b.h,"empty strip");
    for(int id=E::Right;id<E::Limit;++id){
        int index=id<E::HardwareRight?id-E::Right:frames+id-E::HardwareRight;
        bool valid=(id>=E::HardwareRight||index<frames)&&index>=s.start&&index<s.end;
        check(e.enabled(id)==valid&&(e.box(id).w>0)==valid,"only visible strip fields accept focus");
    }
}
// Validate both ends of each hit rectangle, including the final partially
// populated row. Moving to a new column count must not leave a stale slot.
static void checkSlots(const E& e) {
    if(e.slot()>=0)check(e.enabled(e.slot())&&e.pos(e.slot())==e.active,"selected preview slot");
    if(e.draft.singleRow){checkStrip(e);return;}
    check(!e.strip.count&&!e.strip.bar.w,"grouped preview drops strip geometry");
    const int n=int(e.draft.frames.size());
    for(int j=0;j<n+e.shown();++j) {
        const bool frame=j<n;
        const int slot=frame?E::Right+j:E::HardwareRight+j-n;
        auto b=e.box(slot);
        check(b.w>0&&b.h>0&&b.x>=415&&b.x+b.w<=855&&b.y>=182&&b.y+b.h<=395,"preview bounds");
        check(e.hit(b.x,b.y)==slot&&e.hit(b.x+b.w-1,b.y+b.h-1)==slot,"preview hit test");
        check(e.pos(slot)==(frame?j:e.first+j-n),"preview index");
    }
}

static void frameChoices(const SensorPrefs& p) {
    E e;e.begin(p);
    check(e.group==E::AllTab&&e.isFrame()&&e.count()==4&&e.draft.frames==p.frames,"starts in all with FPS selected");
    check(e.matched==int(FrameCount)+int(SensorCount)&&e.available()==E::Rows,"entire catalogue");
    check(e.slot()==E::Right&&e.hit(470,201)==E::Right&&e.hit(580,201)==E::Right+1,"frame preview columns");
    checkSlots(e);
    e.change(e.FramesTab);
    check(e.available()==FrameCount&&e.preview()==0,"disabled hardware not polled on frame page");
    check(!e.enabled(E::ClearHardware)&&e.hit(80,661)<0&&e.hit(175,661)<0&&e.hit(690,661)<0,
          "no bulk frame clear or obsolete footer actions");
    e.change(E::ClearHardware);
    check(!e.changed(p)&&e.hit(806,661)==E::Back,"frame selection ignores hardware clear and can return to overview");
    for(auto f:p.frames)e.change(E::Left+int(f));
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
    check(e.preview()==0,
          "frame-only first page never polls hardware when disabled");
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
    check(!e.changed(p)&&e.query.empty()&&e.group==E::AllTab,"reopening resets transient search and selection");
}

static SensorPrefs allHardware(const SensorPrefs& p) {
    E e;e.begin(p);
    e.change(e.CpuTab);
    check(e.hit(80,661)==E::ClearHardware,"hardware-only clear is available from a hardware category");
    e.change(e.ClearHardware);
    check(e.enabled(e.Back)&&!e.count()&&!e.enabled(e.Hardware)&&!e.enabled(e.ClearHardware),"frame-only display");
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

static void stripEditor(){
    using C=HudControls;
    SensorPrefs p;
    p.enabled=true;p.columns=4;p.spacing=0;
    p.frames={FpsNow,Fps1,Fps01,FrameMs};
    p.order={GpuTemp,GpuLoad,GpuWatts,VramUsed,GpuFreq,GpuVolts,CpuTemp,CpuFreq,CpuWatts,CpuLoad,CpuVolts};
    E e;e.begin(p);
    check(e.hit(570,557)==E::SingleRow,"strip control separate from column presets");
    e.change(E::SingleRow);
    auto& strip=e.draft;
    check(e.changed(p)&&strip.singleRow&&strip.columns==4&&strip.order==p.order&&strip.frames==p.frames,
          "single row preserves the column preference and selected metrics");
    checkSlots(e);
    C& c=e.appearance;
    check(c.hit(strip,84,137)==C::Grouped&&c.hit(strip,196,137)==C::SingleRow,"appearance layout hit targets");
    for(int size:{10,13,14,24})for(int spacing=0;spacing<3;++spacing){
        strip.style.size=size;e.change(E::Compact+spacing);
        checkSlots(e);
        auto bar=C::sample(strip);
        check(C::magnifiable(strip)&&bar.h>=12&&c.hit(strip,bar.x,bar.y)==C::Drag,"wide strip stays draggable");
        int width=MulDiv(strip.hudWidth(),strip.fitDpi(144,8192,8192),96);
        for(int x=0;x<=width;x+=7){
            auto detail=C::detail(strip,width,711,x);
            check(detail.start>=0&&detail.width>0&&detail.width<=711&&detail.start+detail.width<=width&&
                  detail.start<=x&&detail.start+detail.width>=x,"magnified range contains hovered position");
        }
    }
    e.change(E::Three);
    check(!strip.singleRow&&strip.columns==3,"column selection returns to grouped");
    checkSlots(e);
    e.change(E::SingleRow);e.change(E::Defaults);
    check(!strip.singleRow&&strip.columns==3,"layout reset returns to grouped");
}

static void stripNavigation(){
    SensorPrefs p;
    p.singleRow=p.enabled=true;
    p.frames={FrameMs,Fps01,FpsNow,Fps1,FpsAverage,LongestMs,NativeFps,NativeMs,DisplayFps,DisplayMs,ReflexGame,ReflexPc};
    p.order.clear();
    for(int i=SensorCount-1;i>=0;--i)p.order.push_back(SensorId(i));
    constexpr int total=int(FrameCount)+int(SensorCount);
    E e;
    for(int size:{10,13,14,24})for(int spacing=0;spacing<3;++spacing){
        p.style.size=size;p.spacing=spacing;
        e.begin(p);
        check(e.strip.count==total&&e.strip.overflow()&&e.strip.start==0,"full strip opens at first field");
        for(int arrow:{E::NextPage,E::PrevPage}){
            bool seen[total]{};
            for(int step=0;;++step){
                check(step<total,"strip arrows always progress");
                checkSlots(e);
                for(int i=e.strip.start;i<e.strip.end;++i)
                    seen[e.keyAt(e.stripSlot(i))]=true;
                if(!e.enabled(arrow))break;
                auto b=e.box(arrow);
                int old=e.strip.start;
                e.change(e.hit(b.x+1,b.y+1));
                check(e.strip.start==old+(arrow==E::NextPage?1:-1),"arrows pan one reading");
            }
            check(std::all_of(seen,seen+total,[](bool value){return value;}),"all 72 fields reachable in both directions");
        }
        check(!e.changed(p),"horizontal navigation preserves settings");
    }
    // Use the same selection and alignment path as the arrow keys.
    for(int group:{E::FramesTab,E::GpuTab}){
        e.change(group);
        for(int i=0;i<e.count();++i){
            e.active=i;e.align();
            checkSlots(e);
            check(e.keyAt(e.slot())==e.activeKey(),"keyboard selection pans into view");
        }
    }
    e.scroll(-total);
    check(e.frame&&e.strip.start==0&&!e.enabled(E::PrevPage),"wheel returns to first frame");
    e.scroll(total);
    check(!e.frame&&e.strip.end==total&&!e.enabled(E::NextPage),"wheel clamps to last sensor");
    checkSlots(e);
    e.focus=E::Back;
    for(bool reverse:{false,true}){
        int steps=0,visible=0;
        do{
            e.tab(reverse);
            check(++steps<=E::Limit,"keyboard focus makes a full cycle");
            if(e.focus>=E::Right){
                auto b=e.box(e.focus);
                check(e.hit(b.x,b.y)==e.focus,"keyboard skips offscreen fields");
                ++visible;
            }
        }while(e.focus!=E::Back);
        check(visible==e.strip.end-e.strip.start,"tab reaches every visible field once");
    }
    e.locate(FrameCount+int(CpuLoad));
    e.change(E::SelectedTab);
    e.moveTo(0);
    check(e.draft.order.front()==EffectiveLast&&e.draft.order[RamUsed-1]==CpuLoad&&
          e.keys[FrameCount]==FrameCount+int(EffectiveLast)&&e.activeKey()==FrameCount+int(CpuLoad),
          "moving a CPU group keeps the selected reading and updates the catalogue");
    checkSlots(e);
    e.moveTo(0);
    check(e.draft.order.front()==CpuLoad&&e.active==0,"reorder within device");
    checkSlots(e);
    e.locate(Fps1);e.moveTo(0);
    check(e.draft.frames.front()==Fps1&&e.activeKey()==Fps1,"strip frame reorder follows selection");
    checkSlots(e);
    e.locate(FrameCount+int(VramTemp));
    e.change(E::Four);
    checkSlots(e);
    e.change(E::SingleRow);
    check(e.activeKey()==FrameCount+int(VramTemp),"layout changes preserve selection");
    checkSlots(e);
    e.change(E::Hardware);
    check(!e.draft.enabled&&e.strip.count==FrameCount&&e.slot()<0,"paused sensors leave only FPS in strip");
    checkSlots(e);
    e.change(E::Hardware);
    checkSlots(e);
    auto frames=e.draft.frames;
    e.change(E::ClearHardware);
    check(e.draft.frames==frames&&e.draft.order.empty(),"hardware clear never removes frame metrics");
    checkSlots(e);
    e.change(E::FramesTab);
    for(auto f:frames){e.change(E::Left+int(f));checkSlots(e);}
    check(!e.draft.hasOverlay(),"strip can be emptied one frame metric at a time");
    e.change(E::GpuTab);e.change(E::Left);
    check(e.strip.count==1&&!e.strip.overflow()&&e.slot()==E::HardwareRight,"restart strip with one sensor");
    checkSlots(e);
    p.order={GpuLoad,CpuLoad,RamUsed,GpuTemp,CpuWatts,RamFree};
    p.frames.clear();p.style.size=13;
    e.begin(p);
    e.change(E::SelectedTab);
    check(e.key(1)==FrameCount+int(GpuTemp)&&e.key(3)==FrameCount+int(CpuWatts),"mixed order grouped in strip");
    checkSlots(e);
    e.scroll(total);
    checkSlots(e);
    check(!e.changed(p),"viewing a mixed strip does not rewrite the stored order");
}

static void appearanceSettings(){
    using C=HudControls;
    auto p=SensorPrefs::decode("[Hardware]\nEnabled=1\nOrder=gpu.power,cpu.temp\n"
                               "[HUD]\nHudSize=14\nHudTransparency=36\nHudSingleRow=1\n"
                               "[Interface]\nLanguage=en\n");
    check(p.windowSkin==Skin::Classic&&p.style.skin==Skin::Classic&&!p.keepOverlay&&p.hudVisible,
          "old profiles show the classic HUD and hide it on switch");
    const auto original=p.encode();
    E editor;
    editor.begin(p);
    auto b=C::box(C::KeepVisible);
    check(C::KeepVisible<C::Drag&&!C::slider(C::KeepVisible)&&editor.enabled(E::KeepVisible)&&
          b.w>0&&b.h>0&&b.x>=0&&b.y>=60&&b.x+b.w<=900&&b.y+b.h<=700,
          "background HUD switch reachable on both tabs");
    auto hits=[&](int x,int y){
        return editor.hit(x,y)==E::KeepVisible&&editor.appearance.hit(p,x,y)==C::KeepVisible;
    };
    check(hits(530,94)&&hits(b.x,b.y)&&hits(b.x+b.w-1,b.y+b.h-1),"same switch target on both tabs");
    check(editor.hit(210,650)!=E::KeepVisible&&editor.appearance.hit(p,369,650)<0,
          "retired glass switches have no appearance actions");
    check(editor.appearance.hit(p,176,659)==C::OledShift&&C::OledShift<C::Drag&&
          !C::slider(C::OledShift),"OLED switch is clickable and reachable by keyboard");
    editor.draft.oledShift=true;
    check(editor.changed(p)&&SensorPrefs::decode(editor.draft.encode()).oledShift,"OLED edit is ready for immediate save");
    editor.draft.oledShift=false;
    editor.draft.hudVisible=false;
    check(editor.changed(p)&&!SensorPrefs::decode(editor.draft.encode()).hudVisible,"HUD visibility saved independently");
    editor.begin(p);
    check(!editor.draft.oledShift&&!editor.changed(p)&&editor.appearance.hit(p,805,661)==C::Back,
          "appearance reloads the supplied settings and provides a back button");
    editor.change(E::KeepVisible);
    check(editor.draft.keepOverlay&&editor.changed(p),"keep-visible edit detected");
    auto encodedKeep=editor.draft.encode();
    auto flag=encodedKeep.find("HudKeepVisible=1\r\n",encodedKeep.find("[HUD]"));
    check(flag!=encodedKeep.npos&&flag<encodedKeep.find("\r\n[",encodedKeep.find("[HUD]")),
          "keep-visible preference saved in HUD section");
    editor.change(E::KeepVisible);
    check(!editor.changed(p)&&editor.draft.encode()==original,"switch round trip preserves other settings");
    for(auto invalid:{"","01","-1","2","true","1 "}){
        std::string profile=std::string("[HUD]\nHudKeepVisible=")+invalid+"\n";
        check(!SensorPrefs::decode(profile).keepOverlay,"invalid values cannot pin the HUD");
    }
    constexpr Skin skins[]={Skin::Classic,Skin::Glass,Skin::Midnight,Skin::Terracotta};
    for(Skin window:skins)for(Skin overlay:skins){
        editor.begin(p);
        auto& draft=editor.draft;
        draft.windowSkin=window;draft.style.skin=overlay;
        const auto encoded=draft.encode();
        auto loaded=SensorPrefs::decode(encoded);
        check(loaded.windowSkin==window&&loaded.style.skin==overlay&&loaded.encode()==encoded,
              "all 16 pairs of skins round trip independently");
        auto restored=loaded.style;
        C::choose(restored,C::DefaultStyle);
        check(restored.skin==overlay,"resetting appearance preserves the selected skin");
        editor.begin(loaded);
        check(!editor.changed(loaded),"reopened skin options are clean");
        editor.change(E::KeepVisible);
        auto pinned=SensorPrefs::decode(editor.draft.encode());
        check(pinned.keepOverlay&&pinned.windowSkin==window&&pinned.style.skin==overlay,
              "keep-visible preference independent of both skins");
        pinned.keepOverlay=false;
        check(pinned.encode()==encoded,"switching HUD visibility leaves the skins and metrics intact");
        loaded.windowSkin=loaded.style.skin=Skin::Classic;
        check(loaded.encode()==original,"skins do not change other settings");
    }
    auto legacy=SensorPrefs::decode("[HUD]\nHudGlass=1\n[Interface]\nWindowGlass=1\n");
    check(legacy.windowSkin==Skin::Glass&&legacy.style.skin==Skin::Glass,"old glass switches migrate");
    for(auto invalid:{"","01","-1","4","true","1 "}){
        auto bad=SensorPrefs::decode(std::string("[HUD]\nHudGlass=9\nHudSkin=")+invalid+
                                     "\n[Interface]\nWindowGlass=10\nWindowSkin="+invalid+"\n");
        check(bad.windowSkin==Skin::Classic&&bad.style.skin==Skin::Classic,"invalid skin IDs are ignored");
    }
}

int main(int argc,char** argv) {
    SensorPrefs p;
    check(!p.enabled && p.order.size()==6,"legacy defaults");
    chartScale();
    stripEditor();
    stripNavigation();
    appearanceSettings();
    bilingualMetrics(p);
    scrollBar(p);
    frameChoices(p);
    catalogue(p);
    auto old=SensorPrefs::decode("[Hardware]\nEnabled=1\nColumns=3\nOrder=gpu.usage,gpu.temp,gpu.power,gpu.memory,cpu.usage,ram.used,cpu.clock\n");
    check(old.frames==p.frames&&old.order.size()==7&&old.order.back()==CpuFreq&&old.enabled,"migrate existing 7-item selection");
    old.frames={FpsNow,Fps1,Fps01};
    old.order.insert(old.order.end(),{GpuFreq,FanSpeed,CpuWatts});
    check(old.hudWidth()==406&&old.hudHeight()==145,"three frame and ten hardware metrics");
    auto multi=SensorPrefs::decode("Metrics=low01,low01,missing,fps,ms\nShowNote=0\n");
    check(multi.frames==std::vector<FrameId>{Fps01,FpsNow,FrameMs}&&multi.encode().find("ShowNote=")==std::string::npos,"frame key validation");
    check(!multi.frameOptions().any()&&multi.refresh.lowSeconds==1,"existing settings avoid extra event sources");
    {
        auto next=SensorPrefs::decode("Metrics=display.ms,reflex.pc,native.fps,reflex.game,native.ms,display.fps,display.ms,unknown\nLowSeconds=60\n");
        check(next.frames==std::vector<FrameId>{DisplayMs,ReflexPc,NativeFps,ReflexGame,NativeMs,DisplayFps},
              "new frame keys retain order and reject duplicates");
        auto saved=SensorPrefs::decode(next.encode());
        check(saved.frames==next.frames&&saved.refresh.lowSeconds==60,"new choices survive restart");
        for(int i=NativeFps;i<FrameCount;++i){
            next.frames={FrameId(i)};
            auto o=next.frameOptions();
            check(o.nativeRate==(i==NativeFps||i==NativeMs)&&o.displayRate==(i==DisplayFps||i==DisplayMs)&&
                  o.gameLatency==(i==ReflexGame)&&o.pcLatency==(i==ReflexPc),"poll only the selected channel");
        }
    }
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
    std::puts("Settings: bilingual search, 72-item catalogue and strip, preview bounds, drag order, independent skins, HUD visibility, hardware-only clear, persistence and selected-only sampling passed.");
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
