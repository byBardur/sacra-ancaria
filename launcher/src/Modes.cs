// Sacra Ancaria launcher. Copyright (C) 2026 Bardur. GPL-3.0-or-later, see LICENSE.
// The four ways to play, the saved games of each, starting the game and waiting for its end, and the file to send when something does not work.
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.Diagnostics.Eventing.Reader;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using Microsoft.Win32.SafeHandles;

namespace SacraAncaria
{
    // The game of 2004 or with what Sacra Ancaria adds, without the mods of others or with them. The names are those version.dll knows, and those of the folders in remaster\
    // where each keeps its saved games and the lists the game makes of its packs; Vanilla has them where the game always had them.
    public static class Modes
    {
        const string File_ = "remaster\\sacred_motore.ini"; public const string Old = "vanilla", Own = "vanilla_mod", New = "nuova_ancaria", NewOwn = "nuova_ancaria_mod";
        public static readonly string[] Every = { Old, Own, New, NewOwn };
        public static string Name(string mode) { return mode == NewOwn ? "Sacra Ancaria MOD" : mode == New ? "Sacra Ancaria" : mode == Own ? "Vanilla Modded" : "Vanilla"; }
        public static bool Added(string mode) { return mode == New || mode == NewOwn; }             // what Sacra Ancaria adds is in it
        public static string Twin(string mode) { return mode == Old ? Own : mode == Own ? Old : mode == New ? NewOwn : New; }      // the same, with the mods of others or without
        public static string Folder(string mode) { return "remaster\\" + mode; }

        // What the version.dll in the game knows: up to 0.9.4.1 there were two ways, and the mods of others were in both.
        static Tuple<string, string> loader = Tuple.Create("", "");
        static string Loader(string game)
        {
            try
            {
                var f = new FileInfo(Path.Combine(game, "version.dll")); if (!f.Exists) return ""; string k = f.FullName + "|" + f.Length + "|" + f.LastWriteTimeUtc.Ticks; var l = loader;
                if (l.Item1 != k) loader = l = Tuple.Create(k, Ini.Latin.GetString(Util.Read(f.FullName))); return l.Item2;
            }
            catch (Exception) { return ""; }
        }
        public static bool Four(string game) { return Loader(game).Contains("vanilla_mod"); }
        public static bool HasNew(string game) { return File.Exists(Path.Combine(game, Nuova.Folder, "Pak\\models.pak")) && Loader(game).Contains("modalita"); }       // its files are there
        public static bool Has(string game, string mode) { return mode == Old || mode == Own && Four(game) || Added(mode) && HasNew(game) && (mode == New || Four(game)); }
        public static bool WithMods(string game, string mode) { return mode == Own || mode == NewOwn || !Four(game); }       // the mods of others are in the game

        static string Said(string game, string key) { try { return Ini.Get(Ini.Latin.GetString(Util.Read(Path.Combine(game, File_))), "motore", key); } catch (Exception) { return null; } }
        public static string Get(string game) { string m = Said(game, "modalita"); return m != null && Every.Contains(m) && Has(game, m) ? m : Old; }
        public static void Set(string game, string mode, Action<string> log)
        {
            string f = Path.Combine(game, File_); if (!File.Exists(f) || !Has(game, mode)) return; Ready(game, mode, log);
            string t = Ini.Latin.GetString(Util.Read(f)), was = Ini.Get(t, "motore", "modalita"); if (was == mode || mode == Old && was == null) return;
            Util.WriteAll(f, Ini.Latin.GetBytes(Ini.Set(t, "motore", "modalita", mode)));
        }

