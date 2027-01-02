// Sacra Ancaria launcher. Copyright (C) 2026 Bardur. GPL-3.0-or-later, see LICENSE.
// The language of the game. Its texts are scripts\XX\global.res, its speech pak\sound.XX.pak, and [Game] Language in SacredBild.ini says which one is on: the
// engine reads it there, so Settings.cfg, which holds the keys of the game, is never opened. The other languages are files of the game, and we do not give them
// away: whoever wants one downloads the language pack, and only that language is taken out of it. remaster\lingue.json, written before each step, says what was
// put in from here: after a stop in the middle Settle clears what is half done, and when the mod goes nothing of it stays.
using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;

namespace SacraAncaria
{
    public class Tongue { public string Folder, Name; public bool On, Ready, Added, Speaks; }          // Speaks: with voices of its own; without them one hears those of the game

    public static class Languages
    {
        // The folders the game has for them, in the order of Texts.Codes. It knows a few more: who has one of those keeps it, under its own name.
        public static readonly string[] Folders = { "us", "it", "de", "fr", "sp", "pl", "cz", "jp", "pt", "ru" };
        public static readonly string[] Spoken = { "us", "it", "de", "sp" };                         // of the others the pack has only the texts
        public static string Code(string folder) { int i = Array.IndexOf(Folders, folder); return i < 0 ? null : Texts.Codes[i]; }
        public static string Name(string folder) { string c = Code(folder); return c != null ? Texts.Names[Array.IndexOf(Texts.Codes, c)] : folder == "hu" ? "Magyar" : folder == "ru" ? "Русский" : folder.ToUpperInvariant(); }

        static string Text(string l) { return "scripts\\" + l + "\\global.res"; }
        static string Speech(string l) { return "pak\\sound." + l + ".pak"; }
        static string New(string l) { return Nuova.Folder + "\\scripts\\" + l + "\\global.res"; }

        // ------------------------------------------------------------------ the list of what was put in

        public class Put { public string path, sha, from; public long size, when; }                    // from: what a text of Sacra Ancaria was made of
        public class Added { public string lang; public bool whole; public List<Put> files = new List<Put>(); public Put Find(string path) { return files.Find(p => p.path == path); } }
        // chosen: only if it is not the game's own; due: chosen too, but perhaps not yet written in the settings; dirs: folders made here
        public class Book { public string chosen, due; public List<Added> langs = new List<Added>(); public List<string> dirs = new List<string>(); }
        const string List = "remaster\\lingue.json"; static readonly object one = new object();

        static Book Load(string game)
        {
            string f = Path.Combine(game, List); Book b = null; if (File.Exists(f)) try { b = Util.Json().Deserialize<Book>(Util.Text(f)); } catch (ArgumentException) { } catch (InvalidOperationException) { }
            if (b == null || b.langs == null || b.dirs == null) return new Book(); b.dirs.RemoveAll(d => !Mods.Inside(d));
            b.langs.RemoveAll(x => x == null || !Regex.IsMatch(x.lang ?? "", "^[a-z]{2}$") || x.files == null || x.files.Any(p => p == null || !new[] { Text(x.lang), Speech(x.lang), New(x.lang) }.Contains(p.path))); return b;
        }
        static void Save(string game, Book b)
        {
            string f = Path.Combine(game, List); if (b.chosen != null || b.due != null || b.langs.Count > 0 || b.dirs.Count > 0) Util.WriteAll(f, Encoding.UTF8.GetBytes(Util.Json().Serialize(b))); else if (File.Exists(f)) Util.Delete(f);
        }

        // The languages whose text for Sacra Ancaria is made here: the installer leaves them alone, or a new language would have it build everything again.
        public static HashSet<string> Dressed(string game) { return new HashSet<string>(Load(game).langs.Where(x => x.Find(New(x.lang)) != null).Select(x => x.lang), StringComparer.OrdinalIgnoreCase); }

        // ------------------------------------------------------------------ what is there

        static bool Has(string game, string l) { var f = new FileInfo(Path.Combine(game, Text(l))); return f.Exists && f.Length > 20; }

