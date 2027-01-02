// Sacra Ancaria launcher. Copyright (C) 2026 Bardur. GPL-3.0-or-later, see LICENSE.
// The window. At any moment there is one big button, and it does the next thing: install, go on, update, play. What to show is decided
// in one place (Look) from what is on the computer, so that the window can be closed and opened again at any point. While somebody plays it stays open, behind the game,
// and asleep (Attend); when the game is over it comes forward and looks at everything again, as if it had just been opened.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Threading;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Markup;
using System.Windows.Media;
using System.Windows.Media.Animation;
using System.Windows.Media.Imaging;
using System.Windows.Shell;
using System.Windows.Threading;

namespace SacraAncaria
{
    public enum Scene { Search, NoGame, BadExe, Ready, NoSpace, Half, Work, Self, Remove, Removed, Done, Play, Update, Broken, Off, Running, Starting, NotStarted, Problem, Tongue }

    public class MainWindow
    {
        public readonly Window W; public bool busy; public Scene scene = Scene.Search;
        readonly Manifest m; readonly List<string> parts; readonly Action<string> log; readonly string logFile; readonly Memory mem;
        Engine engine; string game, reason, mode = Modes.Old, page = ""; List<string> notes = new List<string>(); Release newer; Action again;
        CancellationTokenSource stop; bool dx12 = true, later, fresh, removed, leaving; int percent; double left; int slide; string flash; Parcel parcel;
        string speaks, wanted; Pack.Hunt hunt = new Pack.Hunt(); bool elsewhere;                       // the language of the game, the one that is being put in, the pack it comes from; elsewhere: it is not where I look for it
        List<string> altered = new List<string>();                             // files of the game that somebody changed in their place
        string waiting; bool ours, asking;                                     // the folder of the game that is open now; it was started from here, so the window goes and comes back; a question is on the screen
        readonly DispatcherTimer slides = new DispatcherTimer { Interval = TimeSpan.FromSeconds(7) }, watch = new DispatcherTimer { Interval = TimeSpan.FromSeconds(2) };
        const string PANEL = "Sacra Ancaria - Impostazioni.exe";
        static readonly Dictionary<string, string> Cards = new Dictionary<string, string> { { "Old", Modes.Old }, { "Own", Modes.Own }, { "New", Modes.New }, { "NewOwn", Modes.NewOwn } };      // the four ways to play, by the names of their cards
        T E<T>(string n) where T : class { return W.FindName(n) as T; }
        static string T(string k, params object[] a) { return Texts.T(k, a); }

        public MainWindow(Manifest manifest, string start, List<string> parts, Action<string> log, string logFile, Memory memory)
        {
            m = manifest; this.parts = parts; this.log = log; this.logFile = logFile; mem = memory;
            using (var s = typeof(MainWindow).Assembly.GetManifestResourceStream("Launcher.xaml")) W = (Window)XamlReader.Load(s);
            Pictures(); Letters(null); W.TaskbarItemInfo = new TaskbarItemInfo();
            var area = SystemParameters.WorkArea; double k = Math.Min(1.25, Math.Min(area.Width / 1400, area.Height / 820) * (area.Height < 900 ? 0.97 : 0.87)); W.Width = 1400 * k; W.Height = 820 * k;
            E<Button>("Lang").Click += (o, e) => Turn(page == "tongues" ? "" : "tongues");
            E<Border>("Head").MouseLeftButtonDown += (o, e) => { try { W.DragMove(); } catch (InvalidOperationException) { } };
            E<Button>("Min").Click += (o, e) => W.WindowState = WindowState.Minimized; E<Button>("Quit").Click += (o, e) => W.Close();
            E<Button>("Go").Click += (o, e) => Main(); E<Button>("Back").Click += (o, e) => Turn(page == "copies" ? "saves" : page == "ways" ? "mods" : page == "steps" ? "tongues" : ""); E<Button>("Back2").Click += (o, e) => Turn(""); E<Button>("Pick").Click += (o, e) => Choose(); E<Button>("All1").Click += (o, e) => Turn("changes"); E<Button>("All2").Click += (o, e) => Turn("changes");
            W.AllowDrop = true; W.DragOver += (o, e) => { e.Effects = Playable && !busy && e.Data.GetDataPresent(DataFormats.FileDrop) ? DragDropEffects.Copy : DragDropEffects.None; e.Handled = true; }; W.Drop += (o, e) => { var l = e.Data.GetData(DataFormats.FileDrop) as string[]; if (l != null) Later(() => Give(l)); };
            for (int i = 1; i < 5; i++) { var b = E<Button>("B" + i); b.Click += (o, e) => { var a = b.Tag as Action; if (a != null) a(); }; }
            foreach (var x in Cards) { string to = x.Value; E<RadioButton>(x.Key).Click += (o, e) => Choose(to); }
            W.Closing += (o, e) => { if (busy && scene != Scene.Remove && stop != null) { leaving = true; stop.Cancel(); } else if (busy && scene == Scene.Starting) leaving = true; if (busy) e.Cancel = true; };
            W.Closed += (o, e) => { if (removed) Home.Leave(); }; W.SourceInitialized += (o, e) => { var h = new WindowInteropHelper(W).Handle; One.Listen(h); HwndSource.FromHwnd(h).AddHook(Heard); };
            slides.Tick += (o, e) => Next(); slides.Start(); watch.Tick += (o, e) => { if (busy) return; if (Playable && scene != Scene.Problem && engine.Running()) Refresh(); else if (page == "mods" && Stamp() != told) { listed = null; Others(); } else if (page == "steps") Watch(); }; watch.Start();
            game = start; Next();
        }

        // ------------------------------------------------------------------ start

        public void Begin(bool go, bool uninstall)
        {
            Show();
            Task.Run(() => { bool b = Engine.DirectX12(); Later(() => { dx12 = b; if (!busy) Show(); }); }); Latest();
            Action then = () =>
            {
                if (engine == null || engine.ByHand) return;
                if (uninstall) Remove(); else if (go && (scene == Scene.Ready || scene == Scene.Half || scene == Scene.Update)) Work(false);
            };
            if (Finder.IsGame(game)) { Open(game); then(); } else Search(then);
        }
        // The newest version and the news, from the page of the project: when this program is opened, and again after each game.
        void Latest()
        {
            Task.Run(() =>
            {
                var r = Online.Newer(m, Home.Mine, log, CancellationToken.None); var t = Online.News(m, log, CancellationToken.None); var l = Online.Suggested(m, log, CancellationToken.None);
                Later(() => { newer = r; if (t != null) mem.news = t; if (l != null) mem.tips = l; if ((t != null || l != null) && Home.There) Home.Save(mem); if (!busy) Refresh(); });
            });
        }
        void Later(Action a) { W.Dispatcher.BeginInvoke(a); }
        void Turn(string p) { if (parcel != null) { parcel.Dispose(); parcel = null; } page = p; flash = null; listed = null; Show(); }

        bool Good(string dir) { return GameExe.Good(m, dir); }
        // far: asked for with the button. Then a Sacred that will not do is no answer: first the folder that is open, where the right one may be back, then the usual places, then every disk.
        string Hunt(string now, bool far, CancellationToken t)
        {
            if (!Finder.IsGame(now)) now = null; if (now != null && Good(now)) return now;
            string near = Finder.Find(Good); if (near != null && (!far || Good(near))) return near;
            string any = Finder.Everywhere(Finder.Disks(), Good, t); return any != null && Good(any) ? any : now ?? near ?? any;
        }
        async void Search(Action then = null, bool far = false)
        {
            scene = Scene.Search; busy = true; stop = new CancellationTokenSource(); Show(); var t = stop.Token; string now = game;
            string found = await Task.Run(() => Hunt(now, far, t));
            busy = false; if (leaving) { W.Close(); return; }
            Open(found); if (then != null && found != null) then();
        }

        void Open(string dir)
        {
            engine = null; altered = new List<string>(); game = Finder.IsGame(dir) ? dir : null; reason = null; notes.Clear(); page = "";
            if (game != null)
                try
                {
                    engine = new Engine(m, game) { Log = log }; log(GameExe.Of(m, game).Say()); if (engine.Exe() == null) log("beside it: " + GameExe.Beside(game));
                    if (engine.Finish()) { engine = new Engine(m, game) { Log = log }; notes.Add("finished"); }
                    if (Playable && !engine.Running()) { try { engine.Back(); } catch (Exception e) { log(e.ToString()); } try { Mods.Settle(game, log); Languages.Settle(engine); engine.Ways(); notes.AddRange(engine.Notes); } catch (Exception e) { log(e.ToString()); } string g = game; Task.Run(() => { try { Mods.Mark(g, log); var l = Mods.Altered(g); Later(() => { if (game == g) { altered = l; if (!busy) Words(); } }); } catch (Exception e) { log(e.ToString()); } }); }
                    if (mem.game != game) { mem.game = game; if (Home.There) Home.Save(mem); }
                    mode = Modes.Get(game); Letters(game); log("game: " + game + ", " + engine.Phase + (engine.ByHand ? ", by hand" : "") + ", " + mode);
                }
                catch (Exception e) { log(e.ToString()); reason = Texts.Of(e); }
            Refresh(); Keep();
        }

        // ------------------------------------------------------------------ what is there, and what comes next

