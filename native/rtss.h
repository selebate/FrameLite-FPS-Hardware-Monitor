#pragma once
#include "language.h"

#include <windows.h>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <cwchar>

namespace fl {

// RTSS SDK, RTSSSharedMemory.h (v2.5+) and OverlayDataProviderInternal.cpp.
// One owner thread. The mapped data is read-only, including the RTSS busy flag.
class Rtss {
    using U32 = std::uint32_t;
    static constexpr U32 Signature = 0x52545353;
    static constexpr U32 Length = 1024, Mask = Length - 1;
    static constexpr U32 Flags = 264, Ring = 924, Cursor = Ring + Length * sizeof(U32);

    const BYTE* view_ = nullptr;
    SIZE_T bytes_ = 0, slot_ = 0;
    DWORD slotPid_ = 0;
    U32 version_ = 0;
    ULONGLONG touched_ = 0;

    DWORD candidate_ = 0, pid_ = 0;
    U32 candidatePos_ = 0, candidateUs_ = 0, position_ = 0;
    SIZE_T previousSlot_ = 0;
    bool seed_ = false;
    U32 buffers_[2][Length]{};
    unsigned previous_ = 0;

    static U32 read(const BYTE* p) noexcept {
        // RTSS updates these aligned DWORDs asynchronously.
        return *reinterpret_cast<const volatile U32*>(p);
    }

    void unmap() noexcept {
        if (view_) UnmapViewOfFile(view_);
        view_ = nullptr;
        slot_ = bytes_ = 0;
        slotPid_ = 0;
    }

    Notice map() noexcept {
        // A crashed writer may leave a view without marking its signature dead.
        // Reopen idle views periodically, but never remap on each active poll.
        const auto now = GetTickCount64();
        if (view_ && now - touched_ > 1500) unmap();
        if (!view_) {
            HANDLE file = OpenFileMappingW(FILE_MAP_READ, FALSE, L"RTSSSharedMemoryV2");
            if (!file) {
                switch (GetLastError()) {
                case ERROR_FILE_NOT_FOUND: return Notice{L"请先启动 RTSS",L"Start RTSS to capture frame times."};
                case ERROR_ACCESS_DENIED: return Notice{L"无法读取 RTSS，请检查权限",L"Cannot read RTSS. Check access permissions."};
                default: return Notice{L"RTSS 暂时不可用",L"RTSS is temporarily unavailable."};
                }
            }
            view_ = static_cast<const BYTE*>(MapViewOfFile(file, FILE_MAP_READ, 0, 0, 0));
            CloseHandle(file);
            if (!view_) return Notice{L"RTSS 暂时不可用",L"RTSS is temporarily unavailable."};
            MEMORY_BASIC_INFORMATION info{};
            if (!VirtualQuery(view_, &info, sizeof(info)) || info.State != MEM_COMMIT ||
                info.BaseAddress != view_ || info.RegionSize < 20) {
                unmap();
                return Notice{L"RTSS 共享内存不可用",L"RTSS shared memory is unavailable."};
            }
            bytes_ = info.RegionSize;
            touched_ = now;
        }
        if (read(view_) != Signature) {
            unmap();
            return Notice{L"等待 RTSS 就绪",L"Waiting for RTSS…"};
        }
        return {};
    }

    Notice locate(DWORD pid) noexcept {
        if (auto error = map()) return error;
        version_ = read(view_ + 4);
        const SIZE_T stride = read(view_ + 8), start = read(view_ + 12), slots = read(view_ + 16);
        if ((version_ >> 16) != 2 || version_ < 0x20005 || start < 20 || start > bytes_ ||
            stride < Cursor + sizeof(U32) || ((start | stride) & 3) != 0 || slots > 4096 ||
            slots > (bytes_ - start) / stride) {
            unmap();
            return Notice{L"RTSS 共享内存格式不兼容",L"Unsupported RTSS shared memory format."};
        }
        const SIZE_T end = start + stride * slots;
        if (slotPid_ == pid && slot_ >= start && slot_ < end &&
            (slot_ - start) % stride == 0 && read(view_ + slot_) == pid) return {};
        for (SIZE_T offset = start; offset < end; offset += stride) {
            if (read(view_ + offset) != pid) continue;
            slot_ = offset;
            slotPid_ = pid;
            return {};
        }
        slotPid_ = 0;
        return Notice{L"等待 RTSS 识别游戏",L"Waiting for RTSS to detect the game…"};
    }