        // The one the game has by itself, also while another one is on. The engine writes it in its log at every start; before the first one it is the only one that
        // nobody added, or the one of this edition of the program.
        static readonly Regex Said = new Regex(@"Language: (?:([A-Z]{2}) \(settings\.cfg|settings\.cfg has LANGUAGE [^\r\n]*the game uses ([A-Z]{2}))");
        public static string Own(Engine e)
        {
            var b = Load(e.Game); string dir = Path.Combine(e.Game, "scripts"); var there = new List<string>();
            if (Directory.Exists(dir)) there.AddRange(Directory.GetDirectories(dir).Select(d => Path.GetFileName(d).ToLowerInvariant()).Where(l => l.Length == 2 && Has(e.Game, l) && !b.langs.Any(x => x.lang == l && x.Find(Text(l)) != null)));
            foreach (var n in new[] { "SacredBild.log", "SacredBild.prev.log" })
                try
                {
                    string f = Path.Combine(e.Game, n); if (!File.Exists(f)) continue; var t = new byte[1 << 20]; int k; using (var s = new FileStream(f, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete)) k = Util.Fill(s, t, t.Length);
                    var m = Said.Match(Ini.Latin.GetString(t, 0, k)); string l = (m.Groups[1].Value + m.Groups[2].Value).ToLowerInvariant(); if (there.Contains(l)) return l;
                }
                catch (IOException) { } catch (UnauthorizedAccessException) { }
            if (there.Count == 1) return there[0]; var exe = e.Exe(); string made = exe != null && exe.name.Contains("German") ? "de" : "us"; return there.Count == 0 || there.Contains(made) ? made : there[0];
        }

        static string Written(string game) { string f = Path.Combine(game, "SacredBild.ini"); return File.Exists(f) ? (Ini.Get(Ini.Latin.GetString(Util.Read(f)), "Game", "Language") ?? "").ToLowerInvariant() : ""; }
        static void Write(string game, string l)
        {
            string f = Path.Combine(game, "SacredBild.ini"); if (l == Written(game) || !File.Exists(f)) return; Util.WriteAll(f, Ini.Latin.GetBytes(Ini.Set(Ini.Latin.GetString(Util.Read(f)), "Game", "Language", l.ToUpperInvariant())));
        }
        // What is written counts only if its texts are there: the engine thinks so too.
        public static string Now(Engine e, string own) { string l = Written(e.Game); return l != "" && Has(e.Game, l) ? l : own; }

        // All that can be chosen, those that still need the pack too.
        public static List<Tongue> All(Engine e)
        {
            string own = Own(e), now = Now(e, own); var b = Load(e.Game); long n = Count(e.Game, "pak\\sound.pak");
            return Folders.Concat(new[] { own, now }.Where(l => !Folders.Contains(l)).Distinct()).Select(l => new Tongue { Folder = l, Name = Name(l), On = l == now, Ready = l == own || Has(e.Game, l), Added = b.langs.Any(x => x.lang == l && x.Find(Text(l)) != null), Speaks = l == own || Fits(Count(e.Game, Speech(l)), n) }).ToList();
        }

        // An engine from before does not know the line in the settings.
        public static bool Serves(string game)
        {
            string f = Path.Combine(game, "ddraw.dll"); if (!File.Exists(f)) f += Engine.OFF; try { return File.Exists(f) && Ini.Latin.GetString(Util.Read(f)).Contains("[Game] Language"); } catch (IOException) { return false; }
        }

        // A file of sounds: «SND», then how many. The game asks for them by number, so the voices of another language are good only if they are as many as its own.
        public static long Count(Stream s) { var h = new byte[8]; return Util.Fill(s, h, 8) == 8 && h[0] == 'S' && h[1] == 'N' && h[2] == 'D' ? BitConverter.ToUInt32(h, 4) : -1; }
        static long Count(string game, string rel) { string f = Path.Combine(game, rel); if (!File.Exists(f)) return -1; using (var s = Util.Open(f, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete, 4096)) return Count(s); }
        static bool Fits(long n, long own) { return n >= 0 && (own < 0 || n == own); }

