// Sacra Ancaria launcher. Copyright (C) 2026 Bardur. GPL-3.0-or-later, see LICENSE.
// Where the program lives on the computer: a folder of its own for this user, an icon on the desktop, a line in the list of the apps of
// Windows. It remembers the folder of the game, the language, the language pack, the last news, which saved games were already brought to Sacra Ancaria and
// whether the folder of the game had to be opened to whoever plays (see Engine.Share).
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.ComTypes;
using System.Text;
using Microsoft.Win32;

namespace SacraAncaria
{
    public class Memory { public string game, lang, news, tips, shared, pack; public Dictionary<string, string> copies = new Dictionary<string, string>(); }

    public static class Home
    {
        public static string Dir = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Sacra Ancaria");
        public static string Desktop = Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory);
        public static string Entry = @"Software\Microsoft\Windows\CurrentVersion\Uninstall\Sacra Ancaria";
        public static Action<string> Log = delegate { };
        public static readonly string Me = typeof(Home).Assembly.Location;
        public static readonly string Mine = Short(typeof(Home).Assembly.GetName().Version);
        // Three numbers, four when there is a fourth: 0.9.4.1.
        static string Short(Version v) { return v.ToString(v.Revision > 0 ? 4 : 3); }
        // A version as people read it: before 1.0 it is a beta.
        public static string Named(string version) { return version != null && version.StartsWith("0.", StringComparison.Ordinal) ? version + " beta" : version; }
        public static string Exe { get { return Path.Combine(Dir, "Sacra Ancaria.exe"); } }
        static string Icon { get { return Path.Combine(Desktop, "Sacra Ancaria.lnk"); } }
        static string Notes { get { return Path.Combine(Dir, "launcher.json"); } }
        // The program has a place on this computer: before the first Install nothing is written down.
        public static bool There { get { return AtHome || Directory.Exists(Dir); } }
        public static bool AtHome { get { return string.Equals(Me, Exe, StringComparison.OrdinalIgnoreCase); } }

        public static Memory Load()
        {
            try { var m = File.Exists(Notes) ? Util.Json().Deserialize<Memory>(Util.Text(Notes)) : null; if (m != null) { if (m.copies == null) m.copies = new Dictionary<string, string>(); return m; } } catch (Exception) { }
            return new Memory();
        }
        public static void Save(Memory m) { try { Util.WriteAll(Notes, Encoding.UTF8.GetBytes(Util.Json().Serialize(m))); } catch (Exception e) { Log("memory: " + e.Message); } }

        // The one at home, if it is there and is not older than this: a program left in Downloads hands over to it.
        public static string Newer()
        {
            try { return !AtHome && File.Exists(Exe) && new Version(FileVersionInfo.GetVersionInfo(Exe).FileVersion) >= typeof(Home).Assembly.GetName().Version ? Exe : null; } catch (Exception) { return null; }
        }

        // Done at the first Install, not before: whoever only looks finds nothing on the computer afterwards.
        public static void Settle(string game)
        {
            Action<string, Action> each = (what, job) => { try { job(); } catch (Exception e) { Log("not settled, " + what + ": " + e.Message); } };      // the mod works all the same
            each("home", () => { Directory.CreateDirectory(Dir); if (!AtHome) Swap(Util.Read(Me)); });
            if (!File.Exists(Exe)) return;                                                             // no icon that leads nowhere
            each("icon", () => { if (!File.Exists(Icon)) Shortcut(Icon, Exe); });
            each("list of the apps", () =>
            {
                using (var k = Registry.CurrentUser.CreateSubKey(Entry))
                {
                    foreach (var x in new[] { "DisplayName|Sacra Ancaria", "DisplayVersion|" + Named(Mine), "Publisher|Bardur", "DisplayIcon|" + Exe, "InstallLocation|" + game, "UninstallString|\"" + Exe + "\" --uninstall" })
                        k.SetValue(x.Split('|')[0], x.Substring(x.IndexOf('|') + 1));
                    k.SetValue("NoModify", 1, RegistryValueKind.DWord); k.SetValue("NoRepair", 1, RegistryValueKind.DWord);
                }
            });
        }
        public static void SizeIs(long bytes) { try { using (var k = Registry.CurrentUser.OpenSubKey(Entry, true)) if (k != null) k.SetValue("EstimatedSize", (int)(bytes / 1024), RegistryValueKind.DWord); } catch (Exception) { } }

