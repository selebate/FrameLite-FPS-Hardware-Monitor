#include "view.h"
#include <cstdio>
#include <cstdlib>

using namespace fl;

static void require(bool ok,const char* reason){
    if(!ok){std::fprintf(stderr,"HUD failed: %s\n",reason);std::exit(1);}
}

static void checkSpacing(){
    // Capture the agreed geometry separately from the renderer so a change to
    // both the measuring and drawing paths cannot hide a regression.
    constexpr int sizes[3][8]={
        {4,36,108,94,22,19,5,6},
        {6,40,118,98,24,22,7,8},
        {8,44,132,108,26,25,9,10}
    };
    SensorPrefs p;
    require(p.spacing==1,"default spacing is standard");
    for(int level=0;level<3;++level){
        p.spacing=level;
        const auto& g=p.geometry();
        const auto& s=sizes[level];
        require(g.pad==s[0]&&g.device==s[1]&&g.cell==s[2]&&g.framePitch==s[3]&&
                g.frameStep==s[4]&&g.rowStep==s[5]&&g.gap==s[6]&&g.inset==s[7],"spacing metrics");
        p.enabled=false;p.frames.clear();
        require(p.hudWidth()==0&&p.hudHeight()==0&&p.frameHeight()==0,"empty HUD has no padding");
        for(int i=0;i<FrameCount;++i){
            p.frames.push_back(FrameId(i));
            int cols=i<4?i+1:i>=9?4:3;
            int pitch=s[3]+(i>=NativeFps?24:i>=FrameMs?12:0);
            require(p.hudWidth()==2*s[0]+cols*pitch,"frame-only width including time units");
            require(p.frameHeight()==2*s[0]+((i+cols)/cols)*s[4]&&p.hudHeight()==p.frameHeight(),
                    "only occupied frame rows and padding");
        }
        p.frames={LongestMs};
        require(p.hudWidth()==2*s[0]+s[3]+12,"longest frame alone needs room for milliseconds");
        p.frames={FpsNow,Fps1,Fps01};p.enabled=true;
        p.order={GpuTemp,GpuLoad,GpuWatts,VramUsed,GpuFreq,GpuVolts,CpuTemp,CpuFreq,CpuWatts,CpuLoad,CpuVolts};
        constexpr int widths[]={368,406,456},heights[]={116,138,160};
        require(p.hudWidth()==widths[level]&&p.hudHeight()==heights[level],"two-device layout at each spacing");
    }
}

// Build an independent reference by taking devices in order of first encounter.
// Walk the original selection for each one, preserving even nonsequential cores.
static void checkLayout(const SensorPrefs& p){
    const auto original=p.order;
    DeviceRows rows(p.order,p.columns);
    const int n=int(original.size());
    require(rows.rows>=1&&rows.rows<=n&&rows.rows<=SensorCount,"row count in bounds");
    require(rows.begin[0]==0&&rows.begin[rows.rows]==n&&rows.count()==n,"row bounds cover the selected range");
    auto category=[](SensorId id){return id>=GpuLoad?2:id>=RamUsed?1:0;};
    bool visited[3]{};
    int expectedRows=0,widest=0,next=0,groups=0;
    for(auto first:original){
        int device=category(first);
        if(visited[device])continue;
        visited[device]=true;++groups;
        int count=0,start=next;
        for(auto id:original){
            if(category(id)!=device)continue;
            if(count%p.columns==0){
                require(expectedRows<rows.rows&&rows.begin[expectedRows]==next,"new device or wrapped row starts in its own slot");
                ++expectedRows;
            }
            require(next<n&&rows.items[next]==id,"stable device and intra-device order, no losses or duplicates");
            require(rows.rowOf[next]==expectedRows-1,"row lookup matches grouped item");
            require(rows.find(id)==next,"selection maps to its grouped index");
            ++count;++next;
        }
        for(int i=start;i<next;++i)
            require(rows.groupBegin(i)==start&&rows.groupEnd(i)==next,"device bounds span every wrapped row");
        widest=std::max(widest,count);
    }
    require(next==n&&rows.rows==expectedRows&&rows.groups==groups&&original==p.order,
            "group count is stable and grouping does not rewrite the selection");
    const int columns=std::min(widest,p.columns);
    require(rows.columns==columns,"column count follows the widest device");
    for(int r=0;r<rows.rows;++r){
        int begin=rows.begin[r],end=rows.begin[r+1];
        require(0<=begin&&begin<end&&end<=n&&end-begin<=columns,"valid partial row boundaries");
        for(int i=begin+1;i<end;++i)
            require(category(rows.items[i])==category(rows.items[begin]),"a row never mixes devices");
    }
    const auto& g=p.geometry();
    auto frameOnly=p;frameOnly.enabled=false;
    require(p.hudWidth()==std::max(frameOnly.hudWidth(),2*g.pad+g.device+g.cell*columns),
            "device gutter and populated columns");
    int frames=p.frames.empty()?0:p.frames.size()>4?2:1;
    int gaps=groups-1+(frames>0);
    require(p.hudHeight()==2*g.pad+frames*g.frameStep+g.rowStep*expectedRows+g.gap*gaps,
            "one gap per group boundary including hardware below frame data");
}

