// Sacra Ancaria launcher. Copyright (C) 2026 Bardur. GPL-3.0-or-later, see LICENSE.
// What is in a file that somebody downloaded: a zip, another archive, a folder, a single file. Each piece gets the place the game has for it, the rest is left
// out. Programs are never started and never copied. When the same file is there more than once, its folders are versions to choose from.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text.RegularExpressions;
using System.Threading;

namespace SacraAncaria
{
    public class Piece { public string From, To; public long Size; public uint? Crc; public Func<Stream> Open; }
    public class Way { public string Name = ""; public List<Piece> Pieces = new List<Piece>(); }

    // A zip made elsewhere may hold names no file here can have: «Icon\r» of a Mac, «red -> blue», Japanese letters that read here as others. For one of them .NET refuses the
    // whole archive. So in the list of its files, at the end of the zip, those letters are read as «_»; everything else is read as it is.
    public sealed class Zip : Stream
    {
        public static ZipArchive Read(string path)
        {
            var z = new Zip(Util.Open(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete)); try { return new ZipArchive(z, ZipArchiveMode.Read); } catch (Exception) { z.Dispose(); throw; }
        }

        readonly FileStream f; readonly List<long> bad = new List<long>();
        Zip(FileStream file) { f = file; try { Look(); } catch (Exception e) { if (!(e is IOException || e is ArgumentException || e is IndexOutOfRangeException)) throw; bad.Clear(); } f.Position = 0; }      // what is wrong with it .NET says better
        byte[] At(long from, int n) { var b = new byte[n]; f.Position = from; if (Util.Fill(f, b, n) != n) throw new EndOfStreamException(); return b; }
        void Look()
        {
            int n = (int)Math.Min(f.Length, 22 + 65535); var b = At(f.Length - n, n); int e = n - 22; while (e >= 0 && BitConverter.ToUInt32(b, e) != 0x06054B50) e--; if (e < 0) return;
            long size = BitConverter.ToUInt32(b, e + 12), from = BitConverter.ToUInt32(b, e + 16);
            if ((size == uint.MaxValue || from == uint.MaxValue) && e >= 20 && BitConverter.ToUInt32(b, e - 20) == 0x07064B50) { b = At(BitConverter.ToInt64(b, e - 12), 56); size = BitConverter.ToInt64(b, 40); from = BitConverter.ToInt64(b, 48); }
            if (size > 64 << 20) return; b = At(from, (int)size);
            for (int p = 0; p + 46 <= b.Length && BitConverter.ToUInt32(b, p) == 0x02014B50;)
            {
                int name = BitConverter.ToUInt16(b, p + 28); for (int i = p + 46; i < p + 46 + name; i++) if (b[i] < 32 || b[i] == '"' || b[i] == '<' || b[i] == '>' || b[i] == '|') bad.Add(from + i);
                p += 46 + name + BitConverter.ToUInt16(b, p + 30) + BitConverter.ToUInt16(b, p + 32);
            }
        }
        public override int Read(byte[] buffer, int offset, int count)
        {
            long at = f.Position; int n = f.Read(buffer, offset, count);
            if (bad.Count > 0 && n > 0) { int i = bad.BinarySearch(at); for (i = i < 0 ? ~i : i; i < bad.Count && bad[i] < at + n; i++) buffer[offset + (int)(bad[i] - at)] = (byte)'_'; }
            return n;
        }
        public override long Seek(long offset, SeekOrigin origin) { return f.Seek(offset, origin); }
        public override long Position { get { return f.Position; } set { f.Position = value; } }
        public override long Length { get { return f.Length; } }
        public override bool CanRead { get { return true; } }
        public override bool CanSeek { get { return true; } }
        public override bool CanWrite { get { return false; } }
        public override void Flush() { }
        public override void SetLength(long value) { throw new NotSupportedException(); }
        public override void Write(byte[] buffer, int offset, int count) { throw new NotSupportedException(); }
        protected override void Dispose(bool all) { if (all) f.Dispose(); base.Dispose(all); }
    }

    public sealed class Parcel : IDisposable
    {
        public readonly string Name; public readonly List<Way> Ways = new List<Way>(); readonly ZipArchive zip; readonly string temp;
        static readonly Regex Archive = new Regex(@"\.(zip|rar|7z)$", RegexOptions.IgnoreCase), Program = new Regex(@"\.(exe|dll|asi|msi|bat|cmd|ps1|vbs|jar|scr|com)$", RegexOptions.IgnoreCase);
        static readonly Regex Picture = new Regex(@"(^|\\)(ddraw|d3dimm|d3d\d+|dxgi)\.dll$", RegexOptions.IgnoreCase);

