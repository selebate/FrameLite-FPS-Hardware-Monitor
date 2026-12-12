#pragma once
#include <windows.h>
#include <string>
#include <cmath>
#include <algorithm>
#include <cstdarg>
#include "stats.h"
#include "chart_axis.h"
#include "sensor_editor.h"
#include "hud_layer.h"

namespace fl {
using Text = std::wstring;
constexpr COLORREF bg=RGB(255,255,255),dark=RGB(16,29,43),panel=RGB(243,246,249),
    line=RGB(220,228,235),muted=RGB(92,111,131),ink=RGB(22,37,54),
    mint=RGB(88,229,191),blue=RGB(146,198,255),amber=RGB(255,202,121),
    accent=RGB(0,118,99),danger=RGB(183,63,54),pale=RGB(228,246,240),
    soft=RGB(169,191,208),gridLine=RGB(49,69,85);
constexpr int W=900, H=700, HomeHeight=H;
constexpr int periods[] = {60,120,300};
inline const wchar_t* sourceLabel(int i){
    return i==2?tr(L"RTSS 兼容",L"RTSS"):
           i==1?tr(L"仅内置 PresentMon",L"PresentMon only"):
                tr(L"自动 · 内置优先",L"Auto · PresentMon first");
}

inline Text fmt(const wchar_t* pattern, ...) {
    wchar_t buffer[384]{};
    va_list args;
    va_start(args, pattern);
    _vsnwprintf_s(buffer, _countof(buffer), _TRUNCATE, pattern, args);
    va_end(args);
    return buffer;
}
inline Text fps(double n) { return n > 0 ? fmt(L"%.1f",n) : L"—"; }
inline Text metric(const Reading& r,int col,bool active) {
    if (!r.count) return L"—";
    if(col==FrameMs){
        if(active&&r.stale)return L"—";
        double ms=r.game.meanMs;
        return ms>0?fmt(L"%.2f",ms):L"—";
    }
    if(col==LongestMs)return r.worstMs>0?fmt(L"%.2f",r.worstMs):L"—";
    if(col==FpsAverage)return fps(r.average);
    return fmt(L"%d",col==FpsNow?r.game.fps:col==Fps1?r.game.one:r.game.tenth);
}


using Box=EditorBox;
enum Button { Home,Configure,Refresh,Overlay,Auto,Target,Source,Toggle,Sensors,Reset,Export,
    EditItems,PrevHw,NextHw,Access,EditStyle,SwitchLanguage,NumButtons,
    MetricStart=32,SensorStart=64 };
constexpr Box buttons[NumButtons]={
    {160,0,106,60},{272,0,104,60},{384,0,122,60},{730,8,146,44},
    {67,98,131,30},{24,64,306,34},{204,98,160,30},{752,79,124,40},
    {24,470,132,38},{558,79,72,40},{637,79,106,40},
    {614,471,124,36},{440,473,67,32},{516,473,77,32},
    {382,79,161,40},{746,471,130,36},{508,13,88,34}
};
constexpr Box chartBox{48,302,748,139}, previewBox{352,136,524,272};
struct Model {
    DWORD pid=0,selected=0;
    bool automatic=true,overlay=true,fallback=false,trackingDisplay=false;
    bool needAccess=false,desktop=false,limited=false,frameLost=false,exporting=false;
    DWORD accessError=ERROR_SUCCESS;
    ULONGLONG started=0;
    unsigned duration=0;
    bool rtssSource()const{return source==2||fallback;}
    bool sensorsOnly()const{return limited&&needAccess&&source==1;}
    bool native()const{return !rtssSource()&&!sensorsOnly();}
    bool accessButton()const{return !pid&&(limited||needAccess);}
    SensorPrefs prefs;
    SensorEditor editor;
    RefreshPanel rate;
    Samples samples;
    int sensorPage=0,chart=-1;
    int source=0,period=1,hover=-1,focus=-1;
    Reading r{};
    ChartAxis axis;
    Text target,name,previousName;
    Notice status{L"如需指定游戏，请点击「手动选择游戏」。",L"Choose Select game to monitor a specific process."};
    // Never persist this projection. The editor, source polling and the
    // next elevated launch always use the original, unfiltered selection.
    SensorPrefs available;
    Mask visibleMask=0;
    bool framesShown=false,hideRecentMs=false;
    bool framesReady()const{return r.count&&(!pid||!frameLost);}
    const SensorPrefs& output()const{return limited?available:prefs;}
    bool refreshOutput(bool reconfigure=false){
        if(!limited)return false;
        Mask readable=0;
        if(prefs.enabled)for(auto id:prefs.order){
            const auto& value=samples.data[id];
            if(value.valid()&&std::isfinite(value.value))readable|=bit(id);
        }
        const bool frames=framesReady();
        const bool missingMs=frames&&pid&&r.stale&&prefs.frameVisible(FrameMs);
        if(!reconfigure&&visibleMask==readable&&framesShown==frames&&hideRecentMs==missingMs)return false;
        available=prefs;
        auto& list=available.order;
        list.erase(std::remove_if(list.begin(),list.end(),[&](auto id){return !(readable&bit(id));}),list.end());
        if(!frames)available.frames.clear();
        else if(missingMs)available.frames.erase(std::remove(available.frames.begin(),available.frames.end(),FrameMs),available.frames.end());
        if(reconfigure||readable!=visibleMask){
            sensorPage=0;
            if(hover>=SensorStart||hover==PrevHw||hover==NextHw)hover=-1;
            if(focus==PrevHw||focus==NextHw)focus=-1;
        }
        if((frames!=framesShown||missingMs!=hideRecentMs)&&hover>=MetricStart&&hover<SensorStart)hover=-1;
        visibleMask=readable;framesShown=frames;hideRecentMs=missingMs;
        if(!frames)chart=-1;
        return true;
    }
    int pageHeight()const{return H;}
    int tab()const{return editor.open?Configure:rate.open?Refresh:Home;}
    bool enabled(int i)const{
        switch(i){
        case Access:return !pid;
        case Source:return true;
        case Reset:return pid!=0;
        case Export:return !exporting&&(r.count>0||!previousName.empty());
        default:return true;
        }
    }
    Box metricBox(int slot)const{
        int n=int(output().frames.size()),cols=n>4?3:std::max(1,n);
        int step=n>4?51:102;
        return {43+slot%cols*814/cols,151+slot/cols*step,814/cols,step};
    }
    // Keep the user's HUD order within each device on the overview.
    struct DeviceRow {int group;SensorId ids[4]{};int count=0;};
    int deviceRows(DeviceRow* visible=nullptr)const{
        if(!output().hasHardware())return 0;
        DeviceRows layout(output().order,4);
        if(visible)for(int n=sensorPage*5;n<layout.rows&&n<sensorPage*5+5;++n){
            auto& r=visible[n-sensorPage*5];
            r.group=deviceOf(layout.items[layout.begin[n]]);
            r.count=layout.begin[n+1]-layout.begin[n];
            std::copy_n(layout.items.begin()+layout.begin[n],r.count,r.ids);
        }
        return layout.rows;
    }
    int hwPages()const{return (deviceRows()+4)/5;}
    Box cell(int i)const{
        int rows=std::clamp(deviceRows()-sensorPage*5,1,5);
        int h=160/rows;
        return {185+i%4*169,519+i/4*h,166,h};
    }
    Box box(int i)const{
        if(i>=SensorStart)return cell(i-SensorStart);
        if(i>=MetricStart)return metricBox(i-MetricStart);
        return i>=0&&i<NumButtons?buttons[i]:Box{};
    }
    int hit(int x,int y)const{
        for(int i=0;i<NumButtons;++i){
            if(i==Access&&!accessButton())continue;
            if((i==PrevHw||i==NextHw)&&hwPages()<2)continue;
            if(enabled(i)&&buttons[i].contains(x,y))return i;
        }
        if(y>=151&&y<254)for(int i=0;i<int(output().frames.size());++i)
            if(metricBox(i).contains(x,y))return MetricStart+i;
        if(y>=519&&y<679&&x>=185&&output().hasHardware()){
            DeviceRow rows[5]{};
            int n=std::clamp(deviceRows(rows)-sensorPage*5,1,5);
            int j=(y-519)/(160/n),k=(x-185)/169;
            if(j<n&&k<rows[j].count&&cell(j*4+k).contains(x,y))return SensorStart+j*4+k;
        }
        return -1;
    }
};

#include "compact_hud.h"

class View {
    CompactHud hud_;
    HFONT fonts_[4][60]{};
    Language fontLanguage_=uiLanguage;
    HDC dc_{};
    int dpi_=96;
    void clearFonts(){
        for(auto& row:fonts_)for(auto& f:row)if(f){DeleteObject(f);f=nullptr;}
    }
    bool visible(Box b)const{auto r=bounds(b);return RectVisible(dc_,&r)!=FALSE;}
    void rect(int x,int y,int w,int h,COLORREF color){
        RECT area=bounds({x,y,w,h});
        SetDCBrushColor(dc_,color);
        FillRect(dc_,&area,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    }
    void roundBox(int x,int y,int w,int h,int r,COLORREF fill,COLORREF border=CLR_INVALID){
        RECT a=bounds({x,y,w,h});
        if(!RectVisible(dc_,&a))return;
        SelectObject(dc_,GetStockObject(DC_BRUSH));SetDCBrushColor(dc_,fill);
        SelectObject(dc_,GetStockObject(DC_PEN));SetDCPenColor(dc_,border==CLR_INVALID?fill:border);
        RoundRect(dc_,a.left,a.top,a.right,a.bottom,s(2*r),s(2*r));
    }
    void text(const Text& value,int x,int y,int w,int h,int size=13,COLORREF color=ink,
              int font=0,UINT align=DT_LEFT){
        RECT area=bounds({x,y,w,h});if(!RectVisible(dc_,&area)||value.empty())return;
        font=std::clamp(font,0,int(_countof(fonts_))-1);
        size=std::clamp(size,1,int(_countof(fonts_[0]))-1);
        auto& handle=fonts_[font][size];
        if(!handle)handle=CreateFontW(-s(size),0,0,0,font==2?FW_SEMIBOLD:font==1?FW_BOLD:FW_NORMAL,
            FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,
            DEFAULT_PITCH,font==3?L"Segoe MDL2 Assets":font==2||english()?L"Segoe UI":L"Microsoft YaHei UI");
        SelectObject(dc_,handle);SetTextColor(dc_,color);
        DrawTextW(dc_,value.c_str(),int(value.size()),&area,align|DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
    }
    void stroke(int x,int y,int x2,int y2,COLORREF color){
        SelectObject(dc_,GetStockObject(DC_PEN));SetDCPenColor(dc_,color);
        MoveToEx(dc_,s(x),s(y),nullptr);LineTo(dc_,s(x2),s(y2));
    }
    void chevron(int x,int y,COLORREF color){
        stroke(x-4,y-2,x,y+2,color);stroke(x,y+2,x+5,y-3,color);
    }
    void toggle(int x,int y,bool on){
        roundBox(x,y,34,18,9,on?accent:RGB(162,177,190));
        roundBox(x+(on?19:3),y+3,12,12,6,bg);
    }
    void control(Box b,Text label,bool hot=false,bool enabled=true,bool primary=false,COLORREF color=ink){
        if(!visible(b))return;
        auto fill=primary?(hot?RGB(0,97,78):accent):hot&&enabled?panel:bg;
        if(primary&&!enabled)fill=RGB(136,191,180);
        roundBox(b.x,b.y,b.w,b.h,7,fill,primary?fill:line);
        text(label,b.x,b.y,b.w,b.h,13,!enabled&&!primary?RGB(159,170,183):primary?bg:color,primary?1:0,DT_CENTER);
    }
    void header(const Model& m){
        if(!visible({0,0,W,60}))return;
        rect(0,0,W,60,bg);rect(0,59,W,1,line);
        for(int i=0;i<3;++i){
            int x=24+8*i,hh=i==1?23:i==0?16:13;
            for(int j=0;j<hh;++j)rect(x+j*2/5,40-j,6,1,i==2?RGB(35,178,150):accent);
        }
        text(L"FrameLite",59,6,100,29,20,ink,2);
        text(tr(L"游戏帧率与硬件监控",L"FPS & HARDWARE"),59,31,101,20,10,muted,1);
        const wchar_t* title[]={tr(L"监控概览",L"Overview"),tr(L"悬浮窗",L"Overlay"),tr(L"采集设置",L"Capture")};
        const wchar_t* icon[]={L"\uE9D9",L"\uE7F4",L"\uE9E9"};
        for(int i=0;i<3;++i){
            auto b=buttons[i];bool active=i==m.tab();
            if(!visible(b))continue;
            auto c=active||m.hover==i?accent:muted;
            int content=english()?(i==Home?87:76):(i==Configure?66:80);
            int start=b.x+(b.w-content)/2;
            text(icon[i],start,0,20,60,16,c,3);
            text(title[i],start+24,0,b.w-24,60,14,c,active?1:0);
            if(active)rect(start-3,57,content+7,3,accent);
        }
        const auto lang=buttons[SwitchLanguage];
        bool hot=m.hover==SwitchLanguage||m.focus==SwitchLanguage;
        roundBox(lang.x,lang.y,lang.w,lang.h,7,hot?pale:bg,hot?accent:line);
        text(L"\uE774",lang.x+6,lang.y,20,lang.h,14,hot?accent:muted,3,DT_CENTER);
        text(tr(L"English",L"简体中文"),lang.x+26,lang.y,lang.w-29,lang.h,english()?11:12,hot?accent:ink,1,DT_CENTER);
        const auto badge=m.limited?RGB(255,244,224):pale;
        const auto fg=m.limited?RGB(150,87,19):accent;
        roundBox(609,15,105,30,15,badge);
        text(L"\uEA18",622,15,19,30,14,fg,3,DT_CENTER);
        text(m.limited?tr(L"普通权限",L"Standard"):tr(L"管理员",L"Admin"),643,15,65,30,12,fg,1,DT_CENTER);
        if(m.hover==Overlay)roundBox(730,8,146,44,8,panel);
        text(tr(L"游戏内显示",L"In-game HUD"),731,8,90,44,13,ink,0,DT_RIGHT);toggle(832,21,m.overlay);
    }
    void session(const Model& m){
        if(!visible({0,60,W,78}))return;
        auto hot=[&](int i){return m.hover==i||m.focus==i;};
        roundBox(24,76,39,43,11,pale);
        text(L"\uE7FC",24,76,39,43,22,accent,3,DT_CENTER);
        Text title=m.pid||m.r.count?m.name:m.selected?m.target:m.automatic?tr(L"等待游戏",L"Waiting for a game"):tr(L"选择游戏进程",L"Select game");
        if(hot(Target))roundBox(68,65,262,32,6,panel);
        text(title,76,65,225,32,16,hot(Target)?accent:ink,1);
        chevron(312,82,muted);
        text(tr(L"自动识别",L"Auto"),76,98,66,30,13,hot(Auto)?accent:muted);
        toggle(149,104,m.automatic);
        rect(197,105,1,16,line);
        const wchar_t* source=sourceLabel(m.source);
        if(m.sensorsOnly())source=tr(L"仅硬件",L"Sensors");
        else if(m.fallback)source=m.framesReady()?tr(L"RTSS 回退",L"RTSS fallback"):tr(L"等待 RTSS",L"Waiting for RTSS");
        else if(m.pid&&m.native())source=m.trackingDisplay?tr(L"内置 ETW · 扩展",L"ETW · Extended"):tr(L"内置 PresentMon",L"PresentMon");
        text(source,
            212,98,143,30,12,hot(Source)?accent:muted);
        if(m.accessButton())control(buttons[Access],m.limited?tr(L"以管理员重启",L"Run as admin"):tr(L"查看采集权限",L"Check access"),hot(Access),true,false,m.limited?accent:danger);
        else{
            auto state=m.pid?(m.limited&&!m.framesReady()&&m.output().hasHardware()?tr(L"仅硬件",L"Sensors"):m.r.stale?tr(L"等待帧",L"Waiting"):m.desktop?tr(L"后台采集",L"Background"):tr(L"监控中",L"Active")):m.r.count?tr(L"已停止",L"Stopped"):tr(L"待机",L"Idle");
            roundBox(361,83,96,32,16,m.pid?pale:panel);
            roundBox(374,96,7,7,4,m.pid?accent:muted);
            text(state,383,83,71,32,english()?12:13,m.pid?accent:muted,1,DT_CENTER);
            if(m.r.count)text(fmt(L"%02u:%02u:%02u",m.duration/3600,m.duration/60%60,m.duration%60),463,80,86,38,14,muted,2,DT_CENTER);
        }
        control(buttons[Reset],tr(L"清零",L"Reset"),hot(Reset),m.enabled(Reset));
        control(buttons[Export],m.exporting?tr(L"导出中…",L"Saving…"):tr(L"导出 CSV",L"Export CSV"),hot(Export),m.enabled(Export));
        control(buttons[Toggle],m.pid?tr(L"■  停止监控",L"■  Stop"):m.selected?tr(L"开始监控",L"Start"):tr(L"手动选择游戏",L"Select game"),hot(Toggle),true,!m.pid,m.pid?danger:ink);
    }
    void metrics(const Model& m){
        if(!visible({40,148,820,106}))return;
        if(m.output().frames.empty()){
            text(m.limited&&!m.prefs.frames.empty()?tr(L"等待新的帧时间读数",L"Waiting for frame times"):tr(L"帧率读数已隐藏",L"Frame metrics hidden"),48,158,800,42,20,bg,1);
            text(tr(L"逐帧采集、帧时间曲线和导出仍然可用。",L"Frame capture, the chart and CSV export are still available."),48,201,800,32,13,soft);return;
        }
        for(int i=0;i<int(m.output().frames.size());++i){
            auto id=m.output().frames[i];auto b=m.metricBox(i);
            bool multiRow=b.h<90,hot=m.hover==MetricStart+i;
            if(!visible(b))continue;
            if(hot)roundBox(b.x+1,b.y,b.w-3,b.h,6,RGB(29,52,72));
            if(b.x!=43)rect(b.x,b.y+5,1,b.h-10,gridLine);
            int x=b.x+(b.x==43?8:29),w=b.w-(x-b.x)-10;
            auto v=metric(m.r,id,m.pid!=0);
            Text name=CompactHud::label(id);if(id>=FrameMs)name+=L" (ms)";
            if(multiRow){
                text(name,x,b.y,109,b.h,13,soft,1);
                text(v,x+106,b.y,w-106,b.h,v.size()>6?20:26,CompactHud::color(id),2,DT_RIGHT);
                continue;
            }
            text(name,x,b.y+7,w,22,14,RGB(220,234,244),1);
            const int font=v.size()>7?30:v.size()>5?36:48;
            text(v,x,b.y+27,w,63,font,CompactHud::color(id),2);
            if(hot)text(L"\uE70F",b.x+b.w-37,b.y+5,26,27,13,soft,3,DT_CENTER);
        }
    }

    void plot(const Model& m){
        if(!visible({42,259,820,196}))return;
        rect(47,259,806,1,gridLine);
        text(tr(L"帧时间峰值",L"Frame time peaks"),48,260,english()?134:107,38,14,bg,1);
        text(tr(L"近 12 秒   ·   每 100 ms 取峰值",L"Last 12 seconds   ·   Peak per 100 ms"),english()?197:163,260,300,38,12,soft);
        if(!m.framesReady()){
            text(m.needAccess?tr(L"内置帧率采集权限不足",L"Built-in capture needs more permissions"):m.pid?tr(L"等待首个有效帧间隔",L"Waiting for the first frame interval"):m.automatic?tr(L"进入游戏后自动开始监控",L"Monitoring starts when you enter a game"):tr(L"选择游戏进程即可开始监控",L"Select a game to start monitoring"),
                58,317,784,35,17,bg,1,DT_CENTER);
            text(m.status.text(),56,358,788,28,13,soft,0,DT_CENTER);
            return;
        }
        const auto& p=m.r.peaks;
        const int high=int(std::max_element(p,p+120)-p);
        const int maxMs=m.axis.limit(p[high]);
        auto px=[](int j){return 49+j*745/119;};
        auto height=[&](double ms){return 419-int(std::lround(101*ms/maxMs));};
        auto py=[&](int j){return height(p[j]);};
        auto tick=[&](double ms,bool reference=false){
            int y=height(ms);
            if(ms==0)rect(49,y,746,1,gridLine);
            else for(int x=49;x<795;x+=7)rect(x,y,reference?4:3,1,reference?RGB(65,101,119):gridLine);
            Text label=ms>=1000?fmt(L"%g s",ms/1000):fmt(reference?L"%.1f ms":L"%.0f ms",ms);
            text(label,795,y-11,56,22,11,reference?blue:soft,0,DT_RIGHT);
        };
        tick(0);
        // The 120/60/30 FPS reference lines take the place of nearby
        // ticks, so their labels remain legible in this 101 px plot.
        if(maxMs<=100){
            if(maxMs<=40)tick(1000./120,true);
            tick(1000./60,true);
            if(maxMs>=40)tick(1000./30,true);
            if(maxMs==100){tick(50);tick(75);}
        }else{
            for(int k=1;k<4;++k)tick(maxMs*k/4);
        }
        tick(maxMs);
        int start=0;while(start<119&&p[start]==0)++start;
        // One polygon and two lines for all 120 bins, regardless of the display scale.
        POINT points[122]{};
        int count=0;
        for(int i=start;i<120;++i)points[count++]={s(px(i)),s(py(i))};
        if(count>1){
            points[count]={s(px(119)),s(419)};
            points[count+1]={s(px(start)),s(419)};
            SelectObject(dc_,GetStockObject(DC_BRUSH));SetDCBrushColor(dc_,RGB(24,61,69));
            SelectObject(dc_,GetStockObject(NULL_PEN));Polygon(dc_,points,count+2);
            SelectObject(dc_,GetStockObject(DC_PEN));SetDCPenColor(dc_,mint);
            Polyline(dc_,points,count);
            for(int i=0;i<count;++i)--points[i].y;
            Polyline(dc_,points,count);
        }
        for(int k=0;k<=6;++k)
            text(k==6?Text(tr(L"现在",L"Now")):fmt(L"−%d s",12-2*k),49+k*745/6-(k?28:0),422,57,24,11,soft,0,k?DT_CENTER:DT_LEFT);
        const int pick=m.chart>=0?m.chart:high,x=px(pick),y=py(pick);
        if(m.chart>=0){
            for(int iy=306;iy<418;iy+=6)rect(x,iy,1,3,soft);
            int tx=x>615?x-173:x+9;
            roundBox(tx,305,166,27,5,panel);
            Text label=p[pick]?fmt(tr(L"%.1f 秒前    %.2f ms",L"%.1f s ago    %.2f ms"),(119-pick)/10.,p[pick]):tr(L"该时段无帧间隔",L"No frames in this interval");
            text(label,tx,305,166,27,12,ink,1,DT_CENTER);
        }else if(p[high]){
            text(fmt(L"%.2f ms",p[high]),x>690?x-97:x+10,y-18,90,21,12,amber,2,x>690?DT_RIGHT:DT_LEFT);
        }
        if(p[pick])roundBox(x-3,y-3,7,7,4,amber);
    }
    void hardware(const Model& m){
        if(!visible({0,465,W,235}))return;
        text(tr(L"硬件监控",L"Hardware"),25,470,80,38,16,ink,1);toggle(112,480,m.prefs.enabled);
        text(m.limited&&m.prefs.enabled?fmt(tr(L"可用 %zu / 已选 %zu 项",L"%zu available   ·   %zu selected"),m.output().order.size(),m.prefs.order.size()):
             m.prefs.hasHardware()?fmt(tr(L"%zu 项   ·   每 %u ms 采样",L"%zu selected   ·   Every %u ms"),m.prefs.order.size(),m.prefs.refresh.hardwareMs):
             fmt(tr(L"已停止采样   ·   已保留 %zu 项",L"Paused   ·   %zu selected"),m.prefs.order.size()),164,470,260,38,12,muted);
        if(m.hwPages()>1){
            control(buttons[PrevHw],tr(L"‹  上页",L"‹  Prev"),m.hover==PrevHw);
            control(buttons[NextHw],fmt(L"%d/%d   ›",m.sensorPage+1,m.hwPages()),m.hover==NextHw);
        }
        for(int i:{EditItems,EditStyle}){
            auto b=buttons[i];bool hot=m.hover==i||m.focus==i;
            roundBox(b.x,b.y,b.w,b.h,7,hot?pale:bg,hot?accent:line);
            text(i==EditStyle?L"\uE771":L"\uE70F",b.x+12,b.y,23,b.h,15,accent,3,DT_CENTER);
            text(i==EditStyle?tr(L"外观与位置",L"Appearance"):tr(L"编辑已选项",L"Edit metrics"),b.x+41,b.y,b.w-45,b.h,13,hot?accent:ink);
        }
        roundBox(24,517,852,165,10,bg,line);
        if(!m.prefs.hasHardware()){
            text(tr(L"硬件监控已关闭",L"Hardware monitoring is off"),44,552,810,36,17,muted,1,DT_CENTER);
            text(tr(L"可以只看帧率。开启硬件监控后，会按已选项目读取传感器。",L"Turn on Hardware to see the sensors you selected alongside frame rates."),44,592,810,32,13,muted,0,DT_CENTER);return;
        }
        if(!m.output().hasHardware()){
            text(tr(L"暂时没有可用的硬件读数",L"No sensor readings yet"),44,552,810,36,17,muted,1,DT_CENTER);
            text(tr(L"部分项目需要两次采样。可在「编辑已选项」中查看数据来源。",L"Some metrics need two samples. Open Edit metrics to check their sources."),44,592,810,32,13,muted,0,DT_CENTER);return;
        }
        Model::DeviceRow rows[5]{};
        int count=std::clamp(m.deviceRows(rows)-m.sensorPage*5,1,5);
        const wchar_t* names[]={tr(L"处理器  CPU",L"CPU"),tr(L"内存  RAM",L"RAM"),tr(L"显卡  GPU",L"GPU")};
        const wchar_t* icons[]={L"\uE950",L"\uE964",L"\uE7F4"};
        for(int r=0;r<count;++r){
            auto b=m.cell(r*4);auto& row=rows[r];
            if(r){
                bool same=row.group==rows[r-1].group;
                rect(same?184:26,b.y,same?683:848,1,same?panel:line);
            }
            if(!r||row.group!=rows[r-1].group){
                int band=b.h;
                if(r+1<count&&rows[r+1].group==row.group)band+=b.h;
                roundBox(36,b.y+(band-30)/2,30,30,8,row.group==0?RGB(234,241,253):row.group==2?pale:RGB(251,242,226));
                auto symbol=row.group==0?RGB(56,99,157):row.group==2?accent:RGB(154,108,49);
                text(icons[row.group],37,b.y,28,band,17,symbol,3,DT_CENTER);
                text(names[row.group],76,b.y,101,band,13,ink,1);
            }
            for(int j=0;j<row.count;++j){
                b=m.cell(r*4+j);if(!visible(b))continue;
                auto id=row.ids[j];const auto& v=m.samples.data[id];
                bool hot=m.hover==SensorStart+r*4+j;
                if(hot)roundBox(b.x,b.y+2,b.w,b.h-4,6,pale);
                auto label=CompactHud::rowLabel(id);
                // Reserve extra value space for the Windows estimate marker
                // and five-digit VRAM clocks even with longer English labels.
                int offset=english()?(label.size()<=5?57:label.size()<=7?65:74):
                                     (label.size()<=3?53:label.size()==4?65:70);
                text(label,b.x+10,b.y,offset-11,b.h,12,hot?accent:muted);
                auto value=v.display(id);
                int size=value.size()>10?12:value.size()>7?14:15;
                text(value,b.x+offset,b.y,b.w-offset-10,b.h,size,v.valid()?(hot?accent:ink):muted,2);
                if(hot&&value.size()<9)text(L"\uE70F",b.x+b.w-22,b.y,18,b.h,11,accent,3,DT_CENTER);
                if(j&&b.h>28)rect(b.x,b.y+(b.h-16)/2,1,16,line);
            }
        }
    }
    void ordinaryPanel(const Model& m){
        // No FPS placeholders, empty chart or simulated sensor values here.
        const auto& p=m.output();
        const bool hardware=p.hasHardware();
        text(hardware?tr(L"可用硬件预览",L"Available sensors"):tr(L"等待可用数据",L"Waiting for data"),48,152,350,34,17,bg,1);
        text(hardware?tr(L"仅显示已读取的项目",L"Only available readings are shown"):tr(L"勾选和排序已保留",L"Your selection and order are saved"),425,153,426,32,12,soft,0,DT_RIGHT);
        rect(48,195,802,1,gridLine);
        if(hardware){
            int cap=std::min(758*dpi_/p.hudWidth(),153*dpi_/p.hudHeight());
            if(hud_.render(m,p,std::max(1,std::min(p.style.fontDpi(dpi_),cap)))){
                const auto& layer=hud_.layer();
                layer.blit(dc_,s(450)-layer.width()/2,s(283)-layer.height()/2);
            }
        }else{
            text(m.prefs.enabled?tr(L"等待传感器返回读数",L"Waiting for sensor readings"):tr(L"硬件监控已关闭",L"Hardware monitoring is off"),49,237,802,42,17,bg,1,DT_CENTER);
            text(m.prefs.enabled?tr(L"部分项目需等待两次采样，也可以点击「编辑已选项」查看原因。",L"Some metrics need two samples. Open Edit metrics for details."):
                tr(L"打开下方「硬件监控」即可查看可用的硬件数据。",L"Turn on Hardware below to view available sensor readings."),49,284,802,27,13,soft,0,DT_CENTER);
        }
        rect(48,371,802,1,gridLine);
        text(m.needAccess?tr(L"内置帧率采集权限不足",L"Built-in capture needs more permissions"):m.pid?tr(L"等待游戏帧数据",L"Waiting for game frames"):m.automatic?tr(L"正在等待前台游戏",L"Waiting for a game in the foreground"):tr(L"请手动选择游戏",L"Select a game to begin"),
             48,381,802,27,13,m.needAccess?amber:mint,1);
        text(m.status.text(),48,410,802,30,13,soft);
    }
    void drawPanel(const Model& m){
        rect(0,60,W,H-60,bg);session(m);
        if(visible({24,138,852,322})){
            roundBox(24,138,852,322,13,dark);
            if(m.limited&&!m.framesReady())ordinaryPanel(m);
            else{metrics(m);plot(m);}
        }
        hardware(m);
    }
    #include "draw_rates.inl"
    #include "draw_editor.inl"
public:
    ~View(){clearFonts();}
    bool presentHud(HWND h,const Model& m,POINT position){
        return hud_.render(m,m.output(),dpi_)&&hud_.layer().show(h,position);
    }
    void dropHud(){hud_.releaseSurface();}
    void dpi(int value){if(dpi_!=value){clearFonts();landscape_.clear();dpi_=value;}}
    int s(int n)const{return MulDiv(n,dpi_,96);}
    int logical(int px)const{return MulDiv(px,96,dpi_);}
    RECT bounds(Box b)const{return {s(b.x),s(b.y),s(b.x+b.w),s(b.y+b.h)};}
    void paint(HDC dc,const Model& m,bool hud){
        if(hud){hud_.paint(dc,m,dpi_);return;}
        if(fontLanguage_!=uiLanguage){clearFonts();fontLanguage_=uiLanguage;}
        if(!m.editor.open)landscape_.clear();
        dc_=dc;
        int saved=SaveDC(dc_);SetBkMode(dc_,TRANSPARENT);
        header(m);
        if(m.rate.open)drawRates(m);
        else if(m.editor.open){if(m.editor.styling)drawStyle(m);else drawEditor(m);}
        else drawPanel(m);
        if(m.focus>=0&&m.tab()==Home){auto a=bounds(m.box(m.focus));DrawFocusRect(dc_,&a);}
        RestoreDC(dc_,saved);
    }
};
} // namespace fl
