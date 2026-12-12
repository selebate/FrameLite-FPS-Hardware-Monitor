using System;
using System.Collections.Generic;
using System.Diagnostics;

namespace FrameLite
{
    // All intervals are measured in microseconds. Do not drop stutters or clamp FPS.
    internal sealed class Reading
    {
        public RecentFrameReading Game;
        public double Average, WorstMs, Seconds;
        public readonly double[] Peaks = new double[120];
        public int Count;
        public long Updated;
        public bool Stale { get { return Count == 0 || (Stopwatch.GetTimestamp() - Updated) > 2 * Stopwatch.Frequency; } }
        public static string Fps(double value)
        {
            return value > 0 ? value.ToString("0.0", System.Globalization.CultureInfo.InvariantCulture) : "—";
        }
    }

    internal sealed class Statistics
    {
        private readonly RecentFrameWindow game = new RecentFrameWindow();
        private RecentFrameReading snapshot;
        private long endUs, tickUs;
        private readonly Queue<int> frames = new Queue<int>(8192);
        private readonly long window;
        private long total, updated, revision, computed = -1;
        private int[] scratch = new int[8192];
        private Reading cached = new Reading();
        public Statistics(int seconds) { window = seconds * 1000000L; }

        public void Clear()
        {
            lock (frames)
            {
                frames.Clear(); game.Clear(); snapshot = null;
                total = updated = endUs = tickUs = 0;
                revision++;
            }
        }
        public void Add(double ms)
        {
            if (!(ms > 0 && ms <= int.MaxValue / 1000.0)) return;
            int us = Math.Max(1, (int)Math.Round(ms * 1000));
            lock (frames)
            {
                // RTSS and PresentMon can deliver several frames together. Reconstruct
                // their individual end times, never stamp the whole batch with the poll time.
                endUs += us;
                game.Add(endUs, us);
                if (snapshot == null || endUs - tickUs >= 100000)
                {
                    snapshot = game.Read(endUs);
                    tickUs = endUs;
                }
                frames.Enqueue(us);
                total += us;
                // Include the interval straddling the start of the selected window.
                while (total - frames.Peek() >= window) total -= frames.Dequeue();
                updated = Stopwatch.GetTimestamp();
                revision++;
            }
        }

        public int[] Export() { lock (frames) return frames.ToArray(); }

        // One UI reader, concurrent producers. Scan the snapshot outside the capture lock.
        public Reading Read(bool live = false)
        {
            long sum;
            Reading result;
            lock (frames)
            {
                RecentFrameReading current = snapshot;
                if (snapshot != null)
                {
                    long idleUs = (long)((Stopwatch.GetTimestamp() - updated) * (1000000.0 / Stopwatch.Frequency));
                    if (!live) current = game.Read(endUs);
                    else if (idleUs > 100000) current = game.Read(endUs + idleUs);
                }
                if (computed == revision) { cached.Game = current; return cached; }
                computed = revision;
                result = new Reading { Count = frames.Count, Updated = updated, Game = current };
                sum = total;
                if (scratch.Length < frames.Count) Array.Resize(ref scratch, frames.Count * 2);
                frames.CopyTo(scratch, 0);
            }
            cached = result;
            int n = result.Count;
            if (n == 0) return result;
            result.Seconds = sum / 1000000.0;
            result.Average = n / result.Seconds;
            // Max interval per 100 ms for the last 12 seconds.
            long age = 0;
            for (int i = n - 1; i >= 0 && age < 12000000; i--)
            {
                int bin = 119 - (int)(age / 100000);
                result.Peaks[bin] = Math.Max(result.Peaks[bin], scratch[i] / 1000.0);
                age += scratch[i];
            }
            int longest = 0;
            for (int i = 0; i < n; ++i) longest = Math.Max(longest, scratch[i]);
            result.WorstMs = longest / 1000.0;
            return result;
        }
    }
}
