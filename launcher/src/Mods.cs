// Sacra Ancaria launcher. Copyright (C) 2026 Bardur. GPL-3.0-or-later, see LICENSE.
// The mods of other people. Which ones are in the game: somebody else's graphics, other programs, packs, loose files, files of the game that changed,
// the mods of Sacred Gear. Switching them off and on, and putting one in from a file (Parcel.cs). The files of the game never change: a mod that adds
// files has them where the game looks for them while it is on, and in remaster\mod\NAME while it is off; what takes the place of a file of the game
// stays in that folder, and version.dll hands it to the game ([motore] mod=NAME|NAME). mods.json, written before each step, says how things must be:
// after a stop in the middle, Settle makes them so.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Web.Script.Serialization;

namespace SacraAncaria
{
    public class ModFile { public string path, sha; }                          // the path in the folder of the game
    public class Mod
    {
        public string id, name, by = "", kind; public bool on, added; public List<ModFile> files = new List<ModFile>();      // added: put in from here
        [ScriptIgnore] public string Note = ""; [ScriptIgnore] public bool Fixed, Amber;      // Fixed: there is no switch for it, only the line that says why
    }

    public static class Mods
    {
        public const string Folder = "remaster\\mod"; const string Settings = "remaster\\sacred_motore.ini";

        // ------------------------------------------------------------------ what the game is made of when nobody touched it (strumenti\fai_voci.py)

        public class Original { public long Size; public string Sha; }
        static HashSet<string> pictures, models; static Dictionary<string, Original> originals; static HashSet<string> prints; static readonly object one = new object();
        public static string Test;                                             // only for the tests: another list of the original files
        static void Lists()
        {
            lock (one)
            {
                if (originals != null) return; var o = new Dictionary<string, Original>(StringComparer.OrdinalIgnoreCase);
                foreach (var r in (Test ?? Manifest.Text("originals.txt")).Split('\n')) { var x = r.Trim().Split('|'); if (x.Length == 3) o[x[0]] = new Original { Size = long.Parse(x[1]), Sha = x[2] }; }
                using (var s = typeof(Mods).Assembly.GetManifestResourceStream("entries.bin"))
                {
                    s.Position = 2; var m = new MemoryStream(); using (var z = new DeflateStream(s, CompressionMode.Decompress)) z.CopyTo(m);          // after the two bytes of zlib comes plain deflate
                    var b = m.ToArray(); int t = BitConverter.ToInt32(b, 0), end = Array.IndexOf(b, (byte)0, 8); var n = Ini.Latin.GetString(b, 8, end - 8).Split('\n');
                    pictures = new HashSet<string>(n.Take(t).Where(x => x != "")); models = new HashSet<string>(n.Skip(t)); prints = new HashSet<string>(Enumerable.Range(0, t).Select(i => n[i] + "|" + BitConverter.ToUInt32(b, end + 1 + 4 * i).ToString("x8")));
                }
                originals = o;
            }
        }
        public static Original Known(string path) { Lists(); Original o; return originals.TryGetValue(path, out o) ? o : null; }
        public static List<string> Called(string file) { Lists(); return originals.Keys.Where(k => Path.GetFileName(k).Equals(file, StringComparison.OrdinalIgnoreCase)).ToList(); }
        public static bool Loose(string file) { Lists(); file = file.ToUpperInvariant(); return pictures.Contains(file) || models.Contains(file); }
        public static readonly Regex Pack = new Regex(@"^(texture|models|items)\d\d\.pak$", RegexOptions.IgnoreCase);

        // A file the game has no original of goes where the game looks for it; the others stay in the folder of their mod.
        public static bool Extra(string path)
        {
            string n = Path.GetFileName(path), d = Path.GetDirectoryName(path); if (path.StartsWith("mods\\", StringComparison.OrdinalIgnoreCase) || d == "") return true;
            return d.Equals("pak", StringComparison.OrdinalIgnoreCase) && Known(path) == null && (Loose(n) || Pack.IsMatch(n));
        }
        static readonly Regex Law = new Regex(@"^(bin\\|scripts\\|pak\\(items|creature|weapon))", RegexOptions.IgnoreCase);       // not only the look of the game
        public static string KindOf(IEnumerable<string> paths) { return paths.Any(p => p.StartsWith("mods\\", StringComparison.OrdinalIgnoreCase)) ? "gear" : paths.Any(p => Law.IsMatch(p)) ? "rules" : "look"; }