        public Parcel(IList<string> paths, string game)
        {
            string path = paths[0]; Name = Title(path); var all = new List<Piece>();
            try
            {
                if (paths.Count > 1) foreach (var f in paths) { if (Directory.Exists(f)) Folder(f, Path.GetFileName(f.TrimEnd('\\')) + "\\", all); else if (File.Exists(f)) all.Add(One(f, Path.GetFileName(f))); }      // several loose files are one mod
                else if (Regex.IsMatch(path, @"\.zip$", RegexOptions.IgnoreCase) && File.Exists(path))
                {
                    zip = Safe(path, () => Zip.Read(path));
                    foreach (var x in Safe(path, () => zip.Entries.ToList())) { var e = x; if (Util.Sound(e.FullName) && e.Name != "") all.Add(new Piece { From = e.FullName.Replace('/', '\\'), Size = e.Length, Open = () => e.Open() }); }
                }
                else if (Archive.IsMatch(path) && File.Exists(path)) { temp = Path.Combine(Path.GetTempPath(), "Sacra Ancaria " + Guid.NewGuid().ToString("N")); Directory.CreateDirectory(temp); if (Tar("-xf \"" + path + "\" -C \"" + temp + "\"", 600) == null) throw new SetupError("m_archive", Path.GetFileName(path)); Folder(temp, "", all); }
                else if (Directory.Exists(path)) Folder(path, "", all);
                else if (File.Exists(path)) all.Add(One(path, Path.GetFileName(path)));
                foreach (var p in all) p.To = Place(p.From, game); Mods_(all);
                bool programs = all.Any(p => Program.IsMatch(p.From)); string other = all.Any(p => Picture.IsMatch(p.From)) ? "m_gfx_no" : programs ? "m_program" : "m_nothing";
                all.RemoveAll(p => p.To == null || Program.IsMatch(p.From) || !Mods.Inside(p.To)); if (all.Count == 0) throw new SetupError(other, Name); Ways = Split(all);
            }
            catch (Exception) { Dispose(); throw; }
        }
        public void Dispose() { if (zip != null) zip.Dispose(); if (temp != null) try { Util.DeleteDir(temp, true); } catch (Exception) { } }
        static T Safe<T>(string path, Func<T> job) { try { return job(); } catch (InvalidDataException) { throw new SetupError("m_archive", Path.GetFileName(path)); } }

        // «Seraphim_Hair-12-1-0-1612345678.zip», as the pages give them, is «Seraphim Hair».
        public static string Title(string path)
        {
            string n = Directory.Exists(path) ? new DirectoryInfo(path).Name : Path.GetFileNameWithoutExtension(path); n = Regex.Replace(Regex.Replace(n, @"-\d+(-[\da-z]+)*-\d{9,11}( ?\(\d+\))?$", ""), @"[ _]+", " ").Trim(); return n == "" ? "Mod" : n.Length > 60 ? n.Substring(0, 60).Trim() : n;
        }
        internal static Piece One(string f, string name) { return new Piece { From = name, Size = new FileInfo(f).Length, Open = () => Util.Open(f, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete) }; }
        internal static void Folder(string dir, string at, List<Piece> all)
        {
            foreach (var f in Directory.GetFiles(dir)) if ((File.GetAttributes(f) & FileAttributes.ReparsePoint) == 0) all.Add(One(f, at + Path.GetFileName(f)));
            if (all.Count > 50000) throw new SetupError("m_nothing", Path.GetFileName(dir)); foreach (var d in Directory.GetDirectories(dir)) if (!Util.IsLink(d)) Folder(d, at + Path.GetFileName(d) + "\\", all);
        }

        // Windows has a program of its own that opens these archives; null if it cannot. It gives back what it says: the names, when asked for them.
        static string Tar(string what, int seconds)
        {
            string exe = Path.Combine(Environment.SystemDirectory, "tar.exe"); if (!File.Exists(exe)) return null;
            using (var p = Process.Start(new ProcessStartInfo(exe, what) { UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true }))
            {
                p.ErrorDataReceived += delegate { }; p.BeginErrorReadLine(); var t = p.StandardOutput.ReadToEndAsync(); if (!p.WaitForExit(seconds * 1000)) { p.Kill(); return null; } return p.ExitCode == 0 ? t.Result : null;
            }
        }

