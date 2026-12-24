// Sacra Ancaria launcher. Copyright (C) 2026 Bardur. GPL-3.0-or-later, see LICENSE.
// Double click: the window. From a script: --install | --repair | --remove | --status, with --game DIR, --parts DIR, --lang en|it|de|fr|es,
// --elf (the new wood elf; without it: as she is now) or --no-elf, --log FILE. Exit code 0 = done, 1 = not done (the reason is in the log).
// --go (go on with what was asked), --uninstall, --home DIR and --games DIR (the copies of the saved games) are for the program itself, when it starts
// again; --share and --unshare --game DIR are the one step it does as administrator (Engine.Share).
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Windows;

[assembly: AssemblyTitle("Sacra Ancaria")]
[assembly: AssemblyProduct("Sacra Ancaria")]
[assembly: AssemblyCompany("Bardur")]
[assembly: AssemblyCopyright("(C) 2026 Bardur. Program: GPL-3.0-or-later")]

namespace SacraAncaria
{
    static class Program
    {
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr FindWindow(string kind, string title);
        [DllImport("user32.dll")] static extern bool ShowWindow(IntPtr w, int how);
        [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr w);

        [STAThread]
        static int Main(string[] args)
        {
            var a = new Dictionary<string, string>(); var parts = new List<string>();
            for (int i = 0; i < args.Length; i++)
            {
                if (!args[i].StartsWith("--")) continue;
                string k = args[i].Substring(2), v = i + 1 < args.Length && !args[i + 1].StartsWith("--") ? args[++i] : "";
                if (k == "parts") parts.Add(v); else a[k] = v;
            }
            string x; if (a.TryGetValue("home", out x) && x != "") Home.Dir = Engine.ChoicesDir = x; if (a.TryGetValue("games", out x) && x != "") Copies.Dir = x;
            var memory = Home.Load(); parts.Add(AppDomain.CurrentDomain.BaseDirectory);
            var m = Manifest.Embedded(); Texts.ChooseWindows(); if (memory.lang != null) Texts.Choose(memory.lang); if (a.ContainsKey("lang")) Texts.Choose(a["lang"]);
            string logFile = a.ContainsKey("log") ? a["log"] : Path.Combine(Directory.Exists(Home.Dir) ? Home.Dir : Path.GetTempPath(), Directory.Exists(Home.Dir) ? "launcher.log" : "Sacra Ancaria.log");
            try { if (File.Exists(logFile) && new FileInfo(logFile).Length > 2 << 20) File.Delete(logFile); } catch (Exception) { }
            Action<string> log = t => { try { File.AppendAllText(logFile, DateTime.Now.ToString("s") + "  " + t + "\r\n", Encoding.UTF8); } catch (Exception) { } };
            Home.Log = log; AppDomain.CurrentDomain.UnhandledException += (o, e) => log(e.ExceptionObject.ToString());
#if TEST
            if (a.TryGetValue("fail-after", out x)) Engine.FailAfter = long.Parse(x); if (a.TryGetValue("fail-code", out x)) Engine.FailCode = Convert.ToInt32(x, 16);
            a.TryGetValue("die-at", out Engine.DieAt); if (a.TryGetValue("free", out x)) Engine.FreeSpace = long.Parse(x); if (a.TryGetValue("choices", out x)) Engine.ChoicesDir = x;
            if (a.TryGetValue("desktop", out x)) Home.Desktop = x; if (a.TryGetValue("entry", out x)) Home.Entry = x; if (a.TryGetValue("latest", out x)) m.latest = x; if (a.TryGetValue("news", out x)) m.news = x; if (a.TryGetValue("tips", out x)) m.tips = x; if (a.TryGetValue("key", out x)) m.key = File.ReadAllText(x);
            Play.Page = u => log("would open " + u); if (a.TryGetValue("page", out x)) m.page = x;                // a trial never opens the browser
            if (a.ContainsKey("no-start")) Play.Open = i => log("would open " + i.FileName + " " + i.Arguments); if (a.TryGetValue("virtual", out x)) Modes.Virtual = x; if (a.TryGetValue("most", out x)) Copies.Most = long.Parse(x); if (a.TryGetValue("spare", out x)) Copies.Spare = long.Parse(x);
            MainWindow.Yes = a.ContainsKey("yes"); Home.Admin = w => { log("administrator: " + w); if (a.ContainsKey("no-admin")) return false; using (var p = Process.Start(new ProcessStartInfo(Home.Me, w) { UseShellExecute = false })) { p.WaitForExit(); return p.ExitCode == 0; } };
            MainWindow.More = string.Concat(new[] { "log", "desktop", "entry", "latest", "news", "tips", "page", "key", "virtual", "originals", "downloads", "picture", "end" }.Where(a.ContainsKey).Select(k => " --" + k + " \"" + a[k] + "\"")) + (a.ContainsKey("no-start") ? " --no-start" : "");
            if (a.TryGetValue("steam", out x)) { log("found " + Finder.InSteam(x)); return 0; }
            if (a.TryGetValue("disks", out x)) { log("found " + Finder.Everywhere(x.Split('|'), d => m.exes.Exists(e => e.stamp == Util.PeStamp(Path.Combine(d, "Sacred.exe"))), CancellationToken.None)); return 0; }
            if (a.TryGetValue("copy", out x)) { bool plain; x = Save.Copy(x, new List<string> { a["to"] }, m.nuova, log, out plain); log("copied " + x + (plain ? " plain" : "")); return 0; }
            if (a.TryGetValue("script", out x)) { try { Util.WriteAll(a["to"], Stables.Script(Util.Read(x), m.nuova)); log("script done"); } catch (NotThese e) { log("script left as it is: " + e.Message); } return 0; }
            if (a.ContainsKey("saves")) { foreach (var s in Copies.Now(a["game"], true, log)) log("save " + s.Name + "|" + s.Hero + "|" + s.Level + "|" + s.When.ToString("s") + "|" + (s.Picture != null) + "|" + s.Mode + "|" + s.Path); return 0; }
            if (a.TryGetValue("back", out x)) { log("back " + Copies.Back(Copies.All(a["game"], log).First(s => s.Own == x), a["game"], log)); return 0; }
            if (a.ContainsKey("keep")) { log("made " + Copies.Make(a["game"], log) + ", now " + Copies.Count(a["game"])); return 0; }
            if (a.TryGetValue("report", out x)) { log("report " + Report.Make(a["game"], logFile, x, "facts of " + Environment.UserName)); return 0; }
            if (a.TryGetValue("newer", out x)) { var r = Online.Newer(m, x, log, CancellationToken.None); log("newer " + (r == null ? "none" : r.version)); return 0; }
            if (a.TryGetValue("originals", out x)) Mods.Test = File.ReadAllText(x); if (a.TryGetValue("downloads", out x)) Parcel.Downloads = x;
            if (a.ContainsKey("mods") || a.ContainsKey("mod-on") || a.ContainsKey("mod-off") || a.ContainsKey("mod-out") || a.ContainsKey("mod-add"))
                try
                {
                    var g = a["game"]; var e = new Engine(m, g) { Log = log }; Func<string, Mod> of = k => Mods.In(g, e, log).First(o => o.id == a[k]); var gone = new List<string>();
                    if (a.ContainsKey("mod-on")) gone = Mods.Turn(g, of("mod-on"), true, log); if (a.ContainsKey("mod-off")) gone = Mods.Turn(g, of("mod-off"), false, log); if (a.ContainsKey("mod-out")) Mods.Drop(g, of("mod-out"), log); if (a.ContainsKey("mark")) Mods.Mark(g, log);
                    if (a.ContainsKey("mod-add")) using (var p = new Parcel(a["mod-add"].Split('|'), g))
                    {
                        foreach (var y in p.Ways) log("way " + y.Name + ": " + string.Join(", ", y.Pieces.Select(q => q.To).OrderBy(q => q, StringComparer.Ordinal))); var way = a.TryGetValue("way", out x) ? p.Ways.First(y => y.Name == x) : p.Ways[0]; if (!a.ContainsKey("look")) gone = p.Into(g, way, CancellationToken.None, log);
                    }
                    foreach (var o in Mods.In(g, e, log)) log("mod " + string.Join("|", o.id, o.kind, o.name, o.by, o.on ? "on" : "off", o.added ? "added" : "", o.Fixed ? "fixed" : "", o.Note)); if (gone.Count > 0) log("gone " + string.Join(", ", gone)); log("arrived " + string.Join("|", Parcel.Arrived(g).Select(Path.GetFileName))); return 0;
                }
                catch (Exception e) { log("NOT DONE: " + (e is SetupError ? "[" + ((SetupError)e).Key + "] " : "") + Texts.Of(e)); if (!(e is SetupError)) log(e.ToString()); return 1; }
            if (a.ContainsKey("settle")) { Home.Settle(a["game"]); return 0; }
            if (a.ContainsKey("leave")) { Home.Leave(); return 0; }
#endif
            string game = a.ContainsKey("game") ? a["game"] : null;
            if (a.ContainsKey("share") || a.ContainsKey("unshare")) try { Engine.Share(m, game, a.ContainsKey("share")); log((a.ContainsKey("share") ? "shared " : "no longer shared ") + game); return 0; } catch (Exception e) { log(e.ToString()); return 1; }
            foreach (var verb in new[] { "install", "repair", "remove", "status" })
                if (a.ContainsKey(verb))
                    try
                    {
                        var e = new Engine(m, game ?? Finder.Find()) { Log = log };
                        if (e.Finish()) e = new Engine(m, e.Game) { Log = log };
                        if (verb == "remove") { if (e.Phase != "none") e.Remove(); else if (!a.ContainsKey("quiet")) throw new SetupError("not_installed"); }
                        else if (verb == "status") log("status " + e.Phase + " " + e.Installed + (e.HasNew ? " new" : "") + (e.Broken().Count > 0 ? " broken " + string.Join(", ", e.Broken()) : ""));
                        else e.Install(new Options { Elf = !a.ContainsKey("no-elf") && (a.ContainsKey("elf") || e.Current != null && e.Current.elf), Lang = Texts.Code, PartDirs = parts }, verb == "repair");
                        foreach (var n in e.Notes) log("note " + n);
                        log("OK " + verb); return 0;
                    }
                    catch (Exception e) { log("NOT DONE: " + ((e as SetupError) != null ? "[" + ((SetupError)e).Key + "] " : "") + Texts.Of(e)); if (!(e is SetupError)) log(e.ToString()); return 1; }

            bool again = a.ContainsKey("go") || a.ContainsKey("uninstall"); string home = again ? null : Home.Newer();
            if (home != null) try { using (Process.Start(new ProcessStartInfo(home, string.Join(" ", args.Select(t => "\"" + t.TrimEnd('\\') + "\""))) { UseShellExecute = false })) { } return 0; } catch (Exception e) { log(e.ToString()); }
            bool mine; using (var one = new Mutex(false, "Local\\SacraAncaria-Launcher" + Util.Sha(Encoding.UTF8.GetBytes(Home.Dir.ToLowerInvariant())).Substring(0, 8)))
            {
                try { mine = one.WaitOne(again ? 15000 : 0); } catch (AbandonedMutexException) { mine = true; }                      // started again by itself: the first one is closing
                if (!mine) { var w0 = FindWindow(null, "Sacra Ancaria"); if (w0 != IntPtr.Zero) { ShowWindow(w0, 9); SetForegroundWindow(w0); } return 0; }
                if (Home.AtHome) Home.Sweep();
                log("launcher " + Home.Mine + (Home.AtHome ? ", at home" : ", from " + AppDomain.CurrentDomain.BaseDirectory));
                var app = new Application(); app.DispatcherUnhandledException += (o, e) => { log(e.Exception.ToString()); e.Handled = true; };
                var w = new MainWindow(m, game, parts, log, logFile, memory);
#if TEST
                if (a.TryGetValue("picture", out x)) { string c; a.TryGetValue("click", out c); Shot.Take(w, x, c, a.ContainsKey("go"), a.ContainsKey("end") ? a["end"] : ""); return 0; }
#endif
                w.W.ContentRendered += (o, e) => w.Begin(a.ContainsKey("go"), a.ContainsKey("uninstall"));
                int code = app.Run(w.W); one.ReleaseMutex(); return code;
            }
        }
    }
#if TEST
    static class Shot
    {
        static void Wait(int ms)
        {
            var f = new System.Windows.Threading.DispatcherFrame(); var t = new System.Windows.Threading.DispatcherTimer { Interval = TimeSpan.FromMilliseconds(ms) };
            t.Tick += (o, e) => { t.Stop(); f.Continue = false; }; t.Start(); System.Windows.Threading.Dispatcher.PushFrame(f);
        }
        // Off the screen. `click`: names of buttons, one after the other; «!» waits for the end of the work, a number waits so many ms, «Scene:Name» shows that scene, «=help» is the small button that says so, «Drop:path|path» drags files in.
        public static void Take(MainWindow m, string file, string click, bool go, string end)
        {
            SynchronizationContext.SetSynchronizationContext(new System.Windows.Threading.DispatcherSynchronizationContext(m.W.Dispatcher)); bool closed = false; m.W.Closed += (o, e) => closed = true;
            var w = m.W; w.WindowStartupLocation = WindowStartupLocation.Manual; w.Left = -9000; w.Top = 0; w.Width = 1280; w.Height = 760; w.ShowActivated = false; w.ShowInTaskbar = false; w.Show(); m.Begin(go, false); Wait(1500);
            foreach (var c in (click ?? "").Split(new[] { ',' }, StringSplitOptions.RemoveEmptyEntries))
            {
                int ms; if (closed) return; if (c == "!") { while (m.busy && !closed) Wait(50); Wait(200); continue; }
                if (int.TryParse(c, out ms)) { Wait(ms); continue; }
                if (c.StartsWith("Drop:")) { m.Give(c.Substring(5).Split('|')); Wait(300); continue; }
                if (c.StartsWith("Scene:")) { m.scene = (Scene)Enum.Parse(typeof(Scene), c.Substring(6)); m.Show(); Wait(300); continue; }
                object b = c.StartsWith("=") ? new[] { "B1", "B2", "B3", "B4" }.Select(n => w.FindName(n) as System.Windows.Controls.Button).First(k => k.IsVisible && (string)k.Content == Texts.T(c.Substring(1))) : w.FindName(c.Split('.')[0]); if (b is System.Windows.Controls.Panel) { var d = (DependencyObject)b; int n = int.Parse(c.Split('.')[1]); b = null; for (int i = 0; i < 200 && (b = Find(d, n)) == null; i++) Wait(50); }      // the rows come when the files are read
                ((System.Windows.Controls.Primitives.ButtonBase)b).RaiseEvent(new RoutedEventArgs(System.Windows.Controls.Primitives.ButtonBase.ClickEvent)); Wait(400);
            }
            if (closed) return; if (end == "!") while (m.busy && !closed) Wait(50); if (closed) return;
            var p = new System.Windows.Media.Imaging.RenderTargetBitmap(1920, 1140, 144, 144, System.Windows.Media.PixelFormats.Pbgra32); p.Render(w);
            var q = new System.Windows.Media.Imaging.PngBitmapEncoder(); q.Frames.Add(System.Windows.Media.Imaging.BitmapFrame.Create(p)); using (var s = File.Create(file)) q.Save(s);
            File.WriteAllText(file + ".txt", m.scene + "\r\n" + ((System.Windows.Controls.TextBlock)w.FindName("Big")).Text + "\r\n" + ((System.Windows.Controls.TextBlock)w.FindName("Note")).Text + "\r\n" + (((System.Windows.Controls.Button)w.FindName("Go")).IsVisible ? ((System.Windows.Controls.Button)w.FindName("Go")).Content : ""), Encoding.UTF8);
            var said = new List<string>(); foreach (var n in new[] { "ModsHere", "ModsThere" }) Words((DependencyObject)w.FindName(n), n, said); File.WriteAllLines(file + ".liste.txt", said, Encoding.UTF8);
            if (!m.busy) w.Close();
        }
        // What is written in a list of the window: «ModsThere|text|…», «ModsThere|button|…».
        static void Words(DependencyObject d, string name, List<string> l)
        {
            var b = d as System.Windows.Controls.Button; if (b != null) { l.Add(name + "|button|" + b.Content); return; }
            var t = d as System.Windows.Controls.TextBlock; if (t != null) l.AddRange(t.Inlines.OfType<System.Windows.Documents.Run>().Where(r => r.Text.Trim() != "").Select(r => name + "|text|" + r.Text.Trim()));
            for (int i = 0; i < System.Windows.Media.VisualTreeHelper.GetChildrenCount(d); i++) Words(System.Windows.Media.VisualTreeHelper.GetChild(d, i), name, l);
        }
        static DependencyObject Find(DependencyObject d, int n) { var l = new List<DependencyObject>(); All(d, l); return n < l.Count ? l[n] : null; }
        static void All(DependencyObject d, List<DependencyObject> l) { for (int i = 0; i < System.Windows.Media.VisualTreeHelper.GetChildrenCount(d); i++) { var c = System.Windows.Media.VisualTreeHelper.GetChild(d, i); if (c is System.Windows.Controls.Button) l.Add(c); else All(c, l); } }
    }
#endif
}
