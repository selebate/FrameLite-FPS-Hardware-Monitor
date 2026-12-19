// Exercise only the launch decision and in-memory samples. This translation
// unit deliberately excludes the actual ShellExecuteExW launch helper.
#ifndef FRAMELITE_TEST
#define FRAMELITE_TEST
#endif
#include "startup_access.h"
#include "overlay_target.h"
#include "view.h"
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <thread>

using namespace fl;

static void check(bool ok,const char* name){
    if(!ok){std::fprintf(stderr,"Access test failed: %s\n",name);std::exit(1);}
}

static void startupDecisions(){
    using namespace startup;
    const wchar_t* ignored[]={L"--no-elevate",L"unknown",L"--standalone-extra",L"x--no-elevate"};
    auto plain=parse(_countof(ignored),ignored);
    check(!plain.standalone&&!plain.noElevate,"ignore argv[0], unsupported switches and substrings");
    const wchar_t* both[]={L"FrameLite.exe",L"--standalone",L"--no-elevate",L"--standalone"};
    auto combined=parse(_countof(both),both);
    check(combined.standalone&&combined.noElevate,"independent flags in either order");

    for(bool standalone:{false,true}){
        const wchar_t* args[]={L"FrameLite.exe",L"--standalone"};
        auto opts=parse(standalone?2:1,args);
        check(opts.standalone==standalone&&!opts.noElevate,"initial launch options");
        int calls=0;
        auto accepted=[&](bool inner){
            ++calls;check(inner==standalone,"request preserves explicit source override");
            return DWORD(ERROR_SUCCESS);
        };
        check(begin(opts,true,accepted).state==State::Full&&!calls,"already elevated");
        auto reply=begin(opts,false,accepted);
        check(reply.state==State::HandedOff&&!reply.error&&calls==1,"parent hands off exactly once");

        // Parse the exact parameters the child receives, without executing it.
        Text cmd=Text(L"\"C:\\Sample Path\\FrameLite.exe\" ")+childArgs(standalone);
        int argc=0;
        auto argv=CommandLineToArgvW(cmd.c_str(),&argc);
        check(argv&&argc==(standalone?4:3),"only whitelisted child options");
        auto child=parse(argc,argv);
        LocalFree(argv);
        check(child.noElevate&&child.handoff&&child.standalone==standalone,"handoff marker and source preserved");
        check(begin(child,false,accepted).state==State::Standard&&calls==1,"marker prevents loop, grants nothing");
        check(begin(child,true,accepted).state==State::Full&&calls==1,"child trusts actual token");
        for(DWORD failure:{DWORD(ERROR_CANCELLED),DWORD(ERROR_ACCESS_DENIED),DWORD(ERROR_FILE_NOT_FOUND)}){
            calls=0;
            auto failed=begin(opts,false,[&](bool hold){
                ++calls;check(hold==standalone,"failure retains source option");return failure;
            });
            check(failed.state==State::Standard&&failed.error==failure&&calls==1,"cancel/error continues locally once");
        }
    }
}

static void singleInstance(){
    using startup::Instance;
    auto name=fmt(L"Local\\FrameLite.Test.%lu",GetCurrentProcessId());
    std::thread next;
    {
        Instance first;
        check(!first.acquire(false,name.c_str()),"first launch");
        std::thread second([&]{
            Instance duplicate;
            check(duplicate.acquire(false,name.c_str())==ERROR_ALREADY_EXISTS,"duplicate blocked before consent");
        });
        second.join();
        next=std::thread([&]{
            Instance child;
            check(!child.acquire(true,name.c_str()),"handoff acquired after shutdown");
        });
        Sleep(30);
    }
    next.join();
    HANDLE abandoned=nullptr;
    std::thread crashed([&]{abandoned=CreateMutexW(nullptr,TRUE,name.c_str());});
    crashed.join();
    Instance replacement;
    check(abandoned&&!replacement.acquire(false,name.c_str()),"abandoned owner recovered");
    CloseHandle(abandoned);
}

static int hitCenter(const Model& m,Box box){
    return m.hit(box.x+box.w/2,box.y+box.h/2);
}

