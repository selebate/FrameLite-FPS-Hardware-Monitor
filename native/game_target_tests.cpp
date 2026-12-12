#include "game_discovery.h"
#include <cassert>
#include <cstdio>

static void startupCandidates() {
    using namespace fl;
    using namespace fl::target_detail;
    auto strong=[](Name cls,Name path){
        return classify(cls,path,Scope::Startup)==Kind::Engine;
    };
    // Borderless render windows need not carry WS_POPUP or a caption.
    assert(startupSurface(3840,2160,0x14000000,0));
    assert(strong(L"sgaWindowClass",L"Game.exe"));
    assert(classify(L"sgaWindowClass",{})==Kind::Engine);
    assert(strong(L"UNITYWNDCLASS",L"Game.exe"));
    assert(strong(L"UnrealWindow",{}));
    assert(strong(L"Custom",LR"(D:\Game\Example-Win64-Shipping.exe)"));
    assert(!strong(L"Custom",L"Render.exe"));
    assert(!strong(L"Custom",{}));
    assert(!strong(L"UnityWndClass",L"GameLauncher64.exe"));
    assert(!strong(L"UnrealWindow",L"UnrealEditor.exe"));
    assert(!strong(L"tooltips_class32",L"Example-Win64-Shipping.exe"));
    assert(!strong(L"Chrome_WidgetWin_1",L"Example-Win64-Shipping.exe"));
    for (auto cls:{L"GLFW30",L"SDLWindowClass",L"SDL_app",L"LWJGL"}) {
        assert(classify(cls,L"Render.exe")==Kind::Engine);
        assert(!strong(cls,L"Render.exe") && !strong(cls,{}));
        assert(strong(cls,L"Example-Win32-Shipping.exe"));
    }
    assert(startupSurface(640,360,WS_VISIBLE|WS_OVERLAPPEDWINDOW,0));
    assert(startupSurface(360,640,WS_VISIBLE|WS_POPUP,0));
    assert(!startupSurface(320,180,WS_VISIBLE|WS_POPUP,0));
    assert(!startupSurface(1920,300,WS_VISIBLE,0));
    assert(!startupSurface(1920,1080,WS_POPUP,0));
    assert(!startupSurface(1920,1080,WS_CHILD|WS_VISIBLE,0));
    assert(!startupSurface(1920,1080,WS_MINIMIZE|WS_VISIBLE,0));
    assert(!startupSurface(1920,1080,WS_VISIBLE,WS_EX_NOACTIVATE));
    assert(!startupSurface(1920,1080,WS_VISIBLE,WS_EX_TOOLWINDOW));

    // Synthetic handles are only compared. No window enumeration or capture.
    auto first=reinterpret_cast<HWND>(UINT_PTR(1));
    auto larger=reinterpret_cast<HWND>(UINT_PTR(2));
    StartupScan scan;
    assert(!scan.best);
    assert(scan.consider({7,first},640,360) && scan.best && scan.best.pid==7);
    assert(scan.consider({7,larger},3840,2160) && scan.best.hwnd==larger);
    assert(scan.consider({7,first},1920,1080) && scan.best.hwnd==larger);
    assert(!scan.consider({8,first},640,360) && !scan.best);
    assert(!GameTarget::validStartup({}) && !GameTarget::validStartup({7,nullptr}));
}

