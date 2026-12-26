// Sacra Ancaria launcher. Copyright (C) 2026 Bardur. GPL-3.0-or-later, see LICENSE.
// The beasts on sale: each with one stable keeper of the game, in a place that suits it, far from where the heroes start.
// New games: a record more for each beast in the scripts that put the people in the world (StartCode.bin).
// Games already begun, when a copy of them goes to Sacra Ancaria: a creature more for each beast, made from a horse on sale in that same
// game. Before writing, that horse is made again from nothing with the sums of the game: if it does not come out the same, nothing is done.
// Where, which class and which level: in the recipe, from stalle_tabella.py (fai_ricetta.py). What is not as expected stops it (NotThese).
using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Linq;

namespace SacraAncaria
{
    // cls and level make the price: 1000 x cls + x (100 + 2x), x = level - 1. keeper: the record that creates the stable keeper; cells: the
    // first is the place, the others are for when somebody stands there.
    public class Sale { public int cls, level, pace, seller, sector; public string place, keeper; public int[] house; public int[][] cells; }

    public static class Stables
    {
        const uint FEE = 0xFEEDF00D, BAA = 0xBAADBEEF, END = 0xDEADC0DE, PACKED = 0xBAADC0DE, ON_SALE = 0x27100, KEEPER = 0x2BF20, STANDING = 0x10480000;
        const int HORSE = 1229; const double CELL = 53.66563;
        static readonly byte[] Watching = { 0xbd, 0x1b, 0x8f, 0x3f, 0xbd, 0x1b, 0x8f, 0x3f };
        static readonly double[] Harder = { 1.0, 1.1, 1.25, 1.4, 1.5 };

        static void Need(bool ok, string what) { if (!ok) throw new NotThese(what); }
        static uint U32(byte[] b, long at) { Need(at >= 0 && at + 4 <= b.Length, "cut short"); return BitConverter.ToUInt32(b, (int)at); }
        static int U16(byte[] b, long at) { Need(at >= 0 && at + 2 <= b.Length, "cut short"); return BitConverter.ToUInt16(b, (int)at); }
        static byte[] Cut(byte[] b, long from, long to) { Need(from >= 0 && from <= to && to <= b.Length, "cut short"); var r = new byte[to - from]; Buffer.BlockCopy(b, (int)from, r, 0, r.Length); return r; }
        static bool Same(byte[] a, byte[] b) { return a.Length == b.Length && Same(a, 0, b, 0, a.Length); }
        static bool Same(byte[] a, long i, byte[] b, long j, long n) { if (i + n > a.Length || j + n > b.Length) return false; for (long k = 0; k < n; k++) if (a[i + k] != b[j + k]) return false; return true; }
        static byte[] Write(Action<BinaryWriter> a) { var m = new MemoryStream(); var w = new BinaryWriter(m); a(w); w.Flush(); return m.ToArray(); }
        static IEnumerable<Beast> OnSale(Recipe r) { return r.beasts.Where(x => x.sale != null); }

        // ------------------------------------------------------------------ new games

        // u16 what, u16 length with these four bytes, body; the last one ends with the file
        static List<byte[]> Records(byte[] b)
        {
            var l = new List<byte[]>();
            for (int p = 0; p < b.Length;) { int n = U16(b, p + 2); Need(n >= 4 && n <= b.Length - p, "StartCode.bin: broken at " + p); l.Add(Cut(b, p, p + n)); p += n; }
            return l;
        }
        static byte[] Person(byte[] body) { return Write(w => { w.Write((ushort)1); w.Write((ushort)(4 + body.Length)); w.Write(body); }); }
        static byte[] Offer(Beast x)                                                 // kind; place; turned to who looks; class; level; who sells it
        {
            var s = x.sale;
            return Person(Write(w =>
            {
                w.Write((byte)2); w.Write(x.type); w.Write((byte)4); w.Write(s.cells[0][0]); w.Write(s.cells[0][1]); w.Write(0); w.Write((byte)3); w.Write((ushort)90);
                w.Write((byte)0x90); w.Write(s.cls); w.Write((byte)0x1F); w.Write(s.level); w.Write((byte)0x63); w.Write(Ini.Latin.GetBytes("res:" + s.seller + "\0"));
            }));
        }
        static bool Has(byte[] b, byte[] what) { for (int i = 0; i + what.Length <= b.Length; i++) if (Same(b, i, what, 0, what.Length)) return true; return false; }

