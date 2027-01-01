// Sacra Ancaria launcher. Copyright (C) 2026 Bardur. GPL-3.0-or-later, see LICENSE.
// Double click: the window. From a script: --install | --repair | --remove | --status, with --game DIR, --parts DIR, --lang en|it|de|fr|es|pl|cs|ja|pt,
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
            if (a.TryGetValue("culture", out x)) System.Globalization.CultureInfo.DefaultThreadCurrentCulture = Thread.CurrentThread.CurrentCulture = new System.Globalization.CultureInfo(x); if (a.TryGetValue("fail-after", out x)) Engine.FailAfter = long.Parse(x); if (a.TryGetValue("fail-code", out x)) Engine.FailCode = Convert.ToInt32(x, 16);
            a.TryGetValue("die-at", out Engine.DieAt); if (a.TryGetValue("free", out x)) Engine.FreeSpace = long.Parse(x); if (a.TryGetValue("choices", out x)) Engine.ChoicesDir = x; a.TryGetValue("disk", out Engine.Disk);
            if (a.TryGetValue("desktop", out x)) Home.Desktop = x; if (a.TryGetValue("entry", out x)) Home.Entry = x; if (a.TryGetValue("latest", out x)) m.latest = x; if (a.TryGetValue("news", out x)) m.news = x; if (a.TryGetValue("tips", out x)) m.tips = x; if (a.TryGetValue("key", out x)) m.key = File.ReadAllText(x);
            Play.Page = u => log("would open " + u); if (a.TryGetValue("page", out x)) m.page = x;                // a trial never opens the browser
            if (a.ContainsKey("no-start")) Play.Open = i => log("would open " + i.FileName + " " + i.Arguments); if (a.TryGetValue("virtual", out x)) Modes.Virtual = x; if (a.TryGetValue("most", out x)) Copies.Most = long.Parse(x); if (a.TryGetValue("spare", out x)) Copies.Spare = long.Parse(x);
            if (a.TryGetValue("patience", out x)) MainWindow.Patience = int.Parse(x); if (a.TryGetValue("soon", out x)) MainWindow.Soon = int.Parse(x); if (a.ContainsKey("picture")) MainWindow.Raise = w => log("the window comes forward");      // a trial never takes the keyboard
            MainWindow.Yes = a.ContainsKey("yes"); Home.Admin = w => { log("administrator: " + w); if (a.ContainsKey("no-admin")) return false; using (var p = Process.Start(new ProcessStartInfo(Home.Me, w) { UseShellExecute = false })) { p.WaitForExit(); return p.ExitCode == 0; } };
            MainWindow.More = string.Concat(new[] { "log", "desktop", "entry", "latest", "news", "tips", "page", "key", "virtual", "originals", "downloads", "places", "roots", "pick", "picture", "end" }.Where(a.ContainsKey).Select(k => " --" + k + " \"" + a[k] + "\"")) + (a.ContainsKey("no-start") ? " --no-start" : "");
            if (a.TryGetValue("places", out x)) { string l = x; Finder.Places = () => l.Split('|').Where(Finder.IsGame); } if (a.TryGetValue("roots", out x)) { string l = x; Finder.Disks = () => l.Split('|'); } if (a.TryGetValue("pick", out x)) Folder.Shown = x;      // where a trial looks, and the folder it shows by hand
            if (a.TryGetValue("steam", out x)) { log("found " + Finder.InSteam(x).FirstOrDefault()); return 0; }
            if (a.TryGetValue("disks", out x)) { log("found " + Finder.Everywhere(x.Split('|'), d => GameExe.Good(m, d), CancellationToken.None)); return 0; }
            if (a.TryGetValue("copy", out x)) { bool plain; x = Save.Copy(x, new List<string> { a["to"] }, m.nuova, log, out plain); log("copied " + x + (plain ? " plain" : "")); return 0; }
            if (a.TryGetValue("script", out x)) { try { Util.WriteAll(a["to"], Stables.Script(Util.Read(x), m.nuova)); log("script done"); } catch (NotThese e) { log("script left as it is: " + e.Message); } return 0; }
            if (a.TryGetValue("soldiers", out x)) { try { var two = Soldiers.Script(Util.Read(x + "\\FunkCode.bin"), Util.Read(x + "\\Vectoren.bin"), m.nuova.soldiers); for (int i = 0; i < 2; i++) Util.WriteAll(a["to"] + "\\" + Soldiers.Files[i], two[i]); log("soldiers done"); } catch (NotThese e) { log("soldiers left out: " + e.Message); } return 0; }
            if (a.ContainsKey("saves")) { foreach (var s in Copies.Now(a["game"], true, log)) log("save " + s.Name + "|" + s.Hero + "|" + s.Level + "|" + s.When.ToString("s") + "|" + (s.Picture != null) + "|" + s.Mode + "|" + s.Path); return 0; }
            if (a.TryGetValue("back", out x)) { log("back " + Copies.Back(Copies.All(a["game"], log).First(s => s.Own == x), a["game"], log)); return 0; }
            if (a.ContainsKey("ways")) { var g = a["game"]; var e = new Engine(m, g) { Log = log }; if (a["ways"] != "") Modes.Set(g, a["ways"], log); e.Ways(a.ContainsKey("again")); log("way " + Modes.Get(g) + (e.Plain ? ", plain" : "") + "; there are " + string.Join(" ", Modes.Every.Where(y => Modes.Has(g, y)))); return 0; }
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
            if (new[] { "tongues", "tongue-in", "tongue-on", "tongue-out", "hunt" }.Any(a.ContainsKey))
                try
                {
                    var e = new Engine(m, a["game"]) { Log = log }; if (a.TryGetValue("tongues", out x) && x != "") Languages.Settle(e, x == "repair"); foreach (var n in e.Notes) log("note " + n);
                    if (a.ContainsKey("hunt")) { var h = Pack.Look(a["hunt"]); log("hunt " + string.Join("|", h.File, string.Join(" ", h.In), h.Coming ? "coming" : "", h.Broken)); }
                    if (a.TryGetValue("tongue-in", out x)) using (var p = new Pack(a["pack"])) { log("pack " + string.Join(" ", p.In) + (p.Is(Languages.Own(e)) ? "" : ", not a pack")); if (x != "") log("in " + x + "|" + Languages.Take(e, p, x)); }
                    if (a.TryGetValue("tongue-on", out x)) Languages.Choose(e, x); if (a.TryGetValue("tongue-out", out x)) Languages.Drop(e, x);
                    log("serves " + Languages.Serves(a["game"])); foreach (var t in Languages.All(e)) log("tongue " + string.Join("|", t.Folder, t.Name, t.On ? "on" : "", t.Ready ? "ready" : "", t.Added ? "added" : "", t.Speaks ? "speaks" : "")); return 0;
                }
                catch (Exception e) { log("NOT DONE: " + (e is SetupError ? "[" + ((SetupError)e).Key + "] " : "") + Texts.Of(e)); if (!(e is SetupError)) log(e.ToString()); return 1; }
            if (a.TryGetValue("asks", out x)) { var e = new Engine(m, a["game"]); int yes = 0; for (int i = int.Parse(x); i > 0; i--) if (e.Running()) yes++; log("open " + yes + " of " + x); return 0; }
            if (a.ContainsKey("settle")) { Home.Settle(a["game"]); return 0; }
            if (a.ContainsKey("leave")) { Home.Leave(); return 0; }
