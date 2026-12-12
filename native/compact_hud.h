#pragma once
// Included inside namespace fl after the view model and metric() in view.h.
// The HUD has no timers or sampling logic. It draws the same snapshot as the panel.
class CompactHud {
    enum Face { Label, Number };
    HFONT fonts_[2][20]{};
    int dpi_=0;
    HudLayer surface_;
    static constexpr COLORREF digit=RGB(245,249,252);
    void release(){
        for(auto& face:fonts_)for(auto& f:face)if(f){DeleteObject(f);f=nullptr;}
    }
    int px(int x)const{return MulDiv(x,dpi_,96);}
    void fill(HDC dc, int x,int y,int w,int h,COLORREF c)const{
        RECT r{px(x),px(y),px(x+w),px(y+h)};
        SetDCBrushColor(dc,c);
        FillRect(dc,&r,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    }
    // Sizes and coordinates passed here are logical, returned widths are device
    // pixels. Build each face once per DPI, including narrower fallback sizes.
    SIZE measure(HDC dc,std::wstring_view s,Face face,int size) {
        auto& f=fonts_[face][size];
        if(!f)f=CreateFontW(-px(size),0,0,0,face==Number?FW_SEMIBOLD:FW_NORMAL,
            FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,
            ANTIALIASED_QUALITY,DEFAULT_PITCH,face==Number?L"Segoe UI":L"Microsoft YaHei UI");
        SelectObject(dc,f);
        SIZE bounds{};
        GetTextExtentPoint32W(dc,s.data(),int(s.size()),&bounds);
        return bounds;
    }
    void draw(HDC dc,std::wstring_view s,Face face,int size,COLORREF c,
              int x,int y,int width,int height,bool right=false){
        if(s.empty()||width<=0)return;
        SIZE bounds=measure(dc,s,face,size);
        while(size>9&&bounds.cx>width)bounds=measure(dc,s,face,--size);
        RECT clip{x,y,x+width,y+height};
        SetTextColor(dc,c);
        if(bounds.cx<=width) {
            ExtTextOutW(dc,right?x+width-bounds.cx:x,y+(height-bounds.cy)/2,ETO_CLIPPED,
                        &clip,s.data(),UINT(s.size()),nullptr);
        } else {
            // Extreme readings must not overlap the next column.
            DrawTextW(dc,s.data(),int(s.size()),&clip,DT_NOPREFIX|DT_SINGLELINE|
                      DT_VCENTER|DT_END_ELLIPSIS|(right?DT_RIGHT:DT_LEFT));
        }
    }
    void cell(HDC dc,std::wstring_view title,std::wstring_view number,int x,int y,
              int width,int height,int inset,bool frame=false){
        int left=px(x+inset),top=px(y),right=px(x+width-inset),h=px(y+height)-top;
        const bool valid=number!=L"—";
        auto end=number.find_first_of(L"%VWGM°m");
        std::wstring_view unit;
        if(end!=number.npos){unit=number.substr(end);number=number.substr(0,end);}
        // Each column owns both margins. Never let a unit run into the next
        // label. Preserve the number's size first and narrow long captions.
        const int unitWidth=unit.empty()?0:int(measure(dc,unit,Label,10).cx);
        const int unitSpace=unit.empty()?0:std::max(2,px(3));
        const int numWidth=measure(dc,number,Number,13).cx;
        const int captionWidth=measure(dc,title,Label,11).cx;
        const int minWidth=measure(dc,title,Label,9).cx;
        int gap=px(frame?10:7);
        int room=right-left-unitWidth-unitSpace;
        if(room-numWidth-minWidth<gap)gap=std::max(px(3),room-numWidth-minWidth);
        int labelWidth=std::clamp(room-gap-numWidth,std::min(minWidth,captionWidth),captionWidth);
        if(frame){
            // Centre each label/value pair in a stable lane. The common case
            // reserves three digits of text even while the reading is small.
            int reserve=std::max(numWidth,int(measure(dc,L"888",Number,13).cx));
            int trim=std::max(0,(room-reserve-gap-labelWidth)/2);
            left+=trim;right-=trim;
        }
        draw(dc,title,Label,11,HudLayer::labelMask,left,top,labelWidth,h);
        if(!unit.empty())draw(dc,unit,Label,10,HudLayer::mutedMask,right-unitWidth,top+px(1),unitWidth,h-px(1));
        int numLeft=left+labelWidth+gap;
        draw(dc,number,Number,13,valid?HudLayer::valueMask:HudLayer::mutedMask,
             numLeft,top,right-unitWidth-unitSpace-numLeft,h,true);
    }
public:
    CompactHud()=default;
    CompactHud(const CompactHud&)=delete;
    CompactHud& operator=(const CompactHud&)=delete;
    ~CompactHud(){release();}
    static const wchar_t* label(FrameId f) {
        constexpr const wchar_t* names[]={L"FPS",L"1% Low",L"0.1% Low",L"平均 FPS",L"帧时间",L"最长帧"};
        static_assert(_countof(names)==FrameCount);
        return names[f];
    }
    static Text rowLabel(SensorId s){
        if(s>=EffectiveFirst&&s<=EffectiveLast)return fmt(L"有效%d",1+s-EffectiveFirst);
        if(s>=CoreFirst&&s<=CoreLast)return fmt(L"核心%d",1+s-CoreFirst);
        switch(s){
            case GpuLoad:case CpuLoad:case RamLoad:return L"占用";
            case GpuTemp:case CpuTemp:return L"温度";
            case GpuFreq:case CpuFreq:return L"频率";
            case GpuWatts:case CpuWatts:return L"功耗";
            case GpuVolts:case CpuVolts:return L"电压";
            case CpuEff:return L"有效频率";
            case CpuPeak:return L"最高频率";
            case RamUsed:return L"已用";
            case RamFree:return L"可用";
            case RamHot:return L"最高温度";
            case RamFreq:return L"时钟";
            case FanSpeed:return L"风扇";
            case VramUsed:return L"显存";
            case VramFreq:return L"显存频率";
            case VramTemp:return L"显存温度";
            case Ccd1:return L"CCD1";
            case Ccd2:return L"CCD2";
            default:return definitions[s].shortName;
        }
    }
    static Text value(const SensorValue& v,SensorId s){
        auto out=v.display(s);
        out.erase(std::remove(out.begin(),out.end(),L' '),out.end());
        return out;
    }
    static COLORREF color(FrameId f){
        constexpr COLORREF palette[]={RGB(88,229,191),RGB(146,198,255),RGB(255,202,121),
            digit,RGB(191,193,255),RGB(255,176,189)};
        static_assert(_countof(palette)==FrameCount);
        return palette[f];
    }
    const HudLayer& layer()const{return surface_;}
    void releaseSurface(){surface_.release();}
    void plate(HDC dc,RECT area,const HudStyle& style,int dpi){surface_.previewPlate(dc,area,style,dpi);}
    bool render(const Model& m,const SensorPrefs& p,int dpi,bool example=false){
        if(!p.hasOverlay())return false;
        if(dpi_!=dpi){release();dpi_=dpi;}
        const auto& g=p.geometry();
        const int w=p.hudWidth(),pad=g.pad,inner=w-2*pad;
        auto dc=surface_.begin(px(w),px(p.hudHeight()),p.style,dpi);
        if(!dc)return false;
        const int saved=SaveDC(dc);
        if(!saved)return false;
        const int weight=100-p.style.transparency;
        const COLORREF rule=RGB(0,0,weight*43/100);
        const COLORREF hairline=RGB(0,0,weight*28/100);
        int y=pad;
        if(!p.frames.empty()){
            int cols=p.frameCols();
            for(int i=0;i<int(p.frames.size());++i){
                auto id=p.frames[i];
                int j=i%cols,x=pad+j*inner/cols;
                constexpr const wchar_t* examples[]={L"248",L"164",L"132",L"239",L"4.03",L"24.80"};
                auto v=example?Text(examples[id]):metric(m.r,id,m.pid!=0);
                if(id>=FrameMs&&v!=L"—")v+=L"ms";
                int top=y+i/cols*g.frameStep;
                if(j)fill(dc,x,top+5,1,g.frameStep-10,rule);
                cell(dc,label(id),v,x,top,(j+1)*inner/cols-j*inner/cols,g.frameStep,g.inset,true);
            }
            y+=p.frameRows()*g.frameStep;
        }
        if(p.hasHardware()){
            const DeviceRows layout(p.order,p.columns);
            const int span=inner-g.device,cols=layout.columns;
            for(int row=0;row<layout.rows;++row){
                int start=layout.begin[row];
                auto head=layout.items[start];
                bool first=!start||deviceOf(head)!=deviceOf(layout.items[start-1]);
                if(first&&(!p.frames.empty()||row)){
                    fill(dc,pad+4,y+g.gap/2,inner-8,1,row?hairline:rule);
                    y+=g.gap;
                }
                if(first){
                    // Vertically centre the device name for a two-row block.
                    int groupRows=layout.rowOf[layout.groupEnd(start)-1]-row+1;
                    int band=groupRows==2?2*g.rowStep:g.rowStep;
                    draw(dc,deviceLabel(head),Number,11,HudLayer::labelMask,px(pad+4),px(y),
                         px(g.device-8),px(y+band)-px(y));
                }
                for(int i=start;i<layout.begin[row+1];++i){
                    auto id=layout.items[i];int j=i-start,x=pad+g.device+j*span/cols;
                    if(j)fill(dc,x,y+5,1,g.rowStep-10,hairline);
                    auto shown=example?demo(id):value(m.samples.data[id],id);
                    cell(dc,rowLabel(id),shown,x,y,(j+1)*span/cols-j*span/cols,g.rowStep,g.inset);
                }
                y+=g.rowStep;
            }
        }
        RestoreDC(dc,saved);
        surface_.finish(p.style);
        return true;
    }
    void paint(HDC dc,const Model& m,int dpi){
        const auto& layout=m.output();
        if(!render(m,layout,dpi))return;
        // Non-layered print and test targets need an explicit backdrop.
        int state=SaveDC(dc);
        fill(dc,0,0,layout.hudWidth(),layout.hudHeight(),RGB(58,74,90));
        surface_.blit(dc,0,0);
        RestoreDC(dc,state);
    }
private:
    // Only for the explicitly marked styling sample, never for monitoring.
    static Text demo(SensorId id){
        constexpr double cpu[]={38.4,5420,1.16,112.7,53,2120,1.18,5640,51,48};
        constexpr double ram[]={17.8,56,14.2,13,12.5,13,14,14,4200};
        constexpr double gpu[]={94,62,426.3,14.6,2925,.96,14001,47,68};
        static_assert(_countof(cpu)==CoreFirst&&_countof(ram)==GpuLoad-RamUsed&&_countof(gpu)==SensorCount-GpuLoad);
        double n=id>=GpuLoad?gpu[id-GpuLoad]:id>=RamUsed?ram[id-RamUsed]:
            id>=EffectiveFirst?2310:id>=CoreFirst?5400:cpu[id];
        return value({n,Origin::Windows},id);
    }
};