static void checkFrameRendering(){
    Model m;
    auto& p=m.prefs;
    p=SensorPrefs::decode("[Frames]\nMetrics=fps,low1,low01\nShowNote=1\n[Capture]\nMode=3\n");
    m.r.game={248,248,164,132,4.03};
    m.r.count=28763;m.r.stale=false;
    m.r.worstMs=1537.25;m.r.average=232.6;
    p.style.transparency=100;p.style.value=RGB(255,0,0);p.style.label=RGB(0,255,0);
    CompactHud brush;
    for(int spacing=0;spacing<3;++spacing)for(int dpi:{74,96,120,144,168,192,355}){
        p.spacing=spacing;
        p.frames={FpsNow,Fps1,Fps01};
        require(brush.render(m,p,dpi,false),"real frame strip");
        const auto& layer=brush.layer();
        std::vector<DWORD> live(layer.pixels(),layer.pixels()+layer.width()*layer.height());
        require(brush.render(m,p,dpi,true),"frame strip sample");
        require(live.size()==size_t(layer.width())*layer.height()&&
                std::equal(live.begin(),live.end(),layer.pixels()),
                "same three readings have identical live and preview pixels");
        p.frames={FpsNow,Fps1,Fps01,FpsAverage,FrameMs,LongestMs};
        require(brush.render(m,p,dpi),"full six-metric strip");
        const auto& g=p.geometry();
        auto px=[&](int v){return MulDiv(v,dpi,96);};
        for(int i=0;i<6;++i){
            int x0=g.pad+(g.framePitch+12)*(i%3),y0=g.pad+g.frameStep*(i/3);
            int left=px(x0),right=px(x0+g.framePitch+12);
            int top=px(y0),bottom=px(y0+g.frameStep);
            require(right<=layer.width()&&bottom<=layer.height(),"two-row frame bounds");
            int labelEnd=-1,digitBegin=right,digitEnd=-1,unitBegin=right;
            for(int x=left;x<right;++x)for(int y=top;y<bottom;++y){
                auto pixel=layer.pixels()[y*layer.width()+x];
                if(pixel&0xff0000u){
                    digitBegin=std::min(digitBegin,x);
                    digitEnd=std::max(digitEnd,x);
                }
                if(pixel&0xff00u){
                    if(digitBegin==right)labelEnd=x;
                    else unitBegin=std::min(unitBegin,x);
                }
            }
            require(labelEnd>=left&&digitEnd>=digitBegin&&digitBegin-labelEnd>=2,
                    "frame label and reading are separated");
            if(i>=4)require(unitBegin<right&&unitBegin-digitEnd>=2,"frame time and millisecond unit are separated");
        }
    }
}

static void checkStableAnchors(bool strip){
    Model m;
    auto& p=m.prefs;
    p.singleRow=strip;
    p.frames={FpsNow,Fps1,Fps01,FpsAverage,FrameMs,LongestMs};
    p.enabled=true;
    p.order={VramFreq,VramTemp,GpuLoad,CpuTemp,CpuFreq,CpuEff,RamHot,Dimm1,RamUsed};
    p.style.transparency=100;p.style.value=RGB(255,0,0);p.style.label=RGB(0,255,0);
    m.r.count=3000;m.r.stale=false;
    CompactHud brush;
    const auto& layer=brush.layer();
    for(int dpi:{74,96,120,144,168,192,355})for(int spacing=0;spacing<3;++spacing){
        p.spacing=spacing;
        m.r.game={3000,8,7,5,1.11};m.r.average=8.1;m.r.worstMs=2.22;
        for(auto id:p.order)m.samples.data[id]={9,Origin::Pawn};
        require(brush.render(m,p,dpi),"render short values");
        std::vector<DWORD> shortValues(layer.pixels(),layer.pixels()+layer.width()*layer.height());
        // Also cover the ellipsis path at the largest uint32_t frame time.
        m.r.game={3000,1980,1150,1010,101.88};m.r.average=1234.5;m.r.worstMs=UINT32_MAX/1000.;
        for(auto id:p.order)m.samples.data[id]={100,Origin::Pawn};
        m.samples.data[VramFreq]={14001,Origin::NVML};
        m.samples.data[CpuFreq]={5325,Origin::WindowsEstimate};
        m.samples.data[CpuEff]={5200,Origin::Pawn};
        require(brush.render(m,p,dpi),"render long values");
        require(shortValues.size()==size_t(layer.width())*layer.height(),"numeric changes keep the same dimensions");
        int changes=0;
        for(size_t i=0;i<shortValues.size();++i){
            auto delta=layer.pixels()[i]^shortValues[i];
            require(!(delta&0xff00u),"frame and hardware captions and units have fixed pixel positions");
            if(delta&0xff0000u)++changes;
        }
        require(changes>100,"the numeric masks actually changed");
    }
}

static void bilingualPreviewCache(){
    Model m;
    auto& p=m.prefs;
    p.enabled=true;
    p.frames={FpsNow,Fps1,Fps01,FpsAverage,FrameMs,LongestMs};
    p.order={CpuFreq,CpuEff,CoreLast,EffectiveLast,RamHot,Dimm1,GpuLoad,VramTemp,VramFreq};
    CompactHud live;
    auto pixels=[&](CompactHud& hud){
        require(hud.render(m,p,144,true),"bilingual sample");
        const auto& layer=hud.layer();
        return std::vector<DWORD>(layer.pixels(),layer.pixels()+layer.width()*layer.height());
    };
    setLanguage(Language::Chinese);
    auto before=pixels(live);
    setLanguage(Language::English);
    require(CompactHud::rowLabel(EffectiveLast)==L"Eff. 16"&&CompactHud::rowLabel(CoreLast)==L"Core 16",
            "English core labels retain the core number");
    CompactHud fresh;
    auto after=pixels(live);
    require(after!=before&&after==pixels(fresh),"each language uses its own cached caption measurements");
    setLanguage(Language::Chinese);
    require(before==pixels(live),"the Chinese preview retains its original layout");
}