#endif
            string game = a.ContainsKey("game") ? a["game"] : null;
            if (a.ContainsKey("share") || a.ContainsKey("unshare")) try { Engine.Share(m, game, a.ContainsKey("share")); log((a.ContainsKey("share") ? "shared " : "no longer shared ") + game); return 0; } catch (Exception e) { log(e.ToString()); return 1; }
            foreach (var verb in new[] { "install", "repair", "remove", "status" })
                if (a.ContainsKey(verb))
                    try
                    {
                        var e = new Engine(m, game ?? Finder.Find(d => GameExe.Good(m, d))) { Log = log };
                        if (e.Finish()) e = new Engine(m, e.Game) { Log = log };
                        if (verb == "remove") { if (e.Phase != "none") e.Remove(); else if (!a.ContainsKey("quiet")) throw new SetupError("not_installed"); }
                        else if (verb == "status") log("status " + e.Phase + " " + e.Installed + (e.HasNew ? " new" : "") + (e.Broken().Count > 0 ? " broken " + string.Join(", ", e.Broken()) : ""));
                        else e.Install(new Options { Elf = !a.ContainsKey("no-elf") && (a.ContainsKey("elf") || e.Current != null && e.Current.elf), Lang = Texts.Code, PartDirs = parts }, verb == "repair");
                        foreach (var n in e.Notes) log("note " + n);
                        log("OK " + verb); return 0;
                    }
                    catch (Exception e) { log("NOT DONE: " + ((e as SetupError) != null ? "[" + ((SetupError)e).Key + "] " : "") + Texts.Of(e)); if (!(e is SetupError)) log(e.ToString()); return 1; }

            bool again = a.ContainsKey("go"), away = a.ContainsKey("uninstall"); string home = again || away ? null : Home.Newer();
            if (home != null) try { using (Process.Start(new ProcessStartInfo(home, string.Join(" ", args.Select(t => "\"" + t.TrimEnd('\\') + "\"")) + " --parts \"" + AppDomain.CurrentDomain.BaseDirectory + ".\"") { UseShellExecute = false })) { } return 0; } catch (Exception e) { log(e.ToString()); }
            using (var one = new Mutex(false, One.Name))
            {
                Func<int, bool> take = ms => { try { return one.WaitOne(ms); } catch (AbandonedMutexException) { return true; } };
                bool mine = take(again ? 15000 : 0), heard = !mine && One.Ask(away, true);                                 // started again by itself: the first one is closing
                for (int i = 0; i < 15 && away && !mine && !heard; i++) { mine = take(1000); heard = !mine && One.Ask(away, false); }    // the window there may be too busy to hear: it is asked again
                if (!mine) return 0;
                if (Home.AtHome) Home.Sweep();
                log("launcher " + Home.Mine + (Home.AtHome ? ", at home" : ", from " + AppDomain.CurrentDomain.BaseDirectory));
                var app = new Application(); app.DispatcherUnhandledException += (o, e) => { log(e.Exception.ToString()); e.Handled = true; };
                var w = new MainWindow(m, game, parts, log, logFile, memory);
#if TEST
                if (a.TryGetValue("picture", out x)) { string c; a.TryGetValue("click", out c); Shot.Take(w, x, c, a.ContainsKey("go"), a.ContainsKey("end") ? a["end"] : ""); return 0; }
#endif
                w.W.ContentRendered += (o, e) => w.Begin(again, away);
                int code = app.Run(w.W); one.ReleaseMutex(); return code;
            }
        }
    }

    // One program at a time for each user. The one that is opened after it asks the window that is there, maybe minimized, to come forward, and to take the mod away if that is
    // what Windows was asked for («Uninstall»).
    static class One
    {
        delegate bool Each(IntPtr w, IntPtr x);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int RegisterWindowMessage(string name);
        [DllImport("user32.dll")] static extern bool EnumWindows(Each each, IntPtr x);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetWindowText(IntPtr w, StringBuilder text, int room);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern bool SetProp(IntPtr w, string name, IntPtr what);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr GetProp(IntPtr w, string name);
        [DllImport("user32.dll")] static extern IntPtr SendMessageTimeout(IntPtr w, int message, IntPtr what, IntPtr x, int how, int ms, out IntPtr said);
        [DllImport("user32.dll")] static extern bool ChangeWindowMessageFilterEx(IntPtr w, int message, int how, IntPtr x);
        [DllImport("user32.dll")] static extern bool AllowSetForegroundWindow(int program);
        [DllImport("user32.dll")] static extern bool ShowWindow(IntPtr w, int how);
        [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr w);
        public static string Name { get { return "Local\\SacraAncaria-Launcher" + Util.Sha(Encoding.UTF8.GetBytes(Home.Dir.ToLowerInvariant())).Substring(0, 8); } }
        static int message; public static int Message { get { return message != 0 ? message : message = RegisterWindowMessage(Name); } }
        public static void Listen(IntPtr w) { SetProp(w, Name, new IntPtr(1)); ChangeWindowMessageFilterEx(w, Message, 1, IntPtr.Zero); }    // the window may have been opened as administrator, and who asks not

        // All the windows called like ours, first those that Listen has marked: another one of that name (a folder, a launcher of before) may be slow to answer. They are gathered before
        // the first is asked: looked for one after the other, as with FindWindowEx, the search ends at one that closes meanwhile.
        static List<IntPtr> Windows()
        {
            var all = new List<IntPtr>(); var t = new StringBuilder(32); EnumWindows((w, x) => { if (GetWindowText(w, t, t.Capacity) > 0 && t.ToString() == "Sacra Ancaria") all.Add(w); return true; }, IntPtr.Zero);
            return all.OrderBy(w => GetProp(w, Name) == IntPtr.Zero).ToList();
        }
        public static bool Ask(bool away, bool show)
        {
            AllowSetForegroundWindow(-1); IntPtr said; var all = Windows();                                                          // who has just been opened by the player may come forward, and hands that on
            foreach (var w in all) if (SendMessageTimeout(w, Message, new IntPtr(away ? 1 : 0), IntPtr.Zero, 2, 3000, out said) != IntPtr.Zero && said == new IntPtr(1)) return true;
            if (show && all.Count > 0) { ShowWindow(all[0], 9); SetForegroundWindow(all[0]); } return false;                                  // it does not know the question: a version before 0.9.4.2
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
        // Off the screen. `click`: names of buttons, one after the other; «!» waits for the end of the work, a number waits so many ms, «Scene:Name» shows that scene, «=help» is the small button that says so,
        // «Rows.2» the third button of that list, «Rows:Deutsch» the one with that word, «Drop:path|path» drags files in, «Until:Name» waits for that scene, «Say:key» shows that sentence, «?» writes down what the window is like.
        public static void Take(MainWindow m, string file, string click, bool go, string end)
        {
            SynchronizationContext.SetSynchronizationContext(new System.Windows.Threading.DispatcherSynchronizationContext(m.W.Dispatcher)); bool closed = false; m.W.Closed += (o, e) => closed = true;
            System.Windows.Media.RenderOptions.ProcessRenderMode = System.Windows.Interop.RenderMode.SoftwareOnly;      // the graphics card may be busy with something else
            var w = m.W; w.WindowStartupLocation = WindowStartupLocation.Manual; w.Left = -9000; w.Top = 0; w.Width = 1400; w.Height = 820; w.ShowActivated = false; w.ShowInTaskbar = false; w.Show(); m.Begin(go, false); Wait(1500);
            foreach (var c in (click ?? "").Split(new[] { ',' }, StringSplitOptions.RemoveEmptyEntries))
            {
                int ms; if (closed) return; if (c == "!") { while (m.busy && !closed) Wait(50); Wait(200); continue; }
                if (int.TryParse(c, out ms)) { Wait(ms); continue; } if (c == "?") { Home.Log("now " + m.scene + ", " + w.WindowState); continue; }
                if (c.StartsWith("Say:")) { m.Say(c.Substring(4)); Wait(300); continue; }
                if (c.StartsWith("Until:")) { for (int i = 0; i < 600 && !closed && m.scene.ToString() != c.Substring(6); i++) Wait(50); continue; }
                if (c.StartsWith("Drop:")) { m.Give(c.Substring(5).Split('|')); Wait(300); continue; }
                if (c.StartsWith("Scene:")) { m.scene = (Scene)Enum.Parse(typeof(Scene), c.Substring(6)); m.Show(); Wait(300); continue; }
                object b = c.StartsWith("=") ? new[] { "B1", "B2", "B3", "B4" }.Select(n => w.FindName(n) as System.Windows.Controls.Button).First(k => k.IsVisible && (string)k.Content == Texts.T(c.Substring(1))) : w.FindName(c.Split('.', ':')[0]);
                if (b is System.Windows.Controls.Panel) { var d = (DependencyObject)b; string which = c.Substring(((FrameworkElement)b).Name.Length + 1); b = null; for (int i = 0; i < 200 && (b = Find(d, which)) == null; i++) Wait(50); }      // the rows come when the files are read
                ((System.Windows.Controls.Primitives.ButtonBase)b).RaiseEvent(new RoutedEventArgs(System.Windows.Controls.Primitives.ButtonBase.ClickEvent)); Wait(400);
            }
            if (closed) return; if (end == "!") while (m.busy && !closed) Wait(50); if (closed) return;
            var p = new System.Windows.Media.Imaging.RenderTargetBitmap(2100, 1230, 144, 144, System.Windows.Media.PixelFormats.Pbgra32); p.Render(w);
            var q = new System.Windows.Media.Imaging.PngBitmapEncoder(); q.Frames.Add(System.Windows.Media.Imaging.BitmapFrame.Create(p)); using (var s = File.Create(file)) q.Save(s);
            File.WriteAllText(file + ".txt", m.scene + "\r\n" + ((System.Windows.Controls.TextBlock)w.FindName("Big")).Text + "\r\n" + ((System.Windows.Controls.TextBlock)w.FindName("Note")).Text + "\r\n" + (((System.Windows.Controls.Button)w.FindName("Go")).IsVisible ? ((System.Windows.Controls.Button)w.FindName("Go")).Content : ""), Encoding.UTF8);
            var said = new List<string>(); foreach (var n in new[] { "ModsHere", "ModsThere", "LangSay", "RowsTitle", "RowsText", "Rows", "News1", "News2", "B1", "B2", "B3", "B4" }) Words((DependencyObject)w.FindName(n), n, said); Cut(w, said); File.WriteAllLines(file + ".liste.txt", said, Encoding.UTF8);
            if (!m.busy) w.Close();
        }
        // What is written in a list of the window: «ModsThere|text|…», «ModsThere|button|…»; of a tile all its lines, «*» if it is the chosen one, «-» if it cannot be pressed.
        static void Words(DependencyObject d, string name, List<string> l)
        {
            if (d is UIElement && !((UIElement)d).IsVisible) return; var b = d as System.Windows.Controls.Button; if (b != null) { l.Add(name + "|button|" + (b.Content as string ?? Tile(b))); return; }
            var t = d as System.Windows.Controls.TextBlock; if (t != null) l.AddRange(t.Inlines.OfType<System.Windows.Documents.Run>().Where(r => r.Text.Trim() != "").Select(r => name + "|text|" + r.Text.Trim().Replace("\n", " ")));
            for (int i = 0; i < System.Windows.Media.VisualTreeHelper.GetChildrenCount(d); i++) Words(System.Windows.Media.VisualTreeHelper.GetChild(d, i), name, l);
        }
        // What does not fit: «cut|text» for a button or a line of text that ends before its end, «scroll|name» for a list that has more than it shows.
        static void Cut(DependencyObject d, List<string> l)
        {
            if (d is UIElement && !((UIElement)d).IsVisible) return; var t = d as System.Windows.Controls.TextBlock; var b = d as System.Windows.Controls.Button; var s = d as System.Windows.Controls.ScrollViewer;
            if (s != null && s.ComputedVerticalScrollBarVisibility == Visibility.Visible) { var c = s.Content as FrameworkElement; l.Add("scroll|" + (c == null ? "" : c.Name)); }
            if (t != null || b != null)
            {
                var e = (FrameworkElement)d; var r = new Rect(e.RenderSize); bool cut = false, inside = false; if (t != null && t.TextTrimming != TextTrimming.None) { var c = new System.Windows.Controls.TextBlock { Text = t.Text, FontFamily = t.FontFamily, FontSize = t.FontSize }; c.Measure(new Size(9999, 9999)); cut = c.DesiredSize.Width > t.ActualWidth + 1; }
                for (DependencyObject p = d; p != null && !cut; p = System.Windows.Media.VisualTreeHelper.GetParent(p))
                {
                    var v = p as System.Windows.Media.Visual; if (v == null) break; inside |= p is System.Windows.Controls.ScrollContentPresenter; var g = System.Windows.Media.VisualTreeHelper.GetClip(v); if (g == null) continue; var q = p == d ? r : e.TransformToAncestor(v).TransformBounds(r);
                    cut = q.Left < g.Bounds.Left - 1 || q.Right > g.Bounds.Right + 1 || !inside && (q.Top < g.Bounds.Top - 1 || q.Bottom > g.Bounds.Bottom + 1);      // inside a list that scrolls only the sides count
                }
                if (cut) l.Add("cut|" + (t != null ? t.Text : b.Content as string ?? b.Name));
            }
            for (int i = 0; i < System.Windows.Media.VisualTreeHelper.GetChildrenCount(d); i++) Cut(System.Windows.Media.VisualTreeHelper.GetChild(d, i), l);
        }
        static string Tile(System.Windows.Controls.Button b) { var l = new List<string>(); var p = b.Content as DependencyObject; if (p != null) Words(p, "", l); return string.Join(" / ", l.Select(x => x.Split('|')[2])) + (b.Tag as string == "on" ? " *" : "") + (b.IsEnabled ? "" : " -"); }
        static DependencyObject Find(DependencyObject d, string which)
        {
            int n; var l = new List<DependencyObject>(); All(d, l); if (int.TryParse(which, out n)) return n < l.Count ? l[n] : null;
            return l.Find(x => (((System.Windows.Controls.Button)x).Content as string ?? Tile((System.Windows.Controls.Button)x)).Contains(which));
        }
        static void All(DependencyObject d, List<DependencyObject> l) { for (int i = 0; i < System.Windows.Media.VisualTreeHelper.GetChildrenCount(d); i++) { var c = System.Windows.Media.VisualTreeHelper.GetChild(d, i); if (c is System.Windows.Controls.Button) l.Add(c); else All(c, l); } }
    }
#endif
}
