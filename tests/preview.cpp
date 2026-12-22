// Renders the shipping GDI code with a fixed synthetic sample, no ETW, no window.
#include "display_checks.h"
#include <cstdio>
#include <cassert>
using namespace fl;
// Reproducible public example. Compute the chart, both lows and the recording
// summary from one synthetic stream, independent of any real game or profile.
static Reading frameExample(unsigned lowSeconds=30){
    Stats data(120);
    for(unsigned i=0;i<15000;++i){
        const auto us=8100+(i*139)%460;
        const auto age=14999-i;
        data.add(age==510?24300:age==1107?19800:age==2781?21600:
                 age%241==43?13100:age%79==27?10400:us);
    }
    auto out=data.read(false,ReadOptions{true,true,true,lowSeconds});
    out.details={1000./60,1000./120,11.40,24.80};
    assert(out.game.tenth>0&&out.count>14000);
    if(lowSeconds==1)assert(out.game.count<200&&out.game.one==out.game.tenth);
    else assert(out.game.one>out.game.tenth);
    return out;
}
static void renderLanguage(Language language){
    setLanguage(language);
    Model m;
    View view;
    m.duration=522;m.pid=123;m.name=L"ApexDrive.exe";m.r.game={248,248,164,132,4.03};
    m.r.worstMs=24.8;m.r.average=239.6;m.r.count=28752;m.r.seconds=120;m.r.stale=false;
    for(int i=0;i<110;++i)m.r.peaks[i]=4.45+((i*19)%17)*.095+(i%8==1?1.9:0);
    for(int i=110;i<120;++i)m.r.peaks[i]=4.08+(i%4)*.067;
    m.r.peaks[115]=7.58;m.r.peaks[119]=4.62;
    m.r.peaks[19]=10.8;m.r.peaks[47]=13.1;m.r.peaks[74]=24.8;m.r.peaks[75]=12.6;m.r.peaks[93]=10.4;
    m.prefs.frames={FpsNow,Fps1,Fps01};m.prefs.enabled=true;
    m.prefs.order={GpuLoad,GpuTemp,GpuWatts,VramUsed,CpuLoad,RamUsed,CpuFreq,GpuFreq,FanSpeed,CpuWatts};
    const double values[]={94,62,426.3,14.6,38.4,17.8,5420,2925,47,112.7};
    for(int i=0;i<10;++i)m.samples.data[m.prefs.order[i]]={values[i],i<4?Origin::NVML:Origin::Windows};
    m.prefs.order={GpuTemp,GpuLoad,GpuWatts,VramUsed,GpuFreq,GpuVolts,CpuTemp,CpuFreq,CpuWatts,CpuLoad,CpuVolts};
    m.prefs.style.x=0;
    m.samples.data[VramTemp]={68.0,Origin::NvApi};m.samples.data[GpuVolts]={.96,Origin::NvApi};
    m.samples.data[CpuVolts]={1.184,Origin::Pawn};m.samples.data[CpuTemp]={53,Origin::Pawn};m.samples.data[VramFreq]={14001,Origin::NVML};
    // The chart header is informational. Test every point in the previous
    // command area, and keep the two Low detail targets independently active.
    for(int y=260;y<298;++y)for(int x=608;x<853;++x)assert(m.hit(x,y)<0);
    for(int slot:{1,2}){
        auto b=m.metricBox(slot);
        assert(m.hit(b.x+b.w/2,b.y+b.h/2)==MetricStart+slot);
    }
    auto sample=m.prefs;auto reading=m.r;
    for(int dpi:{96,144}){
        view.dpi(dpi);
        auto paint=[&](const wchar_t* name,bool hud=false){
            bool ok=saveTestView(fmt(L"design-%s%s-%d.bmp",english()?L"en-":L"",name,dpi).c_str(),view,m,hud);assert(ok);
        };
        m.prefs=sample;m.editor.open=false;
        paint(L"home");
        m.r=frameExample(1);
        m.prefs.refresh.lowSeconds=1;
        m.prefs.frames={FpsNow,Fps1,Fps01,NativeMs};
        paint(L"profile");
        m.prefs.singleRow=true;m.prefs.spacing=0;
        m.prefs.style.size=15;m.prefs.style.transparency=51;
        paint(L"profile-strip",true);
        m.prefs=sample;
        m.r=frameExample();
        m.prefs.refresh.lowSeconds=30;
        m.prefs.frames={NativeFps,DisplayFps,Fps1,Fps01,NativeMs,DisplayMs,ReflexGame,ReflexPc};
        m.prefs.exportOnEnd=true;
        paint(L"overview");
        m.prefs.singleRow=true;m.prefs.enabled=false;
        m.prefs.frames={NativeFps,NativeMs,DisplayFps,DisplayMs,ReflexGame,ReflexPc};
        paint(L"frame-strip",true);
        m.prefs.singleRow=false;m.prefs.enabled=true;
        m.prefs.frames.clear();
        for(int i=0;i<FrameCount;++i)m.prefs.frames.push_back(FrameId(i));
        paint(L"compare");paint(L"compare-hud",true);
        m.page={600,700};paint(L"compare-small");m.page={};
        m.editor.begin(m.prefs);m.editor.change(SensorEditor::FramesTab);paint(L"channels");
        m.editor.open=false;m.prefs.singleRow=true;paint(L"channels-row",true);
        m.prefs=sample;m.r=reading;
        m.rate.begin(m.prefs.refresh);paint(L"capture");m.rate.open=false;
        m.prefs.exportOnEnd=true;
        paint(L"auto-export");
        m.skin.begin();paint(L"skins-classic");
        m.skin.choose(SkinPicker::Glass,m.prefs);paint(L"skins");
        m.skin={};
        for(auto material:{Skin::Midnight,Skin::Terracotta}){
            bool night=material==Skin::Midnight;
            m.prefs.windowSkin=m.prefs.style.skin=material;
            m.page=night?PageLayout{1312,752}:PageLayout{680,726};
            paint(night?L"midnight-home":L"terracotta-home");
            paint(night?L"midnight-hud":L"terracotta-hud",true);
            m.rate.begin(m.prefs.refresh);paint(night?L"capture-wide":L"capture-narrow");m.rate.open=false;
            m.editor.begin(m.prefs);m.editor.styling=true;
            paint(night?L"midnight-style":L"terracotta-style");
            m.editor.styling=false;m.editor.change(SensorEditor::GpuTab);
            paint(night?L"midnight-editor":L"terracotta-editor");
            m.secondPane=true;paint(night?L"order-wide":L"order-narrow");
            m.editor.styling=true;paint(night?L"colors-wide":L"colors-narrow");
            m.editor.open=false;m.page={};m.secondPane=false;
        }
        m.prefs.windowSkin=m.prefs.style.skin=Skin::Glass;
        paint(L"glass-home");
        paint(L"glass-hud",true);
        m.editor.begin(m.prefs);m.editor.styling=true;
        m.editor.draft.keepOverlay=true;
        m.editor.draft.oledShift=true;
        paint(L"glass-style");
        m.editor.styling=false;m.editor.change(SensorEditor::GpuTab);
        m.editor.locate(FrameCount+int(GpuVolts));paint(L"glass-editor");
        m.editor.open=false;
        m.prefs=sample;
        m.prefs.exportOnEnd=false;
        paint(L"hud",true);
        m.prefs.singleRow=true;
        m.prefs.frames.push_back(FrameMs);
        m.prefs.spacing=0;
        paint(L"single-row",true);
        m.editor.begin(m.prefs);m.editor.styling=true;
        paint(L"single-style");
        m.editor.draft.keepOverlay=true;
        m.editor.appearance.inspectX=260;
        paint(L"single-detail");
        m.editor.styling=false;paint(L"single-order");
        m.editor.open=false;
        m.prefs.order={GpuLoad,GpuTemp,GpuWatts,CpuLoad,CpuTemp,CpuWatts,RamUsed};
        m.prefs.frames={FpsNow,Fps1,Fps01};
        m.prefs.spacing=1;
        paint(L"strip",true);
        m.prefs.style.skin=Skin::Glass;paint(L"glass-strip",true);
        m.prefs=sample;
        m.prefs.spacing=0;paint(L"compact",true);
        m.prefs.spacing=2;paint(L"wide",true);
        m.prefs.enabled=false;m.prefs.spacing=1;paint(L"fps",true);
        m.prefs=sample;m.editor.begin(m.prefs);m.editor.styling=true;paint(L"style");
        auto& skin=m.editor.draft.style;
        HudControls::choose(skin,HudControls::FirstTheme+1);skin.transparency=65;skin.x=0;skin.y=1000;paint(L"mint");
        m.editor.begin(m.prefs);m.editor.change(SensorEditor::GpuTab);
        m.editor.locate(FrameCount+int(GpuVolts));paint(L"editor");
        m.editor.styling=false;m.editor.open=false;
        m.pid=0;m.r={};m.name.clear();paint(L"standby");
        m.prefs=SensorPrefs{};paint(L"first-open");
        m.prefs=sample;m.prefs.frames={FpsNow,Fps1,Fps01,NativeMs};paint(L"waiting");
        m.prefs=sample;
        auto values=m.samples;auto status=m.status;
        m.limited=true;m.needAccess=true;m.fallback=true;
        m.samples.data[CpuTemp]={};m.samples.data[CpuVolts]={};
        m.status=Notice{L"正在尝试已运行的 RTSS。也可手动选择游戏，仅显示可用的硬件数据。",L"Trying RTSS if it is running. You can also select a game to see available sensors only."};
        m.refreshOutput(true);paint(L"limited");
        m.pid=123;m.name=L"ApexDrive.exe";m.r=reading;m.refreshOutput();
        paint(L"limited-data");
        m.limited=false;m.needAccess=false;m.fallback=false;m.status=status;m.samples=values;
    }
}
int main(){
    renderLanguage(Language::Chinese);
    renderLanguage(Language::English);
}
