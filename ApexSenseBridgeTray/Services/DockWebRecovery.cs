using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;
using System.Web.Script.Serialization;

namespace ApexSenseBridgeTray.Services
{
    // Space Station Web keeps the most recently applied custom animation in
    // this origin's local storage. Read only that entry, including when the
    // browser has compacted its write log into a LevelDB table.
    internal static class DockWebRecovery
    {
        private static readonly byte[] Key = Encoding.ASCII.GetBytes(
            "_https://space_station.flydigi.com\0\u0001gpa6.dock.custom-recovery.v1");
        private const int MaxValue = 16 * 1024 * 1024;
        private static readonly Regex Checksum = new Regex("\\\"checksum\\\":\\\"([0-9a-f]{8})\\\"(?=}$)");

        private sealed class Entry
        {
            public ulong Sequence;
            public byte[] Value;
            public bool Found;

            public void Set(ulong sequence, byte[] value)
            {
                if (Found && sequence < Sequence) return;
                Found = true;
                Sequence = sequence;
                Value = value;
            }
        }

        private sealed class Animation
        {
            public string Uid;
            public long AppliedAt;
            public byte[] Blob;
        }

        internal static void Refresh(string destination)
        {
            var animations = new Dictionary<string, Animation>(StringComparer.OrdinalIgnoreCase);
            foreach (string directory in Databases())
            {
                try
                {
                    var entry = new Entry();
                    foreach (string path in Directory.EnumerateFiles(directory))
                    {
                        string extension = Path.GetExtension(path);
                        if (extension != ".log" && extension != ".ldb" && extension != ".sst") continue;
                        if (!int.TryParse(Path.GetFileNameWithoutExtension(path), out int number)) continue;
                        try
                        {
                            using (var stream = new FileStream(path, FileMode.Open, FileAccess.Read,
                                       FileShare.ReadWrite | FileShare.Delete))
                            {
                                if (extension == ".log") ReadLog(stream, entry);
                                else ReadTable(stream, entry);
                            }
                        }
                        catch (IOException) { }
                        catch (InvalidDataException) { }
                    }
                    var animation = Decode(entry.Value);
                    if (animation == null) continue;
                    if (!animations.TryGetValue(animation.Uid, out var previous) ||
                        animation.AppliedAt > previous.AppliedAt)
                        animations[animation.Uid] = animation;
                }
                catch (IOException) { }
                catch (UnauthorizedAccessException) { }
            }
            Directory.CreateDirectory(destination);
            foreach (var animation in animations.Values)
            {
                var path = Path.Combine(destination, "dock_web_" + animation.Uid + ".bin");
                if (File.Exists(path) && File.ReadAllBytes(path).SequenceEqual(animation.Blob))
                {
                    File.SetLastWriteTimeUtc(path, DateTime.UtcNow);
                    continue;
                }
                File.WriteAllBytes(path + ".tmp", animation.Blob);
                if (File.Exists(path)) File.Replace(path + ".tmp", path, null);
                else File.Move(path + ".tmp", path);
            }
        }

        private static IEnumerable<string> Databases()
        {
            string local = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
            foreach (string relative in new[] { @"Microsoft\Edge\User Data", @"Google\Chrome\User Data",
                                               @"BraveSoftware\Brave-Browser\User Data" })
            {
                string root = Path.Combine(local, relative);
                if (!Directory.Exists(root)) continue;
                foreach (string profile in Directory.GetDirectories(root))
                {
                    string name = Path.GetFileName(profile);
                    if (name != "Default" && !name.StartsWith("Profile ", StringComparison.Ordinal)) continue;
                    string database = Path.Combine(profile, @"Local Storage\leveldb");
                    if (Directory.Exists(database)) yield return database;
                }
            }
        }