    static bool ignoreWindow(HWND hwnd) noexcept {
        wchar_t cls[128];
        if (!hwnd || !GetClassNameW(hwnd, cls, 128)) return false;
        return !std::wcscmp(cls, L"Progman") || !std::wcscmp(cls, L"WorkerW") ||
            !std::wcscmp(cls, L"Shell_TrayWnd") || !std::wcscmp(cls, L"Shell_SecondaryTrayWnd") ||
            !std::wcscmp(cls, L"CabinetWClass") || !std::wcscmp(cls, L"MozillaWindowClass") ||
            !std::wcsncmp(cls, L"Chrome_WidgetWin_", 17);
    }

    static bool ignoreImage(const BYTE* entry) noexcept {
        // szName is an ANSI path, a filename or empty for some protected processes.
        char path[261]{};
        std::memcpy(path, entry + 4, 260);
        char* name = path;
        for (char* p = path; *p; ++p) if (*p == '\\' || *p == '/') name = p + 1;
        auto n = std::strlen(name);
        if (n >= 4 && !_stricmp(name + n - 4, ".exe")) { n -= 4; name[n] = 0; }
        if (!n) return false;
        if ((n >= 8 && !_stricmp(name + n - 8, "launcher")) ||
            (n >= 10 && !_stricmp(name + n - 10, "launcher64"))) return true;
        static constexpr const char* excluded[] = {
            "dwm", "explorer", "shellexperiencehost", "startmenuexperiencehost", "searchhost",
            "textinputhost", "widgets", "systemsettings", "lockapp", "windowsterminal", "taskmgr",
            "chrome", "msedge", "msedgewebview2", "firefox", "brave", "opera", "vivaldi", "iexplore",
            "360chrome", "360se", "qqbrowser", "browser", "arc", "waterfox", "zen",
            "vlc", "mpv", "mpvnet", "wmplayer", "microsoft.media.player", "videoui", "microsoft.photos",
            "potplayermini", "potplayermini64", "mpc-hc", "mpc-hc64", "mpc-be", "mpc-be64", "bilibili",
            "steam", "steamwebhelper", "gameoverlayui", "epicwebhelper", "battle.net", "galaxyclient",
            "ubisoftconnect", "eadesktop", "riotclientux", "riotclientservices", "leagueclient",
            "leagueclientux", "leagueclientuxrender", "gamingapp", "xboxpcapp", "wegame",
            "discord", "qq", "wechat", "weixin", "telegram", "obs64", "obs32", "gamebar",
            "nvidia overlay", "nvidia share", "nvidia app", "gameviewer", "scrcpy", "rtss",
            "msiafterburner", "gamepp", "gamepplite", "framelite", "codex", "code", "devenv"
        };
        for (auto item : excluded) if (!_stricmp(name, item)) return true;
        return false;
    }

    bool snapshot(DWORD pid, U32& position, U32* data) const noexcept {
        const BYTE* entry = view_ + slot_;
        for (int retry = 0; retry < 3; ++retry) {
            position = read(entry + Cursor);
            std::atomic_signal_fence(std::memory_order_acquire);
            std::memcpy(data, entry + Ring, sizeof(buffers_[0]));
            std::atomic_signal_fence(std::memory_order_release);
            if (read(entry + Cursor) == position && read(entry) == pid && read(view_) == Signature)
                return true;
        }
        return false;
    }

