// Sacra Ancaria launcher. Copyright (C) 2026 Bardur. GPL-3.0-or-later, see LICENSE.
// More soldiers in the towns of Sacra Ancaria, of the game's own: they fight whatever comes in. The game reads the two files that say who is born where each time a saved
// game is opened, so the soldiers are there in the games already begun too, and no saved game is touched.
// FunkCode.bin: functions one after the other, each a row of records (u16 what, u16 length with these four bytes, body). Vectoren.bin: how many functions; for each its name
// (64 bytes), where it begins, how long it is and three more numbers; then other things. A soldier is a record more at the end of the function of its quarter of the map; the
// functions that grow go to the end of FunkCode.bin, and in Vectoren.bin nothing changes but where they begin and how long they are. So the two files always go together.
// Who and where: in the recipe, from motore\folla\soldati.py. The same rule in Python, to compare: soldati_script.py. What is not as expected stops it (NotThese).
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;

namespace SacraAncaria
{
    public static class Soldiers
    {
        public static readonly string[] Files = { "FunkCode.bin", "Vectoren.bin" };
        const double CELL = 53.66563; const int NAME = 64, ONE = 84;

        static void Need(bool ok, string what) { if (!ok) throw new NotThese(what); }

        // The folders of the heroes that have both files.
        public static IEnumerable<string> Folders(string game) { return Nuova.Scripts(game).Select(Path.GetDirectoryName).Where(d => Files.All(f => File.Exists(Path.Combine(game, d, f)))); }

        static byte[] Record(int[] s)                                                // tile (two numbers), whether it walks a little around its place, kind, what it holds
        {
            var m = new MemoryStream(); var w = new BinaryWriter(m); w.Write((ushort)1); w.Write((ushort)0); w.Write((byte)1); w.Write(Ini.Latin.GetBytes("NON_UNIQUE\0"));
            foreach (int k in s.Skip(3)) { w.Write((byte)2); w.Write(k); }
            w.Write((byte)0x46); if (s[2] != 0) w.Write((byte)0x0E);
            w.Write((byte)4); w.Write(s[0]); w.Write(s[1]); w.Write(0); w.Write((byte)0x20); w.Write((int)((s[0] + .4) * CELL)); w.Write((int)((s[1] + .4) * CELL)); w.Write(0);
            var b = m.ToArray(); BitConverter.GetBytes((ushort)b.Length).CopyTo(b, 2); return b;
        }

        public static byte[][] Script(byte[] funk, byte[] vect, int[][] soldiers)
        {
            Need(vect.Length >= 4, "Vectoren.bin: empty"); long n = BitConverter.ToUInt32(vect, 0); Need(n > 1000 && n < 60000 && 4 + ONE * n <= vect.Length, "Vectoren.bin: list");
            var place = new Dictionary<string, int>(); long end = 0;
            for (int i = 0; i < n; i++)
            {
                int p = 4 + ONE * i, a = BitConverter.ToInt32(vect, p + NAME), l = BitConverter.ToInt32(vect, p + NAME + 4); Need(a >= 0 && l >= 0 && (long)a + l <= funk.Length, "FunkCode.bin: too short"); end = Math.Max(end, a + l);
                int z = Array.IndexOf(vect, (byte)0, p, NAME); string name = Ini.Latin.GetString(vect, p, (z < 0 ? p + NAME : z) - p); if (!place.ContainsKey(name)) place[name] = p + NAME;
            }
            Need(end == funk.Length, "FunkCode.bin: something more at its end");
            var more = new MemoryStream(); var list = (byte[])vect.Clone();
            foreach (var quarter in soldiers.GroupBy(s => string.Format("Sector{0:00}{1:000}Enter", s[0] / 64, s[1] / 64)).OrderBy(g => g.Key, StringComparer.Ordinal))
            {
                int p; Need(place.TryGetValue(quarter.Key, out p), "no " + quarter.Key); int a = BitConverter.ToInt32(vect, p), l = BitConverter.ToInt32(vect, p + 4), at = (int)more.Length;
                for (int q = 0; q < l;) { int k = q + 4 <= l ? BitConverter.ToUInt16(funk, a + q + 2) : 0; Need(k >= 4 && q + k <= l, "broken: " + quarter.Key); q += k; }
                more.Write(funk, a, l); foreach (var s in quarter) { var b = Record(s); more.Write(b, 0, b.Length); }
                BitConverter.GetBytes(funk.Length + at).CopyTo(list, p); BitConverter.GetBytes((int)more.Length - at).CopyTo(list, p + 4);
            }
            return new[] { funk.Concat(more.ToArray()).ToArray(), list };
        }
    }
}
