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
#include "window_glass.h"
#include "window_palette.h"

namespace fl {
using Text = std::wstring;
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
inline double detailMs(const FrameDetails& d,int col){
    switch(col){
    case NativeFps:case NativeMs:return d.nativeMs;
    case DisplayFps:case DisplayMs:return d.displayMs;
    case ReflexGame:return d.gameMs;
    case ReflexPc:return d.pcMs;
    default:return 0;
    }
}
inline Text metric(const Reading& r,int col,bool active) {
    if(col>=NativeFps){
        double ms=detailMs(r.details,col);
        if(!std::isfinite(ms)||ms<=0)return L"—";
        if(milliseconds(col))return fmt(L"%.2f",ms);
        return fmt(L"%.0f",std::floor(1000./ms+.5));
    }
    if (!r.count) return L"—";
    // An empty live window carries default values, not a measured 1 FPS.
    if(active&&(r.stale||!r.game.count)&&col!=FpsAverage&&col!=LongestMs)return L"—";
    if(col==FrameMs){
        double ms=r.game.meanMs;
        return ms>0?fmt(L"%.2f",ms):L"—";
    }
    if(col==LongestMs)return r.worstMs>0?fmt(L"%.2f",r.worstMs):L"—";
    if(col==FpsAverage)return fps(r.average);
    return fmt(L"%d",col==FpsNow?r.game.fps:col==Fps1?r.game.one:r.game.tenth);
}


using Box=EditorBox;
enum Button { Home,Configure,Refresh,Overlay,Auto,Target,Source,Toggle,Sensors,Reset,AutoExport,
    EditItems,PrevHw,NextHw,Access,EditStyle,Skins,NumButtons,
    MetricStart=32,SensorStart=64 };
constexpr Box buttons[NumButtons]={
    {160,0,106,60},{272,0,104,60},{384,0,122,60},{687,10,106,40},
    {67,98,131,30},{24,64,306,34},{204,98,160,30},{752,79,124,40},
    {24,470,132,38},{537,79,63,40},{608,79,136,40},
    {614,471,124,36},{440,473,67,32},{516,473,77,32},
    {370,79,158,40},{746,471,130,36},{800,12,76,36}
};
#include "page_layout.h"
constexpr Box previewBox{352,136,524,272};
// The picker only owns the target. The current skin lives in preferences.
struct SkinPicker {
    enum { Classic,Glass,Midnight,Terracotta,Both,Window,Hud,Close,Count };
    static constexpr Box panelBox{506,64,370,301};
    static constexpr Box controls[Count]={
        {524,148,162,72},{695,148,162,72},
        {524,226,162,72},{695,226,162,72},
        {527,108,109,29},{636,108,109,29},{745,108,109,29},
        {827,70,31,31}
    };
    bool open=false;
    int target=Both;
    int hover=-1,focus=-1,pressed=-1;
    void begin(){*this={};open=true;}
    void choose(int id,SensorPrefs& p){
        if(id>=Both&&id<=Hud)target=id;
        else if(id>=Classic&&id<=Terracotta){
            if(target!=Hud)p.windowSkin=Skin(id);
            if(target!=Window)p.style.skin=Skin(id);
        }
    }
    static int hit(int x,int y){
        for(int i=0;i<Count;++i)if(controls[i].contains(x,y))return i;
        return -1;
    }
};
struct Model {
    DWORD pid=0,selected=0;
    bool automatic=true,fallback=false,trackingDisplay=false;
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
    SkinPicker skin;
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
    unsigned hiddenDetails=0;
    bool framesReady()const{return r.count&&(!pid||!frameLost);}
    const SensorPrefs& output()const{return limited?available:prefs;}
    const SensorPrefs& hudOutput(){
        if(!editor.open||!editor.styling)return output();
        if(!limited)return editor.draft;
        // A drag updates just the live style, preserving permission filtering.
        available.style=editor.draft.style;
        return available;
    }
    bool refreshOutput(bool reconfigure=false){
        if(!limited)return false;
        Mask readable=0;
        if(prefs.enabled)for(auto id:prefs.order){
            const auto& value=samples.data[id];
            if(value.valid()&&std::isfinite(value.value))readable|=bit(id);
        }
        const bool frames=framesReady();
        const bool missingMs=frames&&pid&&r.stale&&prefs.frameVisible(FrameMs);
        unsigned missing=0;
        for(auto id:prefs.frames)if(id>=NativeFps&&!(detailMs(r.details,id)>0))missing|=1u<<id;
        if(!reconfigure&&visibleMask==readable&&framesShown==frames&&hideRecentMs==missingMs&&hiddenDetails==missing)return false;
        available=prefs;
        auto& list=available.order;
        list.erase(std::remove_if(list.begin(),list.end(),[&](auto id){return !(readable&bit(id));}),list.end());
        if(!frames)available.frames.clear();
        else if(missingMs||missing)available.frames.erase(std::remove_if(available.frames.begin(),available.frames.end(),
            [&](FrameId id){return (missingMs&&id==FrameMs)||(missing&(1u<<id));}),available.frames.end());
        if(reconfigure||readable!=visibleMask){
            sensorPage=0;
            if(hover>=SensorStart||hover==PrevHw||hover==NextHw)hover=-1;
            if(focus==PrevHw||focus==NextHw)focus=-1;
        }
        if((frames!=framesShown||missingMs!=hideRecentMs||hiddenDetails!=missing)&&hover>=MetricStart&&hover<SensorStart)hover=-1;
        hiddenDetails=missing;
        visibleMask=readable;framesShown=frames;hideRecentMs=missingMs;
        if(!frames)chart=-1;
        return true;
    }
    PageLayout page;
    bool secondPane=false;
    int sectionHot=-1,sectionDown=-1;
    int pageHeight()const{return page.h;}
    bool paneVisible(bool second)const{return !page.compact()||secondPane==second;}
    int section()const{return (editor.styling?2:0)+(secondPane?1:0);}
    int tab()const{return editor.open?Configure:rate.open?Refresh:Home;}
    bool probing=false;
    bool idleHome()const{return tab()==Home&&!pid&&!probing;}
    unsigned hardwarePeriod()const{return prefs.refresh.hardwarePeriod(idleHome());}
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
        int n=int(output().frames.size()),cols=n==9?3:n>=7?4:n>4?3:std::max(1,n);
        auto b=page.dashboard();
        int rows=std::max(1,(n+cols-1)/cols);
        int step=page.metricHeight()/rows,span=b.w-38;
        return {b.x+19+slot%cols*span/cols,b.y+13+slot/cols*step,span/cols,step};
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
    static constexpr int deviceHeading=38;
    Box cell(int i,const DeviceRow (&rows)[5],int n)const{
        auto b=page.devices();
        if(page.wide()){
            // Preserve four-slot page indices. Only occupied pairs get
            // space, and the first visible pair of each device gets a title.
            if(i<0||i/4>=n||i%4>=rows[i/4].count)return {};
            int groups=0,pairs=0,headings=0,index=0;
            for(int r=0;r<n;++r){
                if(!r||rows[r].group!=rows[r-1].group)++groups;
                if(r==i/4){headings=groups;index=pairs+i%4/2;}
                pairs+=(rows[r].count+1)/2;
            }
            int pitch=(b.w-24)/2,span=b.h-10-groups*deviceHeading;
            int top=b.y+5+headings*deviceHeading+index*span/pairs;
            return {b.x+12+i%2*pitch,top,pitch-3,(index+1)*span/pairs-index*span/pairs};
        }
        int row=(b.h-5)/n;
        int lead=page.compact()?64:161,pitch=(b.w-lead-15)/4;
        return {b.x+lead+i%4*pitch,b.y+2+i/4*row,pitch-3,row};
    }
    Box cell(int i)const{
        DeviceRow rows[5]{};
        int n=std::clamp(deviceRows(rows)-sensorPage*5,1,5);
        return cell(i,rows,n);
    }
    Box box(int i)const{
        if(i>=SensorStart)return cell(i-SensorStart);
        if(i>=MetricStart)return metricBox(i-MetricStart);
        return page.button(i);
    }
    int hit(int x,int y)const{
        for(int i=0;i<NumButtons;++i){
            if(i==Access&&!accessButton())continue;
            if((i==PrevHw||i==NextHw)&&hwPages()<2)continue;
            if(enabled(i)&&box(i).contains(x,y))return i;
        }
        if(page.dashboard().contains(x,y))for(int i=0;i<int(output().frames.size());++i)
            if(metricBox(i).contains(x,y))return MetricStart+i;
        if(page.devices().contains(x,y)&&output().hasHardware()){
            DeviceRow rows[5]{};
            int n=std::clamp(deviceRows(rows)-sensorPage*5,1,5);
            for(int j=0;j<n;++j)for(int k=0;k<rows[j].count;++k)
                if(cell(j*4+k,rows,n).contains(x,y))return SensorStart+j*4+k;
        }
        return -1;
    }
};

#include "compact_hud.h"

class View : private WindowPalette {
    CompactHud hud_;
    uint64_t uploaded_=0;
    WindowGlass glassSurface_;
    bool glass_=false,resizing_=false;
    // All skins share editor geometry.
    static constexpr Box catalogue{24,136,310,486},layoutOptions{352,464,524,127},
        placement{24,452,510,168},palette{552,124,324,496};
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
    HFONT fontHandle(int font,int size){
        font=std::clamp(font,0,int(_countof(fonts_))-1);
        size=std::clamp(size,1,int(_countof(fonts_[0]))-1);
        auto& handle=fonts_[font][size];
        if(!handle)handle=CreateFontW(-s(size),0,0,0,font==2?FW_SEMIBOLD:font==1?FW_BOLD:FW_NORMAL,
            FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,
            DEFAULT_PITCH,font==3?L"Segoe MDL2 Assets":font==2||english()?L"Segoe UI":L"Microsoft YaHei UI");
        return handle;
    }
    void text(std::wstring_view value,int x,int y,int w,int h,int size=13,COLORREF color=CLR_INVALID,
              int font=0,UINT align=DT_LEFT){
        RECT area=bounds({x,y,w,h});if(!RectVisible(dc_,&area)||value.empty())return;
        SelectObject(dc_,fontHandle(font,size));
        if(glass_&&color==muted)color=RGB(46,71,101);
        SetTextColor(dc_,color==CLR_INVALID?ink:color);
        DrawTextW(dc_,value.data(),int(value.size()),&area,align|DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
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
    void dashed(int x,int y,int x2,int y2,COLORREF color,int length=4){
        // One path per guide, also when only a narrow tooltip is dirty.
        LOGBRUSH brush{BS_SOLID,color,0};
        DWORD lengths[]={DWORD(std::max(1,s(length))),DWORD(std::max(1,s(4)))};
        auto pen=ExtCreatePen(PS_GEOMETRIC|PS_USERSTYLE|PS_ENDCAP_FLAT,1,&brush,2,lengths);
        if(!pen){stroke(x,y,x2,y2,color);return;}
        auto old=SelectObject(dc_,pen);
        MoveToEx(dc_,s(x),s(y),nullptr);LineTo(dc_,s(x2),s(y2));
        SelectObject(dc_,old);DeleteObject(pen);
    }
    void waitingGlyph(int cx,int cy){
        for(int sign:{-1,1}){
            for(int n=0;n<5;++n){
                int x=cx+sign*(34+16*n);
                stroke(x,cy,x+sign*16,cy,mix(chartLeft,mint,32-6*n));
            }
            for(int n:{39,69}){
                int size=n==39?4:3;
                roundBox(cx+n*sign-size/2,cy-size/2,size,size,2,mix(chartLeft,mint,n==39?73:36));
            }
        }
        for(int r:{26,20,15}){
            auto color=r==26?RGB(20,51,65):r==20?RGB(20,68,79):RGB(20,85,90);
            roundBox(cx-r,cy-r,2*r,2*r,r,custom?mix(chartLeft,mint,42-r):color);
        }
        POINT pulse[]={{s(cx-12),s(cy)},{s(cx-7),s(cy)},{s(cx-3),s(cy-7)},{s(cx+2),s(cy+7)},
                       {s(cx+6),s(cy-2)},{s(cx+8),s(cy)},{s(cx+12),s(cy)}};
        path(pulse,_countof(pulse),2,mint);
    }
    static COLORREF mix(COLORREF a,COLORREF b,int weight){
        auto channel=[=](int x,int y){return (x*(100-weight)+y*weight+50)/100;};
        return RGB(channel(GetRValue(a),GetRValue(b)),channel(GetGValue(a),GetGValue(b)),
                   channel(GetBValue(a),GetBValue(b)));
    }
    // ExtSelectClipRgn takes device coordinates even when the editor panel
    // or the skin picker has shifted the viewport origin.
    HRGN roundedClip(RECT r,int diameter){
        POINT origin{};
        GetViewportOrgEx(dc_,&origin);
        OffsetRect(&r,origin.x,origin.y);
        return CreateRoundRectRgn(r.left,r.top,r.right+1,r.bottom+1,s(diameter),s(diameter));
    }
    void gradient(Box b,int radius,COLORREF left,COLORREF right){
        auto r=bounds(b);
        if(!RectVisible(dc_,&r))return;
        int saved=SaveDC(dc_);
        HRGN clip=saved?roundedClip(r,2*radius):nullptr;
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
        if(glass_)return; // already present in the cached glass backing
        if(!visible({b.x-1,b.y,b.w+2,b.h+3}))return;
        roundBox(b.x-1,b.y+2,b.w+2,b.h+1,radius+1,shadow);
        roundBox(b.x,b.y,b.w,b.h,radius,bg,line);
    }
    void chevron(int x,int y,COLORREF color){
        stroke(x-4,y-2,x,y+2,color);stroke(x,y+2,x+5,y-3,color);
    }
    void toggle(int x,int y,bool on,int slide=-1){
        int pct=slide<0?(on?100:0):std::clamp(slide,0,100);
        auto track=mix(offTrack,accent,pct);
        int knob=x+3+MulDiv(16,pct,100);
        roundBox(x,y,34,18,9,track);
        roundBox(knob,y+4,12,12,6,mix(track,dark,25));
        roundBox(knob,y+3,12,12,6,night&&on?onAccent:onDark);
    }
    void control(Box b,Text label,bool hot=false,bool enabled=true,bool primary=false,COLORREF color=CLR_INVALID){
        if(!visible(b))return;
        auto fill=primary?(hot?actionHot:accent):hot&&enabled?panel:bg;
        if(primary&&!enabled)fill=custom?mix(bg,accent,52):RGB(136,191,180);
        if(glass_&&enabled){
            auto tint=primary?accent:hot?pale:bg;
            roundBox(b.x,b.y,b.w,b.h,14,tint,primary||hot?accent:RGB(176,203,230));
            gradient({b.x+1,b.y+1,b.w-2,b.h-2},13,
                     primary?(hot?RGB(0,110,104):RGB(4,133,126)):hot?RGB(181,243,230):RGB(247,253,255),
                     primary?RGB(22,147,172):hot?RGB(222,249,255):RGB(222,238,253));
            rect(b.x+12,b.y+1,b.w-24,1,primary?RGB(110,221,215):bg);
        }else if(primary&&enabled)gradient(b,9,fill,hot?mix(actionHot,actionEnd,60):actionEnd);
        else roundBox(b.x,b.y,b.w,b.h,9,hot&&enabled?pale:fill,hot&&enabled?mix(pale,accent,48):line);
        text(label,b.x,b.y,b.w,b.h,13,!enabled&&!primary?disabled:primary?onAccent:color,primary?1:0,DT_CENTER);
    }
    void header(const Model& m){
        int width=m.page.w;
        bool shortNav=width<804;
        if(!visible({0,0,width,60}))return;
        if(!glass_){rect(0,0,width+2,60,bg);rect(0,59,width+2,1,line);}
        if(visible({23,14,35,30})){
            SelectObject(dc_,GetStockObject(NULL_PEN));
            SelectObject(dc_,GetStockObject(DC_BRUSH));
            for(int i=0;i<3;++i){
                int x=24+8*i,h=i==1?24:i==0?16:13,dx=(h*2+2)/5;
                POINT points[]={{s(x),s(41)},{s(x+dx),s(41-h)},{s(x+dx+6),s(41-h)},{s(x+6),s(41)}};
                SetDCBrushColor(dc_,i==2?mix(accent,actionEnd,80):accent);
                Polygon(dc_,points,4);
            }
        }
        if(!shortNav){
            text(L"FrameLite",59,6,100,29,20,ink,2);
            text(tr(L"游戏帧率与硬件监控",L"FPS & HARDWARE"),59,31,101,20,10,muted,1);
        }
        const wchar_t* title[]={tr(L"监控概览",L"Overview"),tr(L"悬浮窗",L"Overlay"),tr(L"采集设置",L"Capture")};
        const wchar_t* icon[]={L"\uE9D9",L"\uE7F4",L"\uE9E9"};
        for(int i=0;i<3;++i){
            auto b=m.box(i);bool active=i==m.tab();
            if(!visible(b))continue;
            if(active||m.hover==i){
                if(glass_)roundBox(b.x+3,11,b.w-6,38,17,active?RGB(232,255,251):RGB(231,245,253),bg);
                else roundBox(b.x+3,11,b.w-6,38,10,active?pale:panel);
            }
            auto c=active||m.hover==i?accent:muted;
            int content=english()?(i==Home?87:76):(i==Configure?66:80);
            int start=b.x+(b.w-content)/2;
            if(shortNav)text(title[i],b.x,0,b.w,60,13,c,active?1:0,DT_CENTER);
            else{
                text(icon[i],start,0,20,60,16,c,3);
                text(title[i],start+24,0,b.w-24,60,14,c,active?1:0);
            }
            if(active)roundBox(b.x+b.w/2-11,56,22,2,1,accent);
        }
        const auto badge=m.limited?warningBg:pale;
        const auto fg=m.limited?warning:accent;
        int right=width-W;
        if(width>=628){
            roundBox(601+right,15,84,30,15,badge);
            text(L"\uEA18",608+right,15,17,30,14,fg,3,DT_CENTER);
            text(m.limited?tr(L"普通权限",L"Standard"):tr(L"管理员",L"Admin"),625+right,15,55,30,12,fg,1,DT_CENTER);
        }else text(L"\uEA18",650+right,10,34,40,16,fg,3,DT_CENTER);
        if(m.hover==Overlay)roundBox(687+right,10,106,40,9,panel);
        text(tr(L"浮窗显示",L"Show HUD"),689+right,10,60,40,12,ink,0,DT_RIGHT);
        toggle(756+right,21,m.prefs.hudVisible);
        auto skin=m.box(Skins);
        bool selected=m.skin.open||m.hover==Skins||m.focus==Skins;
        roundBox(skin.x,skin.y,skin.w,skin.h,10,selected?pale:bg,selected?accent:line);
        text(L"\uE790",skin.x+6,skin.y,22,skin.h,16,accent,3,DT_CENTER);
        text(tr(L"皮肤",L"Skins"),skin.x+27,skin.y,skin.w-31,skin.h,13,selected?accent:ink,1,DT_CENTER);
    }
    void session(const Model& m){
        bool compact=m.page.compact();
        if(!visible({0,60,m.page.w,m.page.dashboard().y-60}))return;
        auto hot=[&](int i){return m.hover==i||m.focus==i;};
        int iconY=compact?66:77;
        gradient({24,iconY,40,compact?32:42},12,custom?pale:RGB(202,241,231),custom?panel:RGB(222,240,248));
        text(L"\uE7FC",24,iconY,40,compact?32:42,22,accent,3,DT_CENTER);
        Text title=m.pid||m.r.count?m.name:m.probing?tr(L"正在识别游戏",L"Detecting game"):m.selected?m.target:m.automatic?tr(L"等待游戏",L"Waiting for a game"):tr(L"选择游戏进程",L"Select game");
        if(hot(Target))roundBox(68,65,262,32,6,panel);
        text(title,76,65,225,32,16,hot(Target)?accent:ink,1);
        chevron(312,82,muted);
        auto a=m.box(Auto);
        text(tr(L"自动识别",L"Auto"),a.x+(compact?0:9),a.y,66,a.h,13,hot(Auto)?accent:muted);
        toggle(compact?90:149,a.y+a.h/2-9,m.automatic);
        rect(a.x+a.w-1,a.y+a.h/2-8,1,16,line);
        const wchar_t* source=sourceLabel(m.source);
        if(m.sensorsOnly())source=tr(L"仅硬件",L"Sensors");
        else if(m.fallback)source=m.framesReady()?tr(L"RTSS 回退",L"RTSS fallback"):tr(L"等待 RTSS",L"Waiting for RTSS");
        else if(m.pid&&m.native())source=m.trackingDisplay?tr(L"内置 ETW · 扩展",L"ETW · Extended"):tr(L"内置 PresentMon",L"PresentMon");
        auto sourceBox=m.box(Source);
        if(sourceBox.w<158&&!m.sensorsOnly())source=m.rtssSource()?L"RTSS":m.source||m.pid?L"PresentMon":tr(L"自动来源",L"Auto source");
        text(source,sourceBox.x+8,sourceBox.y,sourceBox.w-12,sourceBox.h,12,hot(Source)?accent:muted);
        if(m.accessButton())control(m.box(Access),m.limited?tr(L"以管理员重启",L"Run as admin"):tr(L"查看采集权限",L"Check access"),hot(Access),true,false,m.limited?accent:danger);
        else{
            auto state=m.pid?(m.limited&&!m.framesReady()&&m.output().hasHardware()?tr(L"仅硬件",L"Sensors"):m.r.stale?tr(L"等待帧",L"Waiting"):m.desktop?tr(L"后台采集",L"Background"):tr(L"监控中",L"Active")):m.probing?tr(L"识别中",L"Checking"):m.r.count?tr(L"已停止",L"Stopped"):tr(L"待机",L"Idle");
            int x=compact?m.page.right()-175:m.page.w-540,y=compact?66:83;
            roundBox(x,y,94,32,16,m.pid?pale:panel);
            roundBox(x+8,y+9,14,14,7,m.pid?mix(pale,accent,25):line);
            roundBox(x+12,y+13,6,6,3,m.pid?accent:muted);
            text(state,x+21,y,71,32,english()?12:13,m.pid?accent:muted,1,DT_CENTER);
            if(m.r.count)text(fmt(L"%02u:%02u:%02u",m.duration/3600,m.duration/60%60,m.duration%60),x+95,y-3,80,38,14,muted,2,DT_CENTER);
        }
        control(m.box(Reset),tr(L"清零",L"Reset"),hot(Reset),m.enabled(Reset));
        auto b=m.box(AutoExport);
        if(visible(b)){
            bool on=m.prefs.exportOnEnd;
            roundBox(b.x,b.y,b.w,b.h,9,on?pale:bg,hot(AutoExport)?accent:on?mix(pale,accent,34):line);
            text(tr(L"结束时导出",L"Auto CSV"),b.x+4,b.y,84,b.h,13,on||hot(AutoExport)?accent:ink,1,DT_CENTER);
            toggle(b.x+91,b.y+11,on,m.exportSlide);
        }
        if(m.pid){
            auto stop=m.box(Toggle);
            roundBox(stop.x,stop.y,stop.w,stop.h,9,hot(Toggle)?mix(dangerBg,danger,13):dangerBg,mix(dangerBg,danger,23));
            roundBox(stop.x+(english()?35:24),stop.y+15,10,10,3,danger);
            text(tr(L"停止监控",L"Stop"),stop.x+15,stop.y,stop.w-12,stop.h,13,danger,1,DT_CENTER);
        }else control(m.box(Toggle),m.selected?tr(L"开始监控",L"Start"):tr(L"手动选择游戏",L"Select game"),hot(Toggle),true,true);
    }
    void metrics(const Model& m){
        auto d=m.page.dashboard();
        if(!visible({d.x,d.y,d.w,m.page.metricHeight()+14}))return;
        if(m.output().frames.empty()){
            text(m.limited&&!m.prefs.frames.empty()?tr(L"等待新的帧时间读数",L"Waiting for frame times"):tr(L"帧率读数已隐藏",L"Frame metrics hidden"),48,d.y+20,d.w-48,42,20,onDark,1);
            text(tr(L"逐帧采集、帧时间曲线和导出仍然可用。",L"Frame capture, the chart and CSV export are still available."),48,d.y+63,d.w-48,32,13,soft);return;
        }
        for(int i=0;i<int(m.output().frames.size());++i){
            auto id=m.output().frames[i];auto b=m.metricBox(i);
            bool multiRow=b.h<90,hot=m.hover==MetricStart+i;
            if(!visible(b))continue;
            auto tone=id==FpsNow?mint:id==Fps1?blue:id==Fps01?amber:CompactHud::color(id);
            auto tile=mix(tileBase,tone,hot?14:4);
            int top=b.y+(multiRow?2:0),ht=b.h-(multiRow?4:0);
            if(!glass_)roundBox(b.x+4,top,b.w-8,ht,multiRow?9:13,tile,mix(tile,tone,hot?55:14));
            else if(hot){
                auto border=bounds({b.x+5,top+1,b.w-10,ht-2});
                SelectObject(dc_,GetStockObject(NULL_BRUSH));
                SelectObject(dc_,GetStockObject(DC_PEN));SetDCPenColor(dc_,tone);
                RoundRect(dc_,border.left,border.top,border.right,border.bottom,s(28),s(28));
            }
            const auto value=metric(m.r,id,m.pid!=0);
            const bool missing=value==L"—",ms=milliseconds(id);
            const auto numberColor=missing?mix(soft,tone,18):tone;
            const bool tight=b.w<175;
            const auto name=CompactHud::label(id);
            if(multiRow){
                // One visual column for values, another for the smaller unit.
                // At small widths the label stacks above the value.
                const int pad=tight?12:17,x=b.x+pad,span=b.w-2*pad;
                const bool stack=tight&&b.h>=49;
                const int unit=ms&&!missing?(tight?18:22):0;
                const int digits=int(value.size());
                const int number=stack?span-unit:std::min(span-unit-(tight?46:65),
                    std::max(tight?35:54,digits*(tight?9:12)));
                int size=std::min(b.h<50?18:stack?19:23,std::max(10,number*17/std::max(28,digits*10)));
                const int y=stack?b.y+b.h/2-4:b.y;
                const int height=stack?b.h/2:b.h;
                const int numX=stack?x:x+span-number-unit;
                const auto shortTitle=tight&&!stack&&english()?
                    (id==ReflexGame?L"Game":id==ReflexPc?L"PC":name):name;
                text(shortTitle,x,b.y+(stack?3:0),stack?span:numX-x-3,stack?b.h/2-4:b.h,
                     tight&&!stack?10:tight?11:12,soft,1);
                text(value,numX,y,number,height,size,numberColor,2,DT_RIGHT);
                if(unit)text(L"ms",x+span-unit,y+1,unit,height,11,soft,0,DT_RIGHT);
                continue;
            }
            const int mid=b.y+(b.h-102)/2;
            const int x=b.x+(tight?15:21),w=b.w-2*(x-b.x);
            const int numSize=missing?28:std::min(46,std::max(16,(w-(ms?25:0))*17/std::max(30,int(value.size())*10)));
            roundBox(x,mid+16,3,13,1,tone);
            text(name,x+10,mid+10,w-10-(hot?19:0),24,tight?12:13,mix(soft,onDark,64),1);
            if(hot)text(L"\uE70F",x+w-16,mid+9,18,24,12,soft,3,DT_CENTER);
            if(missing){
                roundBox(x,mid+63,28,3,1,mix(tile,numberColor,61));
            }else{
                text(value,x-1,mid+32,w-(ms?23:0),56,numSize,numberColor,2);
                if(ms){
                    // A strip may expose only the unit, so select its number
                    // font explicitly before measuring the shared baseline.
                    SelectObject(dc_,fontHandle(2,numSize));
                    SIZE extent{};
                    GetTextExtentPoint32W(dc_,value.data(),int(value.size()),&extent);
                    int offset=std::min(w-20,logical(extent.cx)+5);
                    text(L"ms",x+offset,mid+32+(numSize-13)/3,23,56,13,soft,2);
                }
            }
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
        text(hint,m.page.dashboard().w-341,y,340,32,12,m.exportFailed?amber:m.exportSaved?mint:soft,1,DT_RIGHT);
        return true;
    }
    void plot(const Model& m){
        auto d=m.page.dashboard(),area=m.page.chart();
        int top=m.page.divider(),span=area.w-3,end=49+span;
        int baseline=area.y+area.h-22,plotHeight=area.h-38;
        if(!visible({d.x,top,d.w,d.y+d.h-top}))return;
        rect(47,top,d.w-46,1,gridLine);
        text(tr(L"帧时间峰值",L"Frame time peaks"),48,top+1,english()?134:107,38,14,onDark,1);
        bool hint=exportHint(m,top+4);
        if(!hint||d.w>=848){
            auto note=(m.prefs.frameVisible(Fps1)||m.prefs.frameVisible(Fps01))?
                fmt(tr(L"近 12 秒   ·   Low 统计 %u 秒",L"Last 12 s   ·   Low window %u s"),m.prefs.refresh.lowSeconds):
                Text(tr(L"近 12 秒   ·   每 100 ms 取峰值",L"Last 12 seconds   ·   Peak per 100 ms"));
            text(note,english()?197:163,top+1,300,38,12,soft);
        }
        if(!m.framesReady()){
            int center=area.y+area.h/2-40;
            waitingGlyph(d.x+d.w/2,center);
            text(m.needAccess?tr(L"内置帧率采集权限不足",L"Built-in capture needs more permissions"):m.pid?tr(L"等待首个有效帧间隔",L"Waiting for the first frame interval"):m.probing?tr(L"正在确认游戏出帧",L"Checking game frames"):m.automatic?tr(L"进入游戏后自动开始监控",L"Monitoring starts when you enter a game"):tr(L"选择游戏进程即可开始监控",L"Select a game to start monitoring"),
                48,center+30,d.w-48,35,17,onDark,1,DT_CENTER);
            text(m.status.text(),48,center+65,d.w-48,28,13,soft,0,DT_CENTER);
            return;
        }
        const auto& p=m.r.peaks;
        const int high=int(std::max_element(p,p+120)-p);
        const int maxMs=m.axis.limit(p[high]);
        auto px=[span](int j){return 49+j*span/119;};
        auto height=[&](double ms){return baseline-int(std::lround(plotHeight*ms/maxMs));};
        auto py=[&](int j){return height(p[j]);};
        auto tick=[&](double ms,bool reference=false){
            int y=height(ms);
            if(ms==0)rect(49,y,span+1,1,gridLine);
            else dashed(49,y,end,y,reference?mix(gridLine,blue,32):gridLine,reference?4:3);
            Text label=ms>=1000?fmt(L"%g s",ms/1000):fmt(reference?L"%.1f ms":L"%.0f ms",ms);
            text(label,end,y-11,56,22,11,reference?blue:soft,0,DT_RIGHT);
        };
        tick(0);
        // The 120/60/30 FPS reference lines take the place of nearby
        // ticks, so their labels remain legible when the plot is short.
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
            points[count]={s(px(119)),s(baseline)};
            points[count+1]={s(px(start)),s(baseline)};
            SelectObject(dc_,GetStockObject(DC_BRUSH));SetDCBrushColor(dc_,plotFill);
            SelectObject(dc_,GetStockObject(NULL_PEN));Polygon(dc_,points,count+2);
            path(points,count,6,mix(plotFill,plotEdge,17));
            path(points,count,4,plotEdge);
            path(points,count,2,mint);
            if(p[119]&&high!=119&&m.chart<0){
                roundBox(px(119)-5,py(119)-5,10,10,5,plotEdge);
                roundBox(px(119)-3,py(119)-3,6,6,3,mint);
            }
        }
        for(int k=0;k<=6;++k)
            text(k==6?Text(tr(L"现在",L"Now")):fmt(L"−%d s",12-2*k),49+k*span/6-(k?28:0),baseline+3,57,24,11,soft,0,k?DT_CENTER:DT_LEFT);
        const int pick=m.chart>=0?m.chart:high,x=px(pick),y=py(pick);
        if(p[pick]){
            roundBox(x-7,y-7,14,14,7,RGB(95,81,61));
            roundBox(x-5,y-5,10,10,5,RGB(169,125,68));
            roundBox(x-3,y-3,6,6,3,amber);
        }
        if(m.chart>=0){
            dashed(x,area.y+4,x,baseline-1,soft,3);
            int tx=x>end-180?x-173:x+9;
            roundBox(tx,area.y+5,166,27,7,dark);
            roundBox(tx,area.y+3,166,27,7,bg);
            Text label=p[pick]?fmt(tr(L"%.1f 秒前    %.2f ms",L"%.1f s ago    %.2f ms"),(119-pick)/10.,p[pick]):tr(L"该时段无帧间隔",L"No frames in this interval");
            text(label,tx,area.y+3,166,27,12,ink,1,DT_CENTER);
        }else if(p[high]){
            auto value=fmt(L"%.2f ms",p[high]);
            int width=std::max(66,16+int(value.size())*7);
            int tx=x>end-width-10?x-width-10:x+10;
            int ty=std::clamp(y-25,area.y,baseline-23);
            roundBox(tx,ty,width,22,7,mix(chartRight,amber,12),mix(chartRight,amber,31));
            text(value,tx,ty,width,22,12,amber,2,DT_CENTER);
        }
    }
    void loadBar(Box b,int left,SensorId id,const SensorValue& v){
        if(!v.valid()||!std::isfinite(v.value)||b.h<36||
           (id!=CpuLoad&&id!=GpuLoad&&id!=RamLoad&&id!=FanSpeed))return;
        const int width=b.x+b.w-16-left,y=b.y+b.h/2+12;
        if(width<32)return;
        const auto color=id==CpuLoad?(custom?accent:RGB(73,123,198)):accent;
        rect(left,y,width,2,mix(bg,color,12));
        int used=int(std::lround(std::clamp(v.value,0.,100.)*width/100.));
        if(used)rect(left,y,used,2,mix(bg,color,80));
    }
    void hardware(const Model& m){
        auto hw=m.page.hardware(),devices=m.page.devices(),head=m.box(Sensors);
        if(!visible(hw))return;
        bool side=m.page.wide(),narrow=m.page.compact();
        text(tr(L"硬件监控",L"Hardware"),head.x+1,head.y,80,38,16,ink,1);toggle(head.x+88,head.y+10,m.prefs.enabled);
        Text caption;
        if(!m.prefs.hasHardware())caption=fmt(tr(L"已停止采样   ·   已保留 %zu 项",L"Paused   ·   %zu selected"),m.prefs.order.size());
        else{
            caption=m.limited?fmt(tr(L"可用 %zu / %zu 项",L"%zu / %zu available"),m.output().order.size(),m.prefs.order.size()):
                             fmt(tr(L"%zu 项",L"%zu selected"),m.prefs.order.size());
            caption+=m.idleHome()?fmt(tr(L"   ·   待机 %u ms",L"   ·   Idle %u ms"),m.hardwarePeriod()):
                                fmt(tr(L"   ·   每 %u ms 采样",L"   ·   Every %u ms"),m.hardwarePeriod());
        }
        int room=(m.box(m.hwPages()>1?PrevHw:EditItems).x-head.x)-148;
        if(side&&m.hwPages()<2)room=hw.w-140;
        if(room<212){
            auto ms=m.hardwarePeriod();
            caption=fmt(tr(L"%zu 项",L"%zu selected"),m.output().order.size());
            if(m.prefs.hasHardware())caption+=ms%1000?fmt(L"  ·  %u ms",ms):fmt(L"  ·  %u s",ms/1000);
        }
        if(room>=116)text(caption,head.x+140,head.y,room,38,12,muted);
        if(m.hwPages()>1){
            control(m.box(PrevHw),tr(L"‹  上页",L"‹  Prev"),m.hover==PrevHw);
            control(m.box(NextHw),fmt(L"%d/%d   ›",m.sensorPage+1,m.hwPages()),m.hover==NextHw);
        }
        for(int i:{EditItems,EditStyle}){
            auto b=m.box(i);bool hot=m.hover==i||m.focus==i;
            roundBox(b.x,b.y,b.w,b.h,7,hot?pale:bg,hot?accent:line);
            text(i==EditStyle?L"\uE771":L"\uE70F",b.x+12,b.y,23,b.h,15,accent,3,DT_CENTER);
            text(i==EditStyle?tr(L"外观与位置",L"Appearance"):tr(L"编辑已选项",L"Edit metrics"),b.x+41,b.y,b.w-45,b.h,13,hot?accent:ink);
        }
        sheet(devices,12);
        int mid=devices.y+devices.h/2;
        if(!m.prefs.hasHardware()){
            const int center=devices.x+devices.w/2;
            for(int i=-1;i<=1;++i){
                const int x=center+48*i;
                roundBox(x-19,mid-55,38,36,11,i?panel:pale);
                text(i<0?L"\uE950":i?L"\uE964":L"\uE7F4",x-19,mid-55,38,36,18,i?muted:accent,3,DT_CENTER);
            }
            const bool empty=m.prefs.order.empty();
            text(empty?tr(L"还没有选择硬件指标",L"No hardware metrics selected"):
                       tr(L"硬件监控已关闭",L"Hardware monitoring is off"),
                 devices.x+10,mid-12,devices.w-20,32,16,ink,1,DT_CENTER);
            text(empty?tr(L"点击「编辑已选项」添加 CPU、GPU 或内存读数。",L"Use Edit metrics to add CPU, GPU or RAM readings."):
                 tr(L"打开上方开关即可查看已选读数，关闭时保留设置。",L"Switch on Hardware above to see your saved metrics."),
                 devices.x+10,mid+20,devices.w-20,28,13,muted,0,DT_CENTER);return;
        }
        if(!m.output().hasHardware()){
            text(tr(L"暂时没有可用的硬件读数",L"No sensor readings yet"),devices.x+12,mid-40,devices.w-24,36,17,muted,1,DT_CENTER);
            text(side?tr(L"点「编辑已选项」查看数据来源。",L"Open Edit metrics to check sensor sources."):
                 tr(L"部分项目需要两次采样。可在「编辑已选项」中查看数据来源。",L"Some metrics need two samples. Open Edit metrics to check their sources."),
                 devices.x+12,mid,devices.w-24,32,13,muted,0,DT_CENTER);return;
        }
        Model::DeviceRow rows[5]{};
        int count=std::clamp(m.deviceRows(rows)-m.sensorPage*5,1,5);
        const wchar_t* names[]={tr(L"处理器  CPU",L"CPU"),tr(L"内存  RAM",L"RAM"),tr(L"显卡  GPU",L"GPU")};
        const wchar_t* icons[]={L"\uE950",L"\uE964",L"\uE7F4"};
        for(int r=0;r<count;++r){
            auto b=m.cell(r*4,rows,count);auto& row=rows[r];
            bool same=r&&row.group==rows[r-1].group;
            if(r&&!side){
                int start=same?b.x-1:devices.x+2;
                rect(start,b.y,devices.x+devices.w-start-3,1,same?panel:line);
            }
            if(side){
                if(!same){
                    int x=devices.x+18,y=b.y-Model::deviceHeading;
                    if(r)rect(x,y,devices.w-36,1,line);
                    roundBox(x,y+9,24,24,7,pale);
                    text(icons[row.group],x,y+9,24,24,14,accent,3,DT_CENTER);
                    text(names[row.group],x+34,y+9,180,24,13,ink,1);
                }
            }else if(narrow){
                if(!same)text(deviceLabel(row.ids[0]),devices.x+3,b.y,59,b.h,13,accent,2,DT_CENTER);
            }else if(!same){
                int band=b.h;
                if(r+1<count&&rows[r+1].group==row.group)band+=b.h;
                roundBox(36,b.y+(band-30)/2,30,30,8,row.group==0?(custom?panel:RGB(234,241,253)):row.group==2?pale:warningBg);
                auto symbol=row.group==0?(custom?ink:RGB(56,99,157)):row.group==2?accent:warning;
                text(icons[row.group],37,b.y,28,band,17,symbol,3,DT_CENTER);
                text(names[row.group],76,b.y,101,band,13,ink,1);
            }
            for(int j=0;j<row.count;++j){
                b=m.cell(r*4+j,rows,count);if(!visible(b))continue;
                auto id=row.ids[j];const auto& v=m.samples.data[id];
                bool hot=m.hover==SensorStart+r*4+j;
                if(hot)roundBox(b.x,b.y+2,b.w,b.h-4,6,pale);
                auto label=CompactHud::rowLabel(id);
                if(side){
                    int span=b.w-20,split=span*46/100;
                    text(label,b.x+10,b.y,split,b.h,12,hot?accent:muted);
                    auto value=v.display(id);
                    text(value,b.x+10+split,b.y,span-split,b.h,value.size()>10?13:15,
                         v.valid()?(hot?accent:ink):muted,2,DT_RIGHT);
                    loadBar(b,b.x+10+split,id,v);
                    if(j%2)rect(b.x,b.y+(b.h-16)/2,1,16,line);
                    continue;
                }
                if(narrow){
                    int dy=b.y+b.h/2;
                    text(label,b.x,dy-16,b.w,15,11,hot?accent:muted,0,DT_CENTER);
                    text(v.display(id),b.x,dy-2,b.w,18,13,v.valid()?(hot?accent:ink):muted,2,DT_CENTER);
                    if(j)rect(b.x,dy-9,1,18,line);
                    continue;
                }
                // Reserve extra value space for the Windows estimate marker
                // and five-digit VRAM clocks even with longer English labels.
                int offset=english()?(label.size()<=5?57:label.size()<=7?65:74):
                                     (label.size()<=3?53:label.size()==4?65:70);
                text(label,b.x+10,b.y,offset-11,b.h,12,hot?accent:muted);
                auto value=v.display(id);
                int size=value.size()>10?12:value.size()>7?14:15;
                text(value,b.x+offset,b.y,b.w-offset-10,b.h,size,v.valid()?(hot?accent:ink):muted,2);
                loadBar(b,b.x+offset,id,v);
                if(hot&&value.size()<9)text(L"\uE70F",b.x+b.w-22,b.y,18,b.h,11,accent,3,DT_CENTER);
                if(j&&b.h>28)rect(b.x,b.y+(b.h-16)/2,1,16,line);
            }
        }
    }
    void ordinaryPanel(const Model& m){
        // No FPS placeholders, empty chart or simulated sensor values here.
        const auto& p=m.output();
        const bool hardware=p.hasHardware();
        auto d=m.page.dashboard();
        int bottom=d.y+d.h,mid=d.y+d.h/2-16,span=d.w-48;
        text(hardware?tr(L"可用硬件预览",L"Available sensors"):tr(L"等待可用数据",L"Waiting for data"),48,d.y+14,192,34,17,onDark,1);
        if(!exportHint(m,d.y+15))text(hardware?tr(L"仅显示已读取的项目",L"Only available readings are shown"):tr(L"勾选和排序已保留",L"Your selection and order are saved"),244,d.y+15,span-196,32,12,soft,0,DT_RIGHT);
        rect(48,d.y+57,span,1,gridLine);
        if(hardware){
            if(hud_.render(m,p,p.fitDpi(dpi_,s(span-28),s(d.h-169)))){
                const auto& layer=hud_.layer();
                layer.blit(dc_,s(d.x+d.w/2)-layer.width()/2,s(mid)-layer.height()/2);
            }
        }else{
            waitingGlyph(d.x+d.w/2,mid-43);
            text(m.prefs.enabled?tr(L"等待传感器返回读数",L"Waiting for sensor readings"):tr(L"硬件监控已关闭",L"Hardware monitoring is off"),48,mid-13,span,36,17,onDark,1,DT_CENTER);
            text(m.prefs.enabled?tr(L"部分项目需等待两次采样，也可以点击「编辑已选项」查看原因。",L"Some metrics need two samples. Open Edit metrics for details."):
                tr(L"打开「硬件监控」即可查看可用的硬件数据。",L"Turn on Hardware to view available sensor readings."),48,mid+27,span,27,13,soft,0,DT_CENTER);
        }
        rect(48,bottom-89,span,1,gridLine);
        text(m.needAccess?tr(L"内置帧率采集权限不足",L"Built-in capture needs more permissions"):m.pid?tr(L"等待游戏帧数据",L"Waiting for game frames"):m.probing?tr(L"正在确认游戏出帧",L"Checking game frames"):m.automatic?tr(L"正在等待前台游戏",L"Waiting for a game in the foreground"):tr(L"请手动选择游戏",L"Select a game to begin"),
             48,bottom-79,span,27,13,m.needAccess?amber:mint,1);
        text(m.status.text(),48,bottom-50,span,30,13,soft);
    }
    void drawPanel(const Model& m){
        auto dashboard=m.page.dashboard();
        session(m);
        if(visible(dashboard)){
            if(!glass_)gradient(dashboard,16,chartLeft,chartRight);
            if(m.limited&&!m.framesReady())ordinaryPanel(m);
            else{metrics(m);plot(m);}
        }
        hardware(m);
    }
    // Render a panel directly into the retained buffer at its current origin.
    // Moving a panel never stretches a rasterized font, graph or HUD preview.
    template<class Draw>
    void at(Box offset,Draw draw){
        if(!offset.x&&!offset.y){draw();return;}
        int saved=SaveDC(dc_);
        if(!saved)return;
        OffsetViewportOrgEx(dc_,s(offset.x),s(offset.y),nullptr);
        draw();
        RestoreDC(dc_,saved);
    }
    #include "draw_rates.inl"
    #include "draw_editor.inl"
    #include "draw_skins.inl"
    bool drawGlass(const Model& m){
        if(m.prefs.windowSkin!=Skin::Glass){
            glassSurface_.clear();return false;
        }
        int tiles=m.tab()==Home&&(!m.limited||m.framesReady())?int(m.output().frames.size()):0;
        int page=m.editor.open&&m.editor.styling?Refresh+1:m.tab();
        if(m.editor.open&&m.page.compact()&&m.secondPane)page+=4;
        return glassSurface_.paint(dc_,dpi_,s(m.page.w),s(m.page.h),page*(FrameCount+1)+tiles,[&](WindowGlass& window){
            using Material=WindowGlass::Material;
            auto pane=[&](Box b,int radius,Material material=Material::Frost){
                window.pane(b.x,b.y,b.w,b.h,radius,material);
            };
            pane({-24,-30,m.page.w+48,90},12,Material::Bar);
            if(m.rate.open){
                for(int i=0;i<2;++i){
                    auto b=RefreshPanel::card(i,m.page.w,m.page.h);
                    pane({b.x,b.y,b.w,b.h},20);
                }
            }else if(m.editor.open){
                bool style=m.editor.styling;
                if(m.paneVisible(false))pane(m.page.editorBox(style?placement:catalogue,style),19);
                if(m.paneVisible(true))pane(m.page.editorBox(style?palette:layoutOptions,style),20);
            }else{
                pane(m.page.dashboard(),23,Material::Ink);
                for(int i=0;i<tiles;++i){
                    auto b=m.metricBox(i);
                    int inset=b.h<90?2:0;
                    pane({b.x+4,b.y+inset,b.w-8,b.h-2*inset},15,Material::Gauge);
                }
                pane(m.page.devices(),20);
            }
        },resizing_);
    }
public:
    void resizing(bool value){resizing_=value;}
    ~View(){clearFonts();}
    bool presentHud(HWND h,Model& m,POINT position,bool force=true){
        if(!hud_.render(m,m.hudOutput(),dpi_))return false;
        if(!force&&uploaded_==hud_.revision())return true;
        if(!hud_.layer().show(h,position))return false;
        uploaded_=hud_.revision();return true;
    }
    void dropHud(){hud_.releaseSurface();}
    void dropGlass(){glassSurface_.clear();}
    void minimize(){
        dropGlass();dropHud();landscape_.clear();skinArt_.reset();
        clearFonts();
    }
    void dpi(int value){if(dpi_!=value){clearFonts();landscape_.clear();dpi_=value;}}
    int s(int n)const{return MulDiv(n,dpi_,96);}
    int logical(int px)const{return MulDiv(px,96,dpi_);}
    RECT bounds(Box b)const{return {s(b.x),s(b.y),s(b.x+b.w),s(b.y+b.h)};}
    void paint(HDC dc,const Model& m,bool hud){
        if(hud){hud_.paint(dc,m,dpi_);return;}
        static_cast<WindowPalette&>(*this)=WindowPalette::forSkin(m.prefs.windowSkin);
        if(fontLanguage_!=uiLanguage){clearFonts();fontLanguage_=uiLanguage;}
        if(!m.editor.open)landscape_.clear();
        dc_=dc;
        int saved=SaveDC(dc_);SetBkMode(dc_,TRANSPARENT);
        glass_=drawGlass(m);
        if(!glass_&&m.tab()==Home){
            // The opaque chart replaces the background except for its rounded
            // corners. Leave the large center to the chart's own paint.
            const auto d=m.page.dashboard();
            const int top=d.y+17,bottom=d.y+d.h-17; // 16 px radius plus rounding
            rect(0,60,m.page.w+2,top-60,canvas);
            rect(0,top,d.x,bottom-top,canvas);
            rect(d.x+d.w,top,m.page.w+2-d.x-d.w,bottom-top,canvas);
            rect(0,bottom,m.page.w+2,m.page.h+2-bottom,canvas);
        }else if(!glass_)rect(0,60,m.page.w+2,m.page.h-58,canvas);
        else{
            // Fractional scaling can leave one physical pixel at either edge.
            rect(m.page.w,0,2,m.page.h+2,canvas);
            rect(0,m.page.h,m.page.w,2,canvas);
        }
        header(m);
        if(m.rate.open)drawRates(m);
        else if(m.editor.open){if(m.editor.styling)drawStyle(m);else drawEditor(m);}
        else drawPanel(m);
        if(m.focus>=0&&m.tab()==Home&&!m.skin.open){auto a=bounds(m.box(m.focus));DrawFocusRect(dc_,&a);}
        if(m.skin.open)at({m.page.w-W,0,0,0},[&]{drawSkins(m);});
        else skinArt_.reset();
        RestoreDC(dc_,saved);
    }
};
} // namespace fl
