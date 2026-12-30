// Sacra Ancaria launcher. Copyright (C) 2026 Bardur. GPL-3.0-or-later, see LICENSE.
// Install, repair, remove. The order is what keeps the game safe: first the big files, which nothing reads until ddraw.dll is
// there, then a copy of every file that gets replaced, the two DLLs last. Until that last step the game starts as it always did.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Runtime.InteropServices;
using System.Security.AccessControl;
using System.Security.Cryptography;
using System.Security.Principal;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;

namespace SacraAncaria
{
    public class Options { public bool Elf; public string Lang = "en"; public List<string> PartDirs = new List<string>(); }

    public class Engine
    {
        public const string KEEP = "Sacra Ancaria - backup", OFF = ".spento";       // OFF: how the settings panel switches the mod off
        public readonly Manifest M; public readonly string Game;
        public Action<string> Log = delegate { };
        public Action<string, object[], long, long> Progress = delegate { };        // text key, arguments, bytes done, bytes in all
        public CancellationToken Stop = CancellationToken.None;
        public static string ChoicesDir = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Sacra Ancaria");
#if TEST
        public static long FailAfter = -1; public static int FailCode; public static string DieAt, Disk; public static long FreeSpace = -1;
        static long written;
        internal static void Fault(int n) { if (FailAfter >= 0 && (written += n) > FailAfter) throw new IOException("test fault", FailCode); }
        internal static void Die(string at) { if (DieAt == at) Process.GetCurrentProcess().Kill(); }
#else
        internal static void Fault(int n) { }
        internal static void Die(string at) { }
#endif
        State st; long done, total;
        void Step(string key, long n, params object[] a) { done += n; Progress(key, a, Math.Min(done, total), total); }

        public Engine(Manifest m, string game) { M = m; Game = Path.GetFullPath(game).TrimEnd('\\'); st = Load(); }

        string G(string rel) { return Path.Combine(Game, rel); }
        string Keep(string rel) { return Path.Combine(Game, KEEP, "old", rel); }
        string Fresh(string rel) { return Path.Combine(Game, KEEP, "new", rel); }
        string Diary { get { return Path.Combine(Game, KEEP, "state.json"); } }

        // ------------------------------------------------------------------ looking, nothing changes

        State Load()
        {
            if (!File.Exists(Diary)) return null;
            string t = Util.Text(Diary); State s = null; try { s = Util.Json().Deserialize<State>(t); } catch (Exception) { }
            if (s == null || s.files == null) throw new SetupError("diary", Diary); return s;
        }
        void Save() { Util.WriteAll(Diary, Encoding.UTF8.GetBytes(Util.Json().Serialize(st))); }

        public string Phase { get { return st == null ? "none" : st.phase; } }
        public string Installed { get { return st == null ? null : st.version; } }
        public State Current { get { return st; } }

        public ExeInfo Exe()
        {
            return GameExe.Of(M, Game).info;
        }

