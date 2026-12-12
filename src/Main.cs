using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Windows.Forms;

namespace FrameLite
{
    internal static class Program
    {
        [DllImport("user32.dll")] private static extern bool SetProcessDPIAware();
        [STAThread]
        internal static void Main()
        {
            SetProcessDPIAware();
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            Application.Run(new Dashboard());
        }
    }

    internal sealed class Target
    {
        public readonly int Id;
        public readonly string Name;
        public Target(int id)
        {
            Id = id;
            try { using (var process = Process.GetProcessById(id)) Name = process.ProcessName + ".exe"; }
            catch { Name = "进程"; }
        }
        public override string ToString() { return Name + "   ·   " + Id; }
    }

    internal class Dashboard : Form
    {
        private delegate bool EnumProc(IntPtr hwnd, IntPtr param);
        [DllImport("user32.dll")] private static extern IntPtr GetForegroundWindow();
        [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(IntPtr hwnd, out int pid);
        [DllImport("user32.dll")] private static extern bool EnumWindows(EnumProc callback, IntPtr data);
        [DllImport("user32.dll")] private static extern bool IsWindowVisible(IntPtr hwnd);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] private static extern int GetWindowTextLength(IntPtr hwnd);
        [DllImport("dwmapi.dll")] private static extern int DwmSetWindowAttribute(IntPtr hwnd, int attribute, ref int value, int size);
        private readonly int self = Process.GetCurrentProcess().Id;
        private readonly float scale;
        private readonly ComboBox target, source, period;
        private readonly Button toggle, reload, reset, export;
        private readonly CheckBox showHud, hardware, automatic;
        private readonly AutoTarget finder = new AutoTarget();
        private readonly Timer timer = new Timer { Interval = 250 };
        private readonly Stopwatch refresh = Stopwatch.StartNew();
        private int blockedPid;
        private readonly Hud hud;
        private readonly ToolTip tips = new ToolTip();
        private Session session;
        private Statistics stats;
        private Reading data = new Reading();
        private string status = "等待前台游戏。RTSS 识别后自动开始，也可手动选择进程。";
        private string hardwareText = "";
        private string lastGame = "";
        private bool running { get { return session != null; } }
        private static readonly int[] windows = { 60, 120, 300 };