        // Whom or what a picture or a model dresses, by the names the makers of the game gave them.
        static readonly string[][] Subjects = {
            new[]{"seraphim","^(HOLO)?SERA"}, new[]{"gladiator","^GLAD"}, new[]{"mage","^(MAGE|MAGICIAN)"}, new[]{"darkelf","^(DELVE|DARKELVE|DUNKELELVE)(?!NPC)"}, new[]{"woodelf","^(ELVE(?!STRAUCH)|WALDELF|AMAZ)"},
            new[]{"vampiress","^VLADY(?!NPC)"}, new[]{"dwarf","^(DWARF|ZWERG)"}, new[]{"daemon","^DAEM(?!ONENF)"}, new[]{"horse","^(HORSE|BRIDLE|SADDLE)"}, new[]{"screen","^(GUI|UI|UW|FONT|MOUSE|LOGO|MINIMAP|FOGOFWAR|IKONE)"},
            new[]{"weapons","^([WSH][_\\d]|(GREAT|DARK|GOD|KRIEGS)?(SWORD|AXE|BOW|ARROW|HAMMER|SHIELD|WEAPON|KEULE|MAGIERSTAB|PISTOL|MUSKET|RUNESHIELD))"}, new[]{"world","^(ISO|MIX|MINIOBJ|CAUST|DOOR|[A-G]_(WATER|LAVA))"} };
        static string Subject(string file) { file = file.ToUpperInvariant(); var s = Subjects.FirstOrDefault(x => Regex.IsMatch(file, x[1])); return s == null ? "other" : s[0]; }
        static string Subjects_(IEnumerable<string> files) { return string.Join(", ", files.GroupBy(Subject).OrderByDescending(g => g.Count()).Take(3).Select(g => Texts.T("mo_" + g.Key))); }

        // ------------------------------------------------------------------ packs of pictures

        // 256 bytes (the second number is how many), the list (kind, place, size; the first entry is empty), then each picture: 80 bytes that begin with its name, and its data.
        class Picture { public uint Kind, At, Size; public string Name; }
        static List<Picture> Index(BinaryReader r)
        {
            var l = new List<Picture>(); long end = r.BaseStream.Length; r.BaseStream.Position = 0; var h = r.ReadBytes(256); int n = h.Length < 256 ? 0 : BitConverter.ToInt32(h, 4); if (n <= 0 || n > 100000 || 256 + 12L * n > end) return l;
            var x = r.ReadBytes(12 * n); for (int i = 1; i < n; i++) { var p = new Picture { Kind = BitConverter.ToUInt32(x, 12 * i), At = BitConverter.ToUInt32(x, 12 * i + 4), Size = BitConverter.ToUInt32(x, 12 * i + 8) }; if (p.At >= 256 && p.At + 80L <= end) l.Add(p); }
            foreach (var p in l) { r.BaseStream.Position = p.At; p.Name = Ini.Latin.GetString(r.ReadBytes(32)).Split('\0')[0].ToUpperInvariant(); } l.RemoveAll(p => p.Name == ""); return l;
        }
        static T Pictures<T>(string pack, int buffer, Func<BinaryReader, List<Picture>, T> job) { using (var f = Util.Open(pack, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete, buffer)) using (var r = new BinaryReader(f)) return job(r, Index(r)); }
        static List<string> Names(string pack) { return Pictures(pack, 1 << 12, (r, l) => l.Select(p => p.Name).ToList()); }

        [DllImport("ntdll.dll")] static extern uint RtlComputeCrc32(uint start, byte[] data, int size);
        // The ones that are not as the game has them.
        static List<Picture> Foreign(BinaryReader r, List<Picture> l, CancellationToken stop)
        {
            Lists(); return l.OrderBy(p => p.At).Where(p => { stop.ThrowIfCancellationRequested(); r.BaseStream.Position = p.At + 80; var b = r.ReadBytes((int)Math.Min(p.Size, 64 << 20)); return !prints.Contains(p.Name + "|" + RtlComputeCrc32(0, b, b.Length).ToString("x8")); }).ToList();
        }

        // The packs of pictures that came with the game. A mod that brings one of them with something changed needs only that, in a pack of its own: the game takes what comes last. False: nothing in it is changed.
        static readonly string[] Packs = { "pak\\texture.pak", "pak\\texture03.pak" };
        public static bool Stock(string path) { return Packs.Contains(path, StringComparer.OrdinalIgnoreCase); }
        public static bool Strip(string pack, CancellationToken stop)
        {
            string made = pack + ".sa-tmp"; bool all = false;
            int n = Pictures(pack, 1 << 20, (r, l) =>
            {
                var some = Foreign(r, l, stop); if (some.Count == 0 || (all = some.Count == l.Count)) return some.Count; r.BaseStream.Position = 0; var h = r.ReadBytes(256); BitConverter.GetBytes(some.Count + 1).CopyTo(h, 4);
                using (var o = new BinaryWriter(Util.Open(made, FileMode.Create, FileAccess.Write, FileShare.Read)))
                {
                    long at = 256 + 12 * (some.Count + 1) + 80; o.Write(h); o.Write(new byte[12]); foreach (var p in some) { o.Write(p.Kind); o.Write((uint)at); o.Write(p.Size); at += 80 + p.Size; }
                    o.Write(new byte[80]); foreach (var p in some) { stop.ThrowIfCancellationRequested(); r.BaseStream.Position = p.At; o.Write(r.ReadBytes(80 + (int)p.Size)); }
                }
                return some.Count;
            });
            if (n > 0 && !all) Util.Replace(made, pack); return n > 0;
        }