        // The numbers of the texts in a global.res, looked at as the engine does: how many, in order, each text inside the file; the same number twice is fine, the
        // Portuguese of the pack has one. Null: it is something else, or damaged.
        public static HashSet<uint> Numbers(byte[] b)
        {
            uint n = b.Length < 4 ? 0 : BitConverter.ToUInt32(b, 0), last = 0; if (n == 0 || n > (b.Length - 4) / 16) return null; var l = new HashSet<uint>();
            for (int i = 0; i < n; i++) { uint id = BitConverter.ToUInt32(b, 4 + 16 * i); if (id < last || 4L + BitConverter.ToUInt32(b, 8 + 16 * i) + BitConverter.ToUInt32(b, 16 + 16 * i) > b.Length) return null; l.Add(last = id); }
            return l;
        }

        // ------------------------------------------------------------------ choosing one

        public static void Choose(Engine e, string l) { using (Ready(e)) lock (one) On(e, Load(e.Game), l); }

        // Written out for the language of the game too: so it is the chosen one, whatever Settings.cfg says.
        static void On(Engine e, Book b, string l)
        {
            b.chosen = l == Own(e) ? null : l; b.due = l; Dress(e, b); Save(e.Game, b); Engine.Die("language:chosen"); Write(e.Game, Has(e.Game, l) ? l : ""); b.due = null; Save(e.Game, b); e.Log("language of the game: " + l);
        }
        static IDisposable Ready(Engine e)
        {
            var alone = e.Alone();
            try
            {
                if (e.Running()) throw new SetupError("running"); if (!e.CanWrite()) throw new SetupError("no_rights", e.Game);
                foreach (var d in new[] { "scripts", "pak", "remaster", Nuova.Folder }) if (Util.IsLink(Path.Combine(e.Game, d))) throw new SetupError("link", Path.Combine(e.Game, d)); return alone;
            }
            catch (Exception) { alone.Dispose(); throw; }
        }

        // Sacra Ancaria reads texts of its own, with the names of the beasts: every language put in here has them there too, and so has one somebody put in by hand
        // after the installation. They are made anew when their text or the beasts change.
        static void Dress(Engine e, Book b)
        {
            bool has = e.M.nuova != null && Modes.HasNew(e.Game); string c = b.chosen;
            if (has && c != null && Has(e.Game, c) && !b.langs.Any(x => x.lang == c) && !File.Exists(Path.Combine(e.Game, New(c)))) b.langs.Add(new Added { lang = c, whole = true });
            foreach (var x in b.langs)
            {
                string f = Path.Combine(e.Game, New(x.lang)); var p = x.Find(New(x.lang)); var t = new FileInfo(Path.Combine(e.Game, Text(x.lang)));
                if (!has || !t.Exists) { if (p != null) { if (File.Exists(f)) Util.Delete(f); x.files.Remove(p); } continue; }
                if (p == null && File.Exists(f)) continue;                                                           // made by the installer, which keeps it up to date
                string from = t.Length + "|" + t.LastWriteTimeUtc.Ticks + "|" + Nuova.Words(e.M.nuova, x.lang); if (p != null && p.from == from && File.Exists(f)) continue;
                byte[] made; try { made = Nuova.Texts(Util.Read(t.FullName), e.M.nuova, x.lang); } catch (NotThese n) { e.Log("no texts for Sacra Ancaria, " + x.lang + ": " + n.Message); continue; }
                if (p == null) x.files.Add(p = new Put { path = New(x.lang) }); p.from = from; Dir(e, b, Path.GetDirectoryName(New(x.lang))); Save(e.Game, b); Util.WriteAll(f, made); e.Log("texts of Sacra Ancaria made: " + x.lang);
            }
            b.langs.RemoveAll(x => x.files.Count == 0);
        }
        static void Dir(Engine e, Book b, string rel) { if (Directory.Exists(Path.Combine(e.Game, rel))) return; Dir(e, b, Path.GetDirectoryName(rel)); b.dirs.Add(rel); Save(e.Game, b); Directory.CreateDirectory(Path.Combine(e.Game, rel)); }

        // ------------------------------------------------------------------ taking one out of the pack

