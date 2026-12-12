#pragma once
#include <windows.h>
#include <cstdint>

namespace fl {
// The overlay belongs to the capture, not to the app the user switches to.
// Only a window of the selected process can update the display anchor.
class OverlayTarget {
    HWND game_=nullptr,focus_=nullptr;
    HMONITOR screen_=nullptr;
    RECT lastArea_{};
    bool searched_=false;

    // A manual selection can start while the dashboard is in front. Resolve
    // its game window once, without enumerating the desktop on every tick.
    struct Search {
        DWORD pid;
        HWND best=nullptr;
        int64_t area=-1;
        static BOOL CALLBACK visit(HWND h,LPARAM arg){
            auto& search=*reinterpret_cast<Search*>(arg);
            DWORD pid=0;
            GetWindowThreadProcessId(h,&pid);
            if(pid!=search.pid||!IsWindowVisible(h))return TRUE;
            RECT r{};
            if(!GetWindowRect(h,&r))return TRUE;
            int64_t area=int64_t(r.right-r.left)*(r.bottom-r.top);
            if(area>search.area){search.area=area;search.best=h;}
            return TRUE;
        }
    };
public:
    bool changed=true;
    static bool allowed(bool master,bool foreground,bool keep,bool active,bool metrics){
        return master&&active&&metrics&&(foreground||keep);
    }
    void observe(DWORD pid,HWND fg,bool inGame,bool keep){
        if(focus_!=fg){focus_=fg;changed=true;}
        if(inGame)game_=fg;
        else if(!keep)return;
        if(!game_&&!searched_&&pid){
            searched_=true;
            Search search{pid};
            EnumWindows(Search::visit,reinterpret_cast<LPARAM>(&search));
            game_=search.best;
        }
        if(!game_)return;
        if(!inGame){
            DWORD owner=0;
            GetWindowThreadProcessId(game_,&owner);
            if(owner!=pid){game_=nullptr;return;}
        }
        // Never replace a valid anchor with the minimized window's parking
        // coordinates. A minimized first selection uses its restore monitor.
        if(screen_&&(IsIconic(game_)||!IsWindowVisible(game_)))return;
        auto screen=MonitorFromWindow(game_,MONITOR_DEFAULTTONEAREST);
        if(screen&&screen!=screen_){screen_=screen;changed=true;}
    }
    HMONITOR display(MONITORINFO& info){
        if(!screen_||!GetMonitorInfoW(screen_,&info)){
            // The old display may have been unplugged while the game was minimized.
            if(IsRectEmpty(&lastArea_))return nullptr;
            auto fallback=MonitorFromRect(&lastArea_,MONITOR_DEFAULTTONEAREST);
            if(!fallback||!GetMonitorInfoW(fallback,&info))return nullptr;
            screen_=fallback;changed=true;
        }
        lastArea_=info.rcMonitor;
        return screen_;
    }
    HWND game()const{return game_;}
};
} // namespace fl
