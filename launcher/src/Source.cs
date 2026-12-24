// Sacra Ancaria launcher. Copyright (C) 2026 Bardur. GPL-3.0-or-later, see LICENSE.
// Where the bytes come from: the parts next to the program, or the release page. Read in order and written straight to
// their place in the game folder, so nothing needs the space twice.
using System;
using System.Collections.Generic;
using System.IO;
using System.Net;
using System.Threading;

namespace SacraAncaria
{
    public class Source : IDisposable
    {
        readonly Manifest m; readonly Dictionary<string, string> local = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        readonly HashSet<string> bad = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        readonly CancellationToken stop;
        FileStream file; string fileName;
        HttpWebRequest asked; HttpWebResponse answer; Stream body; string bodyName; long bodyPos;
        public Action<string> Log = delegate { };
        public long Downloaded;

        public Source(Manifest manifest, IEnumerable<string> dirs, CancellationToken stop)
        {
            m = manifest; this.stop = stop;
            foreach (var p in m.parts) foreach (var d in dirs)
                {
                    string f = Path.Combine(d, p.name);
                    if (!local.ContainsKey(p.name) && File.Exists(f) && new FileInfo(f).Length == p.size) local[p.name] = f;
                }
            ServicePointManager.SecurityProtocol |= SecurityProtocolType.Tls12;
        }

        public bool Online { get { return !string.IsNullOrEmpty(m.url); } }
        public int LocalParts { get { return local.Count; } }
        public List<Part> Missing(ICollection<string> groups) { return m.parts.FindAll(p => groups.Contains(p.group) && !local.ContainsKey(p.name)); }

        // Reads a block of a file and checks it; a damaged part next to the program is replaced by the one online, if there is one.
        public void Block(Item it, int index, byte[] buf, int n)
        {
            long at = it.offset + (long)index * m.block;
            for (int attempt = 0; ; attempt++)
            {
                var used = new List<string>();
                Read(it.group, at, buf, n, used);
                byte[] h; using (var sha = System.Security.Cryptography.SHA256.Create()) h = sha.ComputeHash(buf, 0, n);
                if (Util.Same(h, it.Hash(index))) return;
                Log("block " + index + " of " + it.path + " is damaged in " + string.Join(", ", used));
                CloseAll();
                bool again = false;
                foreach (var u in used) if (local.ContainsKey(u) && !bad.Contains(u) && Online) { bad.Add(u); again = true; }
                if (again) continue;
                if (attempt < 2 && used.Exists(u => !local.ContainsKey(u) || bad.Contains(u))) continue;     // a bad download: once more
                throw new SetupError("part_damaged", string.Join(", ", used));
            }
        }

        // A whole group at once, for small ones; who asks checks it.
        public byte[] Whole(string group, Action<long, long> at)
        {
            long all = 0; foreach (var p in m.parts) if (p.group == group) all += p.size; var b = new byte[all]; var buf = new byte[1 << 16];
            for (long k = 0; k < all;) { int n = (int)Math.Min(buf.Length, all - k); Read(group, k, buf, n, new List<string>()); Buffer.BlockCopy(buf, 0, b, (int)k, n); k += n; at(k, all); }
            return b;
        }

        void Read(string group, long at, byte[] buf, int n, List<string> used)
        {
            long start = 0; int k = 0;
            foreach (var p in m.parts)
            {
                if (p.group != group) continue;
                if (at + k < start + p.size && k < n)
                {
                    long off = at + k - start; int take = (int)Math.Min(n - k, p.size - off);
                    used.Add(p.name);
                    if (local.ContainsKey(p.name) && !bad.Contains(p.name)) FromDisk(p, off, buf, k, take); else FromWeb(p, off, buf, k, take);
                    k += take;
                }
                start += p.size;
                if (k == n) return;
            }
            throw new SetupError("part_missing", group);
        }

        void FromDisk(Part p, long off, byte[] buf, int at, int n)
        {
            if (fileName != p.name) { if (file != null) file.Dispose(); file = Util.Open(local[p.name], FileMode.Open, FileAccess.Read, FileShare.Read); fileName = p.name; }
            if (file.Position != off) file.Position = off;
            while (n > 0) { int r = file.Read(buf, at, n); if (r <= 0) throw new SetupError("part_damaged", p.name); at += r; n -= r; }
        }

        void FromWeb(Part p, long off, byte[] buf, int at, int n)
        {
            if (!Online) throw new SetupError("part_missing", p.name);
            int fails = 0;
            while (n > 0)
            {
                stop.ThrowIfCancellationRequested();
                try
                {
                    if (body == null || bodyName != p.name || bodyPos != off) Open(p, off);
                    int r = body.Read(buf, at, Math.Min(n, 1 << 17));
                    if (r <= 0) throw new IOException("the connection ended early");
                    at += r; n -= r; off += r; bodyPos += r; Downloaded += r; fails = 0;
                }
                catch (Exception e)
                {
                    if (!(e is IOException || e is WebException)) throw;
                    CloseWeb();
                    var a = (e as WebException) == null ? null : ((WebException)e).Response as HttpWebResponse;
                    if (a != null && a.StatusCode == HttpStatusCode.NotFound) throw new SetupError("not_online", p.name);
                    if (++fails > 6) throw new SetupError("no_network", p.name);
                    Log("download of " + p.name + " at " + off + ": " + e.Message + ", again");
                    stop.WaitHandle.WaitOne(Math.Min(20000, 500 << fails));
                }
            }
        }

        void Open(Part p, long off)
        {
            CloseWeb();
            var q = (HttpWebRequest)WebRequest.Create(m.url.Replace("{tag}", p.tag).Replace("{name}", Uri.EscapeDataString(p.name)));
            q.UserAgent = "SacraAncaria-Launcher"; q.Timeout = 30000; q.ReadWriteTimeout = 30000; q.AllowAutoRedirect = true;
            if (off > 0) q.AddRange(off);
            asked = q;
            answer = (HttpWebResponse)q.GetResponse();
            if (off > 0 && answer.StatusCode != HttpStatusCode.PartialContent) throw new IOException("the server does not resume downloads");
            if (answer.ContentLength >= 0 && answer.ContentLength != p.size - off) throw new IOException("unexpected size " + answer.ContentLength);
            body = answer.GetResponseStream(); bodyName = p.name; bodyPos = off;
        }

        void CloseWeb() { var a = asked; asked = null; answer = null; body = null; bodyName = null; if (a != null) try { a.Abort(); } catch (Exception) { } }
        void CloseAll() { CloseWeb(); if (file != null) file.Dispose(); file = null; fileName = null; }
        public void Dispose() { CloseAll(); }
    }
}
