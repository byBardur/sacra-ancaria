// Sacra Ancaria launcher. Copyright (C) 2026 Bardur. GPL-3.0-or-later, see LICENSE.
// Sacra Ancaria (its name was Nuova Ancaria, and its folder still says so): its files are built here, from the player's own ones, because none of the game's files is
// given away. Only the beasts (models, movements, pictures) are ours, and they come without what they share with the horse: the names of
// the bones and the like are taken from the player's horse. A file that is not as expected stops everything: Vanilla stays.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;

namespace SacraAncaria
{
    public class Move { public int slot; public string file, name; public int[] cells; }
    public class Beast { public string name, grn; public int type, model, cls; public int[] nature, row; public Move[] moves; public Sale sale; }
    public class Recipe { public int horse, mountText, horseMove; public string horseModel, horsePrint, movePrint; public int[] resist; public Beast[] beasts; public int[][] soldiers; public Dictionary<string, string> mount; }

    public class NotThese : Exception { public NotThese(string what) : base(what) { } }

    public static class Nuova
    {
        public const string Folder = "remaster\\nuova_ancaria";
        const int DESC = 1194, MOVE = 256;
        static readonly Encoding Latin = Ini.Latin;

        static void Need(bool ok, string what) { if (!ok) throw new NotThese(what); }
        static uint U32(byte[] b, long at) { Need(at >= 0 && at + 4 <= b.Length, "cut short"); return BitConverter.ToUInt32(b, (int)at); }
        static void Put(byte[] b, long at, uint v) { BitConverter.GetBytes(v).CopyTo(b, (int)at); }
        static void Name(byte[] b, int at, string name) { var n = Latin.GetBytes(name); Array.Clear(b, at, 32); Buffer.BlockCopy(n, 0, b, at, Math.Min(n.Length, 31)); }

        // The scripts of new games: one for each hero, in the first campaign and in Underworld. Those of the games played with others stay as they are.
        public static IEnumerable<string> Scripts(string game)
        {
            foreach (var d in new[] { "bin", "bin\\Addon" }) if (Directory.Exists(Path.Combine(game, d)))
                foreach (var h in Directory.GetDirectories(Path.Combine(game, d), "TYPE_NPC_*").OrderBy(x => x, StringComparer.OrdinalIgnoreCase))
                { string f = d + "\\" + Path.GetFileName(h) + "\\StartCode.bin"; if (File.Exists(Path.Combine(game, f))) yield return f; }
        }

        // Items.pak: the record of a horse, with the number, the model and the name of the beast, in the place of a creature no script names.
        public static byte[] Items(byte[] a, Recipe r)
        {
            var b = (byte[])a.Clone(); uint h = U32(a, 256 + 12L * r.horse + 4);
            Need(U32(a, 256 + 12L * r.horse + 8) == 128 && U32(a, h + 32) == r.horse, "Items.pak: horse");
            foreach (var x in r.beasts)
            {
                uint o = U32(a, 256 + 12L * x.type + 4);
                Need(U32(a, 256 + 12L * x.type + 8) == 128 && U32(a, o + 32) == x.type, "Items.pak: " + x.type);
                Buffer.BlockCopy(a, (int)h, b, (int)o, 128);
                Put(b, o + 8, 0); Put(b, o + 32, (uint)x.type); Name(b, (int)o + 55, x.name.ToUpperInvariant() + ".GRN"); Put(b, o + 112, (uint)x.model);
            }
            return b;
        }