        // Somebody changed one of them by hand: the engine (someoneElses in texture_stream.cpp) finds in remaster\mod\NAME.txt which pictures are not the game's, and Sacra Ancaria's do not go over those.
        // The first line says which file the list was made from. If most of the pack differs it is not a mod: it is another edition of the game.
        static string Marks(string game, string path) { return Path.Combine(game, Folder, Path.GetFileName(path) + ".txt"); }
        public static void Mark(string game, Action<string> log)
        {
            foreach (var path in Packs)
            {
                string list = Marks(game, path); var f = new FileInfo(Path.Combine(game, path)); var o = Known(path); if (!f.Exists || o == null || AsItCame(f, o)) { if (File.Exists(list)) lock (one) Unmark(game, path); continue; }
                string first = "# " + f.Length + " " + f.LastWriteTimeUtc.Ticks; if (File.Exists(list) && Ini.Latin.GetString(Util.Read(list)).StartsWith(first + "\r\n")) continue;
                int all = 0; var l = Pictures(f.FullName, 1 << 20, (r, x) => { all = x.Count; return Foreign(r, x, CancellationToken.None).Select(p => p.Name).Distinct().ToList(); }); bool edition = l.Count * 10 > all * 3 && all > 100;
                log(path + ": " + l.Count + " pictures of " + all + " are not the game's" + (edition ? ", another edition" : "")); if (edition) l.Clear();
                lock (one) if (Serves(game)) Util.WriteAll(list, Ini.Latin.GetBytes(first + "\r\n" + string.Concat(l.Select(n => n + "\r\n"))));
            }
        }
        static void Unmark(string game, string path) { if (File.Exists(Marks(game, path))) Util.Delete(Marks(game, path)); Tidy(game); }

        // ------------------------------------------------------------------ the list of what was switched off or added

        static string List(string game) { return Path.Combine(game, Folder, "mods.json"); }
        public static List<Mod> Load(string game)
        {
            string f = List(game); if (!File.Exists(f)) return new List<Mod>();
            List<Mod> l = null; try { l = Util.Json().Deserialize<List<Mod>>(Util.Text(f)); } catch (ArgumentException) { } catch (InvalidOperationException) { }
            if (l == null || l.Any(m => m == null || !Name.IsMatch(m.id ?? "") || m.files == null || m.files.Any(x => !Inside(x.path)))) throw new SetupError("diary", f); return l;
        }
        static readonly Regex Name = new Regex("^[a-z0-9_]{1,40}$");
        public static bool Inside(string path) { return !string.IsNullOrEmpty(path) && !Path.IsPathRooted(path) && !path.Contains(":") && !path.Split('\\', '/').Any(x => x == ".." || x == "." || x == ""); }
        static void Save(string game, List<Mod> l)
        {
            if (l.Count > 0) Util.WriteAll(List(game), Encoding.UTF8.GetBytes(Util.Json().Serialize(l)));
            else { if (File.Exists(List(game))) Util.Delete(List(game)); Empty(Path.Combine(game, Folder)); }
        }
        static void Empty(string dir) { if (Directory.Exists(dir) && !Util.IsLink(dir)) { foreach (var d in Directory.GetDirectories(dir)) Empty(d); if (!Directory.EnumerateFileSystemEntries(dir).Any()) Util.DeleteDir(dir, false); } }

        public static void Tidy(string game) { Empty(Path.Combine(game, Folder)); }

        // For version.dll, which reads it at the start of the game: the mods that are on and have files in the place of the game's, and their packs of
        // pictures in the order they were switched on. Of two packs with the same picture the game takes the one that comes last.
        static void Tell(string game, List<Mod> l)
        {
            string f = Path.Combine(game, Settings); if (!File.Exists(f)) return; string t = Ini.Latin.GetString(Util.Read(f)), was = t;
            Action<string, IEnumerable<string>> say = (key, what) => { string now = string.Join("|", what); if (now != (Ini.Get(t, "motore", key) ?? "")) t = Ini.Set(t, "motore", key, now); };
            say("mod", l.Where(m => m.on && m.files.Any(x => !Extra(x.path))).Select(m => m.id)); say("pacchetti", l.Where(m => m.on).SelectMany(Mine).Select(x => Path.GetFileName(x.path).ToLowerInvariant())); if (t != was) Util.WriteAll(f, Ini.Latin.GetBytes(t));
        }
        static IEnumerable<ModFile> Mine(Mod m) { return m.files.Where(x => Regex.IsMatch(x.path, @"^pak\\texture\d\d\.pak$", RegexOptions.IgnoreCase) && Extra(x.path)); }
        // The pictures in the packs of a mod, and those that lie loose.
        static HashSet<string> Packed(string game, Mod m) { var l = new HashSet<string>(); foreach (var x in Mine(m)) { string f = Path.Combine(game, x.path); if (!File.Exists(f)) f = Path.Combine(game, Folder, m.id, x.path); if (File.Exists(f)) l.UnionWith(Names(f)); } return l; }
        static HashSet<string> Bare(Mod m) { return new HashSet<string>(m.files.Select(x => Path.GetFileName(x.path).ToUpperInvariant()).Where(Loose)); }

