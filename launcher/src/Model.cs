// Sacra Ancaria launcher. Copyright (C) 2026 Bardur. GPL-3.0-or-later, see LICENSE.
// The list of files inside the program (elenco.json, made by prepara_release.py) and the diary kept in the game folder.
using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Web.Script.Serialization;

namespace SacraAncaria
{
    // An error the player can understand: a key of Texts and what to put in it.
    public class SetupError : Exception
    {
        public readonly string Key; public readonly object[] Args;
        public SetupError(string key, params object[] args) : base(key) { Key = key; Args = args; }
    }

    public class Part { public string name, group, sha256, tag; public long size; }
    public class Item
    {
        public string path, group, kind, option, lang, sha256, blocks; public long offset, size;
        byte[] hashes;
        public byte[] Hash(int block)
        {
            if (hashes == null) hashes = Convert.FromBase64String(blocks);
            var h = new byte[32]; Buffer.BlockCopy(hashes, block * 32, h, 0, 32); return h;
        }
    }
    public class ExeInfo { public long stamp; public string name; public bool tested; }
    public class ModelInfo { public string name, delta, from, to; }

    public class Manifest
    {
        public string mod, version, tag, url, page; public int block;
        public List<Part> parts; public List<Item> files; public List<ExeInfo> exes; public List<string> signs; public List<long> originals;      // signs: the code the engine looks for in the game, see GameExe.cs; originals: how long the programs of Steam and GOG are
        public List<string> generated; public List<ModelInfo> models;
        public Recipe nuova;                                             // how the files of Sacra Ancaria are built, see Nuova.cs
        public string latest, news, tips, key;                           // where the newest version, the news and the mods we suggest are, and the public key of who makes them
        public Dictionary<string, string[][]> set, force, choices;       // set: section, key, value; force: section, key; choices: section, key, SacredBild's own value
        public static Manifest Embedded()
        {
            return Util.Json().Deserialize<Manifest>(Text("manifest.json"));
        }
        public static string Text(string name) { using (var s = typeof(Manifest).Assembly.GetManifestResourceStream(name)) { if (s == null) return ""; using (var r = new StreamReader(s, Encoding.UTF8)) return r.ReadToEnd(); } }
    }

    // What the launcher did, written before each step: from any point it can go on or go back.
    public class Entry { public string path, sha, oldSha, kind; public bool had; }
    public class State
    {
        public string version, phase, lang, started; public bool elf, first;          // phase: installing, switching, installed, removing; first: it was not here before, and has not been opened yet
        public List<Entry> files = new List<Entry>();
        public List<string> dirs = new List<string>();                         // folders the launcher made
        public Dictionary<string, int> done = new Dictionary<string, int>();   // blocks already written of the file at work
        public bool lost;                                                      // when it began the mod was here already, but the folder with its diary was gone
        public string modelsSource, modelsSha, nuovaSource, fitSource; public bool plain;      // fitSource: what the files of Sacra Ancaria MOD were made from; plain: the beasts are not in it, a mod does not let them
        public Entry Find(string path) { return files.Find(e => string.Equals(e.path, path, StringComparison.OrdinalIgnoreCase)); }
    }

    public static class Util
    {
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
        static extern bool MoveFileEx(string from, string to, int flags);

        public static JavaScriptSerializer Json() { return new JavaScriptSerializer { MaxJsonLength = int.MaxValue }; }

