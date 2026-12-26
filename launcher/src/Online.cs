// Sacra Ancaria launcher. Copyright (C) 2026 Bardur. GPL-3.0-or-later, see LICENSE.
// The newest version and the news, from the page of the project. Nothing about the player is sent. A new launcher is taken only if
// the note about it carries the signature of who makes the mod and the file is exactly the one the note describes.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Net;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;

namespace SacraAncaria
{
    public class Release { public string version, name, sha256, tag; public long size; }
    // What changed in a version; without a number, news that need none.
    public class Edition { public string Version; public DateTime When; public List<Told> Things = new List<Told>(); }
    public class Told { public bool OnlyNew; public string Title, Text, More; }

    // A mod of somebody else that we have tried: whose it is, its page, the names its file has when it arrives (Parcel.Title), and what it does, in each language.
    public class Tip
    {
        public string name, by, page; public string[] file; public Dictionary<string, string> what;
        public string Note { get { string t; return what != null && (what.TryGetValue(Texts.Code, out t) || what.TryGetValue("en", out t)) ? t : ""; } }
        static readonly string[] places = { "nexusmods.com", "darkmatters.org", "moddb.com", "github.com" };
        public bool Good { get { Uri u; return !string.IsNullOrWhiteSpace(name) && file != null && file.Length > 0 && Uri.TryCreate(page, UriKind.Absolute, out u) && u.Scheme == "https" && places.Any(p => u.Host == p || u.Host.EndsWith("." + p, StringComparison.Ordinal)); } }
        public bool Is(string title) { string t = title.Split(new[] { " · " }, StringSplitOptions.None)[0]; return file.Any(f => f.Equals(t, StringComparison.OrdinalIgnoreCase)); }
    }
    public class Tips
    {
        public string when; public List<Tip> mods;
        static Tips From(string text) { try { return string.IsNullOrEmpty(text) ? null : Util.Json().Deserialize<Tips>(text); } catch (Exception) { return null; } }
        // The newer of the list this launcher carries and the last one it got from the page.
        public static List<Tip> Of(string kept)
        {
            var a = From(kept); var b = From(Manifest.Text("mods.json")); var l = a == null || b != null && string.CompareOrdinal(a.when, b.when) < 0 ? b : a;
            return l == null || l.mods == null ? new List<Tip>() : l.mods.Where(t => t != null && t.Good).ToList();
        }
    }

    public static class Online
    {
        static byte[] Get(string url, int most, CancellationToken stop)
        {
            ServicePointManager.SecurityProtocol |= SecurityProtocolType.Tls12; Uri u = new Uri(url);
#if TEST
            bool plain = u.IsLoopback;
#else
            bool plain = false;
#endif
            if (u.Scheme != "https" && !plain) throw new IOException("not https");
            var q = (HttpWebRequest)WebRequest.Create(u); q.UserAgent = "SacraAncaria-Launcher"; q.Timeout = q.ReadWriteTimeout = 12000;
            q.CachePolicy = new System.Net.Cache.HttpRequestCachePolicy(System.Net.Cache.HttpRequestCacheLevel.NoCacheNoStore);
            using (stop.Register(q.Abort)) using (var a = q.GetResponse()) using (var s = a.GetResponseStream())
            {
                var m = new MemoryStream(); var b = new byte[65536]; int n;
                while ((n = s.Read(b, 0, b.Length)) > 0) { m.Write(b, 0, n); if (m.Length > most) throw new IOException("too long"); }
                return m.ToArray();
            }
        }

        public static bool Signed(byte[] note, byte[] signature, string key)
        {
            using (var r = RSA.Create()) { r.FromXmlString(key); return r.VerifyData(note, signature, HashAlgorithmName.SHA256, RSASignaturePadding.Pkcs1); }
        }

        // What the page says, if it carries the signature of who makes the mod; if not, null.
        static string Ours(string url, string key, int most, string what, Action<string> log, CancellationToken stop)
        {
            var note = Get(url, most, stop); var sig = Convert.FromBase64String(Encoding.ASCII.GetString(Get(url + ".sig", 1 << 14, stop)).Trim());
            if (Signed(note, sig, key)) return Encoding.UTF8.GetString(note); log(what + " is not signed by who makes the mod"); return null;
        }

        // Null: there is nothing newer, or the page does not answer, or the note is not ours.
        public static Release Newer(Manifest m, string mine, Action<string> log, CancellationToken stop)
        {
            if (string.IsNullOrEmpty(m.latest) || string.IsNullOrEmpty(m.key)) return null;
            try
            {
                string note = Ours(m.latest, m.key, 1 << 16, "the note about the new version", log, stop); if (note == null) return null; var r = Util.Json().Deserialize<Release>(note);
                log("newest version: " + r.version + ", this one: " + mine); return new Version(r.version) > new Version(mine) ? r : null;
            }
            catch (Exception e) { log("updates: " + e.Message); return null; }
        }