        // Would `new_` hide this one, or this one hide it? A loose picture wins over those in the packs, and of the packs the last one. A few pictures in common are no reason to do without a mod: half of them are.
        static bool Clash(string game, HashSet<string> bare, HashSet<string> packed, Mod old)
        {
            if (bare.Count + packed.Count == 0) return false; var his = Bare(old); int both = his.Count(packed.Contains); if (both > 0 && (both * 2 >= his.Count || both * 2 >= packed.Count)) return true;
            his = Packed(game, old); both = his.Count(n => packed.Contains(n) || bare.Contains(n)); return both > 0 && both * 2 >= his.Count;
        }
        public static bool Serves(string game) { try { return Ini.Latin.GetString(Util.Read(Path.Combine(game, "version.dll"))).Contains("remaster\\mod"); } catch (IOException) { return false; } }

        // The files of a mod where they belong: in the game while it is on, in its folder while it is off. Done twice it changes nothing more.
        // Two versions of one mod have files in common. While the new one is on, what lies in the game is the new one's: the old one, which is off, leaves it there.
        static void Put(string game, Mod m, List<Mod> all, Action<string> log)
        {
            foreach (var x in m.files.Where(x => Extra(x.path)))
            {
                string there = Path.Combine(game, x.path), here = Path.Combine(game, Folder, m.id, x.path), from = m.on ? here : there, to = m.on ? there : here;
                if (!File.Exists(from) || !m.on && all.Any(o => o != m && o.on && o.files.Any(y => Same(x, y)) && !File.Exists(Path.Combine(game, Folder, o.id, x.path)))) continue;
                if (!m.on && Util.ShaFile(from) != x.sha) { log("not moved, it changed: " + x.path); continue; }
                Directory.CreateDirectory(Path.GetDirectoryName(to));
                if (File.Exists(to)) { if (Util.ShaFile(to) == x.sha) { Util.Normal(from); Util.Delete(from); } else log("not moved, another one is there: " + x.path); continue; }
                Util.Move(from, to);
            }
            if (m.on) Empty(Path.Combine(game, Folder, m.id)); else foreach (var d in m.files.Select(x => Gear.Dir(x.path)).Where(d => d != null).Distinct()) Empty(Path.Combine(game, "mods", d));
        }
        // What was only put back leaves the list when all of it is in its place: it is simply in the game again.
        static void Close(string game, List<Mod> l)
        {
            foreach (var m in l.Where(m => m.on && !m.added && m.files.Any(x => File.Exists(Path.Combine(game, Folder, m.id, x.path))))) m.on = false;
            l.RemoveAll(m => m.on && !m.added); Save(game, l); Tell(game, l);
        }
        // Up to 0.9.4.1 the old version of a mod, off, took from the game the files it had in common with the new one: the one that is on gets them back from there.
        static void GiveBack(string game, List<Mod> l, Action<string> log)
        {
            foreach (var m in l.Where(m => m.on)) foreach (var x in m.files.Where(x => Extra(x.path)))
            {
                string there = Path.Combine(game, x.path); if (File.Exists(there) || File.Exists(Path.Combine(game, Folder, m.id, x.path))) continue;
                string twin = l.Where(o => !o.on).SelectMany(o => o.files.Where(y => Same(x, y) && y.sha == x.sha).Select(y => Path.Combine(game, Folder, o.id, y.path))).FirstOrDefault(File.Exists);
                if (twin == null || Util.ShaFile(twin) != x.sha) continue; Directory.CreateDirectory(Path.GetDirectoryName(there)); Util.Copy(twin, there); log("given back to " + m.id + ": " + x.path);
            }
        }
        // What a stop in the middle left undone. NAME.new is a mod that was being copied here.
        public static void Settle(string game, Action<string> log)
        {
            lock (one)
            {
                string root = Path.Combine(game, Folder); if (!Directory.Exists(root) || Util.IsLink(root)) return; var l = Load(game);
                foreach (var d in Directory.GetDirectories(root, "*.new")) { string to = d.Substring(0, d.Length - 4); if (l.Any(m => m.id == Path.GetFileName(to)) && !Directory.Exists(to)) Util.Patient(() => Directory.Move(d, to)); else Util.DeleteDir(d, true); }
                foreach (var m in l.OrderBy(m => m.on ? 1 : 0)) Put(game, m, l, log); GiveBack(game, l, log); Close(game, l);
            }
        }

        // ------------------------------------------------------------------ what is in the game

