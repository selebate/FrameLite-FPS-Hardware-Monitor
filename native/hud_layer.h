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
    // Rebuild this only after resizing or changing the background style.
    void makePlate(const HudStyle& style,int dpi){
        if(fade_==style.transparency&&background_==style.background&&dpi_==dpi)return;
        fade_=style.transparency;background_=style.background;dpi_=dpi;
        plate_.resize(size_t(width_)*height_);
        const int a=MulDiv(100-fade_,255,100);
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
