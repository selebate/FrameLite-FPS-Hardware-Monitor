// The picker shares the main window's buffered paint and DPI. Allocate its
// previews only while open, never in the game overlay's render path.
struct SkinArt {
    WindowGlass thumbnail;
    CompactHud sample;
    HudLayer shadow;
    SensorPrefs prefs;
    int shadowDpi=0;
    SkinArt(){
        prefs.frames={FpsNow,Fps1,Fps01};
        prefs.enabled=false;
        prefs.style.transparency=33;
        prefs.singleRow=true;
    }
};
std::optional<SkinArt> skinArt_;

void skinThumbnail(int x,int y,Skin skin){
    constexpr int width=150,height=40;
    auto c=WindowPalette::forSkin(skin);
    auto box=bounds({x,y,width,height});
    if(!RectVisible(dc_,&box))return;
    int save=SaveDC(dc_);
    if(!save)return;
    auto rounded=roundedClip(box,13);
    if(rounded){ExtSelectClipRgn(dc_,rounded,RGN_AND);DeleteObject(rounded);}
    else IntersectClipRect(dc_,box.left,box.top,box.right,box.bottom);
    OffsetViewportOrgEx(dc_,box.left,box.top,nullptr);
    bool drawn=skin==Skin::Glass&&skinArt_->thumbnail.paint(dc_,dpi_,box.right-box.left,box.bottom-box.top,1,[](WindowGlass& g){
        g.pane(5,3,140,9,4);
        g.pane(5,14,140,23,6,WindowGlass::Material::Ink);
        for(int i=0;i<3;++i)g.pane(9+i*26,17,24,17,4,WindowGlass::Material::Gauge);
    });
    if(!drawn){
        rect(0,0,width,height,c.panel);
        roundBox(5,3,140,9,4,c.bg);
        gradient({5,14,140,23},5,c.chartLeft,c.chartRight);
        for(int i=0;i<3;++i)roundBox(9+i*26,17,24,17,4,mix(c.tileBase,c.soft,12));
    }
    roundBox(10,6,20,3,1,c.accent);
    for(int i=0;i<3;++i){
        roundBox(36+18*i,6,13,2,1,c.muted);
        roundBox(13+i*26,21,10,2,1,c.soft);
        roundBox(13+i*26,26,16-i*3,4,2,i==0?c.mint:i==1?c.blue:c.amber);
    }
    roundBox(123,5,17,5,2,c.accent);
    POINT trace[]={{90,30},{96,30},{100,26},{103,31},{109,28},{112,29},{116,19},{119,30},
                  {123,28},{126,29},{131,24},{134,29},{140,28}};
    for(auto& p:trace){p.x=s(p.x);p.y=s(p.y);}
    path(trace,_countof(trace),1,c.mint);
    roundBox(114,17,4,4,2,c.amber);
    RestoreDC(dc_,save);
}
void drawSkins(const Model& m){
    using P=SkinPicker;
    constexpr auto b=P::panelBox;
    if(!visible({b.x-13,b.y-9,b.w+26,b.h+26}))return;
    if(!skinArt_)skinArt_.emplace();
    auto& art=*skinArt_;
    const auto& ui=m.skin;
    auto hot=[&](int id){return ui.hover==id||ui.focus==id||ui.pressed==id;};
    if(art.shadowDpi!=dpi_&&art.shadow.makeShadow(s(b.w),s(b.h),dpi_))art.shadowDpi=dpi_;
    art.shadow.blit(dc_,s(b.x-12),s(b.y-8));
    roundBox(b.x,b.y,b.w,b.h,15,bg,line);
    text(tr(L"选择皮肤",L"Choose a skin"),525,69,196,34,17,ink,1);
    auto close=P::controls[P::Close];
    if(hot(P::Close))roundBox(close.x,close.y,close.w,close.h,8,panel);
    text(L"\uE711",close.x,close.y,close.w,close.h,14,hot(P::Close)?ink:muted,3,DT_CENTER);
    const wchar_t* targets[]={tr(L"全部",L"Both"),tr(L"主界面",L"Window"),tr(L"游戏浮窗",L"Overlay")};
    roundBox(524,105,333,35,9,panel);
    for(int id=P::Both;id<=P::Hud;++id){
        auto t=P::controls[id];
        bool on=ui.target==id;
        if(on||hot(id))roundBox(t.x,t.y,t.w,t.h,7,on?bg:pale,on?line:CLR_INVALID);
        text(targets[id-P::Both],t.x,t.y,t.w,t.h,13,on||hot(id)?accent:muted,on?1:0,DT_CENTER);
    }
    const wchar_t* names[]={tr(L"经典",L"Classic"),tr(L"液态玻璃",L"Liquid Glass"),
                           tr(L"深海",L"Midnight"),tr(L"暖陶",L"Terracotta")};
    for(int i=P::Classic;i<=P::Terracotta;++i){
        auto card=P::controls[i];
        bool window=m.prefs.windowSkin==Skin(i),hud=m.prefs.style.skin==Skin(i);
        bool selected=ui.target==P::Both?window&&hud:ui.target==P::Window?window:hud;
        roundBox(card.x,card.y,card.w,card.h,11,selected?pale:hot(i)?panel:bg,
                 selected||hot(i)?accent:line);
        skinThumbnail(card.x+6,card.y+6,Skin(i));
        text(names[i],card.x+10,card.y+46,93,25,13,selected?accent:ink,1);
        if(ui.target==P::Both&&window!=hud){
            text(window?tr(L"主界面",L"Window"):tr(L"浮窗",L"HUD"),
                 card.x+103,card.y+46,card.w-113,25,11,accent,1,DT_RIGHT);
        }else if(selected){
            int x=card.x+card.w-25,y=card.y+51;
            roundBox(x,y,15,15,7,accent);
            text(L"\uE73E",x,y,15,15,10,onAccent,3,DT_CENTER);
        }
    }
    if(visible({524,303,333,46})){
        gradient({524,303,333,46},9,RGB(52,105,128),RGB(115,104,142));
        art.prefs.style.skin=m.prefs.style.skin;
        art.prefs.style.background=m.prefs.style.background;
        art.prefs.style.label=m.prefs.style.label;
        art.prefs.style.value=m.prefs.style.value;
        if(art.sample.render(m,art.prefs,dpi_,true)){
            auto& sample=art.sample.layer();
            sample.blit(dc_,s(690)-sample.width()/2,s(326)-sample.height()/2);
        }
    }
    if(ui.focus>=0){auto r=bounds(P::controls[ui.focus]);DrawFocusRect(dc_,&r);}
}
