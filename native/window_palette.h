#pragma once
#include "hud_style.h"

namespace fl {
// Named UI colors keep native EDIT controls, GDI paint and the skin gallery
// in sync. Never recolor user-specified HUD swatches or sampled pixels.
struct WindowPalette {
    COLORREF bg=RGB(255,255,255),dark=RGB(15,29,47),panel=RGB(237,243,248),
        canvas=RGB(245,248,251),line=RGB(214,225,235),muted=RGB(84,105,128),ink=RGB(22,37,54),
        mint=RGB(88,229,191),blue=RGB(146,198,255),amber=RGB(255,202,121),
        accent=RGB(0,115,98),danger=RGB(183,63,54),pale=RGB(222,246,239),
        soft=RGB(169,191,208),gridLine=RGB(49,69,85),
        warning=RGB(156,90,12),warningBg=RGB(255,244,224),dangerBg=RGB(255,241,239),
        shadow=RGB(232,238,244),offTrack=RGB(163,178,194),disabled=RGB(135,150,166),
        actionHot=RGB(0,97,78),actionEnd=RGB(0,140,118),onAccent=RGB(255,255,255),
        chartLeft=RGB(13,38,50),chartRight=RGB(19,29,51),tileBase=RGB(24,40,60),
        plotFill=RGB(18,65,76),plotEdge=RGB(30,111,112);
    bool custom=false,night=false;
    static constexpr COLORREF onDark=RGB(255,255,255);
    static WindowPalette forSkin(Skin skin){
        WindowPalette p;
        if(skin==Skin::Midnight){
            p.custom=p.night=true;
            p.canvas=RGB(12,19,34);p.bg=RGB(22,33,54);p.panel=RGB(33,48,74);
            p.ink=RGB(235,243,255);p.muted=RGB(165,186,214);p.line=RGB(51,69,96);
            p.accent=RGB(116,197,255);p.pale=RGB(29,63,95);p.onAccent=RGB(7,29,54);
            p.actionHot=RGB(157,224,255);p.actionEnd=RGB(153,166,255);
            p.warning=RGB(255,208,140);p.warningBg=RGB(66,48,37);
            p.danger=RGB(255,162,180);p.dangerBg=RGB(68,34,54);
            p.shadow=RGB(7,12,26);p.offTrack=RGB(83,104,133);p.disabled=RGB(125,145,172);
            p.chartLeft=RGB(18,46,76);p.chartRight=RGB(30,32,67);p.tileBase=RGB(27,45,77);
            p.mint=RGB(108,222,255);p.blue=RGB(184,177,255);p.amber=RGB(255,193,137);
            p.soft=RGB(176,199,229);p.gridLine=RGB(54,77,111);
            p.plotFill=RGB(25,65,106);p.plotEdge=RGB(50,125,174);
        }else if(skin==Skin::Terracotta){
            p.custom=true;
            p.canvas=RGB(248,242,232);p.bg=RGB(255,252,246);p.panel=RGB(243,231,215);
            p.ink=RGB(65,42,36);p.muted=RGB(115,87,74);p.line=RGB(226,208,188);
            p.accent=RGB(161,63,33);p.pale=RGB(253,225,201);
            p.actionHot=RGB(135,49,22);p.actionEnd=RGB(192,85,37);
            p.warning=RGB(133,77,19);p.warningBg=RGB(253,232,183);
            p.danger=RGB(169,44,60);p.dangerBg=RGB(252,228,222);
            p.shadow=RGB(235,222,205);p.offTrack=RGB(182,161,146);p.disabled=RGB(154,132,118);
            p.chartLeft=RGB(68,39,34);p.chartRight=RGB(44,33,42);p.tileBase=RGB(73,47,43);
            p.mint=RGB(255,171,109);p.blue=RGB(165,219,207);p.amber=RGB(255,220,138);
            p.soft=RGB(231,198,177);p.gridLine=RGB(104,75,67);
            p.plotFill=RGB(104,57,40);p.plotEdge=RGB(178,101,62);
        }
        return p;
    }
};
} // namespace fl
