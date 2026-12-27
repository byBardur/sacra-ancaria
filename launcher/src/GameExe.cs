// Sacra Ancaria launcher. Copyright (C) 2026 Bardur. GPL-3.0-or-later, see LICENSE.
// Which Sacred.exe is this? Two are known by the date inside them. The engine does not go by dates: it finds its places in the game by the look of the code, so it
// also works with editions nobody told it about (GOG sells a French and a Russian one, the discs had their own). Here the same question is asked of the file, with the
// engine's own list (Manifest.signs, from SacredBild's sacred_sigs.inc): each piece of code is there, once. Of a program that does not pass is kept what it is as well
// as can be told: whoever has it chose the right folder, and has to know what to do about the program in it.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;

namespace SacraAncaria
{
    public class GameExe
    {
        public ExeInfo info;                                                     // null: not one the mod can work with
        public long stamp, size; public int missing = -1, all;                   // missing: pieces of code that are not there, or there twice; -1: not looked for
        public bool closed, pure, asks = true;                                   // closed: the code is packed, only the running program has it; pure: PureHD's; asks: for the two libraries the mod comes in with
        public const string Known = "recognised by its code";

        static readonly Dictionary<string, GameExe> seen = new Dictionary<string, GameExe>(StringComparer.OrdinalIgnoreCase);
        // Reading 12 MB takes a moment, and the window asks often: once for each file as it is.
        public static GameExe Of(Manifest m, string game)
        {
            try
            {
                var f = new FileInfo(Path.Combine(game, "Sacred.exe")); if (!f.Exists) return new GameExe(); string key = f.FullName + "|" + f.Length + "|" + f.LastWriteTimeUtc.Ticks; GameExe g;
                lock (seen) if (seen.TryGetValue(key, out g)) return g;
                g = Look(m, f.FullName, f.Length); if (g.stamp != 0) lock (seen) seen[key] = g; return g;      // 0: it could not be read just now
            }
            catch (IOException) { return new GameExe(); }
            catch (UnauthorizedAccessException) { return new GameExe(); }
            catch (ArgumentException) { return new GameExe(); }
        }
        public static bool Good(Manifest m, string game) { return Of(m, game).info != null; }

        static GameExe Look(Manifest m, string file, long size)
        {
            var g = new GameExe { size = size, stamp = Util.PeStamp(file) }; g.info = m.exes.Find(e => e.stamp == g.stamp); if (g.info != null || g.stamp == 0 || size > 64 << 20) return g;
            byte[] b; using (var s = Util.Open(file, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete)) { b = new byte[size]; if (Util.Fill(s, b, b.Length) != b.Length) return g; }
            g.pure = Has(b, "phd.dll");
            try
            {
                int pe = BitConverter.ToInt32(b, 60), n = BitConverter.ToUInt16(b, pe + 6), first = pe + 24 + BitConverter.ToUInt16(b, pe + 20), entry = BitConverter.ToInt32(b, pe + 40); var parts = new List<int[]>();
                for (int i = 0; i < n; i++) { int h = first + 40 * i; parts.Add(new[] { BitConverter.ToInt32(b, h + 12), BitConverter.ToInt32(b, h + 8), BitConverter.ToInt32(b, h + 20), BitConverter.ToInt32(b, h + 16), BitConverter.ToInt32(b, h + 36) }); }      // where it goes, how long, where it is, how much of it, what for
                var code = parts.First(p => (p[4] & 0x20000000) != 0); g.closed = entry < code[0] || entry >= code[0] + code[1];
                g.asks = new[] { "ddraw.dll", "version.dll" }.All(Asked(b, pe, parts).Contains);
                if (m.signs != null && m.signs.Count > 0) { g.all = m.signs.Count; g.missing = Missing(b, code[2], Math.Min(b.Length, code[2] + Math.Min(code[1], code[3])), m.signs); }
            }
            catch (ArgumentException) { g.closed = true; } catch (IndexOutOfRangeException) { g.closed = true; } catch (InvalidOperationException) { g.closed = true; }      // cut short, or no program at all
            if (g.missing == 0 && g.asks && !g.pure) g.info = new ExeInfo { stamp = g.stamp, name = Known }; return g;
        }

