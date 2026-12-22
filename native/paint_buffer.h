#pragma once
#include "view.h"

namespace fl {
// One reusable strip instead of a full-window backing store. A strip is
// completely painted offscreen before copying it with WS_CLIPCHILDREN.
class PaintBuffer {
    HDC dc_=nullptr;
    HBITMAP bitmap_=nullptr;
    HGDIOBJ original_=nullptr;
    int w_=0,h_=0,rows_=0;
#ifdef FRAMELITE_TEST
    // Only the regression fixture needs every previously presented pixel.
    std::vector<DWORD> history_;
#endif
    DWORD* pixels_=nullptr;

    bool create(HDC target,int w,int h,int rows){
        release();
        if(w<=0||h<=0)return false;
        dc_=CreateCompatibleDC(target);
        if(!dc_)return false;
        BITMAPINFO info{};
        info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=w;
        info.bmiHeader.biHeight=-rows;
        info.bmiHeader.biPlanes=1;
        info.bmiHeader.biBitCount=32;
        info.bmiHeader.biCompression=BI_RGB;
        void* bits=nullptr;
        bitmap_=CreateDIBSection(target,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        if(!bitmap_){release();return false;}
        original_=SelectObject(dc_,bitmap_);
        if(!original_||original_==HGDI_ERROR){original_=nullptr;release();return false;}
        w_=w;h_=h;rows_=rows;pixels_=static_cast<DWORD*>(bits);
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
        original_=nullptr;bitmap_=nullptr;dc_=nullptr;pixels_=nullptr;w_=h_=rows_=0;
#ifdef FRAMELITE_TEST
        std::vector<DWORD>().swap(history_);
#endif
    }
    void present(HWND window,HDC target,const RECT& dirty,View& view,const Model& model,bool hud){
        RECT client{},copy{};
        if(!GetClientRect(window,&client)||!IntersectRect(&copy,&dirty,&client))return;
        const bool rebuild=!dc_||w_!=client.right||h_!=client.bottom;
        // Around 2.5 MiB even at 4K. Keep ordinary controls and most dirty
        // rectangles in a single pass. No allocations on mouse movements.
        constexpr int budget=640*1024;
        const int rows=std::min(int(client.bottom),std::max(128,budget/int(client.right)));
        if(rebuild&&!create(target,client.right,client.bottom,rows)){
            view.paint(target,model,hud);
            return;
        }
#ifdef FRAMELITE_TEST
        if(rebuild)history_.resize(size_t(w_)*h_);
#endif
        const int width=copy.right-copy.left;
        for(int top=copy.top;top<copy.bottom;){
            int height=std::min(rows_,int(copy.bottom)-top);
            // Keep a whole chart or device panel together when it fits.
            // Splitting either area would repeat its clipped drawing work.
            if(top+height<copy.bottom&&!hud&&model.tab()==Home){
                auto d=model.page.dashboard();
                int cut=view.s(model.page.divider()),end=view.s(d.y+d.h);
                if(top<cut&&cut<=top+height&&end-cut<=rows_)height=cut-top;
                else if(top<end&&end<=top+height&&copy.bottom-end<=rows_)height=end-top;
            }
            const int saved=SaveDC(dc_);
            if(!saved){view.paint(target,model,hud);return;}
            SetViewportOrgEx(dc_,0,-top,nullptr);
            IntersectClipRect(dc_,copy.left,top,copy.right,top+height);
            view.paint(dc_,model,hud);
            RestoreDC(dc_,saved);
            if(!BitBlt(target,copy.left,top,width,height,dc_,copy.left,0,SRCCOPY)){
                view.paint(target,model,hud);
                return;
            }
#ifdef FRAMELITE_TEST
            GdiFlush();
            for(int i=0;i<height;++i)std::copy_n(pixels_+size_t(i)*w_+copy.left,width,
                                    history_.data()+size_t(top+i)*w_+copy.left);
#endif
            top+=height;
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
        if(history_.empty()||!reference.create(dc_,w_,h_,h_))return -1;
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
            if(((history_[pos]^reference.pixels_[pos])&0xffffffu)==0)continue;
            if(!PtInRect(&excluded[0],{x,y})&&!PtInRect(&excluded[1],{x,y}))++count;
        }
        return count;
    }
#endif
};
} // namespace fl
