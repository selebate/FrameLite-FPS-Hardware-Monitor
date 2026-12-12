#pragma once
// Test build only. Draw the two in-process views into a bitmap, never read
// pixels from the desktop or from an unrelated window.
#include "view.h"
namespace fl {
inline bool saveTestView(const wchar_t* name,View& view,const Model& m,bool hud){
    wchar_t path[32768]{};
    DWORD n=GetModuleFileNameW(nullptr,path,_countof(path));
    if(!n||n>=_countof(path))return false;
    Text file(path,n);file.resize(file.find_last_of(L'\\')+1);file+=name;
    int w=view.s(hud?m.prefs.hudWidth():m.page.w),h=view.s(hud?m.prefs.hudHeight():m.pageHeight());
    if(w<=0||h<=0||w>4096||h>4096)return false;
    HDC mem=CreateCompatibleDC(nullptr);
    if(!mem)return false;
    BITMAPINFO bi{};
    bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth=w;bi.bmiHeader.biHeight=h;
    bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;
    bi.bmiHeader.biSizeImage=DWORD(w*h*4);
    void* pixels=nullptr;
    auto bmp=CreateDIBSection(mem,&bi,DIB_RGB_COLORS,&pixels,nullptr,0);
    if(!bmp){DeleteDC(mem);return false;}
    auto old=SelectObject(mem,bmp);
    view.paint(mem,m,hud);
    GdiFlush();
    BITMAPFILEHEADER hdr{};
    hdr.bfType=0x4d42;
    hdr.bfOffBits=sizeof(hdr)+sizeof(BITMAPINFOHEADER);
    hdr.bfSize=hdr.bfOffBits+bi.bmiHeader.biSizeImage;
    FILE* output=nullptr;bool ok=false;
    if(!_wfopen_s(&output,file.c_str(),L"wb")&&output){
        ok=fwrite(&hdr,sizeof(hdr),1,output)==1&&fwrite(&bi.bmiHeader,sizeof(BITMAPINFOHEADER),1,output)==1&&
           fwrite(pixels,bi.bmiHeader.biSizeImage,1,output)==1;
        fclose(output);
    }
    SelectObject(mem,old);DeleteObject(bmp);DeleteDC(mem);
    return ok;
}
}
