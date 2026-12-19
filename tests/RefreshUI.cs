// End-to-end test for build\refresh-bench.exe and its cloaked language fixtures.
// The benchmark cloaks its own window and uses build\refresh-test.ini.
using System;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

internal static class RefreshUI
{
    private static readonly string Build = Path.GetDirectoryName(Assembly.GetExecutingAssembly().Location);
    private static readonly string Root = Directory.GetParent(Build).FullName;
    private static readonly string Ini = Path.Combine(Build, "refresh-test.ini");
    private const int Frame = 310, Hardware = 311;
    private const uint LeftDown = 0x0201, LeftUp = 0x0202, SetText = 0x000C, GetText = 0x000D;
    private const uint AbortIfHung = 2, ClientOnly = 1;
    private static Process bench;
    private static IntPtr panel;
    private static Size size;

    private delegate bool Visitor(IntPtr window, IntPtr context);
    [DllImport("kernel32.dll")] private static extern ushort GetUserDefaultUILanguage();
    [DllImport("user32.dll")] private static extern bool EnumWindows(Visitor visit, IntPtr context);
    [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(IntPtr window, out int pid);
    [DllImport("user32.dll")] private static extern bool SetProcessDpiAwarenessContext(IntPtr context);
    [DllImport("user32.dll")] private static extern bool GetClientRect(IntPtr window, out Rectangle rect);
    [DllImport("user32.dll")] private static extern bool ClientToScreen(IntPtr window, ref Point point);
    [DllImport("user32.dll")] private static extern bool ScreenToClient(IntPtr window, ref Point point);
    [DllImport("user32.dll")] private static extern IntPtr GetDlgItem(IntPtr parent, int id);
    [DllImport("user32.dll")] private static extern int GetWindowLongW(IntPtr window, int index);
    [DllImport("user32.dll")] private static extern bool PrintWindow(IntPtr window, IntPtr dc, uint flags);
    [DllImport("user32.dll")] private static extern bool PostMessageW(IntPtr window, uint msg, IntPtr w, IntPtr l);
    [DllImport("dwmapi.dll")] private static extern int DwmGetWindowAttribute(IntPtr window, uint attribute, out int value, int length);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
    private static extern int GetClassNameW(IntPtr window, StringBuilder text, int length);
    [DllImport("user32.dll", ExactSpelling = true)]
    private static extern IntPtr SendMessageTimeoutW(IntPtr window, uint msg, IntPtr w, IntPtr l,
                                                      uint flags, uint timeout, out IntPtr result);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
    private static extern IntPtr SendMessageTimeoutW(IntPtr window, uint msg, IntPtr w, string l,
                                                      uint flags, uint timeout, out IntPtr result);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
    private static extern IntPtr SendMessageTimeoutW(IntPtr window, uint msg, IntPtr w, StringBuilder l,
                                                      uint flags, uint timeout, out IntPtr result);

    private static void Check(bool ok, string detail)
    {
        if (!ok) throw new InvalidOperationException(detail);
    }
    private static bool Owns(IntPtr window)
    {
        int id;
        return window != IntPtr.Zero && bench != null && !bench.HasExited &&
               GetWindowThreadProcessId(window, out id) != 0 && id == bench.Id;
    }
    private static string ClassOf(IntPtr window)
    {
        var name = new StringBuilder(128);
        return GetClassNameW(window, name, name.Capacity) == 0 ? "" : name.ToString();
    }
    private static bool Ready()
    {
        if (bench.HasExited) throw new InvalidOperationException("Benchmark exited at startup: " + bench.ExitCode);
        EnumWindows(delegate(IntPtr window, IntPtr context) {
            if (!Owns(window) || ClassOf(window) != "FrameLiteNative") return true;
            panel = window;
            return false;
        }, IntPtr.Zero);
        Rectangle client;
        int cloaked;
        if (!Owns(panel) || DwmGetWindowAttribute(panel, 14, out cloaked, 4) != 0 || (cloaked & 1) == 0 ||
            !GetClientRect(panel, out client) || client.Width < 500 || client.Height < 400) return false;
        size = client.Size;
        return true;
    }
    private static void Wait(Func<bool> condition, string why)
    {
        var watch = Stopwatch.StartNew();
        while (!condition())
        {
            Check(watch.ElapsedMilliseconds < 3600, why);
            Thread.Sleep(25);
        }
    }
    private static void Run(string args, Action test)
    {
        string exe = Path.Combine(Build, "refresh-bench.exe");
        Check(Path.GetFileName(Build).Equals("build", StringComparison.OrdinalIgnoreCase) && File.Exists(exe),
              "Place the test and refresh-bench.exe together in build.");
        panel = IntPtr.Zero;
        using (bench = Process.Start(new ProcessStartInfo(exe, args) {
            WorkingDirectory = Root, UseShellExecute = false, CreateNoWindow = true
        }))
        {
            try
            {
                bench.WaitForInputIdle(4000);
                Wait(Ready, "No cloaked FrameLiteNative test window");
                test();
            }
            finally
            {
                if (Owns(panel) && ClassOf(panel) == "FrameLiteNative")
                    PostMessageW(panel, 0x0010, IntPtr.Zero, IntPtr.Zero); // WM_CLOSE
            }
            Check(bench.WaitForExit(4500), "Test instance did not close");
            Check(bench.ExitCode == 0, "Test instance failed with " + bench.ExitCode);
        }
        bench = null;
    }

    private static void Click(int x, int y)
    {
        Check(Owns(panel), "Test window vanished");
        int px = (int)Math.Round(x * size.Width / 900.0), py = (int)Math.Round(y * size.Height / 700.0);
        var point = new IntPtr(px | (py << 16));
        IntPtr result;
        Check(SendMessageTimeoutW(panel, LeftDown, new IntPtr(1), point, AbortIfHung, 2000, out result) != IntPtr.Zero,
              "Mouse down timed out");
        Check(Owns(panel) && SendMessageTimeoutW(panel, LeftUp, IntPtr.Zero, point, AbortIfHung, 2000, out result) != IntPtr.Zero,
              "Mouse up timed out");
    }
    private static IntPtr Edit(int id)
    {
        Check(Owns(panel), "Test instance ended unexpectedly");
        var h = GetDlgItem(panel, id);
        if (!Owns(h) || (GetWindowLongW(h, -16) & 0x10000000) == 0) return IntPtr.Zero;
        Check(ClassOf(h).Equals("EDIT", StringComparison.OrdinalIgnoreCase), "Unexpected control: " + id);
        return h;
    }
    private static string Value(int id)
    {
        var h = Edit(id);
        var text = new StringBuilder(32);
        IntPtr result;
        Check(h != IntPtr.Zero && SendMessageTimeoutW(h, GetText, new IntPtr(text.Capacity), text,
            AbortIfHung, 2000, out result) != IntPtr.Zero, "Cannot read field " + id);
        return text.ToString();
    }
    private static void Set(int id, string value)
    {
        var h = Edit(id);
        IntPtr result;
        Check(h != IntPtr.Zero && SendMessageTimeoutW(h, SetText, IntPtr.Zero, value,
            AbortIfHung, 2000, out result) != IntPtr.Zero && result != IntPtr.Zero, "Cannot set field " + id);
        Check(Value(id) == value, "Field did not accept " + value);
    }
    private static void Fields(string fps, string sensors)
    {
        string a = Value(Frame), b = Value(Hardware);
        Check(a == fps && b == sensors, "Expected " + fps + "/" + sensors + ", found " + a + "/" + b);
    }
    private static void Open()
    {
        Click(445, 30);
        Wait(delegate { return Edit(Frame) != IntPtr.Zero && Edit(Hardware) != IntPtr.Zero; }, "Refresh did not open");
    }
    private static void Closed()
    {
        Wait(delegate { return Edit(Frame) == IntPtr.Zero && Edit(Hardware) == IntPtr.Zero; }, "Refresh did not close");
    }
    private static void Save(int frame, int sensors)
    {
        Click(813, 667);
        Closed();
        string content = "\n" + File.ReadAllText(Ini).Replace("\r", "") + "\n";
        Check(content.Contains("\nDisplayMs=" + frame + "\n") && content.Contains("\nHardwareMs=" + sensors + "\n"),
              "Incorrect persisted intervals: " + content);
    }

    private static Bitmap Render(IntPtr h)
    {
        Check(Owns(h), "Refusing to capture another application");
        Rectangle area;
        Check(GetClientRect(h, out area) && area.Width > 8 && area.Height > 8, "Missing client rectangle");
        var bmp = new Bitmap(area.Width, area.Height, PixelFormat.Format24bppRgb);
        using (var graphics = Graphics.FromImage(bmp))
        {
            IntPtr dc = graphics.GetHdc();
            try { Check(PrintWindow(h,dc,ClientOnly), "Print failed"); }
            finally { graphics.ReleaseHdc(dc); }
        }
        return bmp;
    }
    private static void CheckButton(Bitmap bmp, int cx, int cy, int halfWidth, string name)
    {
        // Test the entire caption area, not a single pixel of a theme-dependent fill.
        int min = 255, max = 0;
        for (int y = (cy-12)*bmp.Height/700; y < (cy+12)*bmp.Height/700; ++y)
            for (int x = (cx-halfWidth)*bmp.Width/900; x < (cx+halfWidth)*bmp.Width/900; ++x)
            {
                Color p = bmp.GetPixel(x,y);
                int luma = (p.R + 2*p.G + p.B)/4;
                min = Math.Min(min,luma);
                max = Math.Max(max,luma);
            }
        Check(max-min > 45, name + " button caption hidden");
    }
    private static void CheckLanguage(bool english)
    {
        var title = new StringBuilder(128);
        IntPtr result;
        Check(Owns(panel) && SendMessageTimeoutW(panel, GetText, new IntPtr(title.Capacity), title,
            AbortIfHung, 2000, out result) != IntPtr.Zero, "Cannot read window title");
        Check(title.ToString()=="FrameLite · "+(english?"Game FPS & Hardware Monitor":"游戏帧率与硬件监控"),
            "Unexpected language or title: "+title);
    }
    private static void Capture(bool editor, bool english=false)
    {
        if(editor){
            // Collapse the native selection so documentation captures show
            // both values the same way, regardless of keyboard focus.
            IntPtr ignored;
            Check(SendMessageTimeoutW(Edit(Frame),0x00b1,IntPtr.Zero,IntPtr.Zero,AbortIfHung,2000,out ignored)!=IntPtr.Zero,
                  "Could not clear the selection");
        }
        using (var bmp = Render(panel))
        {
            // Inspect the actual native EDITs in the test window's WM_PRINT output.
            bmp.Save(Path.Combine(Build, (english?"en-":"")+(editor ? "refresh-ui.png" : "refresh-home.png")), ImageFormat.Png);
            if(editor){
                CheckButton(bmp,808,92,60,"Export now");
                CheckButton(bmp,813,667,56,"Save");
                CheckButton(bmp,804,403,58,"Restore");
                CheckButton(bmp,693,667,45,"Cancel");
            }
            if (editor) foreach (int id in new int[] {Frame, Hardware})
            {
                var field=Edit(id);
                Point origin=Point.Empty;
                Rectangle rc;
                Check(GetClientRect(field,out rc) && ClientToScreen(field,ref origin) && ScreenToClient(panel,ref origin),"field position");
                Check(origin.X>=0 && origin.Y>=0 && origin.X+rc.Width<=bmp.Width && origin.Y+rc.Height<=bmp.Height,"clipped");
                int min=255,max=0;
                for(int y=2;y<rc.Height-2;++y)for(int x=3;x<rc.Width-3;++x) {
                    int val=bmp.GetPixel(origin.X+x,origin.Y+y).G;
                    min=Math.Min(min,val);max=Math.Max(max,val);
                }
                Check(max-min>65,"EDIT text did not render: "+id);
            }
        }
    }

    private static void FirstRun()
    {
        CheckLanguage(false);
        Open();
        Click(804, 403);  // restore defaults before testing, even after a previous incomplete run
        Fields("1000", "1000");
        Click(355, 473); Fields("250", "1000");
        Click(574, 569); Fields("250", "3000");
        Save(250, 3000);
        string saved = File.ReadAllText(Ini);
        Check(!saved.Contains("Language="), "A retired language preference was saved");
        Open(); Fields("250", "3000");
        foreach (var value in new string[] { "99", "60001", "" })
        {
            Set(Frame, value);
            Click(813, 667);
            Fields(value, "3000");
            Check(File.ReadAllText(Ini) == saved, "Invalid display interval saved");
        }
        Set(Frame, "375");
        foreach (var value in new string[] { "249", "60001", "" })
        {
            Set(Hardware, value);
            Click(813, 667);
            Fields("375", value);
            Check(File.ReadAllText(Ini) == saved, "Invalid hardware interval saved");
        }
        Set(Hardware, "1750");
        Click(693, 667); Closed();
        Check(File.ReadAllText(Ini) == saved, "Cancel wrote settings");
        Open(); Fields("250", "3000");
        Click(501, 473); Fields("1000", "3000"); // change only the first row
        Click(750, 287);  // 30-second Low, independent of recording window
        Click(809, 337); Fields("1000", "3000"); // window length is independent
        Set(Frame, "375"); Set(Hardware, "1750");
        Fields("375", "1750");
        Check(File.ReadAllText(Ini)==saved, "Editing a draft changed the saved settings");
        Save(375, 1750);
        Check(File.ReadAllText(Ini).Contains("PeriodIndex=2"), "300-second window not applied");
        Check(File.ReadAllText(Ini).Contains("LowSeconds=30"),"30-second Low was not applied");
        Open();
        Click(825, 287);Click(693, 667);Closed();
        Check(File.ReadAllText(Ini).Contains("LowSeconds=30"),"Low window cancel wrote settings");
        Console.WriteLine("Presets, invalid inputs, cancel and custom 375/1750 ms passed.");
    }
    private static void CapturePages(bool english)
    {
        CheckLanguage(english);
        Capture(false,english);
        // Provide valid intervals with Auto CSV off. The manual export
        // button is enabled in both screenshots without attaching to a game.
        IntPtr sample;
        Check(SendMessageTimeoutW(panel,0x8000+17,new IntPtr(11),IntPtr.Zero,AbortIfHung,3000,out sample)!=IntPtr.Zero &&
              sample.ToInt64()==1,"Could not prepare the manual export example");
        Open(); Fields("375", "1750");
        Capture(true,english);
        Click(693,667); Closed();
    }
    private static void RestoreDefaults()
    {
        CapturePages(false);
        Open(); Fields("375", "1750");
        Click(804, 403); Fields("1000", "1000");
        Click(588, 287); // restore one-second Low
        Click(707, 337); Fields("1000", "1000");
        Save(0, 1000);
        Check(File.ReadAllText(Ini).Contains("PeriodIndex=1"), "120-second window not applied");
        Check(File.ReadAllText(Ini).Contains("LowSeconds=1\r\n"),"One-second Low was not restored");
        Open(); Fields("1000", "1000");
        Click(693, 667); Closed();
        Console.WriteLine("Restart, both rendered fields, independent Low window and restore defaults 0/1000 passed.");
        Console.WriteLine("Windows display language, retired INI override, Chinese/English titles, live fields and draft isolation passed.");
        int id=bench.Id;
        IntPtr result;
        Check(SendMessageTimeoutW(panel,0x8000+17,new IntPtr(9),IntPtr.Zero,AbortIfHung,3000,out result)!=IntPtr.Zero,
            "Close with auto CSV disabled timed out");
        Check(bench.WaitForExit(3000),"Disabled CSV prompted on exit");
        string reports=Path.Combine(Build,"reports");
        Check(!Directory.Exists(reports)||Directory.GetFiles(reports,"frames-DisabledTest-*-"+id+".csv").Length==0,
              "Disabled CSV wrote a file on exit");
    }
    public static int Main()
    {
        try
        {
            SetProcessDpiAwarenessContext(new IntPtr(-4));
            byte[] previous = File.Exists(Ini) ? File.ReadAllBytes(Ini) : null;
            try {
                // Set a conflicting legacy preference and check the real system path.
                bool english = (GetUserDefaultUILanguage() & 0x03ff) != 0x04;
                string legacy = "[Interface]\r\nLanguage=" + (english ? "zh-CN" : "en") + "\r\n";
                File.WriteAllText(Ini, legacy, Encoding.ASCII);
                Run("--refresh-test", delegate { CheckLanguage(english); });
                Check(File.ReadAllText(Ini)==legacy,"Language detection rewrote the profile at launch");
                Run("--refresh-test-zh", FirstRun);
                Run("--refresh-test-en", delegate { CapturePages(true); });
                Run("--refresh-test-zh", RestoreDefaults);
            }
            finally { if(previous==null) File.Delete(Ini); else File.WriteAllBytes(Ini,previous); }
            return 0;
        }
        catch (Exception e)
        {
            Console.Error.WriteLine(e);
            return 1;
        }
    }
}