        // Creature.pak: what it is (an animal to ride) and its six numbers.
        public static byte[] Creatures(byte[] a, Recipe r)
        {
            var b = (byte[])a.Clone(); var place = new Dictionary<uint, int>(); uint n = U32(a, 4);
            Need(n < 100000 && 256 + 86L * n <= a.Length, "Creature.pak");
            for (int i = 0; i < n; i++) place[U32(a, 256 + 86 * i)] = 256 + 86 * i;
            Need(place.ContainsKey((uint)r.horse) && a[place[(uint)r.horse] + 4] == 4, "Creature.pak: horse");
            foreach (var x in r.beasts)
            {
                Need(place.ContainsKey((uint)x.type), "Creature.pak: " + x.type); int o = place[(uint)x.type];
                Buffer.BlockCopy(a, place[(uint)r.horse], b, o, 86); Put(b, o, (uint)x.type);
                for (int i = 0; i < 6; i++) b[o + 12 + i] = (byte)x.nature[i];
            }
            return b;
        }

        // Balance.bin: the table of the mounts grows by one line for each beast.
        public static byte[] Balance(byte[] a, Recipe r)
        {
            const int at = 21672; uint n = U32(a, at); var first = r.beasts[0].cls;
            Need(n == first - 1 && at + 4 + 32 * n <= a.Length, "Balance.bin: " + n + " kinds of mounts");
            for (int i = 0; i < n; i++) Need(U32(a, at + 4 + 32 * i) == i + 1, "Balance.bin: order");
            int p = at + 4 + 32 * (int)n; var m = new MemoryStream();
            m.Write(a, 0, at); m.Write(BitConverter.GetBytes((uint)(n + r.beasts.Length)), 0, 4); m.Write(a, at + 4, p - at - 4);
            foreach (var x in r.beasts) foreach (int v in new[] { x.cls }.Concat(x.row)) m.Write(BitConverter.GetBytes(v), 0, 4);
            m.Write(a, p, a.Length - p); return m.ToArray();
        }

        // global.res, one for each language: how many texts, and for each its number (a print of its name, in order), place, flags, length; then the texts.
        public static uint Print(string name)
        {
            int h = 0;
            foreach (byte c in Latin.GetBytes(name.ToUpperInvariant())) { int v = unchecked(h * 113 + c); long m = Math.Abs((long)v) % 999999991; h = (int)(v >= 0 ? m : -m); }
            return (uint)h & 0x7FFFFFFF;
        }
        // What the beasts are as a kind, in the languages the recipe has no word for; in any other they are what they are in English.
        static readonly Dictionary<string, string> kind = new Dictionary<string, string> { {"pl", "Bestia wierzchowa"}, {"cz", "Jízdní bestie"}, {"jp", "騎乗魔獣"}, {"pt", "Fera de montaria"}, {"ru", "Верховое животное"} };
        static string Kind(Recipe r, string language) { string l = language.ToLowerInvariant(), t; return r.mount.TryGetValue(l, out t) || kind.TryGetValue(l, out t) ? t : r.mount["us"]; }
        public static string Words(Recipe r, string language) { return Kind(r, language) + "|" + string.Join("|", r.beasts.Select(x => x.type + x.name)); }      // all that Texts adds
        // Without a recipe the same texts, put in order: the Portuguese of the language pack has one number twice and lacks another, which comes from `own`.
        public static byte[] Texts(byte[] a, Recipe r, string language, byte[] own = null)
        {
            uint n = U32(a, 0); Need(n > 0 && 4 + 16L * n <= a.Length, "global.res: list");
            var flags = new Dictionary<uint, uint>(); var text = new Dictionary<uint, byte[]>(); var order = new List<KeyValuePair<uint, uint>>();
            for (int k = 0; k < n; k++)
            {
                uint id = U32(a, 4 + 16 * k), o = U32(a, 8 + 16 * k), f = U32(a, 12 + 16 * k), l = U32(a, 16 + 16 * k);
                Need(4L + o + l <= a.Length, "global.res: text " + id); if (text.ContainsKey(id)) continue;
                flags[id] = f; var t = new byte[l]; Buffer.BlockCopy(a, 4 + (int)o, t, 0, (int)l); text[id] = t; order.Add(new KeyValuePair<uint, uint>(o, id));
            }
            var row = order.OrderBy(x => x.Key).ThenBy(x => x.Value).Select(x => x.Value).ToList();
            Action<int, string> put = (name, t) =>
            {
                uint id = Print(name.ToString()); if (!text.ContainsKey(id)) { row.Add(id); flags[id] = 0; }
                text[id] = Encoding.Unicode.GetBytes(t);
            };
            if (r != null) { foreach (var x in r.beasts) put(x.type, x.name); put(r.mountText, Kind(r, language)); }
            for (uint k = 0, m0 = own == null ? 0 : U32(own, 0); k < m0; k++)
            {
                uint id = U32(own, 4 + 16 * k), o = U32(own, 8 + 16 * k), l = U32(own, 16 + 16 * k); if (text.ContainsKey(id) || 4L + o + l > own.Length) continue;
                var t = new byte[l]; Buffer.BlockCopy(own, 4 + (int)o, t, 0, (int)l); text[id] = t; flags[id] = U32(own, 12 + 16 * k); row.Add(id);
            }
            var at = new Dictionary<uint, uint>(); uint p = 16 * (uint)text.Count; foreach (var id in row) { at[id] = p; p += (uint)text[id].Length; }
            var m = new MemoryStream(); var w = new BinaryWriter(m); w.Write((uint)text.Count);
            foreach (var id in text.Keys.OrderBy(x => x)) { w.Write(id); w.Write(at[id]); w.Write(flags[id]); w.Write((uint)text[id].Length); }
            foreach (var id in row) w.Write(text[id]);
            return m.ToArray();
        }