        // An antivirus, a backup or the search of Windows may hold a file for a moment right after it was written. Whoever touches a file goes
        // through here: what fails for that reason is tried again for about fifteen seconds before anybody is told.
        public static T Patient<T>(Func<T> job)
        {
            for (int k = 1; ; k++)
                try { return job(); }
                catch (Exception e)
                {
                    var w = e as System.ComponentModel.Win32Exception; int c = w != null ? w.NativeErrorCode : e.HResult & 0xFFFF;                 // 5 denied, 32 and 33 in use, 145 not empty yet
                    if (k > 40 || !(e is UnauthorizedAccessException || (e is IOException || w != null) && (c == 5 || c == 32 || c == 33 || c == 145))) throw;
                    System.Threading.Thread.Sleep(Math.Min(20 * k, 500));
                }
        }
        public static void Patient(Action job) { Patient<object>(() => { job(); return null; }); }
        public static byte[] Read(string f) { return Patient(() => File.ReadAllBytes(f)); }
        public static string Text(string f) { return Encoding.UTF8.GetString(Read(f)).TrimStart('\uFEFF'); }
        public static FileStream Open(string f, FileMode m, FileAccess a, FileShare s, int buffer = 1 << 16) { return Patient(() => new FileStream(f, m, a, s, buffer)); }
        public static void Delete(string f) { Patient(() => File.Delete(f)); }
        public static void DeleteDir(string d, bool all) { Patient(() => { if (Directory.Exists(d)) Directory.Delete(d, all); }); }
        public static void Copy(string from, string to) { Patient(() => File.Copy(from, to, true)); }
        public static void Move(string from, string to) { Patient(() => File.Move(from, to)); }
        public static void Normal(string f) { Patient(() => File.SetAttributes(f, FileAttributes.Normal)); }                                       // no longer read-only

        // The new file takes the place of the old one in one step, or not at all.
        public static void Replace(string from, string to)
        {
            if (File.Exists(to) && (File.GetAttributes(to) & FileAttributes.ReadOnly) != 0) Normal(to);                                             // Windows never replaces a read-only file
            Patient(() => { if (!MoveFileEx(from, to, 1 | 8)) { int e = Marshal.GetHRForLastWin32Error(); throw new IOException(to, e); } });
        }

        public static void WriteAll(string path, byte[] data)
        {
            Directory.CreateDirectory(Path.GetDirectoryName(path));
            string tmp = path + ".sa-tmp";
            using (var f = Open(tmp, FileMode.Create, FileAccess.Write, FileShare.Read)) { f.Write(data, 0, data.Length); f.Flush(true); }
            Replace(tmp, path);
        }

        public static string Hex(byte[] h) { var s = new StringBuilder(64); foreach (var b in h) s.Append(b.ToString("x2")); return s.ToString(); }
        // A file of the game made into ours: what is new comes with the mod, the rest from the player's own file.
        public static byte[] Patch(byte[] old, byte[] d)
        {
            if (Encoding.ASCII.GetString(d, 0, 4) != "SAD1" || BitConverter.ToInt32(d, 4) != old.Length) throw new IOException("delta");
            var made = new byte[BitConverter.ToInt32(d, 8)]; int at = 0;
            using (var r = new BinaryReader(new BufferedStream(new DeflateStream(new MemoryStream(d, 12, d.Length - 12), CompressionMode.Decompress), 1 << 16)))
                while (at < made.Length)
                {
                    byte op = r.ReadByte(); int a = r.ReadInt32();
                    if (op == 0) { int n = r.ReadInt32(); Buffer.BlockCopy(old, a, made, at, n); at += n; }
                    else { var b = r.ReadBytes(a); if (b.Length != a) throw new EndOfStreamException(); b.CopyTo(made, at); at += a; }
                }
            return made;
        }
        public static string Sha(byte[] data) { using (var h = SHA256.Create()) return Hex(h.ComputeHash(data)); }
        public static string ShaFile(string path)
        {
            using (var h = SHA256.Create()) using (var f = Open(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete, 1 << 20)) return Hex(h.ComputeHash(f));
        }
        public static bool Same(byte[] a, byte[] b) { if (a.Length != b.Length) return false; for (int i = 0; i < a.Length; i++) if (a[i] != b[i]) return false; return true; }
        public static bool Writable(string dir)
        {
            try { using (File.Create(Path.Combine(dir, "sa-" + Guid.NewGuid().ToString("N") + ".tmp"), 1, FileOptions.DeleteOnClose)) { } return true; }
            catch (Exception e) { if (e is UnauthorizedAccessException || e is IOException) return false; throw; }      // not allowed, or a disk that takes nothing
        }
        // A name out of an archive that a file here can have too.
        public static bool Sound(string name) { return name.Length < 240 && name.IndexOfAny(Path.GetInvalidPathChars()) < 0; }
        public static bool IsLink(string dir) { return Directory.Exists(dir) && (File.GetAttributes(dir) & FileAttributes.ReparsePoint) != 0; }