        // The folder of a mode with the mods of others, made when that mode is chosen for the first time: the saved games of its twin are in it already, as copies, and so are the lists of
        // the packs, that the game would take a while to make again. It gets its name when it is whole: with half of it version.dll would start, and some of the games would seem lost.
        public static bool IsReady(string game, string mode) { return mode != Own && mode != NewOwn || Directory.Exists(Path.Combine(game, Folder(mode))); }
        static void Ready(string game, string mode, Action<string> log)
        {
            if (IsReady(game, mode) || !Has(game, mode)) return; string dir = Path.Combine(game, Folder(mode)), tmp = dir + ".sa-tmp", twin = Twin(mode); if (Util.IsLink(tmp)) throw new SetupError("link", tmp);
            var games = Files(game, twin, true); long need = games.Sum(f => f.Length) + (100L << 20), free = Engine.FreeOf(game); if (free < need) throw new SetupError("no_space", Engine.Size(need), Engine.Size(free));
            Util.DeleteDir(tmp, true); Directory.CreateDirectory(Path.Combine(tmp, "save")); Directory.CreateDirectory(Path.Combine(tmp, "Pak"));
            foreach (var f in games) { string to = Path.Combine(tmp, "save", f.Name); Util.Copy(f.FullName, to); if (Util.ShaFile(to) != Util.ShaFile(f.FullName)) throw new IOException("the copy of " + f.Name + " is not the same"); }
            string chest = Places(game, twin).Select(d => Path.Combine(d, "SharedChest.dat")).FirstOrDefault(File.Exists); if (chest != null) Util.Copy(chest, Path.Combine(tmp, "save", "SharedChest.dat"));      // what the heroes of all those games have in common
            foreach (var n in new[] { "Texture.TMP", "Texture.lst", "Models.tmp" }) { string from = Path.Combine(game, twin == New ? Nuova.Folder : "remaster", "Pak", n); if (File.Exists(from)) Util.Copy(from, Path.Combine(tmp, "Pak", n)); }
            Util.Patient(() => Directory.Move(tmp, dir)); log("the folder of " + mode + " is made, with " + games.Count + " saved games of " + twin);
        }

        // Once, when four ways to play arrive where there were two or none: who has mods of others goes where they are in; without them, who comes for the first time starts with Sacra Ancaria.
        public static void Settle(string game, Func<bool> others, bool first, Action<string> log)
        {
            string f = Path.Combine(game, File_); if (!File.Exists(f) || !Four(game)) return; string mode = Get(game);
            if (Said(game, "modi") != "4")
            {
                bool some = others(); if (first && Said(game, "modalita") == null) mode = some ? Own : HasNew(game) ? New : Old; else if (some && !WithMods(game, mode)) mode = Twin(mode);
                try { Set(game, mode, log); } catch (SetupError e) { log("the folder of " + mode + " is not made, " + e.Key + ": next time"); return; }
                Util.WriteAll(f, Ini.Latin.GetBytes(Ini.Set(Ini.Latin.GetString(Util.Read(f)), "motore", "modi", "4"))); log("four ways to play: " + mode + (some ? ", because there are other mods" : ""));
            }
            else try { Ready(game, mode, log); } catch (SetupError e) { log("the folder of " + mode + " is not made, " + e.Key); }
        }

        // From which other modes a saved game can be brought here: never where there is less than it had, so not into Vanilla, and not from those with the beasts to those without.
        public static bool Brings(string from, string to) { return to == Own ? from == Old : to == New ? from == Old || from == Own : to == NewOwn && from != NewOwn; }

        static string Games(string game, string mode) { return Path.Combine(game, mode == Old ? "save" : Folder(mode) + "\\save"); }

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

