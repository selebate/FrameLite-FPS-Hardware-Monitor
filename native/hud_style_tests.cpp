#include "sensors.h"
#include "pixel_shift.h"
#include <cstdio>
#include <cstdlib>

using namespace fl;

static void check(bool ok,const char* message){
    if(!ok){std::fprintf(stderr,"HUD style failed: %s\n",message);std::exit(1);}
}
static bool at(POINT p,int left,int top){return p.x==left&&p.y==top;}

static void glassSettings(const std::string& legacy){
    auto p=SensorPrefs::decode(legacy);
    const auto normal=p.style;
    check(normal.skin==Skin::Classic,"legacy HUD uses original material");
    p.style.skin=Skin::Glass;
    check(p.style!=normal,"glass participates in style changes");
    const auto saved=p.encode();
    const auto restored=SensorPrefs::decode(saved);
    check(restored.style==p.style&&restored.encode()==saved&&
          saved.find("HudSkin=1\r\n",saved.find("[HUD]"))!=saved.npos,"HUD glass round trip");
    for(auto bad:{"2","-1","01","1.0","true","1 ","","1234"}){
        std::string row=std::string("HudGlass=")+bad;
        check(!p.style.decodeLine(row)&&p.style.skin==Skin::Glass&&
              SensorPrefs::decode(legacy+row+"\r\n").style.skin==Skin::Classic,"invalid HUD glass preference");
    }
    check(p.style.decodeLine("HudGlass=0\r")&&p.style==normal,"restore original material");
}

static void singleRowSettings(const std::string& legacy){
    const auto original=SensorPrefs::decode(legacy);
    check(!original.singleRow,"legacy HUD stays grouped");
    for(auto bad:{"-1","2","","01","true","1 ","1.0"})
        check(!SensorPrefs::decode(legacy+"[HUD]\nHudSingleRow="+bad+"\n").singleRow,
              "invalid single-row flag cannot opt a user into a new layout");
    for(int spacing=0;spacing<3;++spacing)for(int columns:{2,3,4}){
        auto p=original;
        p.columns=columns;p.spacing=spacing;
        p.style.x=317;p.style.y=891;p.style.size=20;p.style.inset=27;p.style.transparency=81;
        auto grouped=p.encode();
        p.singleRow=true;
        auto text=p.encode();
        auto marker=text.find("[HUD]");
        auto flag=text.find("HudSingleRow=1\r\n",marker);
        check(flag!=text.npos&&flag<text.find("\r\n[",marker),"single-row style saved under HUD");
        auto copy=SensorPrefs::decode(text);
        check(copy.singleRow&&copy.encode()==text,"single-row flag survives restart");
        copy.singleRow=false;
        check(copy.encode()==grouped&&!SensorPrefs::decode(copy.encode()).singleRow,
              "returning to grouped preserves columns, spacing, selection, order and position");
    }
}

static void singleRowPlacement(){
    SensorPrefs p;
    p.enabled=p.singleRow=true;
    p.frames={FpsNow,Fps1,Fps01,FpsAverage,FrameMs,LongestMs};
    p.order.clear();
    for(int i=0;i<SensorCount;++i)p.order.push_back(SensorId(i));
    p.style.size=24;p.style.inset=48;
    for(int spacing=0;spacing<3;++spacing)for(int dpi:{96,144,192,240}){
        p.spacing=spacing;
        for(int screenWidth:{1280,1920,2560,3840,7680,15360}){
            RECT bounds{-screenWidth,-640,0,440};
            int pad=MulDiv(p.style.inset,dpi,96);
            int available=screenWidth-2*pad;
            for(int pos:{0,500,1000}){
                p.style.x=pos;p.style.y=1000-pos;
                const auto saved=p.style;
                int scale=p.fitDpi(dpi,available,1080-2*pad);
                int w=MulDiv(p.hudWidth(),scale,96),h=MulDiv(p.hudHeight(),scale,96);
                check(scale>0&&scale<=saved.fontDpi(dpi)&&w>0&&w<=8192&&h>0&&
                      w<=available&&h<=1080-2*pad,"66 metrics fit the padded screen and DIB limit");
                auto pt=p.style.place(bounds,w,h,dpi);
                check(pt.x>=bounds.left+pad&&pt.x+w<=bounds.right-pad&&
                      pt.y>=bounds.top+pad&&pt.y+h<=bounds.bottom-pad&&p.style==saved,
                      "fitting a single row preserves anchors, inset and preferred font size");
            }
        }
    }
    p.frames={FpsNow};p.enabled=false;
    check(p.fitDpi(144,1920,1080)==p.style.fontDpi(144),"short strips retain their requested font");
}

