using System;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using System.Threading;
#if !RUNNER
using System.Drawing;
using System.Reflection;
using System.Windows.Forms;
#endif

namespace FrameLite
{
#if !RUNNER
    // Exercise the original dashboard, automatic RTSS detection and HUD. Only
    // this test's simulation of the foreground window differs from live use.
    internal sealed class LegacyBench : Dashboard
    {
        [DllImport("dwmapi.dll")]
        private static extern int DwmSetWindowAttribute(IntPtr hwnd, int attribute, ref int value, int size);
        [DllImport("user32.dll")] private static extern bool SetProcessDPIAware();
        [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(IntPtr hwnd, out int id);
        [DllImport("user32.dll")] private static extern bool ShowWindow(IntPtr hwnd, int command);

        private sealed class PaintCount : NativeWindow
        {
            internal int Value;
            protected override void WndProc(ref Message m)
            {
                if (m.Msg == 0x000F) Value++;
                base.WndProc(ref m);
            }
        }

        private const string Report = @"build\legacy-result.txt";
        private readonly Stopwatch clock = Stopwatch.StartNew();
        private readonly PaintCount hudPaints = new PaintCount();
        private readonly FieldInfo dataField = Field("data");
        private readonly IntPtr probe;
        private readonly int probePid;
        private readonly bool sensors;
        private long ended = -1, firstMs;
        private int panelPaints;
        private RecentFrameReading first;
        private bool sensorReading;
        private bool minimized;
        private static FieldInfo Field(string name)
        {
            return typeof(Dashboard).GetField(name, BindingFlags.Instance | BindingFlags.NonPublic);
        }
        private static void Cloak(IntPtr handle)
        {
            int cloak = 1;
            Marshal.ThrowExceptionForHR(DwmSetWindowAttribute(handle, 13, ref cloak, 4));
        }
        private LegacyBench(IntPtr window, bool sampleSensors)
        {
            probe = window;
            sensors = sampleSensors;
            if (GetWindowThreadProcessId(probe, out probePid) == 0) throw new ArgumentException("Invalid probe HWND");
            StartPosition = FormStartPosition.Manual;
            ShowInTaskbar = false;
            Location = new Point(SystemInformation.VirtualScreen.Left - Width - 200, 0);
            Cloak(Handle);
            var hud = (Hud)Field("hud").GetValue(this);
            Cloak(hud.Handle);
            hudPaints.AssignHandle(hud.Handle);
            ((CheckBox)Field("hardware").GetValue(this)).Checked = sensors;
            // Observe each normal update after Dashboard's handler. No polling loop.
            ((System.Windows.Forms.Timer)Field("timer").GetValue(this)).Tick += Observe;
        }
        protected override IntPtr ForegroundWindow() { return probe; }
        protected override bool ShowWithoutActivation { get { return true; } }
        protected override void OnPaint(PaintEventArgs e)
        {
            ++panelPaints;
            base.OnPaint(e);
        }
        private void Observe(object sender, EventArgs e)
        {
            long ms = clock.ElapsedMilliseconds;
            if (ms>=2400 && !minimized) {
                ShowWindow(Handle,7); // SW_SHOWMINNOACTIVE
                minimized=true;
            }
            if (first == null)
            {
                var r = (Reading)dataField.GetValue(this);
                if (r.Game != null && r.Game.Count > 0) { first = r.Game; firstMs = ms; }
            }
            if (sensors && !sensorReading)
                sensorReading = !string.IsNullOrEmpty((string)Field("hardwareText").GetValue(this));
            int pid;
            if (ended < 0 && (GetWindowThreadProcessId(probe, out pid) == 0 || pid != probePid)) ended = ms;
            if ((ended >= 0 && ms - ended >= 1800) || ms >= 35000) Close();
        }
        private static string FormatGame(RecentFrameReading r)
        {
            return r == null ? "none" : string.Format("n={0} fps={1} low1={2} low01={3}", r.Count, r.Fps, r.One, r.Tenth);
        }
        protected override void OnFormClosed(FormClosedEventArgs e)
        {
            var r = (Reading)dataField.GetValue(this);
            bool ok = first != null && r.Count > 1000 && r.WorstMs > 280 && WindowState==FormWindowState.Minimized &&
                      hudPaints.Value > 5 && ended >= 0 && (!sensors || sensorReading);
            File.WriteAllText(Report, string.Format(CultureInfo.InvariantCulture,
                "legacy ok={0} sensors={1} sensorData={2} panelPaints={3} hudPaints={4}\r\n" +
                "first ms={5} {6}\r\nend {7} frames={8} avg={9:F3} worstMs={10:F3} elapsedMs={11}\r\n",
                ok, sensors, sensorReading, panelPaints, hudPaints.Value, firstMs, FormatGame(first),
                FormatGame(r.Game), r.Count, r.Average, r.WorstMs, clock.ElapsedMilliseconds));
            if (!ok) Environment.ExitCode = 2;
            hudPaints.ReleaseHandle();
            base.OnFormClosed(e);
        }
        [STAThread]
        private static int Main(string[] args)
        {
            try
            {
                Thread.CurrentThread.CurrentCulture = CultureInfo.InvariantCulture;
                SetProcessDPIAware();
                Application.SetUnhandledExceptionMode(UnhandledExceptionMode.ThrowException);
                Application.EnableVisualStyles();
                Application.SetCompatibleTextRenderingDefault(false);
                using (var window = new LegacyBench(new IntPtr(long.Parse(args[0])), args.Length > 1 && args[1] == "sensors"))
                    Application.Run(window);
                return Environment.ExitCode;
            }
            catch (Exception ex)
            {
                File.WriteAllText(Report, "legacy error: " + ex);
                return 1;
            }
        }
    }
#else
    internal static class CompareRunner
    {
        private delegate bool EnumCallback(IntPtr window, IntPtr param);
        [DllImport("user32.dll")] private static extern bool EnumWindows(EnumCallback callback, IntPtr param);
        [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(IntPtr hwnd, out int pid);
        [DllImport("user32.dll", CharSet=CharSet.Unicode)] private static extern int GetClassName(IntPtr h,System.Text.StringBuilder cls,int n);
        [DllImport("user32.dll")] private static extern bool GetClientRect(IntPtr h, out System.Drawing.Rectangle rc);
        [DllImport("user32.dll")] private static extern bool SetProcessDPIAware();
        [DllImport("user32.dll")] private static extern bool PrintWindow(IntPtr hwnd, IntPtr dc, uint flags);
        // Only the two cloaked windows of the test build. Run after CPU metering.
        private static void Capture(int testPid)
        {
            SetProcessDPIAware();
            EnumWindows(delegate(IntPtr h, IntPtr arg) {
                int pid;
                GetWindowThreadProcessId(h,out pid);
                if(pid!=testPid)return true;
                var cls = new System.Text.StringBuilder(96);
                GetClassName(h,cls,cls.Capacity);
                if(cls.ToString()!="FrameLiteNative" && cls.ToString()!="FrameLiteOverlay")return true;
                System.Drawing.Rectangle rc;
                if(!GetClientRect(h,out rc) || rc.Width<50 || rc.Height<50)return true;
                using(var bmp=new System.Drawing.Bitmap(rc.Width,rc.Height,System.Drawing.Imaging.PixelFormat.Format24bppRgb))
                {
                    using(var g=System.Drawing.Graphics.FromImage(bmp))
                    {
                        var dc=g.GetHdc();
                        try { if(!PrintWindow(h,dc,1))return true; }
                        finally { g.ReleaseHdc(dc); }
                    }
                    bmp.Save("build/"+cls.ToString()+".png",System.Drawing.Imaging.ImageFormat.Png);
                }
                return true;
            }, IntPtr.Zero);
        }
        [DllImport("kernel32.dll", SetLastError = true)]
        private static extern bool QueryProcessCycleTime(IntPtr process, out ulong cycles);
        [StructLayout(LayoutKind.Sequential)]
        private struct Memory
        {
            public uint Size, Faults;
            public ulong PeakWorkingSet, WorkingSet, PeakPaged, Paged, PeakNonpaged, Nonpaged;
            public ulong Pagefile, PeakPagefile, PrivateBytes;
        }
        [DllImport("psapi.dll", SetLastError = true)]
        private static extern bool GetProcessMemoryInfo(IntPtr process, out Memory counters, int bytes);

        private sealed class Meter
        {
            private readonly Process process;
            private readonly string name;
            private int samples;
            private ulong baseCycles, cycleDelta;
            private double baseMs, cpuMs, sumWorking, sumPrivate;
            public Meter(string label, Process p) { name = label; process = p; }
            public void Sample()
            {
                if (process.HasExited) throw new InvalidOperationException(name + " exited during measurement");
                Memory m;
                ulong cycles;
                if (!GetProcessMemoryInfo(process.Handle, out m, Marshal.SizeOf(typeof(Memory))) ||
                    !QueryProcessCycleTime(process.Handle, out cycles))
                    throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
                double ms = process.TotalProcessorTime.TotalMilliseconds;
                if (samples == 0) { baseMs = ms; baseCycles = cycles; }
                cpuMs = ms - baseMs;
                cycleDelta = cycles - baseCycles;
                sumWorking += m.WorkingSet;
                sumPrivate += m.PrivateBytes;
                ++samples;
            }
            public void Print()
            {
                double scale = 1048576.0 * samples;
                Console.WriteLine("{0}: cpuMs={1:F3} cycles={2} avgPrivateMiB={3:F3} avgWorkingSetMiB={4:F3} samples={5}",
                    name, cpuMs, cycleDelta, sumPrivate / scale, sumWorking / scale, samples);
            }
        }

        private static Process Launch(string name, string arguments, bool pipe)
        {
            return Process.Start(new ProcessStartInfo(Path.GetFullPath(@"build\" + name + ".exe"), arguments)
            {
                WorkingDirectory = Environment.CurrentDirectory, UseShellExecute = false,
                CreateNoWindow = true, RedirectStandardOutput = pipe
            });
        }
        private static bool PrintReport(string file, DateTime since)
        {
            if (!File.Exists(file) || File.GetLastWriteTimeUtc(file) < since)
            {
                Console.Error.WriteLine("Missing fresh result: " + file);
                return false;
            }
            Console.WriteLine(File.ReadAllText(file).TrimEnd());
            return true;
        }
        private static int Run(bool sensors)
        {
            var since = DateTime.UtcNow;
            using (var probe = Launch("Probe", "--handle", true))
            {
                var first = probe.StandardOutput.ReadLineAsync();
                long hwnd;
                if (!first.Wait(6000) || !long.TryParse(first.Result, out hwnd) || hwnd == 0)
                    throw new InvalidOperationException("No HWND received from Probe");
                var output = probe.StandardOutput.ReadToEndAsync();
                string args = hwnd.ToString(CultureInfo.InvariantCulture) + (sensors ? " sensors" : "");
                using (var legacy = Launch("legacy-bench", args, false))
                using (var native = Launch("native-bench", args, false))
                {
                    var clock = Stopwatch.StartNew();
                    var a = new Meter("legacy", legacy);
                    var b = new Meter("native", native);
                    long start = 0;
                    for (int target = 4000; target <= 26000; target += 500)
                    {
                        int wait = target - (int)clock.ElapsedMilliseconds;
                        if (wait > 0) Thread.Sleep(wait);
                        if (probe.HasExited) throw new InvalidOperationException("Probe exited early");
                        if (target == 4000) start = clock.ElapsedMilliseconds;
                        a.Sample();
                        b.Sample();
                    }
                    Console.WriteLine("Same probe, sensors={0} startMs={1} endMs={2}", sensors, start, clock.ElapsedMilliseconds);
                    a.Print(); b.Print();
                    if (!native.HasExited) Capture(native.Id);
                    // All three child processes have their own lifetime limits.
                    foreach (var child in new[] { probe, legacy, native })
                        if (!child.WaitForExit(Math.Max(0, 40000 - (int)clock.ElapsedMilliseconds)))
                            throw new TimeoutException("Timeout waiting for benchmark child " + child.Id);
                    bool reports = PrintReport(@"build\legacy-result.txt", since) &
                                   PrintReport(@"build\native-result.txt", since);
                    Console.WriteLine(output.GetAwaiter().GetResult().TrimEnd());
                    Console.WriteLine("Exit codes: Probe={0}, legacy={1}, native={2}", probe.ExitCode, legacy.ExitCode, native.ExitCode);
                    return reports && probe.ExitCode == 0 && legacy.ExitCode == 0 && native.ExitCode == 0 ? 0 : 1;
                }
            }
        }
        public static int Main(string[] args)
        {
            Thread.CurrentThread.CurrentCulture = CultureInfo.InvariantCulture;
            try { return Run(args.Length > 0 && args[0] == "sensors"); }
            catch (Exception error) { Console.Error.WriteLine(error); return 1; }
        }
    }
#endif
}