        // A copy in another mode; with a recipe, with the beasts on sale. `plain`: that game is not one the beasts can be put in, and the copy is the same as the original.
        public static string Copy(string from, List<string> places, Recipe r, Action<string> log, out bool plain)
        {
            var data = Util.Read(from); plain = false;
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
        public static bool Gog(string game) { try { return Directory.GetFiles(game, "goggame-*").Length > 0; } catch (Exception) { return false; } }
        // With Steam the game has to be started by Steam; the other editions start from their own folder.
        public static void Start(string game)
        {
            if (Steam(game)) try { Open(new ProcessStartInfo("steam://rungameid/12320") { UseShellExecute = true }); return; } catch (Win32Exception) { }
            Open(new ProcessStartInfo(Path.Combine(game, "Sacred.exe")) { UseShellExecute = true, WorkingDirectory = game });
        }

        // Until the program with this number is over Windows lets us sleep: nobody looks again and again while somebody plays. Then: when it had begun (UTC), null if
        // Windows does not say. One that belongs to the administrator may not let us wait for it: then this comes back after five seconds, and who asked looks again.
        // `left`: what it left behind as it went, 0 if all was well.
        public static async Task<DateTime?> Over(int id, Action<uint> left = null)
        {
            if (id == 0) return null; var h = new SafeWaitHandle(OpenProcess(0x101000, false, id), true); if (h.IsInvalid) { await Task.Delay(5000); return null; }      // only to wait for it and to ask when it began
            long began, a, b, c; bool known = GetProcessTimes(h, out began, out a, out b, out c); var over = new TaskCompletionSource<bool>();
            using (var w = new ManualResetEvent(false) { SafeWaitHandle = h }) { var asked = ThreadPool.RegisterWaitForSingleObject(w, (o, late) => over.TrySetResult(true), null, Timeout.Infinite, true); await over.Task; asked.Unregister(null); uint x; if (left != null && GetExitCodeProcess(h, out x)) left(x); }
            return known ? DateTime.FromFileTimeUtc(began) : (DateTime?)null;
        }
        // Windows ends a program that falls with the reason: 0xC0000005 and its kind, 0xC0000135 when a library is missing, 0xE06D7363 a mistake nobody caught, 0x80000003 a stop put there.
        public static bool Fell(uint code) { return code >> 28 == 0xC || code == 0xE06D7363 || code == 0x80000003; }
        // It wrote in one of its two diaries after that moment: it was there, even if it was over before anybody looked.
        public static bool Came(string game, DateTime since) { return new[] { @"remaster\sacred_motore.log", "SacredBild.log" }.Any(f => File.GetLastWriteTimeUtc(Path.Combine(game, f)) > since); }
        public static bool Alive(int id) { try { using (Process.GetProcessById(id)) return true; } catch (Exception) { return false; } }
        // The window of this program comes to the front, if it has one already. Windows lets only the program that is in front do that.
        public static bool Forward(int id)
        {
            try { using (var p = Process.GetProcessById(id)) { IntPtr w = p.MainWindowHandle; return w != IntPtr.Zero && SetForegroundWindow(w); } } catch (Exception) { return false; }
        }
        [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr w);
        [DllImport("kernel32.dll", SetLastError = true)] static extern IntPtr OpenProcess(int access, bool inherit, int id);
        [DllImport("kernel32.dll")] static extern bool GetExitCodeProcess(SafeWaitHandle h, out uint code);
        [DllImport("kernel32.dll")] static extern bool GetProcessTimes(SafeWaitHandle h, out long began, out long ended, out long inside, out long own);
        public static Action<string> Page = u => Open(new ProcessStartInfo(u) { UseShellExecute = true });
        public static void Web(string url) { Uri u; if (Uri.TryCreate(url, UriKind.Absolute, out u) && u.Scheme == "https") Page(u.AbsoluteUri); }
    }