        public static byte[] Script(byte[] b, Recipe r)
        {
            var all = Records(b); var after = new Dictionary<int, byte[]>();
            foreach (var x in OnSale(r))
            {
                var keeper = Person(Enumerable.Range(0, x.sale.keeper.Length / 2).Select(i => Convert.ToByte(x.sale.keeper.Substring(2 * i, 2), 16)).ToArray());
                var at = Enumerable.Range(0, all.Count).Where(i => Same(all[i], keeper)).ToList(); Need(at.Count == 1, "StartCode.bin: " + at.Count + " stable keepers at " + x.sale.place);
                byte[] mine = Offer(x), kind = Write(w => { w.Write((byte)2); w.Write(x.type); });
                var others = Enumerable.Range(0, all.Count).Where(i => U16(all[i], 0) == 1 && Has(all[i], kind)).ToList();
                if (others.Count == 1 && others[0] == at[0] + 1 && Same(all[others[0]], mine)) continue;
                Need(others.Count == 0, "StartCode.bin: creature " + x.type + " is used already"); after[at[0]] = mine;
            }
            var made = Write(w => { for (int i = 0; i < all.Count; i++) { w.Write(all[i]); byte[] n; if (after.TryGetValue(i, out n)) w.Write(n); } });
            var again = Records(made); Need(again.Count == all.Count + after.Count, "StartCode.bin: read again");
            Need(Same(Write(w => { foreach (var x in again) if (!after.Values.Any(n => Same(n, x))) w.Write(x); }), b), "StartCode.bin: read again");
            return made;
        }

        // ------------------------------------------------------------------ games already begun

        struct Part { public int entry; public uint id, at, size; }

        static uint Sum(byte[] b) { uint s = 0x1234ABCD; for (int i = 256; i < b.Length; i++) s += b[i]; return s; }

        static List<Part> Open(byte[] b)                                             // the head, and the list of the parts in the order of their places
        {
            Need(b.Length > 1024 && b[0] == 'A' && b[1] == 'M' && b[2] == 'S' && b[3] == 0x1B && U32(b, 4) == 64 && U32(b, 0x7C) == 0xBAADF00D, "save: not one of Sacred");
            Need(U32(b, 0xF0) == Sum(b), "save: its sum is wrong");
            Need(U32(b, 0xF4) == (U32(b, 0xF0) ^ U32(b, 0xEC)) && U32(b, 0xFC) == (U32(b, 0xF8) ^ U32(b, 0xEC)), "save: its head is wrong");
            Need(U32(b, 0x2C) == 0, "save: of a game played with others"); Need(U32(b, 0x84) < 5, "save: unknown difficulty");
            var l = Enumerable.Range(0, 64).Select(i => 256 + 12 * i).Where(p => U32(b, p) != 0).Select(p => new Part { entry = p, id = U32(b, p), at = U32(b, p + 4), size = U32(b, p + 8) }).OrderBy(v => v.at).ToList();
            Need(l.Count > 0, "save: no parts"); for (int i = 0; i < l.Count; i++) Need(l[i].at >= 1024 && l[i].at < Next(b, l, i), "save: its list is wrong");
            var z = l[l.Count - 1]; Need(z.at + (U32(b, z.at) == PACKED ? 32L + U32(b, z.at + 4) : z.size) == b.Length, "save: it does not end where it should");
            return l;
        }
        static long Next(byte[] b, List<Part> l, int i) { return i + 1 < l.Count ? l[i + 1].at : b.Length; }

        static uint Adler(byte[] d) { uint a = 1, c = 0; foreach (byte x in d) { a = (a + x) % 65521; c = (c + a) % 65521; } return c << 16 | a; }
        static byte[] Unpack(byte[] z)
        {
            Need(z.Length > 6 && (z[0] & 15) == 8 && (z[0] << 8 | z[1]) % 31 == 0 && (z[1] & 32) == 0, "save: creatures");
            var m = new MemoryStream();
            try { using (var s = new DeflateStream(new MemoryStream(z, 2, z.Length - 6), CompressionMode.Decompress)) s.CopyTo(m); } catch (InvalidDataException) { throw new NotThese("save: creatures"); }
            var d = m.ToArray(); int e = z.Length; Need(Adler(d) == ((uint)z[e - 4] << 24 | (uint)z[e - 3] << 16 | (uint)z[e - 2] << 8 | z[e - 1]), "save: creatures"); return d;
        }
        static byte[] Pack(byte[] d)
        {
            var m = new MemoryStream(); m.WriteByte(0x78); m.WriteByte(0xDA); using (var s = new DeflateStream(m, CompressionLevel.Optimal, true)) s.Write(d, 0, d.Length);
            uint a = Adler(d); foreach (int k in new[] { 24, 16, 8, 0 }) m.WriteByte((byte)(a >> k)); return m.ToArray();
        }

