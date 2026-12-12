#pragma once

#include <windows.h>
#include <dwmapi.h>
#include <cwchar>
#include <string_view>

namespace fl {
struct GameWindow {
    DWORD pid=0;
    HWND hwnd=nullptr;
    explicit operator bool() const noexcept {return pid!=0 && hwnd!=nullptr;}
};

namespace target_detail {

using Name = std::wstring_view;

inline bool same(Name a, Name b) noexcept {
    return a.size() == b.size() && (a.empty() || !_wcsnicmp(a.data(), b.data(), a.size()));
}
inline bool starts(Name text, Name prefix) noexcept {
    return same(text.substr(0, prefix.size()), prefix);
}
inline bool ends(Name text, Name suffix) noexcept {
    return text.size() >= suffix.size() && same(text.substr(text.size() - suffix.size()), suffix);
}
template<std::size_t N>
inline bool listed(Name text, const Name (&items)[N]) noexcept {
    for (auto item : items) if (same(text, item)) return true;
    return false;
}

inline bool excludedWindow(Name cls) noexcept {
    static constexpr Name hidden[] = {
        L"Progman", L"WorkerW", L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd",
        L"CabinetWClass", L"ExploreWClass", L"TaskManagerWindow", L"ConsoleWindowClass",
        L"CASCADIA_HOSTING_WINDOW_CLASS", L"MozillaWindowClass", L"IEFrame",
        L"FrameLiteNative", L"FrameLiteOverlay", L"#32768", L"#32770", L"tooltips_class32"
    };
    return starts(cls, L"Chrome_WidgetWin_") || listed(cls, hidden);
}

inline Name imageBase(Name path) noexcept {
    auto slash = path.find_last_of(L"\\/");
    if (slash != Name::npos) path.remove_prefix(slash + 1);
    if (ends(path, L".exe")) path.remove_suffix(4);
    return path;
}

inline bool excludedImage(Name image) noexcept {
    // Exact names keep the game separate from its client (e.g. LeagueClient vs
    // League of Legends). Do not exclude arbitrary names containing "game".
    static constexpr Name excluded[] = {
        L"dwm", L"explorer", L"shellexperiencehost", L"startmenuexperiencehost", L"searchhost",
        L"textinputhost", L"widgets", L"systemsettings", L"lockapp", L"windowsterminal", L"taskmgr",
        L"conhost", L"powershell", L"pwsh", L"cmd", L"mmc", L"regedit", L"notepad", L"notepad++",
        L"chrome", L"msedge", L"msedgewebview2", L"firefox", L"brave", L"opera", L"vivaldi", L"iexplore",
        L"360chrome", L"360se", L"qqbrowser", L"browser", L"arc", L"waterfox", L"zen",
        L"vlc", L"mpv", L"mpvnet", L"wmplayer", L"microsoft.media.player", L"videoui", L"microsoft.photos",
        L"potplayermini", L"potplayermini64", L"mpc-hc", L"mpc-hc64", L"mpc-be", L"mpc-be64", L"bilibili",
        L"steam", L"steamwebhelper", L"gameoverlayui", L"epicwebhelper", L"battle.net", L"galaxyclient",
        L"ubisoftconnect", L"eadesktop", L"riotclientux", L"riotclientservices", L"leagueclient",
        L"leagueclientux", L"leagueclientuxrender", L"gamingapp", L"xboxpcapp", L"wegame",
        L"discord", L"qq", L"wechat", L"weixin", L"telegram", L"obs64", L"obs32", L"gamebar",
        L"nvidia overlay", L"nvidia share", L"nvidia app", L"gameviewer", L"scrcpy", L"rtss",
        L"msiafterburner", L"gamepp", L"gamepplite", L"framelite", L"codex", L"code", L"devenv",
        L"hwinfo32", L"hwinfo64", L"gpuz", L"gpu-z", L"cpuz", L"cpuz_x64", L"capframex",
        L"winword", L"excel", L"powerpnt", L"outlook", L"acrord32", L"acrobat", L"wps", L"7zfm",
        L"winrar", L"snippingtool", L"mspaint", L"photoshop", L"blender", L"unityhub", L"unrealeditor"
    };
    return ends(image, L"launcher") || ends(image, L"launcher64") || listed(image, excluded);
}

enum class Kind { Excluded, Engine, Ordinary, Unknown };

enum class Scope { Foreground, Startup };

inline Kind classify(Name cls, Name path, Scope scope=Scope::Foreground) noexcept {
    const Name image = imageBase(path);
    if (excludedWindow(cls) || excludedImage(image)) return Kind::Excluded;
    static constexpr Name engines[] = {
        L"UnityWndClass", L"UnrealWindow", L"Godot", L"Valve001",
        L"grcWindow", L"sgaWindowClass", L"CryENGINE"
    };
    // A general graphics toolkit alone is too weak for background discovery.
    static constexpr Name toolkits[] = {L"SDL_app", L"SDLWindowClass", L"GLFW30", L"LWJGL"};
    if (listed(cls, engines) || ends(image, L"-Win64-Shipping") || ends(image, L"-Win32-Shipping") ||
        (scope==Scope::Foreground && listed(cls, toolkits)))
        return Kind::Engine;
    return image.empty() ? Kind::Unknown : Kind::Ordinary;
}

inline bool candidate(Kind kind, LONG width, LONG height, DWORD style) noexcept {
    if (kind == Kind::Excluded || (style & WS_CHILD) || width <= 0 || height <= 0) return false;
    if (kind == Kind::Engine) return true;
    // A small notification or launcher splash should not trigger a trace. Keep
    // windowed games, including tool-style windows, eligible. If the process is
    // protected, let a game-sized window or borderless popup reach the frame test.
    const LONG longer = width > height ? width : height;
    const LONG shorter = width > height ? height : width;
    if (longer < 320 || shorter < 180) return false;
    return kind == Kind::Ordinary || (style & WS_POPUP) || (longer >= 600 && shorter >= 320);
}

inline bool startupSurface(LONG width, LONG height, DWORD style, DWORD extended) noexcept {
    if (!(style & WS_VISIBLE) || (style & (WS_CHILD|WS_MINIMIZE)) ||
        (extended & (WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE))) return false;
    return (width>=640 && height>=360) || (width>=360 && height>=640);
}

// One process can own several render windows. Different qualifying processes
// leave the decision to normal foreground detection or explicit selection.
struct StartupScan {
    GameWindow best;
    LONGLONG area=0;
    unsigned visited=0,inspected=0;
    bool consider(GameWindow candidate, LONG width, LONG height) noexcept {
        if (best && best.pid!=candidate.pid) {
            best={};
            return false;
        }
        auto size=LONGLONG(width)*height;
        if (size>area) {best=candidate;area=size;}
        return true;
    }
};

} // namespace target_detail

// This only screens candidates. The caller must confirm sustained presentation
// independently before attaching to a startup or foreground candidate.
class GameTarget {
    using Kind = target_detail::Kind;
    using Scope = target_detail::Scope;
    DWORD pid_ = 0;
    HWND hwnd_ = nullptr;
    ULONGLONG expires_ = 0;
    Kind cached_ = Kind::Excluded;