        public static List<Mod> In(string game, Engine e, Action<string> log)
        {
            Lists(); var l = new List<Mod>(); List<Mod> known = Load(game);
            Action<string, Action> each = (what, job) => { try { job(); } catch (Exception x) { log("mods, " + what + ": " + x.Message); } };
            each("graphics", () => l.AddRange(Graphics(game, e, known))); each("programs", () => l.AddRange(Programs(game))); each("gear", () => l.AddRange(Gear.In(game, known)));
            each("files", () => l.AddRange(Files(game, known))); each("changed", () => { var c = Changed(game); if (c.Count > 0) l.Add(new Mod { id = "changed", kind = "changed", name = Texts.T("m_changed_t"), Note = Texts.T("m_changed", Few(c.Select(Path.GetFileName))), on = true, Fixed = true }); });
            foreach (var m in known.Where(m => m.kind != "gear")) { m.Note = Say(game, m); l.Add(m); }
            var order = new[] { "look", "rules", "gear", "exe", "gfx", "changed" }; return l.OrderBy(m => m.added ? 0 : 1).ThenBy(m => Array.IndexOf(order, m.kind)).ThenBy(m => m.name, StringComparer.CurrentCultureIgnoreCase).ToList();
        }
        static string Few(IEnumerable<string> l) { var x = l.Distinct().ToList(); return string.Join(", ", x.Take(4)) + (x.Count > 4 ? "…" : ""); }
        static readonly Regex Sound = new Regex(@"^(mp3\\|pak\\(sound|snd))", RegexOptions.IgnoreCase);
        static string Look(string who, int files) { return who != "" ? Texts.T("m_look_of", who) : Texts.T(files == 1 ? "m_look1" : "m_look", files); }
        static string Say(string game, Mod m)
        {
            if (m.kind == "gfx") return Texts.T("m_gfx"); bool hidden = !Modes.Four(game) && m.files.Any(x => !Extra(x.path) && File.Exists(Path.Combine(game, Nuova.Folder, x.path)));      // up to 0.9.4.1 the ones of Nuova Ancaria came first
            if (m.kind == "rules") return Texts.T(hidden ? "m_rules2" : "m_rules"); if (m.files.All(x => Sound.IsMatch(x.path))) return Texts.T("m_sound");
            var n = m.files.Select(x => Path.GetFileName(x.path)).ToList(); if (!m.added) return Look("", n.Count);
            return Look(Subjects_(n.Where(Loose).Concat(Packed(game, m))), n.Count) + (hidden ? " " + Texts.T("m_vanilla") : "");
        }

        // A library in the folder of the game with the name of one of Windows: the game takes this one.
        static readonly string[] Windows = { "ddraw.dll", "d3dimm.dll", "d3d8.dll", "d3d9.dll", "d3d11.dll", "d3d12.dll", "dxgi.dll", "opengl32.dll", "dsound.dll", "dinput.dll", "dinput8.dll", "winmm.dll", "version.dll" };
        static IEnumerable<Mod> Graphics(string game, Engine e, List<Mod> known)
        {
            var l = new List<Mod>(); string kept = Path.Combine(game, Engine.KEEP, "old");
            Action<string, bool> look = (f, on) =>
            {
                string name, by; Who(f, out name, out by); var m = l.Find(x => x.name == name && x.on == on); if (name == "Sacred Gear") return;
                if (m == null) l.Add(m = new Mod { id = "gfx_" + Slug(name), kind = "gfx", name = name, by = by, on = on, Fixed = !on, Amber = !on, Note = Texts.T(on ? "m_gfx" : "m_gfx_off") });
                m.files.Add(new ModFile { path = Path.GetFileName(f) });
            };
            foreach (var n in Windows.Concat(Directory.GetFiles(game, "*.asi").Select(Path.GetFileName).Where(x => !x.StartsWith("mss", StringComparison.OrdinalIgnoreCase))))      // the mss ones play the music, they come with the game
            {
                string f = Path.Combine(game, n); bool ours = n == "ddraw.dll" || n == "version.dll";
                if (File.Exists(f) && !(ours && e != null && (e.ByHand || e.Current != null && e.Current.Find(n) != null))) look(f, true);
                if (ours && File.Exists(Path.Combine(kept, n))) look(Path.Combine(kept, n), false);
            }
            return l;
        }
        static void Who(string f, out string name, out string by)
        {
            var v = FileVersionInfo.GetVersionInfo(f); string p = (v.ProductName ?? "").Trim(), d = (v.FileDescription ?? "").Trim(), c = (v.CompanyName ?? "").Trim(), dir = Path.GetDirectoryName(f);
            if (p == "dgVoodoo") { name = "dgVoodoo 2"; by = "Dege"; } else if (p == "ReShade") { name = p; by = "crosire"; } else if (p == "SacredBild" || p == "Sacred Gear") { name = p; by = "kirides"; }
            else if (p == "ddraw" && c == "ddraw") { name = "Ancaria Reforged"; by = "jotatwister"; }
            else { name = p != "" && p.Length < 40 ? p : d != "" && d.Length < 40 ? d : Path.GetFileName(f); by = c != p && c.Length < 40 ? c : ""; }
        }

        // Another program made from the game's: it calls the same library for the models.
        static readonly HashSet<string> Given = new HashSet<string>(StringComparer.OrdinalIgnoreCase) { "Sacred.exe", Engine.Copy, "Testapp.exe", "GameServer.exe", "Config.exe", "wmfdist.exe" };
        static IEnumerable<Mod> Programs(string game)
        {
            foreach (var f in Directory.GetFiles(game, "*.exe").Where(f => !Given.Contains(Path.GetFileName(f)) && new FileInfo(f).Length > 4 << 20))
            {
                if (Ini.Latin.GetString(Util.Read(f)).IndexOf("granny.dll", StringComparison.OrdinalIgnoreCase) < 0) continue; string n = Path.GetFileName(f), name = Regex.IsMatch(n, "reborn", RegexOptions.IgnoreCase) ? "ReBorn" : Path.GetFileNameWithoutExtension(n);
                yield return new Mod { id = "exe_" + Slug(name), kind = "exe", name = name, on = true, Fixed = true, Note = Texts.T("m_exe", n) };
            }
        }