        public void Refresh() { scene = Look(); Hear(); Show(); slides.IsEnabled = watch.IsEnabled = scene != Scene.Running; if (scene == Scene.Running) Attend(); }
        void Hear() { if (speaks != null && scene == Scene.Running) return; try { speaks = Playable ? Languages.Now(engine, Languages.Own(engine)) : null; } catch (Exception e) { log(e.ToString()); speaks = null; } }
        // The copies of the saved games, while the window stays free; only of a game this program was allowed to touch.
        void Keep()
        {
            if (!Playable || scene == Scene.Running) return; string g = game;
            Task.Run(() => { if (Copies.Make(g, log) > 0) Later(() => { if (page == "saves" || page == "copies") Show(); }); });
        }
        // No game, or one this version cannot work with: whoever is stopped there would never hear of a version that can.
        bool Stuck { get { return game == null || reason == null && engine != null && engine.Exe() == null; } }
        Scene Look()
        {
            if (Stuck && newer != null && !later) return Scene.Update;
            if (game == null) return Scene.NoGame;
            if (reason != null || engine == null) return Scene.Problem;
            if (engine.Exe() == null) return Scene.BadExe;
            if (waiting == game || engine.Running()) return Scene.Running;
            if (engine.ByHand || engine.Phase == "installed")
            {
                if (File.Exists(Path.Combine(game, "ddraw.dll" + Engine.OFF)) && !File.Exists(Path.Combine(game, "ddraw.dll"))) return Scene.Off;
                if (engine.ByHand) return Scene.Play;
                if (!later && (newer != null || engine.Installed != m.version)) return Scene.Update;
                if (engine.Broken().Count > 0) return Scene.Broken;
                return fresh ? Scene.Done : Scene.Play;
            }
            if (engine.Phase != "none") return Scene.Half;
            return Short() ? Scene.NoSpace : removed ? Scene.Removed : Scene.Ready;
        }
        Options Chosen() { return new Options { Elf = engine.Current != null && engine.Current.elf, Lang = Texts.Code, PartDirs = parts }; }
        long Need() { return engine.Needed(Chosen()) + (300L << 20); }
        bool Short() { return engine.Free() < Need(); }
        bool Playable { get { return engine != null && (engine.ByHand || engine.Phase == "installed"); } }

        void Main()
        {
            if (busy && scene != Scene.Work && scene != Scene.Self && scene != Scene.Tongue) return; flash = null;
            switch (scene)
            {
                case Scene.NoGame: case Scene.BadExe: Browse(); break;
                case Scene.Ready: case Scene.Half: case Scene.Update: case Scene.Removed: Work(false); break;
                case Scene.Broken: Work(true); break;
                case Scene.Work: case Scene.Self: case Scene.Tongue: if (stop != null) { E<Button>("Go").IsEnabled = false; stop.Cancel(); } break;
                case Scene.Off: Try(() => { foreach (var n in new[] { "version.dll", "ddraw.dll" }) { string f = Path.Combine(game, n); if (File.Exists(f + Engine.OFF) && !File.Exists(f)) Util.Move(f + Engine.OFF, f); } }); Open(game); break;
                case Scene.NoSpace: Refresh(); break;
                case Scene.Problem: var a = again; again = null; reason = null; if (a != null) a(); else Open(game); break;
                case Scene.Play: case Scene.Done: case Scene.NotStarted: Start(); break;
            }
        }
        void Try(Action a) { try { a(); } catch (Exception e) { log(e.ToString()); reason = Texts.Of(e); } }

        // ------------------------------------------------------------------ the work

        async void Work(bool repair, bool? elf = null)
        {
            page = ""; if (newer != null && !later) { Renew(); return; }
            if (!await Allowed()) { again = () => Work(repair, elf); return; } Home.Settle(game); Home.Save(mem); removed = false;      // from here on the program stays, also when the window is closed half way, and remembers the folder
            var o = Chosen(); if (elf != null) o.Elf = elf.Value; bool first = engine.Phase == "none", same = engine.Phase == "installed" && engine.Installed == m.version;
            if (await Run(Scene.Work, e => { Copies.Make(e.Game, log); e.Install(o, repair); })) { fresh = first || !same; if (same && elf == null) notes.Insert(0, "done_repair"); removed = false; mode = Modes.Get(game); Home.SizeIs(m.files.Sum(i => i.size)); Refresh(); }
            else again = () => Work(repair, elf);
        }
        async void Remove()
        {
            if (asking) return; asking = true; bool yes = Yes || MessageBox.Show(W, T("x_ask"), "Sacra Ancaria", MessageBoxButton.YesNo, MessageBoxImage.Question, MessageBoxResult.No) == MessageBoxResult.Yes; asking = false; if (!yes) return;
            page = ""; if (!await Allowed()) { again = Remove; return; } bool open = mem.shared == game;
            if (!await Run(Scene.Remove, e => { Copies.Make(e.Game, log); e.Remove(); if (open) Home.Admin("--unshare " + Which); })) { again = Remove; return; }
            if (Directory.Exists(Copies.Dir)) notes.Add("k_left|" + Copies.Dir); removed = true; mode = Modes.Old; mem.copies.Clear(); mem.shared = null; Refresh();
        }
        string Which { get { return "--game \"" + game + "\" --log \"" + logFile + "\""; } }

        // The game is in a folder where only the administrator writes: Windows asks once, and from then on whoever plays may write there (Engine.Share).
        async Task<bool> Allowed()
        {
            if (engine.CanWrite()) return true; busy = true; stop = null; Show();
            bool ok = await Task.Run(() => Home.Admin("--share " + Which) && engine.CanWrite()); busy = false; if (leaving) { W.Close(); return false; }
            if (ok) { mem.shared = game; Home.Save(mem); return true; }
            reason = T("no_rights", game); scene = Scene.Problem; Show(); return false;
        }

        async Task<bool> Run(Scene what, Action<Engine> job)
        {
            scene = what; busy = true; stop = new CancellationTokenSource(); percent = 0; left = -1; reason = null; notes.Clear(); Show();
            long at = 0, all = 1; var clock = Stopwatch.StartNew(); var seen = new Queue<KeyValuePair<double, long>>(); double said = -9;
            engine.Stop = stop.Token; engine.Notes.Clear(); engine.Progress = (k, a, d, t) => { all = Math.Max(1, t); at = d; };
            var timer = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(250) };
            timer.Tick += (o, e) =>
            {
                double now = clock.Elapsed.TotalSeconds; long d = at; seen.Enqueue(new KeyValuePair<double, long>(now, d)); while (seen.Count > 2 && now - seen.Peek().Key > 20) seen.Dequeue();
                E<ProgressBar>("Bar").Value = 1000.0 * d / all; W.TaskbarItemInfo.ProgressValue = (double)d / all; percent = (int)(100.0 * d / all);
                if (now > 6 && now - said > 3) { double v = (d - seen.Peek().Value) / Math.Max(0.1, now - seen.Peek().Key); left = v > 1000 ? (all - d) / v : -1; said = now; }
                Words();
            };
            timer.Start(); Exception wrong = null; var eng = engine;
            try { await Task.Run(() => { using (new Awake()) job(eng); }); } catch (Exception e) { wrong = e; log((e is OperationCanceledException) ? "stopped" : e.ToString()); }
            timer.Stop(); busy = false; notes = eng.Notes.Distinct().ToList();
            try { engine = new Engine(m, game) { Log = log }; } catch (Exception e) { log(e.ToString()); reason = Texts.Of(e); }
            if (leaving) { W.Close(); return false; }
            if (wrong is OperationCanceledException) { Refresh(); return false; }
            if (wrong != null) { reason = Texts.Of(wrong); scene = Scene.Problem; Show(); return false; }
            return true;
        }

        // A newer version of this program: it takes the place of the old one, starts and goes on by itself.
        async void Renew()
        {
            scene = Scene.Self; busy = true; stop = new CancellationTokenSource(); percent = 0; left = -1; Show(); var r = newer; Exception wrong = null; var t = stop.Token; string to = Path.Combine(Home.Dir, "download.exe");
            try
            {
                await Task.Run(() =>
                {
                    using (new Awake()) Online.Fetch(m, r, to, (d, all) => Later(() => { if (scene != Scene.Self) return; percent = (int)(100 * d / all); E<ProgressBar>("Bar").Value = 1000.0 * d / all; W.TaskbarItemInfo.ProgressValue = (double)d / all; }), t);
                    Home.Settle(game); Home.Swap(Util.Read(to)); Util.Delete(to);
                });
                removed = false; Again(Home.Exe, "--go");
            }
            catch (Exception e) { wrong = e; log(e.ToString()); }
            busy = false; if (leaving || wrong == null) { W.Close(); return; }
            if (wrong is OperationCanceledException) { Refresh(); return; }
            reason = Texts.Of(wrong); again = () => { reason = null; Work(false); }; scene = Scene.Problem; Show();
        }
        void Again(string exe, string what)
        {
            var i = new ProcessStartInfo(exe, what + " --game \"" + game + "\" --lang " + Texts.Code + " --home \"" + Home.Dir + "\" --games \"" + Copies.Dir + "\"" + string.Concat(parts.Select(p => " --parts \"" + p.TrimEnd('\\') + "\"")) + More) { UseShellExecute = true };
            Util.Patient(() => { using (Process.Start(i)) { } });                                    // just written: an antivirus reads it first
        }
        public static string More = ""; public static bool Yes;                // only for the tests: what a restart carries on, no question before removing