static void lateLaunch(){
    using namespace fl;
    GameWindow game{7,reinterpret_cast<HWND>(17)},alternate{8,reinterpret_cast<HWND>(18)};
    GameWindow dashboard{9,reinterpret_cast<HWND>(19)};
    LaunchHint hint;
    bool valid=true;
    auto check=[&](GameWindow w){return valid&&w.pid==game.pid&&w.hwnd==game.hwnd;};
    hint.begin(game,100);
    // Starting and confirming while the dashboard is focused must agree.
    assert(hint.select(dashboard,false,true,0,0,100,check).pid==7);
    assert(hint.select(dashboard,false,true,0,0,350,check).pid==7);
    assert(hint.select(game,true,false,0,0,400,check).pid==7);
    assert(!hint.select(dashboard,false,false,0,0,450,check));
    assert(hint.select(alternate,true,false,0,0,500,check).pid==8);
    assert(!hint.select(dashboard,false,true,0,0,550,check));
    hint.begin(game,100);
    assert(!hint.select(dashboard,false,true,0,7,100,check));
    assert(!hint.select(game,true,false,0,7,150,check));
    hint.begin(game,100);
    assert(!hint.select(dashboard,false,true,8,0,100,check));
    hint.begin(game,100);
    assert(!hint.select(dashboard,false,true,0,0,10100,check));
    hint.begin(game,100);valid=false;
    assert(!hint.select(dashboard,false,true,0,0,600,check));
    valid=true;
    assert(!hint.select(dashboard,false,true,0,0,620,check));
    assert(hint.select(game,true,false,0,0,630,check).pid==7);
    // Use a private message-only window to exercise startup wakeup, event
    // coalescing, and unregistration without ever changing desktop focus.
    auto panel=CreateWindowExW(0,L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
    assert(panel);
    ForegroundWake wake;
    wake.begin(panel);
    ForegroundWake::post();
    MSG msg{};
    auto pop=[&]{return PeekMessageW(&msg,panel,ForegroundWake::message,ForegroundWake::message,PM_REMOVE)!=FALSE;};
    assert(pop()&&!pop());
    wake.received();ForegroundWake::post();assert(pop());
    wake.received();wake.stop();ForegroundWake::post();assert(!pop());
    DestroyWindow(panel);
    std::puts("Late launch: background confirmation, foreground priority, stop, stale HWND, expiry and wake passed.");
}

int main() {
    lateLaunch();
    using namespace fl::target_detail;
    // All fixtures are plain strings and dimensions. No application is launched.
    assert(classify(L"Progman", L"") == Kind::Excluded);
    assert(classify(L"WorkerW", L"test.exe") == Kind::Excluded);
    assert(classify(L"Shell_TrayWnd", L"") == Kind::Excluded);
    assert(classify(L"MozillaWindowClass", L"protected.exe") == Kind::Excluded);
    assert(classify(L"Chrome_WidgetWin_1", L"") == Kind::Excluded);
    assert(classify(L"CabinetWClass", L"test.exe") == Kind::Excluded);
    assert(classify(L"Any", LR"(D:\Apps\ChRoMe.EXE)") == Kind::Excluded);
    assert(classify(L"Any", LR"(C:\Windows\explorer.exe)") == Kind::Excluded);
    assert(classify(L"Any", L"D:/Tools/obs64.exe") == Kind::Excluded);
    assert(classify(L"Any", L"D:/Tools/HWiNFO64.exe") == Kind::Excluded);
    assert(classify(L"UnityWndClass", L"GameLauncher64.exe") == Kind::Excluded);
    assert(classify(L"Any", L"LeagueClientUxRender.exe") == Kind::Excluded);
    assert(classify(L"Any", L"League of Legends.exe") == Kind::Ordinary);
    assert(classify(L"Any", L"javaw.exe") == Kind::Ordinary);
    assert(classify(L"Any", L"Game-Win64-Shipping.exe") == Kind::Engine);
    assert(classify(L"UnityWndClass", {}) == Kind::Engine);
    assert(classify(L"UnrealWindow", {}) == Kind::Engine);
    assert(classify(L"GLFW30", {}) == Kind::Engine);
    assert(classify(L"Unknown", {}) == Kind::Unknown);
    assert(!candidate(Kind::Excluded, 1920, 1080, WS_POPUP));
    assert(!candidate(Kind::Engine, 1920, 1080, WS_CHILD));
    assert(!candidate(Kind::Engine, 0, 1080, WS_POPUP));
    assert(!candidate(Kind::Ordinary, 270, 160, WS_POPUP));
    assert(candidate(Kind::Ordinary, 640, 480, WS_OVERLAPPEDWINDOW));
    assert(candidate(Kind::Ordinary, 480, 640, WS_OVERLAPPEDWINDOW));
    assert(candidate(Kind::Unknown, 1920, 1080, 0));
    assert(candidate(Kind::Unknown, 480, 320, WS_POPUP));
    assert(!candidate(Kind::Unknown, 400, 250, WS_OVERLAPPEDWINDOW));
    const auto probe = classify(L"WindowsForms10.Window.8.app.0.1234", L"D:/tests/Probe.exe");
    assert(candidate(probe, 624, 320, WS_CAPTION | WS_VISIBLE | WS_SYSMENU));
    fl::GameTarget target;
    assert(!target.eligible(0, nullptr));
    assert(!target.eligible(GetCurrentProcessId(), nullptr));
    target.reset();
    startupCandidates();
    std::puts("GameTarget tests passed: UI exclusions, engines, protected and windowed candidates, unique startup game.");
}