        // The loose files, by whom they dress, and the packs that did not come with the game.
        static IEnumerable<Mod> Files(string game, List<Mod> known)
        {
            string pak = Path.Combine(game, "pak"); if (!Directory.Exists(pak)) yield break; var mine = new HashSet<string>(known.Where(m => m.on).SelectMany(m => m.files).Select(x => x.path), StringComparer.OrdinalIgnoreCase);
            var all = Directory.GetFiles(pak).Select(Path.GetFileName).Where(n => Extra("pak\\" + n) && !mine.Contains("pak\\" + n)).OrderBy(n => n, StringComparer.OrdinalIgnoreCase).ToList();
            foreach (var g in all.Where(n => !Pack.IsMatch(n)).GroupBy(Subject)) yield return Found("look_" + g.Key, Texts.T("mo_" + g.Key), g, Look("", g.Count()));
            foreach (var n in all.Where(n => Pack.IsMatch(n)))
            {
                var inside = Names(Path.Combine(pak, n)); string who = Subjects_(inside); yield return Found("pack_" + Slug(Path.GetFileNameWithoutExtension(n)), n.ToUpperInvariant(), new[] { n }, who == "" ? Texts.T("m_pack", inside.Count) : Look(who, 1));
            }
        }
        static Mod Found(string id, string name, IEnumerable<string> files, string note) { return new Mod { id = id, kind = "look", name = name, on = true, Note = note, files = files.Select(n => new ModFile { path = "pak\\" + n }).ToList() }; }

        // Something of other people is on: what the ways to play without mods leave out.
        public static bool Any(string game, Engine e, Action<string> log) { return In(game, e, log).Any(m => m.on && (m.kind == "look" || m.kind == "rules" || m.kind == "gear")); }
        // The file of a mod that is on and takes the place of this one of the game; null: none does. In the order of version.dll: the first one that has it.
        public static string Place(string game, string path)
        {
            foreach (var m in Load(game).Where(m => m.on && m.kind != "gear")) { string f = Path.Combine(game, Folder, m.id, path); if (m.files.Any(x => x.path.Equals(path, StringComparison.OrdinalIgnoreCase)) && File.Exists(f)) return f; }
            return null;
        }
        // The files of the game somebody changed in their place: they are in every way to play, whatever is chosen.
        public static List<string> Altered(string game) { Lists(); return Changed(game).Select(Path.GetFileName).Distinct(StringComparer.OrdinalIgnoreCase).ToList(); }

        // Files of the game that are not as they came. I know one edition only, the one on Steam: if too little of it is here, what differs says nothing.
        static readonly Dictionary<string, string> seen = new Dictionary<string, string>();
        static string Print(FileInfo f)
        {
            string k = f.FullName + "|" + f.Length + "|" + f.LastWriteTimeUtc.Ticks, s; lock (seen) if (seen.TryGetValue(k, out s)) return s; s = Util.ShaFile(f.FullName); lock (seen) seen[k] = s; return s;
        }
        static bool AsItCame(FileInfo f, Original o) { return f.Length == o.Size && (f.Length > 8 << 20 || f.Extension.Equals(".mp3", StringComparison.OrdinalIgnoreCase) || Print(f).StartsWith(o.Sha)); }      // the big ones only by their size: they are slow to read
        static List<string> Changed(string game)
        {
            int same = 0; var l = new List<string>();
            foreach (var o in originals)
            {
                var f = new FileInfo(Path.Combine(game, o.Key)); if (!f.Exists) continue;
                // DefPos.bin of a hero's folder the game writes anew by itself, each time a story begins with that hero: no mod did that.
                if (o.Key.EndsWith("\\defpos.bin", StringComparison.OrdinalIgnoreCase) || AsItCame(f, o.Value)) same++; else l.Add(o.Key);
            }
            return same * 10 < originals.Count * 7 ? new List<string>() : l;
        }

        // ------------------------------------------------------------------ off, on, out

        public static string Slug(string s) { s = Regex.Replace(s.ToLowerInvariant().Normalize(NormalizationForm.FormD), "[^a-z0-9]+", "_").Trim('_'); return s == "" ? "mod" : s.Length > 24 ? s.Substring(0, 24).Trim('_') : s; }
        static string Free(string game, List<Mod> l, string id) { string n = id; for (int i = 2; l.Any(m => m.id == n) || Directory.Exists(Path.Combine(game, Folder, n)); i++) n = id + "_" + i; return n; }
        static bool Same(ModFile a, ModFile b) { return a.path.Equals(b.path, StringComparison.OrdinalIgnoreCase); }

