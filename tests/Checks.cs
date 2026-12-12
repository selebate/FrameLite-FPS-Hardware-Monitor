using System;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Imaging;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Windows.Forms;
using System.Globalization;

namespace FrameLite
{
    internal static class Checks
    {
        private sealed class Preview : Dashboard
        {
            public IntPtr ProbeWindow;
            protected override IntPtr ForegroundWindow() { return ProbeWindow; }
            protected override bool ShowWithoutActivation { get { return true; } }
            [DllImport("dwmapi.dll")]
            private static extern int DwmSetWindowAttribute(IntPtr hwnd, int attribute, ref int value, int size);
            public Preview()
            {
                StartPosition = FormStartPosition.Manual;
                ShowInTaskbar = false;
                Location = new Point(SystemInformation.VirtualScreen.Left - Width - 200,0);
                int cloak = 1;
                Marshal.ThrowExceptionForHR(DwmSetWindowAttribute(Handle,13,ref cloak,4));
                Marshal.ThrowExceptionForHR(DwmSetWindowAttribute(Get<Hud>(this,"hud").Handle,13,ref cloak,4));
            }
        }
        private static void Check(bool value, string reason)
        {
            if (!value) throw new Exception(reason);
        }
        private static void Near(double value, double expected)
        {
            Check(Math.Abs(value - expected) < 0.000001, value + " != " + expected);
        }
        private static T Get<T>(Dashboard form, string field)
        {
            return (T)typeof(Dashboard).GetField(field, BindingFlags.Instance | BindingFlags.NonPublic).GetValue(form);
        }
        private static void Live()
        {
            using (var form = new Preview())
            using (var probe = new Process())
            {
                form.Show(); Application.DoEvents();
                probe.StartInfo = new ProcessStartInfo("tests\\Probe.exe", "--handle") {
                    UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true
                };
                probe.Start();
                // Feed only the test window as foreground. Never take focus from the desktop.
                form.ProbeWindow = new IntPtr(long.Parse(probe.StandardOutput.ReadLine()));
                var output = probe.StandardOutput.ReadToEndAsync();
                Get<CheckBox>(form, "hardware").Checked = true;
                Check(Get<CheckBox>(form, "automatic").Checked, "detection enabled by default");
                var self = Process.GetCurrentProcess();
                var start = self.TotalProcessorTime;
                var watch = Stopwatch.StartNew();
                bool recorded = false, early = false, recovered = false;
                double manualStop = 0;
                while (!probe.HasExited && watch.Elapsed.TotalSeconds < 38)
                {
                    Application.DoEvents();
                    System.Threading.Thread.Sleep(30);
                    var r = Get<Reading>(form, "data");
                    if (!early && r.Count > 0)
                    {
                        var hud = Get<Hud>(form, "hud");
                        var session = Get<Session>(form, "session");
                        Check(session != null && session.Pid == probe.Id && hud.Visible, "automatic selection and HUD");
                        Check(r.Count < 1000 && r.Game != null && r.Game.Count > 0 && r.Game.One > 0 &&
                            r.Game.One == r.Game.Tenth && PaintKit.Metric(r,2) != "—", "early Low");
                        early = true;
                        Console.WriteLine("Auto HUD: n={0} game n={1} values={2}/{3}/{4}", r.Count, r.Game.Count,
                                          r.Game.Fps,r.Game.One,r.Game.Tenth);
                        using (var bmp = new Bitmap(hud.Width, hud.Height))
                        {
                            hud.DrawToBitmap(bmp, new Rectangle(Point.Empty,bmp.Size));
                            bmp.Save("tests/hud.png", ImageFormat.Png);
                        }
                    }
                    if (early && manualStop == 0 && watch.Elapsed.TotalSeconds > 4)
                    {
                        Get<Button>(form, "toggle").PerformClick();
                        manualStop = watch.Elapsed.TotalSeconds;
                    }
                    if (manualStop > 0 && watch.Elapsed.TotalSeconds > manualStop + 1)
                    {
                        Check(Get<Session>(form, "session") == null, "no automatic restart after manual stop");
                        var auto = Get<CheckBox>(form,"automatic");
                        auto.Checked = false; auto.Checked = true;
                        manualStop = -1;
                    }
                    if (!recorded && watch.Elapsed.TotalSeconds > 26)
                    {
                        var reading = Get<Reading>(form, "data");
                        var game = reading.Game;
                        recovered = game != null && game.Count > 0 && game.Count < 200 && game.One > 4 && game.One == game.Tenth;
                        if (game != null) Console.WriteLine("After spike: n={0}, FPS/1%/0.1%={1}/{2}/{3}",game.Count,game.Fps,game.One,game.Tenth);
                        Console.WriteLine("Panel: n={0} avg={1:F2} ms={2:F3}, {3}", reading.Count,
                            reading.Average, reading.WorstMs, Get<string>(form, "hardwareText"));
                        using (var bmp = new Bitmap(form.Width, form.Height))
                        {
                            form.DrawToBitmap(bmp, new Rectangle(Point.Empty, bmp.Size));
                            bmp.Save("tests/live.png", ImageFormat.Png);
                        }
                        recorded = reading.Count > 1000 && reading.WorstMs > 280;
                    }
                }
                Console.WriteLine("UI + sensors: CPU {0:F0} ms/{1:F1} seconds", (self.TotalProcessorTime-start).TotalMilliseconds, watch.Elapsed.TotalSeconds);
                Check(probe.HasExited, "probe duration exceeded");
                Console.WriteLine(output.GetAwaiter().GetResult());
                for (int i = 0; i < 65; ++i) { Application.DoEvents(); System.Threading.Thread.Sleep(30); }
                Check(Get<Session>(form, "session") == null, "stop after process exit");
                Check(Get<Reading>(form, "data").Count > 1000, "retained after exit");
                form.Close();
                Check(early && recovered && manualStop == -1 && recorded && probe.ExitCode == 0, "stats/real RTSS");
            }
        }
        [STAThread]
        private static void Main(string[] args)
        {
            Application.EnableVisualStyles();
            if (args.Length > 0 && args[0] == "--live") { Live(); return; }
            RecentFrameChecks.Run();
            var first = new Statistics(120);
            first.Add(16);
            var firstRead = first.Read(true);
            for (int col = 0; col < 3; ++col)
                Check(PaintKit.Metric(firstRead, col) == "63", "first interval on HUD");
            first.Clear(); first.Add(2100);
            Check(PaintKit.Metric(first.Read(true),1) == "0", "long interval renders a literal zero");
            first.Clear();
            for (int i = 0; i < 100; ++i) first.Add(10);
            first.Add(300);
            Near(first.Read().Game.One, 3);
            for (int i = 0; i < 100; ++i) first.Add(10);
            Near(first.Read().Game.One, 3);
            first.Add(0.001);
            Near(first.Read().Game.One, 100);
            var detector = new AutoTarget();
            Check(!detector.Observe(2,0x20015,0x10007,1023,8100,"test.exe"), "wait for cursor");
            Check(detector.Observe(2,0x20015,0x10007,0,8100,"test.exe"), "wrap cursor");
            Check(!detector.Observe(2,0x20015,0x10007,1,8500,"chrome.exe"), "ignore browser");
            var stats = new Statistics(60);
            stats.Add(-100); stats.Add(0); stats.Add(double.NaN); stats.Add(double.PositiveInfinity);
            Check(stats.Read().Count == 0, "invalid frames");
            for (int i = 0; i < 99; i++) stats.Add(10);
            Near(stats.Read().Game.One, 100);
            stats.Add(10);
            Near(stats.Read().Game.One, 100);
            for (int i = 0; i < 899; ++i) stats.Add(10);
            Near(stats.Read().Game.Tenth, 100);
            stats.Add(310);
            Reading r = stats.Read();
            Near(r.Game.Fps, 70);
            Near(r.Average, 1000000.0 / 10300);
            Near(r.Game.One, 3); Near(r.Game.Tenth, 3);
            Near(r.WorstMs, 310); Near(r.Peaks[119], 310);
            Near(r.Peaks[118], 0); Near(r.Peaks[116], 10);
            Check(stats.Export()[999] == 310000, "chronological export");
            stats.Clear();
            // A possible distribution with the observed duration, not recorded game data.
            for (int i = 0; i < 2880; ++i) stats.Add(i < 640 ? 7.299 : 7.298);
            stats.Add(294.120);
            r = stats.Read();
            Near(r.Seconds, 21.313);
            Near(r.WorstMs, 294.120);
            // End timestamps include the spike itself and the frame just before it.
            int expected = 2 + (1000000 - 294120) / 7298;
            Near(r.Game.Count, expected); Near(r.Game.One, 3); Near(r.Game.Tenth, 3);
            Console.WriteLine("Synthetic 21.313s | FPS/1%/0.1%={0}/{1}/{2}", r.Game.Fps, r.Game.One, r.Game.Tenth);
            for (int i = 0; i < 6000; i++) stats.Add(10);
            Near(stats.Read().WorstMs, 10); Near(stats.Read().Seconds, 60);
            Near(stats.Read().Count, 6000); Near(stats.Read().Game.Tenth, 100);
            stats.Clear();
            var input = new PresentStream(42, stats);
            input.Line("Application,ProcessID,SwapChainAddress,Runtime,TimeInSeconds,MsBetweenPresents,MsInPresentAPI");
            Check(input.Valid, "header");
            input.Line("app.exe,41,0x99,DXGI,1,10,3");
            input.Line("app.exe,42,0x99,DXGI,1,NA,3");
            input.Line("app,name.exe,42,0x99,DXGI,1,8.25,3");
            for (int i = 0; i < 100; i++)
            {
                input.Line("app.exe,42,0x99,DXGI,2,8.25,3");
                if (i % 10 == 0) input.Line("app.exe,42,0x98,DXGI,2,28.25,3");
            }
            Near(stats.Read().Count, 101); Near(stats.Read().WorstMs, 8.25);
            for (int i = 0; i < 100; ++i) input.Line("app.exe,42,0x98,DXGI,3,12.25,3");
            Near(stats.Read().Average, 1000.0 / 12.25);
            for (int i = 0; i < 200; ++i)
                input.Line(i % 2 == 0 ? "t.exe,42,0x4,DXGI,3,18,1" : "t.exe,42,0x5,DXGI,3,26,1");
            Check(stats.Read().Count >= 60 && stats.Read().Count < 80, "stable fallback chain");
            Check(stats.Read().WorstMs == 18 || stats.Read().WorstMs == 26, "new chain");
            input.Clear();
            input.Line("app.exe,42,0x4,DXGI,4,1200,0");
            input.Line("app.exe,42,0x5,DXGI,4,1200,0");
            Near(stats.Read().Count, 0);
            var watch = Stopwatch.StartNew();
            var rng = new Random(12345);
            for (int i = 0; i < 100000; i++) stats.Add(4.5 + rng.NextDouble() * 3);
            Reading review = stats.Read();
            Console.WriteLine("100k generated intervals, retained {0}, {1:F1} ms including final read", review.Count, watch.Elapsed.TotalMilliseconds);
            if (args.Length > 0 && args[0] == "--preview")
            {
                using (var form = new Preview())
                {
                    form.Show();
                    Application.DoEvents();
                    using (var pic = new Bitmap(form.Width, form.Height))
                    {
                        form.DrawToBitmap(pic, new Rectangle(Point.Empty, pic.Size));
                        pic.Save("tests/idle.png", ImageFormat.Png);
                        typeof(Dashboard).GetField("data", BindingFlags.Instance | BindingFlags.NonPublic).SetValue(form, review);
                        typeof(Dashboard).GetField("status", BindingFlags.Instance | BindingFlags.NonPublic).SetValue(form, "统计演示    ·    模拟数据");
                        typeof(Dashboard).GetField("lastGame", BindingFlags.Instance | BindingFlags.NonPublic).SetValue(form, "示例");
                        form.DrawToBitmap(pic, new Rectangle(0,0,pic.Width,pic.Height));
                        pic.Save("tests/preview.png", ImageFormat.Png);
                    }
                    form.Close();
                }
            }
            Console.WriteLine("All checks passed");
        }
    }
}
