#include "sensors.h"
#include <cstdio>
#include <cstdlib>

using namespace fl;

static void check(bool ok,const char* message){
    if(!ok){std::fprintf(stderr,"HUD style failed: %s\n",message);std::exit(1);}
}
static bool at(POINT p,int left,int top){return p.x==left&&p.y==top;}

int main(){
    const HudStyle defaults;
    const std::string legacy="[Hardware]\r\nEnabled=1\r\nOrder=gpu.temp,cpu.clock\r\n"
                             "[Frames]\r\nMetrics=low1,fps\r\n";
    auto prefs=SensorPrefs::decode(legacy+"ShowNote=0\r\n");
    auto withNote=SensorPrefs::decode(legacy+"ShowNote=1\r\n[Capture]\r\nMode=3\r\n");
    auto clean=prefs.encode();
    check(clean==withNote.encode()&&clean.find("ShowNote=")==clean.npos&&clean.find("Mode=")==clean.npos,
          "retired settings have no effect and are absent on save");
    check(prefs.spacing==1&&withNote.spacing==1&&prefs.frameHeight()==36&&prefs.hudHeight()==withNote.hudHeight(),
          "old profiles default to standard spacing without extra text or empty row");
    for(int spacing=0;spacing<3;++spacing){
        auto p=prefs;
        p.spacing=spacing;
        auto encoded=p.encode();
        auto marker=encoded.find("[HUD]");
        auto key="HudSpacing="+std::to_string(spacing)+"\r\n";
        check(marker!=encoded.npos&&encoded.find(key,marker)!=encoded.npos,
              "save spacing in HUD section");
        auto decoded=SensorPrefs::decode(encoded);
        check(decoded.spacing==spacing&&decoded.encode()==encoded,
              "round-trip all spacing levels");
    }
    for(auto bad:{"-1","3","01","","9","wide","0.5","2 "})
        check(SensorPrefs::decode(legacy+"[HUD]\nHudSpacing="+bad+"\n").spacing==1,
              "invalid spacing falls back to standard");
    check(prefs.style==defaults&&prefs.style.x==1000&&prefs.style.y==0&&prefs.style.size==13&&
          prefs.style.transparency==26&&prefs.style.inset==10,"old settings keep defaults");
    check(defaults.value==RGB(245,249,252)&&defaults.label==RGB(178,201,214)&&
          defaults.background==RGB(13,23,34),"default palette");
    auto& s=prefs.style;
    check(s.decodeLine("HudX=0")&&s.decodeLine("HudY=1000")&&s.decodeLine("HudSize=24")&&
          s.decodeLine("HudTransparency=100")&&s.decodeLine("HudInset=48"),"valid upper boundaries");
    check(s.decodeLine("HudValue=0000ff")&&s.decodeLine("HudLabel=12Ab90")&&
          s.decodeLine("HudBackground=F0000A\r"),"HEX decoding");
    check(s.value==RGB(0,0,255)&&s.label==RGB(18,171,144)&&s.background==RGB(240,0,10),"COLORREF channel order");
    auto text=prefs.encode();
    check(text.find("HudValue=0000FF\r\n")!=text.npos&&text.find("HudLabel=12AB90\r\n")!=text.npos&&
          text.find("HudBackground=F0000A\r\n")!=text.npos,
          "canonical zero-padded RRGGBB");
    auto copy=SensorPrefs::decode(text);
    check(s!=defaults&&copy.style==s&&copy.enabled&&copy.order==prefs.order&&copy.frames==prefs.frames&&
          copy.spacing==1&&copy.encode()==text,"style and other sections round trip");
    for(auto line:{"HudX=-1","HudY=1001","HudSize=9","HudSize=25","HudSize=14px","HudX=1.2",
                   "HudTransparency=101","HudInset=49","HudY=","HudInset=999999999999999999",
                   "HudValue=+10203","HudValue=#12345","HudLabel=1234567","HudBackground=12345",
                   "HudLabel=123450 ","HudBackground=0xFF00","HudLabel=12345g","HudOther=0","Hud",""})
        check(!s.decodeLine(line)&&s==copy.style,"malformed entries leave valid fields intact");
    check(s.decodeLine("HudX=1000")&&s.decodeLine("HudY=0")&&s.decodeLine("HudSize=10")&&
          s.decodeLine("HudTransparency=0")&&s.decodeLine("HudInset=0"),"valid lower boundaries");
    check(s.fontDpi(144)==111&&copy.style.fontDpi(144)==266&&defaults.fontDpi(192)==192,"font DPI");

    RECT screen{-2560,-400,0,1040};
    check(at(defaults.place(screen,609,207,144),-624,-385),"top right on negative monitor, scaled inset");
    check(at(s.place(screen,609,207,144),-609,-400),"flush to edges");
    s=defaults;
    s.setPosition(screen,609,207,144,{-9999,9999});
    check(s.x==0&&s.y==1000&&at(s.place(screen,609,207,144),-2545,818),"drag clamped to bottom left");
    s.x=s.y=500;
    check(at(s.place(screen,609,207,144),-1584,217),"middle anchor rounds to nearest pixel");
    s.x=-40;s.y=9000;
    check(at(s.place(screen,609,207,144),-2545,818),"clamp out-of-range runtime coordinates");
    s=defaults;
    RECT tiny{-15,10,85,110};
    check(at(s.place(tiny,98,92,96),-14,14),"shrink padding independently on tiny axes");
    check(at(s.place(tiny,120,110,96),-15,10),"oversize pinned to top left");
    s.setPosition(tiny,100,80,96,{0,0});
    check(s==defaults,"fixed axes preserve anchors");

    SensorPrefs current;
    current.enabled=true;current.frames={FpsNow,Fps1,Fps01};
    current.order={GpuTemp,GpuLoad,GpuWatts,VramUsed,GpuFreq,GpuVolts,CpuTemp,CpuFreq,CpuWatts,CpuLoad,CpuVolts};
    for(int spacing=0;spacing<3;++spacing)for(int dpi:{96,120,144,192,240})for(int width:{1280,1920,2560,3840,7680}){
        current.spacing=spacing;
        RECT r{-width,-640,0,1520};
        int w=MulDiv(current.hudWidth(),dpi,96),h=MulDiv(current.hudHeight(),dpi,96),pad=MulDiv(s.inset,dpi,96);
        for(int i=0;i<=1000;i++){
            s.x=i;s.y=1000-i;
            POINT p=s.place(r,w,h,dpi);
            check(p.x>=r.left+pad&&p.x+w<=r.right-pad&&p.y>=r.top+pad&&p.y+h<=r.bottom-pad,
                  "overlay stays inside padded monitor");
            s.setPosition(r,w,h,dpi,p);
            check(at(s.place(r,w,h,dpi),p.x,p.y),"place, inverse map and repaint preserve exact pixel");
        }
    }
    std::puts("HUD style: legacy cleanup, spacing, ranges, RGB, roundtrip and 75075 DPI/drag cases passed.");
}
