#include "game_target.h"
#include <cassert>
#include <cstdio>

int main() {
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
    std::puts("GameTarget tests passed: UI exclusions, engines, protected and windowed candidates, Probe.");
}