        // sndProfiles.pak: the bull bellows every time it can; ridden, once in a while is enough. Null: another file, it stays as it is.
        public static byte[] Voices(byte[] a)
        {
            var name = Latin.GetBytes("animal_bull_snd\0");
            for (int o = 98560; o + 184 <= a.Length; o += 184)
            {
                int k = 0; while (k < name.Length && a[o + k] == name[k]) k++; if (k < name.Length) continue;
                for (int i = 0; i < 72; i++) if (BitConverter.ToUInt16(a, o + 40 + 2 * i) != (i >= 8 && i < 16 ? 112 : 0)) return null;
                var b = (byte[])a.Clone(); foreach (int i in new[] { 1, 2, 4, 6, 7 }) { b[o + 56 + 2 * i] = 0; b[o + 57 + 2 * i] = 0; }
                return b;
            }
            return null;
        }

        // models.pak: a copy with the beasts at the end; the list changes only where the game has nothing of its own. `piece` gives what is
        // new in a beast's file; the rest is in the horse (models) and in its gallop (movements).
        public static void Models(string from, string to, Recipe r, Func<string, byte[]> piece, Action<int> written)
        {
            using (var a = Util.Open(from, FileMode.Open, FileAccess.Read, FileShare.Read)) using (var q = new BinaryReader(a))
            {
                var head = q.ReadBytes(0x100); Need(head.Length == 0x100 && head[0] == 'M' && head[1] == 'D' && head[2] == 'L', "models.pak");
                int n = BitConverter.ToInt32(head, 4), models = BitConverter.ToInt32(head, 8); Need(n > 0 && n < 1 << 20 && models > 0 && models < n, "models.pak: list");
                var list = new uint[n, 3]; var raw = q.ReadBytes(12 * n); Need(raw.Length == 12 * n, "models.pak: list");
                for (int i = 0; i < n; i++) for (int j = 0; j < 3; j++) list[i, j] = BitConverter.ToUInt32(raw, 12 * i + 4 * j);
                Func<int, int, byte[]> read = (i, len) => { a.Position = list[i, 1]; var d = q.ReadBytes(len); Need(d.Length == len, "models.pak: " + i); return d; };
                var used = new HashSet<uint>(); int horse = -1; byte[] pattern = null;
                for (int i = 0; i < models; i++)
                {
                    var d = read(i, DESC); int z = Array.IndexOf(d, (byte)0, 0, 32); if (z < 0) z = 32;
                    if (horse < 0 && Latin.GetString(d, 0, z).Equals(r.horseModel, StringComparison.OrdinalIgnoreCase)) { horse = i; pattern = d; }
                    for (int k = 0; k < 256; k++) { uint v = BitConverter.ToUInt32(d, 0x70 + 4 * k); if (v != 0) used.Add(v & 0xFFFF); }
                }
                Need(horse >= 0 && list[horse, 0] == 0x40 && BitConverter.ToUInt32(pattern, 0x24) == list[horse, 1] + DESC, "models.pak: horse");
                Func<uint, uint, string, byte[]> its = (at, len, print) =>
                {
                    Need(at + (long)len <= a.Length && len < 64 << 20, "models.pak: horse"); a.Position = at; var g = q.ReadBytes((int)len); Need(Util.Sha(g) == print, "models.pak: another horse"); return g;
                };
                Need(models + r.horseMove < n && list[models + r.horseMove, 0] == 0x41, "models.pak: gallop"); var run = read(models + r.horseMove, MOVE);
                var stands = its(BitConverter.ToUInt32(pattern, 0x24), BitConverter.ToUInt32(pattern, 0x28), r.horsePrint); var runs = its(BitConverter.ToUInt32(run, 0x24), BitConverter.ToUInt32(run, 0x28), r.movePrint);
                foreach (var x in r.beasts)
                {
                    Need(x.model < models, "models.pak: " + x.model); var d = read(x.model, DESC); for (int k = 0; k < 256; k++) Need(BitConverter.ToUInt32(d, 0x70 + 4 * k) == 0, "models.pak: " + x.model + " is used");
                    foreach (var m in x.moves) Need(!used.Contains((uint)m.slot) && models + m.slot < n && list[models + m.slot, 0] == 0x41, "models.pak: movement " + m.slot);
                }
                using (var b = Util.Open(to, FileMode.Create, FileAccess.ReadWrite, FileShare.Read))
                {
                    var buf = new byte[4 << 20]; int k; a.Position = 0; while ((k = a.Read(buf, 0, buf.Length)) > 0) { b.Write(buf, 0, k); written(k); }
                    Action<int, uint, uint, uint> entry = (i, kind, at, len) => { b.Position = 0x100 + 12L * i; foreach (uint v in new[] { kind, at, len }) b.Write(BitConverter.GetBytes(v), 0, 4); };
                    foreach (var x in r.beasts)
                    {
                        var d = (byte[])pattern.Clone(); Name(d, 0, x.name.ToUpperInvariant() + ".GRN");
                        foreach (var m in x.moves)
                        {
                            var g = Util.Patch(runs, piece(m.file)); var e = read(models + m.slot, MOVE); Need(BitConverter.ToUInt32(e, 0x20) == 0xFF, "models.pak: movement " + m.slot);
                            uint end = (uint)b.Seek(0, SeekOrigin.End); Name(e, 0, m.name); Put(e, 0x24, end + MOVE); Put(e, 0x28, (uint)g.Length);
                            b.Write(e, 0, MOVE); b.Write(g, 0, g.Length); entry(models + m.slot, 0x41, end, (uint)(MOVE + g.Length));
                            foreach (int c in m.cells) Put(d, 0x70 + 4 * c, (uint)m.slot);
                        }
                        var body = Util.Patch(stands, piece(x.grn)); uint last = (uint)b.Seek(0, SeekOrigin.End); Put(d, 0x24, last + DESC); Put(d, 0x28, (uint)body.Length);
                        b.Write(d, 0, DESC); b.Write(body, 0, body.Length); b.Write(new byte[body.Length], 0, body.Length);          // the list counts a model twice, as the game's own do
                        entry(x.model, 0x40, last, (uint)(DESC + 2 * body.Length));
                    }
                    b.Flush(true);
                }
            }
        }
    }
}
