using System;
using System.Collections.Generic;

namespace FrameLite
{
    internal sealed class RecentFrameReading
    {
        public readonly int Count, Fps, One, Tenth;
        public readonly double MeanMs;

        public RecentFrameReading(int count, double meanMs, int fps, int one, int tenth)
        {
            Count = count; MeanMs = meanMs; Fps = fps; One = one; Tenth = tenth;
        }

        public static readonly RecentFrameReading Empty = new RecentFrameReading(0, 1000, 1, 1, 1);
    }

    // A frame belongs to the window by its END timestamp. Keep its full duration
    // even if it began before the window. The left boundary is inclusive.
    internal sealed class RecentFrameWindow
    {
        private struct Frame { public long End; public int Duration; }
        private const long SpanUs = 1000000;
        private readonly Queue<Frame> history = new Queue<Frame>(512);
        private int[] work = new int[512];

        public void Clear() { history.Clear(); }

        public void Add(long timestampUs, int durationUs)
        {
            if (durationUs <= 0) return;
            while (history.Count > 0 && timestampUs - history.Peek().End > SpanUs) history.Dequeue();
            history.Enqueue(new Frame { End = timestampUs, Duration = durationUs });
        }

        private static int Rate(long durationUs, int count)
        {
            // Equivalent to floor(1000 / mean_ms + 0.5) with exact half-up rounding.
            return (int)((1000000L * count + durationUs / 2) / durationUs);
        }

        private int Low(int n, int divisor)
        {
            int k = Math.Max(1, n / divisor);
            long sum = 0;
            for (int i = n - k; i < n; ++i) sum += work[i];
            return Rate(sum, k);
        }

        public RecentFrameReading Read(long nowUs)
        {
            // An idle read must not discard samples. A delayed source can still
            // deliver another batch with timestamps earlier than the read clock.
            if (history.Count > work.Length) Array.Resize(ref work, history.Count * 2);
            int n = 0;
            long sum = 0;
            foreach (var item in history)
            {
                if (item.End > nowUs || nowUs - item.End > SpanUs) continue;
                work[n++] = item.Duration;
                sum += item.Duration;
            }
            if (n == 0) return RecentFrameReading.Empty;
            Array.Sort(work, 0, n);
            return new RecentFrameReading(n, sum / (1000.0 * n), Rate(sum, n), Low(n, 100), Low(n, 1000));
        }
    }
}
