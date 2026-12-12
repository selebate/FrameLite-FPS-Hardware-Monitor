#pragma once
// Included by view.h inside fl. All distances are logical pixels. Painting,
// invalidation, native EDIT windows and pointer hit tests use these same boxes.
inline Box moved(Box b,int dx,int dy=0){return {b.x+dx,b.y+dy,b.w,b.h};}
struct PageLayout {
    static constexpr int minWidth=530,minHeight=580;
    int w=W,h=H;
    // At large desktop sizes increase legibility without scaling the entire
    // 900x700 design to fill the screen. In particular keep room for two cards.
    int fit(int width,int height,int dpi){
        int extra=std::max(0,std::min({dpi*3/4,(width-MulDiv(1280,dpi,96))*96/2100,
                                          (height-MulDiv(760,dpi,96))*96/1200}));
        int scale=std::max(1,std::min({dpi+extra,(width*96+47)/600,(height*96+47)/H}));
        w=std::max(600,MulDiv(width,96,scale));
        h=std::max(H,MulDiv(height,96,scale));
        return scale;
    }
    bool compact()const{return w<W;}
    bool wide()const{return w>=1200;}
    int right()const{return w-24;}
    Box dashboard()const{
        int top=compact()?154:138;
        int sidebar=wide()?std::clamp(w/3,408,618)+18:0;
        int reserve=wide()?0:222+(h-H)/3;
        return {24,top,w-48-sidebar,h-18-top-reserve};
    }
    Box hardware()const{
        auto d=dashboard();
        if(wide())return {d.x+d.w+18,d.y,w-d.w-66,d.h};
        return {24,d.y+d.h+4,d.w,h-18-d.y-d.h-4};
    }
    Box devices()const{
        auto b=hardware();
        int head=wide()?90:53;
        return {b.x,b.y+head,b.w,b.h-head};
    }
    Box button(int id)const{
        if(id<0||id>=NumButtons)return {};
        Box b=buttons[id];
        if(id<=Refresh){
            if(w<804)return {60+id*88,0,88,60};
            return b;
        }
        if(id==Skins||id==Overlay)return moved(b,w-W);
        if(id==Target)return b;
        if(id==Auto)return compact()?Box{24,106,105,36}:b;
        if(id==Source)return compact()?Box{131,106,w-502,36}:b;
        if(id==Access)return compact()?Box{right()-158,64,158,34}:moved(b,w-W);
        if(id==Reset||id==AutoExport||id==Toggle)return moved(b,w-W,compact()?25:0);
        auto hw=hardware();
        if(id==Sensors)return {hw.x,hw.y+6,132,38};
        if(id==PrevHw||id==NextHw){
            if(wide())return moved(b,w-W+280,hw.y-465);
            return moved(b,w-W+(compact()?18:0),hw.y-464);
        }
        if(id==EditItems||id==EditStyle)return moved(b,w-W,hw.y-464+(wide()?42:0));
        return b;
    }
    int metricHeight()const{return 102+std::min(52,std::max(0,dashboard().h-322)/5);}
    int divider()const{return dashboard().y+19+metricHeight();}
    Box chart()const{
        auto b=dashboard();
        int y=divider()+43;
        return {b.x+24,y,b.w-104,b.y+b.h-y-19};
    }
    Box skinBox(Box b)const{return moved(b,w-W);}
    // Two adjacent editing panels on regular desktops. Narrow windows keep
    // one panel at its working size and use four sections above the editor.
    Box section(int i)const{
        int width=std::min(152,(w-48)/4);
        return {w/2+(i-2)*width,64,width,35};
    }
    Box editorPane(bool style,bool second)const{
        Box b=style?(second?Box{552,120,324,510}:Box{24,120,514,510}):
                    (second?Box{352,120,524,510}:Box{24,120,310,510});
        int pad=(w-W)/2,spread=std::min(34,pad/5);
        if(compact())return {(w-b.w)/2,141+(h-H)/2,b.w,b.h};
        return moved(b,pad+(second?spread:-spread),(h-H)/2);
    }
    Box editorOffset(bool style,bool second)const{
        auto dest=editorPane(style,second);
        return {dest.x-(second?(style?552:352):24),dest.y-120,0,0};
    }
    Box topOffset()const{return compact()?Box{w/2-658,25,0,0}:Box{(w-W)/2,0,0,0};}
    Box bottomOffset(bool rightSide)const{
        return {compact()?(rightSide?w-W:0):(w-W)/2,h-H+(compact()?14:0),0,0};
    }
    Box editorBox(Box b,bool style)const{
        if(!b.w||!b.h)return {};
        auto delta=b.y<120?topOffset():b.y>=632?bottomOffset(b.x>=630):editorOffset(style,b.x>=(style?545:343));
        return moved(b,delta.x,delta.y);
    }
    int sectionAt(int x,int y)const{
        if(compact())for(int i=0;i<4;++i)if(section(i).contains(x,y))return i;
        return -1;
    }
    // Keep captured drags in their original coordinate space when the
    // cursor leaves a column. Blank margins never target a hidden control.
    POINT editorPoint(int x,int y,bool style,bool second,int captured=-1)const{
        auto local=[&](Box d)->POINT{return {x-d.x,y-d.y};};
        if(captured>=0)return local(editorOffset(style,captured!=0));
        if(y>=60&&y<(compact()?141:120)){
            auto p=local(topOffset());
            if(!compact()||(p.x>=443&&p.y>=78))return p;
        }
        if(y>=h-(compact()?48:68)){
            bool rightSide=x>=w/2;
            auto p=local(bottomOffset(rightSide));
            if(!compact()||(rightSide?p.x>=634:p.x<222))return p;
        }
        for(bool rightSide:{false,true}){
            if(compact()&&second!=rightSide)continue;
            if(editorPane(style,rightSide).contains(x,y))return local(editorOffset(style,rightSide));
        }
        return {-1,-1};
    }
};
