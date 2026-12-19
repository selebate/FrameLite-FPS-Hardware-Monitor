// Only for the cloaked build/hover-bench.exe language fixtures.
// All input is directed to the test HWND. There is no global mouse or key input.
using System;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

internal static class HoverUI
{
    private static readonly string Build = Path.GetDirectoryName(Assembly.GetExecutingAssembly().Location);
    private static readonly string Root = Directory.GetParent(Build).FullName;
    private static readonly string Ini = Path.Combine(Build, "refresh-test.ini");
    private const uint PaintProbe = 0x8000 + 17;
    private static Process bench;
    private static IntPtr panel;
    private static int width, height;

    private delegate bool Visitor(IntPtr window, IntPtr context);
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
    private static extern IntPtr SendMessageTimeoutW(IntPtr window, uint msg, IntPtr w, StringBuilder l,
                                                      uint flags, uint timeout, out IntPtr result);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
    private static extern IntPtr SendMessageTimeoutW(IntPtr window, uint msg, IntPtr w, string l,
                                                      uint flags, uint timeout, out IntPtr result);

    private static void Check(bool ok, string message)
    {
        if (!ok) throw new InvalidOperationException(message);
    }
    private static bool Owns(IntPtr h)
    {
        int id;
        return h != IntPtr.Zero && bench != null && !bench.HasExited &&
               GetWindowThreadProcessId(h, out id) != 0 && id == bench.Id;
    }
    private static string ClassName(IntPtr h)
    {
        var cls = new StringBuilder(100);
        return GetClassNameW(h, cls, cls.Capacity) == 0 ? "" : cls.ToString();
    }
    private static void Discover()
    {
        var timer = Stopwatch.StartNew();
        while (timer.ElapsedMilliseconds < 4000)
        {
            Check(!bench.HasExited, "Benchmark exited before startup");
            EnumWindows(delegate(IntPtr h, IntPtr context) {
                if (!Owns(h) || ClassName(h) != "FrameLiteNative") return true;
                panel = h;
                return false;
            }, IntPtr.Zero);
            int cloaked;
            if (Owns(panel) && DwmGetWindowAttribute(panel, 14, out cloaked, 4) == 0 && (cloaked & 1) != 0)
                return;
            Thread.Sleep(30);
        }
        throw new InvalidOperationException("No cloaked FrameLiteNative window owned by this test");
    }
    private static int Scale(int logical) { return (int)Math.Round(logical * width / 900.0); }
    private static void Page()
    {
        Rectangle rect;
        Check(Owns(panel), "Test instance disappeared");
        Check(GetClientRect(panel, out rect) && rect.Width >= 500, "No client area");
        width = rect.Width;
        height = rect.Height;
        Check(Math.Abs(height - Scale(700)) <= 2,
              "Expected logical page size 900x700 but got " + width + "x" + height);
    }
    private static long Send(uint msg, int w, int l)
    {
        Check(Owns(panel), "Test window disappeared");
        IntPtr result;
        Check(SendMessageTimeoutW(panel, msg, new IntPtr(w), new IntPtr(l), 2, 3000, out result) != IntPtr.Zero,
              "Timed out sending message " + msg);
        return result.ToInt64();
    }
    private static int PointAt(int x, int y) { return Scale(x) | (Scale(y) << 16); }
    private static void Leave() { Send(0x02A3, 0, 0); }
    private static void Click(int x, int y)
    {
        int point = PointAt(x, y);
        Send(0x0201, 1, point);
        Send(0x0202, 0, point);
        Leave();
        Send(PaintProbe, 0, 0);
    }
    private static IntPtr Edit(int id)
    {
        Check(Owns(panel), "Lost test parent");
        IntPtr h = GetDlgItem(panel, id);
        Check(Owns(h) && ClassName(h).Equals("EDIT", StringComparison.OrdinalIgnoreCase), "Missing EDIT " + id);
        return h;
    }
    private static string Field(int id)
    {
        var text = new StringBuilder(32);
        IntPtr result;
        Check(SendMessageTimeoutW(Edit(id), 0x000D, new IntPtr(text.Capacity), text, 2, 1500, out result)
              != IntPtr.Zero, "Cannot read EDIT " + id);
        return text.ToString();
    }
    private static void Search(string query)
    {
        IntPtr result;
        Check(SendMessageTimeoutW(Edit(312), 0x000C, IntPtr.Zero, query, 2, 1500, out result)
              != IntPtr.Zero && result != IntPtr.Zero && Field(312) == query, "Search field input");
        Send(PaintProbe, 0, 0);
    }
    private static Rectangle FieldRect(int id)
    {
        var h = Edit(id);
        Rectangle area;
        Point origin = Point.Empty;
        Check(GetClientRect(h, out area) && ClientToScreen(h, ref origin) && ScreenToClient(panel, ref origin),
              "Cannot place EDIT " + id);
        area.Location = origin;
        Check(area.Width > 5 && area.Height > 5 && new Rectangle(0, 0, width, height).Contains(area),
              "Unexpected EDIT bounds");
        return area;
    }