        // What is already there stays: a text put in by hand is of who put it there. The answer: null if it speaks too, or why it does not.
        public static string Take(Engine e, Pack p, string l)
        {
            using (Ready(e)) lock (one)
            {
                Settle(e); string game = e.Game, own = Own(e); Func<string, string> G = r => Path.Combine(game, r); if (l == own) { On(e, Load(game), l); return null; } if (Util.IsLink(G("scripts\\" + l))) throw new SetupError("link", G("scripts\\" + l));
                byte[] mine = Has(game, own) ? Util.Read(G(Text(own))) : null; string near = "", silent = null; long n = Count(game, "pak\\sound.pak");
                byte[] text = Has(game, l) ? null : p.Text(l, mine, e.Log, out near); Piece speech = File.Exists(G(Speech(l))) ? null : p.Speech(l, near, c => Fits(c, n), out silent); if (silent != null) e.Log("only the texts of " + l + ": " + silent);
                long all = (text == null ? 0 : text.Length) + (speech == null ? 0 : speech.Size), need = all + (text == null ? 0 : text.Length) + (100L << 20), free = e.Free(), at = 0; if (free < need) throw new SetupError("no_space", Engine.Size(need), Engine.Size(free));
                var b = Load(game); var x = b.langs.Find(y => y.lang == l); if (x == null) b.langs.Add(x = new Added { lang = l }); x.whole = false; var work = new List<Put>(); if (speech != null) work.Add(new Put { path = Speech(l) }); if (text != null) work.Add(new Put { path = Text(l) });      // the text last: it is what makes a language usable
                x.files.AddRange(work); Save(game, b); Engine.Die("language:diary");
                try
                {
                    foreach (var w in work)
                    {
                        Dir(e, b, Path.GetDirectoryName(w.path)); string tmp = G(w.path) + ".sa-tmp"; Action<int> step = k => { e.Stop.ThrowIfCancellationRequested(); Engine.Fault(k); at += k; e.Progress("language", new object[0], at, Math.Max(1, all)); };
                        w.sha = w.path == Text(l) ? Pack.Out(() => new MemoryStream(text), text.Length, null, tmp, step, p.Name) : Pack.Out(speech.Open, speech.Size, speech.Crc, tmp, step, p.Name); var i = new FileInfo(tmp); w.size = i.Length; w.when = i.LastWriteTimeUtc.Ticks; Engine.Die("language:" + w.path);
                    }
                    Save(game, b); e.Stop.ThrowIfCancellationRequested(); foreach (var w in work) { Util.Move(G(w.path) + ".sa-tmp", G(w.path)); Engine.Die("language:moved:" + w.path); }      // Move, not Replace: never over anything
                    x.whole = true; b.due = l; Save(game, b); Engine.Die("language:whole");
                }
                catch (Exception) { Out(e, b, x); throw; }
                e.Log("language put in: " + l + ", " + string.Join(", ", work.Select(w => w.path))); On(e, b, l); return silent;
            }
        }

        // ------------------------------------------------------------------ and putting things back

        // The files of a language that came from here go, those that somebody changed meanwhile stay.
        static void Out(Engine e, Book b, Added x)
        {
            if (x.whole) { x.whole = false; Save(e.Game, b); }                                      // a stop from here on is finished by Settle, without a word
            foreach (var p in x.files.OrderBy(p => p.path == Text(x.lang) ? 0 : 1))
            {
                string f = Path.Combine(e.Game, p.path); if (File.Exists(f + ".sa-tmp")) Util.Delete(f + ".sa-tmp"); if (!File.Exists(f)) continue;
                if (p.path == New(x.lang) || Same(f, p)) { Util.Normal(f); Util.Delete(f); Engine.Die("language:gone:" + p.path); } else e.Log("left there, it changed: " + p.path);
            }
            b.langs.Remove(x); foreach (var d in b.dirs.OrderByDescending(d => d.Length).ToList()) { string f = Path.Combine(e.Game, d); if (Directory.Exists(f) && Directory.EnumerateFileSystemEntries(f).Any()) continue; Util.DeleteDir(f, false); b.dirs.Remove(d); } Save(e.Game, b); e.Log("language gone: " + x.lang);
        }
        static bool Same(string f, Put p) { var i = new FileInfo(f); return i.Length == p.size && (i.LastWriteTimeUtc.Ticks == p.when || Util.ShaFile(f) == p.sha); }

