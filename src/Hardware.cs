using System;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;

namespace FrameLite
{
    // One owner thread samples system totals at 1 Hz, independently of frame ingestion.
    internal sealed class Hardware : IDisposable
    {
        private const double GiB = 1073741824.0;
        private const uint LoadLibrarySearchSystem32 = 0x800;
        private const string Gap = "  \u00b7  ";
        private long previousIdle, previousTotal;
        private bool hasCpu, initialized;
        private IntPtr library, gpu;
        private NvStatus shutdown;
        private NvUtilization utilization;
        private NvTemperature temperature;
        private NvPower power;
        private NvMemory memory;

        [StructLayout(LayoutKind.Sequential)]
        private struct MemoryStatus
        {
            public uint Length, Load;
            public ulong Total, Available, PageTotal, PageAvailable, VirtualTotal, VirtualAvailable, Extended;
        }

        [StructLayout(LayoutKind.Sequential)]
        private struct Utilization { public uint Gpu, Memory; }
        [StructLayout(LayoutKind.Sequential)]
        private struct Memory { public ulong Total, Free, Used; }

        [DllImport("kernel32.dll")]
        private static extern bool GetSystemTimes(out long idle, out long kernel, out long user);
        [DllImport("kernel32.dll")]
        private static extern bool GlobalMemoryStatusEx(ref MemoryStatus status);
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
        private static extern IntPtr LoadLibraryExW(string path, IntPtr file, uint flags);
        [DllImport("kernel32.dll", ExactSpelling = true)]
        private static extern IntPtr GetProcAddress(IntPtr module, string name);
        [DllImport("kernel32.dll")]
        private static extern bool FreeLibrary(IntPtr module);

        // NVML exports share the Windows x64 calling convention. Each sensor is optional.
        private delegate int NvStatus();
        private delegate int NvDevice(uint index, out IntPtr device);
        private delegate int NvUtilization(IntPtr device, out Utilization value);
        private delegate int NvTemperature(IntPtr device, uint sensor, out uint value);
        private delegate int NvPower(IntPtr device, out uint milliwatts);
        private delegate int NvMemory(IntPtr device, out Memory value);

        private T Export<T>(string name) where T : class
        {
            IntPtr address = GetProcAddress(library, name);
            return address == IntPtr.Zero ? null : (T)(object)Marshal.GetDelegateForFunctionPointer(address, typeof(T));
        }

        public Hardware()
        {
            // Avoid DLL lookup in the working directory, even when launched elevated.
            library = LoadLibraryExW(Path.Combine(Environment.SystemDirectory, "nvml.dll"),
                                     IntPtr.Zero, LoadLibrarySearchSystem32);
            if (library != IntPtr.Zero)
            {
                var init = Export<NvStatus>("nvmlInit_v2");
                shutdown = Export<NvStatus>("nvmlShutdown");
                var device = Export<NvDevice>("nvmlDeviceGetHandleByIndex_v2");
                initialized = init != null && shutdown != null && device != null && init() == 0;
                IntPtr handle;
                if (initialized && device(0, out handle) == 0)
                {
                    gpu = handle;
                    utilization = Export<NvUtilization>("nvmlDeviceGetUtilizationRates");
                    temperature = Export<NvTemperature>("nvmlDeviceGetTemperature");
                    power = Export<NvPower>("nvmlDeviceGetPowerUsage");
                    memory = Export<NvMemory>("nvmlDeviceGetMemoryInfo");
                }
                else ReleaseGpu();
            }
            ReadCpu();
        }

        private int ReadCpu()
        {
            long idle, kernel, user;
            if (!GetSystemTimes(out idle, out kernel, out user)) return -1;
            // Kernel time already includes idle time.
            long total = kernel + user, elapsed = total - previousTotal, unused = idle - previousIdle;
            bool valid = hasCpu && elapsed > 0 && unused >= 0 && unused <= elapsed;
            hasCpu = true;
            previousIdle = idle;
            previousTotal = total;
            return valid ? (int)Math.Round(100.0 * (elapsed - unused) / elapsed) : -1;
        }

        public string Sample()
        {
            var text = new StringBuilder(80);
            if (gpu != IntPtr.Zero)
            {
                Utilization util;
                uint value;
                Memory vram;
                text.Append("GPU");
                if (utilization != null && utilization(gpu, out util) == 0 && util.Gpu <= 100)
                    text.Append(" ").Append(util.Gpu).Append('%');
                if (temperature != null && temperature(gpu, 0, out value) == 0)
                    text.Append("  ").Append(value).Append("\u00b0C");
                if (power != null && power(gpu, out value) == 0)
                    text.Append("  ").Append(Math.Round(value / 1000.0)).Append(" W");
                if (text.Length == 3) text.Clear();
                if (memory != null && memory(gpu, out vram) == 0 && vram.Used <= vram.Total)
                {
                    if (text.Length > 0) text.Append(Gap);
                    text.AppendFormat(CultureInfo.InvariantCulture, "VRAM {0:F1} GB", vram.Used / GiB);
                }
            }
            int cpu = ReadCpu();
            if (cpu >= 0)
            {
                if (text.Length > 0) text.Append(Gap);
                text.Append("CPU ").Append(cpu).Append('%');
            }
            var ram = new MemoryStatus { Length = (uint)Marshal.SizeOf(typeof(MemoryStatus)) };
            if (GlobalMemoryStatusEx(ref ram) && ram.Total >= ram.Available)
            {
                if (text.Length > 0) text.Append(Gap);
                text.AppendFormat(CultureInfo.InvariantCulture, "RAM {0:F1} GB", (ram.Total - ram.Available) / GiB);
            }
            return text.ToString();
        }

        private void ReleaseGpu()
        {
            gpu = IntPtr.Zero;
            if (initialized) shutdown();
            initialized = false;
            if (library != IntPtr.Zero) FreeLibrary(library);
            library = IntPtr.Zero;
        }

        public void Dispose() { ReleaseGpu(); }
    }
}
