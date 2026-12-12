using System;
using System.Diagnostics;
using System.Threading;

namespace FrameLite
{
    internal sealed class Session : IDisposable
    {
        private readonly object guard = new object();
        private readonly ManualResetEvent quit = new ManualResetEvent(false);
        private readonly RtssSource rtss;
        private readonly PresentSource present;
        private readonly Thread thread;
        private volatile string message = "";
        private volatile bool finished;
        private bool reset;
        public readonly Statistics Stats;
        public readonly int Pid;
        public readonly int Seconds;
        public volatile bool Sensors;
        public volatile string HardwareText = "";
        public bool Finished { get { return finished; } }
        public string Message { get { return message; } }
        public Session(int pid, int seconds, bool useEtw, bool sensors, bool automatic = false)
        {
            Pid = pid;
            Seconds = seconds;
            Sensors = sensors;
            Stats = new Statistics(seconds);
            if (useEtw) present = new PresentSource(pid, Stats);
            else rtss = new RtssSource(automatic);
            thread = new Thread(Run) { IsBackground = true, Name = "FrameLite capture" };
            thread.Start();
        }
        public void Reset()
        {
            lock (guard)
            {
                if (present != null) present.Clear();
                else { Stats.Clear(); rtss.Reset(); reset = true; }
            }
        }
        private bool Alive()
        {
            try { using (var p = Process.GetProcessById(Pid)) return !p.HasExited; }
            catch (ArgumentException) { return false; }
            catch (InvalidOperationException) { return false; }
            catch (System.ComponentModel.Win32Exception) { return true; }
        }
        private void Run()
        {
            Hardware hardware = null;
            try
            {
                var elapsed = Stopwatch.StartNew();
                long nextSensor = 0;
                Action<double> add = Stats.Add;
                Action onGap = delegate { reset = true; };
                Action<double> consume = delegate(double dt) {
                    if (reset) { Stats.Clear(); reset = false; }
                    add(dt);
                };
                do
                {
                    if (present != null && present.Error != "") { message = present.Error; break; }
                    if (rtss != null)
                    {
                        lock (guard)
                        {
                            bool lost = !reset;
                            message = rtss.Poll(Pid, consume, onGap);
                            if (lost && reset && message == "") message = "采样出现断档，将重新统计";
                        }
                    }
                    if (elapsed.ElapsedMilliseconds >= nextSensor)
                    {
                        nextSensor = elapsed.ElapsedMilliseconds + 1000;
                        if (!Alive()) { message = "进程已退出，已保留最后一次统计"; break; }
                        if (Sensors)
                        {
                            if (hardware == null) hardware = new Hardware();
                            HardwareText = hardware.Sample();
                        }
                        else if (hardware != null)
                        {
                            hardware.Dispose();
                            hardware = null;
                            HardwareText = "";
                        }
                    }
                } while (!quit.WaitOne(rtss == null ? 250 : 100));
            }
            catch (Exception ex) { message = "采集失败：" + ex.Message; }
            finally
            {
                finished = true;
                if (hardware != null) hardware.Dispose();
            }
        }
        public void Dispose()
        {
            quit.Set();
            if (present != null) present.Dispose();
            // A stalled sensor driver should not deadlock Stop or Close on the UI thread.
            if (thread.Join(700))
            {
                if (rtss != null) rtss.Dispose();
                quit.Dispose();
            }
        }
    }
}