        public static void Drop(Engine e, string l)
        {
            using (Ready(e)) lock (one)
            {
                var b = Load(e.Game); var x = b.langs.Find(y => y.lang == l); if (x == null) return; string own = Own(e); if (Now(e, own) == l) { On(e, b, own); x = b.langs.Find(y => y.lang == l); if (x == null) return; } Out(e, b, x);
            }
        }

        // When the program opens and at the end of an installation. What a stop in the middle left goes; a file somebody changed by hand is his from now on; settings
        // made anew get the choice back. `repair`: each file is read, and a damaged one goes, so that the language can be taken again.
        public static void Settle(Engine e, bool repair = false)
        {
            using (e.Alone()) lock (one)
            {
                foreach (var f in new[] { List, "SacredBild.ini" }) if (File.Exists(Path.Combine(e.Game, f + ".sa-tmp"))) Util.Delete(Path.Combine(e.Game, f + ".sa-tmp"));
                if (!File.Exists(Path.Combine(e.Game, List))) return; var b = Load(e.Game);
                foreach (var x in b.langs.ToArray())
                {
                    string t = Path.Combine(e.Game, Text(x.lang)); if (!x.whole) { Out(e, b, x); continue; }
                    if (x.Find(Text(x.lang)) != null && (!File.Exists(t) || repair && Numbers(Util.Read(t)) == null)) { if (File.Exists(t)) { var p = x.Find(Text(x.lang)); p.size = new FileInfo(t).Length; p.sha = Util.ShaFile(t); } e.Notes.Add("la_lost|" + Name(x.lang)); Out(e, b, x); continue; }
                    x.files.RemoveAll(p => p.path != New(x.lang) && !(File.Exists(Path.Combine(e.Game, p.path)) && Same(Path.Combine(e.Game, p.path), p)));
                }
                if (b.due != null && Has(e.Game, b.due)) { On(e, b, b.due); return; }                // its files were all there, the line in the settings was still to come
                b.due = null; if (b.chosen != null && !Has(e.Game, b.chosen)) b.chosen = null; string l = Written(e.Game); Dress(e, b); Save(e.Game, b);
                if (l != "" && !Has(e.Game, l)) Write(e.Game, ""); else if (l == "" && b.chosen != null) Write(e.Game, b.chosen);
            }
        }

        // The mod goes: every language that came from here goes with it. The line in the settings goes with the settings.
        public static void Undo(Engine e) { lock (one) { if (!File.Exists(Path.Combine(e.Game, List))) return; var b = Load(e.Game); foreach (var x in b.langs.ToArray()) Out(e, b, x); b.chosen = null; b.dirs.Clear(); Save(e.Game, b); if (File.Exists(Path.Combine(e.Game, List))) Util.Delete(Path.Combine(e.Game, List)); } }
    }

    // The language pack, or whatever file or folder the player gives. Which language a file is, its folders say: «Italian», «it», «scripts\it».
    public sealed class Pack : IDisposable
    {
        class Found { public Piece Piece; public string Lang; public bool Speech; } bool more;
        public readonly string Name; readonly ZipArchive zip; readonly List<Found> all = new List<Found>();
        static readonly Regex Sound = new Regex(@"^sound[ ._-]*([a-z]{2})?\.pak$", RegexOptions.IgnoreCase); static readonly FieldInfo Crc = typeof(ZipArchiveEntry).GetField("_crc32", BindingFlags.Instance | BindingFlags.NonPublic);

        public Pack(string path)
        {
            Name = Path.GetFileName(path.TrimEnd('\\')); var l = new List<Piece>();
            try
            {
                if (Directory.Exists(path)) Parcel.Folder(path, "", l);
                else if (path.EndsWith(".zip", StringComparison.OrdinalIgnoreCase)) Whole(Name, () =>
                {
                    var z = Zip.Read(path); zipOf = z;
                    foreach (var x in z.Entries) { var e = x; if (Util.Sound(e.FullName) && e.Name != "") l.Add(new Piece { From = e.FullName.Replace('/', '\\'), Size = e.Length, Crc = Crc == null ? null : Crc.GetValue(e) as uint?, Open = () => e.Open() }); } return 0;
                });
                else l.Add(Parcel.One(path, Path.GetFileName(path)));
                zip = zipOf; Sort(l);
            }
            catch (Exception) { if (zipOf != null) zipOf.Dispose(); throw; }
        }
        ZipArchive zipOf;
        public void Dispose() { if (zip != null) zip.Dispose(); }
        static T Whole<T>(string name, Func<T> job) { try { return job(); } catch (InvalidDataException) { throw new SetupError("la_damaged", name); } }

