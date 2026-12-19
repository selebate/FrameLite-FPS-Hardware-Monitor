// The editor and appearance pages crop different portions of the same scene.
// Keep one bitmap while the editor is open. Polling and hovering just blit it.
struct LandscapeCache {
    HDC dc=nullptr;
    HBITMAP bitmap=nullptr;
    HGDIOBJ old=nullptr;
    LandscapeCache()=default;
    LandscapeCache(const LandscapeCache&)=delete;
    LandscapeCache& operator=(const LandscapeCache&)=delete;
    ~LandscapeCache(){clear();}
    void clear(){
        if(!dc)return;
        if(old&&old!=HGDI_ERROR)SelectObject(dc,old);
        if(bitmap)DeleteObject(bitmap);
        DeleteDC(dc);
        dc=nullptr;bitmap=nullptr;old=nullptr;
    }
    bool create(HDC target,int w,int h){
        dc=CreateCompatibleDC(target);
        if(!dc)return false;
        bitmap=CreateCompatibleBitmap(target,w,h);
        if(bitmap)old=SelectObject(dc,bitmap);
        if(!old||old==HGDI_ERROR){clear();return false;}
        return true;
    }
} landscape_;
void drawLandscape(){
    const auto b=previewBox;
    for(int i=0;i<b.h+5;++i){
        int t=std::min(167,i);
        rect(b.x,b.y+i,b.w,1,RGB(38+197*t/167,70+119*t/167,103+53*t/167));
    }
    for(int i=0;i<36;++i){
        int x=b.x+9+(i*97)%490,y=b.y+10+(i*79)%71;
        rect(x,y,1,1,RGB(154,183,203));
    }
    roundBox(386,214,56,56,28,RGB(255,231,181));
    auto land=[&](COLORREF c,std::initializer_list<POINT> coords){
        POINT points[32];int n=0;
        for(auto p:coords)points[n++]={s(p.x),s(p.y)};
        SelectObject(dc_,GetStockObject(DC_BRUSH));SetDCBrushColor(dc_,c);
        SelectObject(dc_,GetStockObject(NULL_PEN));Polygon(dc_,points,n);
    };
    land(RGB(241,203,170),{{352,229},{394,225},{416,226},{432,229}});
    land(RGB(241,206,176),{{422,252},{471,247},{488,249},{512,252}});
    land(RGB(154,142,147),{{340,270},{391,256},{423,273},{457,244},{479,260},{512,238},{535,255},{694,331},{340,378}});
    land(RGB(94,114,135),{{346,237},{379,270},{394,265},{427,287},{517,218},{593,294},{712,243},{885,275},{885,418},{345,418}});
    land(RGB(132,140,151),{{517,218},{486,279},{473,270},{431,288}});
    land(RGB(53,91,110),{{342,256},{386,283},{425,318},{515,269},{600,308},{670,296},{730,314},{849,237},{878,253},{878,419},{342,419}});
    land(RGB(31,68,80),{{348,290},{393,310},{472,348},{510,340},{601,388},{767,342},{882,278},{882,410},{348,410}});
    land(RGB(131,154,161),{{480,356},{725,356},{798,332},{889,369},{880,412},{476,412}});
    for(int j=0;j<12;++j)rect(519+(j*29)%110,359+3*j,16+j*2,1,RGB(158,175,177));
    land(RGB(13,43,55),{{330,333},{420,348},{599,405},{695,414},{886,316},{886,423},{330,423}});
    for(int j=0;j<74;++j){
        int x=352+7*j,y=x<630?330+(x-352)/3:429-(x-630)*2/5;
        int h=12+(j*37+j*j*13)%29;
        land(RGB(13,43,55),{{x,y-h},{x-6,y-5},{x-3,y-8},{x-10,y+10},{x+10,y+10},{x+4,y-7},{x+6,y-5}});
    }
}
void scenery(bool stylePage=false){
    const auto base=bounds(previewBox),style=bounds(HudControls::scene);
    const auto& area=stylePage?style:base;
    if(!landscape_.dc&&landscape_.create(dc_,base.right-base.left,style.bottom-style.top)){
        if(SetViewportOrgEx(landscape_.dc,-base.left,-base.top,nullptr)){
            std::swap(dc_,landscape_.dc);
            drawLandscape();
            std::swap(dc_,landscape_.dc);
            if(!SetViewportOrgEx(landscape_.dc,0,0,nullptr))landscape_.clear();
        }else landscape_.clear();
    }
    if(landscape_.dc&&BitBlt(dc_,area.left,area.top,area.right-area.left,area.bottom-area.top,
                              landscape_.dc,0,0,SRCCOPY))return;
    // GDI resource exhaustion must not leave the preview unpainted.
    int save=SaveDC(dc_);
    if(!save)return;
    IntersectClipRect(dc_,area.left,area.top,area.right,area.bottom);
    if(stylePage)OffsetViewportOrgEx(dc_,style.left-base.left,style.top-base.top,nullptr);
    drawLandscape();
    RestoreDC(dc_,save);
}
#include "draw_style.inl"
void drawStrip(const Model& m){
    const auto& e=m.editor;
    const auto& strip=e.strip;
    if(visible({352,212,524,114})){
        auto page=e.stripPage();
        if(hud_.render(m,page,page.style.fontDpi(dpi_))){
            const auto& layer=hud_.layer();
            layer.blit(dc_,s(614)-layer.width()/2,s(268)-layer.height()/2);
            for(int n=strip.start;n<strip.end;++n){
                int id=e.stripSlot(n),key=e.keyAt(id);
                bool linked=e.keyAt(e.hover)==key||e.keyAt(e.focus)==key;
                if(!linked&&id!=e.slot())continue;
                auto b=e.box(id);
                auto c=linked?mint:onDark;
                roundBox(b.x+3,b.y+b.h-3,b.w-6,3,1,dark);
                roundBox(b.x+3,b.y+b.h-4,b.w-6,3,1,c);
            }
        }
    }
    if(strip.overflow()){
        // The progress marker always represents whole, draggable fields.
        int left=368+492*strip.start/strip.count,right=368+492*strip.end/strip.count;
        roundBox(368,386,492,4,2,dark);
        roundBox(left,386,right-left,4,2,mint);
        text(fmt(L"%d – %d  /  %d",strip.start+1,strip.end,strip.count),368,350,146,32,13,onDark,2);
        text(tr(L"滚轮横移  ·  拖动排序",L"Scroll to pan  ·  Drag to reorder"),520,350,340,32,12,onDark,1,DT_RIGHT);
    }
}
void drawEditor(const Model& m){
    using E=SensorEditor;
    const auto& e=m.editor;const auto& d=e.draft;
    auto hot=[&](int id){return e.hover==id||e.focus==id;};
    auto button=[&](int id,const wchar_t* name,bool primary=false,COLORREF c=CLR_INVALID){
        control(e.box(id),name,hot(id),e.enabled(id),primary,c);
    };
    auto frameValue=[&](FrameId id){
        auto t=metric(m.r,id,m.pid!=0);
        if(t!=L"—"&&milliseconds(id))t+=L" ms";
        return t;
    };
    editorTitle(m);
    at(m.page.topOffset(),[&]{
        button(E::Defaults,tr(L"恢复默认布局",L"Reset layout"));
        text(tr(L"硬件监控",L"Hardware"),752,78,80,34,13,hot(E::Hardware)?accent:ink);
        toggle(832,86,d.enabled);
    });
    if(m.paneVisible(false))at(m.page.editorOffset(false,false),[&]{
        if(visible(catalogue)){
            sheet(catalogue);
            roundBox(36,146,203,33,6,bg,line);
            text(L"\uE721",43,147,21,31,14,muted,3,DT_CENTER);
            if(!e.query.empty()){
                if(m.skin.open)text(e.query,68,153,137,21,13,ink);
                if(hot(E::ClearSearch))roundBox(208,148,28,29,6,panel);
                text(L"\uE711",208,148,28,29,12,hot(E::ClearSearch)?ink:muted,3,DT_CENTER);
            }else text(searchCue(),68,153,137,21,13,muted);
            button(E::PrevList,L"↑");button(E::NextList,L"↓");
            const wchar_t* labels[]={L"CPU",tr(L"内存",L"RAM"),tr(L"显卡",L"GPU"),
                tr(L"帧率",L"FPS"),tr(L"全部",L"All"),tr(L"已选",L"Selected")};
            for(int i=0;i<=E::SelectedTab;++i){
                auto b=e.box(i);
                if(i==e.group||hot(i))roundBox(b.x,b.y,b.w,b.h,6,i==e.group?pale:panel);
                text(labels[i],b.x,b.y,b.w,b.h,english()&&i==E::SelectedTab?11:12,i==e.group?accent:muted,i==e.group?1:0,DT_CENTER);
            }
            rect(25,216,308,1,line);
            if(!e.matched)text(e.group==E::SelectedTab?
                tr(L"还没有已选项目，点「全部」添加。",L"Select metrics in the All tab."):
                tr(L"没有匹配项，请换一个关键词。",L"No matches. Try another keyword."),30,235,298,45,13,muted,0,DT_CENTER);
            for(int j=0;j<e.available();++j){
                auto b=e.box(E::Left+j);
                if(!visible(b))continue;
                int k=e.key(j);bool isFrame=k<FrameCount,on=e.checked(k);
                auto id=isFrame?CpuLoad:e.id(j);
                auto v=isFrame?frameValue(FrameId(k)):m.samples.data[id].display(id);
                if((k==Fps1||k==Fps01)&&!d.frameVisible(Fps1)&&!d.frameVisible(Fps01))
                    v=tr(L"按需计算",L"On demand");
                if(isFrame&&k>=NativeFps&&v==L"—"){
                    if(m.rtssSource())v=tr(L"需内置采集",L"Built-in only");
                    else if(!on)v=tr(L"按需采集",L"On demand");
                    else if(!m.pid)v=tr(L"等待游戏",L"Waiting");
                    else if(k==ReflexPc)v=tr(L"等输入标记",L"Need ping");
                    else if(k==DisplayFps||k==DisplayMs)v=tr(L"等显示事件",L"Waiting");
                    else v=tr(L"等 Reflex",L"Need Reflex");
                }
                if(!isFrame&&!m.samples.data[id].valid())v=m.samples.provider(id);
                bool linked=e.keyAt(e.hover)==k||e.keyAt(e.focus)==k;
                bool selected=e.activeKey()==k&&e.slot()>=0;
                if(selected||linked)rect(b.x,b.y,b.w-6,b.h,linked?pale:mix(bg,pale,62));
                if(selected)rect(b.x,b.y+4,3,b.h-8,accent);
                roundBox(39,b.y+b.h/2-8,16,16,4,on?accent:bg,on?accent:offTrack);
                if(on)text(L"\uE73E",39,b.y+b.h/2-9,16,18,12,onAccent,3,DT_CENTER);
                const int split=english()?220:209;
                text(isFrame?frameName(FrameId(k)):sensorName(id),66,b.y,split-67,b.h,13,selected?accent:ink,selected?1:0);
                text(v,split,b.y,315-split,b.h,12,!isFrame&&!m.samples.data[id].valid()?warning:muted,0,DT_RIGHT);
            }
            if(e.matched>e.listRows()){
                auto b=e.thumb();
                if(hot(E::ScrollBar))roundBox(b.x,E::track.y,b.w,E::track.h,2,panel);
                roundBox(b.x,b.y,b.w,b.h,2,hot(E::ScrollBar)?accent:offTrack);
            }
        }
    });
    if(m.paneVisible(true))at(m.page.editorOffset(false,true),[&]{
        if(visible(previewBox)){
            scenery();
            text(d.singleRow?tr(L"单行 · 拖动排序",L"Single row order"):tr(L"拖动调整顺序",L"Drag to reorder"),367,141,125,33,13,onDark,1);
            text(fmt(tr(L"%d px   ·   透明度 %d%%",L"%d px   ·   %d%% transparent"),d.style.size,d.style.transparency),485,141,285,33,12,onDark,0,DT_RIGHT);
            if(d.singleRow?e.strip.overflow():d.hasHardware()&&e.lastRow()>0){
                button(E::PrevPage,d.singleRow?L"←":L"↑");
                button(E::NextPage,d.singleRow?L"→":L"↓");
            }
            if(d.singleRow&&d.hasOverlay())drawStrip(m);
            else{
                int end=std::max(d.frames.empty()?180:e.hwTop()-7,e.shown()?e.hwTop()+e.rowStep()*e.shownRows():0);
                if(d.hasOverlay()){
                    hud_.plate(dc_,bounds({403,177,462,end-177+6}),d.style,dpi_);
                    if(!d.frames.empty()&&e.shown()&&d.style.transparency<75)rect(417,e.hwTop()-4,434,1,gridLine);
                }else{
                    roundBox(410,217,411,87,8,dark);
                    text(tr(L"悬浮窗已隐藏",L"The overlay is hidden"),410,227,411,34,16,onDark,1,DT_CENTER);
                    text(tr(L"请选择帧率或硬件指标",L"Select FPS or hardware metrics to show."),410,261,411,26,13,soft,0,DT_CENTER);
                }
                auto tile=[&](int i,const Text& title,const Text& number,COLORREF c,bool frame){
                    auto b=e.box(i);
                    int key=e.keyAt(i);
                    bool linked=key>=0&&(e.keyAt(e.hover)==key||e.keyAt(e.focus)==key);
                    if(e.slot()==i||linked){
                        auto outline=bounds(b);
                        SelectObject(dc_,GetStockObject(NULL_BRUSH));
                        SelectObject(dc_,GetStockObject(DC_PEN));
                        SetDCPenColor(dc_,linked?mint:d.style.label);
                        RoundRect(dc_,outline.left,outline.top,outline.right,outline.bottom,s(10),s(10));
                        if(e.slot()==i)rect(b.x+4,b.y+6,2,b.h-12,mint);
                    }
                    int sz=13;
                    const int margin=8;
                    if(b.w<116&&(frame||english()||title.size()>3||number.size()>8)){
                        text(title,b.x+margin,b.y,b.w-2*margin,b.h/2,10,d.style.label);
                        text(number,b.x+margin,b.y+b.h/2-1,b.w-2*margin,b.h/2+1,11,c,2,DT_RIGHT);
                    }else{
                        int left=frame?std::min(66,b.w/2):std::min(58,14+11*int(title.size()));
                        if(english()&&!frame)left=title.size()>7?65:title.size()>5?50:43;
                        text(title,b.x+margin,b.y,left-margin,b.h,frame?12:11,d.style.label);
                        text(number,b.x+left,b.y,b.w-left-margin,b.h,number.size()>7?12:sz,c,2,DT_RIGHT);
                    }
                };
                for(int i=0;i<int(d.frames.size());++i){
                    auto f=d.frames[i];tile(E::Right+i,CompactHud::label(f),frameValue(f),d.style.value,true);
                }
                for(int row=0;row<e.shownRows();++row){
                    int i=e.layout.begin[e.firstRow()+row];
                    int y=e.hwTop()+row*e.rowStep();
                    auto head=e.layout.items[i];
                    if(!row||deviceOf(e.layout.items[i-1])!=deviceOf(head)){
                        int n=std::min(e.shownRows()-row,e.layout.rowOf[e.layout.groupEnd(i)-1]-e.layout.rowOf[i]+1);
                        text(deviceLabel(head),412,y,40,e.rowStep()*(n==2?2:1)-2,12,d.style.label,2,DT_CENTER);
                        if(row&&d.style.transparency<75)rect(416,y-2,435,1,gridLine);
                    }
                }
                for(int i=0;i<e.shown();++i){
                    auto id=e.layout.items[e.first+i];tile(E::HardwareRight+i,CompactHud::rowLabel(id),m.samples.data[id].display(id),d.style.value,false);
                }
            }
        }
        if(e.slot()>=0){
            Text title=e.frame?frameName(d.frames[e.active]):sensorName(e.layout.items[e.active]);
            text(title,360,416,155,41,13,ink,1);
            auto frameSource=[&]()->Text{
                auto id=d.frames[e.active];
                if(id==DisplayFps||id==DisplayMs)return tr(L"显示事件",L"Display ETW");
                if(id==ReflexGame)return tr(L"模拟到提交",L"Sim → Present");
                if(id==ReflexPc)return tr(L"含输入采样",L"PC latency");
                if(id==NativeFps||id==NativeMs)return L"Reflex";
                if(id==Fps1||id==Fps01)return fmt(tr(L"近 %u 秒",L"Last %u s"),d.refresh.lowSeconds);
                return tr(L"提交帧",L"Submissions");
            };
            text(e.frame?frameSource():m.samples.provider(e.layout.items[e.active]),510,416,106,41,12,muted,0,DT_RIGHT);
        }else text(tr(L"选择预览中的读数即可调整顺序",L"Select a preview metric to move it."),360,416,260,41,13,muted);
        bool crossUp=!e.frame&&e.enabled(E::Up)&&deviceOf(e.layout.items[e.active])!=deviceOf(e.layout.items[e.active-1]);
        bool crossDown=!e.frame&&e.enabled(E::Down)&&deviceOf(e.layout.items[e.active])!=deviceOf(e.layout.items[e.active+1]);
        if(d.singleRow){
            button(E::Up,crossUp?tr(L"整组左移",L"Group ←"):tr(L"左移",L"Left"));
            button(E::Down,crossDown?tr(L"整组右移",L"Group →"):tr(L"右移",L"Right"));
        }else{
            button(E::Up,crossUp?tr(L"整组上移",L"Group ↑"):tr(L"前移",L"Up"));
            button(E::Down,crossDown?tr(L"整组下移",L"Group ↓"):tr(L"后移",L"Down"));
        }
        button(E::Remove,tr(L"移除",L"Remove"),false,danger);
        sheet(layoutOptions);
        rect(367,527,494,1,line);
        text(tr(L"读数间距",L"Spacing"),370,473,157,24,14,ink,1);
        text(tr(L"调整行距和列间留白",L"Space between rows and columns"),370,496,222,19,12,muted);
        text(tr(L"浮窗布局",L"HUD layout"),370,534,156,24,14,ink,1);
        text(d.singleRow?tr(L"所有读数排成一行",L"One continuous row"):
             tr(L"按设备分组换行",L"Columns per device"),370,557,156,20,12,muted);
        for(int group=0;group<2;++group){
            int start=group?E::Two:E::Compact;
            roundBox(group?530:624,group?538:477,group?335:241,40,8,panel);
            if(group){
                auto b=e.box(E::SingleRow);
                bool active=d.singleRow;
                if(active||hot(E::SingleRow))roundBox(b.x,b.y,b.w,b.h,6,active?bg:pale,active?line:CLR_INVALID);
                text(tr(L"横向单行",L"Single row"),b.x,b.y,b.w,b.h,13,active||hot(E::SingleRow)?accent:muted,active?1:0,DT_CENTER);
            }
            for(int j=0;j<3;++j){
                auto b=e.box(start+j);
                bool selected=group?(!d.singleRow&&j==d.columns-2):j==d.spacing;
                if(selected||hot(start+j))roundBox(b.x,b.y,b.w,b.h,6,selected?bg:pale,selected?line:CLR_INVALID);
                text(group?fmt(tr(L"%d 列",L"%d cols"),j+2):Text(HudControls::spacingLabel(j)),b.x,b.y,b.w,b.h,13,
                    selected||hot(start+j)?accent:muted,selected?1:0,DT_CENTER);
            }
        }
        text(fmt(tr(L"帧率 %zu 项   ·   硬件 %zu 项",L"FPS %zu   ·   Hardware %zu"),d.frames.size(),d.order.size()),360,595,231,34,12,muted);
        text(!m.prefs.hudVisible?tr(L"浮窗显示已关闭",L"HUD off"):!d.enabled?tr(L"硬件监控已关闭",L"Hardware monitoring off"):
            tr(L"拖到其他设备可移动整组",L"Drag to another device to move the group."),588,595,278,34,12,muted,0,DT_RIGHT);
    });
    rect(24,m.page.h-(m.page.compact()?48:68),m.page.w-48,1,line);
    at(m.page.bottomOffset(false),[&]{
        if(!e.frame)button(E::ClearHardware,tr(L"清空硬件",L"Clear sensors"),false,danger);
        if(!m.page.compact()||e.frame)
            text(tr(L"更改立即生效并自动保存",L"Changes apply and save automatically."),
                 e.frame?24:158,644,m.page.compact()?m.page.w-310:535,36,12,muted);
    });
    at(m.page.bottomOffset(true),[&]{
        button(E::Back,tr(L"返回概览",L"Overview"),true);
    });
}
