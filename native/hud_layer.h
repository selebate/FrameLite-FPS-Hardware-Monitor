#pragma once
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>
#include "hud_style.h"

namespace fl {
// A top-down mask DIB doubles as the final premultiplied BGRA surface.
// GDI paints grayscale glyph coverage in three independent channels. Only
// the plate is translucent. Foreground colors, including pure black, are
// applied after rasterization and never used as transparency keys.
class HudLayer {
    HDC dc_=nullptr;
    HBITMAP bitmap_=nullptr;
    HGDIOBJ old_=nullptr;
    DWORD* bits_=nullptr;
    int width_=0,height_=0,dpi_=0;
    COLORREF background_=CLR_INVALID;
    int fade_=-1;
    Skin skin_=Skin::Classic;
    std::vector<DWORD> plate_;
    static unsigned scale(unsigned v,unsigned a){return (v*a+127)/255;}
    static DWORD rgba(unsigned r,unsigned g,unsigned b,unsigned a){
        return (a<<24)|(r<<16)|(g<<8)|b;
    }
    static DWORD over(DWORD dst,COLORREF src,unsigned a){
        const unsigned keep=255-a;
        return rgba(scale((dst>>16)&255,keep)+scale(GetRValue(src),a),
                    scale((dst>>8)&255,keep)+scale(GetGValue(src),a),
                    scale(dst&255,keep)+scale(GetBValue(src),a),
                    a+scale(dst>>24,keep));
    }
    bool allocate(int w,int h){
        if(dc_&&w==width_&&h==height_)return true;
        release();
        if(w<1||h<1||w>8192||h>8192)return false;
        dc_=CreateCompatibleDC(nullptr);
        if(!dc_)return false;
        BITMAPINFO bi{};
        bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth=w;bi.bmiHeader.biHeight=-h;
        bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;bi.bmiHeader.biCompression=BI_RGB;
        void* raw=nullptr;
        bitmap_=CreateDIBSection(dc_,&bi,DIB_RGB_COLORS,&raw,nullptr,0);
        if(!bitmap_){release();return false;}
        old_=SelectObject(dc_,bitmap_);
        if(!old_||old_==HGDI_ERROR){release();return false;}
        width_=w;height_=h;bits_=static_cast<DWORD*>(raw);
        return true;
    }
    // Shade a rounded lens against analytic studio lights. Only the cached
    // plate changes; text and the actual desktop behind the window are never
    // sampled. The opacity slider controls reflections as well as the tint.
    void makeGlass(int opacity){
        if(!opacity){std::fill(plate_.begin(),plate_.end(),0);return;}
        const float unit=std::max(1.f,dpi_/96.f);
        const float radius=std::min({16.f*unit,width_*.4f,height_*.48f});
        const float bevel=std::min(9.f*unit,radius*.52f);
        const float red=GetRValue(background_),green=GetGValue(background_),blue=GetBValue(background_);
        auto bell=[](float x){return 1.f/(1.f+x*x);};
        for(int y=0;y<height_;++y){
            const float v=(y+.5f)/height_;
            const float dy=std::min(y,height_-1-y)+.5f;
            const float sy=v<.5f?1.f:-1.f;
            auto* row=plate_.data()+size_t(y)*width_;
            for(int x=0;x<width_;++x){
                const float u=(x+.5f)/width_;
                const float dx=std::min(x,width_-1-x)+.5f;
                const float sx=u<.5f?1.f:-1.f;
                // Distance and outward normal on straight edges and arcs.
                float edge=std::min(dx,dy),nx=dx<dy?sx:0.f,ny=dx<dy?0.f:sy;
                if(dx<radius&&dy<radius){
                    float a=radius-dx,b=radius-dy,len=std::sqrt(a*a+b*b);
                    edge=radius-len;nx=sx*a/len;ny=sy*b/len;
                }
                if(edge<=-.5f){row[x]=0;continue;}
                const int alpha=int(opacity*std::clamp(edge+.5f,0.f,1.f)+.5f);
                float t=std::clamp(1.f-edge/bevel,0.f,1.f);
                float tilt=t*t;
                float light=.6f*nx+.8f*ny;
                // Bend the reflected light across the bevel. Opposing
                // highlights give the surface depth without changing size.
                float a=u+.09f*tilt*nx,b=v+.11f*tilt*ny;
                float ice=bell((a-.18f+.31f*b)*3.1f)*bell(b*1.8f);
                float indigo=bell((a-.85f+.24f*b)*3.6f)*bell((1.f-b)*1.6f);
                float glint=bell((a-.33f+.42f*b)*14.f);
                float focus=bell((a-.5f+.38f*ny)*5.f);
                float echo=bell((a-.5f-.28f*ny)*12.f);
                float key=light*light*(.14f+1.04f*focus+.64f*echo);
                float d=edge/unit;
                float rim=std::clamp(1.52f-d,0.f,1.f)*(.13f+key);
                float caustic=bell((d-1.25f-2.15f*echo)*1.6f)*(.035f+.28f*key+.09f*echo);
                float sheen=.014f+.061f*(1.f-v)*(1.f-v)+.058f*glint+
                            tilt*(.064f+.1f*focus+.063f*echo);
                float reflection=std::min(1.f,rim+caustic+sheen);
                auto channel=[&](float base,float hue,float specular){
                    float toned=base*(.94f-.32f*t)+hue;
                    int c=int(toned+(specular-toned)*reflection+.5f);
                    return scale(std::clamp(c,0,255),alpha);
                };
                row[x]=rgba(channel(red,5*ice+19*indigo,196.f+55*rim),
                            channel(green,30*ice+10*indigo+18*tilt,243.f+9*rim),
                            channel(blue,42*ice+38*indigo+45*tilt,255.f),alpha);
            }
        }
    }
    // Matte skins share the user's base color, foreground and opacity.
    // Midnight has a cool top edge, Terracotta a warm, rounded double rim.
    // Only this cached background is shaded. Live glyphs use the same masks.
    void makeMatte(int opacity){
        if(!opacity){std::fill(plate_.begin(),plate_.end(),0);return;}
        const bool night=skin_==Skin::Midnight;
        const float unit=std::max(.5f,dpi_/96.f);
        const float radius=std::min({(night?8.f:13.f)*unit,width_*.42f,height_*.46f});
        const COLORREF tint=night?RGB(37,68,155):RGB(151,64,31);
        const COLORREF trim=night?RGB(96,203,255):RGB(255,189,119);
        for(int y=0;y<height_;++y){
            float v=(y+.5f)/height_,dy=std::min(y,height_-1-y)+.5f;
            auto* row=plate_.data()+size_t(y)*width_;
            for(int x=0;x<width_;++x){
                float u=(x+.5f)/width_,dx=std::min(x,width_-1-x)+.5f;
                float edge=std::min(dx,dy);
                if(dx<radius&&dy<radius){
                    float a=radius-dx,b=radius-dy;
                    edge=radius-std::sqrt(a*a+b*b);
                }
                if(edge<=-.5f){row[x]=0;continue;}
                int alpha=int(opacity*std::clamp(edge+.5f,0.f,1.f)+.5f);
                float d=edge/unit;
                float tone=night?.18f+.26f*(1.f-u)*(1.f-v):.22f+.18f*(1.f-v)+.07f*u;
                float rim=std::clamp(1.5f-d,0.f,1.f)*(night?.1f+.69f*(1.f-v)*(1.f-u):.55f);
                if(!night)rim+=.18f*std::max(0.f,1.f-std::abs(d-2.5f));
                auto channel=[&](float base,float dye,float light){
                    auto tinted=base+tone*(dye-base);
                    return scale(unsigned(tinted+rim*(light-tinted)+.5f),alpha);
                };
                row[x]=rgba(channel(GetRValue(background_),GetRValue(tint),GetRValue(trim)),
                            channel(GetGValue(background_),GetGValue(tint),GetGValue(trim)),
                            channel(GetBValue(background_),GetBValue(tint),GetBValue(trim)),alpha);
            }
        }
    }
    // Rebuild this only after resizing or changing the background style.
    void makePlate(const HudStyle& style,int dpi){
        if(fade_==style.transparency&&background_==style.background&&dpi_==dpi&&skin_==style.skin)return;
        fade_=style.transparency;background_=style.background;dpi_=dpi;skin_=style.skin;
        plate_.resize(size_t(width_)*height_);
        const int a=MulDiv(100-fade_,255,100);
        if(skin_==Skin::Glass){makeGlass(a);return;}
        if(skin_!=Skin::Classic){makeMatte(a);return;}
        const float r=std::min({7.0f*dpi/96,width_*.5f,height_*.5f});
        for(int y=0;y<height_;++y){
            int shade=8*(height_-y)/height_;
            float v=std::min(y,height_-1-y)+.5f;
            for(int x=0;x<width_;++x){
                float u=std::min(x,width_-1-x)+.5f;
                float edge=std::min(u,v);
                if(u<r&&v<r)edge=r-std::sqrt((r-u)*(r-u)+(r-v)*(r-v));
                int coverage=int(a*std::clamp(edge+.5f,0.f,1.f)+.5f);
                int glaze=shade+int(29*std::clamp(1.5f-edge,0.f,1.f));
                auto tint=[&](int c){return scale(c+(255-c)*glaze/255,coverage);};
                plate_[size_t(y)*width_+x]=rgba(tint(GetRValue(background_)),tint(GetGValue(background_)),
                    tint(GetBValue(background_)),coverage);
            }
        }
    }
public:
    static constexpr COLORREF valueMask=RGB(255,0,0), labelMask=RGB(0,255,0), mutedMask=RGB(0,0,255);
    HudLayer()=default;
    HudLayer(const HudLayer&)=delete;
    HudLayer& operator=(const HudLayer&)=delete;
    ~HudLayer(){release();}
    void release(){
        if(old_&&old_!=HGDI_ERROR)SelectObject(dc_,old_);
        if(bitmap_)DeleteObject(bitmap_);
        if(dc_)DeleteDC(dc_);
        bitmap_=nullptr;old_=nullptr;dc_=nullptr;bits_=nullptr;
        width_=height_=dpi_=0;fade_=-1;
        std::vector<DWORD>().swap(plate_);
    }
    int width()const{return width_;}
    int height()const{return height_;}
    const DWORD* pixels()const{return bits_;}
    // Used by the skin menu only. A soft, premultiplied shadow follows
    // the rounded card, including where it overlaps the dark chart.
    bool makeShadow(int w,int h,int dpi){
        int margin=MulDiv(12,dpi,96);
        if(!allocate(w+2*margin,h+2*margin))return false;
        GdiFlush();
        fade_=-1;
        float r=15.f*dpi/96.f;
        for(int y=0;y<height_;++y){
            float dy=std::max(0.f,r+margin-.5f-std::min(y,height_-1-y));
            for(int x=0;x<width_;++x){
                float dx=std::max(0.f,r+margin-.5f-std::min(x,width_-1-x));
                float t=std::clamp(1.f+(r-std::sqrt(dx*dx+dy*dy))/std::max(1,margin),0.f,1.f);
                auto a=unsigned(57*t*t);
                bits_[size_t(y)*width_+x]=rgba(scale(9,a),scale(27,a),scale(52,a),a);
            }
        }
        return true;
    }
    HDC begin(int w,int h,const HudStyle& style,int dpi){
        if(!allocate(w,h))return nullptr;
        makePlate(style,dpi);
        PatBlt(dc_,0,0,width_,height_,BLACKNESS);
        SetBkMode(dc_,TRANSPARENT);
        return dc_;
    }
    // The reorder editor uses a larger interaction grid over the same plate.
    void previewPlate(HDC dst,RECT area,const HudStyle& s,int dpi){
        if(!allocate(area.right-area.left,area.bottom-area.top))return;
        makePlate(s,dpi);
        GdiFlush();
        std::copy(plate_.begin(),plate_.end(),bits_);
        blit(dst,area.left,area.top);
    }
    void finish(const HudStyle& s){
        GdiFlush();
        // Traverse bottom-up so the still-unconverted row above can supply
        // a one-pixel contrast shadow on transparent and very light scenes.
        const int shift=std::max(1,MulDiv(1,dpi_,96));
        const int shadow=36+s.transparency;
        const int shadowStride=width_*shift;
        for(int y=height_-1;y>=0;--y){
            auto* row=bits_+y*width_;
            const DWORD* above=y>=shift?row-shadowStride:nullptr;
            const auto* plate=plate_.data()+y*width_;
            for(int x=0;x<width_;){
                // Skip blank spans even on rows pierced by column dividers.
                // Both masks must be empty to preserve the text's lower edge.
                if(x+4<=width_){
                    auto covered=[x](const DWORD* p){return p[x]|p[x+1]|p[x+2]|p[x+3];};
                    if(!covered(row)&&(!above||!covered(above))){
                        std::memcpy(row+x,plate+x,4*sizeof(DWORD));
                        x+=4;
                        continue;
                    }
                }
                DWORD mask=row[x]&0xffffffu,base=plate[x];
                DWORD m=above?above[x]&0xffffffu:0;
                if(m)base=over(base,RGB(0,0,0),scale(std::max({m&255,(m>>8)&255,m>>16}),shadow));
                if(auto a=mask&255)base=over(base,s.label,scale(a,225));
                if(auto a=(mask>>8)&255)base=over(base,s.label,a);
                if(auto a=mask>>16)base=over(base,s.value,a);
                row[x++]=base;
            }
        }
    }
    bool show(HWND h,POINT at)const{
        if(!dc_)return false;
        POINT zero{};SIZE size{width_,height_};
        BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
        return UpdateLayeredWindow(h,nullptr,&at,&size,dc_,&zero,0,&blend,ULW_ALPHA)!=FALSE;
    }
    void blit(HDC dst,int x,int y)const{
        BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
        if(dc_)AlphaBlend(dst,x,y,width_,height_,dc_,0,0,width_,height_,blend);
    }
    // A wide row can be inspected without rasterizing a second set of glyphs.
    void preview(HDC dst,RECT target,int from=0,int span=0)const{
        if(!dc_)return;
        BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
        AlphaBlend(dst,target.left,target.top,target.right-target.left,target.bottom-target.top,
                   dc_,from,0,span?span:width_,height_,blend);
    }
};
} // namespace fl