static void projectedSensors(){
    Model m;
    m.limited=true;m.accessError=ERROR_CANCELLED;
    m.prefs.enabled=true;m.prefs.source=2;m.prefs.spacing=2;
    m.prefs.style.x=170;m.prefs.style.y=820;m.prefs.style.size=16;
    m.prefs.order={CpuTemp,GpuLoad,CpuFreq,CpuWatts,GpuVolts,VramTemp,RamUsed,CpuLoad,Ccd1};
    m.prefs.frames={Fps01,FpsNow,Fps1};
    const auto original=m.prefs.encode();
    m.refreshOutput(true);
    check(m.output().order.empty()&&!m.output().hasOverlay()&&m.hwPages()==0,"empty before first samples");
    check(hitCenter(m,m.cell(0))<0&&hitCenter(m,m.metricBox(0))<0,"hidden values have no hit targets");
    check(m.accessButton()&&hitCenter(m,buttons[Access])==Access,"manual retry while idle");
    CompactHud hud;
    check(!hud.render(m,m.output(),96),"nothing to submit");

    m.samples.temperatureDenied=true;
    m.samples.data[GpuLoad]={0,Origin::NVML};
    m.samples.data[CpuTemp]={44,Origin::HWiNFO};
    m.samples.data[CpuFreq]={4600,Origin::WindowsEstimate};
    m.samples.data[CpuWatts]={std::numeric_limits<double>::infinity(),Origin::Energy};
    m.samples.data[GpuVolts]={0.93,Origin::NvApi};
    m.samples.data[VramTemp]={std::numeric_limits<double>::quiet_NaN(),Origin::AB};
    m.samples.data[RamUsed]={14,Origin::Windows};
    m.samples.data[FanSpeed]={48,Origin::NVML}; // unselected preview data
    m.samples.data[Ccd1]={43,Origin::None};
    check(m.refreshOutput(),"new readable set");
    check(m.output().order==std::vector<SensorId>{CpuTemp,GpuLoad,CpuFreq,GpuVolts,RamUsed},
          "valid zero, shared fallback and estimates retained, invalid/unselected readings excluded");
    check(m.output().style==m.prefs.style&&m.output().spacing==2&&m.output().source==2,"display settings retained");
    Model::DeviceRow rows[5]{};
    check(m.deviceRows(rows)==3&&rows[0].ids[1]==CpuFreq&&rows[1].ids[1]==GpuVolts&&rows[2].ids[0]==RamUsed,
          "overview device groups and order");
    check(hitCenter(m,m.cell(5))==SensorStart+5&&hitCenter(m,m.cell(6))<0,"hit test respects sparse rows");
    check(hud.render(m,m.output(),96)&&hud.layer().width()==m.output().hudWidth()&&
          hud.layer().height()==m.output().hudHeight(),"hardware only HUD uses projected dimensions");
    m.hover=SensorStart+5;m.samples.data[GpuLoad].value=67;
    check(!m.refreshOutput()&&m.hover==SensorStart+5,"ordinary value update retains hit targets");
    m.samples.data[CpuLoad]={12,Origin::Windows};
    m.samples.data[CpuWatts]={68,Origin::Energy};
    m.samples.data[VramTemp]={65,Origin::AB};
    check(m.refreshOutput()&&m.hover==-1&&m.output().order.size()==8,"second sample restores delayed measurements");
    m.samples={};
    check(m.refreshOutput()&&!m.output().hasOverlay(),"all readings lost");
    check(m.prefs.encode()==original,"projection never modifies persisted order or settings");
    m.editor.begin(m.prefs);
    check(m.editor.draft.encode()==original&&!m.editor.changed(m.prefs),"editor keeps unavailable choices");
    m.limited=false;m.refreshOutput(true);
    check(m.output().encode()==original,"full launch restores all configured content");
}

