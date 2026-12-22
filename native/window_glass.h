#pragma once

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include <new>

namespace fl {

// The main window refracts its own artwork. Only the static surfaces are
// rasterized here. Text, graphs, selection and focus stay at native DPI.
class WindowGlass {
    struct Color {
        float r,g,b;
        Color toward(Color c,float t)const{
            return {r+(c.r-r)*t,g+(c.g-g)*t,b+(c.b-b)*t};
        }
        DWORD pixel()const{
            auto byte=[](float c){return DWORD(std::clamp(c+.5f,0.f,255.f));};
            return (byte(r)<<16)|(byte(g)<<8)|byte(b);
        }
        static Color from(DWORD p){return {float(p>>16),float((p>>8)&255),float(p&255)};}
    };
    static constexpr Color white{255,255,255};
    static float saturate(float a){return std::clamp(a,0.f,1.f);}
    static float bell(float d){return 1.f/(1.f+d*d);}
    // Curves in normalized client coordinates. The same wave continues
    // through each surface, with a different optical offset near its rim.
    struct Light {
        float x,crest,curl,sweep,swell;
        explicit Light(float u):x(u),crest(.42f+.29f*std::cos(5.25f*u-.26f)),
            curl(.58f+.25f*std::sin(5.9f*u-1.24f)),
            sweep(.04f+.72f*u-.10f*std::sin(6.f*u)),
            swell(.87f-.105f*std::sin(7.f*u+.4f)){}
        Color at(float y)const{
            const float a=y-crest,b=y-curl,c=y-sweep;
            auto col=Color{160,233,247}.toward({201,178,249},x);
            col=col.toward({72,221,210},bell((x-.18f)*3.f)*bell((y-.72f)*2.1f));
            col=col.toward({75,127,236},.75f*bell(a*5.6f));
            col=col.toward({103,249,237},.82f*bell((b+.05f)*7.f));
            col=col.toward({109,161,245},.75f*bell((c-.08f)*8.f));
            col=col.toward({255,209,236},.75f*bell((x-.95f)*3.4f)*bell((y-.75f)*4.f));
            // Diffuse light on one side, narrow highlights on the other.
            float sheen=.17f+.46f*bell(a*(a>0?10.f:38.f))+.35f*bell(b*(b>0?42.f:12.f))
                +.39f*bell(c*(c>0?55.f:10.f))+.36f*bell((y-swell)*19.f);
            float rays=.34f*bell(a*147.f)+.18f*bell((b-.018f)*116.f)+.25f*bell((c+.012f)*106.f);
            return col.toward(white,std::min(.96f,sheen+rays));
        }
    };
    HDC surface_=nullptr;
    HBITMAP bitmap_=nullptr;
    HGDIOBJ old_=nullptr;
    DWORD* pixels_=nullptr;
    int w_=0,h_=0,dpi_=0,key_=-1,outputW_=0,outputH_=0;
    float unit_=1;
    int px(int v)const{return MulDiv(v,dpi_,96);}
    bool allocate(int dpi,int w,int h){
        if(dpi_==dpi&&surface_&&w==w_&&h==h_)return true;
        clear();
        dpi_=dpi;unit_=dpi/96.f;
        w_=w;h_=h;
        if(w_<=0||h_<=0||w_>4096||h_>4096)return false;
        BITMAPINFO info{};
        info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=w_;info.bmiHeader.biHeight=-h_;
        info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
        info.bmiHeader.biCompression=BI_RGB;
        void* bits=nullptr;
        surface_=CreateCompatibleDC(nullptr);
        if(surface_){
            bitmap_=CreateDIBSection(surface_,&info,DIB_RGB_COLORS,&bits,nullptr,0);
            if(bitmap_)old_=SelectObject(surface_,bitmap_);
        }
        if(!bits||!old_||old_==HGDI_ERROR){clear();return false;}
        pixels_=static_cast<DWORD*>(bits);
        return true;
    }
    // Sample a small, smooth color field. Reuse its scanlines horizontally
    // and vertically; no trig functions are evaluated during normal paints.
    static constexpr int cols=300,rows=234;
    std::unique_ptr<Color[]> field_;
    Color sample(float x,float y)const{
        float a=std::clamp(x*(cols/float(w_)),0.f,cols-.001f);
        float b=std::clamp(y*(rows/float(h_)),0.f,rows-.001f);
        auto p=field_.get()+int(b)*(cols+1)+int(a);
        float frac=a-int(a);
        return p[0].toward(p[1],frac).toward(p[cols+1].toward(p[cols+2],frac),b-int(b));
    }
    void paper(){
        Color row[cols+1];
        float step=cols/float(w_);
        for(int y=0;y<h_;++y){
            float v=y*(rows/float(h_));
            auto src=field_.get()+int(v)*(cols+1);
            for(int k=0;k<=cols;++k)row[k]=src[k].toward(src[k+cols+1],v-int(v));
            auto dst=pixels_+y*w_;
            for(int x=0;x<w_;++x){
                float u=x*step;
                dst[x]=row[int(u)].toward(row[int(u)+1],u-int(u)).pixel();
            }
        }
    }
public:
    enum class Material { Frost, Ink, Gauge, Bar };
    WindowGlass()=default;
    WindowGlass(const WindowGlass&)=delete;
    WindowGlass& operator=(const WindowGlass&)=delete;
    ~WindowGlass(){clear();}
    void clear(){
        if(surface_&&old_&&old_!=HGDI_ERROR)SelectObject(surface_,old_);
        if(bitmap_)DeleteObject(bitmap_);
        if(surface_)DeleteDC(surface_);
        surface_=nullptr;bitmap_=nullptr;old_=nullptr;pixels_=nullptr;
        field_.reset();
        w_=h_=dpi_=0;key_=-1;
    }
    void pane(int x,int y,int width,int height,int radius,Material material=Material::Frost){
        int x0=px(x),y0=px(y),x1=px(x+width),y1=px(y+height);
        const float w=float(x1-x0),h=float(y1-y0),r=std::min({radius*unit_,w*.5f,h*.5f});
        const bool ink=material==Material::Ink,gauge=material==Material::Gauge;
        const bool dark=ink||gauge,bar=material==Material::Bar;
        const float rim=(gauge?6.f:10.f)*unit_;
        const int feather=px(gauge?3:8);
        for(int j=std::max(0,y0-feather);j<std::min(h_,y1+feather);++j){
            float v=(j-y0+.5f)/h;
            float dy=std::min(j-y0,y1-1-j)+.5f,sy=v<.5f?1.f:-1.f;
            auto dst=pixels_+j*w_;
            for(int i=std::max(0,x0-feather);i<std::min(w_,x1+feather);++i){
                float u=(i-x0+.5f)/w;
                float dx=std::min(i-x0,x1-1-i)+.5f,sx=u<.5f?1.f:-1.f;
                float d=std::min(dx,dy),nx=dx<dy?sx:0.f,ny=dx<dy?0.f:sy;
                if(dx<r&&dy<r){
                    float a=r-dx,b=r-dy,len=std::sqrt(a*a+b*b);
                    d=r-len;nx=sx*a/len;ny=sy*b/len;
                }
                Color under=Color::from(dst[i]);
                if(d<=-.5f){
                    float shade=saturate(1.f+d/float(feather+1));
                    dst[i]=under.toward({25,54,100},shade*shade*(.07f+.12f*saturate(v))).pixel();
                    continue;
                }
                float t=saturate(1.f-d/rim),bevel=t*t;
                float edge=d/unit_;
                float diagonal=bell((u+.26f*v-.43f)*7.f);
                float light=ny*.8f+nx*.6f;
                float key=.45f+.55f*bell((u-.5f+.35f*ny)*4.f);
                Color glass;
                if(ink){
                    glass=under.toward({3,10,35},.85f-.05f*diagonal);
                    glass=glass.toward({4,60,78},.37f*(1.f-u));
                }else if(gauge){
                    glass=under.toward({180,226,255},.05f+.083f*(1.f-v)+.069f*diagonal);
                }else{
                    glass=under.toward(white,(bar?.51f:.57f)+.10f*(1.f-v)+.065f*diagonal);
                }
                if(t>0){
                    // A curved meniscus compresses and shifts the background
                    // at the perimeter. Keep the flat center legible.
                    auto bent=sample(i+nx*bevel*rim*3.3f,j+ny*bevel*rim*3.3f);
                    float spec=key*light*light;
                    float border=saturate(1.6f-edge)*(.24f+1.02f*spec);
                    float caustic=bell((edge-2.15f)*1.9f)*(.04f+.38f*spec);
                    glass=glass.toward(bent,bevel*(dark?.21f:.52f));
                    glass=glass.toward({34,81,154},bevel*(dark?.06f:.13f));
                    glass=glass.toward(white,saturate((border+caustic)*(dark?.74f:1.32f)));
                }
                dst[i]=under.toward(glass,saturate(d+.5f)).pixel();
            }
        }
    }
    template<class Compose> bool paint(HDC dc,int dpi,int w,int h,int key,Compose compose,bool resizing=false){
        // Only the decorative background can use a smaller backing store.
        // Recompute it at normal resolution when the border drag ends.
        int limit=resizing?720:1536;
        int longEdge=std::max(w,h);
        int scale=longEdge>limit?std::max(1,dpi*limit/longEdge):dpi;
        if(!allocate(scale,MulDiv(w,scale,dpi),MulDiv(h,scale,dpi)))return false;
        if(key_!=key||w!=outputW_||h!=outputH_){
            // The light field is scratch space for composing the backing.
            // Neither a sensor refresh nor a hover needs to retain it.
            field_.reset(new(std::nothrow) Color[(cols+1)*(rows+1)]);
            if(!field_)return false;
            for(int x=0;x<=cols;++x){
                Light light(float(x)/cols);
                for(int y=0;y<=rows;++y)field_[y*(cols+1)+x]=light.at(float(y)/rows);
            }
            GdiFlush();
            paper();
            compose(*this);
            field_.reset();
            key_=key;outputW_=w;outputH_=h;
        }
        if(w!=w_||h!=h_)
            return StretchBlt(dc,0,0,w,h,surface_,0,0,w_,h_,SRCCOPY)!=FALSE;
        return BitBlt(dc,0,0,w_,h_,surface_,0,0,SRCCOPY)!=FALSE;
    }
};
} // namespace fl