        // ------------------------------------------------------------------ whose they are

        static readonly string[] Words = { "us en uk gb eng usa english englisch inglese anglais ingles", "it ita italian italiano italienisch italien", "de ge ger deu german deutsch tedesco allemand aleman", "fr fra fre french francais franzosisch francese frances", "sp es esp spa spanish espanol castellano spanisch spagnolo espagnol",
            "pl pol polish polski polnisch polacco polonais", "cz cs cze ces czech cesky cestina tschechisch ceco tcheque", "jp ja jpn jap japanese japanisch giapponese japonais 日本語", "pt br por bra ptbr portuguese portugues brazilian brasileiro brasil portugiesisch portoghese portugais",
            "ru rus russian russisch russo russe ruso rosyjski rusky rustina ロシア語" };
        static int Word(string w) { return Array.FindIndex(Words, l => l.Split(' ').Contains(w)); }
        // The language a folder is called after. Two letters count only if they are the whole name: «it» in a sentence is not Italian.
        static string Of(string folder)
        {
            var w = Regex.Split(Regex.Replace(folder.ToLowerInvariant().Normalize(NormalizationForm.FormD), @"\p{Mn}", ""), @"[\W\d_]+").Where(x => x != "").ToList(); var l = w.Select(Word).Distinct().ToList(); if (l.Count == 1 && l[0] >= 0) return Languages.Folders[l[0]];
            l = w.Where(x => x.Length > 3).Select(Word).Where(i => i >= 0).Distinct().ToList(); return l.Count == 1 ? Languages.Folders[l[0]] : null;
        }

        void Sort(List<Piece> l)
        {
            string file = Of(Path.GetFileNameWithoutExtension(Name)); Func<Piece, string[]> dirs = p => (Path.GetDirectoryName(p.From) ?? "").Split(new[] { '\\' }, StringSplitOptions.RemoveEmptyEntries);
            Func<string[], int, string> top = (d, n) => string.Join("\\", d.Take(n)).ToLowerInvariant() + "\\";
            var texts = l.Where(p => Path.GetFileName(p.From).Equals("global.res", StringComparison.OrdinalIgnoreCase) && p.Size > 20 && p.Size < 64 << 20).ToList();
            foreach (var p in texts)
            {
                // «Italian\scripts\us» is Italian, made to take the place of the English one; in a folder with more than one language inside, each has the name of its own
                var d = dirs(p); string inner = d.Length > 0 ? Of(d[d.Length - 1]) : null, outer = null; int k = d.Length - 1; while (outer == null && --k >= 0) outer = Of(d[k]);
                if (inner != null && outer != null && inner != outer && texts.Select(dirs).Where(x => x.Length > k + 1 && top(x, k + 1) == top(d, k + 1)).Select(x => Of(x[x.Length - 1])).Distinct().Count() > 1) outer = null;
                string of = outer ?? inner; if (texts.Count == 1 && (of == null || of == "us")) of = file ?? of; all.Add(new Found { Piece = p, Lang = of });      // the name of the file itself, «Sacred Polish.zip», only where the folders say no more than that it goes in the place of the English one
            }
            more = l.Any(p => !Sound.IsMatch(Path.GetFileName(p.From)) && Regex.IsMatch(p.From, @"\.(pak|bin|grn|tga|mp3|lua|dll|asi|exe|msi)$", RegexOptions.IgnoreCase));
            foreach (var p in l.Where(p => Sound.IsMatch(Path.GetFileName(p.From)) && p.Size > 8))
            {
                var d = dirs(p); string c = Sound.Match(Path.GetFileName(p.From)).Groups[1].Value, of = c == "" ? null : Of(c); for (int k = d.Length - 1; of == null && k >= 0; k--) of = Of(d[k]);
                if (of == null) { var beside = all.Where(t => !t.Speech && d.Length > 0 && top(dirs(t.Piece), d.Length - 1) == top(d, d.Length - 1)).Select(t => t.Lang).Distinct().ToList(); if (beside.Count == 1) of = beside[0]; } all.Add(new Found { Piece = p, Lang = of, Speech = true });
            }
        }
        public List<string> In { get { return all.Where(x => !x.Speech && x.Lang != null).Select(x => x.Lang).Distinct().ToList(); } }
        public List<string> Voices { get { return all.Where(x => x.Speech && x.Lang != null).Select(x => x.Lang).Distinct().ToList(); } }
        // More than the language the game already has, and nothing else of the game: not a mod that brings its texts too.
        public bool Is(string own) { return !more && In.Any(l => l != own); }
        public static bool Of(string path, string own)
        {
            if (!Directory.Exists(path) && !(path.EndsWith(".zip", StringComparison.OrdinalIgnoreCase) && File.Exists(path))) return false; try { using (var p = new Pack(path)) return p.Is(own); } catch (Exception) { return false; }      // what is wrong with it the next one says
        }
        public static Hunt See(string path) { using (var p = new Pack(path)) return new Hunt { File = path, In = p.In, Voices = p.Voices, Lone = p.all.Count(x => !x.Speech) == 1 && p.In.Count == 0 }; }