    // Copy exactly the BGR bytes of each pixel. Row padding is not image content.
    // The EDIT caret is drawn independently so mask only the specified EDIT rectangles.
    private static byte[] Snapshot(string save, params int[] edits)
    {
        Check(Owns(panel), "Refusing to capture another process");
        using (var bmp = new Bitmap(width, height, PixelFormat.Format24bppRgb))
        {
            using (var graphics = Graphics.FromImage(bmp))
            {
                IntPtr dc = graphics.GetHdc();
                try { Check(PrintWindow(panel, dc, 1), "PrintWindow failed"); }
                finally { graphics.ReleaseHdc(dc); }
            }
            if (save != null) bmp.Save(Path.Combine(Build, save), ImageFormat.Png);
            byte[] pixels = new byte[width * height * 3];
            var data = bmp.LockBits(new Rectangle(0, 0, width, height), ImageLockMode.ReadOnly, bmp.PixelFormat);
            try
            {
                for (int y = 0; y < height; ++y)
                    Marshal.Copy(IntPtr.Add(data.Scan0, y * data.Stride), pixels, y * width * 3, width * 3);
            }
            finally { bmp.UnlockBits(data); }
            foreach (int id in edits)
            {
                Rectangle rc = FieldRect(id);
                for (int y = rc.Top; y < rc.Bottom; ++y)
                    Array.Clear(pixels, (y * width + rc.Left) * 3, rc.Width * 3);
            }
            return pixels;
        }
    }
    private static int Difference(byte[] a, byte[] b)
    {
        Check(a.Length == b.Length, "Snapshot dimensions changed");
        int count = 0;
        for (int i = 0; i < a.Length; i += 3)
            if (a[i] != b[i] || a[i + 1] != b[i + 1] || a[i + 2] != b[i + 2]) ++count;
        return count;
    }
    private static int RegionDifference(byte[] a, byte[] b, int left, int top, int right, int bottom)
    {
        int count = 0;
        for (int y = Scale(top); y < Scale(bottom); ++y)
            for (int x = Scale(left); x < Scale(right); ++x) {
                int i = (y * width + x) * 3;
                if (a[i] != b[i] || a[i + 1] != b[i + 1] || a[i + 2] != b[i + 2]) ++count;
            }
        return count;
    }
    private static int AutoMarkDifference(byte[] a, byte[] b)
    {
        return RegionDifference(a, b, 40, 99, 252, 130);
    }
    private static long[] Counters()
    {
        // Probe 0 first calls UpdateWindow. The other counters exclude WM_PRINT.
        return new long[] { Send(PaintProbe, 0, 0), Send(PaintProbe, 1, 0),
                            Send(PaintProbe, 2, 0), Send(PaintProbe, 3, 0) };
    }
    private static byte[] Sweep(string name, string save, params int[] edits)
    {
        Page();
        Leave();
        byte[] idle = Snapshot(save, edits);
        // PrintWindow can invalidate the full window. Drain that paint before
        // counting the updates caused by moving the pointer.
        long[] before = Counters();
        int moves = 0;
        int[] rows = name == "Appearance" ? new int[] { 30, 91, 209, 313, 383, 502, 539, 578, 660 }
            : edits.Length == 0 ? new int[] { 30, 90, 112, 192, 295, 387, 489, 542, 630 }
            : edits.Length == 2 ? new int[] { 30, 91, 193, 261, 329, 403, 473, 569, 667 }
                                : new int[] { 30, 90, 201, 236, 306, 436, 490, 553, 660 };
        foreach (int y in rows)
        {
            for (int x = 5; x < 899; x += 6) { Send(0x0200, 0, PointAt(x, y)); ++moves; }
            Send(PaintProbe, 0, 0);
        }
        foreach (int x in new int[] { 55, 155, 212, 324, 445, 538, 671, 750, 843 })
        {
            for (int y = 696; y >= 2; y -= 5) { Send(0x0200, 0, PointAt(x, y)); ++moves; }
            Send(PaintProbe, 0, 0);
        }
        // End on a button before leaving. Force a real paint while hot in the
        // benchmark when Windows has not already delivered a leave notification.
        Send(0x0200, 0, edits.Length == 2 ? PointAt(693, 667) : edits.Length == 0 ? PointAt(324, 30) : PointAt(155, 200));
        Send(PaintProbe, 0, 0);
        Leave();
        long[] after = Counters();
        int changed = Difference(idle, Snapshot(null, edits));
        Console.WriteLine("{0} {1}x{2} moves={3} paint={4} buffered={5} full={6} " +
                          "bufferDiffBefore={7} bufferDiffAfter={8} printDiff={9} maskedEdits={10}",
                          name, width, height, moves + 1, after[0] - before[0], after[1] - before[1],
                          after[2] - before[2], before[3], after[3], changed, edits.Length);
        Check(after[0] > before[0] && after[1] > before[1], name + " no buffered WM_PAINT");
        Check(after[2] > 0 && after[2] == before[2], name + " whole-window hover redraw");
        Check(after[0]-before[0]==after[1]-before[1], name + " unbuffered paint");
        Check(before[3] == 0 && after[3] == 0 && changed == 0, name + " pixels failed to return to idle");
        return idle;
    }
    private static void DragPreview(int fromX, int fromY, int toX, int toY)
    {
        string before=File.ReadAllText(Ini);
        Send(0x0201, 1, PointAt(fromX, fromY));
        Send(0x0200, 1, PointAt(toX, toY));
        Check(File.ReadAllText(Ini)==before,"Reorder wrote preferences before release");
        Send(0x0202, 0, PointAt(toX, toY));
        Leave();
        Check(Counters()[3] == 0, "Stale row or preview after drag");
    }
    private static void DragFrame(int fromX, int toX) { DragPreview(fromX, 201, toX, 201); }
    private static void Escape()
    {
        Send(0x0100,0x1b,0);
        Leave();
        Send(PaintProbe,0,0);
    }
    private static void Back(bool escape=false)
    {
        string saved=File.ReadAllText(Ini);
        Check(Owns(GetDlgItem(panel,312)),"Back expected an active overlay editor");
        if(escape)Escape();else Click(810,660);
        Check(GetDlgItem(panel,312)==IntPtr.Zero && File.ReadAllText(Ini)==saved,
              "Leaving the overlay editor failed or changed saved preferences");
    }
    private static void CheckEditor()
    {
        string saved = File.ReadAllText(Ini);
        Click(324, 30);
        byte[] editor = Sweep("Settings", "hover-editor.png", 312);
        Check(Send(PaintProbe, 7, 0) == 1, "The native search cue banner is missing");
        DragPreview(327,245,327,612);
        Check(Difference(editor,Snapshot(null,312))>300,"Scroll thumb did not move the catalogue");
        DragPreview(327,575,327,218);
        Check(Difference(editor,Snapshot(null,312))==0,"Scroll thumb did not return to the first row");
        Console.WriteLine("Native EDIT cue banner and catalogue scroll thumb passed.");
        Check(File.ReadAllText(Ini)==saved,"Opening and scrolling the catalogue wrote settings");
        DragFrame(470, 580);
        Check(File.ReadAllText(Ini).Contains("Metrics=low1,fps,low01,avg"),"Frame order not saved on drop");
        Check(Difference(editor, Snapshot(null, 312)) > 300, "Frame preview drag did not move the first item");
        DragFrame(580, 470);
        Check(Difference(editor, Snapshot(null, 312)) == 0, "Frame preview drag did not restore its order");
        Click(205, 200);
        Check(Difference(editor, Snapshot(null, 312)) > 300, "CPU category did not open");
        Sweep("CPU", "hover-cpu.png", 312);
        Click(105,200);
        string initial=File.ReadAllText(Ini);
        string[] channels={"native.fps","native.ms","display.fps","display.ms","reflex.game","reflex.pc"};
        string selected="Metrics=fps,low1,low01,avg";
        for(int i=0;i<channels.Length;++i){
            Click(47,234+(i+6)*33);
            selected+=","+channels[i];
            Check(File.ReadAllText(Ini).Contains(selected+"\r\n"),"New metric was not saved independently: "+channels[i]);
        }
        Sweep("Frame channels","hover-channels.png",312);
        for(int i=0;i<channels.Length;++i)Click(47,234+(i+6)*33);
        Check(File.ReadAllText(Ini)==initial,"Toggling new metrics changed existing readings or device order");
        Console.WriteLine("Six independent native, displayed and Reflex fields saved immediately and round-tripped.");
        saved=File.ReadAllText(Ini);
        Check(saved.Contains("Metrics=fps,low1,low01,avg") &&
              saved.Contains("Order=gpu.usage,cpu.usage,gpu.temp,ram.used,gpu.power,gpu.memory"),
              "Frame round trip affected legacy device order");
        Click(70,660);Click(170,660);
        Check(SearchShown() && File.ReadAllText(Ini)==saved,"A former clear target still clears FPS");
        Click(75,344);
        string fewer=saved.Replace("Metrics=fps,low1,low01,avg","Metrics=fps,low1,low01");
        Check(File.ReadAllText(Ini)==fewer,"Unchecking one FPS metric did not save immediately");
        Click(685,660);
        Check(SearchShown() && File.ReadAllText(Ini)==fewer,"Retired cancel target closed the editor or discarded the click");
        Back(true);
        Click(324,30);Click(105,200);Click(75,344);
        Check(File.ReadAllText(Ini)==saved,"Restoring one FPS metric changed other settings");
        Back();
        Page();
    }
    private static void CheckImmediateMetrics()
    {
        Click(324, 30);
        Check(Field(312) == "", "Search text survived leaving the editor");
        DragFrame(470, 580);
        Click(105, 200); // frame category
        Click(75, 344);  // turn off recording average
        Click(55, 200);
        Search("显存温度");
        Click(75, 236);
        Check(File.ReadAllText(Ini).Contains("gpu.memtemp") && File.ReadAllText(Ini).Contains("Enabled=1"),
              "Selecting a hardware metric failed to enable and save it immediately");
        Click(657, 436);  // move the new GPU metric ahead of VRAM usage
        Click(682, 553);
        Snapshot("hover-preview.png", 312);
        string saved = "\n" + File.ReadAllText(Ini).Replace("\r", "") + "\n";
        Check(saved.Contains("\nMetrics=low1,fps,low01\n") &&
              saved.Contains("\nOrder=gpu.usage,gpu.temp,gpu.power,gpu.memtemp,gpu.memory,cpu.usage,ram.used\n") &&
              saved.Contains("\nColumns=2\n") && saved.Contains("\nEnabled=1\n"),
              "Editor selection, drag, filtering, promotion, columns or automatic enable failed: " + saved);
        Back();
        Page();
        Click(132, 489);
        Check(File.ReadAllText(Ini).Contains("Enabled=0"), "Hardware master did not turn off");
        Click(132, 489);
        Check("\n" + File.ReadAllText(Ini).Replace("\r", "") + "\n" == saved,
              "Hardware master lost the edited settings");
        Console.WriteLine("Immediate search selection, frame drag, hardware order, columns and master toggle passed.");
    }
    private static void CheckDeviceGroups()
    {
        // Two columns and three FPS metrics. Five GPU readings take
        // three rows. The CPU and RAM must each begin on their own next row.
        const int row1 = 242, pitch = 31, first = 555, second = 755;
        const string gpu = "gpu.temp,gpu.usage,gpu.power,gpu.memtemp,gpu.memory";
        Click(324, 30);
        DragPreview(second, row1, first, row1); // swap within GPU
        Check(File.ReadAllText(Ini).Contains("Order="+gpu),"GPU metric reordering was not saved on release");
        DragPreview(first, row1+2*pitch, first, row1+3*pitch); // GPU tail onto CPU
        Back();
        string saved = "\n" + File.ReadAllText(Ini).Replace("\r", "") + "\n";
        Check(saved.Contains("\nOrder=cpu.usage," + gpu + ",ram.used\n"),
              "Dragging across the GPU boundary split the group or changed its internal order: " + saved);

        Click(324, 30);
        Click(first, row1+pitch); // first GPU reading follows the CPU row
        Click(657, 436);         // move the entire GPU group ahead of CPU
        Click(first, row1+4*pitch); // RAM on its own fifth row
        Click(657, 436);         // RAM ahead of CPU
        Back();
        saved = "\n" + File.ReadAllText(Ini).Replace("\r", "") + "\n";
        Check(saved.Contains("\nOrder=" + gpu + ",ram.used,cpu.usage\n") &&
              saved.Contains("\nMetrics=low1,fps,low01\n"), "Device group promotion or separate RAM row failed: " + saved);
        Console.WriteLine("Mixed legacy order, within-GPU drag, whole-group move and dedicated RAM row passed.");
    }
    private static bool SearchShown()
    {
        Check(Owns(panel), "Test window disappeared");
        IntPtr edit = GetDlgItem(panel, 312);
        return edit != IntPtr.Zero && Owns(edit) && (GetWindowLongW(edit, -16) & 0x10000000) != 0;
    }
    private static void OpenAppearance()
    {
        Click(324, 30);
        Check(SearchShown(), "Overlay items did not open");
        Click(356, 91);
        Check(!SearchShown(), "Search remained visible on the appearance page");
    }
    private static void DragControl(int x, int y, int toX, int toY)
    {
        // Send only local client messages. Do not move the actual pointer.
        string before=File.ReadAllText(Ini);
        Send(0x0201, 1, PointAt(x, y));
        for (int i = 1; i <= 8; ++i)
            Send(0x0200, 1, PointAt(x + (toX-x)*i/8, y + (toY-y)*i/8));
        Check(File.ReadAllText(Ini)==before,"Dragging an appearance control saved before mouse-up");
        Send(0x0202, 0, PointAt(toX, toY));
        Leave();
        Check(Counters()[3] == 0, "Appearance drag left stale pixels");
    }
    private static string Hud(string key)
    {
        bool section = false;
        foreach (string line in File.ReadAllLines(Ini))
        {
            if (line.StartsWith("[", StringComparison.Ordinal)) section = line == "[HUD]";
            if (section && line.StartsWith(key + "=", StringComparison.Ordinal)) return line.Substring(key.Length + 1);
        }
        throw new InvalidOperationException("Missing [HUD] " + key);
    }
    private static void CheckAppearance()
    {
        string saved = File.ReadAllText(Ini);
        OpenAppearance();
        byte[] initial = Sweep("Appearance", "hover-appearance.png");
        Click(139, 576); // bottom right
        Check(RegionDifference(initial, Snapshot(null), 24, 163, 534, 438) > 100, "Anchor did not move the HUD preview");
        Check(Hud("HudY")=="1000","Bottom-right anchor did not persist");
        Click(842, 313);
        Check(Hud("HudSize")=="14","Font size step did not persist");
        DragControl(648, 578, 575, 578);
        string adjusted=File.ReadAllText(Ini);
        Check(Hud("HudTransparency")=="0","Transparency slider did not persist on release");
        byte[] changed=Snapshot(null);
        Click(685, 660);
        Check(Owns(GetDlgItem(panel,312)) && File.ReadAllText(Ini)==adjusted,"Old appearance Cancel target is active");
        Back(true);

        OpenAppearance();
        Check(RegionDifference(changed, Snapshot(null), 24, 163, 534, 438)==0,"Escape lost the changed preview");
        Click(665,94);
        Check(File.ReadAllText(Ini)==saved && RegionDifference(initial,Snapshot(null),24,163,534,438)==0,
              "Reset style did not restore the original preview and settings");
        Click(99, 539); // center on both axes
        Click(842, 313);
        DragControl(648, 578, 575, 578);
        adjusted=File.ReadAllText(Ini);
        Click(221, 91);
        Check(SearchShown(), "Switching to display items did not restore search");
        Click(356, 91);
        Check(!SearchShown() && File.ReadAllText(Ini)==adjusted,"Changing tabs changed saved appearance settings");
        Back();
        Check(Hud("HudX") == "500" && Hud("HudY") == "500" && Hud("HudSize") == "14" &&
              Hud("HudTransparency") == "0", "Center anchor, larger font or opaque background was not saved");

        OpenAppearance();
        Click(59, 502); // top left
        byte[] anchored = Snapshot(null);
        DragControl(48, 187, 129, 244);
        Check(RegionDifference(anchored, Snapshot(null), 24, 163, 534, 438) > 100, "Free drag did not move the preview");
        int x = int.Parse(Hud("HudX")), y = int.Parse(Hud("HudY"));
        Check(x > 0 && x < 1000 && y > 0 && y < 1000, "Dragged HUD coordinates not saved: " + x + "," + y);
        Click(676, 209); // second preset, not a color chooser
        Check(Hud("HudValue")=="87F5D8" && Hud("HudLabel")=="C6E3DE" && Hud("HudBackground")=="082124",
              "Mint colors did not persist immediately");
        DragControl(670, 313, 803, 313);
        Click(585, 313); // decrease the maximum size by one step
        DragControl(575, 578, 850, 578);
        Snapshot("hover-appearance-custom.png");
        Back();
        Check(Hud("HudSize") == "23" && Hud("HudTransparency") == "100", "Font or transparency slider endpoint");
        Check(Hud("HudValue") != "F5F9FC" || Hud("HudLabel") != "B2C9D6" || Hud("HudBackground") != "0D1722",
              "Second theme did not change HUD colors");

        OpenAppearance();
        Click(665, 94);
        Back();
        Check(Hud("HudX") == "1000" && Hud("HudY") == "0" && Hud("HudInset") == "10" &&
              Hud("HudSize") == "13" && Hud("HudTransparency") == "26" && Hud("HudValue") == "F5F9FC" &&
              Hud("HudLabel") == "B2C9D6" && Hud("HudBackground") == "0D1722", "HUD defaults not restored");
        Check(File.ReadAllText(Ini) == saved, "Resetting appearance changed metric order or other saved settings");
        Console.WriteLine("Instant appearance, Back and Esc, sub-tabs, anchors, free drag ({0},{1}), theme, font, transparency and defaults passed.", x, y);
    }
    private static void CheckChartHover(byte[] chart, int x)
    {
        Send(0x0200,0,PointAt(x,367));
        Send(PaintProbe,0,0);
        Check(RegionDifference(chart,Snapshot(null),45,300,857,446)>200,"Missing chart tooltip at x=" + x);
    }
    private static void CheckShortcuts()
    {
        string saved=File.ReadAllText(Ini);
        Check(!saved.Contains("Mode=")&&!saved.Contains("ShowNote="),"Obsolete preferences written back");
        Click(130,198);
        Check(SearchShown(),"Overview FPS did not open editor");
        byte[] opened=Snapshot(null,312);
        Click(105,200);
        // The selected order in this fixture starts with 1% Low.
        Check(Difference(opened,Snapshot(null,312))==0,"Did not enter the selected frame category");
        Back();Click(492,198);
        Check(Difference(opened,Snapshot(null,312))>100,"Did not locate the metric clicked on the overview");
        Search("显存温度");Click(222,162);
        Check(Field(312)=="","Clear search action");
        Back();
        Click(238,538);
        Check(SearchShown(),"Hardware readout did not open editor");
        Back();
        Click(800,490);
        Check(!SearchShown(),"Direct appearance action retained search");
        byte[] normal=Snapshot(null);
        Click(377,138);
        Check(RegionDifference(normal,Snapshot(null),24,163,534,438)>100,"No compact layout in style preview");
        Click(501,138);
        Check(RegionDifference(normal,Snapshot(null),24,163,534,438)>100,"No spacious layout in style preview");
        Check(Hud("HudSpacing")=="2","Roomy appearance spacing was not saved immediately");
        Click(435,138);
        Check(File.ReadAllText(Ini)==saved,"Spacing round trip changed saved preferences");
        Back();
        Click(680,490);
        Check(SearchShown(),"Edit selected entries");
        byte[] regular=Snapshot(null,312);
        Click(822,496);
        Check(RegionDifference(regular,Snapshot(null,312),352,180,875,409)>100,"No visual spacing change");
        Check(Hud("HudSpacing")=="2","Roomy spacing not saved");
        Back();
        Click(324,30);Click(659,496);Back(true);
        Check(Hud("HudSpacing")=="0","Esc lost compact spacing");
        Click(324,30);Click(741,496);Back();
        Check(File.ReadAllText(Ini)==saved,"Switching spacing altered other preferences");
        Console.WriteLine("Direct readout editing, quick appearance, clear search and immediate spacing passed.");
    }
    private static void CheckSingleRow()
    {
        string saved=File.ReadAllText(Ini);
        OpenAppearance();
        Click(196,137);
        string single=saved.Replace("HudSingleRow=0","HudSingleRow=1");
        Check(File.ReadAllText(Ini)==single,"Single row changed unrelated settings");
        Click(59,502);
        byte[] normal=Snapshot(null);
        Send(0x0200,0,PointAt(65,179));Send(PaintProbe,0,0);
        byte[] left=Snapshot(null);
        Send(0x0200,0,PointAt(390,179));Send(PaintProbe,0,0);
        Check(RegionDifference(normal,left,24,265,534,438)>200 &&
              RegionDifference(left,Snapshot(null),24,265,534,438)>100,"Single row magnifier did not follow pointer");
        Leave();
        Check(Counters()[3]==0&&Difference(normal,Snapshot(null))==0,"Magnifier left stale pixels");
        DragControl(90,179,141,263);
        Check(RegionDifference(normal,Snapshot(null),24,163,534,438)>100,"Single row did not move");
        Check(int.Parse(Hud("HudX"))>0 && int.Parse(Hud("HudY"))>0,"Single row drag was not saved");
        Back(true);
        OpenAppearance();Click(139,502);Back(); // restore original top-right position
        Check(Hud("HudSingleRow")=="1"&&File.ReadAllText(Ini)==single,"Single row lost columns or settings");
        long size=Send(PaintProbe,10,0);
        Check(size!=0,"Cloaked single row outside the monitor or wrapped");
        Click(324,30);Click(663,557);Back();
        Check(File.ReadAllText(Ini)==saved,"Choosing two columns did not restore grouped settings");
        Click(324,30);Click(570,557);
        Check(File.ReadAllText(Ini)==single,"Metrics tab did not switch to single row");
        byte[] strip=Sweep("Strip.Order","hover-strip-order.png",312);
        // The strip has two complete FPS cells here, followed by the
        // remaining Low and the first two GPU metrics. Moving either FPS
        // changes its width, but these points remain inside each cell.
        DragPreview(427,268,514,268);
        Check(File.ReadAllText(Ini)==single.Replace("Metrics=low1,fps,low01","Metrics=fps,low1,low01"),
              "Horizontal strip drag failed to save the new FPS order");
        DragPreview(514,268,427,268);
        Check(File.ReadAllText(Ini)==single,"Strip drag round trip changed other preferences");
        Click(850,158);
        Check(RegionDifference(strip,Snapshot(null,312),364,240,865,297)>200,
              "Strip right arrow did not advance the visible metrics");
        Click(802,158);
        Check(File.ReadAllText(Ini)==single && RegionDifference(strip,Snapshot(null,312),364,240,865,280)==0,
              "Strip left arrow failed to restore the first fields or changed the saved order");
        Back();
        OpenAppearance();Click(84,137);Back();
        Check(File.ReadAllText(Ini)==saved,"Grouped layout failed to restore the last column count");
        Console.WriteLine("Single row, magnifier, drag, both tabs, restore and cloaked 18-metric HUD {0}x{1} passed.",size&65535,size>>16);
    }
    private static void CheckEnglish()
    {
        string saved = File.ReadAllText(Ini);
        byte[] home = Sweep("Home.EN", "hover-en-home.png");
        Click(324,30);
        Check(Send(PaintProbe,7,0)==1,"English cue banner missing");
        Sweep("Editor.EN","hover-en-editor.png",312);
        Search("VRAM temperature");
        Check(File.ReadAllText(Ini)==saved,"English search changed settings");
        Click(75,236);
        Check(Field(312)=="VRAM temperature" && Send(PaintProbe,7,0)==1,"English search or cue changed");
        string selected=File.ReadAllText(Ini);
        Check(selected.Contains("gpu.memtemp") && selected.Contains("Enabled=1"),
              "English hardware selection did not save");
        Click(356,91);
        Sweep("Appearance","hover-en-style.png");
        Check(!SearchShown()&&File.ReadAllText(Ini)==selected,"Appearance lost the saved metric or showed search");
        Click(842,94);
        Check(File.ReadAllText(Ini)==selected.Replace("Enabled=1","Enabled=0"),"Hardware master did not save immediately");
        Click(842,94);Click(221,91);
        Check(File.ReadAllText(Ini)==selected,"Restoring hardware master changed another preference");
        Click(155,200); // GPU
        Click(70,660);
        string cleared=File.ReadAllText(Ini);
        Check(cleared.Contains("Order=\r\n") && cleared.Contains("Enabled=0") && cleared.Contains("Metrics=fps,low1,low01,avg"),
              "Clear hardware did not clear only the hardware list");
        Click(665,94); // reset layout
        Check(File.ReadAllText(Ini).Contains("Order=gpu.usage,gpu.temp,gpu.power,gpu.memory,cpu.usage,ram.used"),
              "Reset layout did not restore the default devices");
        Back();
        Check(Difference(home,Snapshot(null))==0,"English overview did not recover after restoring defaults");
        Console.WriteLine("English overview, live search, hardware master, hardware-only clearing and reset passed.");
    }
    private static void CheckKeepVisible()
    {
        string saved=File.ReadAllText(Ini);
        Check(Hud("HudKeepVisible")=="0","Existing configurations must keep foreground-only behavior");
        string pinned=saved.Replace("HudKeepVisible=0","HudKeepVisible=1");
        Click(324,30);
        byte[] regular=Snapshot(null,312);
        Click(530,94);
        Check(RegionDifference(regular,Snapshot(null,312),443,72,609,115)>20,"Metrics switch did not change");
        Check(File.ReadAllText(Ini)==pinned,"Metrics switch did not persist immediately");
        Click(356,91);
        Check(!SearchShown() && File.ReadAllText(Ini)==pinned,"Switching tabs lost keep-visible preference");
        byte[] selected=Snapshot(null);
        Back(true);
        OpenAppearance();
        Check(RegionDifference(selected,Snapshot(null),443,72,609,115)==0,"Keep-visible switch changed after Esc");
        Click(530,94);
        Check(File.ReadAllText(Ini)==saved,"Appearance switch did not restore foreground-only mode");
        Click(530,94);Back();
        Check(File.ReadAllText(Ini)==pinned,"Appearance did not save only the keep-visible preference");
        Click(765,30);
        Check(Hud("HudVisible")=="0" && File.ReadAllText(Ini)==pinned.Replace("HudVisible=1","HudVisible=0"),
              "HUD master switch overwrote background visibility or did not persist");
        Click(765,30);
        Check(File.ReadAllText(Ini)==pinned,"HUD master did not restore the visible preference");
        Click(324,30);Click(530,94);Back();
        Check(File.ReadAllText(Ini)==saved,"Metrics did not restore foreground-only mode");
        Console.WriteLine("Keep-visible switch on both overlay tabs, Esc persistence and independent HUD master passed.");
    }
    private static void OpenSkins() { Click(839,30); }
    private static void PickSkin(int x,int y,string expected)
    {
        Click(x,y);
        Check(File.ReadAllText(Ini)==expected,"Skin did not persist on click at "+x+","+y);
        Check(Counters()[3]==0,"Skin click left stale pixels");
    }
    private static void CloseSkins()
    {
        string saved=File.ReadAllText(Ini);
        Click(844,86);
        Check(File.ReadAllText(Ini)==saved,"Closing the skin picker changed preferences");
    }
    private static void CheckStandbyAndOled()
    {
        string saved=File.ReadAllText(Ini);
        Check(Hud("HudOledShift")=="0","Old profiles must not opt into pixel shift");
        const int idle=5000+(500<<16),normal=1000+(250<<16),active=1000+(100<<16);
        Check(Send(PaintProbe,20,0)==idle,"Home standby schedule");
        Check(Send(PaintProbe,20,1)==active&&Send(PaintProbe,20,2)==active,"Capture and probe must not inherit standby timing");
        Click(445,30);
        Check(Send(PaintProbe,20,0)==normal,"Capture settings should use the saved hardware interval");
        Click(693,667);
        Check(Send(PaintProbe,20,0)==idle,"Cancel must restore home standby timing");
        OpenAppearance();
        Check(Send(PaintProbe,20,0)==normal,"Appearance editor inherited standby timing");
        byte[] old=Snapshot(null);
        Click(176,659);
        Check(RegionDifference(old,Snapshot(null),24,640,206,680)>50,"OLED switch did not change");
        string shifted=saved.Replace("HudOledShift=0","HudOledShift=1");
        Check(File.ReadAllText(Ini)==shifted,"OLED switch did not save immediately");
        Back(true);
        Check(File.ReadAllText(Ini)==shifted&&Send(PaintProbe,20,0)==idle,"Saving OLED changed other preferences or cadence");
        Check(Send(PaintProbe,15,0)==1,"Physical pixel movement, return to anchor or main-window isolation failed");
        Check(File.ReadAllText(Ini)==shifted,"Movement must not write the INI");
        OpenAppearance();Click(85,662);Back();
        Check(File.ReadAllText(Ini)==saved,"Turning off pixel shift must keep all saved settings");
        Console.WriteLine("Standby cadence, OLED opt-in, 24 one-pixel steps, fixed main window, no redraws and exact anchor restoration passed.");
    }
    private static void CheckSkins()
    {
        string saved=File.ReadAllText(Ini);
        Check(saved.Contains("WindowSkin=0") && Hud("HudSkin")=="0","Classic skins must be the default");
        string windowOnly=saved.Replace("WindowSkin=0","WindowSkin=1");
        string overlayOnly=saved.Replace("HudSkin=0","HudSkin=1");
        string both=windowOnly.Replace("HudSkin=0","HudSkin=1");
        string midnight=saved.Replace("WindowSkin=0","WindowSkin=2").Replace("HudSkin=0","HudSkin=2");
        string terracotta=saved.Replace("WindowSkin=0","WindowSkin=3").Replace("HudSkin=0","HudSkin=3");
        byte[] home=Snapshot(null);

        OpenSkins();
        byte[] picker=Snapshot("skins-classic.png");
        Check(RegionDifference(home,picker,520,70,860,393)>2000,"Skin picker did not open in the corner");
        Click(800,123);PickSkin(775,182,overlayOnly);
        byte[] hud=Snapshot(null);
        Check(Counters()[3]==0 && RegionDifference(picker,hud,520,302,864,348)>40 &&
              RegionDifference(picker,hud,24,138,410,460)==0,"HUD-only preview affected the dashboard or missed its sample");
        Click(688,123);PickSkin(775,182,both);
        Check(RegionDifference(hud,Snapshot(null),24,138,410,460)>100 &&
              Counters()[3]==0,"Window skin failed to update with the picker open");
        Escape();
        byte[] glass=Snapshot(null);
        Check(Counters()[3]==0 && Difference(home,glass)>1000 && File.ReadAllText(Ini)==both,"Escape reverted the skin");
        OpenSkins();PickSkin(600,182,saved);CloseSkins();
        Check(Difference(home,Snapshot(null))==0,"Close icon lost restored Classic skin");
        OpenSkins();PickSkin(775,182,both);Click(324,30);
        Check(!SearchShown() && Difference(glass,Snapshot(null))==0 && File.ReadAllText(Ini)==both,
              "Outside click activated a covered control or reverted a saved skin");

        OpenSkins();Click(688,123);PickSkin(600,182,overlayOnly);CloseSkins();
        Check(File.ReadAllText(Ini)==overlayOnly && RegionDifference(home,Snapshot(null),24,138,876,460)==0,
              "HUD-only skin altered the dashboard");
        Click(324,30);
        Search("VRAM temperature");
        Click(530,94); // keep the current metric search and a saved overlay change while choosing a skin
        OpenSkins();PickSkin(775,182,both.Replace("HudKeepVisible=0","HudKeepVisible=1"));
        Check(!SearchShown(),"Skin click dismissed the picker");
        CloseSkins();
        Check(SearchShown() && Field(312)=="VRAM temperature","Skin change lost the active search");
        Click(530,94);Back(true);
        Check(File.ReadAllText(Ini)==both,"Leaving Metrics reverted the skin");
        byte[] enabled=Sweep("Glass.Home","glass-home.png");
        Check(RegionDifference(home,enabled,24,138,876,460)>100 &&
              RegionDifference(home,enabled,24,517,876,682)>100,"Glass missing on a dashboard panel");
        Click(324,30);
        Sweep("Glass.Metrics","glass-metrics.png",312);
        Click(356,91);Click(196,137);Back();
        Check(Hud("HudSingleRow")=="1" && Hud("HudSkin")=="1" && Send(PaintProbe,10,0)!=0,
              "Glass HUD did not fit the monitor or lost click-through");
        OpenAppearance();Click(84,137);Back();
        Check(File.ReadAllText(Ini)==both,"Layout change altered a skin");

        OpenAppearance();
        OpenSkins();
        Sweep("Skins","skins-glass.png");
        Click(800,123);PickSkin(600,182,windowOnly);CloseSkins();
        Check(!SearchShown() && File.ReadAllText(Ini)==windowOnly,"Lost the window-only skin");
        Sweep("Appearance","glass-appearance.png");
        Back();
        Click(445,30);
        Sweep("Glass.Capture","glass-capture.png",310,311);
        Click(355,473); // 250 ms is a draft change, independent of the skin
        OpenSkins();PickSkin(600,258,midnight);CloseSkins();
        Check(Field(310)=="250" && File.ReadAllText(Ini)==midnight,"Midnight lost the refresh draft or changed other settings");
        Sweep("Midnight.Capture","midnight-capture.png",310,311);
        Click(693,667);
        byte[] night=Sweep("Midnight.Home","midnight-home.png");
        Check(RegionDifference(home,night,24,138,876,460)>1000 && RegionDifference(home,night,24,517,876,682)>1000,
              "Midnight dashboard not themed");
        OpenSkins();Click(800,123);PickSkin(775,258,midnight.Replace("HudSkin=2","HudSkin=3"));CloseSkins();
        Check(File.ReadAllText(Ini)==midnight.Replace("HudSkin=2","HudSkin=3") && Difference(night,Snapshot(null))==0,
              "Terracotta HUD changed Midnight window");
        OpenSkins();Click(688,123);PickSkin(775,258,terracotta);CloseSkins();
        Check(File.ReadAllText(Ini)==terracotta,"Terracotta window changed the HUD or another setting");
        byte[] warm=Sweep("Terracotta.Home","terracotta-home.png");
        Check(RegionDifference(home,warm,24,138,876,460)>1000 && RegionDifference(home,warm,24,517,876,682)>1000,
              "Terracotta dashboard not themed");
        Click(445,30);Click(355,473);
        OpenSkins();PickSkin(600,160,saved);CloseSkins();
        Check(Field(310)=="250" && File.ReadAllText(Ini)==saved,
              "Classic preset lost the refresh draft or wrote settings outside its scope");
        Click(693,667);
        Check(File.ReadAllText(Ini)==saved && Difference(home,Snapshot(null))==0,
              "Skin round trip did not restore the original configuration and dashboard");
        Console.WriteLine("Four instant skin presets, independent window and HUD, dismissal, mixed profiles and Capture draft isolation passed.");
    }
    private static void Test()
    {
        byte[] home = Sweep("Home", "hover-home.png");
        for (int id = 1; id <= 3; ++id)
        {
            // Inject the old message directly into this HWND only. No key event
            // is generated and no system-wide shortcut is registered.
            Send(0x0312, id, ((0x76 + id) << 16) | 3);
            Send(PaintProbe, 0, 0);
            Check(Difference(home, Snapshot(null)) == 0, "WM_HOTKEY changed idle UI " + id);
        }
        Click(765, 30);
        Check(Hud("HudVisible")=="0" && Difference(home, Snapshot(null)) > 10, "Overlay switch did not toggle and persist");
        Click(765, 30);
        Check(Hud("HudVisible")=="1" && Difference(home, Snapshot(null)) == 0, "Overlay switch did not recover");
        CheckEditor();
        Check(Difference(home, Snapshot(null)) == 0, "Restoring settings and leaving the editor changed home");
        Click(445, 30);
        Page();
        Click(355, 473); Click(574, 569);
        Check(Field(310) == "250" && Field(311) == "3000", "Refresh presets failed");
        Sweep("Refresh", null, 310, 311);
        string onDisk=File.ReadAllText(Ini);
        Click(804,141);
        Check(Send(PaintProbe,22,0)==1 && File.ReadAllText(Ini)==onDisk,"Capture help did not open or saved the draft");
        Check(Field(310) == "250" && Field(311) == "3000", "Hover changed edit values");
        Click(693, 667);
        Page();
        Check(Difference(home, Snapshot(null)) == 0, "Refresh cancel did not return to home");
        // The status line changes with the auto-detection switch. Compare its
        // checkbox region independently, then restore the original disabled state.
        Click(111, 112);
        byte[] enabled = Snapshot(null);
        Click(111, 112);
        byte[] disabled = Snapshot(null);
        Check(AutoMarkDifference(enabled, home) > 20 && AutoMarkDifference(disabled, home) == 0,
              "Auto-detection checkbox");
        Console.WriteLine("Idle WM_HOTKEY 1/2/3 unchanged. Overlay, tabs, presets, cancel and auto toggles passed.");
        CheckImmediateMetrics();
        CheckDeviceGroups();
        CheckShortcuts();
        CheckAppearance();
        CheckSingleRow();
        string grouped=File.ReadAllText(Ini);
        Check(Send(PaintProbe,23,0)==1 && File.ReadAllText(Ini)==grouped,
              "Active HUD did not switch layouts while the editor remained open");
        Console.WriteLine("Capture help dispatch and live grouped / strip / grouped switching passed.");
        CheckKeepVisible();
        CheckSkins();
        CheckStandbyAndOled();
        Check(Send(PaintProbe,14,0)==1,"Foreground, other app, pin switch and HUD visibility did not stay in sync");
        // Check persistence before the HUD fixture substitutes its own
        // in-memory selection for the geometry and chart tests below.
        string before=File.ReadAllText(Ini);
        Check(before.Contains("ExportOnEnd=0"),"Automatic export must be opt-in");
        Click(674,100);
        Check(File.ReadAllText(Ini)==before.Replace("ExportOnEnd=0","ExportOnEnd=1"),"End export switch changed unrelated settings");
        Click(714,100);
        Check(File.ReadAllText(Ini)==before,"End export off did not restore preferences");
        Thread.Sleep(260);
        Check(Send(PaintProbe,13,0)==-1 && Counters()[3]==0,"Export transition did not settle");
        long large = Send(PaintProbe, 4, 0);
        long strip = Send(PaintProbe, 5, 0);
        int lw = (int)(large & 65535), lh = (int)(large >> 16);
        int sw = (int)(strip & 65535), sh = (int)(strip >> 16);
        Check(sw>0 && sh>0 && Math.Abs(lw*138-lh*406)<415 && Math.Abs(sw*36-sh*306)<320 &&
              Math.Abs(sw*406-lw*306)<500 && sh<lh,"HUD layout, click-through or activation");
        Console.WriteLine("Cloaked native HUD {0}x{1}, strip {2}x{3}. Click-through and no-activate passed.", lw,lh,sw,sh);
        Check(Send(PaintProbe,6,0)==1,"HUD did not follow the bottom-left anchor, 17 px font, inset or repeated alpha submission");
        Console.WriteLine("Bottom-left placement, scaled 17 px font, inset and 100/0 percent alpha uploads passed.");
        byte[] chart = Snapshot(null);
        // Exercise both tooltip alignments. Moving up into the former button
        // should clear the tooltip without turning the header into an action.
        int[] curveX = { 58, 580, 789 }, headerX = { 610, 749, 850 };
        for (int i = 0; i < headerX.Length; ++i)
        {
            CheckChartHover(chart, curveX[i]);
            int x = headerX[i];
            Send(0x0200,0,PointAt(x,280));
            Send(PaintProbe,0,0);
            Check(Difference(chart,Snapshot(null))==0,"Chart header highlighted or retained a tooltip");
            Click(x,280);
            Check(Counters()[3]==0 && Difference(chart,Snapshot(null))==0,
                  "Inactive chart header changed the view or left stale pixels at x=" + x);
        }
        CheckChartHover(chart, 580);
        Leave();Send(PaintProbe,0,0);
        Check(Counters()[3]==0 && Difference(chart,Snapshot(null))==0,"Chart left stale points");
        Console.WriteLine("Chart tooltips and inactive chart header passed.");
        Check(Send(PaintProbe,8,0)==1 && Send(PaintProbe,12,0)==0,"Disabled auto export wrote a file");
        Check(Send(PaintProbe,11,0)==1,"Cannot set up manual capture");
        Click(445,30);Click(803,91);
        for(int n=0;n<100&&Send(PaintProbe,12,0)==2;n++)Thread.Sleep(25);
        Check(Send(PaintProbe,12,0)==1,"Manual export in Capture did not finish");
        Click(690,666);
        Click(714,100);
        Thread.Sleep(260);
        Check(Send(PaintProbe,13,0)==-1 && Counters()[3]==0,"Export transition did not settle");
        Check(Send(PaintProbe,8,0)==1,"Game exit did not schedule automatic export");
        Check(Send(PaintProbe,9,0)==1,"Failed to request save and close");
        Check(bench.WaitForExit(4500),"Save before closing timed out");
        var folder=Path.Combine(Build,"reports");
        foreach(string game in new[]{"PreviousTest","CurrentTest","ManualTest","DisabledTest"}){
            int found=0;
            foreach(string path in Directory.GetFiles(folder,"frames-"+game+"-*.csv")){
                if(!path.EndsWith("-"+bench.Id+".csv",StringComparison.OrdinalIgnoreCase)||
                   File.GetLastWriteTimeUtc(path)<bench.StartTime.ToUniversalTime().AddSeconds(-1))continue;
                var lines=File.ReadAllLines(path);
                var meta=File.ReadAllText(Path.ChangeExtension(path,".json"));
                bool prior=game=="PreviousTest";
                Check(lines.Length==(prior?2:3)&&lines[0]=="Frame,ElapsedMs,FrameTimeMs"&&
                      lines[lines.Length-1]==(prior?"1,7.000,7.000":"2,9.000,5.000")&&
                      meta.Contains(game+".exe")&&meta.Contains(prior?"RTSS":"PresentMon ETW"),
                      "Exported capture mismatched "+game);
                found++;
            }
            Check(found==(game=="DisabledTest"?0:1),"Unexpected capture count for "+game+" "+found);
        }
        Console.WriteLine("Auto CSV switch, animation, disabled stop, manual export, process exit and silent close passed.");
    }
    private static void Run(string exe, string args, Action test)
    {
        panel = IntPtr.Zero;
        using (bench = Process.Start(new ProcessStartInfo(exe, args) {
            WorkingDirectory = Root, UseShellExecute = false, CreateNoWindow = true
        }))
        {
            try { bench.WaitForInputIdle(4000); Discover(); test(); }
            finally
            {
                if (Owns(panel) && ClassName(panel) == "FrameLiteNative")
                    PostMessageW(panel, 0x0010, IntPtr.Zero, IntPtr.Zero);
                Check(bench.WaitForExit(4500), "Benchmark exit timeout");
            }
            Check(bench.ExitCode == 0, "Benchmark exited with code " + bench.ExitCode);
        }
    }
    public static int Main()
    {
        try
        {
            SetProcessDpiAwarenessContext(new IntPtr(-4));
            var exe = Path.Combine(Build, "hover-bench.exe");
            Check(Path.GetFileName(Build).Equals("build", StringComparison.OrdinalIgnoreCase) && File.Exists(exe),
                  "The test and hover-bench.exe must both be under build");
            byte[] prior = File.Exists(Ini) ? File.ReadAllBytes(Ini) : null;
            try
            {
                // Simulate an older configuration that interleaves three devices.
                string original="[Hardware]\r\nEnabled=0\r\nColumns=3\r\n" +
                    "Order=gpu.usage,cpu.usage,gpu.temp,ram.used,gpu.power,gpu.memory\r\n" +
                    "[Frames]\r\nShowNote=1\r\nMetrics=fps,low1,low01,avg\r\n" +
                    "[Interface]\r\nLanguage=zh-CN\r\n";
                File.WriteAllText(Ini,original,Encoding.ASCII);
                Run(exe, "--refresh-test-en", CheckEnglish);
                File.WriteAllText(Ini,original,Encoding.ASCII);
                Run(exe, "--refresh-test-zh", Test);
            }
            finally { if (prior == null) File.Delete(Ini); else File.WriteAllBytes(Ini, prior); }
            return 0;
        }
        catch (Exception error) { Console.Error.WriteLine(error); return 1; }
    }
}
