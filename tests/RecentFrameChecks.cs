using System;
using System.Collections.Generic;
using System.Linq;

namespace FrameLite
{
    internal static class RecentFrameChecks
    {
        private static void Expect(RecentFrameReading r, string label, int n, double mean, int fps, int one, int tenth)
        {
            if (r.Count != n || !(Math.Abs(r.MeanMs - mean) < 1e-8) ||
                r.Fps != fps || r.One != one || r.Tenth != tenth)
                throw new Exception(string.Format(
                    "Recent frames {0}: expected n={1} mean={2:R} FPS={3}/{4}/{5}, got n={6} mean={7:R} FPS={8}/{9}/{10}",
                    label, n, mean, fps, one, tenth, r.Count, r.MeanMs, r.Fps, r.One, r.Tenth));
        }

        private static int Rate(double meanMs)
        {
            return (int)Math.Floor(1000.0 / meanMs + 0.5);
        }

        private static void CheckTailSizes()
        {
            var window = new RecentFrameWindow();
            long now = 0;
            int[] sizes = { 99, 100, 199, 200, 299, 1000, 1999, 2000 };
            int[] expectedOne = { 125, 125, 125, 167, 167, 658, 1011, 1042 };
            for (int n = 1, j = 0; n <= 2000; n++)
            {
                // All 2,000 intervals fit inside one second. The two slowest are 8 and 4 ms.
                int us = n == 9 ? 4000 : n == 67 ? 8000 : 400;
                now += us;
                window.Add(now, us);
                if (n != sizes[j]) continue;
                double mean = now / (1000.0 * n);
                Expect(window.Read(now), "k at N=" + n, n, mean, Rate(mean), expectedOne[j], n < 2000 ? 125 : 167);
                j++;
            }
        }

        private static void CheckReplay()
        {
            // Independent replay: select by end timestamp from the entire trace and
            // recompute all three arithmetic means from scratch at each query.
            var history = new List<Tuple<long, double>>();
            var window = new RecentFrameWindow();
            var rng = new Random(20261212);
            long now = 5000000000L;
            for (int i = 0; i < 6000; ++i)
            {
                int duration = i < 2800 ? rng.Next(125, 626) : rng.Next(500, 8501);
                if (i == 2950 || i == 4200) duration = 300000;
                now += duration;
                history.Add(Tuple.Create(now, duration / 1000.0));
                window.Add(now, duration);
                if (i % 19 != 0 && i != 5999) continue;
                double[] ms = history.Where(t => t.Item1 >= now - 1000000L)
                    .Select(t => t.Item2).OrderByDescending(v => v).ToArray();
                int n = ms.Length;
                int k1 = Math.Max(1, (int)Math.Floor(n / 100.0));
                int k01 = Math.Max(1, (int)Math.Floor(n / 1000.0));
                Expect(window.Read(now), "replay " + i, n, ms.Average(), Rate(ms.Average()),
                    Rate(ms.Take(k1).Average()), Rate(ms.Take(k01).Average()));
            }
        }

        public static void Run()
        {
            var window = new RecentFrameWindow();
            Expect(window.Read(0), "empty", 0, 1000, 1, 1, 1);
            window.Add(16000, 16000);
            // 62.5 must round up, unlike midpoint-to-even.
            Expect(window.Read(16000), "first frame", 1, 16, 63, 63, 63);
            window.Add(20000, 4000);
            Expect(window.Read(20000), "second frame", 2, 10, 100, 63, 63);
            Expect(window.Read(1016000), "inclusive 1s", 2, 10, 100, 63, 63);
            Expect(window.Read(1016001), "1s + 1us", 1, 4, 250, 250, 250);
            Expect(window.Read(1020001), "no new frames", 0, 1000, 1, 1, 1);
            window.Add(2120000, 2100000);
            Expect(window.Read(2120000), "long frame rounds to zero", 1, 2100, 0, 0, 0);
            window.Clear();
            Expect(window.Read(2120000), "clear", 0, 1000, 1, 1, 1);

            // Synthetic 219-frame illustration from the supplied note, section 7.
            long now = 2120000;
            for (int i = 0; i < 219; ++i)
            {
                int duration = i == 82 ? 91000 : 4167;
                now += duration;
                window.Add(now, duration);
            }
            Expect(window.Read(now), "91ms spike", 219, (91 + 218 * 4.167) / 219, 219, 21, 11);
            CheckTailSizes();
            CheckReplay();
            Console.WriteLine("Recent-frame startup, time boundaries, tail sizes and replay passed");
        }
    }
}