        // ------------------------------------------------------------------ playing

        public static int Patience = 240, Soon = 20;                           // how many half seconds the game has to appear; less than so many seconds: maybe it closed by itself
        async void Start()
        {
            page = ""; if (engine.Running()) { Refresh(); return; }                // it is open already, and the window says so
            scene = Scene.Starting; busy = true; stop = null; Show(); bool there = false; int gone = 0;
            try
            {
                await Task.Run(() => { Copies.Make(game, log); Modes.Set(game, mode, log); engine.Back(); engine.Fit(); }); var asked = DateTime.UtcNow; Play.Start(game);
                for (int i = 0; i < 2 * Patience && !there && gone < 24 && !leaving; i++) { await Task.Delay(250); there = engine.Running(); if (Play.Came(game, asked)) gone++; }      // six seconds: Steam may start it twice
            }
            catch (Exception e) { log(e.ToString()); }
            busy = false; if (leaving) { W.Close(); return; } log(there ? "the game is open, " + mode : gone > 0 ? "the game came and went at once" : "the game did not start");
            if (!there && gone > 0) { Ended(game, true, true); return; } ours = true;
            if (there) Refresh(); else { scene = Scene.NotStarted; Show(); if (W.WindowState == WindowState.Minimized) Front(); }
        }

        // The game is open: the timers rest, and Windows says when it is over. Then the copies of the saved games, the news and what is to be done next, as if this
        // program had just been opened; the window comes back if the game was started from here.
        async void Attend()
        {
            if (waiting == game) return; string g = waiting = game; var e = engine; DateTime began = DateTime.UtcNow, ended; uint code = 0; int id = e.Playing(); if (ours) Ahead(g, id); Rest(g);
            do { code = 0; began = await Play.Over(id, x => code = x) ?? began; ended = DateTime.UtcNow; await Task.Delay((ended - began).TotalSeconds < Soon ? 5000 : 1500); } while ((id = e.Playing()) != 0);      // Steam may start it twice, and the first one is over at once
            if (waiting != g) return; waiting = null; bool mine = ours; ours = false; if (game != g || busy) return;      // another folder was chosen meanwhile, or something is being done already: that looks again when it is over
            double s = (ended - began).TotalSeconds; bool fell = s < Soon || Play.Fell(code); try { fell |= new DirectoryInfo(g).GetFiles("SacredBild-crash-*.dmp").Any(f => f.LastWriteTimeUtc > began); } catch (Exception x) { log(x.ToString()); }
            log("the game is over, it was open for " + (int)s + " s" + (code != 0 ? ", with 0x" + code.ToString("X8") : "") + (fell ? ", maybe it closed by itself" : "")); Ended(g, fell, mine);
        }
        // Everything is looked at again: if a file is missing that is said, and the button brings it back.
        void Ended(string g, bool fell, bool mine)
        {
            later = fresh = false; flash = null; if (page == "") Open(g); else { Refresh(); Keep(); }
            if (fell && scene == Scene.Play) { flash = T("n_fell"); Words(); } Latest(); if (mine) Front();
        }
        // This window stays open where it is, and the game goes in front of it. Windows does not let a new window pass the one that was just clicked on unless that one agrees: so when
        // the game has its window it is brought forward from here, once, and only as long as nobody went elsewhere.
        async void Ahead(string g, int id)
        {
            for (int i = 0; i < 240 && ours && waiting == g && W.IsActive; i++) { if (Play.Forward(id)) { log("the front to the game"); return; } await Task.Delay(250); if (i % 4 == 3 || !Play.Alive(id)) id = engine.Playing(); }      // with four gigabytes the game is in a second program, a moment later
        }
        // It never comes forward before the end unless it is called, and the memory it was drawn with goes back to Windows.
        async void Rest(string g)
        {
            await Task.Delay(3500); if (waiting != g) return;
            GC.Collect(); GC.WaitForPendingFinalizers(); GC.Collect(); using (var p = Process.GetCurrentProcess()) EmptyWorkingSet(p.Handle);
        }
        [DllImport("psapi.dll")] static extern bool EmptyWorkingSet(IntPtr process);
#if TEST
        public void Say(string key) { flash = T(key); Show(); }
#endif

        // Above the other windows. Who gets the keyboard is up to Windows: nothing is taken from somebody who is writing elsewhere.
        public static Action<Window> Raise = w => { w.Topmost = true; w.Topmost = false; w.Activate(); };
        void Front() { if (W.WindowState == WindowState.Minimized) W.WindowState = WindowState.Normal; Raise(W); }

        // This program was opened a second time (One, in Program.cs): the window that is there comes forward, and takes the mod away if Windows was asked to.
        IntPtr Heard(IntPtr w, int message, IntPtr what, IntPtr x, ref bool done)
        {
            if (message != One.Message) return IntPtr.Zero; done = true; bool away = what != IntPtr.Zero; log("opened a second time" + (away ? ", to take the mod away" : ""));
            Later(() => { Front(); if (away && !busy && scene != Scene.Running && engine != null && !engine.ByHand && engine.Phase != "none") Remove(); }); return new IntPtr(1);
        }

        // One of the four was pressed. The first time a mode with the mods of others gets its folder, and Sacra Ancaria MOD may have to make some files again: that takes a moment.
        async void Choose(string what) { await Into(what, null); }
        async Task<bool> Into(string what, string said)
        {
            if (busy || engine == null) { Show(); return false; } if (engine.Running()) { mode = what; flash = null; Show(); return true; } string g = game, was = Modes.Get(g); var e = engine; bool first = !Modes.IsReady(g, what);
            if (!first && what != Modes.NewOwn && e.CanWrite()) { mode = what; flash = said; try { Modes.Set(g, what, log); } catch (Exception x) { log(x.ToString()); mode = was; flash = Texts.Of(x); } Show(); return mode == what; }
            mode = what; bool ok = false; await Do(t => { try { Modes.Set(g, what, log); e.Fit(); ok = true; } catch (Exception) { Modes.Set(g, was, log); throw; } return Told(e, said ?? (first && Modes.Files(g, what, false).Count > 0 ? T("w_first", Modes.Name(what), Modes.Name(Modes.Twin(what))) : null)); }); if (!ok) { mode = Modes.Get(g); Show(); } return ok;
        }
        // Sacra Ancaria MOD without the beasts, because of a mod: it is said each time something changes there.
        string Told(Engine e, string said) { return mode == Modes.NewOwn && e.Plain ? (string.IsNullOrEmpty(said) ? "" : said + " ") + T("w_plain") : said; }

        void Browse()
        {
            string d = Folder.Pick(W, T("choose")); if (d == null) return;
            for (string u = d; u != null; u = Path.GetDirectoryName(u)) if (Finder.IsGame(u)) { d = u; break; }                  // a folder inside the game is fine too
            log("shown by hand: " + d); later = fresh = removed = false; if (Finder.IsGame(d)) { Open(d); return; }
            string inside = null; Mouse.OverrideCursor = Cursors.Wait; try { inside = Finder.Everywhere(new[] { d }, Good, new CancellationTokenSource(20000).Token); } finally { Mouse.OverrideCursor = null; }
            if (inside != null) { Open(inside); return; }
            string twin = GameExe.Twin(m, d); log("no Sacred.exe there; beside: " + GameExe.Beside(d)); flash = twin != null ? T("n_exe_twin", twin, T("search")) : T("no_game", d); Show();
        }

        // ------------------------------------------------------------------ showing it

        void Put(string box, string t) { E<TextBlock>(box).Text = t; }
        // The letters of the titles, in the game's font, are wrong or missing for é, è, ê, ó, í, ú and the like: such a title takes the letters of the texts.
        static string TitleFont(string t) { return !Lacks(Texts.Code) && t.All(c => c < 128 || "àáäöüßñç".IndexOf(c) >= 0) ? "FontTitle" : "FontText"; }
        void Head(string box, string t) { var b = E<TextBlock>(box); b.Text = t; b.SetResourceReference(TextBlock.FontFamilyProperty, TitleFont(t)); }
        static Visibility If(bool b) { return b ? Visibility.Visible : Visibility.Collapsed; }