        // ------------------------------------------------------------------ and taking them out

        // Of more than one text for the same language the one with most of those the game asks for. A single global.res in a folder without a name is what the player says it is.
        public byte[] Text(string l, byte[] own, Action<string> log, out string from)
        {
            var asked = own == null ? null : Languages.Numbers(own);
            var some = all.Where(x => !x.Speech && x.Lang == l).ToList(); if (some.Count == 0) some = all.Where(x => !x.Speech && x.Lang == null).ToList(); if (some.Count == 0 || some[0].Lang == null && all.Count(x => !x.Speech) > 1) throw new SetupError(In.Count == 0 ? "la_notpack" : "la_none", Name, Languages.Name(l));
            byte[] best = null; int most = -1; from = ""; foreach (var x in some)
            {
                byte[] b; try { b = Bytes(x.Piece); } catch (SetupError) { log("damaged in the pack: " + x.Piece.From); continue; } var has = Languages.Numbers(b);
                if (has == null || asked != null && !has.IsSupersetOf(asked)) try { b = Nuova.Texts(b, null, l, asked == null ? null : own); has = Languages.Numbers(b); log("put in order: " + x.Piece.From); } catch (NotThese w) { log("not a list of texts: " + x.Piece.From + ": " + w.Message); continue; }
                int n = asked == null ? has.Count : has.Count(asked.Contains); log(x.Piece.From + ": " + has.Count + " texts" + (asked == null ? "" : ", " + n + " of the " + asked.Count + " of the game")); if (n > most) { most = n; best = b; from = x.Piece.From; }
            }
            if (best == null) throw new SetupError("la_damaged", Name); return best;
        }
        byte[] Bytes(Piece p)
        {
            return Whole(Name, () => { using (var s = p.Open()) { var b = new byte[p.Size]; if (Util.Fill(s, b, b.Length) != b.Length || s.ReadByte() >= 0 || p.Crc != null && RtlComputeCrc32(0, b, b.Length) != p.Crc) throw new InvalidDataException(); return b; } });
        }
        [DllImport("ntdll.dll")] static extern uint RtlComputeCrc32(uint start, byte[] data, int size);

        // The voices that go with that text: the nearest to it among those that are as many as the game's. `silent`: why there are none.
        public Piece Speech(string l, string near, Func<long, bool> fits, out string silent)
        {
            var some = all.Where(x => x.Speech && x.Lang == l).Select(x => x.Piece).ToList(); Func<string, int> close = f => { int k = 0; while (k < f.Length && k < near.Length && f[k] == near[k]) k++; return k; };
            foreach (var p in some.OrderByDescending(p => close(p.From))) { long n = Whole(Name, () => { using (var s = p.Open()) return Languages.Count(s); }); if (fits(n)) { silent = null; return p; } } silent = some.Count > 0 ? "la_other" : "la_texts"; return null;
        }

