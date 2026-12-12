// The landscape is painted only inside the editor. The game window uses the
// independent compact renderer and never paints any of this scenery.
void scenery(bool stylePage=false){
    const auto b=previewBox;
    auto area=bounds(stylePage?HudControls::scene:b);
    int save=SaveDC(dc_);
    IntersectClipRect(dc_,area.left,area.top,area.right,area.bottom);
    if(stylePage)OffsetViewportOrgEx(dc_,s(HudControls::scene.x)-s(b.x),s(HudControls::scene.y)-s(b.y),nullptr);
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
    RestoreDC(dc_,save);
}
#include "draw_style.inl"
void drawEditor(const Model& m){
    using E=SensorEditor;
    const auto& e=m.editor;const auto& d=e.draft;
    auto hot=[&](int id){return e.hover==id||e.focus==id;};
    auto button=[&](int id,const wchar_t* name,bool primary=false,COLORREF c=ink){
        control(e.box(id),name,hot(id),e.enabled(id),primary,c);
    };
    auto frameValue=[&](FrameId id){
        auto t=metric(m.r,id,m.pid!=0);
        if(t!=L"—"&&id>=FrameMs)t+=L" ms";
        return t;
    };
    rect(0,60,W,H-60,bg);
    editorTitle(e);
    button(E::Defaults,L"恢复默认布局");
    text(L"硬件监控",752,78,80,34,13,hot(E::Hardware)?accent:ink);
    toggle(832,86,d.enabled);
    if(visible({24,136,310,486})){
        roundBox(24,136,310,486,10,bg,line);
        roundBox(36,146,203,33,6,bg,line);
        text(L"\uE721",43,147,21,31,14,muted,3,DT_CENTER);
        if(!e.query.empty()){
            if(hot(E::ClearSearch))roundBox(208,148,28,29,6,panel);
            text(L"\uE711",208,148,28,29,12,hot(E::ClearSearch)?ink:muted,3,DT_CENTER);
        }
        button(E::PrevList,L"↑");button(E::NextList,L"↓");
        static const wchar_t* labels[]={L"CPU",L"内存",L"显卡",L"帧率",L"全部",L"已选"};
        for(int i=0;i<=E::SelectedTab;++i){
            auto b=e.box(i);
            if(i==e.group||hot(i))roundBox(b.x,b.y,b.w,b.h,6,i==e.group?pale:panel);
            text(labels[i],b.x,b.y,b.w,b.h,12,i==e.group?accent:muted,i==e.group?1:0,DT_CENTER);
        }
        rect(25,216,308,1,line);
        if(!e.matched)text(e.group==E::SelectedTab?L"还没有已选项目，点「全部」添加。":L"没有匹配项，请换一个关键词。",30,235,298,45,13,muted,0,DT_CENTER);
        for(int j=0;j<e.available();++j){
            auto b=e.box(E::Left+j);
            if(!visible(b))continue;
            int k=e.key(j);bool isFrame=k<FrameCount,on=e.checked(k);
            auto id=isFrame?CpuLoad:e.id(j);
            auto v=isFrame?frameValue(FrameId(k)):m.samples.data[id].display(id);
            if(!isFrame&&!m.samples.data[id].valid())v=m.samples.provider(id);
            bool linked=e.keyAt(e.hover)==k||e.keyAt(e.focus)==k;
            bool selected=e.activeKey()==k&&e.slot()>=0;
            if(selected||linked)rect(b.x,b.y,b.w-6,b.h,linked?pale:RGB(240,248,246));
            if(selected)rect(b.x,b.y+4,3,b.h-8,accent);
            roundBox(39,b.y+10,16,16,4,on?accent:bg,on?accent:RGB(164,180,194));
            if(on)text(L"\uE73E",39,b.y+9,16,18,12,bg,3,DT_CENTER);
            text(isFrame?frameDefs[k].title:definitions[id].name,66,b.y,142,b.h,13,selected?accent:ink,selected?1:0);
            text(v,209,b.y,106,b.h,12,!isFrame&&!m.samples.data[id].valid()?RGB(139,101,51):muted,0,DT_RIGHT);
        }
        if(e.matched>E::Rows){
            int h=E::Rows*396/e.matched;
            roundBox(326,218+(396-h)*e.offset/(e.matched-E::Rows),4,h,2,RGB(175,191,202));
        }
    }
    if(visible(previewBox)){
        scenery();
        text(L"拖动调整顺序",367,141,125,33,13,bg,1);
        text(fmt(L"%d px   ·   透明度 %d%%",d.style.size,d.style.transparency),485,141,285,33,12,bg,0,DT_RIGHT);
        if(d.hasHardware()&&e.lastRow()>0){
            button(E::PrevPage,L"↑");button(E::NextPage,L"↓");
        }
        int end=std::max(d.frames.empty()?180:e.hwTop()-7,e.shown()?e.hwTop()+e.rowStep()*e.shownRows():0);
        if(d.hasOverlay()){
            hud_.plate(dc_,bounds({403,177,462,end-177+6}),d.style,dpi_);
            if(!d.frames.empty()&&e.shown()&&d.style.transparency<75)rect(417,e.hwTop()-4,434,1,gridLine);
        }else{
            roundBox(410,217,411,87,8,dark);
            text(L"悬浮窗将隐藏",410,227,411,34,16,bg,1,DT_CENTER);
            text(L"请选择帧率或硬件指标",410,261,411,26,13,soft,0,DT_CENTER);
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
            if(b.w<116&&(title.size()>3||number.size()>8)){
                text(title,b.x+margin,b.y,b.w-2*margin,b.h/2,10,d.style.label);
                text(number,b.x+margin,b.y+b.h/2-1,b.w-2*margin,b.h/2+1,11,c,2,DT_RIGHT);
            }else{
                int left=frame?std::min(66,b.w/2):std::min(58,14+11*int(title.size()));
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
    if(e.slot()>=0){
        Text title=e.frame?frameDefs[d.frames[e.active]].title:definitions[e.layout.items[e.active]].name;
        text(title,360,416,155,41,13,ink,1);
        text(e.frame?Text(L"帧率"):Text(m.samples.provider(e.layout.items[e.active])),505,416,111,41,12,muted,0,DT_RIGHT);
    }else text(L"选择预览中的读数即可调整顺序",360,416,260,41,13,muted);
    bool crossUp=!e.frame&&e.enabled(E::Up)&&deviceOf(e.layout.items[e.active])!=deviceOf(e.layout.items[e.active-1]);
    bool crossDown=!e.frame&&e.enabled(E::Down)&&deviceOf(e.layout.items[e.active])!=deviceOf(e.layout.items[e.active+1]);
    button(E::Up,crossUp?L"整组上移":L"前移");
    button(E::Down,crossDown?L"整组下移":L"后移");
    button(E::Remove,L"移除",false,danger);
    roundBox(352,464,524,127,10,bg,line);
    rect(367,527,494,1,line);
    text(L"读数间距",370,473,157,24,14,ink,1);
    text(L"调整行距和列间留白",370,496,222,19,12,muted);
    text(L"硬件列数",370,534,172,24,14,ink,1);
    text(L"同一设备超出列数后换行",370,557,238,20,12,muted);
    for(int group=0;group<2;++group){
        int start=group?E::Two:E::Compact;
        constexpr const wchar_t* labels[]={L"紧凑",L"标准",L"宽松"};
        roundBox(624,group?538:477,241,40,8,panel);
        for(int j=0;j<3;++j){
            auto b=e.box(start+j);
            bool selected=j==(group?d.columns-2:d.spacing);
            if(selected||hot(start+j))roundBox(b.x,b.y,b.w,b.h,6,selected?bg:pale,selected?line:CLR_INVALID);
            text(group?fmt(L"%d 列",j+2):Text(labels[j]),b.x,b.y,b.w,b.h,13,
                selected||hot(start+j)?accent:muted,selected?1:0,DT_CENTER);
        }
    }
    text(fmt(L"帧率 %zu 项   ·   硬件 %zu 项",d.frames.size(),d.order.size()),360,595,231,34,12,muted);
    text(!m.overlay?L"游戏内显示已关闭":!d.enabled?L"硬件监控已关闭":L"拖到其他设备可移动整组",588,595,278,34,12,muted,0,DT_RIGHT);
    rect(24,632,852,1,line);
    button(E::Help,L"数据源帮助");button(E::Clear,e.frame?L"清空帧率":L"清空硬件");
    text(e.changed(m.prefs)?L"尚未应用，可继续调整或取消修改。":L"应用后将同步更新概览和游戏内显示。",244,644,376,36,12,muted);
    button(E::Cancel,L"取消");button(E::Enable,L"应用更改",true);
}