        public void Show()
        {
            drawn++;
            bool home = Playable && scene != Scene.Work && scene != Scene.Self && scene != Scene.Tongue && scene != Scene.Remove && scene != Scene.Problem || scene == Scene.Starting || scene == Scene.NotStarted, list = scene == Scene.Ready || scene == Scene.NoSpace;
            E<Grid>("PageStart").Visibility = If(page == "" && !home); E<Grid>("PageHome").Visibility = If(page == "" && home); E<ContentControl>("PageRows").Visibility = If(page != "" && page != "mods"); E<Grid>("PageMods").Visibility = If(page == "mods");
            E<System.Windows.Documents.Run>("Sub").Text = T("subtitle"); Head("StartTitle", T("pn")); Head("NewsTitle", T("pn")); Head("ChecksTitle", T("c_title")); E<Button>("Back").Content = T("back"); E<Button>("All1").Content = T("pn_all"); E<Button>("All2").Content = T("pn_all"); Caption(); Tell();
            E<ContentControl>("Checks").Visibility = If(list); E<ContentControl>("StartNews").Visibility = If(!list); if (list) Checks();
            E<Button>("Lang").IsEnabled = !busy; Put("LangSay", speaks == null || speaks == Languages.Folders[Texts.Lang] ? T("la_btn", Texts.Names[Texts.Lang]) : T("la_game", Languages.Name(speaks)));
            E<ProgressBar>("Bar").Visibility = If(scene == Scene.Work || scene == Scene.Self || scene == Scene.Remove || scene == Scene.Tongue);
            E<Viewbox>("Smalls").Visibility = If(!busy); W.TaskbarItemInfo.ProgressState = busy && scene != Scene.Starting && scene != Scene.Search ? TaskbarItemProgressState.Normal : scene == Scene.Problem ? TaskbarItemProgressState.Error : TaskbarItemProgressState.None;
            if (home && game != null)
            {
                if (!Modes.Has(game, mode)) mode = Modes.Old; bool old = !Modes.Four(game); Put("Best", T("w_best"));
                foreach (var x in Cards)
                {
                    var b = E<RadioButton>(x.Key); bool has = Modes.Has(game, x.Value), mods = x.Value == Modes.Own || x.Value == Modes.NewOwn, built = !Modes.Added(x.Value) || Modes.HasNew(game); b.IsChecked = mode == x.Value; b.IsEnabled = has && !busy; E<Image>(x.Key + "Pic").Opacity = has ? 1 : 0.22;
                    string k = x.Value == Modes.Old ? "v" : x.Value == Modes.Own ? "vm" : x.Value == Modes.New ? "a" : "am"; Put(x.Key + "Sub", T(k + "_sub")); Put(x.Key + "1", T(!built ? "a_no" : mods && old ? "w_soon" : old ? x.Value == Modes.Old ? "v_2" : "a_2" : k + "_1"));
                }
            }
            if (page == "saves") Saves(); else if (page == "copies") Backups(); else if (page == "help") Help(); else if (page == "mods") Others(); else if (page == "ways") Versions(); else if (page == "tongues") Tongues(); else if (page == "steps") Steps(); else if (page == "changes") Changes();
            Words(); Buttons();
            string v = engine == null ? null : engine.ByHand ? null : engine.Phase == "installed" ? engine.Installed : m.version;
            Put("Version", v == null ? "" : engine.Phase == "installed" && newer == null && v == m.version ? T(m.latest == null || m.latest == "" ? "version" : "latest", Home.Named(v)) : T("version", Home.Named(v)));
        }

        // The two lines above everything: what is happening, what to do.
        void Words()
        {
            string big = "", note = "", way = Modes.Name(mode);
            switch (scene)
            {
                case Scene.Search: big = T("h_search"); note = T("n_search"); break;
                case Scene.NoGame: big = T("h_nogame"); note = T("n_nogame"); break;
                case Scene.BadExe: big = T("h_badexe"); note = Unfit(); break;
                case Scene.Ready: big = T("h_ready"); note = T("n_ready") + (engine.Exe() != null && engine.Exe().name == GameExe.Known ? " " + T("n_untested") : ""); break;
                case Scene.NoSpace: big = T("h_space"); note = T("n_space", Engine.Size(Need()), Engine.Size(engine.Free()), (Path.GetPathRoot(game) ?? "").TrimEnd('\\')); break;
                case Scene.Half: big = T("h_half"); note = T("n_half"); break;
                case Scene.Work: big = T("h_work", percent); note = left < 0 ? T("n_work0") : T("n_work", Texts.Time(left)); break;
                case Scene.Tongue: big = T("la_work", Languages.Name(wanted), percent); note = left < 0 ? T("n_work0") : T("n_work", Texts.Time(left)); break;
                case Scene.Self: big = T("h_self"); note = T("n_work0"); break;
                case Scene.Remove: big = T("h_remove"); break;
                case Scene.Removed: big = T("done_remove"); note = Notes(""); break;
                case Scene.Done: big = T("h_done"); note = Notes(T("n_done")); break;
                // «the other one above» is said only where the two cards are above; on the pages of the language, the one the game would speak now
                case Scene.Play: big = T("h_play"); note = Notes(engine != null && engine.ByHand && page == "" ? T("byhand") : page == "tongues" || page == "steps" ? speaks == null || notes.Count > 0 ? "" : T("la_game", Languages.Name(speaks)) : Empty ? T("n_empty", Modes.Name(Source)) : engine != null && Play.Steam(game) ? T("n_play", way) : page == "" ? T("n_play2", way) : ""); break;
                case Scene.Update: big = T("h_update", Home.Named(newer != null ? newer.version : m.version)); note = T("n_update"); break;
                case Scene.Broken: big = T("h_broken"); note = T("n_broken"); break;
                case Scene.Off: big = T("h_off"); note = T("n_off"); break;
                case Scene.Running: big = T("h_running"); note = T("n_running"); break;
                case Scene.Starting: big = T("h_starting"); note = T("n_starting"); break;
                case Scene.NotStarted: big = T("h_notstarted"); note = Play.Steam(game) ? T("n_notstarted") : T("n_notstarted2"); break;
                case Scene.Problem: big = T("h_problem"); note = reason ?? ""; break;
            }
            if (page == "ways") { big = parcel.Name; note = ""; }
            if (page == "mods") { big = found < 0 ? T("mods") : T(found == 0 ? "m_none" : found == 1 ? "m_one" : "m_many", found); note = scene == Scene.Running ? T("m_running") : found < 0 ? "" : T(found == 0 ? "m_free0" : "m_free"); }
            bool still = scene == Scene.Play && page == "" && flash == null && altered.Count > 0 && Modes.Four(game) && !Modes.WithMods(game, mode); if (still) note = T("w_altered", string.Join(", ", altered.Take(4)) + (altered.Count > 4 ? "…" : ""));
            Put("Big", big); Put("Note", flash ?? note); E<TextBlock>("Note").Foreground = (Brush)W.FindResource(scene == Scene.Problem || flash != null || still ? "Amber" : "Yellow");
        }
        // The folder is right, the program in it is not: whose it is, and how the right one comes back.
        string Unfit()
        {
            var g = GameExe.Of(m, game ?? ""); string twin = GameExe.Twin(m, game ?? ""), again = T("search"); bool other = g.Whole(m);      // whole: the shop itself sells it like that, to check it would change nothing
            return twin != null ? T("n_exe_twin", twin, again) : g.pure ? T("n_exe_pure", again) : !other && Play.Steam(game) ? T("n_exe_steam", again) : !other && Play.Gog(game) ? T("n_exe_gog", again) : T("n_badexe", "0x" + g.stamp.ToString("X8") + ", " + g.size);
        }
        string Notes(string t) { return string.Join(" ", new[] { t }.Concat(notes.Select(n => n.Contains("|") ? T(n.Split('|')[0], n.Split('|')[1]) : T(n))).Where(x => x != "")); }
        // No games in this mode yet, and some in another from which they can be brought: that one.
        string Source { get { return Modes.Every.Where(m => Modes.Brings(m, mode) && Modes.Has(game, m)).OrderBy(m => m == Modes.Twin(mode) ? 0 : 1).FirstOrDefault(m => Modes.Files(game, m, false).Count > 0); } }
        bool Empty { get { return Modes.Files(game, mode, false).Count == 0 && Source != null; } }

        void Buttons()
        {
            string t = null;
            switch (scene)
            {
                case Scene.NoGame: case Scene.BadExe: t = "choose"; break;
                case Scene.Ready: case Scene.Removed: t = "install"; break;
                case Scene.Half: t = "resume"; break;
                case Scene.Work: case Scene.Self: case Scene.Tongue: t = "stop"; break;
                case Scene.Update: t = "update"; break;
                case Scene.Broken: t = "r_b"; break;
                case Scene.Off: t = "turn_on"; break;
                case Scene.NoSpace: case Scene.Problem: t = "again"; break;
                case Scene.Play: case Scene.Done: case Scene.NotStarted: t = "play"; break;
            }
            var go = E<Button>("Go"); go.Visibility = t == null ? Visibility.Hidden : Visibility.Visible; if (t != null) { go.Content = T(t); go.SetResourceReference(Control.FontFamilyProperty, TitleFont(T(t))); } go.IsEnabled = !(busy && (page == "mods" || stop != null && stop.IsCancellationRequested));
            var l = new List<KeyValuePair<string, Action>>(); Action<string, Action> add = (k, a) => l.Add(new KeyValuePair<string, Action>(k, a));
            if (scene == Scene.NoGame || scene == Scene.BadExe) add("search", () => Search(null, true));
            if (scene == Scene.Update && Stuck) { add("search", () => { later = true; Search(null, true); }); add("choose", Browse); }
            else if (scene == Scene.Update) add("anyway", () => { later = true; Refresh(); });
            if (Playable && scene != Scene.Problem && page == "")
            {
                if (scene == Scene.Play && Empty) add("bring", () => Turn("saves"));
                if (Texts.Code == "it" && File.Exists(Path.Combine(game, PANEL))) add("settings", () => { Try(() => Play.Open(new ProcessStartInfo(Path.Combine(game, PANEL)) { UseShellExecute = true, WorkingDirectory = game })); });
                if (!l.Exists(x => x.Key == "bring")) add("saves", () => Turn("saves")); if (l.Count < 3 && Modes.WithMods(game, mode)) add("mods", () => Turn("mods"));
            }
            if (scene != Scene.Search && page == "") add("help", () => Turn("help"));
            for (int i = 1; i < 5; i++) { var b = E<Button>("B" + i); b.Visibility = If(i <= l.Count); if (i <= l.Count) { b.Content = T(l[i - 1].Key); b.Tag = l[i - 1].Value; } }
        }