        // The libraries the program asks Windows for.
        static HashSet<string> Asked(byte[] b, int pe, List<int[]> parts)
        {
            Func<int, int> at = v => { var p = parts.First(x => v >= x[0] && v < x[0] + Math.Max(x[1], x[3])); return p[2] + v - p[0]; }; var l = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            for (int d = at(BitConverter.ToInt32(b, pe + 24 + 96 + 8)); BitConverter.ToInt32(b, d + 12) != 0 && l.Count < 200; d += 20) { int s = at(BitConverter.ToInt32(b, d + 12)), e = Array.IndexOf(b, (byte)0, s); l.Add(Encoding.ASCII.GetString(b, s, e - s)); }
            return l;
        }

        // As the engine does it (core/sig.cpp): one walk through the code, the pieces in order of their first byte. A piece found twice is as bad as one that is missing.
        static int Missing(byte[] b, int from, int to, List<string> signs)
        {
            var pieces = signs.Select(s => s.Split(' ').Select(x => x == "??" ? -1 : Convert.ToInt32(x, 16)).ToArray()).ToArray(); var hits = new int[pieces.Length]; var by = new int[256][];
            for (int i = 0; i < 256; i++) { var l = Enumerable.Range(0, pieces.Length).Where(k => pieces[k][0] == i).ToArray(); if (l.Length > 0) by[i] = l; }
            for (int i = from; i < to; i++)
            {
                var l = by[b[i]]; if (l == null) continue;
                foreach (int k in l) { var p = pieces[k]; if (i + p.Length > to) continue; int j = 1; while (j < p.Length && (p[j] < 0 || p[j] == b[i + j])) j++; if (j == p.Length) hits[k]++; }
            }
            return hits.Count(h => h != 1);
        }

        static bool Has(byte[] b, string low)
        {
            for (int i = 0; i + low.Length <= b.Length; i++) { int j = 0; while (j < low.Length && (b[i + j] | 0x20) == (low[j] | 0x20)) j++; if (j == low.Length) return true; }
            return false;
        }

        // The game's own program, beside the wrong one under another name: whoever put PureHD in its place often kept it like that. Only the ones of Steam and GOG, whole;
        // Testapp.exe is Steam's, and is always there; Engine.Copy is ours.
        public static string Twin(Manifest m, string game)
        {
            try
            {
                foreach (var f in new DirectoryInfo(game).GetFiles())
                    if (m.originals != null && m.originals.Contains(f.Length) && !new[] { "Sacred.exe", "Testapp.exe", Engine.Copy }.Contains(f.Name, StringComparer.OrdinalIgnoreCase) && m.exes.Exists(e => e.stamp == Util.PeStamp(f.FullName)) && !Has(Util.Read(f.FullName), "phd.dll")) return f.Name;
            }
            catch (IOException) { } catch (UnauthorizedAccessException) { } catch (ArgumentException) { }
            return null;
        }
        // It is as the shop sells it: nobody has put another in its place.
        public bool Whole(Manifest m) { return m.originals != null && m.originals.Contains(size); }

        // For the log and for who asks for help.
        public string Say()
        {
            if (size == 0) return "Sacred.exe: not there, or it cannot be read";
            return "Sacred.exe: 0x" + stamp.ToString("X8") + " (" + new DateTime(1970, 1, 1).AddSeconds(stamp).ToString("yyyy-MM-dd") + "), " + size + " bytes, " + (info != null ? info.name : "not one the mod can work with") + (missing < 0 ? "" : ", pieces of code missing: " + missing + " of " + all) + (closed ? ", its code is packed" : "") + (pure ? ", PureHD's" : "") + (asks ? "" : ", it does not ask for ddraw.dll and version.dll");
        }
        // What other programs and libraries are in the folder: a mod, a wrapper of the graphics (dgVoodoo, ReShade) is recognised by them. Names and sizes, nothing else.
        public static string Beside(string game)
        {
            try { return string.Join(", ", new DirectoryInfo(game).GetFiles().Where(f => new[] { ".exe", ".dll", ".asi" }.Contains(f.Extension.ToLowerInvariant())).OrderBy(f => f.Name, StringComparer.OrdinalIgnoreCase).Take(80).Select(f => f.Name + " " + f.Length)); }
            catch (Exception e) { return e.Message; }
        }
    }
}
