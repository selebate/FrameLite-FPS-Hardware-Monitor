using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.Windows.Forms;

namespace FrameLite
{
    internal static class PaintKit
    {
        public static Color Hex(int rgb) { return Color.FromArgb(255, Color.FromArgb(rgb)); }
        public static readonly Color Background = Hex(0x10141B), Panel = Hex(0x19212B), Dark = Hex(0x0D1218),
            Line = Hex(0x2B3745), Ink = Hex(0xF1F5FC), Muted = Hex(0x9FADBD),
            Green = Hex(0x58E1BC), Blue = Hex(0x8DBDFF), Gold = Hex(0xFFC372);

        // Zero is a valid rounded result for a very long frame, distinct from no source.
        public static string Metric(Reading r, int column)
        {
            if (column == 3) return Reading.Fps(r.Average);
            var game = r.Game;
            if (game == null) return "—";
            return (column == 0 ? game.Fps : column == 1 ? game.One : game.Tenth).ToString();
        }

        public static void Setup(Graphics g, float scale)
        {
            g.ScaleTransform(scale, scale);
            g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;
            g.SmoothingMode = SmoothingMode.AntiAlias;
        }
        public static void Box(Graphics g, Color c, int x, int y, int w, int h)
        {
            using (var brush = new SolidBrush(c)) g.FillRectangle(brush, x, y, w, h);
        }
        public static void Write(Graphics g, string text, float size, Color c,
                                 int x, int y, int width, int h, bool bold = false, bool right = false, bool digits = false)
        {
            using (var font = new Font(digits ? "Segoe UI" : "Microsoft YaHei UI", size,
                           bold ? FontStyle.Bold : FontStyle.Regular, GraphicsUnit.Pixel))
            using (var brush = new SolidBrush(c))
            using (var format = new StringFormat { LineAlignment = StringAlignment.Center, FormatFlags = StringFormatFlags.NoWrap,
                        Alignment = right ? StringAlignment.Far : StringAlignment.Near, Trimming = StringTrimming.EllipsisCharacter })
                g.DrawString(text, font, brush, new RectangleF(x, y, width, h), format);
        }
        public static void Values(Graphics g, Reading r, bool hud)
        {
            string[] labels = { "FPS", "1% LOW", "0.1% LOW", "记录平均 FPS" };
            Color[] colors = { Green, Blue, Gold, Ink };
            for (int i = 0; i < (hud ? 3 : 4); i++)
            {
                int x = hud ? 10 + i * 113 : 30 + i * 165;
                Write(g, labels[i], hud ? 12 : 13, hud ? colors[i] : Muted, x, hud ? 5 : 183, 130, 20, true);
                Write(g, Metric(r, i), hud ? 25 : 33, hud ? Ink : colors[i],
                      x - 2, hud ? 21 : 201, hud ? 109 : 152, hud ? 34 : 46, true, false, true);
            }
        }
        public static void Plot(Graphics g, Reading r)
        {
            Box(g, Dark, 24, 254, 656, 79);
            double scale = Math.Max(16.67, r.WorstMs);
            const int bottom = 324;
            Box(g, Line, 36, bottom, 632, 1);
            for (int i = 0; i < r.Peaks.Length; i++)
            {
                if (r.Peaks[i] <= 0) continue;
                int h = Math.Max(1, (int)(r.Peaks[i] / scale * 41));
                int x = 36 + (int)(i * 5.27);
                Box(g, r.Peaks[i] > 33.34 ? Gold : Green, x, bottom - h, 4, h);
            }
            Write(g, "近 12 秒帧时间峰值  ·  每格 100 ms", 12, Muted, 33, 256, 350, 24);
            Write(g, "窗口最长帧   " + (r.Count > 0 ? r.WorstMs.ToString("0.00") + " ms" : "—"),
                  12, r.WorstMs > 33.34 ? Gold : Muted, 390, 256, 280, 24, false, true);
        }
    }

    // An independent click-through top-level window. No in-game graphics hooks.
    internal sealed class Hud : Form
    {
        private Reading data = new Reading();
        private string sensors = "";
        private readonly float scale;
        public Hud(float uiScale)
        {
            scale = uiScale; AutoScaleMode = AutoScaleMode.None;
            DoubleBuffered = true; FormBorderStyle = FormBorderStyle.None;
            BackColor = PaintKit.Dark;
            StartPosition = FormStartPosition.Manual;
            TopMost = true; ShowInTaskbar = false; Opacity = 0.91;
        }
        protected override bool ShowWithoutActivation { get { return true; } }
        protected override CreateParams CreateParams
        {
            get
            {
                var cp = base.CreateParams;
                cp.ExStyle |= 0x08000000 | 0x00000080 | 0x00080000 | 0x00000020;
                return cp;
            }
        }
        public void UpdateHud(IntPtr target, Reading r, string hw)
        {
            data = r; sensors = hw;
            int w = (int)((hw.Length == 0 ? 348 : 490) * scale);
            int h = (int)((hw.Length == 0 ? 60 : 83) * scale);
            Rectangle bounds = Screen.FromHandle(target).Bounds;
            Bounds = new Rectangle(bounds.Right - w - 16, bounds.Top + 16, w, h);
            if (!Visible) Show();
            Invalidate();
        }
        protected override void OnPaint(PaintEventArgs e)
        {
            Graphics g = e.Graphics;
            PaintKit.Setup(g, scale);
            PaintKit.Box(g, PaintKit.Green, 0, 0, 3, 83);
            PaintKit.Values(g, data, true);
            if (sensors.Length > 0)
            {
                PaintKit.Write(g, "记录平均 FPS", 12, PaintKit.Muted, 350, 5, 130, 20, true);
                PaintKit.Write(g, Reading.Fps(data.Average), 25, PaintKit.Ink, 348, 21, 132, 34, true, false, true);
                PaintKit.Write(g, sensors, 12, PaintKit.Ink, 10, 56, 474, 21, true);
            }
        }
    }
}