    // For who asks for help: what the programs wrote about themselves. By name, one by one: never Settings.cfg (it holds the keys of the game),
    // never a picture of the memory. The name of the person and of the computer are taken out.
    public static class Report
    {
        static readonly string[] Files = { "SacredBild.log", "SacredBild.prev.log", "SacredBild.prev2.log", "SacredBild-server.log", "SacredBild.ini", "remaster\\sacred_motore.log", "remaster\\sacred_motore_server.log", "remaster\\sacred_motore.ini", "remaster\\lingue.json", Engine.KEEP + "\\state.json" };
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode)] static extern int GetShortPathName(string path, StringBuilder to, int size);
        public static string Clean(string t)
        {
            string home = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile); var s = new StringBuilder(300); string brief = home != "" && GetShortPathName(home, s, 300) > 0 ? s.ToString() : "";      // its short name too, eight letters with «~1» at the end: that is how the folder of temporary files is called at times
            foreach (var x in new[] { home, brief, Path.GetFileName(brief), Environment.UserName, Environment.MachineName })
                if (!string.IsNullOrEmpty(x) && x.Length > 2) { t = Regex.Replace(t, Regex.Escape(x), "(...)", RegexOptions.IgnoreCase); t = Regex.Replace(t, Regex.Escape(x.Replace("\\", "\\\\")), "(...)", RegexOptions.IgnoreCase); }
            return t;
        }
        // Who plays over the net finds in the engine's words the addresses of its friends and its own: only the first number stays (192 a home, 25 and 26 two well-known VPNs), it says enough to help. Not in the other files: there four numbers are a version.
        const string N = @"(?:25[0-5]|2[0-4]\d|1?\d?\d)";
        static readonly Regex Four = new Regex(@"(?<![\d.])(?!0\.)(" + N + @")\." + N + @"\." + N + @"\." + N + @"(?!\.?\d)"), Six = new Regex(@"(?<![\w:.])(?=[0-9a-f:]{2,39}(?![\w:]))(?=[0-9a-f:]*?(?:::|(?:[0-9a-f]{1,4}:){5}))([0-9a-f]{0,4}):[0-9a-f:]*", RegexOptions.IgnoreCase),
            Named = new Regex(@"(?m)^([ \t]*(?:Hosts|Matchmaker)[ \t]*=[ \t]*)[^\s;][^\r\n]*", RegexOptions.IgnoreCase), Said = new Regex(@"(Net\.(?:Hosts|Matchmaker)=')[^'\r\n]+");
        public static string Far(string t) { return Said.Replace(Named.Replace(Six.Replace(Four.Replace(t, "$1.(...)"), "$1:(...)"), "$1(...)"), "$1(...)"); }
        public static string Make(string game, string log, string dir, string facts)
        {
            string name = "Sacra Ancaria - " + DateTime.Now.ToString("yyyy-MM-dd HH.mm") + ".zip", to = Path.Combine(dir, name), tmp = to + ".sa-tmp";
            using (var f = Util.Open(tmp, FileMode.Create, FileAccess.ReadWrite, FileShare.Read)) using (var z = new ZipArchive(f, ZipArchiveMode.Create))
            {
                Action<string, string> add = (n, t) => { using (var w = new StreamWriter(z.CreateEntry(n, CompressionLevel.Optimal).Open(), new UTF8Encoding(false))) w.Write(Clean(t)); };
                add("facts.txt", facts);
                string card; try { card = Card(); } catch (Exception e) { card = "not readable: " + e.Message; }
                string power; try { power = Power(); } catch (Exception e) { power = "not readable: " + e.Message; }
                string falls; try { falls = Falls(); } catch (Exception e) { falls = "not readable: " + e.Message; }
                string guard; try { guard = Guard(); } catch (Exception e) { guard = "not readable: " + e.Message; }
                add("windows.txt", string.Join("\r\n\r\n", new[] { card, power, falls, guard }.Select(x => x.TrimEnd())) + "\r\n");
                if (File.Exists(log)) add("launcher.log", Tail(log));
                if (game != null) foreach (var n in Files) if (File.Exists(Path.Combine(game, n))) add(Path.GetFileName(n), n.StartsWith("SacredBild") ? Far(Tail(Path.Combine(game, n))) : Tail(Path.Combine(game, n)));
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
        // ... about the programs of the game that fell: which library, which reason, where. When it closes before the engine has written a word there is nothing else.
        static readonly Regex Ours = new Regex("sacred|ancaria", RegexOptions.IgnoreCase);
        static string Falls()
        {
            return Noted("Provider[@Name='Application Error' or @Name='Application Hang' or @Name='Windows Error Reporting' or @Name='SideBySide']", 30, "nothing about the game's programs in the last two weeks", "Application", Ours);
        }
        // ... and about what the antivirus of Windows took away, or did not let a program write, where the game is.
        static string Guard()
        {
            return Noted("(" + string.Join(" or ", new[] { 1006, 1007, 1008, 1015, 1116, 1117, 1118, 1119, 1121, 1123, 1127, 1160 }.Select(i => "EventID=" + i)) + ")", 30, "nothing of the antivirus about the game in the last two weeks", "Microsoft-Windows-Windows Defender/Operational", Ours);
        }
        static string Noted(string which, int most, string nothing, string log = "System", Regex about = null)
        {
            string q = "*[System[" + which + " and TimeCreated[timediff(@SystemTime) < 1209600000]]]";
            var o = new StringBuilder(); int n = 0, seen = 0;
            using (var r = new EventLogReader(new EventLogQuery(log, PathType.LogName, q) { ReverseDirection = true }))
                for (EventRecord e; n < most && seen++ < 5000 && (e = r.ReadEvent()) != null;) using (e)
                {
                    string what = Regex.Replace(string.Join(" ", e.Properties.Where(p => !(p.Value is byte[])).Select(p => Convert.ToString(p.Value, CultureInfo.InvariantCulture))), @"\s+", " ").Trim(); if (about != null && (!about.IsMatch(what) || what.Contains("RADAR_PRE_LEAK"))) continue; n++;      // that one is only Windows counting memory
                    o.Append(e.TimeCreated.HasValue ? e.TimeCreated.Value.ToString("yyyy-MM-dd HH:mm:ss.fff", CultureInfo.InvariantCulture) : "?").Append(' ').Append(e.ProviderName).Append(' ').Append(e.Id).Append(": ").AppendLine(what.Length > 500 ? what.Substring(0, 500) : what);
                }
            return n == 0 ? nothing : o.ToString();
        }
        static string Tail(string path)                                                                // the last 4 MB are plenty
        {
            using (var f = Util.Open(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete))
            { f.Position = Math.Max(0, f.Length - (4 << 20)); var b = new byte[(int)(f.Length - f.Position)]; int n = Util.Fill(f, b, b.Length); int k = 0; while (k < 3 && k < n && (b[k] & 0xC0) == 0x80) k++;      // it may begin in the middle of a letter
              try { return new UTF8Encoding(false, true).GetString(b, k, n - k); } catch (ArgumentException) { return Encoding.Default.GetString(b, 0, n); } }                                             // a name with an accent is only found when it is read as it was written
        }
    }
}