        public static string News(Manifest m, Action<string> log, CancellationToken stop)
        {
            if (string.IsNullOrEmpty(m.news)) return null;
            try { return Encoding.UTF8.GetString(Get(m.news, 1 << 20, stop)); } catch (Exception e) { log("news: " + e.Message); return null; }
        }

        // The mods we suggest. They come from the page so that the list can grow without a new launcher; signed, because it opens pages in the browser.
        public static string Suggested(Manifest m, Action<string> log, CancellationToken stop)
        {
            if (string.IsNullOrEmpty(m.tips) || string.IsNullOrEmpty(m.key)) return null;
            try { return Ours(m.tips, m.key, 1 << 18, "the list of the mods", log, stop); } catch (Exception e) { log("list of the mods: " + e.Message); return null; }
        }

        // PATCHNOTES.md, the newest version first: «## 0.9.3 | 2026-12-25», or only the day; then one thing after the other, an empty line between them, each said in every language:
        // «it: title | text | more». «### Sacra Ancaria» (any title of that kind) opens those that are only there. A missing language reads the English one.
        public static List<Edition> Read(string text, string lang)
        {
            var l = new List<Edition>(); if (text == null) return l; Edition e = null; bool only = false; var said = new Dictionary<string, string>();
            Action close = () =>
            {
                if (said.Count == 0) return; string t; if (said.TryGetValue(lang, out t)) t = Texts.Tied(t, lang); else if (!said.TryGetValue("en", out t)) t = said.Values.First();
                var p = t.Split(new[] { '|' }, 3); e.Things.Add(new Told { OnlyNew = only, Title = p[0].Trim(), Text = p.Length > 1 ? p[1].Trim() : "", More = p.Length > 2 ? p[2].Trim() : "" }); said.Clear();
            };
            foreach (var r in text.Replace("\r", "").Split('\n'))
            {
                var d = Regex.Match(r, @"^##\s+(?:(\d+\.\d+\.\d+(?:\.\d+)?)\s*\|\s*)?(\d{4}-\d\d-\d\d)\s*$"); var w = Regex.Match(r, "^(" + string.Join("|", Texts.Codes) + @"):\s*(.+)$"); DateTime day;
                if (d.Success && DateTime.TryParseExact(d.Groups[2].Value, "yyyy-MM-dd", CultureInfo.InvariantCulture, DateTimeStyles.None, out day)) { close(); only = false; e = new Edition { Version = d.Groups[1].Value, When = day }; l.Add(e); }
                else if (e != null && e.Things.Count == 0 && Regex.IsMatch(r, @"^\d+\.\d+\.\d+\.\d+\s*$")) e.Version = r.Trim();        // a line of its own: launchers up to 0.9.3 read three numbers only
                else if (r.StartsWith("### ", StringComparison.Ordinal)) { close(); only = true; }
                else if (r.Trim() == "") close();
                else if (w.Success && e != null) { if (said.ContainsKey(w.Groups[1].Value)) close(); said[w.Groups[1].Value] = w.Groups[2].Value; }
            }
            close(); return l.Where(x => x.Things.Count > 0).Take(60).ToList();
        }
        // The newest version a list knows.
        public static Version Top(List<Edition> l) { var e = l.Find(x => x.Version != ""); return e == null ? new Version(0, 0, 0) : new Version(e.Version); }

        // Downloads the new launcher next to this one and looks at it before anybody runs it.
        public static void Fetch(Manifest m, Release r, string to, Action<long, long> at, CancellationToken stop)
        {
            if (!Regex.IsMatch(r.name ?? "", @"^[\w.\- ]+\.exe$") || !Regex.IsMatch(r.tag ?? "", @"^[\w.\-]+$") || r.size <= 0 || r.size > 200 << 20) throw new SetupError("bad_update");
            byte[] b;
            try
            {
                var part = new Manifest { url = m.url, block = 1 << 20, parts = new List<Part> { new Part { name = r.name, group = "launcher", size = r.size, tag = r.tag } } };
                using (var s = new Source(part, new string[0], stop)) b = s.Whole("launcher", at);
            }
            catch (SetupError e) { throw new SetupError(e.Key == "no_network" ? "no_network" : "bad_update"); }
            if (Util.Sha(b) != r.sha256 || b.Length < 2 || b[0] != 'M' || b[1] != 'Z') throw new SetupError("bad_update");
            Util.WriteAll(to, b);
        }
    }
}