        void Checks()
        {
            var p = E<StackPanel>("CheckList"); p.Children.Clear();
            Action<bool, string, string> row = (ok, t, n) =>
            {
                var d = new DockPanel { Margin = new Thickness(0, 0, 0, 12) }; var i = new Image { Width = 34, Height = 34, Margin = new Thickness(0, 1, 13, 0), VerticalAlignment = VerticalAlignment.Top }; i.SetResourceReference(Image.SourceProperty, ok ? "img_sfera_si" : "img_sfera"); RenderOptions.SetBitmapScalingMode(i, BitmapScalingMode.HighQuality);
                var s = new StackPanel(); s.Children.Add(Line(t, 21, ok ? "White" : "Amber")); s.Children.Add(Line(n, 17.5, "Soft")); d.Children.Add(i); d.Children.Add(s); p.Children.Add(d);
            };
            row(true, T("c_game"), game); row(!Short(), Short() ? T("h_space") : T("c_space"), T("c_space2", Engine.Size(Need()), Engine.Size(engine.Free())));
            bool others = false; try { others = Mods.In(game, engine, log).Any(x => x.kind != "changed"); } catch (Exception x) { log(x.ToString()); }
            if (!dx12 || !others) row(dx12, T(dx12 ? "c_card" : "c_nocard"), dx12 ? "DirectX 12" : T("c_nocard2")); row(true, T("c_saves"), T("c_saves2")); if (others) row(true, T("c_mods"), T("c_mods2"));          // there is room for five
            using (var s = new Source(m, parts, CancellationToken.None)) { long f = engine.ToFetch(Chosen(), s); row(true, f == 0 ? T("c_here") : T("c_down", Engine.Size(f)), T(f == 0 ? "c_here2" : "c_down2")); }
        }
        TextBlock Line(string t, double size, string color) { return new TextBlock { Text = t, FontSize = size, Foreground = (Brush)W.FindResource(color), TextWrapping = TextWrapping.Wrap }; }

        void Row(FrameworkElement picture, string title, string note, string button, Action a)
        {
            var g = new DockPanel { Margin = new Thickness(0, 0, 10, 14) };
            if (button != null) { var b = new Button { Content = button, Style = (Style)W.FindResource("Small"), Margin = new Thickness(18, 0, 0, 0), VerticalAlignment = VerticalAlignment.Center, IsEnabled = a != null, MinWidth = 190 }; if (a != null) b.Click += (o, e) => a(); DockPanel.SetDock(b, Dock.Right); g.Children.Add(b); }
            if (picture != null) { DockPanel.SetDock(picture, Dock.Left); g.Children.Add(picture); }
            var s = new StackPanel { VerticalAlignment = VerticalAlignment.Center }; s.Children.Add(Line(title, 21, "White")); if (!string.IsNullOrEmpty(note)) s.Children.Add(Line(note, 17.5, "Soft")); g.Children.Add(s); E<StackPanel>("Rows").Children.Add(g);
        }

        // A page of rows: its title, a line of text or none. The files are read meanwhile, so what comes after looks first if the page is still the one asked for.
        int drawn;
        void Page(string title, string text) { Head("RowsTitle", title); Put("RowsText", text ?? ""); E<TextBlock>("RowsText").Visibility = If(!string.IsNullOrEmpty(text)); E<StackPanel>("Rows").Children.Clear(); }
        void Game(Save s, string button, Action a, string where = null)
        {
            var i = new Image { Source = s.Picture ?? W.Icon, Stretch = s.Picture != null ? Stretch.UniformToFill : Stretch.Uniform, Margin = new Thickness(s.Picture != null ? 0 : 14), Opacity = s.Picture != null ? 1 : 0.55 }; RenderOptions.SetBitmapScalingMode(i, BitmapScalingMode.HighQuality);
            var pic = new Border { Width = 112, Height = 84, Margin = new Thickness(0, 0, 18, 0), Background = Brushes.Black, BorderBrush = (Brush)W.FindResource("Soft"), BorderThickness = new Thickness(1), Child = i };
            Row(pic, (s.Hero == "" ? s.Own : s.Hero) + (s.Level > 0 ? ", " + T("s_level", s.Level) : ""), (where ?? Modes.Name(s.Mode)) + " · " + T(s.IsHero ? "k_hero" : "s_when", s.When), button == null ? null : T(button), a);
        }

        // The patch notes (PATCHNOTES.md): what the newest version brought stands on the first page, with those that came out on the same day; all the versions on a page of their own. The list on the page of the project may
        // be older than the one in this program, or not be here yet: the one that knows the newer version counts.
        List<Edition> editions = new List<Edition>(); string editionsOf, editionsIn;
        void Tell()
        {
            if (editionsIn == Texts.Code && ReferenceEquals(editionsOf, mem.news)) return; editionsIn = Texts.Code; editionsOf = mem.news;
            var there = Online.Read(mem.news, Texts.Code); editions = Online.Read(Manifest.Text("PATCHNOTES.md"), Texts.Code); if (there.Count > 0 && Online.Top(there) >= Online.Top(editions)) editions = there;
            var first = editions.TakeWhile(x => x.Version == "").ToList(); var numbered = editions.Where(x => x.Version != "").ToList(); first.AddRange(numbered.TakeWhile(x => x.When == numbered[0].When));
            foreach (var n in new[] { "News1", "News2" }) { var p = E<StackPanel>(n); p.Children.Clear(); foreach (var x in first) Put(p, x, false); }
        }
        void Changes() { Page(T("pn"), null); foreach (var x in editions) Put(E<StackPanel>("Rows"), x, true); }
        // One version: its number and its day, what changed in every way to play, what only the two with our additions have. On the page of its own (`wide`) the text stands beside its title, not under it, and says more.
        void Put(StackPanel p, Edition e, bool wide)
        {
            Func<string, double, Brush, System.Windows.Documents.Run> run = (t, size, b) => new System.Windows.Documents.Run(t) { FontSize = size, Foreground = b }; Brush white = (Brush)W.FindResource("White"), soft = (Brush)W.FindResource("Soft");
            var h = new TextBlock { Margin = new Thickness(0, p.Children.Count == 0 ? 0 : 22, 8, 0) }; if (e.Version != "") h.Inlines.Add(run(Home.Named(e.Version) + "   ", wide ? 26 : 23, white)); h.Inlines.Add(run(T("day", e.When), 17.5, soft)); p.Children.Add(h); bool? only = null;
            foreach (var x in e.Things)
            {
                if (only != x.OnlyNew && e.Version != "") { var g = Line(T(x.OnlyNew ? "pn_new" : "pn_both"), 17.5, "Yellow"); g.Margin = new Thickness(0, only == null ? 2 : 6, 8, 7); p.Children.Add(g); } only = x.OnlyNew;
                var d = new DockPanel { Margin = new Thickness(1, 0, 8, wide ? 9 : 10) }; var dot = new System.Windows.Shapes.Rectangle { Width = 7, Height = 7, Margin = new Thickness(2, 9, 12, 0), VerticalAlignment = VerticalAlignment.Top, Fill = new SolidColorBrush(Color.FromRgb(0xE9, 0xC0, 0x6A)), RenderTransformOrigin = new Point(0.5, 0.5), RenderTransform = new RotateTransform(45) }; DockPanel.SetDock(dot, Dock.Left); d.Children.Add(dot);
                TextBlock a = Line(x.Title, 19, "White"), b = Line(wide && x.More != "" ? x.Text + (Texts.Code == "ja" ? "" : " ") + x.More : x.Text, wide ? 18 : 17.5, "Soft"); if (wide) { a.Width = 350; a.Margin = new Thickness(0, 0, 18, 0); b.Margin = new Thickness(0, 1, 0, 0); DockPanel.SetDock(a, Dock.Left); d.Children.Add(a); d.Children.Add(b); }
                else { var s = new StackPanel(); s.Children.Add(a); if (x.Text != "") s.Children.Add(b); d.Children.Add(s); }
                p.Children.Add(d);
            }
        }