static void singleRowProjection(){
    Model m;
    m.limited=true;m.pid=12;
    auto& p=m.prefs;
    p.enabled=p.singleRow=true;p.columns=4;
    p.frames={Fps01,FrameMs,FpsNow,Fps1,LongestMs,FpsAverage};
    p.order={GpuTemp,CpuLoad,VramTemp,RamUsed};
    const auto original=p.encode();
    CompactHud hud;
    auto width=[&](){
        check(m.refreshOutput()&&m.output().singleRow,"limited view retains single-row style");
        auto& shown=m.output();
        if(!shown.hasOverlay()){
            check(!hud.render(m,shown,96)&&!shown.hudHeight()&&!shown.hudWidth(),"no empty strip");
            return 0;
        }
        check(hud.render(m,shown,96)&&hud.layer().height()==2*p.geometry().pad+p.geometry().frameStep&&
              hud.layer().width()==shown.hudWidth(),"limited HUD resizes to exactly one visible row");
        return hud.layer().width();
    };
    m.samples.data[CpuLoad]={0,Origin::Windows};
    m.samples.data[RamUsed]={14.3,Origin::Windows};
    int hardware=width();
    check(hardware>0&&m.output().order==std::vector<SensorId>{CpuLoad,RamUsed}&&
          m.output().frames.empty()&&m.deviceRows()==2,"hidden GPU group and no FPS do not leave empty gaps");
    m.r.count=10;m.r.stale=false;m.r.game={10,134,76,51,7.46};m.r.worstMs=19.6;m.r.average=144;
    int mixed=width();
    check(mixed>hardware&&m.output().frames==p.frames,"all six frame metrics join the hardware row");
    m.r.stale=true;
    int stale=width();
    check(stale>hardware&&stale<mixed&&!m.output().frameVisible(FrameMs),"stale frame time shrinks the row");
    m.r.stale=false;m.samples.data[GpuTemp]={50,Origin::NVML};
    check(width()>mixed&&m.output().order.front()==GpuTemp&&m.deviceRows()==3,"GPU returns at original position");
    m.frameLost=true;m.samples.data[GpuTemp]={};
    check(width()==hardware,"lost frame source restores the original sensor-only width");
    m.samples={};
    check(!width()&&p.encode()==original,"no readings and no changes to saved single-row selection");
    m.editor.begin(p);m.editor.draft.singleRow=false;
    check(m.editor.changed(p),"layout alone counts as a pending edit");
}

static void pagesAndMasks(){
    Model m;m.limited=true;m.prefs.enabled=true;m.prefs.order.clear();
    for(int i=0;i<SensorCount;++i){
        m.prefs.order.push_back(SensorId(i));m.samples.data[i]={1,Origin::Windows};
    }
    m.refreshOutput(true);
    check(m.hwPages()>1&&hitCenter(m,buttons[NextHw])==NextHw,"more than one device page");
    m.sensorPage=m.hwPages()-1;m.hover=SensorStart;
    check(!m.refreshOutput()&&m.sensorPage>0,"stable page after unchanged sensor mask");
    int page=m.sensorPage;
    m.pid=11;m.r.count=1;
    check(m.refreshOutput()&&m.sensorPage==page&&m.hover==SensorStart,"frame source must not reset hardware page");
    m.frameLost=true;
    check(m.refreshOutput()&&m.sensorPage==page&&m.hover==SensorStart,"frame dropout leaves hardware hit targets intact");
    m.samples={};m.samples.data[RamUsed]={8,Origin::Windows};
    check(m.refreshOutput()&&m.sensorPage==0&&m.hover==-1&&m.hwPages()==1,"shrink to one page");
    check(hitCenter(m,buttons[NextHw])<0&&hitCenter(m,m.cell(0))==SensorStart,"paging controls removed");
    m.prefs.enabled=false;m.refreshOutput(true);
    check(!m.output().hasOverlay()&&m.prefs.order.size()==SensorCount,"hardware switch keeps all choices");
    m.prefs.enabled=true;m.prefs.columns=2;m.prefs.style.transparency=80;m.refreshOutput(true);
    check(m.output().order==std::vector<SensorId>{RamUsed}&&m.output().columns==2,"re-enable and reconfigure");
    m.prefs.style.transparency=50;m.refreshOutput(true);
    check(m.output().style.transparency==50,"unchanged visibility mask still accepts style changes");
}

