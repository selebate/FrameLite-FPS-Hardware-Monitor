#pragma once
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>

namespace fl {
// The IDs are part of the INI format. Glass was originally a yes/no flag.
enum class Skin { Classic=0, Glass=1, Midnight=2, Terracotta=3 };
inline bool decodeSkin(std::string_view s,Skin& out,bool legacy=false){
    if(s.size()!=1||s[0]<'0'||s[0]>(legacy?'1':'3'))return false;
    out=Skin(s[0]-'0');
    return true;
}
struct HudStyle {
    int x=1000,y=0;        // Thousandths of the travel remaining on each axis.
    int size=13,transparency=26,inset=10;
    COLORREF value=RGB(245,249,252),label=RGB(178,201,214),background=RGB(13,23,34);
    Skin skin=Skin::Classic;

    bool operator==(const HudStyle& b) const {
        return x==b.x&&y==b.y&&size==b.size&&transparency==b.transparency&&inset==b.inset&&
               value==b.value&&label==b.label&&background==b.background&&skin==b.skin;
    }
    bool operator!=(const HudStyle& b) const {return !(*this==b);}

    int fontDpi(int baseDpi) const {return MulDiv(baseDpi,size,13);}
    POINT place(RECT bounds,int width,int height,int baseDpi) const {
        int pad=MulDiv(inset,baseDpi,96);
        return {Axis(bounds.left,bounds.right,width,pad).at(x),
                Axis(bounds.top,bounds.bottom,height,pad).at(y)};
    }
    void setPosition(RECT bounds,int width,int height,int baseDpi,POINT desiredTopLeft){
        int pad=MulDiv(inset,baseDpi,96);
        Axis(bounds.left,bounds.right,width,pad).set(x,desiredTopLeft.x);
        Axis(bounds.top,bounds.bottom,height,pad).set(y,desiredTopLeft.y);
    }

    std::string encode() const {
        return "\r\n[HUD]\r\nHudX="+std::to_string(x)+"\r\nHudY="+std::to_string(y)+
            "\r\nHudSize="+std::to_string(size)+"\r\nHudTransparency="+std::to_string(transparency)+
            "\r\nHudInset="+std::to_string(inset)+"\r\nHudValue="+hex(value)+
            "\r\nHudLabel="+hex(label)+"\r\nHudBackground="+hex(background)+
            "\r\nHudSkin="+std::to_string(int(skin))+"\r\n";
    }
    bool decodeLine(std::string_view row){
        if(row.substr(0,3)!="Hud")return false;
        if(row.back()=='\r')row.remove_suffix(1);
        const auto split=row.find('=');
        if(split==row.npos)return false;
        const auto key=row.substr(0,split),s=row.substr(split+1);
        if(key=="HudValue")return parseColor(s,value);
        if(key=="HudLabel")return parseColor(s,label);
        if(key=="HudBackground")return parseColor(s,background);
        if(key=="HudSkin"||key=="HudGlass")return decodeSkin(s,skin,key=="HudGlass");
        if(s.empty()||s.size()>4)return false;
        int n=0;
        for(char c:s){
            if(c<'0'||c>'9')return false;
            n=n*10+(c-'0');
        }
        if(key=="HudX"&&n<=1000)x=n;
        else if(key=="HudY"&&n<=1000)y=n;
        else if(key=="HudSize"&&n>=10&&n<=24)size=n;
        else if(key=="HudTransparency"&&n<=100)transparency=n;
        else if(key=="HudInset"&&n<=48)inset=n;
        else return false;
        return true;
    }
private:
    // Work in physical screen coordinates. Negative monitor origins are valid.
    // Clamp the two margins together when the HUD nearly fills the monitor.
    struct Axis {
        int64_t start,travel;
        Axis(LONG begin,LONG end,int extent,int pad){
            auto free=std::max<int64_t>(0,int64_t(end)-begin-std::max(0,extent));
            auto margin=std::clamp<int64_t>(pad,0,free/2);
            start=begin+margin;
            travel=free-2*margin;
        }
        LONG at(int pos) const {
            return LONG(start+(travel*std::clamp(pos,0,1000)+500)/1000);
        }
        void set(int& pos,LONG desired) const {
            // A fixed axis must not lose its stored anchor on a small monitor.
            if(!travel)return;
            auto delta=std::clamp<int64_t>(desired-start,0,travel);
            pos=int((delta*1000+travel/2)/travel);
        }
    };
    static std::string hex(COLORREF c){
        constexpr char digits[]="0123456789ABCDEF";
        std::string result;
        for(BYTE b:{GetRValue(c),GetGValue(c),GetBValue(c)}){
            result+=digits[b>>4];
            result+=digits[b&15];
        }
        return result;
    }
    static bool parseColor(std::string_view s,COLORREF& out){
        if(s.size()!=6)return false;
        unsigned n=0;
        for(char c:s){
            n<<=4;
            if(c>='0'&&c<='9')n+=c-'0';
            else if(c>='A'&&c<='F')n+=c-'A'+10;
            else if(c>='a'&&c<='f')n+=c-'a'+10;
            else return false;
        }
        out=RGB(n>>16,n>>8,n);
        return true;
    }
};
} // namespace fl