        // The games of every mode. Those that can be brought into the chosen one come first, with the button that makes a copy there; the originals stay where they are.
        async void Saves()
        {
            string to = mode; var from = Modes.Every.Where(x => Modes.Has(game, x) && Modes.Brings(x, to)).ToList(); bool several = Modes.Has(game, Modes.Own) || Modes.HasNew(game), free = !engine.Running(); int mine = drawn, copies = 0; Page(T("saves"), !several ? null : from.Count == 0 ? T("s_text0") : T("s_text", Modes.Name(to)));
            var l = await Task.Run(() => { copies = Copies.Count(game); return Copies.Now(game, false, log); }); if (mine != drawn) return;
            Row(null, T("k_t"), T("k_n", copies), T("k_b"), () => Turn("copies")); if (l.Count == 0) Row(null, T("s_none"), "", null, null);
            var names = new HashSet<string>(l.Where(s => s.Mode == to).Select(s => s.Name), StringComparer.OrdinalIgnoreCase); Func<Save, int> rank = s => from.Contains(s.Mode) ? 0 : s.Mode == to ? 1 : 2;
            foreach (var x in l.GroupBy(s => s.Sha).OrderBy(x => x.Min(rank)))                                  // the same game in two modes, because one began with the copies of the other: one line
            {
                var s = x.OrderBy(rank).First(); string there; bool can = rank(s) == 0, done = can && (x.Any(o => o.Mode == to) || mem.copies.TryGetValue(Key(s, to), out there) && names.Contains(Path.GetFileNameWithoutExtension(there)));
                Game(s, !can ? null : done ? "s_there" : "s_copy", done || !free ? (Action)null : () => Bring(s, to), string.Join(", ", Modes.Every.Where(o => x.Any(y => y.Mode == o)).Select(Modes.Name)));
            }
        }
        static string Key(Save s, string to) { return to == Modes.New ? s.Sha : to + "|" + s.Sha; }      // up to 0.9.4.1 there was only one mode to bring them to
        void Bring(Save s, string to)
        {
            try
            {
                bool plain, sale = Modes.Added(to) && !Modes.Added(s.Mode); string n = Save.Copy(s.Path, Modes.Places(game, to), sale ? m.nuova : null, log, out plain); mem.copies[Key(s, to)] = n; Home.Save(mem); log("copied " + s.Name + " of " + s.Mode + " as " + n + " of " + to);
                flash = T(plain ? "s_plain" : "s_done", Modes.Name(to));
            }
            catch (Exception e) { log(e.ToString()); flash = Texts.Of(e); }
            Show();
        }

        async void Backups()
        {
            bool free = !engine.Running(); int mine = drawn; HashSet<string> now = null; Page(T("k_t"), T("k_text"));
            var l = await Task.Run(() => { now = new HashSet<string>(Copies.Now(game, true, log).Select(s => s.Mode + s.Sha.Substring(0, 10))); return Copies.All(game, log); }); if (mine != drawn) return;
            if (l.Count == 0) Row(null, T("s_none"), "", null, null);
            foreach (var x in l) { var s = x; bool there = now.Contains(s.Mode + s.Sha); Game(s, there ? "s_there" : "k_put", there || !free ? (Action)null : () => PutBack(s)); }
            if (Directory.Exists(Copies.Dir)) Row(null, T("k_where"), Copies.Dir, T("k_open"), () => Try(() => Play.Open(new ProcessStartInfo("explorer.exe", "\"" + Copies.Dir + "\""))));
        }
        void PutBack(Save s)
        {
            try { Copies.Back(s, game, log); flash = s.IsHero ? T("k_done") : T("s_done", Modes.Name(s.Mode)); } catch (Exception e) { log(e.ToString()); flash = Texts.Of(e); }
            Show();
        }

        // ------------------------------------------------------------------ the mods of other people (Mods.cs, Parcel.cs)

        int found = -1; string listed;                                         // how many there are; for which scene and language the page is filled
        async void Others()
        {
            Head("HereTitle", T("m_here")); Head("ThereTitle", T("m_there")); Put("DropHere", T("m_drop")); E<Button>("Pick").Content = T("m_pick"); E<Button>("Back2").Content = T("back"); E<Grid>("PageMods").IsEnabled = !busy;
            string now = scene + Texts.Code; bool free = scene != Scene.Running; E<Button>("Pick").IsEnabled = free; if (busy || !free && listed == now) return;                 // the disk stays quiet while somebody plays
            int mine = drawn; var e = engine; string g = game; told = Stamp(); List<Mod> l; try { l = await Task.Run(() => Mods.In(g, e, log)); } catch (Exception x) { log(x.ToString()); if (mine == drawn) { flash = Texts.Of(x); Words(); } return; } if (mine != drawn) return;
            found = l.Count(m => m.kind != "changed"); Words(); E<StackPanel>("ModsHere").Children.Clear();
            var tips = Tips.Of(mem.tips); Func<string, Tip> known = n => tips.Find(t => t.Is(n));
            foreach (var x in l) { var m = x; var k = m.added ? known(m.name) : null; int c = m.name.IndexOf(" · "); Mod("ModsHere", m.on, k == null ? m.name : k.name + (c < 0 ? "" : m.name.Substring(c)), k == null ? m.by : k.by, m.Note, m.Amber, m.Fixed ? null : m.on ? "m_off" : "m_on", free ? () => Switch(m, !m.on) : (Action)null, m.added && !m.on && free ? () => Drop(m) : (Action)null); }
            List<string> a; try { a = await Task.Run(() => Parcel.Arrived(g)); } catch (Exception x) { log(x.ToString()); a = new List<string>(); } if (mine != drawn) return; E<StackPanel>("ModsThere").Children.Clear(); listed = now;
            foreach (var x in a) { string f = x; var k = known(Parcel.Title(f)); Mod("ModsThere", null, k == null ? Parcel.Title(f) : k.name, k == null ? "" : k.by, k == null || k.Note == "" ? T("m_arrived") : k.Note + " " + T("m_arrived"), false, "m_add", free ? () => Give(new[] { f }) : (Action)null); }
            var rest = tips.Where(t => !l.Any(m => m.added && t.Is(m.name)) && !a.Any(f => t.Is(Parcel.Title(f)))).ToList(); if (a.Count == 0 || rest.Count > 0) { var n = Line(T(rest.Count > 0 ? "m_tried" : "m_empty"), 18.5, "Soft"); n.Margin = new Thickness(0, a.Count > 0 ? 6 : 0, 8, 16); E<StackPanel>("ModsThere").Children.Add(n); }
            foreach (var x in rest) { var t = x; Mod("ModsThere", null, t.name, t.by, t.Note, false, "m_page", () => Try(() => { Play.Web(t.page); flash = T("m_opens") + (t.page.Contains("nexusmods.com") ? " " + T("m_join") : ""); Words(); })); }
        }
        // The browser has just put something among the downloads: the page looks again by itself.
        DateTime told; static DateTime Stamp() { try { return Parcel.Downloads == null ? default(DateTime) : Directory.GetLastWriteTimeUtc(Parcel.Downloads); } catch (Exception) { return default(DateTime); } }
        // One of them: is it on, whose it is, what it does, the button for it; `gone`: it can go away altogether.
        void Mod(string where, bool? on, string title, string by, string note, bool amber, string button, Action a, Action gone = null)
        {
            var g = new DockPanel { Margin = new Thickness(0, 0, 8, 15) };
            if (button != null) { var b = new Button { Content = T(button), Style = (Style)W.FindResource("Small"), Margin = new Thickness(14, 0, 0, 0), VerticalAlignment = VerticalAlignment.Center, IsEnabled = a != null, MinWidth = 150 }; if (a != null) b.Click += (o, e) => a(); DockPanel.SetDock(b, Dock.Right); g.Children.Add(b); }
            if (on != null) { var i = new Image { Width = 36, Height = 36, Margin = new Thickness(0, 2, 14, 0), VerticalAlignment = VerticalAlignment.Top }; i.SetResourceReference(Image.SourceProperty, on.Value ? "img_sfera_si" : "img_sfera"); RenderOptions.SetBitmapScalingMode(i, BitmapScalingMode.HighQuality); DockPanel.SetDock(i, Dock.Left); g.Children.Add(i); }
            var s = new StackPanel { VerticalAlignment = VerticalAlignment.Center }; var l = Line("", 21, "White"); l.Inlines.Add(new System.Windows.Documents.Run(title)); if (!string.IsNullOrEmpty(by)) l.Inlines.Add(new System.Windows.Documents.Run("  " + T("m_by", by)) { FontSize = 17, Foreground = (Brush)W.FindResource("Soft") }); s.Children.Add(l);
            var n = Line("", 17.5, amber ? "Amber" : "Soft"); n.Inlines.Add(new System.Windows.Documents.Run(note)); if (gone != null) { var w = new Button { Content = T("m_out"), Style = (Style)W.FindResource("Word") }; w.Click += (o, e) => gone(); n.Inlines.Add(new System.Windows.Documents.Run("  ")); n.Inlines.Add(new System.Windows.Documents.InlineUIContainer(w) { BaselineAlignment = BaselineAlignment.Center }); }
            if (note != "" || gone != null) s.Children.Add(n); g.Children.Add(s); E<StackPanel>(where).Children.Add(g);
        }
        static string Said(string key, string name, List<string> gone, bool rules) { return T(key, name) + (gone.Count > 0 ? " " + T("m_instead", string.Join(", ", gone)) : "") + (rules ? " " + T("m_safe") : ""); }
        async void Switch(Mod m, bool on)
        {
            string g = game; var e = engine; bool rules = on && m.kind == "rules";
            await Do(t => { if (rules) Copies.Make(g, log); var gone = Mods.Turn(g, m, on, log); e.Fit(); return Told(e, Said(on ? "m_is_on" : "m_is_off", m.name, gone, rules)); });
        }
        async Task Do(Func<CancellationToken, string> job)
        {
            if (busy || !await Allowed()) return; busy = true; stop = new CancellationTokenSource(); flash = T("m_wait"); Show(); var t = stop.Token; string said;
            try { said = await Task.Run(() => { using (new Awake()) return job(t); }); } catch (Exception e) { log(e.ToString()); said = Texts.Of(e); }
            busy = false; if (leaving) { W.Close(); return; } flash = said; Hear(); Show();
        }

