#pragma once
#include "game_target.h"

namespace fl {

// A single launch hint, never a replacement for the OS foreground window.
// The same checks run again before promoting a stream of confirmed frames.
struct LaunchHint {
    GameWindow game{};
    ULONGLONG expires=0;
    void begin(GameWindow candidate,ULONGLONG now){
        game=candidate;
        expires=now+10000;
    }
    static bool desktop(GameWindow fg){
        if(!fg||fg.pid==GetCurrentProcessId()||fg.hwnd==GetShellWindow())return true;
        wchar_t cls[80]{};
        if(!GetClassNameW(fg.hwnd,cls,_countof(cls)))return false;
        static constexpr target_detail::Name shell[]={
            L"WorkerW",L"Progman",L"Shell_TrayWnd",L"Shell_SecondaryTrayWnd",L"CabinetWClass",L"ExploreWClass"
        };
        return target_detail::listed(cls,shell);
    }
    template<class Validate>
    GameWindow select(GameWindow fg,bool eligible,bool shell,DWORD active,DWORD blocked,ULONGLONG now,Validate validate){
        if(active||now>=expires||game.pid==blocked)game={};
        if(fg&&(fg.pid==active||fg.pid==blocked))return {};
        if(fg&&eligible){
            if(fg.pid!=game.pid)game={};
            return fg;
        }
        if(!game||!shell)return {};
        if(!validate(game))game={};
        return game;
    }
};

// WinEvent delivers out-of-context notifications on the registering thread.
// Defer all discovery to the message loop and coalesce rapid task switches.
class ForegroundWake {
    HWINEVENTHOOK hook_=nullptr;
    static inline thread_local HWND panel_=nullptr;
    static inline thread_local bool queued_=false;
    static void CALLBACK changed(HWINEVENTHOOK,DWORD,HWND,LONG,LONG,DWORD,DWORD){
        post();
    }
public:
    static constexpr UINT message=WM_APP+19;
    static void post(){
        if(panel_&&!queued_)queued_=PostMessageW(panel_,message,0,0)!=FALSE;
    }
    void begin(HWND panel){
        panel_=panel;
        hook_=SetWinEventHook(EVENT_SYSTEM_FOREGROUND,EVENT_SYSTEM_FOREGROUND,
                              nullptr,changed,0,0,WINEVENT_OUTOFCONTEXT);
        // The ordinary idle timer remains the fallback if notifications fail.
        post();
    }
    void received(){queued_=false;}
    void stop(){
        panel_=nullptr;queued_=false;
        if(hook_){UnhookWinEvent(hook_);hook_=nullptr;}
    }
    ~ForegroundWake(){stop();}
};

} // namespace fl