        // The part 0xA0: 128, how many places, each place (0, or one creature that knows its own number), a mark, the free numbers.
        class Crowd
        {
            public List<byte[]> all = new List<byte[]>(); public List<uint> free = new List<uint>(); public int entry; public uint at; public long end;
            public byte[] Join() { return Write(w => { w.Write(128); w.Write(all.Count); foreach (var x in all) w.Write(x); w.Write(END); w.Write(free.Count); foreach (uint i in free) w.Write(i); }); }
        }
        static bool Sign(byte[] d, long p) { return p + 8 <= d.Length && BitConverter.ToUInt32(d, (int)p) == BAA && BitConverter.ToUInt32(d, (int)p + 4) == FEE; }

        static Crowd People(byte[] b, List<Part> parts)
        {
            var j = Enumerable.Range(0, parts.Count).Where(i => parts[i].id == 0xA0).ToList(); Need(j.Count == 1, "save: no creatures"); var v = parts[j[0]];
            var c = new Crowd { entry = v.entry, at = v.at, end = Next(b, parts, j[0]) }; Need(U32(b, v.at) == PACKED && v.at + 32L + U32(b, v.at + 4) == c.end, "save: creatures in another form");
            var d = Unpack(Cut(b, v.at + 32L, c.end)); Need(d.Length == v.size && U32(d, 0) == 128, "save: creatures"); uint n = U32(d, 4);
            int tail = d.Length - 4; while (tail > 0 && BitConverter.ToUInt32(d, tail) != END) tail--;
            Need(tail > 0 && tail + 8 <= d.Length && tail + 8 + 4L * U32(d, tail + 4) == d.Length, "save: free numbers"); for (int p = tail + 8; p < d.Length; p += 4) c.free.Add(U32(d, p));
            long at = 8;
            while (c.all.Count < n)
            {
                int i = c.all.Count; if (U32(d, at) == 0) { c.all.Add(new byte[4]); at += 4; continue; }
                Need(Sign(d, at + 4) && U32(d, at + 18) == i, "save: creature " + i);
                long x = at + 12; while (x + 8 <= d.Length && !Sign(d, x)) x++;                     // the next one says its number: those between are empty
                bool more = x + 8 <= d.Length; long next = more ? U32(d, x + 14) : n, q = (more ? x - 4 : tail) - 4 * (next - i - 1);
                Need(next > i && at + 16 <= q && U32(d, q - 4) == END, "save: creature " + i + " does not end where it should"); c.all.Add(Cut(d, at, q)); at = q;
            }
            Need(at == tail && Same(c.Join(), d), "save: creatures"); Need(c.free.Distinct().Count() == c.free.Count && c.free.All(i => i < n && c.all[(int)i].Length == 4), "save: free numbers in use"); return c;
        }

        // The sums of the game, in single precision: rounded at each step, or life comes out wrong by one.
        static double F(double v) { return (float)v; }
        static int Life(int b0, int b3, int level, int skill, uint difficulty)
        {
            int s = b0 + b3 + (level - 1) * b0 / 10 + (level - 1) * b3 / 10; double g = F(F(F(0.0039963233) * Math.Max(0, 60 - b0 - b3)) + 1.5); int m = (int)F(F(Math.Pow(s, g)) * (10.0 / 31));
            if (skill != 0) { double k = F(1 - F(1 / F(F((skill - 1) / 50.0) + 1))); m = (int)F(F(F(m * F(F(2 * F(k * 126)) + 4)) * F(0.01)) + m); }
            var a = new[] { 1, .75, 4, .8 }; foreach (var t in new[] { new[] { 4, .8, 10, .9 }, new[] { 10, .9, 20, 1.0 }, new[] { 20, 1.0, 35, 1.1 } }) if (level > a[2]) a = t;
            double c = F(F(F(F(F(a[3]) - F(a[1])) / (a[2] - a[0])) * level) + F(a[1])); return (int)F(F(c * F(Harder[difficulty])) * m);
        }

