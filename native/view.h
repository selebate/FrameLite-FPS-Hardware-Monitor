#pragma once
#include <windows.h>
#include <string>
#include <cmath>
#include <algorithm>
#include <cstdarg>
#include "stats.h"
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
constexpr const wchar_t* sources[] = {L"自动 · 内置优先", L"仅内置 PresentMon", L"RTSS 兼容"};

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
    EditItems,PrevHw,NextHw,Access,EditStyle,NumButtons,
    MetricStart=32,SensorStart=64 };
constexpr Box buttons[NumButtons]={
    {160,0,106,60},{272,0,104,60},{384,0,122,60},{730,8,146,44},
    {67,98,131,30},{24,64,306,34},{204,98,160,30},{752,79,124,40},
    {24,470,132,38},{558,79,72,40},{637,79,106,40},
    {614,471,124,36},{440,473,67,32},{516,473,77,32},
    {382,79,161,40},{746,471,130,36}
};
constexpr Box chartBox{48,302,748,139}, previewBox{352,136,524,272};
struct Model {
    DWORD pid=0,selected=0;
    bool automatic=true,overlay=true,fallback=false,trackingDisplay=false;
    bool needAccess=false,desktop=false,limited=false,frameLost=false;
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
    Text target=L"选择游戏进程",name,previousName;
    Text status=L"如需指定游戏，请点击「手动选择游戏」。";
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
        case Export:return r.count>0||!previousName.empty();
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
        auto& handle=fonts_[font][size];
        if(!handle)handle=CreateFontW(-s(size),0,0,0,font==2?FW_SEMIBOLD:font==1?FW_BOLD:FW_NORMAL,
            FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,
            DEFAULT_PITCH,font==2?L"Segoe UI":font==3?L"Segoe MDL2 Assets":L"Microsoft YaHei UI");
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
        text(L"FrameLite",59,0,100,59,21,ink,2);
        const wchar_t* title[]={L"监控概览",L"悬浮窗",L"采集设置"};
        const wchar_t* icon[]={L"\uE9D9",L"\uE7F4",L"\uE9E9"};
        for(int i=0;i<3;++i){
            auto b=buttons[i];bool active=i==m.tab();
            if(!visible(b))continue;
            auto c=active||m.hover==i?accent:muted;
            int start=b.x+(b.w-(i==Configure?66:80))/2;
            text(icon[i],start,0,20,60,16,c,3);
            text(title[i],start+24,0,b.w-24,60,14,c,active?1:0);
            if(active)rect(start-3,57,i==Configure?73:87,3,accent);
        }
        const auto badge=m.limited?RGB(255,244,224):pale;
        const auto fg=m.limited?RGB(150,87,19):accent;
        int start=m.limited?529:611;
        roundBox(start,15,712-start,30,15,badge);
        text(L"\uEA18",start+10,15,19,30,14,fg,3,DT_CENTER);
        text(m.limited?L"普通权限 · 仅显示可用项":L"管理员",start+33,15,712-start-38,30,12,fg,1);
        if(m.hover==Overlay)roundBox(730,8,146,44,8,panel);
        text(L"游戏内显示",736,8,85,44,13,ink,0,DT_RIGHT);toggle(832,21,m.overlay);
    }
    void session(const Model& m){
        if(!visible({0,60,W,78}))return;
        auto hot=[&](int i){return m.hover==i||m.focus==i;};
        roundBox(24,76,39,43,11,pale);
        text(L"\uE7FC",24,76,39,43,22,accent,3,DT_CENTER);
        Text title=m.pid||m.r.count?m.name:m.selected?m.target:m.automatic?L"等待游戏":L"选择游戏进程";
        if(hot(Target))roundBox(68,65,262,32,6,panel);
        text(title,76,65,225,32,16,hot(Target)?accent:ink,1);
        chevron(312,82,muted);
        text(L"自动识别",76,98,66,30,13,hot(Auto)?accent:muted);
        toggle(149,104,m.automatic);
        rect(197,105,1,16,line);
        const wchar_t* source=sources[m.source];
        if(m.sensorsOnly())source=L"仅硬件";
        else if(m.fallback)source=m.framesReady()?L"RTSS 回退":L"等待 RTSS";
        else if(m.pid&&m.native())source=m.trackingDisplay?L"内置 ETW · 扩展":L"内置 PresentMon";
        text(source,
            212,98,143,30,12,hot(Source)?accent:muted);
        if(m.accessButton())control(buttons[Access],m.limited?L"以管理员重启":L"查看采集权限",hot(Access),true,false,m.limited?accent:danger);
        else{
            auto state=m.pid?(m.limited&&!m.framesReady()&&m.output().hasHardware()?L"仅硬件":m.r.stale?L"等待帧":m.desktop?L"后台采集":L"监控中"):m.r.count?L"已停止":L"待机";
            roundBox(361,83,96,32,16,m.pid?pale:panel);
            roundBox(374,96,7,7,4,m.pid?accent:muted);
            text(state,386,83,64,32,13,m.pid?accent:muted,1,DT_CENTER);
            if(m.r.count)text(fmt(L"%02u:%02u:%02u",m.duration/3600,m.duration/60%60,m.duration%60),463,80,86,38,14,muted,2,DT_CENTER);
        }
        control(buttons[Reset],L"清零",hot(Reset),m.enabled(Reset));
        control(buttons[Export],L"导出 CSV",hot(Export),m.enabled(Export));
        control(buttons[Toggle],m.pid?L"■  停止监控":m.selected?L"开始监控":L"手动选择游戏",hot(Toggle),true,!m.pid,m.pid?danger:ink);
    }
    void metrics(const Model& m){
        if(!visible({40,148,820,106}))return;
        if(m.output().frames.empty()){
            text(m.limited&&!m.prefs.frames.empty()?L"等待新的帧时间读数":L"帧率读数已隐藏",48,158,800,42,20,bg,1);
            text(L"逐帧采集、帧时间曲线和导出仍然可用。",48,201,800,32,13,soft);return;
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
        text(L"帧时间峰值",48,260,107,38,14,bg,1);
        text(L"近 12 秒   ·   每 100 ms 取峰值",163,260,300,38,12,soft);
        if(!m.framesReady()){
            text(m.needAccess?L"内置帧率采集权限不足":m.pid?L"等待首个有效帧间隔":m.automatic?L"进入游戏后自动开始监控":L"选择游戏进程即可开始监控",
                58,317,784,35,17,bg,1,DT_CENTER);
            text(m.status,56,358,788,28,13,soft,0,DT_CENTER);
            return;
        }
        const auto& p=m.r.peaks;
        const int high=int(std::max_element(p,p+120)-p);
        const double maxMs=std::max(24.,std::ceil(p[high]/3.)*3.);
        auto px=[](int j){return 49+j*745/119;};
        auto py=[&](int j){return 419-int(101*p[j]/maxMs);};
        for(int k=0;k<=3;++k){
            int y=419-k*101/3;
            if(!k)rect(49,y,746,1,gridLine);
            else for(int x=49;x<795;x+=7)rect(x,y,3,1,gridLine);
            text(fmt(L"%.0f ms",maxMs*k/3),795,y-11,56,22,11,soft,0,DT_RIGHT);
        }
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
            text(k==6?Text(L"现在"):fmt(L"−%d s",12-2*k),49+k*745/6-(k?28:0),422,57,24,11,soft,0,k?DT_CENTER:DT_LEFT);
        const int pick=m.chart>=0?m.chart:high,x=px(pick),y=py(pick);
        if(m.chart>=0){
            for(int iy=306;iy<418;iy+=6)rect(x,iy,1,3,soft);
            int tx=x>615?x-173:x+9;
            roundBox(tx,305,166,27,5,panel);
            Text label=p[pick]?fmt(L"%.1f 秒前    %.2f ms",(119-pick)/10.,p[pick]):L"该时段无帧间隔";
            text(label,tx,305,166,27,12,ink,1,DT_CENTER);
        }else if(p[high]){
            text(fmt(L"%.2f ms",p[high]),x>690?x-97:x+10,y-18,90,21,12,amber,2,x>690?DT_RIGHT:DT_LEFT);
        }
        if(p[pick])roundBox(x-3,y-3,7,7,4,amber);
    }
    void hardware(const Model& m){
        if(!visible({0,465,W,235}))return;
        text(L"硬件监控",25,470,80,38,16,ink,1);toggle(112,480,m.prefs.enabled);
        text(m.limited&&m.prefs.enabled?fmt(L"可用 %zu / 已选 %zu 项",m.output().order.size(),m.prefs.order.size()):
             m.prefs.hasHardware()?fmt(L"%zu 项   ·   每 %u ms 采样",m.prefs.order.size(),m.prefs.refresh.hardwareMs):
             fmt(L"已停止采样   ·   已保留 %zu 项",m.prefs.order.size()),164,470,260,38,12,muted);
        if(m.hwPages()>1){
            control(buttons[PrevHw],L"‹  上页",m.hover==PrevHw);
            control(buttons[NextHw],fmt(L"%d/%d   ›",m.sensorPage+1,m.hwPages()),m.hover==NextHw);
        }
        for(int i:{EditItems,EditStyle}){
            auto b=buttons[i];bool hot=m.hover==i||m.focus==i;
            roundBox(b.x,b.y,b.w,b.h,7,hot?pale:bg,hot?accent:line);
            text(i==EditStyle?L"\uE771":L"\uE70F",b.x+12,b.y,23,b.h,15,accent,3,DT_CENTER);
            text(i==EditStyle?L"外观与位置":L"编辑已选项",b.x+41,b.y,b.w-45,b.h,13,hot?accent:ink);
        }
        roundBox(24,517,852,165,10,bg,line);
        if(!m.prefs.hasHardware()){
            text(L"硬件监控已关闭",44,552,810,36,17,muted,1,DT_CENTER);
            text(L"可以只看帧率。开启硬件监控后，会按已选项目读取传感器。",44,592,810,32,13,muted,0,DT_CENTER);return;
        }
        if(!m.output().hasHardware()){
            text(L"暂时没有可用的硬件读数",44,552,810,36,17,muted,1,DT_CENTER);
            text(L"部分项目需要两次采样。可在「编辑已选项」中查看数据来源。",44,592,810,32,13,muted,0,DT_CENTER);return;
        }
        Model::DeviceRow rows[5]{};
        int count=std::clamp(m.deviceRows(rows)-m.sensorPage*5,1,5);
        const wchar_t* names[]={L"处理器  CPU",L"内存  RAM",L"显卡  GPU"};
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
                text(label,b.x+10,b.y,71,b.h,12,hot?accent:muted);
                auto value=v.display(id);
                int size=value.size()>10?12:value.size()>7?14:15;
                int offset=label.size()<=3?53:70;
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
        text(hardware?L"可用硬件预览":L"等待可用数据",48,152,350,34,17,bg,1);
        text(hardware?L"仅显示已读取的项目":L"勾选和排序已保留",425,153,426,32,12,soft,0,DT_RIGHT);
        rect(48,195,802,1,gridLine);
        if(hardware){
            int cap=std::min(758*dpi_/p.hudWidth(),153*dpi_/p.hudHeight());
            if(hud_.render(m,p,std::max(1,std::min(p.style.fontDpi(dpi_),cap)))){
                const auto& layer=hud_.layer();
                layer.blit(dc_,s(450)-layer.width()/2,s(283)-layer.height()/2);
            }
        }else{
            text(m.prefs.enabled?L"等待传感器返回读数":L"硬件监控已关闭",49,237,802,42,17,bg,1,DT_CENTER);
            text(m.prefs.enabled?L"部分项目需等待两次采样，也可以点击「编辑已选项」查看原因。":
                L"打开下方「硬件监控」即可查看可用的硬件数据。",49,284,802,27,13,soft,0,DT_CENTER);
        }
        rect(48,371,802,1,gridLine);
        text(m.needAccess?L"内置帧率采集权限不足":m.pid?L"等待游戏帧数据":m.automatic?L"正在等待前台游戏":L"请手动选择游戏",
             48,381,802,27,13,m.needAccess?amber:mint,1);
        text(m.status,48,410,802,30,13,soft);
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
    void dpi(int value){if(dpi_!=value){clearFonts();dpi_=value;}}
    int s(int n)const{return MulDiv(n,dpi_,96);}
    int logical(int px)const{return MulDiv(px,96,dpi_);}
    RECT bounds(Box b)const{return {s(b.x),s(b.y),s(b.x+b.w),s(b.y+b.h)};}
    void paint(HDC dc,const Model& m,bool hud){
        if(hud){hud_.paint(dc,m,dpi_);return;}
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
