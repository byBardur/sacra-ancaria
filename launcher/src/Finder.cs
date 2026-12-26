// Sacra Ancaria launcher. Copyright (C) 2026 Bardur. GPL-3.0-or-later, see LICENSE.
// Finds Sacred Gold: the folder this program is in, Steam (registry, libraryfolders.vdf, app 12320), GOG, the list of the apps of Windows;
// when none of them knows, every disk is looked through.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.RegularExpressions;
using System.Threading;
using Microsoft.Win32;

namespace SacraAncaria
{
    public static class Finder
    {
        const string App = "12320";
        public static bool IsGame(string d) { try { return !string.IsNullOrEmpty(d) && File.Exists(Path.Combine(d, "Sacred.exe")); } catch (ArgumentException) { return false; } }

        static string Reg(RegistryHive hive, string key, string value)
        {
            foreach (var view in new[] { RegistryView.Registry64, RegistryView.Registry32 })
                try { using (var b = RegistryKey.OpenBaseKey(hive, view)) using (var k = b.OpenSubKey(key)) { var v = k == null ? null : k.GetValue(value) as string; if (!string.IsNullOrEmpty(v)) return v.Replace('/', '\\'); } }
                catch (Exception) { }
            return null;
        }

        public static List<string> SteamLibraries(string steam)
        {
            var l = new List<string>(); if (string.IsNullOrEmpty(steam)) return l;
            l.Add(steam);
            foreach (var f in new[] { @"steamapps\libraryfolders.vdf", @"config\libraryfolders.vdf" })
                try { foreach (Match m in Regex.Matches(File.ReadAllText(Path.Combine(steam, f)), "\"(?:path|\\d+)\"\\s+\"([^\"]*[\\\\/][^\"]*)\"")) l.Add(m.Groups[1].Value.Replace(@"\\", @"\").Replace('/', '\\')); }
                catch (Exception) { }
            return l;
        }

        public static List<string> InSteam(string steam)
        {
            var l = new List<string>();
            foreach (var lib in SteamLibraries(steam))
                try
                {
                    string apps = Path.Combine(lib, "steamapps"), dir = "Sacred Gold", acf = Path.Combine(apps, "appmanifest_" + App + ".acf");
                    if (File.Exists(acf)) { var m = Regex.Match(File.ReadAllText(acf), "\"installdir\"\\s+\"([^\"]+)\""); if (m.Success) dir = m.Groups[1].Value; }
                    string g = Path.Combine(apps, "common", dir); if (IsGame(g)) l.Add(g);
                }
                catch (Exception) { }
            return l;
        }

        static List<string> InGog()
        {
            var l = new List<string>();
            foreach (var view in new[] { RegistryView.Registry32, RegistryView.Registry64 })
                try
                {
                    using (var b = RegistryKey.OpenBaseKey(RegistryHive.LocalMachine, view)) using (var k = b.OpenSubKey(@"SOFTWARE\GOG.com\Games"))
                        if (k != null) foreach (var n in k.GetSubKeyNames()) using (var g = k.OpenSubKey(n)) { var p = g.GetValue("path") as string; if (IsGame(p)) l.Add(p); }
                }
                catch (Exception) { }
            return l;
        }

        // Where a Sacred may be, the most likely first: beside this program, where it was the last time, Steam, GOG, the list of the apps of Windows.
        public static Func<IEnumerable<string>> Places = () =>
        {
            string here = AppDomain.CurrentDomain.BaseDirectory.TrimEnd('\\'); var l = new List<string> { here, Path.GetDirectoryName(here), Home.Load().game };
            foreach (var s in new[] { Reg(RegistryHive.CurrentUser, @"Software\Valve\Steam", "SteamPath"), Reg(RegistryHive.LocalMachine, @"SOFTWARE\Valve\Steam", "InstallPath") }) l.AddRange(InSteam(s));
            l.Add(Reg(RegistryHive.LocalMachine, @"SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\Steam App " + App, "InstallLocation")); l.AddRange(InGog()); l.AddRange(InApps()); return l.Where(IsGame).Distinct(StringComparer.OrdinalIgnoreCase);
        };
        // The first one the mod can work with; without one, the first there is: the window then says what is wrong with it.
        public static string Find(Func<string, bool> good) { var l = Places().ToList(); return l.FirstOrDefault(good) ?? l.FirstOrDefault(); }

        // Any other edition that told Windows where it is.
        static List<string> InApps()
        {
            var l = new List<string>();
            foreach (var hive in new[] { RegistryHive.LocalMachine, RegistryHive.CurrentUser }) foreach (var view in new[] { RegistryView.Registry32, RegistryView.Registry64 })
                try
                {
                    using (var b = RegistryKey.OpenBaseKey(hive, view)) using (var k = b.OpenSubKey(@"SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall"))
                        if (k != null) foreach (var n in k.GetSubKeyNames()) using (var a = k.OpenSubKey(n))
                            {
                                if (a == null || (a.GetValue("DisplayName") as string ?? "").IndexOf("Sacred", StringComparison.OrdinalIgnoreCase) < 0) continue;
                                foreach (var v in new[] { "InstallLocation", "DisplayIcon", "UninstallString" })
                                {
                                    string p = (a.GetValue(v) as string ?? "").Split(',')[0].Trim().Trim('"'); if (p == "") continue;
                                    if (IsGame(p)) l.Add(p); try { p = Path.GetDirectoryName(p); } catch (Exception) { continue; } if (IsGame(p)) l.Add(p);
                                }
                            }
                }
                catch (Exception) { }
            return l;
        }

        static readonly HashSet<string> Skip = new HashSet<string>(StringComparer.OrdinalIgnoreCase) { "Windows", "Windows.old", "$Recycle.Bin", "System Volume Information", "Recovery", "$WinREAgent", "PerfLogs", "AppData", "WindowsApps", "WinSxS", "node_modules", ".git", "MSOCache" };

        // Every disk at the same time, the folders near the root first. `known`: a Sacred.exe the program can work with; another one is kept as a last resort.
        public static string Everywhere(IEnumerable<string> roots, Func<string, bool> known, CancellationToken stop)
        {
            string good = null, other = null; var gate = new object(); var work = new List<Thread>();
            foreach (var root in roots)
            {
                var t = new Thread(() =>
                {
                    var now = new List<string> { root };
                    for (int depth = 0; depth < 8 && now.Count > 0; depth++)
                    {
                        var next = new List<string>();
                        foreach (var d in now)
                        {
                            if (good != null || stop.IsCancellationRequested) return;
                            if (IsGame(d)) lock (gate) { if (known(d)) { if (good == null) good = d; return; } if (other == null) other = d; }
                            try { foreach (var s in new DirectoryInfo(d).EnumerateDirectories()) if (!Skip.Contains(s.Name) && (s.Attributes & FileAttributes.ReparsePoint) == 0) next.Add(s.FullName); }
                            catch (Exception) { }
                        }
                        now = next;
                    }
                }) { IsBackground = true, Priority = ThreadPriority.BelowNormal };
                t.Start(); work.Add(t);
            }
            foreach (var t in work) while (!t.Join(100)) if (good != null) return good;
            return good ?? other;
        }
        public static Func<IEnumerable<string>> Disks = () =>
        {
            var l = new List<string>(); foreach (var d in DriveInfo.GetDrives()) try { if (d.IsReady && (d.DriveType == DriveType.Fixed || d.DriveType == DriveType.Removable)) l.Add(d.RootDirectory.FullName); } catch (Exception) { }
            return l;
        };
    }
}
