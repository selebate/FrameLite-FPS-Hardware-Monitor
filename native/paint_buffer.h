#pragma once
#include "view.h"

namespace fl {
// A retained GDI surface for each window. A normal paint has one visible
// operation, the final copy. WS_CLIPCHILDREN stays in effect on the target.
class PaintBuffer {
    HDC dc_=nullptr;
    HBITMAP bitmap_=nullptr;
    HGDIOBJ original_=nullptr;
    int w_=0,h_=0;
    DWORD* pixels_=nullptr;

    bool create(HDC target,int w,int h){
        release();
        if(w<=0||h<=0)return false;
        dc_=CreateCompatibleDC(target);
        if(!dc_)return false;
        BITMAPINFO info{};
        info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=w;
        info.bmiHeader.biHeight=-h;
        info.bmiHeader.biPlanes=1;
        info.bmiHeader.biBitCount=32;
        info.bmiHeader.biCompression=BI_RGB;
        void* bits=nullptr;
        bitmap_=CreateDIBSection(target,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        if(!bitmap_){release();return false;}
        original_=SelectObject(dc_,bitmap_);
        if(!original_||original_==HGDI_ERROR){original_=nullptr;release();return false;}
        w_=w;h_=h;pixels_=static_cast<DWORD*>(bits);
        return true;
    }

public:
    PaintBuffer()=default;
    PaintBuffer(const PaintBuffer&)=delete;
    PaintBuffer& operator=(const PaintBuffer&)=delete;
    ~PaintBuffer(){release();}
    void release(){
        if(original_)SelectObject(dc_,original_);
        if(bitmap_)DeleteObject(bitmap_);
        if(dc_)DeleteDC(dc_);
        original_=nullptr;bitmap_=nullptr;dc_=nullptr;pixels_=nullptr;w_=h_=0;
    }
    void present(HWND window,HDC target,const RECT& dirty,View& view,const Model& model,bool hud){
        RECT client{},copy{};
        if(!GetClientRect(window,&client)||!IntersectRect(&copy,&dirty,&client))return;
        const bool rebuild=!dc_||w_!=client.right||h_!=client.bottom;
        if(rebuild&&!create(target,client.right,client.bottom)){
            view.paint(target,model,hud);
            return;
        }
        // Reinitialize the entire surface on creation. Subsequent updates can
        // be as small as one row, even at non-integral display scales.
        const auto& draw=rebuild?client:copy;
        const int saved=SaveDC(dc_);
        if(saved)IntersectClipRect(dc_,draw.left,draw.top,draw.right,draw.bottom);
        view.paint(dc_,model,hud);
        if(saved)RestoreDC(dc_,saved);
        if(!BitBlt(target,copy.left,copy.top,copy.right-copy.left,copy.bottom-copy.top,
                   dc_,copy.left,copy.top,SRCCOPY)){
            view.paint(target,model,hud);
            return;
        }
#ifdef FRAMELITE_TEST
        ++copies;
        if(EqualRect(&copy,&client))++full;
#endif
    }
#ifdef FRAMELITE_TEST
    unsigned copies=0,full=0;
    // In tests compare the actual retained pixels against a fresh, full
    // redraw of this same model. Native EDIT windows have separate surfaces.
    LRESULT differences(View& view,const Model& model,const HWND (&edits)[2]){
        PaintBuffer reference;
        if(!pixels_||!reference.create(dc_,w_,h_))return -1;
        view.paint(reference.dc_,model,false);
        GdiFlush();
        RECT excluded[2]{};
        for(int i=0;i<2;++i)if(edits[i]&&IsWindowVisible(edits[i])){
            GetWindowRect(edits[i],&excluded[i]);
            MapWindowPoints(nullptr,GetParent(edits[i]),reinterpret_cast<POINT*>(&excluded[i]),2);
        }
        LRESULT count=0;
        for(int y=0;y<h_;++y)for(int x=0;x<w_;++x){
            auto pos=static_cast<size_t>(y)*w_+x;
            if(((pixels_[pos]^reference.pixels_[pos])&0xffffffu)==0)continue;
            if(!PtInRect(&excluded[0],{x,y})&&!PtInRect(&excluded[1],{x,y}))++count;
        }
        return count;
    }
#endif
};
} // namespace fl