static void pixelShiftTests(){
    const std::string legacy="[HUD]\nHudX=500\nHudY=0\nHudSize=14\nHudInset=2\nHudSingleRow=1\n";
    auto p=SensorPrefs::decode(legacy);
    const auto original=p.encode();
    check(!p.oledShift,"OLED shift is opt-in");
    for(const auto* bad:{"-1","2","","01","1 ","true"})
        check(!SensorPrefs::decode(legacy+"HudOledShift="+bad+"\n").oledShift,"malformed OLED flag");
    p.oledShift=true;
    auto loaded=SensorPrefs::decode(p.encode());
    check(loaded.oledShift&&loaded.encode()==p.encode(),"OLED toggle persisted");
    loaded.oledShift=false;
    check(loaded.encode()==original,"OLED toggle preserves the entire profile");
    constexpr auto interval=PixelShift::interval;
    static_assert(interval==120000);
    PixelShift clock;
    check(!clock.advance(0,true,true)&&!clock.advance(10000,true,false),"pause after ten seconds");
    check(!clock.advance(600000,true,false)&&!clock.advance(900000,true,true),"hidden time ignored");
    check(!clock.advance(1009999,true,true)&&clock.advance(1010000,true,true)&&at(clock.offset(),1,0),
          "resuming uses remaining visible time");
    check(clock.advance(8000000,true,true)&&at(clock.offset(),2,0)&&!clock.advance(8000001,true,true),
          "late tick takes one step only");
    check(clock.advance(8000002,false,true)&&at(clock.offset(),0,0),"disable clears offset");
    RECT screen{-3840,-137,0,2023};
    for(int dpi:{96,144,240})for(int x:{0,500,1000})for(int y:{0,500,1000}){
        auto style=p.style;style.x=x;style.y=y;
        int pad=MulDiv(style.inset,dpi,96);
        for(int spare:{0,1,2,3,4,1600}){
            SIZE extent{3840-2*pad-spare,2160-2*pad-spare};
            auto base=style.place(screen,extent.cx,extent.cy,dpi),last=base;
            PixelShift walk;
            bool visited[5][5]{};
            check(!walk.advance(1,true,true),"initial position unchanged");
            for(unsigned n=1;n<=PixelShift::steps;++n){
                check(walk.advance(1+interval*n,true,true),"clocked single step");
                auto pt=walk.position(base,screen,extent,pad);
                auto dx=pt.x-base.x,dy=pt.y-base.y;
                check(std::abs(dx)<=2&&std::abs(dy)<=2&&std::abs(pt.x-last.x)+std::abs(pt.y-last.y)<=1,
                      "never jumps more than one physical pixel or drifts");
                check(pt.x>=screen.left+pad&&pt.y>=screen.top+pad&&pt.x+extent.cx<=screen.right-pad&&
                      pt.y+extent.cy<=screen.bottom-pad,"all anchors and near-full-screen overlays preserve insets");
                if(spare>=4&&x==500&&y==500){
                    check(!visited[2+dx][2+dy],"distinct positions in an unobstructed cycle");
                    visited[2+dx][2+dy]=true;
                }
                last=pt;
            }
            check(at(last,base.x,base.y),"exact cycle return");
        }
    }
    std::puts("OLED shift passed: 24-step loop, pause, resume, no catch-up burst, saved anchors and screen edges.");
}

int main(){
    pixelShiftTests();
    const HudStyle defaults;
    const std::string legacy="[Hardware]\r\nEnabled=1\r\nOrder=gpu.temp,cpu.clock\r\n"
                             "[Frames]\r\nMetrics=low1,fps\r\n";
    singleRowSettings(legacy);
    glassSettings(legacy);
    singleRowPlacement();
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
    std::puts("HUD style: legacy cleanup, single-row persistence and placement, spacing, ranges, RGB, roundtrip and 75075 DPI/drag cases passed.");
}
