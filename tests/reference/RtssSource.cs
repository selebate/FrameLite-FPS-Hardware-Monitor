using System;
using System.IO;
using System.IO.MemoryMappedFiles;

namespace FrameLite
{
    // RTSS SDK, RTSSSharedMemory.h v2.5+ and OverlayDataProviderInternal.cpp.
    // The history is maintained separately from the optional benchmark counters.
    internal sealed class RtssSource : IDisposable
    {
        private const string MapName = "RTSSSharedMemoryV2";
        private const uint Signature = 0x52545353;
        private const int Length = 1024, Mask = Length - 1;
        private const int Ring = 924, Position = Ring + Length * sizeof(uint);
        private uint[] previous = new uint[Length], current = new uint[Length];
        private int lastPid;
        private long lastEntry;
        private uint lastPosition;
        private bool seedRecent;

        public RtssSource(bool includeRecent = false) { seedRecent = includeRecent; }

        public void Reset()
        {
            lastPid = 0;
            lastEntry = 0;
            lastPosition = 0;
            seedRecent = false;
        }

        public void Dispose() { Reset(); }

        private void Disconnect(Action reset)
        {
            if (lastPid == 0) return;
            Reset();
            reset();
        }

        public string Poll(int pid, Action<double> frameMs, Action reset)
        {
            if (pid != lastPid) Disconnect(reset);
            if (pid <= 0) return "等待选择游戏";

            long entry = 0;
            uint position = 0;
            string error;
            try
            {
                // Don't keep a stale mapping alive when RTSS exits or restarts.
                using (var map = MemoryMappedFile.OpenExisting(MapName, MemoryMappedFileRights.Read))
                using (var view = map.CreateViewAccessor(0, 0, MemoryMappedFileAccess.Read))
                    error = Snapshot(view, pid, out entry, out position);
            }
            catch (FileNotFoundException) { error = "请先启动 RTSS"; }
            catch (UnauthorizedAccessException) { error = "无法读取 RTSS，请检查权限"; }
            catch (IOException) { error = "RTSS 暂时不可用"; }
            // An unstable snapshot can be retried next tick without losing our cursor.
            if (error == "") return "";
            if (error != null)
            {
                Disconnect(reset);
                return error;
            }

            int first = (int)(lastPosition & Mask);
            int count = 0;
            if (lastPid == 0 && seedRecent)
            {
                // Automatic attachment can take two polls. Recover the newest second
                // from the already-moving ring so the first panel has real values.
                seedRecent = false;
                first = (int)(position & Mask);
                long age = 0;
                while (age <= 1000000 && count < Length)
                {
                    int slot = (first - 1) & Mask;
                    if (current[slot] == 0 || current[slot] > int.MaxValue) break;
                    first = slot;
                    age += current[slot];
                    count++;
                }
            }
            else if (lastPid != 0)
            {
                // Some writers wrap the cursor itself, others only mask the array index.
                uint advance = unchecked(position - lastPosition);
                if (position < Length && lastPosition < Length) advance &= Mask;
                if (entry != lastEntry || advance > Length || !Continuous(first, (int)advance))
                    reset();
                else
                    count = (int)advance;
            }

            lastPid = pid;
            lastEntry = entry;
            lastPosition = position;
            uint[] temp = previous;
            previous = current;
            current = temp;
            for (int i = 0; i < count; i++)
                frameMs(previous[(first + i) & Mask] / 1000.0);
            return "";
        }

        private bool Continuous(int first, int count)
        {
            // New samples must be populated. Older slots should survive unchanged.
            // Skip the next free slot because RTSS may be preparing its next frame.
            for (int i = 0; i < count; i++)
                if (current[(first + i) & Mask] == 0) return false;
            for (int i = count + 1; i < Length; i++)
            {
                int index = (first + i) & Mask;
                if (previous[index] != current[index]) return false;
            }
            return true;
        }

        private string Snapshot(MemoryMappedViewAccessor view, int pid, out long entry, out uint position)
        {
            entry = 0;
            position = 0;
            if (view.Capacity < 20 || view.ReadUInt32(0) != Signature)
                return "等待 RTSS 就绪";
            uint version = view.ReadUInt32(4);
            long stride = view.ReadUInt32(8);
            long start = view.ReadUInt32(12);
            uint slots = view.ReadUInt32(16);
            if ((version >> 16) != 2 || version < 0x20005 || stride < Position + 4 ||
                slots > 4096 || start < 20 || start + slots * stride > view.Capacity)
                return "RTSS 共享内存格式不兼容";

            for (uint i = 0; i < slots; i++)
            {
                entry = start + i * stride;
                if (view.ReadInt32(entry) != pid) continue;
                for (int attempt = 0; attempt < 3; attempt++)
                {
                    // Position points to the next write. Retry if the writer advanced.
                    position = view.ReadUInt32(entry + Position);
                    if (view.ReadArray(entry + Ring, current, 0, Length) == Length &&
                        view.ReadUInt32(entry + Position) == position &&
                        view.ReadInt32(entry) == pid && view.ReadUInt32(0) == Signature)
                        return null;
                }
                return "";
            }
            return "等待 RTSS 识别游戏";
        }
    }
}
