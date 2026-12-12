void editorTitle(const SensorEditor& e){
    using C=HudControls;
    text(tr(L"悬浮窗",L"Overlay"),24,68,124,45,21,ink,1);
    roundBox(161,72,271,40,9,panel);
    for(int i=0;i<2;++i){
        auto b=C::box(i);
        bool chosen=bool(i)==e.styling;
        bool hot=e.styling?e.appearance.hover==i:e.hover==SensorEditor::Items+i;
        if(chosen||hot)roundBox(b.x,b.y,b.w,b.h,7,chosen?bg:pale,chosen?line:CLR_INVALID);
        text(i?tr(L"外观与位置",L"Appearance"):tr(L"显示项目",L"Metrics"),b.x,b.y,b.w,b.h,13,chosen||hot?accent:muted,chosen?1:0,DT_CENTER);
    }
}
void drawStyle(const Model& m){
    using C=HudControls;
    auto& e=m.editor;auto& ui=e.appearance;
    auto& p=e.draft;auto& style=p.style;
    auto hot=[&](int i){return ui.hover==i||ui.focus==i||ui.pressed==i;};
    auto slider=[&](int id){
        auto b=C::box(id);int x=b.x+10,y=b.y+15,knob=C::knob(style,id);
        int end=x+b.w-20;
        roundBox(x,y-2,end-x,4,2,line);
        if(knob>x)roundBox(x,y-2,knob-x,4,2,accent);
        if(hot(id))roundBox(knob-10,y-10,20,20,10,pale);
        roundBox(knob-7,y-7,14,14,7,accent);
        roundBox(knob-5,y-5,10,10,5,bg);
    };
    rect(0,60,W,H-60,canvas);
    editorTitle(e);
    control(C::box(C::DefaultStyle),tr(L"恢复默认外观",L"Reset style"),hot(C::DefaultStyle));
    text(tr(L"硬件监控",L"Hardware"),752,78,80,34,13,hot(C::Hardware)?accent:ink);
    toggle(832,86,p.enabled);
    roundBox(24,120,232,37,8,panel);
    for(int id:{C::Grouped,C::SingleRow}){
        auto b=C::box(id);
        bool strip=id==C::SingleRow,selected=strip==p.singleRow;
        if(hot(id)||selected)roundBox(b.x,b.y,b.w,b.h,6,selected?bg:pale,selected?line:CLR_INVALID);
        auto color=selected||hot(id)?accent:muted;
        if(strip){
            for(int j=0;j<3;++j)roundBox(b.x+12+j*6,b.y+11,5,9,2,color);
        }else{
            for(int j=0;j<3;++j)roundBox(b.x+12,b.y+9+j*5,17-j*3,3,1,color);
        }
        text(strip?tr(L"横向单行",L"Single row"):tr(L"分组多行",L"Grouped"),
             b.x+32,b.y,b.w-40,b.h,13,color,selected?1:0,DT_CENTER);
    }
    text(tr(L"间距",L"Spacing"),272,124,66,28,13,muted,0,DT_RIGHT);
    roundBox(345,120,193,37,8,panel);
    for(int i=C::Compact;i<=C::Relaxed;++i){
        auto b=C::box(i);
        bool selected=i-C::Compact==p.spacing;
        if(hot(i)||selected)roundBox(b.x,b.y,b.w,b.h,6,selected?bg:pale,selected?line:CLR_INVALID);
        text(C::spacingLabel(i-C::Compact),b.x,b.y,b.w,b.h,12,selected||hot(i)?accent:muted,selected?1:0,DT_CENTER);
    }
    const bool inspect=C::magnifiable(p);
    if(visible(C::scene)){
        scenery(true);
        if(p.hasOverlay()){
            int dpi=inspect?p.fitDpi(dpi_,8192,8192):C::previewDpi(p,dpi_);
            if(hud_.render(m,p,dpi,true)){
                auto& layer=hud_.layer();
                if(inspect){
                    // Keep a complete, draggable outline at the saved position.
                    // Hovering samples the original pixels at the opposite edge.
                    auto bar=C::sample(p);
                    layer.preview(dc_,bounds(bar));
                    if(ui.inspectX>=0&&ui.pressed<0){
                        const int x=std::clamp(ui.inspectX-bar.x,0,bar.w);
                        auto [start,span]=C::detail(p,layer.width(),s(474),MulDiv(layer.width(),x,bar.w));
                        const int a=bar.x+MulDiv(start,bar.w,layer.width());
                        const int b=bar.x+MulDiv(start+span,bar.w,layer.width());
                        rect(a,bar.y+bar.h+2,b-a,2,mint);
                        int left=s(279)-span/2;
                        int top=bar.y+bar.h/2<300?s(418)-layer.height():s(205);
                        int labelY=logical(top)-29;
                        roundBox(logical(left),labelY,english()?157:121,22,5,dark);
                        text(tr(L"局部放大 · 示例数据",L"Detail · Sample data"),logical(left)+6,labelY,english()?145:109,22,11,bg,0,DT_CENTER);
                        layer.preview(dc_,{left,top,left+span,top+layer.height()},start,span);
                    }
                }else{
                    auto position=style.place(bounds(C::scene),layer.width(),layer.height(),dpi_);
                    layer.blit(dc_,position.x,position.y);
                }
            }
        }else{
            roundBox(86,258,386,73,9,dark);
            text(tr(L"没有可见项目",L"No visible metrics"),86,262,386,30,15,bg,1,DT_CENTER);
            text(tr(L"请先在「显示项目」里选择要看的读数。",L"Select what to show on the Metrics tab."),86,296,386,24,12,soft,0,DT_CENTER);
        }
    }
    sheet({24,452,510,168});
    text(tr(L"快速定位",L"Position"),40,458,118,23,12,muted,1,DT_CENTER);
    for(int j=0;j<9;++j){
        int i=C::Anchor+j;
        auto b=C::box(i);bool selected=style.x==500*(j%3)&&style.y==500*(j/3);
        roundBox(b.x,b.y,b.w,b.h,6,selected?pale:hot(i)?panel:bg,selected||hot(i)?accent:line);
        roundBox(b.x+5+j%3*8,b.y+5+j/3*7,8,6,2,selected||hot(i)?accent:RGB(133,151,168));
    }
    rect(174,469,1,133,line);
    const wchar_t* axes[]={tr(L"水平",L"X"),tr(L"垂直",L"Y"),tr(L"边距",L"Inset")};
    for(int i=C::Horizontal;i<=C::Inset;++i){
        auto b=C::box(i);
        text(axes[i-C::Horizontal],190,b.y,42,30,13,ink);
        slider(i);
        text(i==C::Inset?fmt(L"%d px",style.inset):fmt(L"%.1f%%",(i==C::Horizontal?style.x:style.y)/10.),
            459,b.y,58,30,13,muted,0,DT_RIGHT);
    }
    sheet({552,124,324,496});
    text(tr(L"配色",L"Colors"),570,133,120,34,15,ink,1);
    bool custom=true;
    for(int j=0;j<4;++j){
        auto t=C::themes[j];int id=C::FirstTheme+j;auto b=C::box(id);
        bool selected=t.value==style.value&&t.label==style.label&&t.background==style.background;
        if(selected)custom=false;
        roundBox(b.x,b.y,b.w,b.h,8,selected?pale:bg,hot(id)||selected?accent:line);
        roundBox(b.x+4,b.y+4,b.w-8,32,5,t.background);
        text(L"Aa",b.x+4,b.y+3,36,32,16,t.value,2,DT_CENTER);
        roundBox(b.x+44,b.y+16,7,7,4,t.label);
        text(tr(t.zh,t.en),b.x,b.y+36,b.w,28,12,selected?accent:muted,selected?1:0,DT_CENTER);
    }
    text(custom?tr(L"自定义",L"Custom"):tr(L"可单独修改下方颜色",L"Edit individual colors below"),676,133,182,34,12,muted,0,DT_RIGHT);
    text(tr(L"字号",L"Font size"),570,258,80,32,14,ink,1);
    // Keep a true-size specimen even when a large HUD needs to be scaled
    // down to fit the positioning preview.
    roundBox(655,253,114,39,8,style.background);
    text(L"Aa  248",655,253,114,39,style.size,style.value,2,DT_CENTER);
    text(fmt(L"%d px",style.size),758,258,100,32,15,accent,2,DT_RIGHT);
    slider(C::Size);
    control(C::box(C::Smaller),L"−",hot(C::Smaller),style.size>10);
    control(C::box(C::Larger),tr(L"＋",L"+"),hot(C::Larger),style.size<24);
    rect(570,340,287,1,line);
    const wchar_t* names[]={tr(L"数值颜色",L"Values"),tr(L"标签与单位",L"Labels and units"),tr(L"背景颜色",L"Background")};
    for(int j=0;j<3;++j){
        auto id=C::Digits+j;auto b=C::box(id);
        COLORREF c=j==0?style.value:j==1?style.label:style.background;
        text(names[j],570,b.y,121,b.h,13,ink);
        roundBox(b.x,b.y,b.w,b.h,7,hot(id)?panel:bg,hot(id)?accent:line);
        roundBox(b.x+10,b.y+8,20,19,5,c,RGB(168,182,195));
        text(fmt(L"#%02X%02X%02X",GetRValue(c),GetGValue(c),GetBValue(c)),b.x+43,b.y,91,b.h,13,ink,2);
        text(L"\uE70F",b.x+129,b.y,25,b.h,13,muted,3,DT_CENTER);
    }
    rect(570,502,287,1,line);
    text(tr(L"背景透明度",L"Background transparency"),570,508,204,28,14,ink,1);
    text(fmt(L"%d%%",style.transparency),750,508,108,28,15,accent,2,DT_RIGHT);
    text(tr(L"只改变底色，文字保持清晰。",L"Text stays opaque at any setting."),570,534,285,23,12,muted);
    slider(C::Transparency);
    text(tr(L"不透明",L"Opaque"),570,590,115,22,11,muted);
    text(tr(L"全透明",L"Transparent"),717,590,141,22,11,muted,0,DT_RIGHT);
    rect(24,632,852,1,line);
    auto light=[](COLORREF c){return (54*GetRValue(c)+183*GetGValue(c)+19*GetBValue(c))/256;};
    bool similar=style.transparency<50&&std::min(std::abs(light(style.value)-light(style.background)),
        std::abs(light(style.label)-light(style.background)))<55;
    text(similar?tr(L"文字和底色较接近，在游戏中可能不易看清。",L"Low contrast may make the text hard to read in game."):
        !m.overlay?tr(L"游戏内显示已关闭。保存后可在右上角开启。",L"The overlay is off. Turn it on at the top right after saving."):
        inspect?tr(L"悬停放大示例，拖动定位。游戏中超出屏宽时会缩小字号，始终保持单行。",
                   L"Hover to zoom. Drag to position. Wide rows scale down to fit your screen."):
        e.changed(m.prefs)?tr(L"外观与显示项目将一起保存。取消可放弃本次修改。",L"Apply saves appearance and metrics together. Cancel discards both."):
        tr(L"拖动示例调整位置。游戏内浮窗始终可点穿。",L"Drag the sample to position it. Clicks pass through the in-game overlay."),26,643,599,38,13,similar?RGB(157,83,22):muted);
    control(C::box(C::Cancel),tr(L"取消",L"Cancel"),hot(C::Cancel));
    control(C::box(C::Apply),tr(L"应用更改",L"Apply"),hot(C::Apply),true,true);
    if(ui.focus>=0){auto b=bounds(C::box(ui.focus));DrawFocusRect(dc_,&b);}
}