        static byte[] Animal(byte[] pattern, int number, int type, int cls, int L, int[] w, int pace, int sector, int x, int y, uint difficulty, int[] resist, uint name = 0, byte[] turned = null)
        {
            var r = (byte[])pattern.Clone(); int skill = L / 3; var a = w.Select(v => v + v * (L - 1) / 10).ToArray();
            Action<int, long> u32 = (p, v) => BitConverter.GetBytes((uint)v).CopyTo(r, p); Action<int, int> u16 = (p, v) => BitConverter.GetBytes((ushort)v).CopyTo(r, p); Action<int, double> f = (p, v) => BitConverter.GetBytes((float)v).CopyTo(r, p);
            u32(10, number); u32(14, type); u32(973, type); u32(18, STANDING); foreach (int p in new[] { 22, 696 }) u16(p, sector); foreach (int p in new[] { 24, 700 }) { u32(p, x); u32(p + 4, y); u32(p + 8, 0); }
            u16(49, 256 + ((number - 15) % 256 + 256) % 256); u32(51, name); (turned ?? Watching).CopyTo(r, 79); foreach (int p in new[] { 527, 712 }) { f(p, 1); f(p + 4, 0); }      // name 0: that of its kind
            u32(580, ON_SALE); u32(921, 0); int life = Life(w[0], w[3], L, skill, difficulty); foreach (int p in new[] { 949, 953, 957 }) u32(p, life);
            double c = skill != 0 ? F(6 + 288 * (1 - 1 / (1 + (skill - 1) / 50.0))) : 0; u32(965, (int)(2 * a[3] * c * F(0.01) + 2 * a[3]));
            long q = L - 1; u32(977, q != 0 ? (q * q * q * q + 40 * q * q * q + 150 * q * q + 200 * q - 90) / 100 * 100 : 0);
            for (int i = 0; i < 6; i++) { u16(981 + 2 * i, a[i]); u16(1039 + 2 * i, w[i]); } Array.Clear(r, 1001, 16); r[1001] = 10; r[1009] = (byte)skill; u16(1029, pace); u32(1035, 1000L * cls * (1 + L * (L - 1))); u16(1051, L); u16(1053, cls);
            double k = F(0.01), whole = F(F(F(F(136 * L) * F(1 / 156.0)) + 20) + 9); Func<int, int, double> part = (sum, by) => F(F(F(whole * sum) * F(0.1)) / by);
            f(1055, F((a[0] * 50 + a[2] * 50) * k)); f(1059, F((a[0] * 20 + a[2] * 80) * k));
            f(1067, F((a[3] + a[1]) / 22.0) + F(F(resist[0] * a[1]) * k)); f(1071, a[2] / 17.0); f(1075, 0); f(1079, F((a[5] + a[1]) / 25.0) + F(F(resist[1] * a[1]) * k));
            f(1083, F((2 * a[0] + a[2]) * 0.14999999105930328) + L / 2.0); f(1099, F((a[0] + a[2]) * F(0.175)) + L / 2.0);
            f(1131, part(w[0], 220)); f(1135, part(w[0] + w[2], 440)); f(1139, part(w[4], 220)); f(1143, part(w[1] + w[5], 440));
            f(1179, part(w[1], 280) + 1); f(1183, part(w[1], 280) + 1); f(1187, part(w[1], 320) + 1); f(1191, part(w[1], 260) + 1); f(1207, F(a[3] * k) + 1);
            return r;
        }

        static byte[] Pattern(List<byte[]> all, uint difficulty, int[] resist)
        {
            for (int i = 0; i < all.Count; i++)
            {
                if (all[i].Length != 8 + HORSE) continue; var r = Cut(all[i], 8, 8 + HORSE); uint type = U32(r, 14);
                if (type < 550 || type > 558 || U32(r, 580) != ON_SALE || U32(r, 18) != STANDING || U32(r, 921) != 0 || r.Skip(32).Take(17).Any(v => v != 0)) continue;
                var again = Animal(r, i, (int)type, U16(r, 1053), U16(r, 1051), Enumerable.Range(0, 6).Select(k => U16(r, 1039 + 2 * k)).ToArray(), U16(r, 1029), U16(r, 22), (int)U32(r, 24), (int)U32(r, 28), difficulty, resist, U32(r, 51), Cut(r, 79, 87));
                if (Same(again, 0, r, 0, 1067) && Same(again, 1083, r, 1083, HORSE - 1083)) return all[i];                                  // between: what it resists, which changes from horse to horse
            }
            throw new NotThese("save: no horse on sale to start from");
        }

