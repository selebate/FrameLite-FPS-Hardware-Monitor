#pragma once
#include <windows.h>
#include <string>
#include <cmath>
#include <algorithm>
#include <optional>
#include <cstdarg>
#include "stats.h"
#include "chart_axis.h"
#include "sensor_editor.h"
#include "hud_layer.h"

namespace fl {
using Text = std::wstring;
constexpr COLORREF bg=RGB(255,255,255),dark=RGB(15,29,47),panel=RGB(237,243,248),
    canvas=RGB(245,248,251),line=RGB(214,225,235),muted=RGB(84,105,128),ink=RGB(22,37,54),
    mint=RGB(88,229,191),blue=RGB(146,198,255),amber=RGB(255,202,121),
    accent=RGB(0,115,98),danger=RGB(183,63,54),pale=RGB(222,246,239),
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
enum Button { Home,Configure,Refresh,Overlay,Auto,Target,Source,Toggle,Sensors,Reset,AutoExport,
    EditItems,PrevHw,NextHw,Access,EditStyle,SwitchLanguage,NumButtons,
    MetricStart=32,SensorStart=64 };
constexpr Box buttons[NumButtons]={
    {160,0,106,60},{272,0,104,60},{384,0,122,60},{730,8,146,44},
    {67,98,131,30},{24,64,306,34},{204,98,160,30},{752,79,124,40},
    {24,470,132,38},{537,79,63,40},{608,79,136,40},
    {614,471,124,36},{440,473,67,32},{516,473,77,32},
    {370,79,158,40},{746,471,130,36},{508,13,88,34}
};
constexpr Box chartBox{48,302,748,139}, previewBox{352,136,524,272};
struct Model {
    DWORD pid=0,selected=0;
    bool automatic=true,overlay=true,fallback=false,trackingDisplay=false;
    bool needAccess=false,desktop=false,limited=false,frameLost=false,exporting=false;
    bool exportFailed=false,exportSaved=false;
    int exportSlide=-1;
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
        case AutoExport:return true;
        default:return true;
        }
    }
    bool canExport()const{return !exporting&&(exportFailed||r.count||!previousName.empty());}
    bool rateEnabled(int i)const{
        return i==RefreshPanel::ExportNow?canExport():RefreshPanel::enabled(i,pid!=0);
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
    // A small pen is selected for one path only. Restore before deleting it.
    void path(POINT* points,int count,int width,COLORREF color){
        HPEN pen=CreatePen(PS_SOLID,std::max(1,s(width)),color);
        if(!pen)return;
        auto old=SelectObject(dc_,pen);
        Polyline(dc_,points,count);
        SelectObject(dc_,old);
        DeleteObject(pen);
    }
    void waitingGlyph(int cy){
        for(int r:{26,20,15}){
            auto color=r==26?RGB(20,51,65):r==20?RGB(20,68,79):RGB(20,85,90);
            roundBox(450-r,cy-r,2*r,2*r,r,color);
        }
        POINT pulse[]={{s(438),s(cy)},{s(443),s(cy)},{s(447),s(cy-7)},{s(452),s(cy+7)},
                       {s(456),s(cy-2)},{s(458),s(cy)},{s(462),s(cy)}};
        path(pulse,_countof(pulse),2,mint);
    }
    static COLORREF mix(COLORREF a,COLORREF b,int weight){
        auto channel=[=](int x,int y){return (x*(100-weight)+y*weight+50)/100;};
        return RGB(channel(GetRValue(a),GetRValue(b)),channel(GetGValue(a),GetGValue(b)),
                   channel(GetBValue(a),GetBValue(b)));
    }
    void gradient(Box b,int radius,COLORREF left,COLORREF right){
        auto r=bounds(b);
        if(!RectVisible(dc_,&r))return;
        int saved=SaveDC(dc_);
        HRGN clip=saved?CreateRoundRectRgn(r.left,r.top,r.right+1,r.bottom+1,s(2*radius),s(2*radius)):nullptr;
        bool ok=false;
        if(clip&&ExtSelectClipRgn(dc_,clip,RGN_AND)!=ERROR){
            auto vertex=[](LONG x,LONG y,COLORREF c){
                return TRIVERTEX{x,y,COLOR16(GetRValue(c)*257),COLOR16(GetGValue(c)*257),COLOR16(GetBValue(c)*257),0};
            };
            TRIVERTEX v[]={vertex(r.left,r.top,left),vertex(r.right,r.bottom,right)};
            GRADIENT_RECT range{0,1};
            ok=GradientFill(dc_,v,2,&range,1,GRADIENT_FILL_RECT_H)!=FALSE;
        }
        if(clip)DeleteObject(clip);
        if(saved)RestoreDC(dc_,saved);
        if(!ok)roundBox(b.x,b.y,b.w,b.h,radius,left);
    }
    void sheet(Box b,int radius=11){
        if(!visible({b.x-1,b.y,b.w+2,b.h+3}))return;
        roundBox(b.x-1,b.y+2,b.w+2,b.h+1,radius+1,RGB(232,238,244));
        roundBox(b.x,b.y,b.w,b.h,radius,bg,line);
    }
    void chevron(int x,int y,COLORREF color){
        stroke(x-4,y-2,x,y+2,color);stroke(x,y+2,x+5,y-3,color);
    }
    void toggle(int x,int y,bool on,int slide=-1){
        int pct=slide<0?(on?100:0):std::clamp(slide,0,100);
        auto track=mix(RGB(163,178,194),accent,pct);
        int knob=x+3+MulDiv(16,pct,100);
        roundBox(x,y,34,18,9,track);
        roundBox(knob,y+4,12,12,6,mix(track,dark,25));
        roundBox(knob,y+3,12,12,6,bg);
    }
    void control(Box b,Text label,bool hot=false,bool enabled=true,bool primary=false,COLORREF color=ink){
        if(!visible(b))return;
        auto fill=primary?(hot?RGB(0,97,78):accent):hot&&enabled?panel:bg;
        if(primary&&!enabled)fill=RGB(136,191,180);
        if(primary&&enabled)gradient(b,9,fill,hot?RGB(0,123,106):RGB(0,140,118));
        else roundBox(b.x,b.y,b.w,b.h,9,hot&&enabled?pale:fill,hot&&enabled?RGB(132,202,187):line);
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
            if(active||m.hover==i)roundBox(b.x+3,11,b.w-6,38,10,active?pale:panel);
            auto c=active||m.hover==i?accent:muted;
            int content=english()?(i==Home?87:76):(i==Configure?66:80);
            int start=b.x+(b.w-content)/2;
            text(icon[i],start,0,20,60,16,c,3);
            text(title[i],start+24,0,b.w-24,60,14,c,active?1:0);
            if(active)roundBox(b.x+b.w/2-14,55,28,3,1,accent);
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
        gradient({24,77,40,42},12,RGB(202,241,231),RGB(222,240,248));
        text(L"\uE7FC",24,77,40,42,22,accent,3,DT_CENTER);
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
            roundBox(360,83,94,32,16,m.pid?pale:panel);
            roundBox(368,92,14,14,7,m.pid?RGB(179,235,217):line);
            roundBox(372,96,6,6,3,m.pid?accent:muted);
            text(state,381,83,71,32,english()?12:13,m.pid?accent:muted,1,DT_CENTER);
            if(m.r.count)text(fmt(L"%02u:%02u:%02u",m.duration/3600,m.duration/60%60,m.duration%60),455,80,80,38,14,muted,2,DT_CENTER);
        }
        control(buttons[Reset],tr(L"清零",L"Reset"),hot(Reset),m.enabled(Reset));
        auto b=buttons[AutoExport];
        if(visible(b)){
            bool on=m.prefs.exportOnEnd;
            roundBox(b.x,b.y,b.w,b.h,9,on?pale:bg,hot(AutoExport)?accent:on?RGB(170,224,209):line);
            text(tr(L"结束时导出",L"Auto CSV"),b.x+4,b.y,84,b.h,13,on||hot(AutoExport)?accent:ink,1,DT_CENTER);
            toggle(b.x+91,b.y+11,on,m.exportSlide);
        }
        if(m.pid){
            auto stop=buttons[Toggle];
            roundBox(stop.x,stop.y,stop.w,stop.h,9,hot(Toggle)?RGB(255,225,222):RGB(255,241,239),RGB(247,202,196));
            roundBox(stop.x+(english()?35:24),stop.y+15,10,10,3,danger);
            text(tr(L"停止监控",L"Stop"),stop.x+15,stop.y,stop.w-12,stop.h,13,danger,1,DT_CENTER);
        }else control(buttons[Toggle],m.selected?tr(L"开始监控",L"Start"):tr(L"手动选择游戏",L"Select game"),hot(Toggle),true,true);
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
            auto tone=CompactHud::color(id);
            auto tile=mix(RGB(24,40,60),tone,hot?15:5);
            int top=b.y+(multiRow?2:0),ht=b.h-(multiRow?4:0);
            roundBox(b.x+4,top,b.w-8,ht,10,tile,mix(tile,tone,hot?55:12));
            int x=b.x+19,w=b.w-37;
            auto v=metric(m.r,id,m.pid!=0);
            Text name=CompactHud::label(id);if(id>=FrameMs)name+=L" (ms)";
            if(multiRow){
                text(name,x,b.y,109,b.h,13,soft,1);
                text(v,x+106,b.y,w-106,b.h,v.size()>6?20:26,CompactHud::color(id),2,DT_RIGHT);
                continue;
            }
            roundBox(x+1,b.y+15,6,6,3,tone);
            text(name,x+14,b.y+7,w-14,22,14,RGB(224,238,249),1);
            const int font=v.size()>7?30:v.size()>5?36:48;
            text(v,x,b.y+27,w,63,font,tone,2);
            if(hot)text(L"\uE70F",b.x+b.w-37,b.y+5,26,27,13,soft,3,DT_CENTER);
        }
    }

    bool exportHint(const Model& m,int y){
        auto hint=m.exportFailed?tr(L"导出失败，请在采集设置中重试",L"Export failed. Retry under Capture."):
            m.exporting?tr(L"正在保存帧记录…",L"Saving frame data…"):
            m.exportSaved?tr(L"已保存至 reports 文件夹",L"Saved to the reports folder"):
            m.hover==AutoExport||m.focus==AutoExport?
                (m.prefs.exportOnEnd?tr(L"结束时自动保存 CSV 和 JSON",L"Save CSV and JSON when capture ends"):
                tr(L"自动导出已关，退出时不会询问",L"Auto CSV is off. Exit without prompting.")):nullptr;
        if(!hint)return false;
        text(hint,511,y,340,32,12,m.exportFailed?amber:m.exportSaved?mint:soft,1,DT_RIGHT);
        return true;
    }
    void plot(const Model& m){
        if(!visible({42,259,820,196}))return;
        rect(47,259,806,1,gridLine);
        text(tr(L"帧时间峰值",L"Frame time peaks"),48,260,english()?134:107,38,14,bg,1);
        text(tr(L"近 12 秒   ·   每 100 ms 取峰值",L"Last 12 seconds   ·   Peak per 100 ms"),english()?197:163,260,300,38,12,soft);
        exportHint(m,263);
        if(!m.framesReady()){
            waitingGlyph(331);
            text(m.needAccess?tr(L"内置帧率采集权限不足",L"Built-in capture needs more permissions"):m.pid?tr(L"等待首个有效帧间隔",L"Waiting for the first frame interval"):m.automatic?tr(L"进入游戏后自动开始监控",L"Monitoring starts when you enter a game"):tr(L"选择游戏进程即可开始监控",L"Select a game to start monitoring"),
                58,361,784,35,17,bg,1,DT_CENTER);
            text(m.status.text(),56,396,788,28,13,soft,0,DT_CENTER);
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
        // All three strokes share the actual 120-bin path. No animation or
        // extra sampling loop is needed to give the chart a soft edge.
        POINT points[122]{};
        int count=0;
        for(int i=start;i<120;++i)points[count++]={s(px(i)),s(py(i))};
        if(count>1){
            points[count]={s(px(119)),s(419)};
            points[count+1]={s(px(start)),s(419)};
            SelectObject(dc_,GetStockObject(DC_BRUSH));SetDCBrushColor(dc_,RGB(18,65,76));
            SelectObject(dc_,GetStockObject(NULL_PEN));Polygon(dc_,points,count+2);
            path(points,count,6,RGB(22,69,82));
            path(points,count,4,RGB(30,111,112));
            path(points,count,2,mint);
            if(p[119]&&high!=119&&m.chart<0){
                roundBox(px(119)-5,py(119)-5,10,10,5,RGB(31,101,107));
                roundBox(px(119)-3,py(119)-3,6,6,3,mint);
            }
        }
        for(int k=0;k<=6;++k)
            text(k==6?Text(tr(L"现在",L"Now")):fmt(L"−%d s",12-2*k),49+k*745/6-(k?28:0),422,57,24,11,soft,0,k?DT_CENTER:DT_LEFT);
        const int pick=m.chart>=0?m.chart:high,x=px(pick),y=py(pick);
        if(p[pick]){
            roundBox(x-7,y-7,14,14,7,RGB(95,81,61));
            roundBox(x-5,y-5,10,10,5,RGB(169,125,68));
            roundBox(x-3,y-3,6,6,3,amber);
        }
        if(m.chart>=0){
            for(int iy=306;iy<418;iy+=6)rect(x,iy,1,3,soft);
            int tx=x>615?x-173:x+9;
            roundBox(tx,307,166,27,7,dark);
            roundBox(tx,305,166,27,7,bg);
            Text label=p[pick]?fmt(tr(L"%.1f 秒前    %.2f ms",L"%.1f s ago    %.2f ms"),(119-pick)/10.,p[pick]):tr(L"该时段无帧间隔",L"No frames in this interval");
            text(label,tx,305,166,27,12,ink,1,DT_CENTER);
        }else if(p[high]){
            text(fmt(L"%.2f ms",p[high]),x>690?x-97:x+10,y-18,90,21,12,amber,2,x>690?DT_RIGHT:DT_LEFT);
        }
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
        sheet({24,517,852,165},12);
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
        if(!exportHint(m,153))text(hardware?tr(L"仅显示已读取的项目",L"Only available readings are shown"):tr(L"勾选和排序已保留",L"Your selection and order are saved"),425,153,426,32,12,soft,0,DT_RIGHT);
        rect(48,195,802,1,gridLine);
        if(hardware){
            if(hud_.render(m,p,p.fitDpi(dpi_,s(758),s(153)))){
                const auto& layer=hud_.layer();
                layer.blit(dc_,s(450)-layer.width()/2,s(283)-layer.height()/2);
            }
        }else{
            waitingGlyph(240);
            text(m.prefs.enabled?tr(L"等待传感器返回读数",L"Waiting for sensor readings"):tr(L"硬件监控已关闭",L"Hardware monitoring is off"),49,270,802,36,17,bg,1,DT_CENTER);
            text(m.prefs.enabled?tr(L"部分项目需等待两次采样，也可以点击「编辑已选项」查看原因。",L"Some metrics need two samples. Open Edit metrics for details."):
                tr(L"打开下方「硬件监控」即可查看可用的硬件数据。",L"Turn on Hardware below to view available sensor readings."),49,310,802,27,13,soft,0,DT_CENTER);
        }
        rect(48,371,802,1,gridLine);
        text(m.needAccess?tr(L"内置帧率采集权限不足",L"Built-in capture needs more permissions"):m.pid?tr(L"等待游戏帧数据",L"Waiting for game frames"):m.automatic?tr(L"正在等待前台游戏",L"Waiting for a game in the foreground"):tr(L"请手动选择游戏",L"Select a game to begin"),
             48,381,802,27,13,m.needAccess?amber:mint,1);
        text(m.status.text(),48,410,802,30,13,soft);
    }
    void drawPanel(const Model& m){
        rect(0,60,W,H-60,canvas);session(m);
        if(visible({24,138,852,322})){
            gradient({24,138,852,322},16,RGB(13,38,50),RGB(19,29,51));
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