        // Where a file of a mod goes in the game; null: the game has no place for it.
        static string Place(string from, string game)
        {
            string p = from.ToLowerInvariant(), n = Path.GetFileName(p), d = Path.GetFileName(Path.GetDirectoryName(p) ?? "");
            if (n == "global.res") { var there = Directory.Exists(Path.Combine(game, "scripts")) ? Directory.GetDirectories(Path.Combine(game, "scripts")).Select(x => Path.GetFileName(x).ToLowerInvariant()).ToList() : new List<string>(); return there.Contains(d) ? "scripts\\" + d + "\\" + n : there.Count == 1 ? "scripts\\" + there[0] + "\\" + n : null; }
            for (string s = p; s != ""; s = s.Contains("\\") ? s.Substring(s.IndexOf('\\') + 1) : "") if (Mods.Known(s) != null) return s;                                 // it has the folders of the game
            if (Mods.Pack.IsMatch(n) && Mods.Known("pak\\" + n) == null || Mods.Loose(n)) return "pak\\" + (Mods.Loose(n) ? n.ToUpperInvariant() : n);
            var same = Mods.Called(n); return same.Count == 1 ? same[0] : null;
        }
        // A mod of Sacred Gear is a folder with a mod.lua: it goes in whole.
        static void Mods_(List<Piece> all)
        {
            foreach (var card in all.Where(p => Path.GetFileName(p.From).Equals("mod.lua", StringComparison.OrdinalIgnoreCase) && p.Size < 1 << 20).ToList())
            {
                string root = Path.GetDirectoryName(card.From) ?? "", id; using (var r = new StreamReader(card.Open())) if (!Gear.Card(r.ReadToEnd()).TryGetValue("id", out id) || !Regex.IsMatch(id, @"^[\w\-]{1,60}$")) continue;
                foreach (var p in all.Where(p => root == "" || p.From.StartsWith(root + "\\", StringComparison.OrdinalIgnoreCase))) p.To = "mods\\" + (root == "" ? id : Path.GetFileName(root)) + "\\" + p.From.Substring(root == "" ? 0 : root.Length + 1);
            }
        }

        static List<Way> Split(List<Piece> all)
        {
            Func<IEnumerable<Piece>, bool> once = l => l.GroupBy(p => p.To, StringComparer.OrdinalIgnoreCase).All(g => g.Count() == 1);
            if (once(all)) return new List<Way> { new Way { Pieces = all } };
            Func<Piece, string[]> dirs = p => (Path.GetDirectoryName(p.From) ?? "").Split(new[] { '\\' }, StringSplitOptions.RemoveEmptyEntries); int common = 0, most = all.Max(p => dirs(p).Length);
            while (all.All(p => dirs(p).Length > common) && all.Select(p => dirs(p)[common].ToLowerInvariant()).Distinct().Count() == 1) common++;
            for (int d = common + 1; d <= most; d++)
            {
                var shared = all.Where(p => dirs(p).Length < d).ToList(); var l = new List<Way>();
                foreach (var g in all.Where(p => dirs(p).Length >= d).GroupBy(p => string.Join("\\", dirs(p).Skip(common).Take(d - common)), StringComparer.OrdinalIgnoreCase)) l.Add(new Way { Name = g.Key.Replace("\\", " · ").Replace('_', ' '), Pieces = g.Concat(shared.Where(s => !g.Any(p => p.To.Equals(s.To, StringComparison.OrdinalIgnoreCase)))).ToList() });
                if (l.Count > 0 && l.All(w => once(w.Pieces))) return l;
            }
            return new List<Way> { new Way { Pieces = all.GroupBy(p => p.To, StringComparer.OrdinalIgnoreCase).Select(g => g.OrderBy(p => p.From.Length).First()).ToList() } };        // twice in the same folder: the one with the shorter name
        }

