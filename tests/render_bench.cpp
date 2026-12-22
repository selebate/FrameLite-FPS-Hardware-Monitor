// Offscreen GDI microbenchmark. Run with the same compiler settings for the
// baseline and candidate. Does not create an ETW session or query any sensor.
#include "paint_buffer.h"
#include <psapi.h>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <chrono>
#include <vector>
using namespace fl;

namespace {
using Clock=std::chrono::steady_clock;
using Kilobytes=long long;
struct Memory {
    Kilobytes committed,resident;
    static Memory read(){
        PROCESS_MEMORY_COUNTERS_EX pm{};
        if(!GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pm),sizeof(pm)))std::abort();
        return {Kilobytes(pm.PrivateUsage/1024),Kilobytes(pm.WorkingSetSize/1024)};
    }
};
template<class F>
void measure(const char* title,int loops,F frame){
    for(int i=0;i<8;++i)frame(i);
    GdiFlush();
    std::vector<double> times;
    for(int r=0;r<7;++r){
        auto start=Clock::now();
        for(int i=0;i<loops;++i)frame(i);
        GdiFlush();
        times.push_back(std::chrono::duration<double,std::micro>(Clock::now()-start).count()/loops);
    }
    std::sort(times.begin(),times.end());
    std::printf("%-27s median %9.2f us\n",title,times[times.size()/2]);
}
void sample(Model& m){
    m.pid=17;m.name=L"Sample.exe";m.duration=243;
    m.r.count=12370;m.r.average=122.45;m.r.worstMs=24.3;m.r.stale=false;
    m.r.game={121,121,85,52,8.26};m.r.details={16.6,8.3,11.4,24.8};
    for(int j=0;j<120;++j)m.r.peaks[j]=j==88?24.3:8.3+(j%7)*.15;
    auto& p=m.prefs;
    p.frames={FpsNow,Fps1,Fps01,NativeMs};
    p.enabled=true;p.columns=3;p.spacing=0;p.singleRow=true;
    p.style.size=15;p.style.transparency=51;
    p.order={GpuTemp,GpuLoad,VramUsed,GpuWatts,GpuFreq,GpuVolts,CpuVolts,CpuTemp,CpuFreq,CpuWatts,CpuLoad};
    for(auto id:p.order)m.samples.data[id]={42.5,Origin::Windows};
    m.samples.data[GpuVolts].value=.965;m.samples.data[CpuVolts].value=1.12;
    m.samples.data[GpuFreq].value=2700;m.samples.data[CpuFreq].value=5220;
    m.samples.data[GpuWatts].value=341.3;
}
void overlay(){
    Model m;sample(m);
    CompactHud hud;
    auto& p=m.prefs;
    auto draw=[&]{if(!hud.render(m,p,p.style.fontDpi(144)))std::abort();};
    auto before=Memory::read();
    draw();GdiFlush();
    auto now=Memory::read();
    std::printf("HUD %dx%d initial delta %lld KiB committed, %lld KiB resident\n",hud.layer().width(),hud.layer().height(),
                now.committed-before.committed,now.resident-before.resident);
    measure("HUD 15 static",180,[&](int){draw();});
    measure("HUD 15 changing FPS",140,[&](int i){
        m.r.game.fps=112+i%20;m.r.details.nativeMs=13+i%19*.13;draw();
    });
    measure("HUD 15 all sensors",110,[&](int i){
        m.r.game.fps=100+i%20;
        for(auto id:p.order)m.samples.data[id].value+=i%2?1.01:-1.01;
        draw();
    });
    p.singleRow=false;p.spacing=1;p.style.skin=Skin::Glass;
    measure("Glass grouped changing FPS",100,[&](int i){m.r.game.fps=95+i%30;draw();});
    p.enabled=false;p.style.skin=Skin::Classic;p.style.size=13;
    measure("FPS only changing",300,[&](int i){m.r.game.fps=105+i%30;draw();});
}
void panel(int w,int h,Skin skin,bool verify){
    Model m;sample(m);
    m.prefs.windowSkin=skin;
    View view;view.dpi(m.page.fit(w,h,144));
    HWND window=CreateWindowExW(WS_EX_NOACTIVATE,L"STATIC",nullptr,WS_POPUP,0,0,w,h,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    HDC dc=CreateCompatibleDC(nullptr);
    BITMAPINFO info{};auto& header=info.bmiHeader;
    header.biSize=sizeof(header);header.biWidth=w;header.biHeight=-h;header.biPlanes=1;header.biBitCount=32;
    void* bits=nullptr;
    auto bmp=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    if(!window||!dc||!bmp)std::abort();
    auto old=SelectObject(dc,bmp);
    PatBlt(dc,0,0,w,h,BLACKNESS);GdiFlush();
    PaintBuffer buf;
    RECT full{0,0,w,h};
    auto dashboard=view.bounds(m.page.dashboard());
    auto one=view.bounds(m.metricBox(2));
    auto before=Memory::read();
    buf.present(window,dc,full,view,m,false);GdiFlush();
    auto now=Memory::read();
    const char* material=skin==Skin::Glass?"glass":skin==Skin::Midnight?"midnight":
                         skin==Skin::Terracotta?"terracotta":"classic";
    std::printf("Panel %s %dx%d delta %lld KiB committed, %lld KiB resident\n",material,w,h,
                now.committed-before.committed,now.resident-before.resident);
    if(verify){
        // Compare the actual blits to one unclipped render at the same
        // resolution. Include partial paints starting inside a strip.
        m.r.game.fps=109;m.r.details.nativeMs=9.17;m.r.peaks[91]=19.8;
        buf.present(window,dc,dashboard,view,m,false);
        m.hover=MetricStart+2;
        buf.present(window,dc,one,view,m,false);
        GdiFlush();
        auto pixels=static_cast<const DWORD*>(bits);
        const std::vector<DWORD> result(pixels,pixels+size_t(w)*h);
        PatBlt(dc,0,0,w,h,BLACKNESS);
        View reference;reference.dpi(m.page.fit(w,h,144));
        reference.paint(dc,m,false);GdiFlush();
        size_t errors=0;
        for(size_t i=0;i<result.size();++i)if((pixels[i]^result[i])&0xffffff){
            if(!errors)std::fprintf(stderr,"First mismatch at (%zu,%zu), skin %d, %dx%d\n",i%w,i/w,int(skin),w,h);
            ++errors;
        }
        if(errors){std::fprintf(stderr,"%zu different pixels\n",errors);std::exit(1);}
    }else if(w==1350){
        measure("Panel one metric hover",60,[&](int i){
            m.hover=i%2?MetricStart+2:-1;buf.present(window,dc,one,view,m,false);
        });
        measure("Panel chart and metrics",22,[&](int i){
            m.r.game.fps=120+i;m.r.peaks[89]=8.+i*.1;buf.present(window,dc,dashboard,view,m,false);
        });
        measure("Panel full paint",12,[&](int){buf.present(window,dc,full,view,m,false);});
    }
    SelectObject(dc,old);DeleteObject(bmp);DeleteDC(dc);DestroyWindow(window);
}
}
int main(int argc,char** argv){
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    setLanguage(Language::Chinese);
    const bool verify=argc>1&&!std::strcmp(argv[1],"--check");
    if(!verify)overlay();
    for(auto width:{1350,3840})for(auto skin:{Skin::Classic,Skin::Glass})
        panel(width,width==1350?1050:2100,skin,verify);
    if(verify){
        setLanguage(Language::English);
        for(auto skin:{Skin::Classic,Skin::Glass,Skin::Midnight,Skin::Terracotta})
            panel(2473,1551,skin,true);
        std::puts("Tiled paints and partial updates match the full image.");
    }
}