        public Dashboard()
        {
            Text = "FrameLite   |   帧率监控";
            AutoScaleMode = AutoScaleMode.None;
            FormBorderStyle = FormBorderStyle.FixedSingle;
            MaximizeBox = false; StartPosition = FormStartPosition.CenterScreen;
            DoubleBuffered = true;
            BackColor = PaintKit.Background;
            ForeColor = PaintKit.Ink;
            using (var g = CreateGraphics())
                scale = Math.Max(0.85f, Math.Min(g.DpiX / 96f, (Screen.FromControl(this).WorkingArea.Height - 86) / 390f));
            Font = new Font("Microsoft YaHei UI", 13 * scale, FontStyle.Regular, GraphicsUnit.Pixel);
            ClientSize = new Size(S(704), S(390));
            int dark = 1;
            DwmSetWindowAttribute(Handle, 20, ref dark, 4);
            hud = new Hud(scale);
            automatic = Check(219, 12, 211, "自动识别前台游戏", true);
            target = Combo(24, 60, 295, new string[] { "选择游戏进程" });
            reload = Btn(328, 59, 63, "刷新", false);
            source = Combo(401, 60, 157, new string[] { "RTSS 共享内存", "PresentMon 独立" });
            toggle = Btn(568, 58, 112, "开始监控", true);
            period = Combo(24, 104, 178, new string[] { "记录 60 秒", "记录 120 秒", "记录 300 秒" });
            period.SelectedIndex = 1;
            showHud = Check(228, 102, 105, "悬浮窗", true);
            hardware = Check(338, 102, 128, "硬件监控", false);
            reset = Btn(512, 101, 66, "清零", false);
            export = Btn(586, 101, 94, "导出 CSV", false);
            export.Enabled = reset.Enabled = false;
            reload.Click += delegate { RefreshTargets(); };
            toggle.Click += delegate {
                if (running) { StopManually(); return; }
                Target item = target.SelectedItem as Target;
                if (item == null) { SetStatus("请先选择游戏进程。"); return; }
                Start(item);
            };
            reset.Click += delegate { ClearSession(); };
            export.Click += delegate { ExportCsv(); };
            showHud.CheckedChanged += delegate { RefreshView(); };
            hardware.CheckedChanged += delegate {
                if (running) session.Sensors = hardware.Checked;
                if (!hardware.Checked) hardwareText = "";
                RefreshView();
            };
            source.SelectedIndexChanged += delegate {
                automatic.Enabled = source.SelectedIndex == 0;
                finder.Reset();
                if (!running) SetStatus(source.SelectedIndex == 0 ? "启动 RTSS 后进入游戏，或手动选择游戏进程。" :
                    "独立模式采集 Present 提交间隔。本机需要以管理员身份运行 FrameLite。");
            };
            automatic.CheckedChanged += delegate {
                blockedPid = 0;
                finder.Reset();
                if (!running) SetStatus(automatic.Checked ? "等待 RTSS 识别正在出帧的前台游戏。" :
                    "手动模式。请选择游戏进程并点击「开始监控」。");
            };
            tips.SetToolTip(automatic, "RTSS 模式下自动开始采集前台游戏。手动停止后，同一进程需手动重启采集或重新勾选。");
            tips.SetToolTip(period, "设置记录平均、最长帧及 CSV 的保留时长。FPS 和 Low 使用最近 1 秒。");
            tips.SetToolTip(source, "RTSS 读现有帧时间。PresentMon 使用 ETW，不要求 RTSS 运行。");
            tips.SetToolTip(hardware, "每秒读取一次 NVIDIA 显卡和全机 CPU、内存数据。");
            tips.SetToolTip(showHud, "只在目标进程位于前台时显示。独占全屏可能遮挡悬浮窗。");
            tips.SetToolTip(export, "把当前统计窗口内的逐帧间隔保存在程序的 reports 目录。");
            timer.Tick += delegate {
                if (running) RefreshView(false);
                else if (automatic.Checked && automatic.Enabled)
                {
                    IntPtr foreground = ForegroundWindow();
                    DetectGame(OwnerPid(foreground), foreground);
                }
            };
        }
        private int S(int size) { return (int)Math.Round(size * scale); }
        private T Put<T>(T control, int x, int y, int w, int h) where T : Control
        {
            control.SetBounds(S(x), S(y), S(w), S(h)); Controls.Add(control); return control;
        }
        private ComboBox Combo(int x, int y, int w, string[] items)
        {
            var c = new ComboBox { DropDownStyle = ComboBoxStyle.DropDownList, FlatStyle = FlatStyle.Flat,
                ForeColor = PaintKit.Ink, BackColor = PaintKit.Panel, DrawMode = DrawMode.OwnerDrawFixed,
                ItemHeight = S(24), MaxDropDownItems = 15 };
            c.DrawItem += delegate(object sender, DrawItemEventArgs e) {
                bool focus = (e.State & DrawItemState.Selected) != 0 && c.DroppedDown;
                using (var b = new SolidBrush(focus ? PaintKit.Line : PaintKit.Panel)) e.Graphics.FillRectangle(b, e.Bounds);
                if (e.Index >= 0 && e.Index < c.Items.Count)
                    TextRenderer.DrawText(e.Graphics, c.Items[e.Index].ToString(), Font, e.Bounds, c.Enabled ? PaintKit.Ink : PaintKit.Muted,
                        TextFormatFlags.VerticalCenter | TextFormatFlags.Left | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);
            };
            c.Items.AddRange(items); c.SelectedIndex = 0;
            return Put(c, x, y, w, 32);
        }
        private Button Btn(int x, int y, int w, string label, bool primary)
        {
            var button = new Button { Text = label, FlatStyle = FlatStyle.Flat, Cursor = Cursors.Hand,
                BackColor = primary ? PaintKit.Green : PaintKit.Line, ForeColor = primary ? PaintKit.Dark : PaintKit.Ink };
            button.FlatAppearance.BorderSize = 0;
            return Put(button, x, y, w, 33);
        }
        private CheckBox Check(int x, int y, int w, string label, bool value)
        {
            return Put(new CheckBox { Text = label, Checked = value, Cursor = Cursors.Hand }, x, y, w, 30);
        }
        private int OwnerPid(IntPtr hwnd)
        {
            int pid;
            GetWindowThreadProcessId(hwnd, out pid);
            return pid;
        }
        protected virtual IntPtr ForegroundWindow() { return GetForegroundWindow(); }