    static Kind identify(DWORD pid, HWND hwnd, Scope scope=Scope::Foreground) noexcept {
        wchar_t cls[256]{};
        if (!GetClassNameW(hwnd, cls, _countof(cls)) && scope==Scope::Startup) return Kind::Excluded;
        if (target_detail::excludedWindow(cls)) return Kind::Excluded;
        // Query only the OS image name. No VM-read access, file reads, module
        // snapshots, RTSS data or driver privileges are needed for this filter.
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!process) return target_detail::classify(cls, {}, scope);
        wchar_t path[2048];
        DWORD count = _countof(path);
        const BOOL ok = QueryFullProcessImageNameW(process, 0, path, &count);
        CloseHandle(process);
        return target_detail::classify(cls, ok ? target_detail::Name(path, count) : target_detail::Name{}, scope);
    }

    static bool startupBounds(GameWindow game, RECT& client) noexcept {
        if (!game || game.pid==GetCurrentProcessId() || !IsWindowVisible(game.hwnd) ||
            IsIconic(game.hwnd) || !GetClientRect(game.hwnd, &client)) return false;
        const auto style=DWORD(GetWindowLongPtrW(game.hwnd, GWL_STYLE));
        const auto extended=DWORD(GetWindowLongPtrW(game.hwnd, GWL_EXSTYLE));
        return target_detail::startupSurface(client.right, client.bottom, style, extended);
    }
    static bool startupEngine(GameWindow game) noexcept {
        DWORD cloaked=0;
        if (FAILED(DwmGetWindowAttribute(game.hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) || cloaked)
            return false;
        return identify(game.pid,game.hwnd,Scope::Startup)==Kind::Engine;
    }
    static BOOL CALLBACK visitStartup(HWND hwnd, LPARAM context) noexcept {
        auto& scan=*reinterpret_cast<target_detail::StartupScan*>(context);
        // Abort an incomplete scan rather than claiming a unique game.
        if (++scan.visited>4096) return FALSE;
        GameWindow game{0,hwnd};
        RECT client{};
        if (!GetWindowThreadProcessId(hwnd,&game.pid) || !startupBounds(game,client)) return TRUE;
        if (++scan.inspected>128) return FALSE;
        if (!startupEngine(game)) return TRUE;
        return scan.consider(game,client.right,client.bottom);
    }

public:
    // One bounded pass when FrameLite opens. Subsequent checks validate just
    // this HWND/PID pair, without disturbing the foreground identity cache.
    static GameWindow startupGame() noexcept {
        target_detail::StartupScan scan;
        if (!EnumWindows(visitStartup,reinterpret_cast<LPARAM>(&scan))) return {};
        return scan.best;
    }
    static bool validStartup(GameWindow game) noexcept {
        DWORD owner=0;
        RECT client{};
        return game && GetWindowThreadProcessId(game.hwnd,&owner) && owner==game.pid &&
               startupBounds(game,client) && startupEngine(game);
    }

    // For a hardware-only overlay there is no frame stream to confirm an
    // arbitrary window. Only known engine windows are automatic candidates.
    bool engineWindow(DWORD pid,HWND hwnd) noexcept {
        return eligible(pid,hwnd)&&cached_==Kind::Engine;
    }
    void reset() noexcept {
        pid_ = 0;
        hwnd_ = nullptr;
        expires_ = 0;
        cached_ = Kind::Excluded;
    }

    bool eligible(DWORD pid, HWND hwnd) noexcept {
        DWORD owner = 0;
        if (!pid || !hwnd || pid == GetCurrentProcessId() ||
            !GetWindowThreadProcessId(hwnd, &owner) || owner != pid ||
            !IsWindowVisible(hwnd) || IsIconic(hwnd)) {
            reset();
            return false;
        }
        const auto now = GetTickCount64();
        if (pid != pid_ || hwnd != hwnd_ || now >= expires_) {
            cached_ = identify(pid, hwnd);
            pid_ = pid;
            hwnd_ = hwnd;
            expires_ = now + (cached_ == Kind::Unknown ? 2000 : 30000);
        }
        if (cached_ == Kind::Excluded) return false;
        RECT area{};
        if (!GetClientRect(hwnd, &area)) return false;
        const DWORD style = static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_STYLE));
        return target_detail::candidate(cached_, area.right, area.bottom, style);
    }
};

} // namespace fl