        // Copies one version into the game and switches it on. The answer: the names of the mods that had to go off for it.
        public List<string> Into(string game, Way w, CancellationToken stop, Action<string> log)
        {
            if (w.Pieces.Any(p => Gear.Dir(p.To) != null) && !Gear.There(game)) throw new SetupError("m_gearless", Name); if (w.Pieces.Any(p => !Mods.Extra(p.To) && !Mods.Stock(p.To)) && !Mods.Serves(game)) throw new SetupError("m_old", Name);
            long need = w.Pieces.Sum(p => p.Size) + (100L << 20), free = Engine.FreeOf(game); if (free < need) throw new SetupError("no_space", Engine.Size(need), Engine.Size(free));
            string name = Name + (w.Name == "" ? "" : " · " + w.Name), id = Mods.New(game, name), dir = Path.Combine(game, Mods.Folder, id + ".new"); var m = new Mod { id = id, name = name, kind = Mods.KindOf(w.Pieces.Select(p => p.To)) }; var taken = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            Directory.CreateDirectory(dir);
            try
            {
                foreach (var p in w.Pieces)
                {
                    string to = p.To; bool given = Mods.Stock(to); if (given || Mods.Known(to) == null && Regex.IsMatch(to, @"^pak\\texture\d\d\.pak$", RegexOptions.IgnoreCase)) to = Number(game, given ? "pak\\texture04.pak" : to, taken); taken.Add(to); string f = Path.Combine(dir, to); Directory.CreateDirectory(Path.GetDirectoryName(f));
                    using (var from = p.Open()) using (var o = Util.Open(f, FileMode.Create, FileAccess.Write, FileShare.Read)) { var b = new byte[1 << 20]; for (int n; (n = from.Read(b, 0, b.Length)) > 0; o.Write(b, 0, n)) stop.ThrowIfCancellationRequested(); o.Flush(true); }
                    if (!Fits(f, game, to)) throw new SetupError("m_bad", Path.GetFileName(p.From));
                    if (given && !Mods.Strip(f, stop)) { Util.Delete(f); taken.Remove(to); } else m.files.Add(new ModFile { path = to, sha = Util.ShaFile(f) });
                }
                if (m.files.Count == 0) throw new SetupError("m_nothing", Name);
                log("mod " + id + ": " + m.files.Count + " files, " + m.kind); return Mods.Take(game, m, log);
            }
            catch (Exception) { if (Directory.Exists(dir)) Util.DeleteDir(dir, true); Mods.Tidy(game); throw; }
        }
        // A pack of pictures has a number of its own, from 0 to 15: if it is taken, the first free one after those of the game. It does not say who wins: Mods.Tell does.
        static string Number(string game, string path, HashSet<string> taken)
        {
            var used = new HashSet<string>(taken, StringComparer.OrdinalIgnoreCase); foreach (var m in Mods.Load(game)) used.UnionWith(m.files.Select(x => x.path));
            Func<string, bool> free = p => Mods.Known(p) == null && !used.Contains(p) && !new[] { "", "remaster", Nuova.Folder }.Any(d => File.Exists(Path.Combine(game, d, p)));
            if (free(path)) return path; string n = Enumerable.Range(4, 12).Select(i => "pak\\texture" + i.ToString("00") + ".pak").FirstOrDefault(free); if (n == null) throw new SetupError("m_packs"); return n;
        }
        // What takes the place of a pack of the game has to be a pack of the same kind.
        static bool Fits(string f, string game, string to)
        {
            if (!to.EndsWith(".pak", StringComparison.OrdinalIgnoreCase)) return new FileInfo(f).Length > 0; Func<string, string> head = p => { using (var s = Util.Open(p, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete)) { var b = new byte[3]; return Util.Fill(s, b, 3) == 3 ? Ini.Latin.GetString(b) : ""; } };
            string like = Path.Combine(game, Regex.Replace(to, @"\d\d\.pak$", ".pak", RegexOptions.IgnoreCase)); return head(f) != "" && (!File.Exists(like) || head(f) == head(like));
        }

        // ------------------------------------------------------------------ the folder where the browser puts what it downloads

        [DllImport("shell32.dll")] static extern int SHGetKnownFolderPath([MarshalAs(UnmanagedType.LPStruct)] Guid id, uint flags, IntPtr token, out IntPtr path);
        static string Known(string id) { IntPtr p; if (SHGetKnownFolderPath(new Guid(id), 0, IntPtr.Zero, out p) != 0) return null; try { return Marshal.PtrToStringUni(p); } finally { Marshal.FreeCoTaskMem(p); } }
        public static string Downloads = Known("374DE290-123F-4565-9164-39C4925E467B");
        static readonly Dictionary<string, bool> looked = new Dictionary<string, bool>();
        // The archives of the last weeks in which there is something for the game. Of the others nothing is written anywhere, not even their name.
        public static List<string> Arrived(string game)
        {
            var l = new List<string>(); if (Downloads == null || !Directory.Exists(Downloads)) return l; var had = new HashSet<string>(Mods.Load(game).Where(m => m.added).Select(m => m.name.Split(new[] { " · " }, StringSplitOptions.None)[0]));
            foreach (var f in new DirectoryInfo(Downloads).GetFiles().Where(f => Archive.IsMatch(f.Name) && !Pack.Looks(f) && f.Length < 2L << 30 && f.LastWriteTimeUtc > DateTime.UtcNow.AddDays(-45)).OrderByDescending(f => f.LastWriteTimeUtc).Take(30))
                try
                {
                    if (had.Contains(Title(f.FullName))) continue; bool some; string key = f.FullName + "|" + f.Length + "|" + f.LastWriteTimeUtc.Ticks; lock (looked) if (looked.TryGetValue(key, out some)) { if (some) l.Add(f.FullName); continue; }
                    lock (looked) looked[key] = false;
                    if (f.Extension.Equals(".zip", StringComparison.OrdinalIgnoreCase)) using (var p = new Parcel(new[] { f.FullName }, game)) some = true;
                    else { string t = Tar("-tf \"" + f.FullName + "\"", 10) ?? ""; some = t.Split('\n').Select(x => x.Trim().Replace('/', '\\')).Any(x => x != "" && Util.Sound(x) && !x.EndsWith("\\") && !Program.IsMatch(x) && (Place(x, game) != null || Path.GetFileName(x) == "mod.lua")); }
                    if (some) l.Add(f.FullName); lock (looked) looked[key] = some;
                }
                catch (Exception) { }
            return l;
        }
    }
}
