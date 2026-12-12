#pragma once
#include <windows.h>
#include <cwchar>
#include <string>

namespace fl {
enum class Language { Chinese, English };

// Only the UI thread renders text. Neither sampling nor the CSV writer uses
// translated labels or changes the numeric locale.
inline Language uiLanguage=Language::Chinese;
inline void setLanguage(Language value){uiLanguage=value;}
inline bool english(){return uiLanguage==Language::English;}
inline const wchar_t* tr(const wchar_t* zh,const wchar_t* en){return english()?en:zh;}
inline Language languageFor(LANGID id){
    return PRIMARYLANGID(id)==LANG_CHINESE?Language::Chinese:Language::English;
}
inline Language defaultLanguage(){return languageFor(GetUserDefaultUILanguage());}
inline const wchar_t* windowTitle(){
    return tr(L"FrameLite · 游戏帧率与硬件监控",L"FrameLite · Game FPS & Hardware Monitor");
}
inline const wchar_t* searchCue(){return tr(L"搜索指标",L"Search metrics");}

// Long-lived capture states must change language too, even while a game is
// paused. Keep both literals and the numeric arguments until the next paint.
struct Notice {
    const wchar_t* zh=L"";
    const wchar_t* en=L"";
    DWORD first=0,second=0;
    bool empty()const{return !*zh;}
    explicit operator bool()const{return !empty();}
    bool operator!=(const Notice& n)const{
        return zh!=n.zh||en!=n.en||first!=n.first||second!=n.second;
    }
    std::wstring text()const{
        auto s=tr(zh,en);
        if(!first&&!second)return s;
        wchar_t buffer[384]{};
        swprintf_s(buffer,s,first,second);
        return buffer;
    }
};
} // namespace fl