        // The folder as Windows names it for the programs that run in it: the player's path may go through a link or a drive made with «subst».
        static string Real(string dir)
        {
            var h = CreateFile(dir, 0, 7, IntPtr.Zero, 3, 0x02000000, IntPtr.Zero); if (h == new IntPtr(-1)) return dir;      // 7 = shared with everybody, 3 = open what is there, 0x02000000 = a folder too
            try
            {
                var s = new StringBuilder(1024); int n = GetFinalPathNameByHandle(h, s, s.Capacity, 0); string f = n > 0 && n < s.Capacity ? s.ToString() : dir;
                return f.StartsWith(@"\\?\UNC\", StringComparison.Ordinal) ? @"\\" + f.Substring(8) : f.StartsWith(@"\\?\", StringComparison.Ordinal) ? f.Substring(4) : f;
            }
            finally { CloseHandle(h); }
        }
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)] static extern IntPtr CreateFile(string f, int access, int share, IntPtr security, int how, int flags, IntPtr like);
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)] static extern int GetFinalPathNameByHandle(IntPtr h, StringBuilder s, int n, int flags);

        public bool Running() { return Playing() != 0; }
        public int Playing()                                                         // the number Windows gave to the program of the game that is open; 0: none is
        {
            string real = null;
            foreach (var name in new[] { "Sacred_LAA", "Sacred", "GameServer", "Testapp" })      // the copy first: when it is open the game is in there, and Sacred.exe only waits for it
                foreach (var p in Process.GetProcessesByName(name))
                    using (p)
                    {
                        string f = ImageOf(p.Id);
                        if (f == null || f.StartsWith(Game + "\\", StringComparison.OrdinalIgnoreCase) || f.StartsWith((real ?? (real = Real(Game))) + "\\", StringComparison.OrdinalIgnoreCase)) return p.Id;      // unknown: better safe
                    }
            return 0;
        }
        [DllImport("kernel32.dll", SetLastError = true)] static extern IntPtr OpenProcess(int access, bool inherit, int id);
        [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr h);
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)] static extern bool QueryFullProcessImageName(IntPtr h, int flags, StringBuilder s, ref int n);
        [DllImport("kernel32.dll")] static extern bool GetExitCodeProcess(IntPtr h, out int code);
        static string ImageOf(int id)                                                // "": it has ended in the meantime; null: Windows does not say
        {
            var h = OpenProcess(0x1000, false, id); if (h == IntPtr.Zero) return Marshal.GetLastWin32Error() == 87 ? "" : null;
            try { var s = new StringBuilder(1024); int n = 1024, code; return QueryFullProcessImageName(h, 0, s, ref n) ? s.ToString() : GetExitCodeProcess(h, out code) && code != 259 ? "" : null; }
            finally { CloseHandle(h); }
        }

        [DllImport("d3d12.dll")] static extern int D3D12CreateDevice(IntPtr adapter, int level, ref Guid iid, IntPtr device);
        public static bool DirectX12()
        {
            var id = new Guid("189819f1-1db6-4b57-be54-1821339b85f7");            // ID3D12Device; no device is made, only asked for
            try { return D3D12CreateDevice(IntPtr.Zero, 0xb000, ref id, IntPtr.Zero) >= 0; } catch (Exception) { return false; }
        }

        bool Wanted(Item i, bool elf, string lang) { return (i.option == "" || i.option == "elf" && elf) && (i.lang == "" || i.lang == lang); }
        public List<Item> Items(Options o) { return M.files.FindAll(i => Wanted(i, o.Elf, o.Lang)); }

        // Already installed, as far as the diary knows (a repair reads it all again).
        public bool There(Item i)
        {
            if (st == null) return false;
            string f = i.kind == "data" ? G(i.path) : Fresh(i.path); var e = st.Find(i.path);
            return File.Exists(f) && new FileInfo(f).Length == i.size && (i.kind != "data" || e != null && e.sha == i.sha256);
        }
        public long ToFetch(Options o, Source src)
        {
            var groups = new HashSet<string>(Items(o).Where(i => !There(i)).Select(i => i.group)); return src.Missing(groups).Sum(p => p.size);
        }

        public long Needed(Options o)
        {
            long n = 0;
            foreach (var i in Items(o))
            {
                if (i.kind != "data") { n += i.size; continue; }
                string f = G(i.path); bool ours = st != null && st.Find(i.path) != null;
                long there = ours && File.Exists(f) ? new FileInfo(f).Length : 0;
                n += Math.Max(0, i.size - there);
            }
            string mod = G("remaster\\Pak\\models.pak"); long models = Length("PAK\\models.pak");
            if (o.Elf && models > 0 && (!File.Exists(mod) || st == null || st.modelsSource == null || !st.modelsSource.StartsWith(M.version + "|"))) n += models + (16 << 20);      // each version makes it anew, beside the one that is there
            if (M.nuova != null && !HasNew) n += models + (64 << 20);
            foreach (var f in Towns()) if (st == null || st.Find(Nuova.Folder + "\\" + f) == null) n += Length(f);
            return n;
        }
        long Length(string rel) { var f = new FileInfo(G(rel)); return f.Exists ? f.Length : 0; }
        public long Free()
        {
#if TEST
            if (FreeSpace >= 0) return FreeSpace;
#endif
            return FreeOf(Game);
        }
        public static long FreeOf(string dir)
        {
            while (!string.IsNullOrEmpty(dir) && !Directory.Exists(dir)) dir = Path.GetDirectoryName(dir);
            ulong a, b, c; return GetDiskFreeSpaceEx(dir, out a, out b, out c) ? (long)Math.Min(a, long.MaxValue) : 0;
        }
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)] static extern bool GetDiskFreeSpaceEx(string dir, out ulong mine, out ulong all, out ulong free);

        public bool CanWrite() { return Util.Writable(Game); }
        // For a game in a folder where only the administrator writes («Program Files»): whoever plays may write in it too, as in the folders of Steam. Without it
        // the choice of the way to play and the settings would not reach the game. Asked for once, when installing; taken back when the mod goes. The rule is for
        // who sits at this computer (INTERACTIVE): folders have none of their own for it, so what is taken back is exactly what was added.
        public static void Share(Manifest m, string game, bool yes)
        {
            var e = new Engine(m, game); if (e.Exe() == null || Util.IsLink(e.Game) || Path.GetPathRoot(e.Game).TrimEnd('\\') == e.Game) throw new SetupError("no_game", e.Game);      // only the folder of a Sacred it knows
            var d = new DirectoryInfo(e.Game); var a = d.GetAccessControl(AccessControlSections.Access);
            var rule = new FileSystemAccessRule(new SecurityIdentifier(WellKnownSidType.InteractiveSid, null), FileSystemRights.Modify, InheritanceFlags.ContainerInherit | InheritanceFlags.ObjectInherit, PropagationFlags.None, AccessControlType.Allow);
            if (yes) a.AddAccessRule(rule); else a.RemoveAccessRuleSpecific(rule); d.SetAccessControl(a);
        }

        // Put in by hand, by whoever makes the mod: this program then only plays, it never installs over it or removes it.
        public bool ByHand { get { return st == null && File.Exists(G("remaster\\sacred_motore.ini")) && Directory.GetDirectories(G("remaster"), "backup_prima*").Length > 0; } }
        // Sacra Ancaria was built and is still there.
        public bool HasNew { get { return st != null && st.nuovaSource != null && st.files.Where(e => e.kind == "new").All(e => File.Exists(G(e.path))); } }
        // Quick look at every start: files that an antivirus or a repair of the game took away or changed in size.
        public List<string> Broken()
        {
            var l = new List<string>(); if (st == null || st.phase != "installed" || st.version != M.version) return l;     // another version: that is an update, nothing is missing
            foreach (var i in Items(new Options { Elf = st.elf, Lang = st.lang })) if (i.kind == "data" || i.kind == "switch") if (Length(i.path) != i.size && !(i.kind == "switch" && File.Exists(G(i.path) + OFF))) l.Add(i.path);
            foreach (var e in st.files) if ((e.kind == "ini" || e.kind == "built" || e.kind == "new") && !File.Exists(G(e.path))) l.Add(e.path);
            return l;
        }

        // Everything that can stop an installation is looked at here, before the first change.
        public void Check(Options o, Source src)
        {
            if (!File.Exists(G("Sacred.exe"))) throw new SetupError("no_game", Game);
            if (Exe() == null) { Log(GameExe.Of(M, Game).Say()); throw new SetupError("unknown_exe", "0x" + Util.PeStamp(G("Sacred.exe")).ToString("X8")); }
            if (Running()) throw new SetupError("running");
            foreach (var d in new[] { "ancaria", "remaster", "remaster\\Pak", "ancaria\\film", KEEP }.Concat(Modes.Every.Select(Modes.Folder)))          // a link leads out of the game: never through it
                if (Util.IsLink(G(d))) throw new SetupError("link", G(d));
            if (ByHand) throw new SetupError("link", G("remaster"));
            if (!CanWrite()) throw new SetupError("no_rights", Game);
            var items = Items(o);
            try { if (items.Any(i => i.size >= 1L << 32) && new DriveInfo(Path.GetPathRoot(Game)).DriveFormat.StartsWith("FAT")) throw new SetupError("fat32"); }
            catch (ArgumentException) { }
            long need = Needed(o) + (300L << 20), free = Free();
            if (free < need) throw new SetupError("no_space", Size(need), Size(free));
            var miss = src.Missing(new HashSet<string>(items.Where(i => !There(i)).Select(i => i.group)));
            if (miss.Count > 0 && !src.Online) throw new SetupError("part_missing", string.Join(", ", miss.Select(p => p.name)));
        }

        public static string Size(long n) { return n >= 1000000000 ? (n / 1e9).ToString("0.0") + " GB" : Math.Max(1, n / 1000000) + " MB"; }

        // ------------------------------------------------------------------ install and repair

        public List<string> Notes = new List<string>();                          // things the player should know at the end

        public void Install(Options o, bool repair = false)
        {
            using (Alone()) using (var src = new Source(M, o.PartDirs, Stop) { Log = Log })
            {
                Check(o, src);
                bool fresh = st == null;
                if (fresh) st = new State { version = M.version, phase = "installing", lang = o.Lang, elf = o.Elf, first = true, started = DateTime.UtcNow.ToString("s"), lost = Lost() };
                if (!fresh) Suspend();
                bool verify = repair || !fresh;                                  // what is already there is read again: only what differs is fetched
                st.phase = "installing"; st.elf = o.Elf; st.lang = o.Lang; st.version = M.version;
                MakeDir(KEEP); Die("folder"); Save(); ReadMe(); Die("diary");
                Log((fresh ? "install " : repair ? "repair " : "continue ") + M.version + " in " + Game + ", elf=" + o.Elf + ", lang=" + o.Lang + ", parts here: " + src.LocalParts + "/" + M.parts.Count);
                var items = Items(o);
                DropStale(items, o);
                Snapshot();
                long models = Length("PAK\\models.pak"), all = items.Sum(i => i.size), elf = o.Elf ? models : 0;
                done = 0; total = Math.Max(1, all + elf + (M.nuova != null ? models : 0));
                foreach (var i in items.Where(i => i.kind != "data")) { Write(src, i, Fresh(i.path), true); st.done.Remove(i.path); }      // small, first: the elf needs hers
                foreach (var i in items.Where(i => i.kind == "data"))
                {
                    Own(i.path, "data"); Write(src, i, G(i.path), verify);
                    st.Find(i.path).sha = i.sha256; st.done.Remove(i.path); Save();
                    Die("after:" + i.path);
                }
                done = all; Elf(o, repair);
                Stop.ThrowIfCancellationRequested(); Die("before-new");
                done = all + elf; NewAncaria(o, repair); Heroes(repair);
                Stop.ThrowIfCancellationRequested();
                Die("before-switch");
                if (Running()) throw new SetupError("running");
                st.phase = "switching"; Save();
                Switch(repair);
                Mods.Settle(Game, Log); Languages.Settle(this, repair); Mods.Mark(Game, Log); Wide(true); Ways(repair); Fallen(); Log("installed");
            }
        }

        // The moment the mod goes in: settings, then the two DLLs. Everything needed is already checked and on this disk.
        void Switch(bool repair)
        {
            var o = new Options { Elf = st.elf, Lang = st.lang };
            foreach (var i in Items(o).Where(i => i.kind == "ini"))
            {
                string dest = G(i.path), text; bool mine = st.Find(i.path) != null ? st.Find(i.path).sha != null : st.lost && File.Exists(dest) && Mine(i.path);
                Own(i.path, "ini", true);
                string template = Ini.Latin.GetString(Util.Read(Fresh(i.path)));
                string had = File.Exists(dest) ? Ini.Latin.GetString(Util.Read(dest)) : null;
                string[][] force; if (!M.force.TryGetValue(i.path, out force)) force = new string[0][];
                if (had == null) text = Choices(i.path, template, force);                                       // from an earlier installation, if any
                else if (mine) { text = had; foreach (var x in Ini.All(template)) if (Ini.Get(text, x[0], x[1]) == null) text = Ini.Set(text, x[0], x[1], x[2]); }
                else text = Choices(i.path, Adopt(i.path, had), force);                                         // the player had SacredBild already
                foreach (var f in force)
                    if (mine && !repair && f[1] == "Backend" && Ini.Get(text, f[0], f[1]) == "d3d9" && (Ini.Get(text, f[0], "Careful") ?? "0") != "0") Notes.Add("nine_kept");      // chosen after the card had stopped (1 and 2: how often): only Repair takes it back, as the game told them
                    else text = Ini.Set(text, f[0], f[1], Ini.Get(template, f[0], f[1]));
                Util.WriteAll(dest, Ini.Latin.GetBytes(text)); st.Find(i.path).sha = "written"; Save();
            }
            foreach (var i in Items(o).Where(i => i.kind == "switch").OrderBy(i => i.path == "ddraw.dll" ? 1 : 0))
            {
                string dest = G(i.path), off = dest + OFF; var old = st.Find(i.path);
                if (File.Exists(off) && (OurDll(off) || old != null && (Util.ShaFile(off) == old.sha || Util.ShaFile(off) == i.sha256))) Util.Delete(off);
                if (old != null) Theirs(old); Own(i.path, "switch", true);
                string tmp = dest + ".sa-tmp";
                MakeDir(Path.GetDirectoryName(i.path));
                Util.Copy(Fresh(i.path), tmp);
                if (Util.ShaFile(tmp) != i.sha256) throw new IOException(i.path + " copied badly");
                st.Find(i.path).sha = i.sha256; Save();
                Die("switch:" + i.path);
                Util.Replace(tmp, dest);
            }
            st.phase = "installed"; st.done.Clear(); Save();                       // «new» stays (a few MB): a repair then needs no download for it
        }

        // An update or a repair writes over files the engine reads: meanwhile the game is the one of before.
        void Suspend()
        {
            foreach (var e in st.files.Where(e => e.kind == "switch").ToList()) Theirs(e);
            foreach (var e in st.files.Where(e => e.kind == "switch").OrderBy(e => e.path == "ddraw.dll" ? 0 : 1))
                if (e.had) { if (File.Exists(Keep(e.path))) { Util.Copy(Keep(e.path), G(e.path) + ".sa-tmp"); Util.Replace(G(e.path) + ".sa-tmp", G(e.path)); } }
                else if (File.Exists(G(e.path))) Util.Delete(G(e.path));
        }

        // The player's own SacredBild.ini: the values of the mod go in, but what the player chose there (size, window, frames, ...) stays.
        string Adopt(string path, string text)
        {
            string[][] set, choices; if (!M.set.TryGetValue(path, out set)) return text;
            if (M.choices == null || !M.choices.TryGetValue(path, out choices)) choices = new string[0][];
            // without a Fullscreen line SacredBild makes a window of the chosen size, or one as large as the screen
            bool window = Ini.Get(text, "Display", "Fullscreen") == null && (Ini.Get(text, "Display", "Width") ?? "0") != "0";
            foreach (var x in set)
            {
                string had = Ini.Get(text, x[0], x[1]); var c = choices.FirstOrDefault(y => Same(y, x));
                if (c == null || had == null || had == c[2]) text = Ini.Set(text, x[0], x[1], window && x[1] == "Fullscreen" ? "0" : x[2]);
            }
            return text;
        }
        static bool Same(string[] a, string[] b) { return a[0].Equals(b[0], StringComparison.OrdinalIgnoreCase) && a[1].Equals(b[1], StringComparison.OrdinalIgnoreCase); }

        // A run that stopped in the middle of the last step or of a removal is finished without asking.
        public bool Finish()
        {
            if (st == null) { Leftover(); return false; }
            if (st.phase != "switching" && st.phase != "removing" || Running()) return false;
            Log("finishing: " + st.phase);
            if (st.phase == "removing") { Remove(); return true; }
            using (Alone()) { foreach (var i in Items(new Options { Elf = st.elf, Lang = st.lang })) if (i.kind != "data" && i.kind != "delta" && !File.Exists(Fresh(i.path))) return false; Switch(false); }
            return true;
        }

        // The backup folder without its diary: stopped in the very first or the very last moment, there is nothing of the player's in it.
        void Leftover()
        {
            string k = Path.Combine(Game, KEEP); if (!Directory.Exists(k) || Util.IsLink(k)) return;
            foreach (var f in new[] { "state.json.sa-tmp", "READ ME.txt", "READ ME.txt.sa-tmp" }) Util.Delete(Path.Combine(k, f));
            if (!Left(k).Any()) Util.DeleteDir(k, false);
        }

        // Up to 0.9.4.1 the engine fell each time the game was left, after the last picture, unseen. The name of its folder was gone already, so what it writes down about a fall went to
        // the root of the disk, 170 KB each time. Only those are taken away: their very name, a minidump inside, and in it Sacred or nothing yet (Windows had stopped it half way).
        void Fallen()
        {
            string root = Path.GetPathRoot(Path.GetFullPath(Game));
#if TEST
            root = Disk ?? root;
#endif
            var found = new FileInfo[0]; try { found = new DirectoryInfo(root).GetFiles("-*.dmp"); } catch (Exception x) { Log("the root of the disk: " + x.Message); }
            foreach (var f in found)
                try { if (Regex.IsMatch(f.Name, @"^-20\d{6}-\d{6}\.dmp$") && f.Length < 16 << 20 && Fell(File.ReadAllBytes(f.FullName))) { File.Delete(f.FullName); Log("left by a fall of the game, removed: " + f.FullName); } }
                catch (Exception x) { Log("left where it is: " + f.FullName + ": " + x.Message); }
        }

        static bool Fell(byte[] b)
        {
            if (b.Length < 32 || b[0] != 'M' || b[1] != 'D' || b[2] != 'M' || b[3] != 'P') return false;
            if (Ini.Latin.GetString(b).IndexOf(string.Join("\0", "\\Sacred.exe".ToCharArray()), StringComparison.OrdinalIgnoreCase) >= 0) return true;
            long n = 12L * BitConverter.ToUInt32(b, 8), at = BitConverter.ToUInt32(b, 12); return n > 0 && at >= 32 && at + n <= b.Length && b.Skip((int)at).Take((int)n).All(x => x == 0);
        }

        void Write(Source src, Item it, string dest, bool verify)
        {
            Directory.CreateDirectory(Path.GetDirectoryName(dest));
            int blocks = (int)((it.size + M.block - 1) / M.block), sure = 0; st.done.TryGetValue(it.path, out sure);
            var buf = new byte[(int)Math.Min(M.block, Math.Max(it.size, 1))];
            using (var f = Util.Open(dest, FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.Read))
            using (var sha = SHA256.Create())
            {
                bool whole = f.Length == it.size && !st.done.ContainsKey(it.path);
                if (!whole && !st.done.ContainsKey(it.path)) { st.done[it.path] = 0; Save(); }
                if (f.Length != it.size) f.SetLength(it.size);                      // takes the space now: a full disk shows at once
                int fetched = 0;
                for (int b = 0; b < blocks; b++)
                {
                    Stop.ThrowIfCancellationRequested();
                    int n = (int)Math.Min(M.block, it.size - (long)b * M.block); bool ok = false;
                    if (verify && (whole || b < sure + 8))                         // beyond what the diary counts there is nothing to read
                    {
                        f.Position = (long)b * M.block;
                        ok = Util.Fill(f, buf, n) == n && Util.Same(sha.ComputeHash(buf, 0, n), it.Hash(b));
                    }
                    if (!ok)
                    {
                        src.Block(it, b, buf, n);
                        Fault(n);
                        f.Position = (long)b * M.block; f.Write(buf, 0, n);
                        if (++fetched % 8 == 0 && !whole) { f.Flush(true); st.done[it.path] = b + 1; Save(); }
                    }
                    Step(ok ? "check" : "copy", n, it.path);
                }
                f.Flush(true);
                if (fetched > 0) Log(it.path + ": " + fetched + " of " + blocks + " blocks written");
            }
        }

        // ------------------------------------------------------------------ the elf: built here, from the player's own models.pak

        const int DESC = 1194;
        void Elf(Options o, bool repair)
        {
            const string rel = "remaster\\Pak\\models.pak", cache = "remaster\\Pak\\Models.tmp";
            if (!o.Elf) return;
            string src = G("PAK\\models.pak"), dest = G(rel);
            if (!File.Exists(src)) { Notes.Add("elf_skipped"); Log("no PAK\\models.pak"); return; }
            var info = new FileInfo(src); string stamp = M.version + "|" + info.Length + "|" + info.LastWriteTimeUtc.Ticks;
            if (st.modelsSource == stamp && File.Exists(dest) && (!repair || Util.ShaFile(dest) == st.modelsSha)) { CacheOf(cache); return; }
            var fresh = new List<KeyValuePair<int, byte[][]>>();
            int count; long[][] index;
            using (var f = Util.Open(src, FileMode.Open, FileAccess.Read, FileShare.Read)) using (var r = new BinaryReader(f))
            {
                var head = r.ReadBytes(0x100);
                if (head.Length < 0x100 || head[0] != 'M' || head[1] != 'D' || head[2] != 'L' || head[3] != 3) { Notes.Add("elf_skipped"); return; }
                count = BitConverter.ToInt32(head, 4); int models = BitConverter.ToInt32(head, 8);
                if (count <= 0 || count > 1 << 20 || models > count) { Notes.Add("elf_skipped"); return; }
                index = new long[count][];
                for (int i = 0; i < count; i++) index[i] = new long[] { r.ReadUInt32(), r.ReadUInt32(), r.ReadUInt32() };
                foreach (var want in M.models)
                    for (int i = 0; i < models; i++)
                    {
                        f.Position = index[i][1]; var name = r.ReadBytes(32); int z = Array.IndexOf(name, (byte)0); if (z < 0) z = 32;
                        if (!Encoding.ASCII.GetString(name, 0, z).Equals(want.name, StringComparison.OrdinalIgnoreCase)) continue;
                        f.Position = index[i][1]; var desc = r.ReadBytes(DESC); int len = BitConverter.ToInt32(desc, 0x28);
                        if (index[i][0] != 0x40 || BitConverter.ToUInt32(desc, 0x24) != index[i][1] + DESC || len <= 0 || len > 64 << 20) break;
                        var old = r.ReadBytes(len);
                        if (Util.Sha(old) != want.from) break;
                        var made = Util.Patch(old, Util.Read(Fresh(want.delta)));
                        if (Util.Sha(made) != want.to) throw new IOException("the model of " + want.name + " came out wrong");
                        fresh.Add(new KeyValuePair<int, byte[][]>(i, new[] { desc, made })); break;
                    }
            }
            if (fresh.Count != M.models.Count) { Notes.Add("elf_skipped"); Log("the elf models of this game are not the ones expected: " + fresh.Count + " of " + M.models.Count); return; }
            Own(rel, "built");
            string tmp = dest + ".sa-tmp";
            using (var a = Util.Open(src, FileMode.Open, FileAccess.Read, FileShare.Read)) using (var b = Util.Open(tmp, FileMode.Create, FileAccess.ReadWrite, FileShare.Read))
            {
                var buf = new byte[4 << 20]; int n;
                while ((n = a.Read(buf, 0, buf.Length)) > 0) { Stop.ThrowIfCancellationRequested(); Fault(n); b.Write(buf, 0, n); Step("elf", n); }
                foreach (var x in fresh)
                {
                    b.Seek(0, SeekOrigin.End); long end = b.Position; var desc = x.Value[0]; var made = x.Value[1];
                    BitConverter.GetBytes((uint)(end + DESC)).CopyTo(desc, 0x24); BitConverter.GetBytes((uint)made.Length).CopyTo(desc, 0x28);
                    b.Write(desc, 0, DESC); b.Write(made, 0, made.Length); b.Write(new byte[made.Length], 0, made.Length);
                    b.Position = 0x100 + 12 * x.Key;                                 // the entry counts the model twice, as the game's own do
                    b.Write(BitConverter.GetBytes(0x40u), 0, 4); b.Write(BitConverter.GetBytes((uint)end), 0, 4); b.Write(BitConverter.GetBytes((uint)(DESC + 2 * made.Length)), 0, 4);
                }
                b.Flush(true);
            }
            st.modelsSha = Util.ShaFile(tmp); Util.Replace(tmp, dest);
            st.modelsSource = stamp; st.Find(rel).sha = st.modelsSha; Save();
            Log("models.pak built from the player's own, " + st.modelsSha);
            CacheOf(cache);
        }

        // The game rewrites its list of models when models.pak changes: with this copy it does so here and not in its own PAK folder.
        void CacheOf(string rel)
        {
            string from = G("PAK\\Models.tmp"); if (File.Exists(G(rel)) || !File.Exists(from)) return;
            Own(rel, "cache"); Util.Copy(from, G(rel));
        }

        // ------------------------------------------------------------------ Sacra Ancaria (up to 0.9.4.1 its name was Nuova Ancaria, as its folder says): built here too, see Nuova.cs

        List<string[]> Made(bool elf)                                            // file to make in its folder, the player's file it is made from
        {
            var l = new List<string[]> { new[] { "Pak\\Items.pak", "PAK\\Items.pak" }, new[] { "Pak\\Creature.pak", "PAK\\Creature.pak" }, new[] { "bin\\Balance.bin", "bin\\Balance.bin" }, new[] { "Pak\\sndProfiles.pak", "PAK\\sndProfiles.pak" } };
            var added = Languages.Dressed(Game); if (Directory.Exists(G("scripts"))) foreach (var d in Directory.GetDirectories(G("scripts")))
                { string f = "scripts\\" + Path.GetFileName(d) + "\\global.res"; if (File.Exists(G(f)) && !added.Contains(Path.GetFileName(d))) l.Add(new[] { f, f }); }
            foreach (var f in Nuova.Scripts(Game)) l.Add(new[] { f, f });
            l.Add(new[] { "Pak\\models.pak", elf && File.Exists(G("remaster\\Pak\\models.pak")) ? "remaster\\Pak\\models.pak" : "PAK\\models.pak" });
            return l;
        }

        // The files that say who is born where, two for each hero, that get more soldiers (Soldiers.cs).
        IEnumerable<string> Towns() { return M.nuova == null || M.nuova.soldiers == null ? new string[0] : Soldiers.Folders(Game).SelectMany(d => Soldiers.Files.Select(f => d + "\\" + f)); }

        // The two of one hero go together. If they are not as expected they stay as they are, and so does all the rest; in a folder that comes before others they are there all the same, or one would
        // come from here and one from there.
        void Guards(string dir, string[] from, string folder, string kind)
        {
            Stop.ThrowIfCancellationRequested(); var a = from.Select(Util.Read).ToArray(); byte[][] b = null;
            try { b = Soldiers.Script(a[0], a[1], M.nuova.soldiers); } catch (NotThese e) { Log("no more soldiers, " + dir + ": " + e.Message); if (kind == "fit") b = a; }
            for (int i = 0; i < 2; i++)
            {
                string rel = folder + "\\" + dir + "\\" + Soldiers.Files[i]; var known = st.Find(rel);
                if (b == null) { if (known != null) { Restore(known); st.files.Remove(known); } continue; }
                Own(rel, kind); Util.WriteAll(G(rel), b[i]); st.Find(rel).sha = Util.Sha(b[i]);
            }
            Save();
        }

        void NewAncaria(Options o, bool repair)
        {
            if (M.nuova == null) return;
            var made = Made(o.Elf); string stamp = M.version;
            var towns = Towns().Select(x => new[] { x, x }).ToList();
            foreach (var x in made.Concat(towns)) { var f = new FileInfo(G(x[1])); stamp += "|" + x[1] + (f.Exists ? "," + f.Length + "," + f.LastWriteTimeUtc.Ticks : ""); }
            Func<string[], Entry> entry = x => st.Find(Nuova.Folder + "\\" + x[0]);
            if (st.nuovaSource == stamp && HasNew && (!repair || made.Concat(towns).All(x => entry(x) == null || Util.ShaFile(G(entry(x).path)) == entry(x).sha))) return;
            st.nuovaSource = null; Save();
            try
            {
                foreach (var x in made) if (!File.Exists(G(x[1]))) throw new NotThese("no " + x[1]);
                if (!made.Any(x => x[0].EndsWith("StartCode.bin", StringComparison.OrdinalIgnoreCase))) throw new NotThese("no StartCode.bin");
                foreach (var x in made) Build(x[0], G(x[1]), Nuova.Folder, "new");
                foreach (var d in towns.Select(x => Path.GetDirectoryName(x[0])).Distinct()) Guards(d, Soldiers.Files.Select(f => G(d + "\\" + f)).ToArray(), Nuova.Folder, "new");
                st.nuovaSource = stamp; Save(); Log("Sacra Ancaria built from the player's own files");
            }
            catch (NotThese e)
            {
                Log("Sacra Ancaria left out: " + e.Message); Notes.Add("new_skipped");
                foreach (var e2 in st.files.Where(x => x.kind == "new" || x.kind == "hero").ToArray()) { Restore(e2); st.files.Remove(e2); }
                Save();
            }
        }

        // One file of the game with what Sacra Ancaria changes in it, in the folder of a mode.
        void Build(string path, string from, string folder, string kind)
        {
            Stop.ThrowIfCancellationRequested(); string rel = folder + "\\" + path, dest = G(rel), name = Path.GetFileName(path).ToLowerInvariant();
            if (name == "models.pak")
            {
                Own(rel, kind); if (File.Exists(dest)) Util.Delete(dest);                        // the space for one is enough
                Nuova.Models(from, dest + ".sa-tmp", M.nuova, f => Util.Read(Fresh(f)), n => { Stop.ThrowIfCancellationRequested(); Fault(n); Step("new", n); });
                st.Find(rel).sha = Util.ShaFile(dest + ".sa-tmp"); Util.Replace(dest + ".sa-tmp", dest); Save(); return;
            }
            var a = Util.Read(from);
            var b = name == "items.pak" ? Nuova.Items(a, M.nuova) : name == "creature.pak" ? Nuova.Creatures(a, M.nuova) : name == "balance.bin" ? Nuova.Balance(a, M.nuova) : name == "startcode.bin" ? Stables.Script(a, M.nuova)
                : name == "global.res" ? Nuova.Texts(a, M.nuova, Path.GetFileName(Path.GetDirectoryName(path))) : Nuova.Voices(a);
            if (b == null) { Log("left as it is: " + from); return; }
            Own(rel, kind); Util.WriteAll(dest, b); st.Find(rel).sha = Util.Sha(b); Save();
        }

        // The ways to play put in order: after an installation, and each time the program is opened (Modes.Settle), and the one that stands on the mods of others (Fit).
        public void Ways(bool again = false)
        {
            Wide(); Modes.Settle(Game, () => Mods.Any(Game, this, Log), st != null && st.first, Log); if (st != null && st.first) { st.first = false; Save(); } Fit(again);
        }

        // Sacra Ancaria MOD: there the file of a mod comes before ours, and one that has the creatures, the objects or the words of the game would take the beasts away. So it is made
        // again from the mod's own, in the folder of that mode, which comes first of all. If one of them does not take the beasts, they are in none: the mods count more, and the
        // player is told (Plain). It is done when that mode is the chosen one, and again when the mods change; the second time there is nothing to do.
        public bool Plain { get { return st != null && st.plain; } }
        // SacredBild.ini is gone: who clears the mods of others away deletes it with them. Without it the game would be SacredBild as its author made it: its own settings
        // window, Direct3D 9, no light. It comes back as the mod brought it, with the language that was chosen here.
        public void Back()
        {
            const string f = "SacredBild.ini"; if (st == null || st.phase != "installed" || st.Find(f) == null || File.Exists(G(f)) || !File.Exists(Fresh(f))) return;
            string[][] force; if (!M.force.TryGetValue(f, out force)) force = new string[0][];
            using (Alone()) { Util.WriteAll(G(f), Ini.Latin.GetBytes(Choices(f, Ini.Latin.GetString(Util.Read(Fresh(f))), force))); st.Find(f).sha = "written"; Save(); }
            Log(f + " was gone: it is back as it came"); Languages.Settle(this);
        }

        public void Fit(bool again = false)
        {
            if (st == null || st.phase != "installed" || Modes.Get(Game) != Modes.NewOwn || !HasNew) return; string folder = Modes.Folder(Modes.NewOwn);
            var made = Made(st.elf); if (Directory.Exists(G("scripts"))) foreach (var d in Directory.GetDirectories(G("scripts"))) { string f = "scripts\\" + Path.GetFileName(d) + "\\global.res"; if (!made.Any(x => Same(x[0], f))) made.Add(new[] { f, f }); }      // the languages put in from here are not in that list, but a mod may have theirs too
            var theirs = made.Select(x => new[] { x[0], Mods.Place(Game, x[0]) }).Where(x => x[1] != null).ToList(); var towns = Towns().Select(x => new[] { x, Mods.Place(Game, x) }).GroupBy(x => Path.GetDirectoryName(x[0])).Where(g => g.Any(x => x[1] != null)).ToList();
            string stamp = theirs.Count + towns.Count == 0 ? null : M.version + string.Concat(theirs.Concat(towns.SelectMany(g => g.Where(x => x[1] != null))).Select(x => { var f = new FileInfo(x[1]); return "|" + x[1].Substring(Game.Length) + "," + f.Length + "," + f.LastWriteTimeUtc.Ticks; }));
            var ours = st.files.Where(x => x.kind == "fit").ToList(); if (st.fitSource == stamp && !again && ours.All(x => File.Exists(G(x.path)))) return;
            using (Alone())
            {
                Action soldiers = () => { foreach (var g in towns) Guards(g.Key, g.Select(x => x[1] ?? G(x[0])).ToArray(), folder, "fit"); };
                Action clear = () => { foreach (var x in st.files.Where(x => x.kind == "fit").ToArray()) { Restore(x); st.files.Remove(x); } st.fitSource = null; st.plain = false; Save(); }; clear(); if (stamp == null) return;
                try
                {
                    foreach (var x in theirs) { if (Path.GetExtension(x[0]) == ".pak" && FreeOf(Game) < new FileInfo(x[1]).Length + (100L << 20)) throw new NotThese("no space for " + x[0]); Build(x[0], x[1], folder, "fit"); }
                    soldiers(); Log("Sacra Ancaria MOD: made again from the mods: " + string.Join(", ", theirs.Select(x => x[0]).Concat(towns.Select(g => g.Key))));
                }
                catch (Exception e)
                {
                    if (e is OperationCanceledException) { clear(); throw; }
                    Log("Sacra Ancaria MOD without the beasts: " + (e is NotThese ? e.Message : e.ToString())); clear();
                    foreach (var x in made.Where(x => !x[0].EndsWith("models.pak", StringComparison.OrdinalIgnoreCase) && File.Exists(G(x[1])) && !theirs.Any(y => y[0] == x[0]))) { string rel = folder + "\\" + x[0]; var b = Util.Read(G(x[1])); Own(rel, "fit"); Util.WriteAll(G(rel), b); st.Find(rel).sha = Util.Sha(b); }      // as the game has them, in front of ours
                    soldiers(); st.plain = true;
                }
                st.fitSource = stamp; Save();
            }
        }
        static bool Same(string a, string b) { return a.Equals(b, StringComparison.OrdinalIgnoreCase); }

        // ------------------------------------------------------------------ four gigabytes

        // A 32 bit program sees two gigabytes of addresses, or four if one bit in its file says that it can use them. Sacred.exe has not got it, and stays as it is: beside it goes a copy
        // with the bit, and the engine, that is started with Sacred.exe as ever, has the game run in there (src\bild\four_gb.cpp). It wants the two alike but for that bit, so the copy is
        // looked at each time this program is opened: Steam may have mended Sacred.exe. Without a copy, or with FourGB=0 (the engine writes that, and the reason in FourGBWhy, when the copy does not start or falls in its first minute), there are two.
        public const string Copy = "Sacred_LAA.exe"; const byte Bit = 0x20;
        static int Mark(byte[] b)                                                // where that bit is; 0: this is no 32 bit program
        {
            int pe = b.Length < 64 || b[0] != 'M' || b[1] != 'Z' ? 0 : BitConverter.ToInt32(b, 60);
            return pe > 0 && pe <= b.Length - 248 && BitConverter.ToUInt32(b, pe) == 0x4550 && BitConverter.ToUInt16(b, pe + 4) == 0x14c ? pe + 22 : 0;
        }
        // Sacred.exe with the bit in it. Null where there is nothing to do: a Windows of 32 bit, no program of 32 bit, or the bit is there already, somebody else's work.
        byte[] Twin()
        {
            if (!Environment.Is64BitOperatingSystem) return null; var b = Util.Read(G("Sacred.exe")); int at = Mark(b);
            if (at == 0 || (b[at] & Bit) != 0) return null; b[at] |= Bit; return b;
        }
        // again: a copy that was there and has gone is made anew. Otherwise not: an antivirus took it, or the player, and would again.
        void Wide(bool again = false)
        {
            if (st == null || st.phase != "installed") return; var e = st.Find(Copy); var want = Twin();
            if (want == null) { if (e != null) { Restore(e); st.files.Remove(e); Save(); } return; }
            if (e != null && (File.Exists(G(Copy)) ? Util.Same(Util.Read(G(Copy)), want) : !again)) return;
            Own(Copy, "wide"); Util.WriteAll(G(Copy), want); st.Find(Copy).sha = Util.Sha(want); Save(); Log("a copy of Sacred.exe that can use four gigabytes: " + Copy);
        }
        // How many gigabytes the game gets; 0: that is not up to us.
        public int Room { get { var e = st == null || st.phase != "installed" ? null : st.Find(Copy); return e == null ? 0 : File.Exists(G(Copy)) && Ini.Get(Settings(), "Game", "FourGB") != "0" ? 4 : 2; } }
        // The game tried with four and went back to two by itself: whoever plays did not ask for it, and is told.
        public bool WentBack { get { return Room == 2 && !string.IsNullOrEmpty(Ini.Get(Settings(), "Game", "FourGBWhy")); } }
        string Settings() { string f = G("SacredBild.ini"); return File.Exists(f) ? Ini.Latin.GetString(Util.Read(f)) : ""; }
        public void Widen(bool four)
        {
            using (Alone()) { if (Running()) throw new SetupError("running"); if (four) Wide(true); Util.WriteAll(G("SacredBild.ini"), Ini.Latin.GetBytes(Ini.Set(Regex.Replace(Settings(), @"(?mi)^FourGBWhy=[^\n]*\n?", ""), "Game", "FourGB", four ? "1" : "0"))); Log("four gigabytes: " + (four ? "yes" : "no")); }
        }

        // The dwarf and the daemon of level 29 that come with the game, for starting Underworld at once. The game looks for them among the saved games, and
        // Sacra Ancaria has its own: without them all its eight places are empty. Given once: whoever deletes them finds them again only with Repair.
        void Heroes(bool repair)
        {
            if (M.nuova == null || !HasNew) return;
            foreach (var f in Copies.Ready(Game, Log))
            {
                string rel = Nuova.Folder + "\\save\\" + f.Name; var e = st.Find(rel); if (File.Exists(G(rel)) || e != null && e.sha != null && !repair) continue;
                var b = Util.Read(f.FullName); Own(rel, "hero"); Util.WriteAll(G(rel), b); st.Find(rel).sha = Util.Sha(b); Save(); Log("for Underworld: " + f.Name);
            }
        }

        // ------------------------------------------------------------------ copies of what gets replaced

        // From here on `rel` is the launcher's; what was there before moves to the backup folder (copy: stays in place too).
        void Own(string rel, string kind, bool copy = false)
        {
            string f = G(rel); var known = st.Find(rel);
            if (known != null)
            {
                if (!known.had || File.Exists(Keep(rel))) return;
                if (File.Exists(f) && Util.ShaFile(f) == known.oldSha) KeepOld(rel, copy); else Gone(known); return;                 // stopped before the copy: it is still the old one
            }
            MakeDir(Path.GetDirectoryName(rel));
            var e = new Entry { path = rel, kind = kind, had = File.Exists(f) && !(st.lost && Mine(rel)) };
            if (e.had) e.oldSha = Util.ShaFile(f);
            st.files.Add(e); Save();
            if (e.had) KeepOld(rel, copy);
        }

        // Somebody emptied the backup folder: of that file there is nothing left to put back.
        void Gone(Entry e) { e.had = false; e.oldSha = null; Save(); Log("the copy of " + e.path + " is gone"); }

        // Our two DLLs have these names in them, in every version so far.
        static bool OurDll(string f)
        {
            if (!File.Exists(f) || new FileInfo(f).Length > 64 << 20) return false;
            string b = Ini.Latin.GetString(Util.Read(f)); return b.Contains("sacred_motore.ini") || b.Contains("S\0a\0c\0r\0a\0 \0A\0n\0c\0a\0r\0i\0a\0");
        }

        // The backup folder was deleted, and with it the diary: what the mod had put here is not the player's, and is not to come back when the mod goes.
        bool Lost() { return File.Exists(G("remaster\\VERSIONE.txt")) || new[] { "ddraw.dll", "version.dll" }.Any(n => OurDll(G(n)) || OurDll(G(n) + OFF)); }
        bool Mine(string rel)
        {
            string p = rel.ToLowerInvariant(); if (p.StartsWith("ancaria\\") || p.StartsWith("remaster\\") || p.StartsWith("sacra ancaria - ")) return true;      // there nobody else has anything
            if (p.EndsWith(".dll")) return OurDll(G(rel));
            if (Same(p, Copy)) { var twin = Twin(); return twin != null && Util.Same(Util.Read(G(rel)), twin); }
            return p == "sacredbild.ini" && Ini.Get(Ini.Latin.GetString(Util.Read(G(rel))), "Render", "Luce") != null;                                                // SacredBild alone has no such line
        }

        // While the mod was in, a player may have put another ddraw.dll in the place of ours (dgVoodoo, ReShade, ...). That one is theirs: before anything is written there or taken
        // away it becomes the copy that comes back. A file that is no program at all, or ours cut short, is only a damaged one.
        void Theirs(Entry e)
        {
            string f = G(e.path), k = Keep(e.path); if (e.kind != "switch" || e.sha == null) return;                                                                    // no print of ours yet: what is there is still what was found
            string h = File.Exists(f) ? Util.ShaFile(f) : null;
            if (h != null && h != e.sha && h != e.oldSha && Util.Program(f) && !OurDll(f)) { e.had = true; e.oldSha = h; Save(); Log("not ours, kept for the player: " + e.path); }
            if (h != null && e.had && h == e.oldSha) { if (!File.Exists(k) || Util.ShaFile(k) != h) KeepOld(e.path, true); }
            else if (e.had && !File.Exists(k) && (h == e.sha || st.phase != "removing")) Gone(e);                                                                        // a removal stopped half way had already given it back
        }

        void KeepOld(string rel, bool copy)
        {
            string k = Keep(rel); Directory.CreateDirectory(Path.GetDirectoryName(k));
            if (!copy) { Util.Normal(G(rel)); Util.Replace(G(rel), k); }
            else
            {
                string tmp = k + ".sa-tmp"; Util.Copy(G(rel), tmp); Util.Normal(tmp);
                if (Util.ShaFile(tmp) != st.Find(rel).oldSha) throw new IOException("the copy of " + rel + " is not the same");
                Util.Replace(tmp, k);
            }
            Log("kept a copy of " + rel);
        }

        void MakeDir(string rel)
        {
            if (string.IsNullOrEmpty(rel)) return; bool there = Directory.Exists(G(rel));
            if (there && (!st.lost || st.dirs.Contains(rel) || !new[] { "ancaria", "remaster" }.Contains(rel.Split('\\')[0].ToLowerInvariant()))) return;       // the diary was lost: these two were made by it
            MakeDir(Path.GetDirectoryName(rel));
            if (!st.dirs.Contains(rel)) st.dirs.Add(rel);
            if (rel != KEEP) Save();
            if (!there) Directory.CreateDirectory(G(rel));
        }

        // Files that the game and the engine write by themselves: the ones already there come back as they were.
        void Snapshot()
        {
            if (st.Find("PAK\\Texture.TMP") != null) return;
            foreach (var rel in new[] { "PAK\\Models.tmp", "PAK\\Texture.TMP" }.Concat(M.generated.SelectMany(Matches)))
            {
                if (st.Find(rel) != null) continue;
                var e = new Entry { path = rel, kind = "written", had = File.Exists(G(rel)) && !(st.lost && !rel.StartsWith("PAK\\", StringComparison.OrdinalIgnoreCase)) };
                if (e.had) { if (new FileInfo(G(rel)).Length > 256 << 20) continue; e.oldSha = Util.ShaFile(G(rel)); }
                st.files.Add(e); if (e.had) KeepOld(rel, true);
            }
            Save();
        }

        IEnumerable<string> Matches(string pattern)
        {
            string d = Path.GetDirectoryName(pattern); if (!Directory.Exists(G(d))) return new string[0];
            return Directory.GetFiles(G(d), Path.GetFileName(pattern)).Select(f => Path.Combine(d, Path.GetFileName(f))).ToArray();
        }

        // Files of an earlier version, or of a choice changed meanwhile (the elf, the language).
        void DropStale(List<Item> items, Options o)
        {
            foreach (var e in st.files.ToArray())
            {
                if (e.kind == "written" || items.Any(i => string.Equals(i.path, e.path, StringComparison.OrdinalIgnoreCase))) continue;
                if ((e.kind == "built" || e.kind == "cache") && o.Elf || (e.kind == "new" || e.kind == "hero" || e.kind == "fit") && M.nuova != null || e.kind == "wide") continue;
                Log("no longer needed: " + e.path); Restore(e); st.files.Remove(e); if (e.kind == "built") st.modelsSource = null; if (e.kind == "fit") st.fitSource = null; Save();
            }
        }

        // ------------------------------------------------------------------ remove

        // What is really in a folder: a file that somebody still holds after it was deleted has only its name left, and not for long.
        static List<string> Left(string dir) { return Directory.EnumerateFileSystemEntries(dir).Where(f => File.Exists(f) || Directory.Exists(f)).ToList(); }

        void Restore(Entry e)
        {
            string f = G(e.path), k = Keep(e.path);
            if (File.Exists(k)) { Directory.CreateDirectory(Path.GetDirectoryName(f)); if (File.Exists(f)) Util.Normal(f); Util.Replace(k, f); }
            else if (!e.had && File.Exists(f) && (e.kind != "hero" || Util.ShaFile(f) == e.sha)) { Util.Normal(f); Util.Delete(f); }       // had and no copy: never touched; a hero who has played since is the player's
            if (File.Exists(f + ".sa-tmp")) Util.Delete(f + ".sa-tmp");
            if (e.kind == "switch" && File.Exists(f + OFF) && (Util.ShaFile(f + OFF) == e.sha || OurDll(f + OFF))) Util.Delete(f + OFF);
        }

        public void Remove()
        {
            using (Alone())
            {
                if (st == null) throw new SetupError("not_installed");
                if (Running()) throw new SetupError("running");
                if (!CanWrite()) throw new SetupError("no_rights", Game);
                foreach (var d in new[] { "ancaria", "remaster", KEEP }) if (Util.IsLink(G(d))) throw new SetupError("link", G(d));
                foreach (var e in st.files.ToList())
                    if (e.kind == "switch") Theirs(e);
                    else if (e.had && e.kind != "written" && st.phase != "removing" && !File.Exists(Keep(e.path)) && File.Exists(G(e.path)) && Util.ShaFile(G(e.path)) != e.oldSha) Gone(e);
                foreach (var e in st.files)
                    if (File.Exists(Keep(e.path)))
                    {
                        string h = Util.ShaFile(Keep(e.path));
                        if (e.oldSha == null) { e.had = true; e.oldSha = h; Save(); }       // the list got lost and was begun again: a copy it knows nothing of is a file of the player, kept back then
                        else if (h != e.oldSha) throw new SetupError("copy_changed", Keep(e.path));
                    }
                Mods.Undo(Game, Log); Languages.Undo(this);                       // first the mods of other people: theirs is the last word on their own files
                if (st.phase != "removing") { if (st.phase == "installed") Remember(); st.phase = "removing"; Save(); }
                Log("remove from " + Game);
                foreach (var mode in new[] { Modes.NewOwn, Modes.Own }) Twice(mode);
                var order = st.files.OrderBy(e => e.path == "ddraw.dll" ? 0 : e.kind == "switch" ? 1 : e.kind == "ini" ? 2 : 3).ToList();
                var check = order.Where(e => e.had && File.Exists(Keep(e.path))).ToList(); int k = 0;      // what a run before this one, stopped half way, gave back is the player's again: it may have changed since
                foreach (var e in order) { Progress("remove", new object[] { e.path }, ++k, order.Count); Restore(e); Die("removed:" + k); }
                bool noted = st.Find("PAK\\Texture.TMP") != null;                  // stopped before Snapshot: what is there is the player's
                if (noted) foreach (var rel in M.generated.SelectMany(Matches).ToArray()) if (st.Find(rel) == null || !st.Find(rel).had) Util.Delete(G(rel));
                var wrong = check.Where(e => !File.Exists(G(e.path)) || Util.ShaFile(G(e.path)) != e.oldSha).Select(e => e.path).ToList();
                if (wrong.Count > 0) throw new SetupError("not_same", string.Join(", ", wrong));
                var games = Modes.Every.Where(x => x != Modes.Old).ToDictionary(x => Modes.Folder(x) + "\\save", x => Modes.Name(x), StringComparer.OrdinalIgnoreCase); var kept = new List<string>();
                foreach (var d in st.dirs.Where(d => d != KEEP).Concat(games.Keys).Concat(games.Keys.Select(x => Path.GetDirectoryName(x) + "\\Pak")).Concat(games.Keys.Select(Path.GetDirectoryName)).Concat(new[] { "remaster\\backup_pannello", "remaster" }).Distinct(StringComparer.OrdinalIgnoreCase).OrderByDescending(d => d.Length))
                    if (Directory.Exists(G(d)))
                    {
                        var left = Left(G(d));
                        if (left.Count == 0) Util.DeleteDir(G(d), false);
                        else if (games.ContainsKey(d)) { kept.Add(games[d]); Log("kept: the games of " + games[d] + ", " + left.Count + " files"); }
                        else if (st.dirs.Contains(d) && !left.All(x => games.Keys.Any(g => G(g).StartsWith(x, StringComparison.OrdinalIgnoreCase)))) { Notes.Add("left|" + G(d)); Log("left alone, not from this program: files in " + d); }
                    }
                if (kept.Count > 0) Notes.Add("left_saves|" + string.Join(", ", games.Values.Where(kept.Contains)));
                foreach (var d in new[] { Keep(""), Fresh("") }) Util.DeleteDir(d, true);
                Die("almost"); Util.Delete(Diary); Die("no-diary"); st = null; Leftover(); Fallen();          // the diary goes last: until then a removal can be finished
                Log("removed, " + check.Count + " files as they were");
            }
        }

        // A mode with the mods of others began with copies of the games of its twin: those that are still the same as the originals go with it, nothing is lost.
        void Twice(string mode)
        {
            string here = G(Modes.Folder(mode) + "\\save"), there = G(mode == Modes.Own ? "save" : Nuova.Folder + "\\save"); if (!Directory.Exists(here) || Util.IsLink(here)) return;
            foreach (var f in new DirectoryInfo(here).GetFiles()) { var o = new FileInfo(Path.Combine(there, f.Name)); if (o.Exists && o.Length == f.Length && Util.ShaFile(o.FullName) == Util.ShaFile(f.FullName)) { Util.Normal(f.FullName); Util.Delete(f.FullName); } }
        }

        // ------------------------------------------------------------------ the player's choices outlive the mod

        string ChoicesFile(string rel) { return Path.Combine(ChoicesDir, Util.Sha(Encoding.UTF8.GetBytes(Game.ToLowerInvariant())).Substring(0, 12) + "-" + Path.GetFileName(rel)); }

        static bool Tests(string[] x) { return x[0].Equals("Debug", StringComparison.OrdinalIgnoreCase) || x[0] == "motore" && (x[1] == "mod" || x[1] == "pacchetti") || x[0] == "Game" && x[1] == "Language"; }      // for looking into the engine, or of files that go with the mod: not a choice
        void Remember()
        {
            foreach (var e in st.files.Where(e => e.kind == "ini" && File.Exists(G(e.path))))
                try
                {
                    string start = Ini.Latin.GetString(Util.Read(Fresh(e.path))), kept = "";
                    foreach (var x in Ini.All(Ini.Latin.GetString(Util.Read(G(e.path))))) if (!Tests(x) && Ini.Get(start, x[0], x[1]) != x[2]) kept = Ini.Set(kept, x[0], x[1], x[2]);
                    if (kept != "") Util.WriteAll(ChoicesFile(e.path), Ini.Latin.GetBytes(kept)); else if (File.Exists(ChoicesFile(e.path))) Util.Delete(ChoicesFile(e.path));
                }
                catch (Exception x) { Log("choices not kept: " + x.Message); }
        }

        string Choices(string rel, string text, string[][] force)
        {
            string f = ChoicesFile(rel); if (!File.Exists(f)) return text;
            foreach (var x in Ini.All(Ini.Latin.GetString(Util.Read(f))))
                if (!Tests(x) && !force.Any(y => Same(y, x)) && Ini.Get(text, x[0], x[1]) != x[2]) text = Ini.Set(text, x[0], x[1], x[2]);
            Log("the choices of the last time are back in " + rel); return text;
        }

        void ReadMe()
        {
            Util.WriteAll(Path.Combine(Game, KEEP, "READ ME.txt"), Encoding.UTF8.GetBytes(
                "Sacra Ancaria keeps here the files it replaced and the list of what it added.\r\nDo not delete this folder: the launcher needs it to put your game back as it was.\r\n\r\n" +
                "Sacra Ancaria tiene qui i file che ha sostituito e l'elenco di quelli aggiunti.\r\nNon cancellare questa cartella: serve al launcher per rimettere il gioco com'era.\r\n"));
        }

        class Lock : IDisposable { public Mutex M; public void Dispose() { M.ReleaseMutex(); M.Dispose(); } }
        internal IDisposable Alone()
        {
            var m = new Mutex(false, "Local\\SacraAncaria-" + Util.Sha(Encoding.UTF8.GetBytes(Game.ToLowerInvariant())).Substring(0, 16));
            bool got; try { got = m.WaitOne(0); } catch (AbandonedMutexException) { got = true; }
            if (!got) { m.Dispose(); throw new SetupError("twice"); }
            return new Lock { M = m };
        }
    }
}