        private static Animation Decode(byte[] value)
        {
            if (value == null || value.Length < 2 || value.Length > MaxValue) return null;
            try
            {
                string json;
                if (value[0] == 0) json = Encoding.Unicode.GetString(value, 1, value.Length - 1);
                else if (value[0] == 1) json = Encoding.GetEncoding(28591).GetString(value, 1, value.Length - 1);
                else return null;
                var match = Checksum.Match(json);
                if (!match.Success) return null;
                uint hash = 2166136261;
                string unsigned = json.Remove(match.Groups[1].Index, match.Groups[1].Length);
                unchecked { foreach (char ch in unsigned) hash = (hash ^ ch) * 16777619; }
                if (hash.ToString("x8", CultureInfo.InvariantCulture) != match.Groups[1].Value) return null;
                var serializer = new JavaScriptSerializer { MaxJsonLength = MaxValue };
                var root = (Dictionary<string, object>)serializer.DeserializeObject(json);
                string uid = (string)root["uid"];
                if (!Regex.IsMatch(uid, "^[0-9a-f]{26}$")) return null;
                var config = (Dictionary<string, object>)root["config"];
                var frames = (object[])config["frames"];
                var colors = (object[])config["color"];
                if (Convert.ToInt32(config["mode"]) != 3 || frames.Length == 0 ||
                    frames.Length > 255 || colors.Length > 18 || Convert.ToInt32(config["useColorCount"]) != colors.Length)
                    return null;
                using (var output = new MemoryStream())
                {
                    byte brightness = ByteValue(config["brightness"]);
                    if (brightness > 100) return null;
                    output.WriteByte((byte)frames.Length);
                    output.WriteByte(ByteValue(config["period"]));
                    output.WriteByte(brightness);
                    output.WriteByte(3);
                    output.WriteByte(ByteValue(config["direction"]));
                    output.WriteByte((byte)colors.Length);
                    foreach (var color in colors) WriteColor(output, color);
                    foreach (var frame in frames)
                    {
                        var pixels = (object[])((Dictionary<string, object>)frame)["colors"];
                        if (pixels.Length != 162) return null;
                        foreach (var color in pixels) WriteColor(output, color);
                    }
                    return new Animation { Uid = uid, AppliedAt = Convert.ToInt64(root["appliedAt"]), Blob = output.ToArray() };
                }
            }
            catch (Exception ex) when (ex is ArgumentException || ex is InvalidOperationException ||
                ex is InvalidCastException || ex is KeyNotFoundException || ex is OverflowException ||
                ex is FormatException || ex is NullReferenceException) { return null; }
        }

        private static byte ByteValue(object value) { return Convert.ToByte(value, CultureInfo.InvariantCulture); }
        private static void WriteColor(Stream target, object value)
        {
            var rgb = (Dictionary<string, object>)value;
            target.WriteByte(ByteValue(rgb["red"]));
            target.WriteByte(ByteValue(rgb["green"]));
            target.WriteByte(ByteValue(rgb["blue"]));
        }

        private static ulong Varint(byte[] bytes, ref int position, int limit)
        {
            ulong value = 0;
            for (int shift = 0; shift < 64 && position < limit; shift += 7)
            {
                byte b = bytes[position++];
                value |= (ulong)(b & 127) << shift;
                if (b < 128) return value;
            }
            throw new InvalidDataException("Invalid LevelDB varint.");
        }

        private static int Length(byte[] bytes, ref int position, int limit)
        {
            ulong size = Varint(bytes, ref position, limit);
            if (size > MaxValue) throw new InvalidDataException("Invalid LevelDB length.");
            return (int)size;
        }

        private static byte[] ReadSlice(byte[] bytes, ref int position, int size, int limit)
        {
            if (size < 0 || size > limit - position) throw new InvalidDataException("Incomplete LevelDB data.");
            var result = new byte[size];
            Buffer.BlockCopy(bytes, position, result, 0, size);
            position += size;
            return result;
        }

        private static void ReadLog(Stream stream, Entry entry)
        {
            const int blockSize = 32768;
            byte[] block = new byte[blockSize];
            using (var record = new MemoryStream())
            {
                bool collecting = false;
                int count;
                while ((count = stream.Read(block, 0, block.Length)) > 0)
                {
                    int offset = 0;
                    while (offset + 7 <= count)
                    {
                        int size = block[offset + 4] | block[offset + 5] << 8;
                        byte type = block[offset + 6];
                        offset += 7;
                        if (size == 0 || size > count - offset) break;
                        if (type == 1 || type == 2) { record.SetLength(0); collecting = true; }
                        if (collecting && record.Length + size <= MaxValue)
                        {
                            record.Write(block, offset, size);
                            if (type == 1 || type == 4)
                            {
                                ReadBatch(record.ToArray(), entry);
                                collecting = false;
                            }
                        }
                        else collecting = false;
                        offset += size;
                    }
                }
            }
        }

        private static void ReadBatch(byte[] record, Entry entry)
        {
            if (record.Length < 12) return;
            ulong sequence = BitConverter.ToUInt64(record, 0);
            uint count = BitConverter.ToUInt32(record, 8);
            int position = 12;
            for (uint i = 0; i < count && position < record.Length; i++)
            {
                byte type = record[position++];
                if (type > 1) return;
                var key = ReadSlice(record, ref position, Length(record, ref position, record.Length), record.Length);
                bool match = key.SequenceEqual(Key);
                if (type == 0) { if (match) entry.Set(sequence + i, null); continue; }
                int length = Length(record, ref position, record.Length);
                if (length > record.Length - position) return;
                if (match) entry.Set(sequence + i, ReadSlice(record, ref position, length, record.Length));
                else position += length;
            }
        }