        // The answer: the names of the mods that had to go off, because they change the same files.
        public static List<string> Turn(string game, Mod what, bool on, Action<string> log)
        {
            lock (one)
            {
                var gone = new List<string>(); if (what.kind == "gear") { Gear.Switch(game, what.files, on); log("mod " + what.id + (on ? " on" : " off")); return gone; }
                var l = Load(game); var m = l.Find(x => x.id == what.id);
                if (m == null)
                {
                    if (on || what.Fixed) return gone;
                    m = new Mod { id = Free(game, l, what.id), name = what.name, by = what.by, kind = what.kind, files = Prints(game, what.files) }; l.Add(m);
                }
                Action<Mod> off = o => { o.on = false; Save(game, l); Put(game, o, l, log); gone.Add(o.name); };
                if (on)
                {
                    HashSet<string> bare = Bare(m), packed = Packed(game, m);
                    foreach (var o in l.Where(o => o != m && o.on && (o.files.Any(x => m.files.Any(y => Same(x, y))) || Clash(game, bare, packed, o))).ToList()) off(o);
                    foreach (var o in Files(game, l).Where(o => Clash(game, bare, packed, o)).ToList()) { o.id = Free(game, l, o.id); o.files = Prints(game, o.files); l.Add(o); off(o); }          // put there by hand
                    var loose = m.files.Where(x => Extra(x.path) && File.Exists(Path.Combine(game, x.path)) && Util.ShaFile(Path.Combine(game, x.path)) != x.sha).ToList();      // nobody's: who put them there by hand gets them back
                    if (loose.Count > 0) { var o = new Mod { id = Free(game, l, "look_before"), kind = "look", name = Subjects_(loose.Select(x => Path.GetFileName(x.path))), files = Prints(game, loose) }; l.Add(o); off(o); }
                }
                if (on && !m.on) { l.Remove(m); l.Add(m); } m.on = on; Save(game, l); Put(game, m, l, log); Close(game, l); log("mod " + m.id + (on ? " on" : " off") + (gone.Count > 0 ? ", off: " + string.Join(", ", gone) : "")); return gone;
            }
        }
        static List<ModFile> Prints(string game, IEnumerable<ModFile> files) { return files.Select(x => new ModFile { path = x.path, sha = Util.ShaFile(Path.Combine(game, x.path)) }).ToList(); }

        // A mod put in from here: its files are whole in NAME.new, which becomes its folder; then it is switched on.
        public static List<string> Take(string game, Mod m, Action<string> log)
        {
            lock (one)
            {
                var l = Load(game); m.added = true; m.on = false; l.Add(m); Save(game, l); string d = Path.Combine(game, Folder, m.id); Util.Patient(() => Directory.Move(d + ".new", d));
                if (m.kind != "gear") return Turn(game, m, true, log);
                m.on = true; Save(game, l); Put(game, m, l, log); Gear.Switch(game, m.files, true); log("mod " + m.id + " on"); return new List<string>();
            }
        }
        public static string New(string game, string name) { lock (one) return Free(game, Load(game), Slug(name)); }

        public static void Drop(string game, Mod what, Action<string> log)
        {
            lock (one)
            {
                var l = Load(game); var m = l.Find(x => x.id == what.id && x.added); if (m == null) return;
                m.on = false; Save(game, l); Tell(game, l); Put(game, m, l, log); Clear(game, m); l.Remove(m); Save(game, l); log("mod " + m.id + " gone");
            }
        }
        static void Clear(string game, Mod m)
        {
            string d = Path.Combine(game, Folder, m.id); if (Util.IsLink(d)) return;
            foreach (var x in m.files) { string f = Path.Combine(d, x.path); if (File.Exists(f)) { Util.Normal(f); Util.Delete(f); } } Empty(d);
        }

        // When Sacra Ancaria goes: what was put in from here goes with it, what was switched off is in its place again.
        public static void Undo(string game, Action<string> log)
        {
            lock (one)
            {
                Settle(game, log); foreach (var p in Packs) Unmark(game, p); var l = Load(game); if (l.Count == 0) return; foreach (var m in l) m.on = !m.added; Save(game, l);
                foreach (var m in l.OrderBy(m => m.on ? 1 : 0)) { Put(game, m, l, log); if (m.added) Clear(game, m); }
                l.RemoveAll(m => m.added); Close(game, l); log("the other mods are as they were" + (l.Count > 0 ? ", but not " + string.Join(", ", l.Select(m => m.id)) : ""));
            }
        }
    }

    // The mods of Sacred Gear: a folder each in mods\, with a mod.lua that says who they are. Which ones are on is in mods\gear_mods.json, which is Gear's.
    public static class Gear
    {
        static readonly HashSet<string> First = new HashSet<string> { "sacred-theme", "key-bindings", "better-saveload" };      // the ones Gear starts with when there is no list yet
        static string List(string game) { return Path.Combine(game, "mods\\gear_mods.json"); }
        public static bool There(string game) { return File.Exists(Path.Combine(game, "SacredGear.dll")) || File.Exists(Path.Combine(game, "SacredGear.asi")); }
        public static string Dir(string path) { var p = path.Split('\\'); return p.Length > 2 && p[0].Equals("mods", StringComparison.OrdinalIgnoreCase) ? p[1] : null; }