    static bool continuous(const U32* old, const U32* data, U32 first, U32 count) noexcept {
        for (U32 i = 0; i < count; ++i) {
            const auto us = data[(first + i) & Mask];
            if (!us || us > 0x7fffffffU) return false;
        }
        // All earlier slots must still match except the next one being written.
        if (count + 1 >= Length) return true;
        const U32 offset = (first + count + 1) & Mask;
        const U32 left = Length - count - 1;
        const U32 part = left < Length - offset ? left : Length - offset;
        return !std::memcmp(old + offset, data + offset, part * sizeof(U32)) &&
               !std::memcmp(old, data, (left - part) * sizeof(U32));
    }

public:
    Rtss() = default;
    Rtss(const Rtss&) = delete;
    Rtss& operator=(const Rtss&) = delete;
    ~Rtss() { close(); }

    void resetAuto() noexcept { candidate_ = 0; candidatePos_ = candidateUs_ = 0; }

    bool isGame(DWORD pid, HWND hwnd) noexcept {
        if (!pid || ignoreWindow(hwnd) || locate(pid)) { resetAuto(); return false; }
        const BYTE* entry = view_ + slot_;
        if (ignoreImage(entry)) { resetAuto(); return false; }
        const U32 flags = read(entry + Flags), api = flags & 0xffff;
        const bool rendering = version_ >= 0x2000A ? api >= 1 && api <= 10 : (flags & 0x01113110) != 0;
        const U32 pos = read(entry + Cursor);
        const U32 us = read(entry + Ring + ((pos - 1) & Mask) * sizeof(U32));
        if (pos != read(entry + Cursor) || read(entry) != pid || read(view_) != Signature) return false;
        const bool advanced = candidate_ == pid &&
            (pos != candidatePos_ || (candidateUs_ && candidateUs_ != us));
        candidate_ = pid;
        candidatePos_ = pos;
        candidateUs_ = us;
        if (advanced) touched_ = GetTickCount64();
        return rendering && advanced && us > 0 && us <= 0x7fffffffU;
    }

    void begin(bool seedRecent) noexcept {
        pid_ = position_ = 0;
        previousSlot_ = 0;
        seed_ = seedRecent;
    }

    template<class F, class R>
    Notice poll(DWORD pid, F frameUs, R reset) {
        if (pid_ && pid_ != pid) { begin(false); reset(); }
        if (!pid) return Notice{L"等待选择游戏",L"Select a game to begin."};
        if (auto error = locate(pid)) {
            if (pid_) { begin(false); reset(); }
            return error;
        }
        U32 position = 0;
        U32* data = buffers_[1 - previous_];
        if (!snapshot(pid, position, data)) return {}; // retry next tick with the old cursor
        U32 first = position_ & Mask, count = 0;
        if (!pid_ && seed_) {
            // Include an interval ending exactly 1 second before the latest one.
            first = position & Mask;
            std::uint64_t age = 0;
            while (age <= 1000000 && count < Length) {
                const U32 index = (first - 1) & Mask;
                if (!data[index] || data[index] > 0x7fffffffU) break;
                first = index;
                age += data[index];
                ++count;
            }
        } else if (pid_) {
            U32 advance = position - position_;
            if (position < Length && position_ < Length) advance &= Mask;
            if (previousSlot_ != slot_ || advance > Length ||
                !continuous(buffers_[previous_], data, first, advance)) reset();
            else count = advance;
        }
        seed_ = false;
        if (count) touched_ = GetTickCount64();
        pid_ = pid;
        previousSlot_ = slot_;
        position_ = position;
        previous_ = 1 - previous_;
        for (U32 i = 0; i < count; ++i) frameUs(data[(first + i) & Mask]);
        return {};
    }

    void close() noexcept { begin(false); resetAuto(); unmap(); }
};

} // namespace fl