static void frameSources(){
    Model m;m.limited=true;m.prefs.enabled=false;
    m.prefs.frames={Fps1,FrameMs,FpsNow,Fps01};
    for(int source:{0,1,2}){
        m.prefs.source=m.source=source;
        auto original=m.prefs.encode();
        m.pid=11;m.needAccess=false;m.fallback=false;m.frameLost=false;m.r={};
        m.refreshOutput(true);
        check(!m.accessButton()&&hitCenter(m,buttons[Access])<0,"no restart during capture");
        check(m.native()==(source!=2)&&m.rtssSource()==(source==2),"honor saved capture source");
        check(!m.framesReady()&&!m.output().hasOverlay(),"no frame source yet");
        m.r.count=1;m.r.stale=false;m.r.game={1,63,63,63,16};
        check(m.refreshOutput()&&m.framesReady()&&m.output().frames==m.prefs.frames,"first frame in ordinary mode");
        check(hitCenter(m,m.metricBox(2))==MetricStart+2,"frame card hits match selected order");
        m.r.game.count=0;
        check(metric(m.r,FpsNow,true)==L"—","an empty recent window has no measured FPS");
        m.r.game.count=1;
        m.r.average=63;m.r.worstMs=16;
        m.r.stale=true;
        check(metric(m.r,FpsAverage,true)==L"63.0"&&metric(m.r,LongestMs,true)==L"16.00",
              "recording-wide summaries remain valid when the recent window expires");
        for(auto id:{FpsNow,Fps1,Fps01,FrameMs}){
            check(metric(m.r,id,true)==L"—","a stale stream must not show placeholder FPS");
            check(metric(m.r,id,false)!=L"—","the stopped capture keeps its last measurements");
        }
        check(m.refreshOutput()&&m.output().frames==std::vector<FrameId>{Fps1,FpsNow,Fps01},"unavailable frame time cannot leave a hole");
        m.r.stale=false;
        check(m.refreshOutput()&&m.output().frames==m.prefs.frames,"frame time returns in original position");
        m.needAccess=source!=2;m.fallback=source==0;m.frameLost=true;m.chart=55;m.hover=MetricStart;
        check(m.refreshOutput()&&!m.framesReady()&&m.chart==-1&&m.hover==-1,"lost source hides live chart and cards");
        check(!m.native()&&m.rtssSource()==(source!=1)&&m.sensorsOnly()==(source==1),"fallback respects native-only");
        check(!m.output().hasOverlay()&&hitCenter(m,m.metricBox(0))<0,"lost source cannot display stale values");
        if(source!=1){
            m.frameLost=false;
            check(m.refreshOutput()&&m.framesReady()&&m.output().hasOverlay(),"RTSS frame stream recovered");
            m.frameLost=true;m.refreshOutput();
        }
        m.pid=0;
        check(m.refreshOutput()&&m.framesReady()&&m.canExport()&&m.output().frames==m.prefs.frames,
              "stopped capture retains recorded data");
        check(m.prefs.encode()==original,"source fallback never rewrites the saved preferences");
    }
}

static void channelProjection(){
    Model m;
    m.pid=97;m.r.count=1;m.r.game.count=1;m.r.stale=false;
    m.prefs.frames={DisplayFps,NativeFps,FpsNow,NativeMs,DisplayMs,ReflexGame,ReflexPc};
    const auto saved=m.prefs.encode();
    m.limited=true;m.refreshOutput(true);
    check(m.output().frames==std::vector<FrameId>{FpsNow},"RTSS and games without markers retain only known fields");
    m.r.details={20,10,8.5,0};
    check(m.refreshOutput()&&m.output().frames==std::vector<FrameId>{DisplayFps,NativeFps,FpsNow,NativeMs,DisplayMs,ReflexGame},
          "missing PC marker hidden without hiding game latency");
    check(metric(m.r,NativeFps,true)==L"50"&&metric(m.r,DisplayFps,true)==L"100"&&metric(m.r,NativeMs,true)==L"20.00"&&
          metric(m.r,DisplayMs,true)==L"10.00"&&metric(m.r,ReflexGame,true)==L"8.50"&&metric(m.r,ReflexPc,true)==L"—",
          "native, displayed and latency values must have separate units");
    m.r.details.pcMs=26;
    check(m.refreshOutput()&&m.output().frames==m.prefs.frames,"PC latency returns to the requested position");
    m.r.details={};m.limited=false;
    check(m.output().frames==m.prefs.frames&&m.prefs.encode()==saved&&metric(m.r,NativeFps,true)==L"—",
          "missing native signal never borrows submitted FPS");
}
static void overlayVisibility(){
    for(bool master:{false,true})for(bool foreground:{false,true})for(bool keep:{false,true})
        for(bool active:{false,true})for(bool metrics:{false,true}){
            bool visible=OverlayTarget::allowed(master,foreground,keep,active,metrics);
            if(!master||!active||!metrics)check(!visible,"no overlay when disabled, stopped or empty");
            else check(visible==(foreground||keep),"foreground and optional desktop retention");
        }
}

int main(){
    overlayVisibility();channelProjection();
    startupDecisions();singleInstance();projectedSensors();singleRowProjection();pagesAndMasks();frameSources();
    std::puts("Access: simulated startup consent, retry isolation, sensor visibility, grouped and single-row HUD, hit targets, paging, ETW/RTSS and settings passed.");
}