static void checkSkins(){
    Model m;
    auto& p=m.prefs;
    p.enabled=true;p.frames={FpsNow,Fps1,Fps01,FrameMs};
    p.order={GpuTemp,GpuLoad,GpuWatts,CpuLoad,CpuFreq,CpuTemp,RamUsed};
    p.style.value=RGB(255,0,0);p.style.label=RGB(0,255,0);
    CompactHud hud;
    for(bool strip:{false,true})for(int dpi:{74,144,192}){
        p.singleRow=strip;
        auto render=[&](Skin skin,int fade){
            p.style.skin=skin;p.style.transparency=fade;
            require(hud.render(m,p,dpi,true),"skin appearance preview");
            const auto& layer=hud.layer();
            int w=layer.width(),h=layer.height();
            require(w==MulDiv(p.hudWidth(),dpi,96)&&h==MulDiv(p.hudHeight(),dpi,96),
                    "skin preserves bounds");
            require(layer.pixels()[0]==0&&layer.pixels()[w-1]==0,"transparent skin corners");
            require((layer.pixels()[w/2]>>24)==DWORD(MulDiv(100-fade,255,100)),
                    "specular highlights respect background transparency");
            return std::vector<DWORD>(layer.pixels(),layer.pixels()+w*h);
        };
        auto plain=render(Skin::Classic,36);
        std::vector<DWORD> prev;
        for(auto skin:{Skin::Glass,Skin::Midnight,Skin::Terracotta}){
            auto sample=render(skin,36);
            require(sample!=prev&&sample!=plain&&sample==render(skin,36),"cached strip updates on material change");
            for(size_t i=0;i<sample.size();++i){
                auto pixel=sample[i],a=pixel>>24;
                require((pixel&255)<=a&&((pixel>>8)&255)<=a&&((pixel>>16)&255)<=a,"skin premultiplied alpha");
                for(auto text:{0xffff0000u,0xff00ff00u})require((plain[i]==text)==(pixel==text),"skin retains glyph positions");
            }
            auto background=p.style.background;
            p.style.background=RGB(198,169,102);
            require(render(skin,36)!=sample,"skin reacts to custom background colors");
            p.style.background=background;
            require(render(skin,0)!=sample&&render(skin,100)==render(Skin::Classic,100),"fully transparent skin hides rims");
            require(render(Skin::Classic,36)==plain,"restoring classic restores original pixels");
            prev=std::move(sample);
        }
    }
}

