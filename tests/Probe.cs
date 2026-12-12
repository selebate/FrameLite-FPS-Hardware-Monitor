// Standalone x64 smoke test. See build.ps1 -Live for compiler inputs.
// Creates a hidden D3D11 swap chain and reads the existing RTSS map for its own PID.
using System;
using System.Diagnostics;
using System.Globalization;
using System.IO.MemoryMappedFiles;
using System.Runtime.InteropServices;
using System.Threading;
using System.Windows.Forms;

namespace FrameLite
{
    internal static class Probe
    {
        private static bool independent;
        [StructLayout(LayoutKind.Sequential)]
        private struct SwapDesc
        {
            public int Width, Height, Numerator, Denominator, Format, Scanline, Scaling;
            public int Samples, Quality, Usage, BufferCount;
            public IntPtr Window;
            public int Windowed, Effect, Flags;
        }

        [DllImport("d3d11.dll"), DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
        private static extern int D3D11CreateDeviceAndSwapChain(IntPtr adapter, int type, IntPtr software,
            int flags, IntPtr levels, int count, int sdk, ref SwapDesc desc,
            out IntPtr swap, out IntPtr device, out int level, out IntPtr context);

        [DllImport("kernel32.dll")]
        private static extern IntPtr CreateWaitableTimerExW(IntPtr attributes, IntPtr name, int flags, int access);
        [DllImport("kernel32.dll")]
        private static extern bool SetWaitableTimer(IntPtr timer, ref long due, int period,
            IntPtr callback, IntPtr arg, bool resume);
        [DllImport("kernel32.dll")]
        private static extern uint WaitForSingleObject(IntPtr timer, uint timeout);
        [DllImport("kernel32.dll")]
        private static extern bool CloseHandle(IntPtr handle);
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
        private static extern IntPtr LoadLibraryExW(string name, IntPtr file, int flags);
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
        private static extern IntPtr GetModuleHandleW(string name);
        [DllImport("dwmapi.dll"), DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
        private static extern int DwmSetWindowAttribute(IntPtr hwnd, int attribute, ref int value, int size);
        [DllImport("user32.dll")]
        private static extern bool ShowWindow(IntPtr hwnd, int command);

        private delegate int GetBuffer(IntPtr swap, uint index, ref Guid iid, out IntPtr buffer);
        private delegate int CreateView(IntPtr device, IntPtr resource, IntPtr desc, out IntPtr target);
        private delegate void ClearTarget(IntPtr context, IntPtr target, [In] float[] color);
        private delegate int Present(IntPtr swap, int interval, int flags);
        private static T Slot<T>(IntPtr obj, int index)
        {
            IntPtr ptr = Marshal.ReadIntPtr(Marshal.ReadIntPtr(obj), index * IntPtr.Size);
            return (T)(object)Marshal.GetDelegateForFunctionPointer(ptr, typeof(T));
        }

        [STAThread]
        public static int Main(string[] args)
        {
            Thread.CurrentThread.CurrentCulture = CultureInfo.InvariantCulture;
            Console.OutputEncoding = System.Text.Encoding.UTF8;
            // As with a native application, the runtime is present before the window is created.
            LoadLibraryExW("dxgi.dll", IntPtr.Zero, 0x800);
            LoadLibraryExW("d3d11.dll", IntPtr.Zero, 0x800);
            using (var hidden = new Form { ShowInTaskbar = false, Width = 640, Height = 360,
                FormBorderStyle = FormBorderStyle.FixedToolWindow, StartPosition = FormStartPosition.Manual,
                Left = SystemInformation.VirtualScreen.Left - 1200, Top = SystemInformation.VirtualScreen.Top })
            {
                var desc = new SwapDesc { Width = 640, Height = 360, Format = 28, Denominator = 1,
                    Samples = 1, Usage = 0x20, BufferCount = 2, Windowed = 1, Window = hidden.Handle };
                IntPtr swap = IntPtr.Zero, device = IntPtr.Zero, context = IntPtr.Zero;
                IntPtr buffer = IntPtr.Zero, view = IntPtr.Zero;
                IntPtr timer = CreateWaitableTimerExW(IntPtr.Zero, IntPtr.Zero, 2, 0x100002);
                try
                {
                    // DWM cloak keeps the HWND invisible. SW_SHOWNOACTIVATE sets the app's
                    // ordinary renderable-window state without focusing it.
                    int cloak = 1;
                    Marshal.ThrowExceptionForHR(DwmSetWindowAttribute(hidden.Handle, 13, ref cloak, 4));
                    ShowWindow(hidden.Handle, 4);
                    independent = args.Length == 1 && args[0] == "--independent";
                    if (independent || (args.Length == 1 && args[0] == "--handle")) Console.WriteLine(hidden.Handle.ToInt64());
                    if (independent)
                    {
                        var go = System.Threading.Tasks.Task.Run(() => Console.ReadLine());
                        var wait = Stopwatch.StartNew();
                        while (!go.IsCompleted && wait.Elapsed.TotalSeconds < 85) { Application.DoEvents(); Thread.Sleep(20); }
                        if (!go.IsCompleted || go.Result != "go") return 3;
                    }
                    for (int i = 0; i < 20; i++) { Application.DoEvents(); Thread.Sleep(50); }
                    int level;
                    Marshal.ThrowExceptionForHR(D3D11CreateDeviceAndSwapChain(IntPtr.Zero, 1, IntPtr.Zero,
                        0, IntPtr.Zero, 0, 7, ref desc, out swap, out device, out level, out context));
                    var texture = new Guid("6f15aaf2-d208-4e89-9ab4-489535d34f9c");
                    Marshal.ThrowExceptionForHR(Slot<GetBuffer>(swap, 9)(swap, 0, ref texture, out buffer));
                    Marshal.ThrowExceptionForHR(Slot<CreateView>(device, 9)(device, buffer, IntPtr.Zero, out view));
                    var clear = Slot<ClearTarget>(context, 50);
                    var present = Slot<Present>(swap, 8);
                    var color = new float[] { 0, 0, 0, 1 };
                    using (var reader = new RtssSource())
                        return Check(reader, timer, delegate {
                            color[1] = 1 - color[1];
                            clear(context, view, color);
                            return present(swap, 0, 0);
                        });
                }
                catch (Exception error) { Console.Error.WriteLine(error); return 2; }
                finally
                {
                    if (timer != IntPtr.Zero) CloseHandle(timer);
                    foreach (IntPtr obj in new[] { view, buffer, context, swap, device })
                        if (obj != IntPtr.Zero) Marshal.Release(obj);
                }
            }
        }

        private static int Check(RtssSource reader, IntPtr timer, Func<int> draw)
        {
            int pid = Process.GetCurrentProcess().Id, resets = 0, draws = 0, occluded = 0;
            var measured = new Statistics(60);
            var reference = new Statistics(60);
            string last = null;
            bool delayed = false;
            var clock = Stopwatch.StartNew();
            double next = 0, previous = 0, pollAt = 0;
            double diagnosticsAt = 2000;
            while (clock.Elapsed.TotalSeconds < 28)
            {
                Application.DoEvents();
                if (!delayed && clock.Elapsed.TotalSeconds >= 20)
                {
                    delayed = true;
                    Thread.Sleep(300);
                    next = clock.Elapsed.TotalMilliseconds;
                }
                long due = (long)((clock.Elapsed.TotalMilliseconds - next) * 10000);
                if (due < 0)
                {
                    if (timer != IntPtr.Zero && SetWaitableTimer(timer, ref due, 0, IntPtr.Zero, IntPtr.Zero, false))
                        WaitForSingleObject(timer, 100);
                    else Thread.Sleep((int)Math.Ceiling(-due / 10000.0));
                }
                int hr = draw();
                double now = clock.Elapsed.TotalMilliseconds;
                Marshal.ThrowExceptionForHR(hr);
                if (hr == 0x087a0001) occluded++;
                if (draws++ > 0) reference.Add(now - previous);
                previous = now;
                next = Math.Max(now, next + 1000.0 / 120);
                if (independent) continue;
                if (now < pollAt && now < 28000) continue;
                pollAt = now + 200;
                string status = reader.Poll(pid, measured.Add, delegate { measured.Clear(); resets++; });
                if (now >= diagnosticsAt && status == "")
                {
                    Diagnostics(pid, now);
                    diagnosticsAt += 12000;
                }
                if (last != status)
                    Console.WriteLine("t={0:F3}s RTSS {1}", now / 1000, status == "" ? "connected" : status);
                last = status;
            }
            if (independent)
            {
                Console.WriteLine("Independent source draws={0} occluded={1}", draws, occluded);
                var truth = Report("QPC ", reference);
                return truth.Count > 1000 && truth.WorstMs > 280 ? 0 : 1;
            }
            reader.Poll(pid, measured.Add, delegate { measured.Clear(); resets++; });
            if (last == "") Diagnostics(pid, clock.Elapsed.TotalMilliseconds);
            Console.WriteLine("Presents={0}, occluded={1}, reader resets={2}, RTSSHooks64={3}", draws, occluded,
                resets, GetModuleHandleW("RTSSHooks64.dll") != IntPtr.Zero);
            Reading rtss = Report("RTSS", measured);
            if (rtss.Count == 0) { Report("QPC ", reference); return 1; }
            int[] direct = reference.Export();
            // Align the end of the reference timeline when RTSS attached late.
            reference.Clear();
            for (int i = Math.Max(0, direct.Length - rtss.Count); i < direct.Length; i++)
                reference.Add(direct[i] / 1000.0);
            Reading self = Report("QPC ", reference);
            return rtss.Count > 1024 && rtss.Count == self.Count &&
                Math.Abs(rtss.Seconds - self.Seconds) < 0.03 && rtss.WorstMs > 280 &&
                Math.Abs(rtss.WorstMs - self.WorstMs) < 10 && resets == 0 ? 0 : 1;
        }

        // Read just this process's RTSS counters to distinguish capture versus parsing failures.
        private static void Diagnostics(int pid, double now)
        {
            using (var map = MemoryMappedFile.OpenExisting("RTSSSharedMemoryV2", MemoryMappedFileRights.Read))
            using (var v = map.CreateViewAccessor(0, 0, MemoryMappedFileAccess.Read))
            {
                long stride = v.ReadUInt32(8), start = v.ReadUInt32(12), count = v.ReadUInt32(16);
                if (stride < 5028 || count > 4096 || start + stride * count > v.Capacity) return;
                for (int i = 0; i < count; i++)
                {
                    long p = start + stride * i;
                    if (v.ReadInt32(p) != pid) continue;
                    Console.WriteLine("t={0:F2}s flags={1:X} frames={2} time={3}us statFlags={4:X} statCount={5} ring={6} pos={7} rate={8}",
                        now / 1000, v.ReadUInt32(p + 264), v.ReadUInt32(p + 276), v.ReadUInt32(p + 280),
                        v.ReadUInt32(p + 284), v.ReadUInt32(p + 920), v.ReadUInt32(p + 924),
                        v.ReadUInt32(p + 5020), v.ReadUInt32(p + 5024));
                    // RTSS_SHARED_MEMORY_APP_ENTRY v2.13+, SDK stores both rates in tenths of FPS.
                    if (stride >= 9184 && v.ReadUInt32(4) >= 0x2000d)
                        Console.WriteLine("  native RTSS low {0:F1}/{1:F1} FPS",
                            v.ReadUInt32(p + 9176) / 10.0, v.ReadUInt32(p + 9180) / 10.0);
                }
            }
        }

        private static Reading Report(string name, Statistics stats)
        {
            Reading r = stats.Read();
            Console.WriteLine("{0} intervals={1} duration={2:F6}s avg={3:F2} worst={4:F3}ms",
                name, r.Count, r.Seconds, r.Average, r.WorstMs);
            if (r.Game != null) Console.WriteLine("  Recent FPS/1%/0.1%={0}/{1}/{2}",
                r.Game.Fps, r.Game.One, r.Game.Tenth);
            int[] samples = stats.Export();
            int at = Array.IndexOf(samples, (int)Math.Round(r.WorstMs * 1000));
            if (at >= 0)
            {
                Console.Write("  worst @ {0}, intervals (us):", at);
                for (int i = Math.Max(0, at - 3); i <= Math.Min(samples.Length - 1, at + 3); i++)
                    Console.Write(" {0}", samples[i]);
                Console.WriteLine();
            }
            return r;
        }
    }
}