        // The new program in the place of the one at home, also while that one is running: Windows lets a running program change its name.
        public static void Swap(byte[] exe)
        {
            string fresh = Exe + ".new", old = Exe + ".old"; Directory.CreateDirectory(Dir);
            using (var f = Util.Open(fresh, FileMode.Create, FileAccess.Write, FileShare.Read)) { f.Write(exe, 0, exe.Length); f.Flush(true); }
            if (File.Exists(old)) try { File.Delete(old); } catch (Exception) { old = Exe + "." + Guid.NewGuid().ToString("N").Substring(0, 8) + ".old"; }
            if (File.Exists(Exe)) Util.Move(Exe, old);
            try { Util.Move(fresh, Exe); } catch (Exception) { if (!File.Exists(Exe) && File.Exists(old)) Util.Move(old, Exe); throw; }
        }
        // One step with the rights of the administrator: this same program, started by Windows after its question.
        public static Func<string, bool> Admin = what =>
        {
            try { using (var p = Process.Start(new ProcessStartInfo(Me, what) { UseShellExecute = true, Verb = "runas" })) { p.WaitForExit(); return p.ExitCode == 0; } }
            catch (System.ComponentModel.Win32Exception) { return false; }                             // the answer was No
        };

        public static void Sweep() { try { foreach (var f in Directory.GetFiles(Dir, "*.old").Concat(Directory.GetFiles(Dir, "*.new"))) try { File.Delete(f); } catch (Exception) { } } catch (Exception) { } }

        // After the mod is gone: the icon, the line in the list of the apps, the folder. The program cannot delete itself while it runs: Windows does
        // it a moment later, file by file and by name, and the folder only if nothing else is in it.
        public static void Leave()
        {
            try { if (File.Exists(Icon)) Util.Delete(Icon); } catch (Exception e) { Log(e.Message); }
            try { Registry.CurrentUser.DeleteSubKeyTree(Entry, false); } catch (Exception e) { Log(e.Message); }
            try { if (File.Exists(Notes)) Util.Delete(Notes); } catch (Exception e) { Log(e.Message); }
            if (!AtHome) { try { if (File.Exists(Exe)) Util.Delete(Exe); } catch (Exception e) { Log(e.Message); } return; }
            string log = Path.Combine(Dir, "launcher.log");
            var i = new ProcessStartInfo(Path.Combine(Environment.SystemDirectory, "cmd.exe"), "/d /c \"for %i in (1 2 3 4 5) do if exist \"" + Exe + "\" (ping -n 4 127.0.0.1 >nul & del /q \"" + Exe + "\" \"" + log + "\" & rd \"" + Dir + "\")\" >nul 2>&1") { CreateNoWindow = true, UseShellExecute = false, WorkingDirectory = Path.GetTempPath() };
            try { using (Process.Start(i)) { } } catch (Exception e) { Log(e.Message); }
        }

        [ComImport, Guid("00021401-0000-0000-C000-000000000046")] class ShellLink { }
        [ComImport, InterfaceType(ComInterfaceType.InterfaceIsIUnknown), Guid("000214F9-0000-0000-C000-000000000046")]
        interface IShellLink
        {
            void GetPath(IntPtr a, int b, IntPtr c, int d); void GetIDList(out IntPtr a); void SetIDList(IntPtr a); void GetDescription(IntPtr a, int b);
            void SetDescription([MarshalAs(UnmanagedType.LPWStr)] string s); void GetWorkingDirectory(IntPtr a, int b); void SetWorkingDirectory([MarshalAs(UnmanagedType.LPWStr)] string s);
            void GetArguments(IntPtr a, int b); void SetArguments([MarshalAs(UnmanagedType.LPWStr)] string s); void GetHotkey(out short a); void SetHotkey(short a); void GetShowCmd(out int a); void SetShowCmd(int a);
            void GetIconLocation(IntPtr a, int b, out int c); void SetIconLocation([MarshalAs(UnmanagedType.LPWStr)] string s, int i); void SetRelativePath([MarshalAs(UnmanagedType.LPWStr)] string s, int a);
            void Resolve(IntPtr a, int b); void SetPath([MarshalAs(UnmanagedType.LPWStr)] string s);
        }
        static void Shortcut(string file, string target)
        {
            var l = (IShellLink)new ShellLink(); l.SetPath(target); l.SetWorkingDirectory(Path.GetDirectoryName(target)); l.SetDescription("Sacra Ancaria"); l.SetIconLocation(target, 0);
            ((IPersistFile)l).Save(file, true); Marshal.FinalReleaseComObject(l);
        }
    }

    // The computer stays awake while there is work to do; the screen may go dark.
    public sealed class Awake : IDisposable
    {
        [DllImport("kernel32.dll")] static extern uint SetThreadExecutionState(uint flags);
        public Awake() { SetThreadExecutionState(0x80000001); }
        public void Dispose() { SetThreadExecutionState(0x80000000); }
    }
}