        async void Drop(Mod m) { string g = game; var e = engine; await Do(t => { Mods.Drop(g, m, log); e.Fit(); return Told(e, T("m_is_out", m.name)); }); }

        void Choose()
        {
            var d = new Microsoft.Win32.OpenFileDialog { Title = T("m_drop"), Multiselect = true, InitialDirectory = Parcel.Downloads ?? "", Filter = "zip, rar, 7z, pak…|*.zip;*.rar;*.7z;*.pak;*.grn;*.tga;*.mp3;*.res;*.bin|*.*|*.*" }; if (d.ShowDialog(W) == true) Give(d.FileNames);
        }
        // Files or a folder of a mod: dragged in, chosen, or found among the downloads.
        public async void Give(IList<string> paths)
        {
            if (!Playable || busy || scene == Scene.Problem || paths.Count == 0) return; string one = paths[0]; var eng = engine;
            if (page == "steps" || paths.Count == 1 && await Task.Run(() => Pack.Of(one, Languages.Own(eng)))) { Given(one); return; }
            if (engine.Running()) { if (Modes.WithMods(game, mode)) Turn("mods"); flash = T("m_running"); Words(); return; }
            string moved = null; if (!Modes.WithMods(game, mode)) { string to = Modes.Twin(mode); if (!await Into(to, null)) return; moved = T("w_moved", Modes.Name(to)); }      // here the mods of others are left out: they go in the mode that has them
            Turn("mods"); if (!await Allowed()) return; string g = game; Parcel p = null; busy = true; stop = null; flash = T("m_wait"); Show();
            try { p = await Task.Run(() => new Parcel(paths, g)); flash = null; } catch (Exception e) { log(e.ToString()); flash = Texts.Of(e); }
            busy = false; if (p == null) { Show(); return; } parcel = p; if (p.Ways.Count > 1) { page = "ways"; flash = moved; Show(); } else Take(p.Ways[0], moved);
        }
        void Versions() { Page(parcel.Name, T("m_which")); foreach (var x in parcel.Ways) { var w = x; int n = w.Pieces.Count; Row(null, w.Name == "" ? parcel.Name : w.Name, T(n == 1 ? "m_files1" : "m_files", n), T("m_this"), () => Take(w)); } }
        async void Take(Way w, string moved = null)
        {
            var p = parcel; parcel = null; page = "mods"; string g = game; var e = engine; bool rules = Mods.KindOf(w.Pieces.Select(x => x.To)) == "rules";
            await Do(t => { using (p) { if (rules) Copies.Make(g, log); var gone = p.Into(g, w, t, log); e.Fit(); return (moved == null ? "" : moved + " ") + Told(e, Said("m_is_in", p.Name, gone, rules)); } });
        }

        // ------------------------------------------------------------------ the language (Languages.cs)

        async void Tongues()
        {
            bool can = Playable, old = can && !Languages.Serves(game), free = scene != Scene.Running; int mine = drawn; var e = engine; var l = new List<Tongue>(); Page(T("la"), T(!can ? "la_before" : !free ? "la_running" : old ? e.ByHand ? "byhand" : "la_old" : "la_text"));
            if (can) try { l = await Task.Run(() => { if (free) hunt = Pack.Look(mem.pack); return Languages.All(e); }); } catch (Exception x) { log(x.ToString()); flash = Texts.Of(x); Words(); } else foreach (var f in Languages.Folders) l.Add(new Tongue { Folder = f, Name = Languages.Name(f), On = f == Languages.Folders[Texts.Lang] }); if (mine != drawn) return;
            var g = new System.Windows.Controls.Primitives.UniformGrid { Columns = 3, Margin = new Thickness(0, 4, 4, 0) };
            foreach (var x in l)
            {
                var t = x; bool there = hunt.In.Contains(t.Folder), says = t.Ready ? t.Speaks : there ? hunt.Voices.Contains(t.Folder) : Languages.Spoken.Contains(t.Folder);
                string note = !can ? t.On ? T("la_now") : "" : T(t.On ? "la_now" : t.Ready ? "la_ready" : there ? "la_pack" : "la_need") + (says ? "" : " · " + T("la_only"));
                var s = new StackPanel(); var n = Line(t.Name, 25, "White"); n.FontFamily = Letter(t.Name.All(k => k < 128) ? "en" : Languages.Code(t.Folder)); s.Children.Add(n); s.Children.Add(Line(note, 17.5, "Soft")); s.Children[1].Visibility = If(can || t.On);
                var b = new Button { Content = s, Style = (Style)W.FindResource("Tile"), Tag = t.On ? "on" : null, IsEnabled = free, MinHeight = 88 }; b.Click += (o, a) => Speak(t); var c = new Grid { Margin = new Thickness(0, 0, 12, 12) }; c.Children.Add(b);
                if (t.Added && !t.On && free) { var w = new Button { Content = T("m_out"), Style = (Style)W.FindResource("Word"), HorizontalAlignment = HorizontalAlignment.Right, VerticalAlignment = VerticalAlignment.Top, Margin = new Thickness(0, 9, 13, 0) }; w.Click += async (o, a) => await Do(k => { Languages.Drop(e, t.Folder); return T("m_is_out", t.Name); }); c.Children.Add(w); }
                g.Children.Add(c);
            }
            E<StackPanel>("Rows").Children.Add(g);
        }
        // One of them was pressed. This window changes at once: what comes next is read in the language that was asked for.
        async void Speak(Tongue t)
        {
            string c = Languages.Code(t.Folder); flash = null; if (c != null) { Texts.Choose(c); mem.lang = c; Home.Save(mem); Letters(game); }
            if (!Playable || t.On || !Languages.Serves(game)) { page = ""; if (Playable && !t.On) flash = T(engine.ByHand ? "byhand" : "la_old"); Show(); return; }
            var e = engine; if (t.Ready) { page = ""; await Do(k => { Languages.Choose(e, t.Folder); return T("la_done", t.Name) + (t.Speaks ? "" : " " + T("la_texts")); }); return; }
            wanted = t.Folder; elsewhere = false; if (hunt.Has(wanted)) PutIn(hunt.File); else { page = "steps"; Show(); }
        }
        // It is not in the game: two steps, the page to download the pack from and the word that it is here.
        void Steps()
        {
            bool says = hunt.Has(wanted) ? hunt.Voices.Contains(wanted) : Languages.Spoken.Contains(wanted); Page(Languages.Name(wanted), T("la_two") + (says ? "" : "\n" + T("la_texts")));
            Row(null, T("la_1"), T("la_1n"), T("la_1b"), () => { flash = T("m_opens"); Try(() => Play.Web(Pack.Page)); Words(); });
            Row(null, T("la_2"), hunt.Has(wanted) ? T("la_found", Path.GetFileName(hunt.File)) : hunt.Coming ? T("la_coming") : hunt.Broken != null ? T("la_damaged", hunt.Broken) : T("la_2n"), T("la_2b"), Arrived);
            if (elsewhere) Row(null, T("la_3"), T("la_3n"), T("la_3b"), () => { var d = new Microsoft.Win32.OpenFileDialog { Title = T("la_3b"), InitialDirectory = Parcel.Downloads ?? "", Filter = "zip|*.zip|*.*|*.*" }; if (d.ShowDialog(W) == true) Given(d.FileName); });
        }
        async void Watch()
        {
            var was = hunt; string l = wanted; var h = await Task.Run(() => Pack.Look(mem.pack, l)); if (busy || page != "steps" || hunt != was) return; hunt = h; if (h.File == was.File && h.Coming == was.Coming && h.Broken == was.Broken) return;
            if (h.File != null) flash = null; Show();
        }
        async void Arrived()
        {
            string l = wanted; hunt = await Task.Run(() => Pack.Look(mem.pack, l)); if (busy || page != "steps") return; if (hunt.Has(l)) { PutIn(hunt.File); return; }
            elsewhere = !hunt.Coming; flash = hunt.Coming ? T("la_coming") : hunt.File != null ? T("la_none", Path.GetFileName(hunt.File), Languages.Name(wanted)) : hunt.Broken != null ? T("la_damaged", hunt.Broken) : T("la_where"); Show();
        }
        // The pack, dragged in or shown.
        async void Given(string file)
        {
            string wrong = null; Pack.Hunt h = null; try { h = await Task.Run(() => Pack.See(file)); } catch (Exception x) { log(x.ToString()); wrong = Texts.Of(x); }
            if (busy) return; bool here = page == "steps", yes = h != null && (!here || h.Has(wanted)); if (h != null && !yes) wrong = h.In.Count == 0 ? T("la_notpack", Path.GetFileName(file)) : T("la_none", Path.GetFileName(file), Languages.Name(wanted));
            if (!yes) { flash = wrong; Show(); return; } hunt = h; mem.pack = file; Home.Save(mem); if (here) PutIn(file); else { Turn("tongues"); flash = T("la_which"); Words(); }
        }
        async void PutIn(string file)
        {
            if (engine.Running()) { flash = T("la_running"); Show(); return; } string l = wanted, silent = null; page = ""; flash = null; if (!await Allowed()) { again = () => { reason = null; Refresh(); PutIn(file); }; return; }
            if (await Run(Scene.Tongue, e => { using (var p = new Pack(file)) silent = Languages.Take(e, p, l); })) { mem.pack = file; Home.Save(mem); flash = T("la_done", Languages.Name(l)) + (silent == null ? "" : " " + T(silent)); Refresh(); return; }
            if (leaving) return; if (scene == Scene.Problem) { flash = reason; reason = null; } page = "steps"; hunt = await Task.Run(() => Pack.Look(mem.pack, l)); Refresh();
        }