        private static byte[] ReadAt(Stream stream, long offset, int length)
        {
            if (offset < 0 || length < 0 || length > MaxValue || offset > stream.Length - length)
                throw new InvalidDataException("Invalid LevelDB block.");
            byte[] data = new byte[length];
            stream.Position = offset;
            int read = 0;
            while (read < length)
            {
                int n = stream.Read(data, read, length - read);
                if (n == 0) throw new EndOfStreamException();
                read += n;
            }
            return data;
        }

        private static byte[] ReadBlock(Stream stream, byte[] handle, ref int position)
        {
            ulong offset = Varint(handle, ref position, handle.Length);
            int size = Length(handle, ref position, handle.Length);
            if (offset > long.MaxValue || size > MaxValue - 5) throw new InvalidDataException();
            var bytes = ReadAt(stream, (long)offset, size + 5);
            byte compression = bytes[size];
            Array.Resize(ref bytes, size);
            if (compression == 0) return bytes;
            if (compression == 1) return DecompressSnappy(bytes);
            throw new InvalidDataException("Unsupported LevelDB compression.");
        }

        private static void ReadTable(Stream stream, Entry entry)
        {
            if (stream.Length < 48) return;
            byte[] footer = ReadAt(stream, stream.Length - 48, 48);
            if (BitConverter.ToUInt64(footer, 40) != 0xdb4775248b80fb57UL) return;
            int position = 0;
            Varint(footer, ref position, 40);
            Varint(footer, ref position, 40);
            var index = ReadBlock(stream, footer, ref position);
            VisitBlock(index, (ignored, handle) =>
            {
                int start = 0;
                var block = ReadBlock(stream, handle, ref start);
                VisitBlock(block, (key, value) =>
                {
                    if (key.Length != Key.Length + 8 || !key.Take(Key.Length).SequenceEqual(Key)) return;
                    ulong tag = BitConverter.ToUInt64(key, Key.Length);
                    if ((tag & 255) <= 1) entry.Set(tag >> 8, (tag & 255) == 1 ? value : null);
                }, true);
            }, false);
        }

        private static void VisitBlock(byte[] block, Action<byte[], byte[]> visit, bool filter)
        {
            if (block.Length < 4) return;
            uint restarts = BitConverter.ToUInt32(block, block.Length - 4);
            if (restarts > (block.Length - 4) / 4) throw new InvalidDataException();
            int limit = block.Length - 4 - (int)restarts * 4;
            int position = 0;
            var previous = new byte[0];
            while (position < limit)
            {
                int shared = Length(block, ref position, limit);
                int suffix = Length(block, ref position, limit);
                int length = Length(block, ref position, limit);
                if (shared > previous.Length || suffix > limit - position || shared + suffix > MaxValue)
                    throw new InvalidDataException();
                var key = new byte[shared + suffix];
                Buffer.BlockCopy(previous, 0, key, 0, shared);
                Buffer.BlockCopy(block, position, key, shared, suffix);
                position += suffix;
                if (length > limit - position) throw new InvalidDataException();
                if (!filter || (key.Length == Key.Length + 8 && key.Take(Key.Length).SequenceEqual(Key)))
                    visit(key, ReadSlice(block, ref position, length, limit));
                else position += length;
                previous = key;
            }
        }

        private static byte[] DecompressSnappy(byte[] input)
        {
            int position = 0, written = 0;
            var output = new byte[Length(input, ref position, input.Length)];
            while (position < input.Length && written < output.Length)
            {
                int tag = input[position++];
                int type = tag & 3;
                int count;
                if (type == 0)
                {
                    count = tag >> 2;
                    if (count >= 60) count = ReadLittle(input, ref position, count - 59);
                    count++;
                    if (count <= 0 || count > input.Length - position || count > output.Length - written)
                        throw new InvalidDataException();
                    Buffer.BlockCopy(input, position, output, written, count);
                    position += count;
                    written += count;
                    continue;
                }
                int offset;
                if (type == 1)
                {
                    count = 4 + ((tag >> 2) & 7);
                    offset = ((tag & 0xe0) << 3) | ReadLittle(input, ref position, 1);
                }
                else
                {
                    count = 1 + (tag >> 2);
                    offset = ReadLittle(input, ref position, type == 2 ? 2 : 4);
                }
                if (offset <= 0 || offset > written || count > output.Length - written)
                    throw new InvalidDataException();
                for (int i = 0; i < count; i++, written++) output[written] = output[written - offset];
            }
            if (written != output.Length || position != input.Length) throw new InvalidDataException();
            return output;
        }

        private static int ReadLittle(byte[] input, ref int position, int size)
        {
            if (size > input.Length - position) throw new InvalidDataException();
            int value = 0;
            for (int i = 0; i < size; i++) value |= input[position++] << (8 * i);
            return value;
        }
    }
}