        // Out of the pack into a file of ours; the print of what was written. A zip has a number to check each of its files: .NET does not look at it.
        public static string Out(Func<Stream> open, long size, uint? crc, string to, Action<int> step, string name)
        {
            return Whole(name, () =>
            {
                using (var h = SHA256.Create()) using (var i = open()) using (var o = Util.Open(to, FileMode.Create, FileAccess.Write, FileShare.Read))
                {
                    o.SetLength(size); var b = new byte[1 << 20]; long at = 0; uint c = 0;                 // takes the space now: a full disk shows at once
                    for (int n; (n = i.Read(b, 0, b.Length)) > 0;) { at += n; if (at > size) throw new InvalidDataException(); step(n); c = RtlComputeCrc32(c, b, n); h.TransformBlock(b, 0, n, null, 0); o.Write(b, 0, n); }
                    if (at != size || crc != null && c != crc) throw new InvalidDataException(); h.TransformFinalBlock(b, 0, 0); o.Flush(true); return Util.Hex(h.Hash);
                }
            });
        }

        // ------------------------------------------------------------------ where the browser puts it

        public const string Page = "https://www.moddb.com/games/sacred/downloads/sacred-gold-language-pack"; public const long Size = 1455950326;
        // Coming: a browser is still at work on something; Lone: a single text that does not say its language, so it is the one the player says.
        public class Hunt { public string File, Broken; public bool Coming, Lone; public List<string> In = new List<string>(), Voices = new List<string>(); public bool Has(string l) { return Lone || In.Contains(l); } }
        static readonly Regex Called = new Regex(@"lang\w*[\W_]*pack", RegexOptions.IgnoreCase), Half = new Regex(@"\.(crdownload|part|partial|opdownload|download)$", RegexOptions.IgnoreCase);
        static readonly Dictionary<string, Hunt> looked = new Dictionary<string, Hunt>();
        public static bool Looks(FileInfo f) { return f.Extension.Equals(".zip", StringComparison.OrdinalIgnoreCase) && (Called.IsMatch(f.Name) || f.Length == Size); }

        // By its name or its size, among the downloads, on the desktop, next to this program; `kept` is where it was the last time. Of more than one the one with the
        // language that is wanted, then the one with most of them.
        public static Hunt Look(string kept, string wanted = null)
        {
            Hunt h = new Hunt(), best = null; int most = 0; var l = new List<FileSystemInfo>(); if (!string.IsNullOrEmpty(kept)) { if (File.Exists(kept)) l.Add(new FileInfo(kept)); else if (Directory.Exists(kept)) l.Add(new DirectoryInfo(kept)); }
            foreach (var d in new[] { Parcel.Downloads, Home.Desktop, AppDomain.CurrentDomain.BaseDirectory }.Where(d => !string.IsNullOrEmpty(d) && Directory.Exists(d)))
                try
                {
                    var i = new DirectoryInfo(d); var files = i.GetFiles(); l.AddRange(files.Where(Looks).OrderByDescending(f => f.LastWriteTimeUtc)); l.AddRange(i.GetDirectories().Where(f => Called.IsMatch(f.Name)));
                    if (files.Any(f => Half.IsMatch(f.Name) && f.LastWriteTimeUtc > DateTime.UtcNow.AddMinutes(-2))) h.Coming = true;
                }
                catch (IOException) { } catch (UnauthorizedAccessException) { }
            foreach (var f in l)
            {
                var z = f as FileInfo; if (z != null && z.Length == 0) continue; string key = f.FullName + "|" + (z == null ? 0 : z.Length) + "|" + f.LastWriteTimeUtc.Ticks; Hunt has; bool known; lock (looked) known = looked.TryGetValue(key, out has);
                if (!known) { try { has = See(f.FullName); } catch (Exception) { has = null; } lock (looked) looked[key] = has; }
                int n = has == null ? 0 : has.In.Count + (wanted != null && has.Has(wanted) ? 99 : 0); if (n > most) { most = n; best = has; } if (has == null && z != null) { if (z.LastWriteTimeUtc > DateTime.UtcNow.AddSeconds(-30)) h.Coming = true; else h.Broken = z.Name; }
            }
            if (best != null) { h.File = best.File; h.In = best.In; h.Voices = best.Voices; h.Lone = best.Lone; } return h;
        }
    }
}