        void Help()
        {
            Head("RowsTitle", T("help")); bool ours = engine != null && !engine.ByHand && engine.Phase != "none"; E<StackPanel>("Rows").Children.Clear();
            Put("RowsText", engine != null && engine.ByHand ? T("byhand") : ""); E<TextBlock>("RowsText").Visibility = If(engine != null && engine.ByHand); bool free = engine == null || !engine.Running();
            if (ours) Row(null, T("r_t"), T("r_n"), T("r_b"), free ? () => Work(true) : (Action)null);
            Row(null, T("l_t"), T("l_n"), T("l_b"), Ask);
            Row(null, T("f_t"), game ?? "", T("f_b"), Browse);
            if (ours && engine.Phase == "installed" && m.models != null && m.models.Count > 0) Row(null, T("e_t"), T("e_n"), T(engine.Current.elf ? "e_off" : "e_on"), free ? () => Work(false, !engine.Current.elf) : (Action)null);
            int room = ours ? engine.Room : 0; if (room > 0) Row(null, T("g_t", room), T(engine.WentBack ? "g_w" : "g_n"), T(room == 4 ? "g_off" : "g_on"), free ? () => { Try(() => engine.Widen(room != 4)); Show(); } : (Action)null);
            if (ours) Row(null, T("x_t"), T("x_n"), T("x_b"), free ? Remove : (Action)null);
        }
        string Theirs() { try { return string.Join("; ", Mods.In(game, engine, log).Select(m => m.name + (m.by == "" ? "" : " (" + m.by + ")") + ", " + m.kind + (m.on ? "" : ", off") + (m.added ? ", added" : "") + (m.kind == "changed" ? ": " + m.Note : ""))); } catch (Exception e) { return e.Message; } }
        void Ask()
        {
            string facts = "launcher " + Home.Mine + "\r\n" + Environment.OSVersion + (Environment.Is64BitOperatingSystem ? ", 64 bit" : ", 32 bit") + ", power: " + SystemParameters.PowerLineStatus + "\r\nDirectX 12: " + dx12 + "\r\ngame: " + (game ?? "not found") + "\r\n" + (game == null ? "" : GameExe.Of(m, game).Say() + "\r\nbeside it: " + GameExe.Beside(game) + "\r\n") + (engine == null ? "" : "state: " + engine.Phase + " " + engine.Installed + (engine.ByHand ? ", by hand" : "") + ", " + mode + "\r\nlanguage: " + Texts.Code + ", of the game: " + speaks + "\r\nmods: " + Theirs() + "\r\nfree: " + Engine.Size(engine.Free()) + "\r\nmissing: " + string.Join(", ", engine.Broken()));
            try { flash = T("l_done", Report.Make(game, logFile, Home.Desktop, facts)); } catch (Exception e) { log(e.ToString()); flash = Texts.Of(e); Show(); return; }
            if (!string.IsNullOrEmpty(m.page)) try { Play.Web(m.page.Replace("/releases", "/issues/new?template=problem.md")); flash += " " + T("l_send"); } catch (Exception e) { log("the page for the help: " + e.Message); }
            Show();
        }

        // ------------------------------------------------------------------ pictures and letters

        void Next()
        {
            if (E<Grid>("PageStart").Visibility != Visibility.Visible && slide > 0) return;
            Image a = E<Image>(slide % 2 == 0 ? "Slide1" : "Slide2"), b = E<Image>(slide % 2 == 0 ? "Slide2" : "Slide1"); a.Source = Bitmap("p" + (slide % 6 + 1) + ".jpg");
            Panel.SetZIndex(a, 1); Panel.SetZIndex(b, 0); if (slide > 0) a.BeginAnimation(UIElement.OpacityProperty, new DoubleAnimation(0, 1, TimeSpan.FromSeconds(0.9))); else a.Opacity = 1;
            slide++; Caption();
        }
        void Caption() { Put("Caption", T("p_" + ((slide + 5) % 6 + 1))); }

        static BitmapSource Bitmap(string name)
        {
            using (var s = typeof(MainWindow).Assembly.GetManifestResourceStream(name)) { var b = new BitmapImage(); b.BeginInit(); b.CacheOption = BitmapCacheOption.OnLoad; b.StreamSource = s; b.EndInit(); b.Freeze(); return b; }
        }
        void Pictures()
        {
            foreach (var r in typeof(MainWindow).Assembly.GetManifestResourceNames().Where(r => r.StartsWith("gui.") && r.EndsWith(".png"))) W.Resources["img_" + Path.GetFileNameWithoutExtension(r.Substring(4))] = Bitmap(r);
            foreach (var n in new[] { "vanilla", "due", "nuova", "quattro" }) W.Resources["img_" + n] = Bitmap(n + ".jpg"); W.Icon = Bitmap("icon.png");
            var back = new ImageBrush(Bitmap("gui.sfondo.jpg")) { Stretch = Stretch.UniformToFill }; back.Freeze(); W.Resources["br_sfondo"] = back;
            foreach (var n in new[] { "h", "h_basso", "v", "v_dx" })
            {
                var i = (BitmapSource)W.Resources["img_cornice_" + n]; var b = new ImageBrush(i) { TileMode = TileMode.Tile, Stretch = Stretch.Fill, ViewportUnits = BrushMappingMode.Absolute, Viewport = new Rect(0, 0, i.PixelWidth / 2.0, i.PixelHeight / 2.0) };
                RenderOptions.SetBitmapScalingMode(b, BitmapScalingMode.HighQuality); b.Freeze(); W.Resources["br_" + n] = b;
            }
        }
        string letters; const string Plain = "Palatino Linotype, Georgia, Segoe UI";
        void Letters(string dir) { letters = dir; W.Resources["FontText"] = Letter(Texts.Code); W.Resources["FontTitle"] = Game("CAROLING.TTF", "Carolingia"); }
        FontFamily Game(string file, string name)
        {
            try { if (letters != null && File.Exists(Path.Combine(letters, "font", file))) return new FontFamily(new Uri(Path.Combine(letters, "font") + "\\"), "./#" + name + ", " + Plain); } catch (Exception) { }
            return new FontFamily(Plain);
        }
        // Those of the game have none for Polish, Czech and Japanese: there the whole text takes others, or a word would be written with two kinds of letters.
        static bool Lacks(string code) { return code == null || code == "pl" || code == "cs" || code == "ja" || code == "ru"; }
        FontFamily Letter(string code) { return code == "ja" ? new FontFamily("Yu Gothic UI, Meiryo UI, MS UI Gothic, Segoe UI") : Lacks(code) ? new FontFamily(Plain) : Game("ANTQS__.TTF", "AntiquaSSK"); }
    }

    // The window of Windows to choose a folder.
    static class Folder
    {
        [ComImport, Guid("DC1C5A9C-E88A-4dde-A5A1-60F82A20AEF7")] class Dialog { }
        [ComImport, Guid("42f85136-db7e-439c-85f1-e4075d135fc8"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
        interface IFileDialog
        {
            [PreserveSig] int Show(IntPtr parent); void SetFileTypes(uint n, IntPtr f); void SetFileTypeIndex(uint i); void GetFileTypeIndex(out uint i); void Advise(IntPtr e, out uint c); void Unadvise(uint c);
            void SetOptions(uint o); void GetOptions(out uint o); void SetDefaultFolder(IntPtr i); void SetFolder(IntPtr i); void GetFolder(out IntPtr i); void GetCurrentSelection(out IntPtr i);
            void SetFileName([MarshalAs(UnmanagedType.LPWStr)] string s); void GetFileName([MarshalAs(UnmanagedType.LPWStr)] out string s); void SetTitle([MarshalAs(UnmanagedType.LPWStr)] string s); void SetOkButtonLabel([MarshalAs(UnmanagedType.LPWStr)] string s);
            void SetFileNameLabel([MarshalAs(UnmanagedType.LPWStr)] string s); void GetResult(out IShellItem i);
        }
        [ComImport, Guid("43826d1e-e718-42ee-bc55-a1e261c37bfe"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
        interface IShellItem { void BindToHandler(IntPtr a, ref Guid b, ref Guid c, out IntPtr d); void GetParent(out IShellItem i); void GetDisplayName(uint kind, [MarshalAs(UnmanagedType.LPWStr)] out string s); }
        public static string Shown;                                              // the tests choose without the window of Windows
        public static string Pick(Window w, string title)
        {
            if (Shown != null) return Shown;
            var d = (IFileDialog)new Dialog(); uint o; d.GetOptions(out o); d.SetOptions(o | 0x20 | 0x40); d.SetTitle(title);                    // folders only, on a disk
            if (d.Show(new WindowInteropHelper(w).Handle) != 0) return null; IShellItem i; string s; d.GetResult(out i); i.GetDisplayName(0x80058000, out s); return s;
        }
    }
}