        // Reads until n bytes or the end.
        public static int Fill(Stream s, byte[] buf, int n) { int k = 0; while (k < n) { int r = s.Read(buf, k, n - k); if (r <= 0) break; k += r; } return k; }

        // A program or a library that is all there: its header says where each part of it begins and how long it is.
        public static bool Program(string file)
        {
            try
            {
                using (var f = Open(file, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete)) using (var r = new BinaryReader(f))
                {
                    if (r.ReadUInt16() != 0x5A4D) return false;
                    f.Position = 60; long at = r.ReadUInt32(); f.Position = at; if (r.ReadUInt32() != 0x4550) return false;
                    f.Position = at + 6; int parts = r.ReadUInt16(); f.Position = at + 20; long first = at + 24 + r.ReadUInt16();
                    for (int i = 0; i < parts; i++) { f.Position = first + 40 * i + 16; long n = r.ReadUInt32(), from = r.ReadUInt32(); if (n > 0 && from + n > f.Length) return false; }
                    return parts > 0;
                }
            }
            catch (EndOfStreamException) { return false; }
        }

        public static long PeStamp(string exe)
        {
            try
            {
                using (var f = File.Open(exe, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete)) using (var r = new BinaryReader(f))
                {
                    if (r.ReadUInt16() != 0x5A4D) return 0;
                    f.Position = 60; f.Position = r.ReadUInt32();
                    if (r.ReadUInt32() != 0x4550) return 0;
                    r.ReadUInt32(); return r.ReadUInt32();
                }
            }
            catch (IOException) { return 0; }
            catch (UnauthorizedAccessException) { return 0; }
        }
    }

    // SacredBild.ini and sacred_motore.ini: one line changes, everything else (comments too) stays as it is.
    public static class Ini
    {
        public static readonly Encoding Latin = Encoding.GetEncoding(28591);

        static bool Section(string line, out string name)
        {
            string t = line.Trim(); name = null;
            if (!t.StartsWith("[") || t.IndexOf(']') < 0) return false;
            name = t.Substring(1, t.IndexOf(']') - 1).Trim(); return true;
        }
        static bool Pair(string line, out string key, out string value)
        {
            key = value = null; string t = line.TrimStart(); int e = t.IndexOf('=');
            if (e <= 0 || t[0] == ';' || t[0] == '#') return false;
            key = t.Substring(0, e).Trim(); value = t.Substring(e + 1).Trim(); return true;
        }

        public static List<string[]> All(string text)
        {
            var l = new List<string[]>(); string sec = "", n, k, v;
            foreach (var r in text.Replace("\r\n", "\n").Split('\n')) if (Section(r, out n)) sec = n; else if (Pair(r, out k, out v)) l.Add(new[] { sec, k, v });
            return l;
        }
        public static string Get(string text, string section, string key)
        {
            var x = All(text).Find(p => Eq(p[0], section) && Eq(p[1], key)); return x == null ? null : x[2];
        }
        static bool Eq(string a, string b) { return string.Equals(a, b, StringComparison.OrdinalIgnoreCase); }

        public static string Set(string text, string section, string key, string value)
        {
            string nl = text.Contains("\r\n") ? "\r\n" : "\n";
            var rows = new List<string>(text.Replace("\r\n", "\n").Split('\n'));
            string sec = null, n, k, v; int last = -1;
            for (int i = 0; i < rows.Count; i++)
            {
                if (Section(rows[i], out n)) { if (sec != null && Eq(sec, section)) break; sec = n; if (Eq(sec, section)) last = i; continue; }
                if (sec == null || !Eq(sec, section)) continue;
                if (rows[i].Trim() != "") last = i;
                if (Pair(rows[i], out k, out v) && Eq(k, key)) { rows[i] = key + "=" + value; return string.Join(nl, rows); }
            }
            if (last < 0) { while (rows.Count > 0 && rows[rows.Count - 1].Trim() == "") rows.RemoveAt(rows.Count - 1); if (rows.Count > 0) rows.Add(""); rows.AddRange(new[] { "[" + section + "]", key + "=" + value, "" }); }
            else rows.Insert(last + 1, key + "=" + value);
            return string.Join(nl, rows);
        }
    }
}
