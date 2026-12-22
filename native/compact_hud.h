#pragma once
// Included inside namespace fl after the view model and metric() in view.h.
// The HUD has no timers or sampling logic. It draws the same snapshot as the panel.
class CompactHud {
    enum Face { Label, Number };
    HFONT fonts_[2][20]{};
    struct FixedText {
        int available=-1, size=0, width=0, center2=0;
    };
    FixedText deviceText_[3]{};
    int digitCenter2_[20]{}, dashCenter2_[20]{};
    // Fixed anchors per metric. Only a change in cell width or DPI needs
    // another measurement of captions, units and the reserved numeric field.
    struct CellLayout {
        int width=0,trim=0,caption=0,gap=0,unit=0,space=0;
        bool strip=false;
        FixedText titleText,unitText;
        RECT numberBox{};
        Text last;
        size_t suffix=0;
    };
    CellLayout cells_[FrameCount+SensorCount]{};
    int dpi_=0;
    bool englishLabels_=false;
    HudLayer surface_;
    std::optional<SensorPrefs> cached_;
    SensorValue sensors_[SensorCount]{};
    bool sample_=false,partial_=false;
    uint64_t revision_=0;
    static constexpr COLORREF digit=RGB(245,249,252);
    void release(){
        for(auto& face:fonts_)for(auto& f:face)if(f){DeleteObject(f);f=nullptr;}
        for(auto& cell:cells_)cell={};
        for(auto& device:deviceText_)device={};
        std::fill_n(digitCenter2_,_countof(digitCenter2_),0);
        std::fill_n(dashCenter2_,_countof(dashCenter2_),0);
    }
    int px(int x)const{return MulDiv(x,dpi_,96);}
    void fill(HDC dc, int x,int y,int w,int h,COLORREF c)const{
        RECT r{px(x),px(y),px(x+w),px(y+h)};
        SetDCBrushColor(dc,c);
        FillRect(dc,&r,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    }
    // Sizes and coordinates passed here are logical, returned widths are device
    // pixels. Build each face once per DPI, including narrower fallback sizes.
    void selectFont(HDC dc,Face face,int size) {
        size=std::clamp(size,1,int(_countof(fonts_[0]))-1);
        auto& f=fonts_[face][size];
        if(!f)f=CreateFontW(-std::max(1,px(size)),0,0,0,face==Number?FW_SEMIBOLD:FW_NORMAL,
            FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,
            ANTIALIASED_QUALITY,DEFAULT_PITCH,face==Number||englishLabels_?L"Segoe UI":L"Microsoft YaHei UI");
        SelectObject(dc,f);
    }
    SIZE measure(HDC dc,std::wstring_view s,Face face,int size) {
        selectFont(dc,face,size);
        SIZE bounds{};
        GetTextExtentPoint32W(dc,s.data(),int(s.size()),&bounds);
        return bounds;
    }
    // Line boxes include different amounts of ascent and descent for YaHei,
    // Segoe and lowercase units. Cache twice the glyph center relative to
    // TA_TOP so all runs use the same physical row center, including half pixels.
    static int inkCenter2(HDC dc,std::wstring_view text,int fallback){
        TEXTMETRICW tm{};
        if(!GetTextMetricsW(dc,&tm))return fallback;
        const MAT2 identity{{0,1},{0,0},{0,0},{0,1}};
        int top=tm.tmHeight,bottom=0;
        for(auto ch:text){
            if(ch==L' ')continue;
            GLYPHMETRICS gm{};
            if(GetGlyphOutlineW(dc,ch,GGO_METRICS,&gm,0,nullptr,&identity)==GDI_ERROR)return fallback;
            if(!gm.gmBlackBoxY)continue;
            int y=tm.tmAscent-gm.gmptGlyphOrigin.y;
            top=std::min(top,y);bottom=std::max(bottom,y+int(gm.gmBlackBoxY));
        }
        return bottom>top?top+bottom:fallback;
    }
    void draw(HDC dc,std::wstring_view s,Face face,int size,COLORREF c,
              int x,int y,int width,int height,FixedText* fixed=nullptr){
        if(s.empty()||width<=0||height<=0)return;
        const bool right=!fixed;
        int runWidth=0,center2=0;
        if(fixed&&fixed->available==width){
            selectFont(dc,face,fixed->size);
            runWidth=fixed->width;center2=fixed->center2;
        }else{
            size=std::clamp(size,1,int(_countof(fonts_[0]))-1);
            SIZE bounds=measure(dc,s,face,size);
            const int minimum=right?8:9;
            while(size>minimum&&bounds.cx>width)bounds=measure(dc,s,face,--size);
            runWidth=bounds.cx;
            if(fixed){
                center2=inkCenter2(dc,s,bounds.cy);
                *fixed={width,size,runWidth,center2};
            }else{
                // A single reference per size keeps the baseline independent
                // of the current digits, decimal point or estimate prefix.
                bool missing=s==L"—";
                int& center=missing?dashCenter2_[size]:digitCenter2_[size];
                if(!center)center=inkCenter2(dc,missing?L"—":L"0123456789",bounds.cy);
                center2=center;
            }
        }
        RECT clip{x,y,x+width,y+height};
        SetTextColor(dc,c);
        int origin=y+MulDiv(height-center2,1,2);
        if(runWidth<=width) {
            ExtTextOutW(dc,right?x+width-runWidth:x,origin,ETO_CLIPPED,
                        &clip,s.data(),UINT(s.size()),nullptr);
        } else {
            // Extreme readings must not overlap the next column.
            clip.top=std::max(clip.top,LONG(origin));
            DrawTextW(dc,s.data(),int(s.size()),&clip,DT_NOPREFIX|DT_SINGLELINE|
                      DT_END_ELLIPSIS|(right?DT_RIGHT:DT_LEFT));
        }
    }
    void cell(HDC dc,int slot,std::wstring_view title,std::wstring_view number,int x,int y,
              int width,int height,int inset,bool strip=false){
        int left=px(x+inset),top=px(y),right=px(x+width-inset),h=px(y+height)-top;
        const bool valid=number!=L"—",frame=slot<FrameCount;
        auto& field=cells_[slot];
        field.last=number;
        std::wstring_view unit;
        if(frame){
            if(milliseconds(slot))unit=L"ms";
        }else{
            // Use the metric's unit even while unavailable, leaving its slot blank.
            std::wstring_view format=definitions[slot-FrameCount].format;
            if(format.back()==L'%')unit=L"%";
            else if(auto pos=format.rfind(L' ');pos!=format.npos)unit=format.substr(pos+1);
            if(valid&&number.size()>=unit.size())number.remove_suffix(unit.size());
        }
        field.suffix=field.last.size()-number.size();
        if(field.width!=right-left||field.strip!=strip){
            field.strip=strip;
            field.width=right-left;
            field.unit=unit.empty()?0:int(measure(dc,unit,Label,10).cx);
            field.space=unit.empty()?0:std::max(2,px(strip?2:3));
            // Match the fixed numeric budget to the metric, never to the
            // current sample. Short strip labels stay beside their numbers.
            auto sample=L"888.8";
            if(frame&&milliseconds(slot))sample=strip?L"88.88":L"888.88";
            else if(frame&&slot!=FpsAverage)sample=strip?L"888":L"8888";
            else if(unit==L"MHz")sample=strip&&slot!=FrameCount+int(VramFreq)?L"8888":L"88888";
            else if(strip&&(slot==FrameCount+int(GpuLoad)||slot==FrameCount+int(GpuTemp)||
                            slot==FrameCount+int(FanSpeed)))sample=L"888";
            else if(strip&&(slot==FrameCount+int(CpuTemp)||slot==FrameCount+int(CpuLoad)||
                            slot==FrameCount+int(RamLoad)||unit==L"GiB"))sample=L"88.8";
            const int reserve=measure(dc,sample,Number,13).cx;
            const int caption=measure(dc,title,Label,11).cx;
            const int minimum=std::min(caption,int(measure(dc,title,Label,9).cx));
            const int room=field.width-field.unit-field.space-reserve;
            const int idealGap=std::clamp(room-caption,px(3),px(strip?6:frame?10:7));
            field.caption=std::clamp(room-idealGap,minimum,caption);
            field.trim=frame||strip?std::max(0,(room-idealGap-field.caption)/2):0;
            // A fourth FPS digit or an estimate prefix may use spare space
            // before the right-aligned number without moving the caption.
            field.gap=strip?px(3):idealGap;
        }
        left+=field.trim;right-=field.trim;
        draw(dc,title,Label,11,HudLayer::labelMask,left,top,field.caption,h,&field.titleText);
        if(valid&&!unit.empty())draw(dc,unit,Label,10,HudLayer::mutedMask,right-field.unit,top,field.unit,h,&field.unitText);
        int numLeft=left+field.caption+field.gap;
        field.numberBox={numLeft,top,right-field.unit-field.space,top+h};
        draw(dc,number,Number,13,valid?HudLayer::valueMask:HudLayer::mutedMask,
             numLeft,top,right-field.unit-field.space-numLeft,h);
    }
    // Reuse the composited captions, units and separators. Touch just the
    // numerical glyphs that changed after rounding to the displayed precision.
    bool refreshDigits(const Model& m,const SensorPrefs& p){
        int pending[FrameCount+SensorCount],n=0;
        auto change=[&](int key,Text next){
            auto& f=cells_[key];
            if(f.last==next)return true;
            if(!partial_||next==L"—"||f.last==L"—"||next.size()<f.suffix)return false;
            f.last=std::move(next);pending[n++]=key;return true;
        };
        for(auto id:p.frames)if(!change(id,metric(m.r,id,m.pid!=0)))return false;
        if(p.hasHardware())for(auto id:p.order){
            auto& old=sensors_[id];
            const auto& v=m.samples.data[id];
            if(old.source==v.source&&old.value==v.value)continue;
            old=v;
            if(!change(FrameCount+int(id),value(v,id)))return false;
        }
        if(!n)return true;
        HDC dc=surface_.maskDC();
        int saved=SaveDC(dc);
        if(!saved)return false;
        for(int i=0;i<n;++i){
            auto& f=cells_[pending[i]];
            RECT r=f.numberBox;
            PatBlt(dc,r.left,r.top,r.right-r.left,r.bottom-r.top,BLACKNESS);
            std::wstring_view number=f.last;
            number.remove_suffix(f.suffix);
            draw(dc,number,Number,13,HudLayer::valueMask,r.left,r.top,r.right-r.left,r.bottom-r.top);
        }
        RestoreDC(dc,saved);
        GdiFlush();
        for(int i=0;i<n;++i){
            RECT r=cells_[pending[i]].numberBox;
            if(!surface_.isolated(r,false))return false;
            surface_.compose(p.style,r);
        }
        ++revision_;
        return true;
    }
public:
    CompactHud()=default;
    CompactHud(const CompactHud&)=delete;
    CompactHud& operator=(const CompactHud&)=delete;
    ~CompactHud(){release();}
    static const wchar_t* label(FrameId f) {
        constexpr const wchar_t* names[]={L"FPS",L"1% Low",L"0.1% Low",L"平均 FPS",L"帧时间",L"最长帧"};
        if(f>=NativeFps)return frameLabel(f);
        return english()?frameLabel(f):names[f];
    }
    static Text rowLabel(SensorId s){
        if(english())return sensorShort(s);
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
            digit,RGB(191,193,255),RGB(255,176,189),RGB(109,230,204),RGB(158,236,216),
            RGB(146,198,255),RGB(190,211,255),RGB(255,207,143),RGB(255,183,147)};
        static_assert(_countof(palette)==FrameCount);
        return palette[f];
    }
    const HudLayer& layer()const{return surface_;}
    uint64_t revision()const{return revision_;}
    void releaseSurface(){cached_.reset();surface_.release();}
    void plate(HDC dc,RECT area,const HudStyle& style,int dpi){
        cached_.reset();surface_.previewPlate(dc,area,style,dpi);
    }
    bool render(const Model& m,const SensorPrefs& p,int dpi,bool example=false){
        if(!p.hasOverlay())return false;
        if(cached_&&example==sample_&&dpi==dpi_&&englishLabels_==english()){
            const auto& old=*cached_;
            if(old.order==p.order&&old.frames==p.frames&&old.enabled==p.enabled&&old.spacing==p.spacing&&
               old.columns==p.columns&&old.singleRow==p.singleRow&&old.style==p.style&&
               (example||refreshDigits(m,p)))return true;
        }
        cached_.reset();
        if(dpi_!=dpi||englishLabels_!=english()){release();dpi_=dpi;englishLabels_=english();}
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
        auto frameValue=[&](FrameId id){
            constexpr const wchar_t* examples[]={L"248",L"164",L"132",L"239",L"4.03",L"24.80",
                                                  L"124",L"8.06",L"248",L"4.03",L"13.42",L"28.64"};
            static_assert(_countof(examples)==FrameCount);
            return example?Text(examples[id]):metric(m.r,id,m.pid!=0);
        };
        if(p.singleRow){
            const int h=g.frameStep;
            p.stripLayout([&](int slot,int x,int width,bool device){
                if(device){
                    int start=x-g.device-g.inset;
                    if(start!=pad)fill(dc,start,y+2,1,h-4,RGB(0,0,weight*68/100));
                    int left=start+g.inset;
                    auto caption=deviceLabel(SensorId(slot-FrameCount));
                    auto size=measure(dc,caption,Number,11);
                    int top=px(y+2),bottom=px(y+h-2),l=px(left),r=px(x);
                    // Device names use the user's label color on a subtle chip.
                    if(weight){
                        SelectObject(dc,GetStockObject(NULL_PEN));
                        SelectObject(dc,GetStockObject(DC_BRUSH));
                        SetDCBrushColor(dc,RGB(0,0,weight*32/100));
                        RoundRect(dc,l,top,r,bottom,px(8),px(8));
                    }
                    int offset=std::max(0,(r-l-int(size.cx))/2);
                    draw(dc,caption,Number,11,HudLayer::labelMask,l+offset,top,r-l-offset,bottom-top,
                         &deviceText_[deviceOf(SensorId(slot-FrameCount))]);
                }else if(x!=pad)fill(dc,x,y+5,1,h-10,slot<FrameCount?rule:hairline);
                if(slot<FrameCount){
                    auto id=FrameId(slot);
                    cell(dc,slot,label(id),frameValue(id),x,y,width,h,g.inset-1,true);
                }else{
                    auto id=SensorId(slot-FrameCount);
                    auto shown=example?demo(id):value(m.samples.data[id],id);
                    cell(dc,slot,rowLabel(id),shown,x,y,width,h,g.inset-1,true);
                }
            });
        }else if(!p.frames.empty()){
            int cols=p.frameCols();
            for(int i=0;i<int(p.frames.size());++i){
                auto id=p.frames[i];
                int j=i%cols,x=pad+j*inner/cols;
                auto v=frameValue(id);
                int top=y+i/cols*g.frameStep;
                if(j)fill(dc,x,top+5,1,g.frameStep-10,rule);
                cell(dc,id,label(id),v,x,top,(j+1)*inner/cols-j*inner/cols,g.frameStep,g.inset);
            }
            y+=p.frameRows()*g.frameStep;
        }
        if(!p.singleRow&&p.hasHardware()){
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
                    // Align each heading with the center of its device block,
                    // including groups that wrap into three or more rows.
                    int groupRows=layout.rowOf[layout.groupEnd(start)-1]-row+1;
                    int band=groupRows*g.rowStep;
                    draw(dc,deviceLabel(head),Number,11,HudLayer::labelMask,px(pad+4),px(y),
                         px(g.device-8),px(y+band)-px(y),&deviceText_[deviceOf(head)]);
                }
                for(int i=start;i<layout.begin[row+1];++i){
                    auto id=layout.items[i];int j=i-start,x=pad+g.device+j*span/cols;
                    if(j)fill(dc,x,y+5,1,g.rowStep-10,hairline);
                    auto shown=example?demo(id):value(m.samples.data[id],id);
                    cell(dc,FrameCount+id,rowLabel(id),shown,x,y,(j+1)*span/cols-j*span/cols,g.rowStep,g.inset);
                }
                y+=g.rowStep;
            }
        }
        RestoreDC(dc,saved);
        GdiFlush();
        partial_=!example;
        for(auto id:p.frames)partial_=partial_&&surface_.isolated(cells_[id].numberBox,true);
        if(p.hasHardware())for(auto id:p.order){
            sensors_[id]=m.samples.data[id];
            partial_=partial_&&surface_.isolated(cells_[FrameCount+int(id)].numberBox,true);
        }
        surface_.compose(p.style,{0,0,surface_.width(),surface_.height()});
        sample_=example;cached_=p;++revision_;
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
        constexpr double ram[]={17.8,56,14.2,46,42.5,43,45.5,46,4200};
        constexpr double gpu[]={94,62,426.3,14.6,2925,.96,14001,47,68};
        static_assert(_countof(cpu)==CoreFirst&&_countof(ram)==GpuLoad-RamUsed&&_countof(gpu)==SensorCount-GpuLoad);
        double n=id>=GpuLoad?gpu[id-GpuLoad]:id>=RamUsed?ram[id-RamUsed]:
            id>=EffectiveFirst?2310:id>=CoreFirst?5400:cpu[id];
        return value({n,Origin::Windows},id);
    }
};