        private void DetectGame(int pid, IntPtr hwnd)
        {
            if (pid <= 0 || pid == self || pid == blockedPid) { finder.Reset(); return; }
            if (finder.IsGame(pid, hwnd)) SelectAndStart(pid, true);
        }
        private void SelectAndStart(int pid, bool auto)
        {
            var item = new Target(pid);
            int i = 1;
            while (i < target.Items.Count && ((Target)target.Items[i]).Id != pid) i++;
            if (i == target.Items.Count) target.Items.Add(item);
            target.SelectedIndex = i;
            Start(item, auto);
        }
        private void RefreshTargets()
        {
            var previous = target.SelectedItem as Target;
            var items = new List<Target>();
            var seen = new HashSet<int>();
            EnumWindows(delegate(IntPtr handle, IntPtr unused) {
                if (!IsWindowVisible(handle) || GetWindowTextLength(handle) == 0) return true;
                int id = OwnerPid(handle);
                if (id > 0 && id != self && seen.Add(id)) items.Add(new Target(id));
                return true;
            }, IntPtr.Zero);
            items.Sort((a,b) => StringComparer.OrdinalIgnoreCase.Compare(a.Name, b.Name));
            target.BeginUpdate(); target.Items.Clear(); target.Items.Add("选择游戏进程");
            int selected = 0;
            foreach (var item in items)
            {
                int index = target.Items.Add(item);
                if (previous != null && item.Id == previous.Id) selected = index;
            }
            target.SelectedIndex = selected; target.EndUpdate();
        }
        protected override void OnShown(EventArgs e)
        {
            base.OnShown(e);
            RefreshTargets();
            timer.Start();
        }
        private void SetStatus(string s) { status = s; Invalidate(); }
        private void SetControls()
        {
            target.Enabled = reload.Enabled = source.Enabled = period.Enabled = !running;
            reset.Enabled = running;
            toggle.Text = running ? "停止监控" : "开始监控";
            toggle.BackColor = running ? PaintKit.Gold : PaintKit.Green;
        }
        private void Start(Target item, bool auto = false)
        {
            try
            {
                finder.Reset();
                session = new Session(item.Id, windows[period.SelectedIndex], source.SelectedIndex == 1, hardware.Checked, auto);
                blockedPid = 0;
                stats = session.Stats;
                lastGame = item.Name;
                hardwareText = "";
                data = new Reading();
                SetControls(); RefreshView();
            }
            catch (Exception ex) { blockedPid = item.Id; Stop("无法开始：" + ex.Message); }
        }
        private void StopManually()
        {
            blockedPid = session.Pid;
            Stop("已停止并保留数据。要继续监控此游戏，请点「开始监控」。");
        }
        private void Stop(string reason)
        {
            if (running)
            {
                hud.Hide(); session.Dispose();
                session = null; data = stats.Read();
                export.Enabled = data.Count > 0;
                hardwareText = "";
                SetControls();
            }
            SetStatus(reason);
        }
        private void ClearSession()
        {
            if (!running) return;
            session.Reset(); RefreshView();
        }
        private void RefreshView(bool force = true)
        {
            if (!running) { Invalidate(); return; }
            if (session.Finished) { Stop(session.Message); return; }
            IntPtr foreground = ForegroundWindow();
            bool drawHud = showHud.Checked && OwnerPid(foreground) == session.Pid;
            if (!drawHud && hud.Visible) hud.Hide();
            // Keep recording while both display surfaces are hidden.
            if (!drawHud && WindowState == FormWindowState.Minimized) return;
            if (!force && data.Count > 0 && (!drawHud || hud.Visible) &&
                refresh.ElapsedMilliseconds < 1000) return;
            refresh.Restart();
            data = stats.Read(true);
            hardwareText = hardware.Checked ? session.HardwareText : "";
            export.Enabled = data.Count > 0;
            string msg = session.Message;
            if (msg.Length == 0 && data.Count == 0) msg = "等待游戏提交新帧…";
            if (msg.Length == 0 && data.Game != null && data.Game.Count == 0) msg = "近 1 秒无新帧";
            string progress = data.Count.ToString("N0") + " 帧  ·  " + data.Seconds.ToString("0.0") + " 秒";
            string recent = data.Game == null ? "" : "近 1 秒  " + data.Game.Count + " 帧";
            status = msg.Length > 0 ? msg : recent + "    |    已记录  " + progress;
            if (drawHud) hud.UpdateHud(foreground, data, hardwareText);
            if (WindowState != FormWindowState.Minimized) Invalidate();
        }
        private void ExportCsv()
        {
            if (stats == null) return;
            int[] rows = stats.Export();
            if (rows.Length == 0) return;
            try
            {
                string dir = Directory.CreateDirectory(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "reports")).FullName;
                string name = "frames-" + DateTime.Now.ToString("yyyyMMdd-HHmmss-fff") + ".csv";
                using (var writer = new StreamWriter(new FileStream(Path.Combine(dir, name), FileMode.CreateNew), new UTF8Encoding(true)))
                {
                    writer.WriteLine("Frame,ElapsedMs,FrameTimeMs");
                    long sum = 0;
                    for (int i = 0; i < rows.Length; i++)
                    {
                        sum += rows[i];
                        writer.WriteLine(string.Format(CultureInfo.InvariantCulture, "{0},{1:0.000},{2:0.000}", i + 1, sum / 1000.0, rows[i] / 1000.0));
                    }
                }
                MessageBox.Show(this, "已保存 " + rows.Length + " 个帧间隔。\n" + Path.Combine(dir, name), "导出成功");
            }
            catch (Exception ex) { MessageBox.Show(this, ex.Message, "导出失败"); }
        }
        protected override void OnPaint(PaintEventArgs e)
        {
            if (period == null) return;
            Graphics g = e.Graphics;
            PaintKit.Setup(g, scale);
            using (var pen = new Pen(PaintKit.Green, 3))
                g.DrawLines(pen, new Point[] { new Point(25,31), new Point(32,31), new Point(37,19),
                    new Point(45,40), new Point(50,27), new Point(58,27) });
            PaintKit.Write(g, "FrameLite", 22, PaintKit.Ink, 65, 9, 142, 38, true, false, true);
            string badge = running ? (data.Stale ? "等待帧数据" : "正在采集") : (data.Count == 0 ? "待机" : "已停止");
            PaintKit.Write(g, badge, 13, running ? PaintKit.Green : PaintKit.Muted, 550, 12, 132, 34, true, true);
            PaintKit.Write(g, status, 13, PaintKit.Muted, 23, 140, 660, 28);
            PaintKit.Box(g, PaintKit.Line, 24, 174, 656, 1);
            PaintKit.Values(g, data, false);
            PaintKit.Plot(g, data);
            PaintKit.Box(g, PaintKit.Line, 24, 341, 656, 1);
            string footer = hardwareText.Length > 0 ? hardwareText : (data.Count > 0 ?
                lastGame + "   ·   " + data.Count.ToString("N0") + " 帧   ·   " + data.Seconds.ToString("0.0") + " 秒" :
                "进入游戏后会显示帧率和帧时间曲线。");
            PaintKit.Write(g, footer, 13, PaintKit.Ink, 23, 347, 660, 34);
        }
        protected override void OnFormClosed(FormClosedEventArgs e)
        {
            timer.Stop();
            if (running) session.Dispose();
            hud.Dispose(); timer.Dispose(); tips.Dispose();
            base.OnFormClosed(e);
        }
    }
}