        // The simple values of the table a mod.lua gives back: only its own, not those of the tables inside it.
        public static Dictionary<string, string> Card(string lua)
        {
            var d = new Dictionary<string, string>(); int depth = 0; string key = null, last = null;
            foreach (Match m in Regex.Matches(lua, @"--\[\[[\s\S]*?\]\]|--[^\n]*|'(?:\\.|[^'\\])*'|""(?:\\.|[^""\\])*""|\[\[[\s\S]*?\]\]|[\w.]+|\S"))
            {
                string v = m.Value; if (v.StartsWith("--")) continue;
                if (v == "{") { depth++; key = null; continue; } if (v == "}") { depth--; key = null; continue; } if (depth != 1) continue;
                if (v == "=" && key == null) { key = last; if (key != null) d[key] = ""; } else if (v == "," || v == ";") key = null; else if (key == null) last = v;
                else if (v != "..") d[key] += v.StartsWith("[[") ? v.Substring(2, v.Length - 4) : v[0] == '\'' || v[0] == '"' ? Regex.Replace(v.Substring(1, v.Length - 2), @"\\(.)", k => k.Groups[1].Value == "n" ? " " : k.Groups[1].Value) : v;
            }
            return d;
        }

        class One { public string Dir, Id, Name, By, About; public bool On; }
        static List<One> All(string game, IDictionary<string, object> list)
        {
            var l = new List<One>(); string root = Path.Combine(game, "mods"); if (!Directory.Exists(root)) return l;
            foreach (var dir in Directory.GetDirectories(root))
            {
                string f = Path.Combine(dir, "mod.lua"), id, v; if (!File.Exists(f) || new FileInfo(f).Length > 1 << 20) continue; var c = Card(Util.Text(f)); if (!c.TryGetValue("id", out id) || id == "") continue;
                object x; bool on; var row = list != null && list.TryGetValue(id, out x) ? x as IDictionary<string, object> : null; Func<string, string> of = k => c.TryGetValue(k, out v) ? Regex.Replace(v, @"\s+", " ").Trim() : "";
                if (row != null && row.TryGetValue("enabled", out x) && x is bool) on = (bool)x; else on = list == null ? First.Contains(id) : of("enabled") != "false";
                l.Add(new One { Dir = Path.GetFileName(dir), Id = id, Name = of("name") == "" ? id : of("name"), By = of("author"), About = of("description"), On = on });
            }
            return l;
        }
        static Dictionary<string, object> Read(string game) { string f = List(game); return File.Exists(f) ? Util.Json().Deserialize<Dictionary<string, object>>(Util.Text(f)) : null; }
        static IDictionary<string, object> Rows(Dictionary<string, object> file) { object x; return file == null ? null : (file.TryGetValue("mods", out x) ? x as IDictionary<string, object> : null) ?? new Dictionary<string, object>(); }
        static string Short(string t) { int p = t.IndexOf(". "); if (p > 0) t = t.Substring(0, p + 1); return t.Length <= 110 ? t : t.Substring(0, Math.Max(60, t.LastIndexOf(' ', 107))) + "…"; }

        public static IEnumerable<Mod> In(string game, List<Mod> known)
        {
            if (!There(game)) return new Mod[0];
            return All(game, Rows(Read(game))).Select(c =>
            {
                var k = known.Find(m => m.kind == "gear" && m.files.Any(x => c.Dir.Equals(Dir(x.path), StringComparison.OrdinalIgnoreCase)));
                return new Mod { id = k != null ? k.id : "gear_" + Mods.Slug(c.Id), kind = "gear", name = c.Name, by = c.By, on = c.On, added = k != null, Note = Short(c.About), files = k != null ? k.files : new List<ModFile> { new ModFile { path = "mods\\" + c.Dir + "\\mod.lua" } } };
            }).ToList();
        }

        // Only the flag changes. The first time every mod gets its own, as Gear would do at its first start: without it, each would follow its own mind.
        public static void Switch(string game, List<ModFile> files, bool on)
        {
            var dirs = new HashSet<string>(files.Select(x => Dir(x.path)).Where(d => d != null), StringComparer.OrdinalIgnoreCase); var file = Read(game); var all = All(game, Rows(file)); var rows = Rows(file) ?? new Dictionary<string, object>();
            bool first = file == null; if (first) file = new Dictionary<string, object> { { "version", 1 } }; file["mods"] = rows;
            foreach (var c in all.Where(c => first || dirs.Contains(c.Dir)))
            {
                object x; var row = rows.TryGetValue(c.Id, out x) ? x as IDictionary<string, object> : null; if (row == null) rows[c.Id] = row = new Dictionary<string, object>(); row["enabled"] = dirs.Contains(c.Dir) ? on : c.On;
            }
            Util.WriteAll(List(game), Encoding.UTF8.GetBytes(Util.Json().Serialize(file)));
        }
    }
}
