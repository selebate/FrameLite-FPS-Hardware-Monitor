using System;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Security.Cryptography;
using System.Runtime.InteropServices;
using System.Threading;

namespace FrameLite
{
    // Read PresentMon v1 metrics from stdout. Never add frames from parallel swap chains.
    internal sealed class PresentStream
    {
        private readonly Statistics stats;
        private readonly int pid;
        private int fields, process, chain, interval;
        private readonly ulong[] recent = new ulong[64];
        private ulong primary;
        private int count, index;
        private bool skipNext;

        public PresentStream(int target, Statistics samples) { pid = target; stats = samples; }
        public bool Valid { get { return fields > 0; } }
        public void Clear() { lock (this) { stats.Clear(); skipNext = true; } }

        public void Line(string line)
        {
            if (line.Length == 0) return;
            if (!Valid)
            {
                string[] header = line.TrimStart('\uFEFF').Trim().Split(',');
                process = Array.IndexOf(header, "ProcessID");
                chain = Array.IndexOf(header, "SwapChainAddress");
                interval = Array.IndexOf(header, "MsBetweenPresents");
                if (process > 0 && chain > 0 && interval > 0) fields = header.Length;
                return;
            }
            // The executable name, field 0, can itself contain commas.
            string[] row = line.Split(',');
            int shift = row.Length - fields;
            int id; ulong address; double ms;
            if (shift < 0 || !int.TryParse(row[shift + process], out id) || id != pid) return;
            string token = row[shift + chain].Trim();
            if (token.StartsWith("0x", StringComparison.OrdinalIgnoreCase)) token = token.Substring(2);
            if (!ulong.TryParse(token, NumberStyles.HexNumber, CultureInfo.InvariantCulture, out address) ||
                !double.TryParse(row[shift + interval], NumberStyles.Float, CultureInfo.InvariantCulture, out ms) ||
                !(ms > 0 && ms <= int.MaxValue / 1000.0)) return;

            lock (this)
            {
                if (count == 0) primary = address;
                recent[index] = address;
                index = (index + 1) % recent.Length;
                if (count < recent.Length) count++;
                if (address != primary)
                {
                    // Require a clear majority before moving to a replacement swap chain.
                    if (count < 16) return;
                    int matches = 0, old = 0;
                    for (int i = 0; i < count; ++i)
                    {
                        if (recent[i] == address) matches++;
                        if (recent[i] == primary) old++;
                    }
                    if (matches * 5 >= count * 3) primary = address;
                    else if (count == recent.Length && old == 0)
                    {
                        // The previous chain vanished. Even a 50:50 pair needs a stable target.
                        int best = 0;
                        for (int i = 0; i < count; ++i)
                        {
                            int votes = 0;
                            for (int j = 0; j < count; ++j) if (recent[j] == recent[i]) votes++;
                            if (votes > best) { best = votes; primary = recent[i]; }
                        }
                    }
                    else return;
                    stats.Clear();
                    if (primary != address) return;
                }
                if (skipNext) { skipNext = false; return; }
                stats.Add(ms);
            }
        }
    }

    internal sealed class PresentSource : IDisposable
    {
        private const string Expected = "364E5D98D4D134BD54DD25C22ED2CA2F4883F8BC3ED6502BEE0C151E3436D30C";
        private readonly string session = "FrameLite_" + Guid.NewGuid().ToString("N");
        private readonly PresentStream stream;
        private readonly Process pm;
        private readonly Thread reader;
        private readonly string file;
        private volatile string error = "";
        private volatile bool closing;
        public string Error { get { return error; } }
        public void Clear() { stream.Clear(); }

        public PresentSource(int pid, Statistics samples)
        {
            stream = new PresentStream(pid, samples);
            file = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "vendor", "PresentMon-2.3.1-x64.exe");
            if (!File.Exists(file)) throw new FileNotFoundException("缺少 vendor 目录下的 PresentMon 2.3.1");
            using (var input = File.OpenRead(file))
            using (var sha = SHA256.Create())
            {
                if (BitConverter.ToString(sha.ComputeHash(input)).Replace("-", "") != Expected)
                    throw new IOException("PresentMon 文件校验失败，采集未启动");
                pm = Start("--process_id " + pid.ToString(CultureInfo.InvariantCulture) +
                    " --output_stdout --no_console_stats --v1_metrics --no_track_gpu --no_track_display" +
                    " --no_track_input --terminate_on_proc_exit");
            }
            reader = new Thread(Read) { IsBackground = true, Name = "PresentMon stdout" };
            reader.Start();
        }
        private Process Start(string args)
        {
            return Process.Start(new ProcessStartInfo(file, "--session_name " + session + " " + args)
            {
                UseShellExecute = false, CreateNoWindow = true, WorkingDirectory = Environment.SystemDirectory,
                RedirectStandardOutput = true, RedirectStandardError = true
            });
        }
        private void Read()
        {
            try
            {
                // Read errors separately so neither output pipe can block the capture.
                var warnings = pm.StandardError.ReadToEndAsync();
                string line;
                while ((line = pm.StandardOutput.ReadLine()) != null) stream.Line(line);
                pm.WaitForExit();
                if (closing) return;
                string details = warnings.GetAwaiter().GetResult();
                if (pm.ExitCode == 6 || details.IndexOf("access denied", StringComparison.OrdinalIgnoreCase) >= 0)
                    error = "ETW 权限不足。请右键以管理员身份运行 FrameLite，或切换到 RTSS。";
                else error = "PresentMon 已结束，退出码 " + pm.ExitCode;
            }
            catch (Exception ex) { if (!closing) error = "采集异常：" + ex.Message; }
        }
        // ControlTraceW takes EVENT_TRACE_PROPERTIES followed by two WCHAR buffers.
        // This program is built x64 only, where the fixed part occupies 120 bytes.
        [DllImport("advapi32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
        private static extern uint ControlTraceW(ulong handle, string name, [In, Out] byte[] properties, uint control);
        private uint StopTrace()
        {
            const int header = 120, chars = 1025;
            byte[] block = new byte[header + chars * 4];
            BitConverter.GetBytes(block.Length).CopyTo(block, 0);
            BitConverter.GetBytes(header + chars * 2).CopyTo(block, 112); // LogFileNameOffset
            BitConverter.GetBytes(header).CopyTo(block, 116); // LoggerNameOffset
            return ControlTraceW(0, session, block, 1);
        }
        public void Dispose()
        {
            if (closing) return;
            closing = true;
            if (!pm.HasExited)
            {
                // The user may stop before PresentMon has even created its trace.
                try
                {
                    for (int i = 0; i < 5 && !pm.HasExited; i++)
                    {
                        if (StopTrace() == 0) break;
                        pm.WaitForExit(100);
                    }
                    if (!pm.WaitForExit(1000)) { pm.Kill(); pm.WaitForExit(450); }
                }
                catch (System.ComponentModel.Win32Exception) { }
                catch (InvalidOperationException) { }
            }
            // Also reap a session left behind by an unexpected child exit.
            StopTrace();
            reader.Join(750);
            pm.Dispose();
        }
    }
}