        // The saved game with the beasts on sale; the same bytes when there is nothing to add.
        public static byte[] Game(byte[] b, Recipe recipe, Action<string> log)
        {
            var parts = Open(b); var c = People(b, parts); var old = c.all.ToList(); uint difficulty = U32(b, 0x84); int added = 0;
            var alive = old.Where(r => r.Length == 8 + HORSE).ToList(); Func<byte[], int, double> cell = (r, p) => U32(r, 8 + p) / CELL;
            foreach (var x in OnSale(recipe))
            {
                var s = x.sale;
                if (alive.Any(r => U32(r, 8 + 14) == x.type)) { log(x.name + ": there already"); continue; }
                if (!alive.Any(r => U32(r, 8 + 51) == s.seller && U32(r, 8 + 580) == KEEPER && Math.Abs(cell(r, 24) - s.house[0]) < 8 && Math.Abs(cell(r, 28) - s.house[1]) < 8)) { log(x.name + ": no stable keeper at " + s.place); continue; }
                int[] at = null;
                foreach (var t in s.cells)
                {
                    int px = (int)((t[0] + .5) * CELL + .5), py = (int)((t[1] + .5) * CELL + .5);
                    if (!c.all.Any(r => r.Length > 44 && Math.Abs((long)U32(r, 32) - px) < 1.5 * CELL && Math.Abs((long)U32(r, 36) - py) < 1.5 * CELL)) { at = new[] { px, py }; break; }
                }
                if (at == null) { log(x.name + ": no room at " + s.place); continue; }
                var pattern = Pattern(old, difficulty, recipe.resist); var room = c.free.Where(i => i > 60).ToList(); int number;          // the first ones are of the hero
                if (room.Count > 0) { uint i = room.Max(); c.free.Remove(i); number = (int)i; } else { number = c.all.Count; c.all.Add(new byte[4]); }
                c.all[number] = Cut(pattern, 0, 8).Concat(Animal(Cut(pattern, 8, 8 + HORSE), number, x.type, s.cls, s.level, x.nature, s.pace, s.sector, at[0], at[1], difficulty, recipe.resist)).ToArray();
                added++; log(x.name + ": on sale at " + s.place + ", number " + number);
            }
            if (added == 0) return b;
            byte[] d = c.Join(), z = Pack(d); long step = 32L + z.Length - (c.end - c.at);
            var made = Write(w => { w.Write(b, 0, (int)c.at); w.Write(PACKED); w.Write(z.Length); w.Write(b, (int)c.at + 8, 24); w.Write(z); w.Write(b, (int)c.end, (int)(b.Length - c.end)); });
            Action<long, uint> put = (p, v) => BitConverter.GetBytes(v).CopyTo(made, (int)p);
            foreach (var v in parts) { put(v.entry + 4, (uint)(v.at + (v.at > c.at ? step : 0))); if (v.id == 0xA0) put(v.entry + 8, (uint)d.Length); }
            uint sum = Sum(made); put(0xF0, sum); put(0xF4, sum ^ U32(b, 0xEC));
            // read again: each part has the bytes it had, each creature is as it was, and the beasts are all there is more
            var now = Open(made); Need(now.Count == parts.Count && Same(made, 4, b, 4, 0xEC) && Same(made, 0xF8, b, 0xF8, 8), "save: read again");
            for (int i = 0; i < parts.Count; i++)
            {
                Need(now[i].entry == parts[i].entry && now[i].id == parts[i].id, "save: read again"); if (parts[i].id == 0xA0) continue;
                long n = Next(b, parts, i) - parts[i].at; Need(now[i].size == parts[i].size && Next(made, now, i) - now[i].at == n && Same(made, now[i].at, b, parts[i].at, n), "save: part " + parts[i].id + " read again");
            }
            var again = People(made, now); Need(again.all.Count == c.all.Count && again.free.SequenceEqual(c.free), "save: read again");
            for (int i = 0; i < c.all.Count; i++) Need(Same(again.all[i], c.all[i]) && (i >= old.Count || old[i].Length == 4 || Same(old[i], c.all[i])), "save: creature " + i + " read again");
            return made;
        }
    }
}
