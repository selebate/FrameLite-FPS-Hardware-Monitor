using System;
using System.Collections.Generic;
using System.IO;
using System.IO.MemoryMappedFiles;
using System.Runtime.InteropServices;
using System.Text;

namespace FrameLite
{
    // Only the foreground PID supplied by the dashboard is considered. Never hook,
    // start or change a process, and never use RTSS's last-foreground (stale) ID.
    internal sealed class AutoTarget
    {
        private const int Ring = 924, Cursor = Ring + 1024 * 4;
        private const uint Signature = 0x52545353;
        private readonly byte[] name = new byte[260];
        private int previousPid;
        private uint previousPosition, previousUs;

        private static readonly HashSet<string> Excluded = new HashSet<string>(StringComparer.OrdinalIgnoreCase)
        {
            "dwm", "explorer", "shellexperiencehost", "startmenuexperiencehost", "searchhost",
            "textinputhost", "widgets", "systemsettings", "lockapp", "windowsTerminal", "taskmgr",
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

        [DllImport("user32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
        private static extern int GetClassNameW(IntPtr hwnd, StringBuilder buffer, int size);

        private static bool DesktopWindow(IntPtr hwnd)
        {
            if (hwnd == IntPtr.Zero) return false;
            var value = new StringBuilder(128);
            if (GetClassNameW(hwnd, value, value.Capacity) == 0) return false;
            string cls = value.ToString();
            return cls == "Progman" || cls == "WorkerW" || cls == "Shell_TrayWnd" ||
                cls == "Shell_SecondaryTrayWnd" || cls == "CabinetWClass" ||
                cls == "MozillaWindowClass" || cls.StartsWith("Chrome_WidgetWin_", StringComparison.Ordinal);
        }

        private static bool ExcludedImage(string path)
        {
            // RTSS may supply a full path, a bare name, or nothing for a protected process.
            if (string.IsNullOrEmpty(path)) return false;
            int sep = Math.Max(path.LastIndexOf('\\'), path.LastIndexOf('/'));
            string image = path.Substring(sep + 1);
            if (image.EndsWith(".exe", StringComparison.OrdinalIgnoreCase))
                image = image.Substring(0, image.Length - 4);
            return Excluded.Contains(image) || image.EndsWith("launcher", StringComparison.OrdinalIgnoreCase)
                || image.EndsWith("launcher64", StringComparison.OrdinalIgnoreCase);
        }

        public void Reset() { previousPid = 0; previousPosition = previousUs = 0; }

        internal bool Observe(int pid, uint version, uint flags, uint position, uint lastUs, string executable)
        {
            if (pid <= 0 || (version >> 16) != 2 || version < 0x20005 || ExcludedImage(executable))
            {
                Reset();
                return false;
            }
            // SDK APPFLAG_API_USAGE_MASK for v2.10+, deprecated bit flags before that.
            uint api = flags & 0xffff;
            bool rendering = version >= 0x2000A ? api >= 1 && api <= 10 : (flags & 0x01113110) != 0;
            bool advanced = pid == previousPid &&
                (position != previousPosition || (previousUs != 0 && lastUs != previousUs));
            previousPid = pid;
            previousPosition = position;
            previousUs = lastUs;
            return rendering && advanced && lastUs > 0;
        }

        public bool IsGame(int pid, IntPtr hwnd)
        {
            if (pid <= 0 || DesktopWindow(hwnd)) { Reset(); return false; }
            try
            {
                using (var file = MemoryMappedFile.OpenExisting("RTSSSharedMemoryV2", MemoryMappedFileRights.Read))
                using (var view = file.CreateViewAccessor(0, 0, MemoryMappedFileAccess.Read))
                    return Check(view, pid);
            }
            catch (IOException) { Reset(); return false; }
            catch (UnauthorizedAccessException) { Reset(); return false; }
        }

        private bool Check(MemoryMappedViewAccessor view, int pid)
        {
            if (view.Capacity < 20 || view.ReadUInt32(0) != Signature) { Reset(); return false; }
            uint version = view.ReadUInt32(4), slots = view.ReadUInt32(16);
            long stride = view.ReadUInt32(8), start = view.ReadUInt32(12);
            if ((version >> 16) != 2 || version < 0x20005 || start < 20 || stride < Cursor + 4 ||
                slots > 4096 || start + stride * slots > view.Capacity) { Reset(); return false; }
            for (int i = 0; i < slots; ++i)
            {
                long entry = start + stride * i;
                if (view.ReadInt32(entry) != pid) continue;
                view.ReadArray(entry + 4, name, 0, name.Length);
                int end = Array.IndexOf(name, (byte)0);
                string image = Encoding.Default.GetString(name, 0, end < 0 ? name.Length : end);
                for (int attempt = 0; attempt < 3; ++attempt)
                {
                    uint flags = view.ReadUInt32(entry + 264);
                    uint cursor = view.ReadUInt32(entry + Cursor);
                    uint last = view.ReadUInt32(entry + Ring + ((cursor + 1023) & 1023) * 4);
                    if (cursor == view.ReadUInt32(entry + Cursor) && view.ReadInt32(entry) == pid &&
                        view.ReadUInt32(0) == Signature)
                        return Observe(pid, version, flags, cursor, last, image);
                }
                return false;
            }
            Reset();
            return false;
        }
    }
}
