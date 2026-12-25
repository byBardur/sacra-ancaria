// Sacra Ancaria launcher. Copyright (C) 2026 Bardur. GPL-3.0-or-later, see LICENSE.
// The two ways to play, the saved games of each, starting the game, and the file to send when something does not work.
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.Diagnostics.Eventing.Reader;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace SacraAncaria
{
    public static class Modes
    {
        const string File_ = "remaster\\sacred_motore.ini"; public const string New = "nuova_ancaria", Old = "vanilla";

        // Nuova Ancaria can be played: its files are there and the loader in the game knows about it.
        public static bool HasNew(string game)
        {
            try { return File.Exists(Path.Combine(game, Nuova.Folder, "Pak\\models.pak")) && Ini.Latin.GetString(Util.Read(Path.Combine(game, "version.dll"))).Contains("modalita"); }
            catch (Exception) { return false; }
        }
        public static string Get(string game)
        {
            try { return Ini.Get(Ini.Latin.GetString(Util.Read(Path.Combine(game, File_))), "motore", "modalita") == New && HasNew(game) ? New : Old; } catch (Exception) { return Old; }
        }
        public static void Set(string game, string mode)
        {
            string f = Path.Combine(game, File_); if (!File.Exists(f)) return;
            string t = Ini.Latin.GetString(Util.Read(f)); if (Ini.Get(t, "motore", "modalita") == mode || mode == Old && Ini.Get(t, "motore", "modalita") == null) return;
            Util.WriteAll(f, Ini.Latin.GetBytes(Ini.Set(t, "motore", "modalita", mode)));
        }
        public static string Name(string mode) { return mode == New ? "Nuova Ancaria" : "Vanilla"; }
        static string Games(string game, string mode) { return Path.Combine(game, mode == New ? Nuova.Folder + "\\save" : "save"); }

        // Where the saved games of a mode are. An old game in «Program Files», where it may not write, writes without knowing it in a folder that Windows
        // keeps for each user: what is there comes first, for the game too. The last one is the folder of the game itself.
        public static string Virtual = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "VirtualStore");
        public static List<string> Places(string game, string mode)
        {
            string d = Games(game, mode), root = Path.GetPathRoot(Environment.SystemDirectory); var l = new List<string>();
            if (d.StartsWith(root, StringComparison.OrdinalIgnoreCase)) l.Add(Path.Combine(Virtual, d.Substring(root.Length)));
            l.Add(d); return l;
        }
        static readonly Regex Game = new Regex(@"^GAME\d{2,5}\.PAK$", RegexOptions.IgnoreCase), Hero = new Regex(@"^HERO\d\d\.PAX$", RegexOptions.IgnoreCase);
        public static List<FileInfo> Files(string game, string mode, bool heroes)                      // the newest first; the heroes are the ones for playing online
        {
            var l = new Dictionary<string, FileInfo>(StringComparer.OrdinalIgnoreCase);
            foreach (var d in Places(game, mode).Where(Directory.Exists)) foreach (var f in new DirectoryInfo(d).GetFiles()) if ((Game.IsMatch(f.Name) || heroes && Hero.IsMatch(f.Name)) && !l.ContainsKey(f.Name)) l[f.Name] = f;
            return l.Values.OrderByDescending(f => f.LastWriteTimeUtc).ToList();
        }
    }

    public class Save
    {
        public string Path, Name, Hero = ""; public int Level; public DateTime When; public BitmapSource Picture;
        public string Own, Mode, Sha;                                          // the name in the game, the way to play, the print (of a copy only its beginning)
        public bool IsHero { get { return Own.StartsWith("HERO"); } }          // a hero for playing online, not a game

        // GAMEnn.PAK: 256 bytes (the date is numbers 23 to 28), the list of the parts, the parts. 0x93 = picture, 0xC3 = who and which level.
        public static Save Read(string path)
        {
            var s = new Save { Path = path, Name = System.IO.Path.GetFileNameWithoutExtension(path) };
            using (var f = Util.Open(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete)) using (var r = new BinaryReader(f))
            {
                s.When = File.GetLastWriteTime(path);
                var h = r.ReadBytes(256); if (h.Length < 256) return null;
                Func<int, int> n = i => BitConverter.ToInt32(h, 4 * i);
                try { s.When = new DateTime(n(23), n(24), n(25), n(27), n(28), 0); } catch (ArgumentException) { }
                int parts = n(1); if (parts <= 0 || parts > 4096) return null;
                var list = r.ReadBytes(12 * parts); if (list.Length < 12 * parts) return null;
                for (int i = 0; i < parts; i++)
                {
                    int id = BitConverter.ToInt32(list, 12 * i); long at = BitConverter.ToUInt32(list, 12 * i + 4); int size = BitConverter.ToInt32(list, 12 * i + 8);
                    if (id != 0x93 && id != 0xC3 || size <= 0 || at + 8 > f.Length) continue;
                    var b = Part(f, r, at, size); if (b == null) continue;
                    if (id == 0x93 && b.Length >= 24576) s.Picture = Small(b);
                    if (id == 0xC3 && b.Length >= 72) { s.Level = BitConverter.ToInt32(b, 0); s.Hero = Encoding.Unicode.GetString(b, 8, 64).Split('\0')[0].Trim(); }
                }
            }
            return s;
        }
        static byte[] Part(FileStream f, BinaryReader r, long at, int size)
        {
            f.Position = at; uint mark = r.ReadUInt32(); int packed = r.ReadInt32();
            if (mark != 0xBAADC0DE) { f.Position = at; var b = r.ReadBytes(size); return b.Length == size ? b : null; }
            if (packed < 6 || packed > 64 << 20) return null;
            f.Position = at + 32 + 2; var o = new MemoryStream();                                    // after the two bytes of zlib comes plain deflate
            using (var z = new DeflateStream(new MemoryStream(r.ReadBytes(packed - 2)), CompressionMode.Decompress)) z.CopyTo(o);
            return o.ToArray();
        }
        static BitmapSource Small(byte[] b)                                                            // 128 x 96, four bits a colour
        {
            var p = new byte[128 * 96 * 4];
            for (int i = 0; i < 128 * 96; i++) { int v = b[2 * i] | b[2 * i + 1] << 8; p[4 * i] = (byte)((v & 15) * 17); p[4 * i + 1] = (byte)((v >> 4 & 15) * 17); p[4 * i + 2] = (byte)((v >> 8 & 15) * 17); p[4 * i + 3] = 255; }
            var s = BitmapSource.Create(128, 96, 96, 96, PixelFormats.Bgr32, null, p, 512); s.Freeze(); return s;
        }

        // A copy in Nuova Ancaria, with the beasts on sale. `plain`: that game is not one the beasts can be put in, and the copy is the same as the original.
        public static string Copy(string from, List<string> places, Recipe r, Action<string> log, out bool plain)
        {
            var data = Util.Read(from); plain = r == null;
            if (r != null) try { data = Stables.Game(data, r, log); } catch (NotThese e) { plain = true; log("copied as it is: " + e.Message); }
            return Put(data, new[] { System.IO.Path.GetFileName(from).ToUpperInvariant() }.Concat(Enumerable.Range(1, 99).Select(i => "GAME" + i.ToString("00") + ".PAK")), places);
        }

        // Into the first of these names that is free in every place, never over anything.
        public static string Put(byte[] data, IEnumerable<string> names, List<string> places)
        {
            string dir = places.Last(); Directory.CreateDirectory(dir); if (places.Count > 1 && !Util.Writable(dir)) Directory.CreateDirectory(dir = places[0]);
            foreach (var n in names)
            {
                string to = System.IO.Path.Combine(dir, n), tmp = to + ".sa-tmp"; if (places.Any(p => File.Exists(System.IO.Path.Combine(p, n)))) continue;
                using (var f = Util.Open(tmp, FileMode.Create, FileAccess.Write, FileShare.Read)) { f.Write(data, 0, data.Length); f.Flush(true); }
                if (Util.ShaFile(tmp) != Util.Sha(data)) throw new IOException("the copy of " + n + " is not the same");
                Util.Move(tmp, to); return n;                                                         // Move, not Replace: if the name was taken meanwhile it stops
            }
            throw new SetupError("k_full");
        }
    }

    public static class Play
    {
        public static Action<ProcessStartInfo> Open = i => { using (Process.Start(i)) { } };
        public static bool Steam(string game)
        {
            try { var d = new DirectoryInfo(game); return d.Parent != null && d.Parent.Parent != null && d.Parent.Name.Equals("common", StringComparison.OrdinalIgnoreCase) && d.Parent.Parent.GetFiles("appmanifest_12320.acf").Length > 0; }
            catch (Exception) { return false; }
        }
        // With Steam the game has to be started by Steam; the other editions start from their own folder.
        public static void Start(string game)
        {
            if (Steam(game)) try { Open(new ProcessStartInfo("steam://rungameid/12320") { UseShellExecute = true }); return; } catch (Win32Exception) { }
            Open(new ProcessStartInfo(Path.Combine(game, "Sacred.exe")) { UseShellExecute = true, WorkingDirectory = game });
        }
        public static Action<string> Page = u => Open(new ProcessStartInfo(u) { UseShellExecute = true });
        public static void Web(string url) { Uri u; if (Uri.TryCreate(url, UriKind.Absolute, out u) && u.Scheme == "https") Page(u.AbsoluteUri); }
    }

    // For who asks for help: what the programs wrote about themselves. By name, one by one: never Settings.cfg (it holds the keys of the game),
    // never a picture of the memory. The name of the person and of the computer are taken out.
    public static class Report
    {
        static readonly string[] Files = { "SacredBild.log", "SacredBild.prev.log", "SacredBild.prev2.log", "SacredBild.ini", "remaster\\sacred_motore.log", "remaster\\sacred_motore.ini", "remaster\\lingue.json", Engine.KEEP + "\\state.json" };
        public static string Clean(string t)
        {
            foreach (var x in new[] { Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), Environment.UserName, Environment.MachineName })
                if (!string.IsNullOrEmpty(x) && x.Length > 2) { t = Regex.Replace(t, Regex.Escape(x), "(...)", RegexOptions.IgnoreCase); t = Regex.Replace(t, Regex.Escape(x.Replace("\\", "\\\\")), "(...)", RegexOptions.IgnoreCase); }
            return t;
        }
        public static string Make(string game, string log, string dir, string facts)
        {
            string name = "Sacra Ancaria - " + DateTime.Now.ToString("yyyy-MM-dd HH.mm") + ".zip", to = Path.Combine(dir, name), tmp = to + ".sa-tmp";
            using (var f = Util.Open(tmp, FileMode.Create, FileAccess.ReadWrite, FileShare.Read)) using (var z = new ZipArchive(f, ZipArchiveMode.Create))
            {
                Action<string, string> add = (n, t) => { using (var w = new StreamWriter(z.CreateEntry(n, CompressionLevel.Optimal).Open(), new UTF8Encoding(false))) w.Write(Clean(t)); };
                add("facts.txt", facts);
                string card; try { card = Card(); } catch (Exception e) { card = "not readable: " + e.Message; }
                string power; try { power = Power(); } catch (Exception e) { power = "not readable: " + e.Message; }
                add("windows.txt", card.TrimEnd() + "\r\n\r\n" + power);
                if (File.Exists(log)) add("launcher.log", Tail(log));
                if (game != null) foreach (var n in Files) if (File.Exists(Path.Combine(game, n))) add(Path.GetFileName(n), Tail(Path.Combine(game, n)));
            }
            if (File.Exists(to)) Util.Delete(to); Util.Move(tmp, to); return name;
        }
        // What Windows noted about the graphics card in the last two weeks, newest first: when a card stops, the reason is often only there. (4123: that HDR could be on.)
        static string Card()
        {
            return Noted("Provider[@Name='nvlddmkm' or @Name='Display' or @Name='amdkmdag' or @Name='amduw23g' or @Name='igfxn' or @Name='igfxnd'] and Level > 0 and Level < 4 and EventID != 4123", 60, "nothing about the graphics card in the last two weeks");
        }
        // ... and about power: 41 the computer went off without shutting down (its first number: 0 the current was gone or the button held, else the stop code), 86 and 88 too hot, 105 mains or battery (True/False, what is left, what fits in), 524 battery empty; and what the hardware reports of itself.
        static string Power()
        {
            return Noted("((Provider[@Name='Microsoft-Windows-Kernel-Power'] and (EventID=41 or EventID=86 or EventID=88 or EventID=105 or EventID=524)) or (Provider[@Name='Microsoft-Windows-WHEA-Logger'] and Level > 0 and Level < 4))", 60, "nothing about power and hardware in the last two weeks");
        }
        static string Noted(string which, int most, string nothing)
        {
            string q = "*[System[" + which + " and TimeCreated[timediff(@SystemTime) < 1209600000]]]";
            var o = new StringBuilder(); int n = 0;
            using (var r = new EventLogReader(new EventLogQuery("System", PathType.LogName, q) { ReverseDirection = true }))
                for (EventRecord e; n < most && (e = r.ReadEvent()) != null; n++) using (e)
                {
                    string what = string.Join(" ", e.Properties.Where(p => !(p.Value is byte[])).Select(p => Convert.ToString(p.Value, CultureInfo.InvariantCulture))).Trim();
                    o.Append(e.TimeCreated.HasValue ? e.TimeCreated.Value.ToString("yyyy-MM-dd HH:mm:ss", CultureInfo.InvariantCulture) : "?").Append(' ').Append(e.ProviderName).Append(' ').Append(e.Id).Append(": ").AppendLine(what.Length > 300 ? what.Substring(0, 300) : what);
                }
            return n == 0 ? nothing : o.ToString();
        }
        static string Tail(string path)                                                                // the last 4 MB are plenty
        {
            using (var f = Util.Open(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete))
            { f.Position = Math.Max(0, f.Length - (4 << 20)); var b = new byte[(int)(f.Length - f.Position)]; int n = Util.Fill(f, b, b.Length); return new UTF8Encoding(false).GetString(b, 0, n); }
        }
    }
}
