// Sacra Ancaria launcher. Copyright (C) 2026 Bardur. GPL-3.0-or-later, see LICENSE.
// Copies of the saved games, made without asking when the program opens, before an installation and at Play: every version once, in the
// «Saved Games» folder of Windows, where they stay also when the mod goes. One is put back in a free place: nothing is ever written over.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;

namespace SacraAncaria
{
    public static class Copies
    {
        [DllImport("shell32.dll")] static extern int SHGetKnownFolderPath([MarshalAs(UnmanagedType.LPStruct)] Guid id, uint flags, IntPtr token, out IntPtr path);
        static string SavedGames()
        {
            IntPtr p; if (SHGetKnownFolderPath(new Guid("4C5C32FF-BB9D-43b0-B5B4-2D72E54EAAA4"), 0, IntPtr.Zero, out p) != 0) return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), "Saved Games");
            try { return Marshal.PtrToStringUni(p); } finally { Marshal.FreeCoTaskMem(p); }
        }
        public static string Dir = Path.Combine(SavedGames(), "Sacra Ancaria");
        public static long Most = 1L << 30, Spare = 500L << 20;                // of all the copies together; what has to stay free on the disk

        // The two heroes that come with the game, the same for everybody: not the player's.
        static readonly HashSet<string> Given = new HashSet<string> { "d66a82a06c1d935a5c83e0ff48b0e96cf6b7ddfae17adeb4b5b3cbbd408db392", "63a064c23a61c93579c946af7840a449e4126c9ef5d2469840e056258aaacd57" };
        // Where the game has them, for whoever starts Underworld at once: these two prints or, in another edition, the level they have.
        public static List<FileInfo> Ready(string game, Action<string> log)
        {
            var l = new List<FileInfo>();
            foreach (var n in new[] { "hero06.pax", "hero07.pax" })
                try { var f = new FileInfo(Path.Combine(game, "save", n)); if (!f.Exists || f.Length < 256 || f.Length > 64 << 20) continue; if (!Given.Contains(Print(f))) { var s = Save.Read(f.FullName); if (s == null || s.Level != 29) continue; } l.Add(f); }
                catch (Exception e) { log("hero " + n + ": " + e.Message); }
            return l;
        }
        // «2026-12-23 21.38 Gwen 31 (GAME01 3fa9c2d1b0).PAK»: when, who and which level, the name it had, the first ten figures of its print.
        static readonly Regex Shape = new Regex(@"^(\d{4}-\d\d-\d\d) \d\d\.\d\d(?: (.+?))?(?: \d+)? \(((?:GAME|HERO)\d{2,5}) ([0-9a-f]{10})\)$", RegexOptions.IgnoreCase);

        class Kept { public string File, Name, Day, Game, Own, Sha; public long Size; }
        static List<Kept> In(string mode)                                      // the newest first
        {
            var l = new List<Kept>(); var d = new DirectoryInfo(Path.Combine(Dir, Modes.Name(mode))); if (!d.Exists) return l;
            foreach (var f in d.GetFiles())
            {
                var m = Shape.Match(Path.GetFileNameWithoutExtension(f.Name));
                if (m.Success) l.Add(new Kept { File = f.FullName, Name = f.Name, Day = m.Groups[1].Value, Own = m.Groups[3].Value.ToUpperInvariant(), Game = (mode + "|" + m.Groups[3].Value + "|" + m.Groups[2].Value).ToLowerInvariant(), Sha = m.Groups[4].Value.ToLowerInvariant(), Size = f.Length });
            }
            return l.OrderByDescending(k => k.Name, StringComparer.Ordinal).ToList();
        }

        // The print of a file, worked out again only if the file changed.
        static readonly Dictionary<string, string> prints = new Dictionary<string, string>();
        static string Print(FileInfo f)
        {
            string k = f.FullName + "|" + f.Length + "|" + f.LastWriteTimeUtc.Ticks, s; lock (prints) if (prints.TryGetValue(k, out s)) return s;
            s = Util.ShaFile(f.FullName); lock (prints) prints[k] = s; return s;
        }

        // Up to 0.9.4.1 what is now Sacra Ancaria had another name, and so had the folder of its copies.
        static void Renamed(Action<string> log)
        {
            string was = Path.Combine(Dir, "Nuova Ancaria"), now = Path.Combine(Dir, Modes.Name(Modes.New)); if (!Directory.Exists(was) || Util.IsLink(was)) return;
            if (!Directory.Exists(now)) Util.Patient(() => Directory.Move(was, now));
            else { foreach (var f in Directory.GetFiles(was)) if (!File.Exists(Path.Combine(now, Path.GetFileName(f)))) Util.Move(f, Path.Combine(now, Path.GetFileName(f))); if (!Directory.EnumerateFileSystemEntries(was).Any()) Util.DeleteDir(was, false); }
            log("the copies of Nuova Ancaria are in the folder of Sacra Ancaria");
        }

        static readonly object one = new object();
        public static int Make(string game, Action<string> log)
        {
            int made = 0; try { lock (one) Renamed(log); } catch (Exception e) { log("copies: " + e.Message); }
            lock (one) foreach (var mode in Modes.Every)
                try
                {
                    var kept = In(mode); kept.AddRange(In(Modes.Twin(mode))); bool any = false;          // the modes with the mods of others begin with the games of their twin: one copy is enough
                    foreach (var f in Modes.Files(game, mode, true))
                        try { if (One(f, mode, kept, log)) { made++; any = true; } } catch (Exception e) { log("no copy of " + f.Name + ": " + e.Message); }
                    if (any) Thin(mode, log);
                }
                catch (Exception e) { log("copies: " + e.Message); }
            if (made > 0) log("copies made: " + made); return made;
        }

        static bool One(FileInfo f, string mode, List<Kept> kept, Action<string> log)
        {
            if (f.Length < 256 || f.Length > 64 << 20) return false;
            string sha = Print(f), ten = sha.Substring(0, 10); if (Given.Contains(sha) || kept.Any(k => k.Sha == ten)) return false;
            if (!Room(f.Length, log)) return false;
            var data = Util.Read(f.FullName); if (Util.Sha(data) != sha) return false;                  // changed meanwhile: next time
            Save s = null; try { s = Save.Read(f.FullName); } catch (Exception) { }
            string who = s == null ? "" : " " + string.Join("_", (s.Hero + (s.Level > 0 ? " " + s.Level : "")).Split(Path.GetInvalidFileNameChars())).Trim();
            string name = (s == null ? f.LastWriteTime : s.When).ToString("yyyy-MM-dd HH.mm", System.Globalization.CultureInfo.InvariantCulture) + (who == " " ? "" : who) + " (" + Path.GetFileNameWithoutExtension(f.Name).ToUpperInvariant() + " " + ten + ")" + f.Extension.ToUpperInvariant();
            string dir = Path.Combine(Dir, Modes.Name(mode)), tmp = Path.Combine(dir, name + ".sa-tmp"); if (!Directory.Exists(dir)) { Directory.CreateDirectory(dir); ReadMe(); }
            using (var o = Util.Open(tmp, FileMode.Create, FileAccess.Write, FileShare.Read)) { o.Write(data, 0, data.Length); o.Flush(true); }
            if (Util.ShaFile(tmp) != sha) { Util.Delete(tmp); throw new IOException("the copy is not the same"); }
            Util.Patient(() => File.SetLastWriteTimeUtc(tmp, f.LastWriteTimeUtc)); Util.Replace(tmp, Path.Combine(dir, name)); return true;
        }

        // Of each game, that is the same place and the same hero: the last ten, then the last one of a day for twenty days, then the last one of each month.
        static void Thin(string mode, Action<string> log)
        {
            foreach (var g in In(mode).GroupBy(k => k.Game))
            {
                var days = new HashSet<string>(); var months = new HashSet<string>(); int n = 0;
                foreach (var k in g)
                {
                    string month = k.Day.Substring(0, 7);
                    if (n < 10 || days.Count < 20 && !days.Contains(k.Day) || !months.Contains(month)) { n++; days.Add(k.Day); months.Add(month); }
                    else { Util.Delete(k.File); log("an old copy goes: " + k.Name); }
                }
            }
        }

        // When all the copies together become too many the oldest go, but the last one of every game stays.
        static bool Room(long size, Action<string> log)
        {
            if (Engine.FreeOf(Dir) < size + Spare) { log("no copy: the disk is almost full"); return false; }
            var all = Modes.Every.SelectMany(In).ToList(); long sum = all.Sum(k => k.Size); if (sum + size <= Most) return true;
            var last = new HashSet<string>(all.GroupBy(k => k.Game).Select(g => g.First().File));
            foreach (var k in all.Where(k => !last.Contains(k.File)).OrderBy(k => k.Name, StringComparer.Ordinal))
            {
                Util.Delete(k.File); sum -= k.Size; log("an old copy goes, for the space: " + k.Name); if (sum + size <= Most) return true;
            }
            log("no copy: there are too many"); return false;
        }

        static void ReadMe()
        {
            string f = Path.Combine(Dir, "READ ME.txt"); if (File.Exists(f)) return;
            int was = Texts.Lang; var t = new StringBuilder(); try { for (int i = 0; i < Texts.Codes.Length; i++) { Texts.Lang = i; t.Append(Texts.T("k_readme", Texts.T("saves"), Texts.T("k_t"))).Append("\r\n\r\n"); } } finally { Texts.Lang = was; }
            Util.WriteAll(f, new UTF8Encoding(true).GetBytes(t.ToString()));
        }

        // ------------------------------------------------------------------ to look at them, to put one back

        static IEnumerable<string> Ways(string game) { return Modes.Every.Where(m => Modes.Has(game, m)); }
        public static int Count(string game) { return Ways(game).Sum(m => In(m).Count); }

        static Save Read(string file, string own, string mode, string sha, Action<string> log)
        {
            try { var s = Save.Read(file); if (s != null) { s.Own = own; s.Mode = mode; s.Sha = sha; } return s; } catch (Exception e) { log("save " + Path.GetFileName(file) + ": " + e.Message); return null; }
        }
        static List<Save> Sorted(IEnumerable<Save> l) { return l.Where(s => s != null).OrderByDescending(s => s.When).ToList(); }

        // The saved games of now, and the copies.
        public static List<Save> Now(string game, bool heroes, Action<string> log)
        {
            return Sorted(Ways(game).SelectMany(m => Modes.Files(game, m, heroes).Select(f => { string p; try { p = Print(f); } catch (IOException e) { log(e.Message); return null; } return Read(f.FullName, Path.GetFileNameWithoutExtension(f.Name).ToUpperInvariant(), m, p, log); })));
        }
        public static List<Save> All(string game, Action<string> log) { return Sorted(Ways(game).SelectMany(m => In(m).Select(k => Read(k.File, k.Own, m, k.Sha, log)))); }

        public static string Back(Save s, string game, Action<string> log)
        {
            var data = Util.Read(s.Path); if (!Util.Sha(data).StartsWith(s.Sha)) throw new SetupError("k_bad");
            var free = s.IsHero ? Enumerable.Range(0, 8).Select(i => "HERO" + i.ToString("00") + ".PAX") : Enumerable.Range(1, 99).Select(i => "GAME" + i.ToString("00") + ".PAK");
            string n = Save.Put(data, new[] { s.Own + (s.IsHero ? ".PAX" : ".PAK") }.Concat(free), Modes.Places(game, s.Mode)); log("put back " + Path.GetFileName(s.Path) + " as " + n + ", " + s.Mode); return n;
        }
    }
}
