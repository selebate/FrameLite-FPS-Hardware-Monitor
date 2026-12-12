#pragma once
// Included in namespace fl after EditorBox. Positions use device-independent
// coordinates just like the other editor controls.
struct HudControls {
    enum { Items,Appearance,DefaultStyle,Hardware,Cancel,Apply,Anchor,
           FirstTheme=Anchor+9,Smaller=FirstTheme+4,Larger,Digits,Labels,Plate,
           Horizontal,Vertical,Inset,Size,Transparency,Compact,Regular,Relaxed,Drag,Count };
    struct Theme {const wchar_t *zh,*en;COLORREF value,label,background;};
    static constexpr Theme themes[]={
        {L"雾银",L"Silver",RGB(245,249,252),RGB(178,201,214),RGB(13,23,34)},
        {L"青岚",L"Mint",RGB(135,245,216),RGB(198,227,222),RGB(8,33,36)},
        {L"琥珀",L"Amber",RGB(255,212,147),RGB(223,208,193),RGB(35,27,28)},
        {L"冰蓝",L"Ice",RGB(158,211,255),RGB(210,220,248),RGB(18,25,48)}
    };
    static const wchar_t* spacingLabel(int i){
        return i==0?tr(L"紧凑",L"Compact"):i==1?tr(L"标准",L"Standard"):tr(L"宽松",L"Roomy");
    }
    static constexpr EditorBox scene{24,163,510,275};
    static constexpr RECT bounds{24,163,534,438};
    static constexpr EditorBox box(int id){
        if(id>=Anchor&&id<FirstTheme)return {42+(id-Anchor)%3*40,487+(id-Anchor)/3*37,34,30};
        if(id>=FirstTheme&&id<Smaller)return {569+74*(id-FirstTheme),177,66,65};
        if(id>=Digits&&id<=Plate)return {695,352+(id-Digits)*50,162,35};
        switch(id){
        case Items:return {164,75,110,34};
        case Appearance:return {276,75,153,34};
        case DefaultStyle:return {615,78,114,34};
        case Hardware:return {743,78,133,34};
        case Cancel:return {634,644,102,36};
        case Apply:return {747,644,129,36};
        case Smaller:return {570,298,31,30};
        case Larger:return {827,298,31,30};
        case Size:return {606,298,207,30};
        case Horizontal:case Vertical:case Inset:return {227,475+(id-Horizontal)*47,235,30};
        case Transparency:return {565,563,295,30};
        case Compact:case Regular:case Relaxed:return {348+62*(id-Compact),123,60,31};
        case Drag:return scene;
        default:return {};
        }
    }
    static bool slider(int id){return id>=Horizontal&&id<=Transparency;}
    static int low(int id){return id==Size?10:0;}
    static int high(int id){return id==Size?24:id==Inset?48:id==Transparency?100:1000;}
    static int& param(HudStyle& s,int id){
        if(id==Horizontal)return s.x;
        if(id==Vertical)return s.y;
        if(id==Size)return s.size;
        if(id==Inset)return s.inset;
        return s.transparency;
    }
    static int knob(HudStyle s,int id){
        auto b=box(id);
        return b.x+10+MulDiv(param(s,id)-low(id),b.w-20,high(id)-low(id));
    }
    static void adjust(HudStyle& s,int id,int x){
        auto b=box(id);
        param(s,id)=low(id)+MulDiv(std::clamp(x-b.x-10,0,b.w-20),high(id)-low(id),b.w-20);
    }
    static int previewDpi(const SensorPrefs& p,int baseDpi=96){
        if(!p.hasOverlay())return baseDpi;
        // Preserve travel even if the sample must shrink to fit this thumbnail.
        int room=2*p.style.inset+40;
        int cap=std::min((scene.w-std::max(90,room))*baseDpi/p.hudWidth(),
                         (scene.h-std::max(80,room))*baseDpi/p.hudHeight());
        return std::max(1,std::min(p.style.fontDpi(baseDpi),cap));
    }
    static EditorBox sample(const SensorPrefs& p){
        if(!p.hasOverlay())return {};
        int dpi=previewDpi(p);
        int w=MulDiv(p.hudWidth(),dpi,96),h=MulDiv(p.hudHeight(),dpi,96);
        auto pt=p.style.place(bounds,w,h,96);
        return {int(pt.x),int(pt.y),w,h};
    }
    int hover=-1,pressed=-1,focus=-1;
    POINT grip{};
    int hit(const SensorPrefs& p,int x,int y)const{
        for(int i=0;i<Drag;++i)if(box(i).contains(x,y))return i;
        return sample(p).contains(x,y)?Drag:-1;
    }
    void beginDrag(const SensorPrefs& p,int x,int y){
        auto b=sample(p);grip={x-b.x,y-b.y};
    }
    bool changeAt(SensorPrefs& p,int x,int y){
        auto prev=p.style;
        if(slider(pressed))adjust(p.style,pressed,x);
        if(pressed==Drag){
            auto b=sample(p);
            if(x-grip.x!=b.x||y-grip.y!=b.y)
                p.style.setPosition(bounds,b.w,b.h,96,{x-grip.x,y-grip.y});
        }
        return p.style!=prev;
    }
    static void choose(HudStyle& s,int i){
        if(i>=Anchor&&i<FirstTheme){
            int n=i-Anchor;s.x=n%3*500;s.y=n/3*500;
        }else if(i>=FirstTheme&&i<Smaller){
            auto& t=themes[i-FirstTheme];s.value=t.value;s.label=t.label;s.background=t.background;
        }else if(i==Smaller||i==Larger)s.size=std::clamp(s.size+(i==Larger?1:-1),10,24);
        else if(i==DefaultStyle)s=HudStyle{};
    }
};