static void checkShadowSpans(){
    HudLayer layer;
    HudStyle style;style.transparency=100;style.label=RGB(0,255,0);
    // Exercise a full blank span, isolated mask pixels, their shadow-only
    // scanline, and a trailing pixel outside the four-pixel copy path.
    for(int dpi:{96,144,288}){
        const int shift=MulDiv(1,dpi,96);
        auto dc=layer.begin(19,9,style,dpi);
        require(dc!=nullptr,"shadow test DIB");
        SetDCBrushColor(dc,HudLayer::labelMask);
        for(int x:{1,8,18}){
            RECT r{x,0,x+1,1};
            FillRect(dc,&r,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        }
        layer.finish(style);
        for(int y=0;y<9;++y)for(int x=0;x<19;++x){
            bool marked=x==1||x==8||x==18;
            DWORD expected=!marked?0:y==0?0xff00ff00u:y==shift?0x88000000u:0;
            require(layer.pixels()[19*y+x]==expected,"blank spans preserve every shadow and the row tail");
        }
    }
}

static void checkGroupedRendering(){
    Model m;
    auto& p=m.prefs;
    p.enabled=true;p.frames.clear();
    p.order={EffectiveLast,VramTemp,RamHot,CpuFreq,VramFreq,RamFree,CoreLast,GpuVolts,RamUsed,
             CpuEff,VramUsed,Dimm4,CpuPeak};
    for(auto id:p.order)m.samples.data[id]={5325,Origin::Pawn};
    m.samples.data[CpuFreq].source=Origin::WindowsEstimate;
    m.samples.data[VramFreq]={14001,Origin::NVML};
    m.samples.data[VramTemp]={68.5,Origin::NvApi};
    m.samples.data[GpuVolts]={0.960,Origin::NvApi};
    m.samples.data[VramUsed]={14.6,Origin::NVML};
    m.samples.data[RamFree]={118.2,Origin::Windows};
    m.samples.data[RamUsed]={137.8,Origin::Windows};
    m.samples.data[RamHot]={103.8,Origin::Pawn};
    m.samples.data[Dimm4]={13.5,Origin::Pawn};
    // Isolate digit coverage from labels, separators and shadows. Suppressing
    // just one reading must clear only its grouped slot, never its neighbour.
    p.style.transparency=100;p.style.value=RGB(255,0,0);p.style.label=RGB(0,255,0);
    CompactHud brush;
    for(int spacing=0;spacing<3;++spacing)for(int cols:{2,3,4}){
        p.spacing=spacing;p.columns=cols;
        const auto& g=p.geometry();
        checkLayout(p);
        DeviceRows rows(p.order,cols);
        for(int dpi:{74,96,120,144,168,192,355}){
            auto px=[&](int logical){return MulDiv(logical,dpi,96);};
            for(int missing=-1;missing<int(p.order.size());++missing){
                auto saved=m.samples;
                if(missing>=0)m.samples.data[rows.items[missing]]={};
                require(brush.render(m,p,dpi),"long labels and interleaved selection render");
                m.samples=saved;
                const auto& dib=brush.layer();
                require(dib.width()==px(p.hudWidth())&&dib.height()==px(p.hudHeight()),"rendered dimensions match bounds");
                int y0=g.pad;
                for(int r=0;r<rows.rows;++r){
                    if(r&&rows.groupBegin(rows.begin[r])==rows.begin[r])y0+=g.gap;
                    int top=px(y0),bottom=px(y0+g.rowStep);
                    y0+=g.rowStep;
                    for(int col=0;col<rows.columns;++col){
                        int left=px(g.pad+g.device+g.cell*col),right=px(g.pad+g.device+g.cell*(col+1));
                        require(left>=0&&right<=dib.width()&&top>=0&&bottom<=dib.height(),"cell within surface");
                        bool label=false,digits=false;
                        int leftDigit=right,rightDigit=left;
                        for(int y=top;y<bottom;++y)for(int x=left;x<right;++x){
                            DWORD pixel=dib.pixels()[y*dib.width()+x];
                            if(pixel&0xffff00u)
                                require(x>=left+px(g.inset)-1&&x<right-px(g.inset)+1,
                                        "labels, values and units stay outside column gutters");
                            if(x<left+(right-left)/2&&(pixel&0xff00u))label=true;
                            if(pixel&0xff0000u){
                                digits=true;
                                leftDigit=std::min(leftDigit,x);rightDigit=std::max(rightDigit,x);
                            }
                        }
                        int i=rows.begin[r]+col;
                        bool occupied=i<rows.begin[r+1];
                        require(!occupied||label,"each occupied slot retains its label");
                        require(digits==(occupied&&i!=missing),"digits stay inside their grouped slot, including partial rows");
                        if(digits){
                            int labelEnd=left-1,unitStart=right;
                            for(int y=top;y<bottom;++y)for(int x=left;x<right;++x){
                                if(!(dib.pixels()[y*dib.width()+x]&0xff00u))continue;
                                if(x<leftDigit)labelEnd=std::max(labelEnd,x);
                                if(x>rightDigit)unitStart=std::min(unitStart,x);
                            }
                            require(labelEnd>=left&&unitStart<right,"labels and units present beside long numbers");
                            require(leftDigit-labelEnd>=2&&unitStart-rightDigit>=2,"legible label and unit spacing");
                        }
                    }
                }
                require(y0+g.pad==p.hudHeight(),"every device row and gap accounted for");
            }
        }
    }
}

// Measure the actual colored text pixels. The alpha-only shadows, separators
// and transparent background do not contribute to the bounds of a run.
static void checkOpticalCenters(){
    Model m;
    auto& p=m.prefs;
    p.enabled=true;p.columns=3;
    p.frames={FpsNow,Fps1,Fps01,FrameMs};
    p.order={GpuTemp,GpuLoad,GpuWatts,VramUsed,GpuFreq,GpuVolts,VramTemp,
             CpuVolts,CpuTemp,CpuFreq,CpuWatts,CpuLoad,RamUsed};
    p.style.transparency=100;p.style.value=RGB(255,0,0);p.style.label=RGB(0,255,0);
    CompactHud hud;
    for(int dpi:{74,96,120,144,155,168,192,355})for(int spacing=0;spacing<3;++spacing){
        p.spacing=spacing;
        const auto& g=p.geometry();
        auto px=[&](int v){return MulDiv(v,dpi,96);};
        auto& layer=hud.layer();
        auto check=[&](int x,int y,int w,int h,bool badge,bool unit){
            int top=px(y),bottom=px(y+h);
            int first[]={bottom,bottom,bottom},last[]={-1,-1,-1};
            for(int j=px(x);j<px(x+w);++j)for(int k=top;k<bottom;++k){
                auto pixel=layer.pixels()[k*layer.width()+j];
                int part=(pixel&0xff0000u)>0x100000?1:(pixel&0xff00u)>0x1000?(last[1]<0?0:2):-1;
                if(part<0)continue;
                first[part]=std::min(first[part],k);last[part]=std::max(last[part],k);
            }
            for(int i=0;i<(badge?1:unit?3:2);++i){
                require(last[i]>=first[i],"expected a visible caption, number, unit or device badge");
                // Allow half a pixel for placement and another for hinting.
                require(std::abs(first[i]+last[i]+1-top-bottom)<=2,"visible glyphs centered in row");
            }
        };
        p.singleRow=true;
        require(hud.render(m,p,dpi,true),"centered single row");
        p.stripLayout([&](int slot,int x,int w,bool device){
            if(device)check(x-g.device,g.pad,g.device,g.frameStep,true,false);
            check(x,g.pad,w,g.frameStep,false,milliseconds(slot));
        });
        p.singleRow=false;
        require(hud.render(m,p,dpi,true),"centered group rows");
        const DeviceRows rows(p.order,p.columns);
        int y=g.pad+g.frameStep;
        for(int r=0;r<rows.rows;++r){
            int start=rows.begin[r];
            if(rows.groupBegin(start)==start){
                y+=g.gap;
                int count=rows.rowOf[rows.groupEnd(start)-1]-r+1;
                check(g.pad,y,g.device,count*g.rowStep,true,false);
            }
            int span=p.hudWidth()-2*g.pad-g.device;
            for(int i=start;i<rows.begin[r+1];++i){
                int col=i-start;
                check(g.pad+g.device+span*col/rows.columns,y,
                      span*(col+1)/rows.columns-span*col/rows.columns,g.rowStep,false,true);
            }
            y+=g.rowStep;
        }
    }
}

static void checkStripGaps(){
    Model m;
    auto& p=m.prefs;
    p.enabled=p.singleRow=true;p.spacing=0;p.style.size=14;
    p.frames={FpsNow,Fps1,Fps01,FrameMs};
    p.order={GpuTemp,GpuLoad,GpuWatts,VramUsed,GpuFreq,GpuVolts,CpuTemp,CpuFreq,CpuWatts,CpuLoad,CpuVolts};
    p.style.transparency=100;p.style.value=RGB(255,0,0);p.style.label=RGB(0,255,0);
    const int dpi=p.style.fontDpi(144);
    CompactHud hud;
    require(hud.render(m,p,dpi,true),"15-metric horizontal preview");
    const auto& layer=hud.layer();
    require(layer.width()<2220&&layer.height()==48,"compact strip keeps the same height with less empty space");
    p.stripLayout([&](int slot,int x,int width,bool){
        int start=MulDiv(x,dpi,96),end=MulDiv(x+width,dpi,96);
        int caption=-1,first=end,last=-1,unit=end;
        for(int j=start;j<end;++j)for(int y=0;y<layer.height();++y){
            auto pixel=layer.pixels()[y*layer.width()+j];
            if(pixel&0xff0000u){first=std::min(first,j);last=j;}
            if(pixel&0xff00u){
                if(first==end)caption=j;
                else unit=std::min(unit,j);
            }
        }
        require(caption>=start&&last>=first&&first-caption>=3&&first-caption<=28,
                "strip captions and numbers stay close without touching");
        if(milliseconds(slot))require(unit<end&&unit-last>=3,"compact strip unit gap");
    });
}

// Locate values by changing only one metric at a time. This verifies their
// actual left-to-right order without assuming a specific font or cell width.
static void singleRowRendering(){
    Model m;
    auto& p=m.prefs;
    p.style.transparency=100;p.style.value=RGB(255,0,0);p.style.label=RGB(0,255,0);
    const std::vector<FrameId> frames={Fps01,FrameMs,FpsAverage,FpsNow,LongestMs,Fps1,
        NativeFps,DisplayFps,NativeMs,DisplayMs,ReflexGame,ReflexPc};
    m.r.details={14.23,7.14,18.47,32.55};
    p.order={VramFreq,CpuFreq,RamUsed,VramTemp,Dimm4,EffectiveLast};
    const SensorId grouped[]={VramFreq,VramTemp,CpuFreq,EffectiveLast,RamUsed,Dimm4};
    m.r.game={248,248,164,132,4.03};m.r.average=239.2;m.r.worstMs=28.42;
    m.r.count=3010;m.r.stale=false;
    m.samples.data[VramFreq]={14001,Origin::NVML};
    m.samples.data[VramTemp]={63.1,Origin::NvApi};
    m.samples.data[CpuFreq]={5310,Origin::WindowsEstimate};
    m.samples.data[EffectiveLast]={3540,Origin::Pawn};
    m.samples.data[RamUsed]={15.3,Origin::Windows};
    m.samples.data[Dimm4]={38.7,Origin::Pawn};
    CompactHud hud;
    const auto& layer=hud.layer();
    for(int spacing=0;spacing<3;++spacing)for(int dpi:{74,96,120,144,168,192,355}){
        p.spacing=spacing;
        auto paint=[&]{
            require(hud.render(m,p,dpi),"single row and grouped layouts both render");
            require(layer.width()==MulDiv(p.hudWidth(),dpi,96)&&layer.height()==MulDiv(p.hudHeight(),dpi,96),
                    "measured dimensions match the rendered strip");
        };
        auto pixels=[&]{
            paint();
            return std::vector<DWORD>(layer.pixels(),layer.pixels()+layer.width()*layer.height());
        };
        p.singleRow=false;p.enabled=true;p.columns=3;p.frames=frames;
        const auto before=pixels();
        p.singleRow=true;
        int widths[4]{};
        for(int mode=1;mode<=3;++mode){
            p.frames=frames;
            if(!(mode&1))p.frames.clear();
            p.enabled=(mode&2)!=0;
            p.columns=3;
            const auto base=pixels();
            int w=layer.width(),h=layer.height();
            widths[mode]=w;
            const auto& g=p.geometry();
            require(p.hudHeight()==2*g.pad+g.frameStep,"one line even with twelve FPS metrics and multiple devices");
            // A fully transparent plate leaves just glyphs, no chip fill or rules.
            int edge=g.pad,groups=0;
            p.stripLayout([&](int slot,int x,int width,bool device){
                if(device){
                    int left=MulDiv(edge,dpi,96),right=MulDiv(x,dpi,96);
                    int ink=0;
                    require(left>=0&&right<=w&&groups<3,"device caption bounds");
                    for(int y=0;y<h;++y)for(int j=left;j<right;++j)
                        if(base[y*w+j]&0xff00u)++ink;
                    require(ink>0&&slot==FrameCount+int(grouped[2*groups]),"one inline caption starts each device");
                    ++groups;
                }
                edge=x+width;
            });
            require(groups==(p.enabled?3:0)&&edge+g.pad==p.hudWidth(),"no extra group or trailing empty cell");
            for(int cols:{2,4}){
                p.columns=cols;
                require(pixels()==base,"hardware column setting cannot change a horizontal strip");
            }
            p.columns=3;
            int last=-1;
            auto nextValue=[&](bool missing,int metric=-1){
                paint();
                require(w==layer.width()&&h==layer.height(),"missing readings do not shift the configured strip");
                int left=w,right=-1,top=h,bottom=-1;
                // Each pair of FPS and ms values shares one clock. A change
                // updates both, so inspect the selected cell independently.
                int from=0,to=w;
                if(metric>=NativeFps){
                    p.stripLayout([&](int slot,int x,int width,bool){
                        if(slot==metric){from=MulDiv(x,dpi,96);to=MulDiv(x+width,dpi,96);}
                    });
                }
                for(int y=0;y<h;++y)for(int x=from;x<to;++x){
                    int i=y*w+x;
                    if(!((base[i]^layer.pixels()[i])&0xff0000u))continue;
                    if(missing)require(!(layer.pixels()[i]&0xff0000u),"an unavailable sensor cannot show a replacement number");
                    left=std::min(left,x);right=std::max(right,x);
                    top=std::min(top,y);bottom=std::max(bottom,y);
                }
                require(left>last&&right>=left,"each numeric reading appears once in the selected order");
                require(top<=h/2&&bottom>=h/2,"all readings share the same vertical center line");
                last=right;
            };
            for(auto id:p.frames){
                const auto saved=m.r;
                switch(id){
                    case FpsNow:m.r.game.fps=97;break;
                    case Fps1:m.r.game.one=78;break;
                    case Fps01:m.r.game.tenth=42;break;
                    case FpsAverage:m.r.average=104.8;break;
                    case FrameMs:m.r.game.meanMs=9.72;break;
                    case LongestMs:m.r.worstMs=67.95;break;
                    case NativeFps:case NativeMs:m.r.details.nativeMs=21.28;break;
                    case DisplayFps:case DisplayMs:m.r.details.displayMs=11.62;break;
                    case ReflexGame:m.r.details.gameMs=27.4;break;
                    case ReflexPc:m.r.details.pcMs=47.28;break;
                    default:require(false,"unexpected frame id");
                }
                nextValue(false,id);m.r=saved;
            }
            if(p.enabled)for(auto id:grouped){
                auto saved=m.samples.data[id];
                m.samples.data[id]={};nextValue(true);
                m.samples.data[id]=saved;
            }
            require(pixels()==base,"all restored readings reproduce the original single row");
        }
        require(widths[3]>std::max(widths[1],widths[2]),"combined row extends past each independent section");
        p.singleRow=false;
        require(pixels()==before,"switching back restores the original grouped HUD pixel for pixel");
    }
    p.singleRow=true;p.enabled=false;p.frames.clear();
    require(!hud.render(m,p,96)&&!p.hudWidth()&&!p.hudHeight(),"empty single-row layout stays hidden");
    p.enabled=true;p.frames=frames;p.order.clear();p.style.size=24;
    for(int i=0;i<SensorCount;++i)p.order.push_back(SensorId(i));
    for(int width:{1280,3840,15360}){
        auto dpi=p.fitDpi(192,width,1080);
        require(hud.render(m,p,dpi,true)&&layer.width()<=width&&layer.height()==MulDiv(p.hudHeight(),dpi,96),
                "full 72-metric sample renders after fitting to the viewport");
    }
}

// Off-screen DIB only. No real window, game, driver, config file or elevation.
static void incremental(){
    auto previous=uiLanguage;
    for(auto lang:{Language::Chinese,Language::English})for(int dpi:{61,96,127,144,166,192,222})
    for(bool row:{false,true})for(int level=0;level<3;++level){
        setLanguage(lang);
        Model m;
        auto& p=m.prefs;
        p.enabled=true;p.singleRow=row;p.spacing=level;p.columns=2+level;
        p.style.skin=Skin((dpi+level+int(row))%4);
        p.style.transparency=level==0?0:level==1?51:100;
        p.order={GpuLoad,GpuVolts,GpuTemp,GpuFreq,CpuLoad,CpuTemp,CpuVolts,CpuFreq,RamUsed,RamLoad};
        p.frames={FpsNow,Fps1,Fps01,NativeMs,DisplayFps,ReflexGame};
        m.pid=56;m.r.count=1;m.r.stale=false;
        m.r.game={100,118,92,56,8.5};m.r.details={15.43,7.72,11.38,27};
        for(auto id:p.order)m.samples.data[id]={49.1,Origin::Windows};
        CompactHud cache;
        auto compare=[&]{
            CompactHud fresh;
            require(cache.render(m,p,dpi)&&fresh.render(m,p,dpi),"draw cache and independent reference");
            const auto& a=cache.layer();const auto& b=fresh.layer();
            require(a.width()==b.width()&&a.height()==b.height(),"cached surface dimensions");
            if(!std::equal(a.pixels(),a.pixels()+a.width()*a.height(),b.pixels())){
                std::fprintf(stderr,"DPI=%d row=%d spacing=%d lang=%d\n",dpi,int(row),level,int(lang));
                require(false,"partial paint is pixel-identical to a new surface");
            }
            auto rev=cache.revision();
            require(cache.render(m,p,dpi)&&cache.revision()==rev,"duplicate snapshot needs no rasterization");
        };
        compare();
        m.r.game.fps=9;m.r.details.nativeMs=123.06;
        m.samples.data[CpuFreq]={5430,Origin::WindowsEstimate};compare();
        m.r.game.fps=1188;m.r.details.nativeMs=.99;
        for(auto id:p.order)m.samples.data[id]={.987,Origin::NVML};
        compare();
        m.samples.data[CpuTemp]={};m.r.details.gameMs=0;compare();
        m.r.stale=true;m.samples.data[GpuTemp]={};compare();
        m.r.stale=false;m.r.details.gameMs=9.99;m.samples.data[CpuTemp]={22.4,Origin::Pawn};compare();
        std::swap(p.order[0],p.order[2]);std::swap(p.frames[1],p.frames[4]);compare();
        p.style.value=RGB(23,64,81);p.style.label=RGB(144,21,55);compare();
        cache.releaseSurface();compare();
    }
    setLanguage(previous);
    std::puts("HUD: repeated snapshots skipped and changed cells matched fresh pixels across 84 layouts.");
}

int main(){
    incremental();
    checkSpacing();
    Model m;
    auto& p=m.prefs;
    p.frames={FpsNow,Fps1,Fps01};
    p.order={GpuLoad,GpuTemp,GpuWatts,VramUsed,CpuLoad,RamUsed,CpuFreq,GpuFreq,FanSpeed,CpuWatts};
    p.enabled=true;
    p.columns=3;
    checkLayout(p);
    require(p.hudWidth()==406&&p.hudHeight()==145,"three metrics, ten sensors across three devices");
    p.spacing=0;
    require(p.hudWidth()*p.hudHeight()*100<=572*184*45,"compact layout stays below 45 percent of legacy area");
    p.spacing=1;
    p.enabled=false;
    require(p.hudWidth()==306&&p.hudHeight()==36,"one-line frame strip");
    p.frames.clear();
    require(!p.hasOverlay()&&!p.hudWidth()&&!p.hudHeight(),"nothing visible");
    p.enabled=true;
    p.order.clear();
    DeviceRows empty(p.order,p.columns);
    require(!empty.rows&&!empty.columns&&!empty.count()&&empty.find(CpuLoad)==-1,"empty hardware row map");
    p.order={RamUsed,GpuTemp,CpuLoad};
    checkLayout(p);
    require(p.hudWidth()==170&&p.hudHeight()==92,"one reading per device takes three single-column rows");
    p.frames={FpsNow,Fps1,Fps01};
    checkLayout(p);
    require(p.hudWidth()==306&&p.hudHeight()==123,"frame strip wider than single-column hardware");
    p.frames.clear();
    for(int spacing=0;spacing<3;++spacing)for(int cols=2;cols<=4;++cols){
        p.spacing=spacing;p.columns=cols;
        for(int start:{int(GpuLoad),int(RamUsed),int(CpuLoad)}){
            p.order.clear();
            for(int i=0;i<SensorCount;++i){
                // Stride 17 is coprime to the 60 published sensor IDs.
                p.order.push_back(SensorId((start+17*i)%SensorCount));
                checkLayout(p);
            }
            require(p.mask()==allSensors,"interleaved test covers every sensor");
        }
    }
    bilingualPreviewCache();
    for(auto language:{Language::English,Language::Chinese}){
        setLanguage(language);
        checkFrameRendering();
        checkStableAnchors(false);
        checkStableAnchors(true);
        checkGroupedRendering();
        checkStripGaps();
        checkOpticalCenters();
        singleRowRendering();
    checkSkins();
    }
    checkShadowSpans();
    p.spacing=1;
    p.frames={Fps1,FpsNow,Fps01,FpsAverage,FrameMs,LongestMs};
    require(p.frameCols()==3&&p.frameHeight()==60,"all frame metrics use two lines");
    m.r.game={248,248,164,132,4.03};
    m.r.count=28763;
    m.r.worstMs=24.8;
    m.r.average=239.7;
    m.r.stale=false;
    for(auto& sensor:m.samples.data)sensor={5325,Origin::Pawn};
    m.samples.data[CpuFreq].source=Origin::WindowsEstimate;
    m.samples.data[VramTemp]={68.5,Origin::NvApi};
    m.samples.data[Dimm4]={};
    require(CompactHud::value(m.samples.data[CpuFreq],CpuFreq)==L"≈5325MHz","estimated frequency");
    require(CompactHud::value(m.samples.data[VramTemp],VramTemp)==L"68.5°C","compact units");
    require(CompactHud::value(m.samples.data[Dimm4],Dimm4)==L"—","missing values stay unavailable");
    {
        Model sample;
        sample.prefs.frames={FpsNow,Fps1,Fps01};
        sample.prefs.enabled=true;sample.prefs.order={CpuFreq,CoreFirst,CoreLast};
        sample.r.count=248;sample.r.game={248,248,248,248,4.03};
        for(auto id:sample.prefs.order)sample.samples.data[id]={248,Origin::Pawn};
        auto& theme=sample.prefs.style;
        theme.value=RGB(249,218,115);theme.label=RGB(132,196,241);
        CompactHud brush;
        for(int fade:{0,26,50,100}){
            theme.transparency=fade;
            require(brush.render(sample,sample.prefs,144),"per-pixel HUD");
            auto& dib=brush.layer();
            auto bits=dib.pixels();
            auto w=dib.width(),h=dib.height();
            require((bits[0]>>24)==0,"rounded corner");
            require((bits[w+35]>>24)==DWORD(MulDiv(100-fade,255,100)),"plate alpha independent of text");
            int numbers=0,labels=0,blank=0;
            int top[2]={h,h},bottom[2]={0,0};
            for(int y=0;y<h;++y)for(int x=0;x<w;++x){
                DWORD pixel=bits[y*w+x],a=pixel>>24;
                require((pixel&255)<=a&&((pixel>>8)&255)<=a&&((pixel>>16)&255)<=a,"premultiplied alpha");
                if(!pixel)++blank;
                if(pixel==0xfff9da73u){
                    ++numbers;
                    int row=y<MulDiv(sample.prefs.frameHeight(),144,96)?0:1;
                    top[row]=std::min(top[row],y);bottom[row]=std::max(bottom[row],y);
                }
                if(pixel==0xff84c4f1u)++labels;
            }
            require(numbers>30&&labels>30,"value and label colors stay opaque");
            require(bottom[0]-top[0]>5&&bottom[0]-top[0]==bottom[1]-top[1],"FPS and sensor numerals have matching glyph heights");
            if(fade==100)require(blank>w*h/2,"fully transparent background");
        }
        theme.value=RGB(0,0,0);theme.label=RGB(255,255,255);
        require(brush.render(sample,sample.prefs,144),"black foreground");
        auto& layer=brush.layer();
        auto begin=layer.pixels(),end=begin+layer.width()*layer.height();
        require(std::count(begin,end,0xff000000u)>30&&std::count(begin,end,0xffffffffu)>30,"black is not a transparency key");
        for(int sz:{10,13,18,24}){
            theme.size=sz;
            for(int dpi:{96,120,144,168,192}){
                auto d=theme.fontDpi(dpi);
                require(brush.render(sample,sample.prefs,d)&&layer.width()==MulDiv(406,d,96),"styled DPI layout");
            }
        }
    }
    HDC dc=CreateCompatibleDC(nullptr);
    require(dc!=nullptr,"create DC");
    BITMAPINFO info{};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=1280;
    info.bmiHeader.biHeight=-1800;
    info.bmiHeader.biPlanes=1;
    info.bmiHeader.biBitCount=32;
    void* bits=nullptr;
    auto bmp=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    require(bmp&&bits,"create DIB");
    auto original=SelectObject(dc,bmp);
    const auto font=GetCurrentObject(dc,OBJ_FONT);
    const auto initial=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
    {
        CompactHud hud;
        for(int spacing=0;spacing<3;++spacing)for(int dpi:{96,120,144,168,192}){
            p.spacing=spacing;
            const auto& g=p.geometry();
            for(int cols=2;cols<=4;++cols){
                p.columns=cols;
                const int w=MulDiv(p.hudWidth(),dpi,96),h=MulDiv(p.hudHeight(),dpi,96);
                require(w<info.bmiHeader.biWidth&&h<-info.bmiHeader.biHeight,"test surface bounds");
                PatBlt(dc,0,0,w+1,h+1,WHITENESS);
                hud.paint(dc,m,dpi);
                auto bg=GetPixel(dc,0,0);
                require(bg!=CLR_INVALID&&bg!=RGB(255,255,255)&&GetPixel(dc,w-1,h-1)==bg,"whole surface painted");
                require(GetPixel(dc,w,h-1)==RGB(255,255,255)&&GetPixel(dc,w-1,h)==RGB(255,255,255),"no overflow");
                int top=MulDiv(g.pad+2*g.frameStep+g.gap,dpi,96);
                const auto sensorEdge=GetPixel(dc,w-1,top);
                PatBlt(dc,0,0,w,h,WHITENESS);
                IntersectClipRect(dc,0,top,w,h);
                hud.paint(dc,m,dpi);
                SelectClipRgn(dc,nullptr);
                require(GetPixel(dc,w-1,top-1)==RGB(255,255,255)&&GetPixel(dc,w-1,top)==sensorEdge&&sensorEdge!=RGB(255,255,255),"sensor repaint respects clip");
                require(GetCurrentObject(dc,OBJ_FONT)==font,"font selection restored");
            }
        }
        DWORD warm=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
        for(int i=0;i<50;++i)hud.paint(dc,m,192);
        require(GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS)==warm,"steady-state GDI object reuse");
    }
    require(GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS)==initial,"GDI fonts released");
    SelectObject(dc,original);
    DeleteObject(bmp);
    DeleteDC(dc);
    std::puts("HUD: Chinese/English glyph cache, grouped and single-row pixel order, 3 spacing levels, fixed captions and units, stable device rows, 1-60 sensors, 2-4 columns, isolated missing values, optical centers at 8 DPI levels, alpha, sparse shadows, glyph heights, clipped repaints and GDI reuse passed.");
}
