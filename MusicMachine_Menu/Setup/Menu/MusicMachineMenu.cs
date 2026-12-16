// Music Machine start menu, VERSION 3
// One window for everything: the IXD Cohort 10 opening, the menu, and the game itself.
//   PLAY      runs Setup\Connect.ps1 -SetupOnly (firewall and Wi-Fi hotspot for the boards), then the game
//   PRACTICE  skips all that: pick an instrument and play it on the keyboard (Practice.cs)
// The game runs INSIDE this window (GameHost.cs). The menu window keeps the keyboard and passes the keys on. Esc opens the
// in-game menu. Settings are saved in Setup\Settings.ini, next to the game, so they travel with the folder.
// Build with Setup\Menu\build.ps1.
// v3: opening logo, PRACTICE on the keyboard, the game's own look, in-game menu on Esc, fades, made for the release zip.
// v2: the game plays inside the menu's window; full screen for the whole app (F11); smooth mode and glow (Setup\Smooth).
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Threading;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Media.Animation;
using System.Windows.Media.Imaging;
using System.Windows.Threading;

[assembly: System.Reflection.AssemblyTitle("Music Machine")]
[assembly: System.Reflection.AssemblyProduct("Music Machine")]
[assembly: System.Reflection.AssemblyCompany("IXD Cohort 10")]
[assembly: System.Reflection.AssemblyCopyright("Made by IXD Cohort 10")]
[assembly: System.Reflection.AssemblyVersion("3.6.0.0")]

namespace MusicMachineMenu
{
    static class Program
    {
        public const string Version = "3.6";
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr FindWindow(string cls, string title);
        [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr w);
        [DllImport("user32.dll")] static extern bool ShowWindow(IntPtr w, int how);
        [DllImport("user32.dll")] static extern bool IsIconic(IntPtr w);

        [STAThread]
        static void Main(string[] args)
        {
            string shot = null, page = "main", tab = null; double at = 0;
            for (int i = 0; i + 1 < args.Length; i++)
            {
                if (args[i] == "--test") Test.Folder = args[i + 1];   // for testing: no Wi-Fi setup, no sound, and this folder for the game's saves
                if (args[i] == "--setup") Test.Setup = true;          // with --test: run the Wi-Fi step anyway
                if (args[i] == "--root") Paths.Root = System.IO.Path.GetFullPath(args[i + 1]);
                if (args[i] == "--shot") shot = args[i + 1];          // for testing: save a picture of a page and close
                if (args[i] == "--page") page = args[i + 1];
                if (args[i] == "--tab") tab = args[i + 1];
                if (args[i] == "--at") at = double.Parse(args[i + 1], CultureInfo.InvariantCulture);
                if (args[i] == "--size") Test.Size = Size.Parse(args[i + 1]);
                if (args[i] == "--dump")   // for testing: write the game settings file and game options the menu would use
                {
                    var s = new Settings(); s.Load(Paths.SettingsFile);
                    File.WriteAllText(args[i + 1], s.BuildGameIni(false) + "\r\n; game options: " + s.GameArguments(1600, 900) + "\r\n");
                    return;
                }
            }
            bool first;
            var only = new Mutex(true, @"Local\MusicMachineMenu", out first);
            if (!first && shot == null && Test.Folder == null)        // already open: bring that one to the front
            {
                var w = FindWindow(null, MenuWindow.WindowTitle);
                if (w != IntPtr.Zero) { if (IsIconic(w)) ShowWindow(w, 9); SetForegroundWindow(w); return; }
            }
            var app = new Application { ShutdownMode = ShutdownMode.OnMainWindowClose };
            app.DispatcherUnhandledException += (s, e) =>
            {
                MessageBox.Show("Something went wrong in the menu:\n\n" + e.Exception.Message, MenuWindow.WindowTitle);
                e.Handled = true;
            };
            if (shot != null) TakePicture(app, shot, page, tab, at); else app.Run(new MenuWindow(true));
            GC.KeepAlive(only);
        }

        static void TakePicture(Application app, string shot, string page, string tab, double at)
        {
            var w = new MenuWindow(false) { ShowInTaskbar = false, ShowActivated = false, Left = -6000, WindowStartupLocation = WindowStartupLocation.Manual };
            if (Test.Size.Width > 0) { w.Width = Test.Size.Width; w.Height = Test.Size.Height; }
            w.Loaded += async (s, e) =>
            {
                w.OpenPage(page, tab, at);
                await Task.Delay(1100);
                var root = (FrameworkElement)w.Content;
                var bmp = new RenderTargetBitmap((int)root.ActualWidth, (int)root.ActualHeight, 96, 96, PixelFormats.Pbgra32);
                bmp.Render(root);
                var png = new PngBitmapEncoder(); png.Frames.Add(BitmapFrame.Create(bmp));
                using (var f = File.Create(shot)) png.Save(f);
                w.Close();
            };
            app.Run(w);
        }
    }

    static class Test
    {
        public static string Folder; public static Size Size; public static bool Setup;
        // with --test: writes how smoothly the menu draws, every 2 seconds
        public static void CountFrames()
        {
            var clock = Stopwatch.StartNew(); double last = 0, worst = 0, from = 0; int n = 0; TimeSpan seen = TimeSpan.Zero;
            CompositionTarget.Rendering += (s, e) =>
            {
                var at = ((RenderingEventArgs)e).RenderingTime; if (at == seen) return; seen = at;
                double t = clock.Elapsed.TotalMilliseconds; worst = Math.Max(worst, t - last); last = t; n++;
                if (t - from < 2000) return;
                File.AppendAllText(System.IO.Path.Combine(Folder, "menu_frames.txt"), string.Format("{0:0.0} s: {1:0.0} fps, longest {2:0} ms\r\n", t / 1000, n * 1000 / (t - from), worst));
                from = t; n = 0; worst = 0;
            };
        }
    }

    // ------------------------------------------------------------------ the window
    class MenuWindow : Window
    {
        public const string WindowTitle = "Music Machine";
        const double BarHeight = 54, StripHeight = 46;
        static readonly Color Curtain = Color.FromRgb(7, 6, 26);       // the game fades from and to this colour too (Setup\Smooth\glow.hlsl)

        Settings settings = new Settings();
        Settings editing;            // the copy the settings screen changes until it is saved
        readonly Grid root, layout, page = new Grid();
        readonly TextBlock footerLeft;
        readonly StackPanel header;
        readonly RainbowTitle title; readonly TextBlock subtitle;
        readonly Border toast, curtain;
        Intro intro;
        Action<KeyEventArgs> keys;
        string settingsTab = "DISPLAY";
        int practiceChoice;

        Grid gamePage;               // the game, with its button bar above and the practice keys below
        Border gameBar; StackPanel strip; TextBlock gameNote;
        GameHost host;
        PauseMenu pause;
        KeyboardPlayer player;       // only in PRACTICE
        EventWaitHandle ready, show; // the game says it is drawing / we say it may be seen (Setup\Smooth)
        bool leaving, playing, fullScreen; WindowState before;
        readonly DispatcherTimer idle; DateTime mouseMoved; CursorPoint mouseAt;

        public MenuWindow(bool withIntro)
        {
            settings.Load(Paths.SettingsFile);
            if (Test.Folder != null) { settings["Port"] = "8123"; settings["PlayMusic"] = "False"; }
            Title = WindowTitle;
            var work = SystemParameters.WorkArea;
            Width = Math.Min(1280, work.Width * 0.95); Height = Math.Min(800, work.Height * 0.95);
            MinWidth = Math.Min(1000, work.Width); MinHeight = Math.Min(620, work.Height);
            WindowStartupLocation = WindowStartupLocation.CenterScreen;
            Background = Theme.Solid(Curtain);
            UseLayoutRounding = true;
            try
            {
                var icon = System.Drawing.Icon.ExtractAssociatedIcon(System.Reflection.Assembly.GetExecutingAssembly().Location);
                Icon = Imaging.CreateBitmapSourceFromHIcon(icon.Handle, Int32Rect.Empty, BitmapSizeOptions.FromEmptyOptions());
            }
            catch { }

            Resources.Add(typeof(System.Windows.Controls.Primitives.ScrollBar), SlimScrollBar());
            root = new Grid { Focusable = true, FocusVisualStyle = null };
            root.Children.Add(new RoadBackground());

            layout = new Grid { Margin = new Thickness(64, 34, 64, 24) };
            layout.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
            layout.RowDefinitions.Add(new RowDefinition { Height = new GridLength(1, GridUnitType.Star) });
            layout.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });

            header = new StackPanel();
            title = new RainbowTitle("MUSIC MACHINE", 84);
            header.Children.Add(title);
            subtitle = Theme.Text("R A I N B O W   R O A D", 19, Theme.Soft(), FontWeights.Bold);
            subtitle.Margin = new Thickness(3, 2, 0, 0);
            header.Children.Add(subtitle);
            Grid.SetRow(header, 0); layout.Children.Add(header);
            Grid.SetRow(page, 1); layout.Children.Add(page);

            var footer = new DockPanel { Margin = new Thickness(0, 10, 0, 0) };
            var made = Theme.Text("Made by IXD Cohort 10     v" + Program.Version, 14, Theme.Soft(190));
            DockPanel.SetDock(made, Dock.Right); footer.Children.Add(made);
            footerLeft = Theme.Text("", 14, Theme.Soft(190)); footer.Children.Add(footerLeft);
            Grid.SetRow(footer, 2); layout.Children.Add(footer);
            root.Children.Add(layout);

            toast = new Border
            {
                Padding = new Thickness(24, 11, 24, 11), Background = Theme.Solid(Theme.Panel, 245), CornerRadius = Theme.Corner,
                BorderBrush = Theme.Solid(Theme.Accent), BorderThickness = new Thickness(0, 2, 0, 0), HorizontalAlignment = HorizontalAlignment.Center,
                VerticalAlignment = VerticalAlignment.Bottom, Margin = new Thickness(0, 0, 0, 64), Opacity = 0, IsHitTestVisible = false,
                Child = Theme.Text("", 17, Brushes.White, FontWeights.Medium),
            };
            root.Children.Add(toast);
            curtain = new Border { Background = Theme.Solid(Curtain), Opacity = 0, IsHitTestVisible = false };
            root.Children.Add(curtain);
            Content = root;

            PreviewKeyDown += (s, e) =>
            {
                var key = Real(e);
                if (intro != null) { if (key != Key.F4) { intro.Skip(); e.Handled = true; } return; }
                if (key == Key.F11 || (key == Key.Enter && Keyboard.Modifiers == ModifierKeys.Alt)) { if (!e.IsRepeat) SetFullScreen(!fullScreen); e.Handled = true; return; }
                if (gamePage != null) { GameKey(e, true); return; }
                if (keys != null) keys(e);
            };
            PreviewKeyUp += (s, e) => { if (gamePage != null && intro == null) GameKey(e, false); };
            Deactivated += (s, e) => { if (player != null) player.Silence(); };
            Closing += (s, e) => { if (host != null) host.Kill(); StayAwake(false); };
            Loaded += (s, e) => { if (settings["WindowMode"] == "Fullscreen") SetFullScreen(true); root.Focus(); };
            SourceInitialized += (s, e) => DarkTitleBar();
            if (Test.Folder != null) { ShowActivated = false; SourceInitialized += (s, e) => HwndSource.FromHwnd(new WindowInteropHelper(this).Handle).AddHook(TestKeys); }
            StateChanged += (s, e) => UpdatePaused();
            LocationChanged += (s, e) => { if (pause != null) pause.Place(host); };
            idle = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(200) };
            idle.Tick += (s, e) => HideIdleMouse();
            UpdateFooter();
            if (!File.Exists(Paths.GameExe)) ShowMissing(); else ShowMain();

            if (withIntro) WarmUp();
            if (withIntro && Test.Folder != null) Test.CountFrames();
            if (withIntro && settings.Bool("Intro"))
            {
                RoadBackground.Paused = true;
                intro = new Intro(() => { root.Children.Remove(intro); intro = null; }, settings.Bool("PlayMusic") && Test.Folder == null) { Leaving = () => UpdatePaused(true) };
                root.Children.Add(intro);
            }
        }

        // Reads the game's big files once in the background, so Windows has checked them and has them in memory before
        // PLAY is pressed. The first start on a new laptop is much faster this way.
        static void WarmUp()
        {
            var files = new[] { Paths.GameExe, System.IO.Path.Combine(Paths.Root, @"MusicMachine\Content\Paks\MusicMachine-Windows.ucas") };
            new Thread(() =>
            {
                var buffer = new byte[1 << 20];
                foreach (var f in files)
                    try { using (var s = new FileStream(f, FileMode.Open, FileAccess.Read, FileShare.ReadWrite, 4096, FileOptions.SequentialScan)) while (s.Read(buffer, 0, buffer.Length) > 0) { } }
                    catch (Exception) { }
            }) { IsBackground = true, Priority = ThreadPriority.Lowest }.Start();
        }

        // for pictures of each page while testing
        public void OpenPage(string name, string tab, double at)
        {
            if (name == "settings") { if (tab != null) settingsTab = tab; ShowSettings(); }
            else if (name == "howto") ShowHowTo();
            else if (name == "practice") ShowPractice();
            else if (name == "missing") ShowMissing();
            else if (name == "intro") { intro = new Intro(() => { }, false); intro.ShowAt(at); root.Children.Add(intro); }
            else if (name == "problem")
            {
                var l = new LoadingPage("GETTING READY"); SetPage(l, null);
                l.Add("[OK] Firewall lets the boards in"); l.Add("[!!] Couldn't turn on the hotspot. This laptop has no connection to share. Plug in Ethernet or join any Wi-Fi first.");
                var _ = l.Ask(Choices());
            }
            else ShowMain();
        }

        // a thin bar in the menu's colours instead of the white Windows one
        static Style SlimScrollBar()
        {
            return (Style)System.Windows.Markup.XamlReader.Parse(
                "<Style xmlns='http://schemas.microsoft.com/winfx/2006/xaml/presentation' TargetType='ScrollBar'><Setter Property='Width' Value='10'/><Setter Property='MinWidth' Value='0'/>" +
                "<Setter Property='Template'><Setter.Value><ControlTemplate TargetType='ScrollBar'><Border Background='#18FFFFFF' Margin='4,0,0,0'><Track Name='PART_Track' IsDirectionReversed='True'>" +
                "<Track.Thumb><Thumb><Thumb.Template><ControlTemplate TargetType='Thumb'><Border Background='#AC9CD6' CornerRadius='3'/></ControlTemplate></Thumb.Template></Thumb></Track.Thumb>" +
                "</Track></Border></ControlTemplate></Setter.Value></Setter></Style>");
        }

        void Front() { if (Test.Folder == null) Activate(); root.Focus(); }

        // Tests run behind whatever else is open, so nobody loses the keyboard: keys sent to this window count even then.
        IntPtr TestKeys(IntPtr w, int msg, IntPtr wp, IntPtr lp, ref bool handled)
        {
            if ((msg != 0x100 && msg != 0x101) || IsActive) return IntPtr.Zero;
            handled = true;
            root.RaiseEvent(new KeyEventArgs(Keyboard.PrimaryDevice, PresentationSource.FromVisual(root), 0, KeyInterop.KeyFromVirtualKey((int)wp)) { RoutedEvent = msg == 0x100 ? Keyboard.PreviewKeyDownEvent : Keyboard.PreviewKeyUpEvent });
            return IntPtr.Zero;
        }

        void UpdatePaused(bool force = false) { RoadBackground.Paused = WindowState == WindowState.Minimized || playing || (intro != null && !force); }
        static Key Real(KeyEventArgs e) { return e.Key == Key.System ? e.SystemKey : e.Key; }
        static void Fade(UIElement what, double to, double seconds) { what.BeginAnimation(OpacityProperty, new DoubleAnimation(to, TimeSpan.FromSeconds(seconds))); }

        [DllImport("dwmapi.dll")] static extern int DwmSetWindowAttribute(IntPtr hwnd, int attr, ref int value, int size);
        void DarkTitleBar()
        {
            var h = new WindowInteropHelper(this).Handle;
            try { int on = 1; DwmSetWindowAttribute(h, 20, ref on, 4); int colour = 0x1A0607; DwmSetWindowAttribute(h, 35, ref colour, 4); } catch { }   // dark, and the menu's own night colour
        }

        // The laptop must not dim or sleep in the middle of a song: nobody touches its keyboard while the boards play.
        [DllImport("kernel32.dll")] static extern uint SetThreadExecutionState(uint flags);
        static void StayAwake(bool on) { SetThreadExecutionState(on ? 0x80000003u : 0x80000000u); }

        struct CursorPoint { public int X, Y; }
        [DllImport("user32.dll")] static extern bool GetCursorPos(out CursorPoint p);
        void HideIdleMouse()
        {
            CursorPoint p; GetCursorPos(out p);
            if (p.X != mouseAt.X || p.Y != mouseAt.Y) { mouseAt = p; mouseMoved = DateTime.Now; }
            bool hide = playing && pause == null && IsActive && host != null && host.Contains(p.X, p.Y) && (DateTime.Now - mouseMoved).TotalSeconds > 2;
            Mouse.OverrideCursor = hide ? Cursors.None : null;
        }

        void UpdateFooter()
        {
            footerLeft.Text = "Boards join the Wi-Fi  " + settings["WifiName"] + "   •   password  " + settings["WifiPassword"] + "   •   port " + settings["Port"];
        }

        static void Flash(UIElement what, double seconds)
        {
            var a = new DoubleAnimationUsingKeyFrames();
            a.KeyFrames.Add(new LinearDoubleKeyFrame(1, KeyTime.FromTimeSpan(TimeSpan.FromSeconds(0.15))));
            a.KeyFrames.Add(new LinearDoubleKeyFrame(1, KeyTime.FromTimeSpan(TimeSpan.FromSeconds(seconds))));
            a.KeyFrames.Add(new LinearDoubleKeyFrame(0, KeyTime.FromTimeSpan(TimeSpan.FromSeconds(seconds + 0.4))));
            what.BeginAnimation(OpacityProperty, a);
        }
        void Toast(string text) { ((TextBlock)toast.Child).Text = text; Flash(toast, 2.6); }
        void Note(string text, double seconds) { if (gameNote != null) { gameNote.Text = text; Flash(gameNote, seconds); } }

        void SetPage(UIElement content, Action<KeyEventArgs> keyHandler, bool dim = true)
        {
            page.Children.Clear();
            page.Children.Add(content);
            RoadBackground.Dim = dim ? 0.62 : 0;
            // the big title on the main menu; a smaller one on the other pages so they have room
            title.SetSize(dim ? 42 : 84);
            subtitle.Visibility = dim ? Visibility.Collapsed : Visibility.Visible;
            header.Margin = new Thickness(0, 0, 0, dim ? 14 : 20);
            keys = keyHandler;
            content.Opacity = 0; Fade(content, 1, 0.22);
            if (root.IsLoaded) root.Focus();
        }

        // ------------------------------------------------------------ main menu
        void ShowMain()
        {
            var entries = new List<MenuEntry> {
                new MenuEntry("PLAY", "With the boards: turns on their Wi-Fi and hits the road", Theme.Lanes[3], 40) { Activate = () => Play(null) },
                new MenuEntry("PRACTICE", "No board needed: play any instrument on the keyboard", Theme.Lanes[4], 30) { Activate = ShowPractice },
                new MenuEntry("SETTINGS", "Screen, difficulty, sound, Wi-Fi", Theme.Lanes[5], 30) { Activate = ShowSettings },
                new MenuEntry("HOW TO PLAY", "Keys, boards and instruments", Theme.Lanes[2], 30) { Activate = ShowHowTo },
                new MenuEntry("QUIT", "", Theme.Lanes[0], 30) { Activate = Close },
            };
            SetPage(new Viewbox { Child = List(entries), Stretch = Stretch.Uniform, StretchDirection = StretchDirection.DownOnly, HorizontalAlignment = HorizontalAlignment.Left, VerticalAlignment = VerticalAlignment.Center }, keys = null, false);
            keys = listKeys;
        }

        // a column of entries, with the keys to move through it left in listKeys
        Action<KeyEventArgs> listKeys;
        StackPanel List(List<MenuEntry> entries)
        {
            int selected = 0; var stack = new StackPanel();
            Action<int> select = i => { selected = i; for (int k = 0; k < entries.Count; k++) entries[k].SetSelected(k == i); };
            for (int i = 0; i < entries.Count; i++) { int k = i; entries[i].MouseEnter += (s, e) => select(k); stack.Children.Add(entries[i]); }
            select(0);
            listKeys = e =>
            {
                var key = Real(e); e.Handled = true;
                if (key == Key.Down) select((selected + 1) % entries.Count);
                else if (key == Key.Up) select((selected + entries.Count - 1) % entries.Count);
                else if ((key == Key.Enter || key == Key.Space) && !e.IsRepeat) entries[selected].Activate();
                else e.Handled = false;
            };
            return stack;
        }

        // Most often this means the exe was opened from inside the zip.
        void ShowMissing()
        {
            var p = new StackPanel { VerticalAlignment = VerticalAlignment.Center, MaxWidth = 760, HorizontalAlignment = HorizontalAlignment.Left };
            p.Children.Add(Heading("THE GAME FILES AREN'T HERE", Theme.Gold, 34));
            p.Children.Add(Bullet("1.", "If you opened this from inside the zip file, close it first."));
            p.Children.Add(Bullet("2.", "Right-click the zip and choose Extract All."));
            p.Children.Add(Bullet("3.", "Open Music Machine from the new folder, and keep everything in that folder together."));
            p.Children.Add(new PillButton("QUIT", Theme.Lanes[0], false, Close) { HorizontalAlignment = HorizontalAlignment.Left, Margin = new Thickness(0, 16, 0, 0) });
            SetPage(p, e => { if (e.Key == Key.Escape || e.Key == Key.Enter) Close(); });
        }

        // ------------------------------------------------------------ practice
        void ShowPractice()
        {
            var outer = new DockPanel();
            var top = new StackPanel(); DockPanel.SetDock(top, Dock.Top); outer.Children.Add(top);
            top.Children.Add(Heading("PRACTICE", Theme.Lanes[4]));
            var about = Theme.Text("Pick an instrument and play it with these keys. Press a key when its note reaches the line, and hold it for the long ones. No board or Wi-Fi needed.", 16, Theme.Soft());
            about.Margin = new Thickness(0, 0, 0, 14); top.Children.Add(about);
            var back = new PillButton("BACK", Theme.Lanes[4], false, ShowMain) { HorizontalAlignment = HorizontalAlignment.Left, Margin = new Thickness(0, 12, 0, 0) };
            DockPanel.SetDock(back, Dock.Bottom); outer.Children.Add(back);

            var grid = new System.Windows.Controls.Primitives.UniformGrid { Columns = 3, Rows = 3 };
            var cards = new List<Border>();
            Action<int> select = i =>
            {
                practiceChoice = i;
                for (int k = 0; k < cards.Count; k++)
                {
                    var c = Theme.Lanes[k];
                    cards[k].Background = k == i ? (Brush)new LinearGradientBrush(Theme.A(c, 120), Theme.A(c, 24), 0) : Theme.Solid(Theme.Panel, 225);
                }
            };
            for (int i = 0; i < Instrument.All.Length; i++)
            {
                int k = i; var ins = Instrument.All[i];
                var words = new StackPanel { Margin = new Thickness(16, 8, 10, 8), VerticalAlignment = VerticalAlignment.Center };
                words.Children.Add(Theme.Text(ins.Name, 22, Brushes.White, FontWeights.Bold));
                words.Children.Add(Theme.Text(ins.About, 14, Theme.Soft()));
                var chips = KeyChips(ins, false); chips.Margin = new Thickness(0, 8, 0, 0); words.Children.Add(chips);
                var card = new Border { Margin = new Thickness(0, 0, 10, 10), BorderThickness = new Thickness(5, 0, 0, 0), BorderBrush = Theme.Solid(Theme.Lanes[i]), CornerRadius = Theme.Corner, Cursor = Cursors.Hand, Child = words };
                card.MouseEnter += (s, e) => select(k);
                card.MouseLeftButtonUp += (s, e) => Play(ins);
                cards.Add(card); grid.Children.Add(card);
            }
            outer.Children.Add(grid);
            select(practiceChoice);
            SetPage(outer, e =>
            {
                int i = practiceChoice; e.Handled = true;
                if (e.Key == Key.Right) select((i + 1) % 9); else if (e.Key == Key.Left) select((i + 8) % 9);
                else if (e.Key == Key.Down) select((i + 3) % 9); else if (e.Key == Key.Up) select((i + 6) % 9);
                else if ((e.Key == Key.Enter || e.Key == Key.Space) && !e.IsRepeat) Play(Instrument.All[i]);
                else if (e.Key == Key.Escape) ShowMain(); else e.Handled = false;
            });
        }

        static Border KeyCap(string key)
        {
            return new Border { Background = Theme.White(34), BorderBrush = Theme.White(70), BorderThickness = new Thickness(1, 1, 1, 2), CornerRadius = Theme.Corner, MinWidth = 22,
                Padding = new Thickness(6, 0, 6, 1), Child = new TextBlock { Text = key, FontFamily = Theme.Font, FontSize = 13, FontWeight = FontWeights.Bold, Foreground = Brushes.White, TextAlignment = TextAlignment.Center } };
        }
        static WrapPanel KeyChips(Instrument ins, bool withNames)
        {
            var row = new WrapPanel();
            foreach (var kv in ins.KeyList())
            {
                var cap = KeyCap(kv.Key); cap.Margin = new Thickness(0, 0, withNames ? 7 : 5, 0); row.Children.Add(cap);
                if (!withNames) continue;
                var name = Theme.Text(kv.Value, 15, Theme.White(225), FontWeights.Medium); name.Margin = new Thickness(0, 0, 16, 0); name.VerticalAlignment = VerticalAlignment.Center; row.Children.Add(name);
            }
            return row;
        }

        // ------------------------------------------------------------ getting ready
        // What is happening, line by line, over the rainbow bar.
        class LoadingPage : StackPanel
        {
            readonly StackPanel log = new StackPanel { Margin = new Thickness(0, 10, 0, 0) }; readonly TextBlock heading; readonly RainbowBar bar = new RainbowBar();
            public bool Problems; public TaskCompletionSource<string> Answer;
            public LoadingPage(string text)
            {
                VerticalAlignment = VerticalAlignment.Center; MaxWidth = 860; HorizontalAlignment = HorizontalAlignment.Left; MinWidth = 640;
                heading = Theme.Text(text, 44, Brushes.White, FontWeights.Bold); Children.Add(heading);
                bar.Margin = new Thickness(0, 12, 0, 8); Children.Add(bar); Children.Add(log);
            }
            public void Title(string text) { heading.Text = text; }
            public void Add(string line)
            {
                var t = line.Trim(); if (t.Length == 0 || t.StartsWith("MUSIC MACHINE")) return;
                Color colour = Theme.Lavender; string mark = "";
                if (t.StartsWith("[OK]")) { colour = Theme.Lanes[3]; mark = "✔"; t = t.Substring(4).Trim(); }
                else if (t.StartsWith("[!!]")) { colour = Theme.Gold; mark = "!"; t = t.Substring(4).Trim(); Problems = true; }
                var row = new DockPanel { Margin = new Thickness(0, 4, 0, 4) };
                var m = new TextBlock { Text = mark, Width = 26, FontSize = 17, FontFamily = mark == "✔" ? Theme.Symbols : Theme.Font, FontWeight = FontWeights.Bold, Foreground = Theme.Solid(colour) };
                DockPanel.SetDock(m, Dock.Left); row.Children.Add(m); row.Children.Add(Theme.Text(t, 17, Theme.Solid(colour)));
                log.Children.Add(row); row.Opacity = 0; Fade(row, 1, 0.2);
            }
            // stops and shows buttons; the answer is the first button's key when Enter is pressed, "back" on Esc
            public Task<string> Ask(params KeyValuePair<string, string>[] choices)
            {
                bar.Running = false; Answer = new TaskCompletionSource<string>();
                var buttons = new WrapPanel { Margin = new Thickness(-10, 20, 0, 0) };
                for (int i = 0; i < choices.Length; i++) { var c = choices[i]; buttons.Children.Add(new PillButton(c.Value, i == 0 ? Theme.Lanes[3] : Theme.Lanes[4], i == 0, () => Answer.TrySetResult(c.Key))); }
                Children.Add(buttons);
                return Answer.Task;
            }
            public void Keys(KeyEventArgs e, string enter)
            {
                if (Answer == null) return;
                if (e.Key == Key.Enter) Answer.TrySetResult(enter); else if (e.Key == Key.Escape) Answer.TrySetResult("back"); else return;
                e.Handled = true;
            }
        }
        static KeyValuePair<string, string>[] Choices() { return Opts("again", "TRY AGAIN", "anyway", "PLAY ANYWAY", "practice", "PRACTICE INSTEAD", "back", "BACK").ToArray(); }

        // ------------------------------------------------------------ play
        // practice: the instrument to play on the keyboard, or null for the real boards
        async void Play(Instrument practice)
        {
            if (host != null) { Toast("The game is still closing - try again in a moment"); return; }
            if (Test.Folder == null && Process.GetProcessesByName("MusicMachine").Any()) { Toast("The game is already open in another window"); return; }

            var loading = new LoadingPage(practice == null ? "GETTING READY" : practice.Name + " PRACTICE");
            SetPage(loading, e => loading.Keys(e, "again"));

            // 1) the network for the boards, done by Setup\Connect.ps1
            if (practice == null && (Test.Folder == null || Test.Setup))
            {
                loading.Add("Checking the firewall and Wi-Fi. If Windows asks, click Yes.");
                await RunSetup(loading);
                if (loading.Problems)
                {
                    string answer = await loading.Ask(Choices());
                    if (answer == "again") { Play(null); return; }
                    if (answer == "practice") { ShowPractice(); return; }
                    if (answer == "back") { ShowMain(); return; }
                    loading = new LoadingPage("GETTING READY"); var l = loading; SetPage(loading, e => l.Keys(e, "back"));
                }
            }

            // 2) the game, inside this window
            loading.Title("LOADING");
            loading.Add("Opening the road...");
            try
            {
                settings.InstallGameIni(practice != null);
                OpenGamePage(practice);
                string id = Guid.NewGuid().ToString("N");
                ready = new EventWaitHandle(false, EventResetMode.ManualReset, @"Local\MusicMachineReady" + id);
                show = new EventWaitHandle(false, EventResetMode.ManualReset, @"Local\MusicMachineShow" + id);
                // all read by Setup\Smooth's d3d11.dll
                Environment.SetEnvironmentVariable("MM_READY", @"Local\MusicMachineReady" + id);
                Environment.SetEnvironmentVariable("MM_SHOW", @"Local\MusicMachineShow" + id);
                Environment.SetEnvironmentVariable("MM_SMOOTH", settings.Bool("SmoothMode") ? "1" : "0");
                Environment.SetEnvironmentVariable("MM_GLOW", settings.Bool("Glow") ? "1" : "0");
                Environment.SetEnvironmentVariable("MM_LOCAL", practice != null ? "1" : "0");
                var scale = PresentationSource.FromVisual(this).CompositionTarget.TransformToDevice;
                GameHost.KeepFront(true);
                var started = host;
                started.Start(Paths.GameExe, settings.GameArguments((int)(started.ActualWidth * scale.M11), (int)(started.ActualHeight * scale.M22)));
                var process = started.Process;
                process.EnableRaisingEvents = true;
                process.Exited += (s, e) => Dispatcher.BeginInvoke(new Action(() => { if (host == started) GameClosed(); }));

                var clock = Stopwatch.StartNew(); bool slow = false; double adopted = 0;
                while (true)
                {
                    if (host != started || leaving) return;
                    double t = clock.Elapsed.TotalSeconds;
                    if (!started.Ready && started.TryAdopt()) adopted = t;
                    if (started.Ready && (ready.WaitOne(0) || t - adopted > 5)) break;      // 5 s: the helper isn't there to tell us
                    if (!slow && t > 9) { slow = true; loading.Add("The first time takes longer while Windows checks the new files. Please wait..."); }
                    if (t > 240) throw new Exception("the game didn't open its window");
                    await Task.Delay(15);
                }
                await ShowGamePage(practice);
            }
            catch (Exception ex)
            {
                if (host != null) host.Kill();
                DropGamePage();
                loading.Add("[!!] Couldn't open the game: " + (ex is UnauthorizedAccessException ? "Windows doesn't allow changes in this folder. Move the Music Machine folder to your Desktop or Documents." : ex.Message));
                string answer = await loading.Ask(Opts("again", "TRY AGAIN", "back", "BACK").ToArray());
                if (answer == "again") Play(practice); else ShowMain();
            }
        }

        Task RunSetup(LoadingPage loading)
        {
            string q = "\"";
            string args = "-NoProfile -ExecutionPolicy Bypass -File " + q + Paths.Connect + q + " -SetupOnly" +
                          " -WifiName " + q + settings["WifiName"].Replace(q, "") + q + " -WifiPassword " + q + settings["WifiPassword"].Replace(q, "") + q +
                          " -Port " + (int)settings.Num("Port") + (settings.Bool("AutoHotspot") ? "" : " -NoHotspot");
            return Task.Run(() =>
            {
                try
                {
                    var psi = new ProcessStartInfo("powershell.exe", args)
                    {
                        UseShellExecute = false, RedirectStandardOutput = true, RedirectStandardError = true, CreateNoWindow = true, WorkingDirectory = Paths.Setup,
                    };
                    using (var p = Process.Start(psi))
                    {
                        p.ErrorDataReceived += (s, e) => { if (!string.IsNullOrWhiteSpace(e.Data)) Debug.WriteLine(e.Data); };   // the script explains problems itself
                        p.BeginErrorReadLine();
                        string line;
                        while ((line = p.StandardOutput.ReadLine()) != null) { var l = line; Dispatcher.Invoke(() => loading.Add(l)); }
                        p.WaitForExit();
                        if (p.ExitCode != 0) Dispatcher.Invoke(() => loading.Add("[!!] The Wi-Fi setup stopped early, so the boards may not connect."));
                    }
                }
                catch (Exception ex) { Dispatcher.Invoke(() => loading.Add("[!!] Couldn't run the Wi-Fi setup: " + ex.Message)); }
            });
        }

        // The page the game plays in: a bar of buttons on top, the game, and in PRACTICE the keys to press under it.
        void OpenGamePage(Instrument practice)
        {
            leaving = false;
            gamePage = new Grid();
            gamePage.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
            gamePage.RowDefinitions.Add(new RowDefinition { Height = new GridLength(1, GridUnitType.Star) });
            gamePage.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });

            var buttons = new DockPanel { Margin = new Thickness(12, 0, 12, 3), VerticalAlignment = VerticalAlignment.Center, LastChildFill = true };
            var menu = new BarButton("MENU", "Esc", Theme.Lanes[0], OpenPause);
            DockPanel.SetDock(menu, Dock.Left); buttons.Children.Add(menu);
            var right = new StackPanel { Orientation = Orientation.Horizontal };
            right.Children.Add(new BarButton("START / STOP", "Space", Theme.Lanes[3], () => host.Tap(0x20)));
            right.Children.Add(new BarButton("RESTART", "R", Theme.Lanes[4], () => host.Tap(0x52)));
            right.Children.Add(new BarButton("MUSIC", "M", Theme.Lanes[6], () => host.Tap(0x4D)));
            right.Children.Add(new BarButton("FULL SCREEN", "F11", Theme.Lanes[2], () => SetFullScreen(!fullScreen)));
            DockPanel.SetDock(right, Dock.Right); buttons.Children.Add(right);
            gameNote = Theme.Text("", 15, Theme.Solid(Theme.Gold), FontWeights.Bold);
            gameNote.VerticalAlignment = VerticalAlignment.Center; gameNote.HorizontalAlignment = HorizontalAlignment.Center; gameNote.TextTrimming = TextTrimming.CharacterEllipsis; gameNote.Margin = new Thickness(10, 0, 10, 0);
            buttons.Children.Add(gameNote);

            var barGrid = new Grid { Height = BarHeight, Background = Theme.Solid(Curtain) };
            barGrid.Children.Add(buttons);
            barGrid.Children.Add(new Border { Height = 3, VerticalAlignment = VerticalAlignment.Bottom, Background = Theme.Rainbow() });
            gameBar = new Border { Child = barGrid, Visibility = fullScreen ? Visibility.Collapsed : Visibility.Visible };
            Grid.SetRow(gameBar, 0); gamePage.Children.Add(gameBar);

            if (practice != null)
            {
                strip = new StackPanel { Orientation = Orientation.Horizontal, HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center };
                FillStrip(practice);
                var stripBar = new Border { Height = StripHeight, Background = Theme.Solid(Curtain), Child = strip };
                Grid.SetRow(stripBar, 2); gamePage.Children.Add(stripBar);
            }

            host = new GameHost();
            Grid.SetRow(host, 1); gamePage.Children.Add(host);
            gamePage.Opacity = 0; gamePage.IsHitTestVisible = false;
            host.Visibility = Visibility.Hidden;     // the loading page stays in view until the game is drawing
            root.Children.Add(gamePage);
            root.UpdateLayout();
            root.Focus();
        }

        void FillStrip(Instrument ins)
        {
            strip.Children.Clear();
            int i = Array.IndexOf(Instrument.All, ins);
            var name = Theme.Text(ins.Name, 18, Theme.Solid(Theme.Lanes[i]), FontWeights.Bold); name.Margin = new Thickness(0, 0, 22, 0); name.VerticalAlignment = VerticalAlignment.Center;
            strip.Children.Add(name);
            var chips = KeyChips(ins, true); chips.VerticalAlignment = VerticalAlignment.Center; strip.Children.Add(chips);
            strip.Children.Add(new BarButton("NEXT INSTRUMENT", "Tab", Theme.Lanes[(i + 1) % 9], NextInstrument) { Margin = new Thickness(12, 0, 0, 0) });
        }
        void NextInstrument()
        {
            if (player == null) return;
            practiceChoice = (Array.IndexOf(Instrument.All, player.Now) + 1) % Instrument.All.Length;
            player.Change(Instrument.All[practiceChoice]); FillStrip(player.Now);
        }

        async Task ShowGamePage(Instrument practice)
        {
            var h = host;
            Fade(curtain, 1, 0.22); await Task.Delay(240);       // the menu fades to night blue, and the game fades in from it
            if (host != h || leaving) return;
            if (practice != null) player = new KeyboardPlayer((int)settings.Num("Port"), practice, settings.Bool("HitSounds"));
            playing = true; UpdatePaused();
            host.Visibility = Visibility.Visible;
            gamePage.IsHitTestVisible = true; gamePage.BeginAnimation(OpacityProperty, null); gamePage.Opacity = 1;
            host.Fit();
            show.Set();
            Front();
            GameHost.KeepFront(false);
            StayAwake(true); idle.Start();
        }

        void DropGamePage()
        {
            GameHost.KeepFront(false); StayAwake(false); idle.Stop(); Mouse.OverrideCursor = null;
            ClosePause();
            if (player != null) player.Dispose();
            if (gamePage != null) root.Children.Remove(gamePage);
            if (host != null) host.Dispose();
            if (ready != null) ready.Dispose();
            if (show != null) show.Dispose();
            gamePage = null; host = null; gameBar = null; gameNote = null; strip = null; player = null; ready = null; show = null; playing = false;
            UpdatePaused();
            Fade(curtain, 0, 0.35);
        }

        // Keys while the game is showing: Esc, F11 and the practice keys are ours, everything else goes to the game.
        void GameKey(KeyEventArgs e, bool down)
        {
            var key = Real(e);
            if (key == Key.F4 && Keyboard.Modifiers == ModifierKeys.Alt) return;       // Alt+F4 closes the window
            e.Handled = true;
            if (!playing) { if (key == Key.Escape && down && !e.IsRepeat) LeaveGame(); return; }   // Esc while loading: back to the menu
            if (pause != null) { if (down) pause.Key(e); return; }
            if (down && e.IsRepeat) return;
            if (key == Key.Escape) { if (down) OpenPause(); return; }
            if (player != null && key == Key.Tab) { if (down) NextInstrument(); return; }
            if (player != null && player.Press(key, down)) return;
            // Oem3 (`) would open Unreal's console
            if (key == Key.Oem3 || key == Key.F11 || key == Key.LeftAlt || key == Key.RightAlt || key == Key.Tab || key == Key.LWin || key == Key.RWin) return;
            int vk = KeyInterop.VirtualKeyFromKey(key);
            if (vk != 0) host.Key(vk, down);
        }

        // ------------------------------------------------------------ the in-game menu (Esc)
        // A see-through window over the game: the game's picture covers anything drawn in the main window.
        class PauseMenu : Window
        {
            [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr w, IntPtr after, int x, int y, int cx, int cy, uint flags);
            [DllImport("user32.dll")] static extern int SetWindowLong(IntPtr w, int index, int value);
            [DllImport("user32.dll")] static extern int GetWindowLong(IntPtr w, int index);
            readonly Action<KeyEventArgs> listKeys; readonly Action resume;
            public PauseMenu(Window owner, UIElement list, Action<KeyEventArgs> listKeys, Action resume)
            {
                this.listKeys = listKeys; this.resume = resume;
                Owner = owner; WindowStyle = WindowStyle.None; AllowsTransparency = true; ShowInTaskbar = false; ShowActivated = false; ResizeMode = ResizeMode.NoResize;
                Title = "Music Machine menu"; Background = Theme.Solid(Curtain, 170); UseLayoutRounding = true;
                var inside = new StackPanel { Margin = new Thickness(40, 26, 40, 24) };
                var t = Theme.Text("MUSIC MACHINE", 34, Theme.Rainbow(), FontWeights.Bold); t.HorizontalAlignment = HorizontalAlignment.Center; t.Margin = new Thickness(0, 0, 0, 18);
                inside.Children.Add(t); inside.Children.Add(list);
                var frame = new Grid { HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center, Background = Theme.Solid(Theme.Panel, 246) };
                frame.Children.Add(inside);
                frame.Children.Add(new Border { Height = 3, VerticalAlignment = VerticalAlignment.Top, Background = Theme.Rainbow() });
                frame.Children.Add(new Border { Height = 3, VerticalAlignment = VerticalAlignment.Bottom, Background = Theme.Rainbow() });
                Content = frame; Opacity = 0;
                SourceInitialized += (s, e) => { var h = new WindowInteropHelper(this).Handle; SetWindowLong(h, -20, GetWindowLong(h, -20) | 0x08000000); };   // clicks don't take the keyboard
                Loaded += (s, e) => Fade(this, 1, 0.14);
            }
            public void Place(GameHost over)
            {
                int x, y, w, h; if (over == null || !over.ScreenRect(out x, out y, out w, out h)) return;
                SetWindowPos(new WindowInteropHelper(this).EnsureHandle(), IntPtr.Zero, x, y, w, h, 0x0014);
            }
            public void Key(KeyEventArgs e) { if (Real(e) == System.Windows.Input.Key.Escape) { if (!e.IsRepeat) resume(); } else listKeys(e); }
        }

        void OpenPause()
        {
            if (!playing || pause != null || leaving) return;
            if (player != null) player.Silence();
            var list = List(new List<MenuEntry> {
                new MenuEntry("KEEP PLAYING", "", Theme.Lanes[3], 26) { Activate = ClosePause },
                new MenuEntry("RESTART THE SONG", "", Theme.Lanes[4], 26) { Activate = () => { ClosePause(); host.Tap(0x52); } },
                new MenuEntry(fullScreen ? "PLAY IN A WINDOW" : "FULL SCREEN", "", Theme.Lanes[2], 26) { Activate = () => { ClosePause(); SetFullScreen(!fullScreen); } },
                new MenuEntry("BACK TO THE MENU", "", Theme.Lanes[0], 26) { Activate = () => { ClosePause(); LeaveGame(); } },
            });
            pause = new PauseMenu(this, list, listKeys, ClosePause);
            pause.Place(host); pause.Show(); pause.Place(host);
            root.Focus();
        }
        void ClosePause() { if (pause == null) return; var p = pause; pause = null; p.Close(); if (gamePage != null) { Front(); } }

        async void LeaveGame()
        {
            if (leaving || host == null) return;
            leaving = true;
            var h = host; var oldPage = gamePage;
            if (playing) { show.Reset(); await Task.Delay(260); }   // the game fades out first
            // the same night blue is drawn behind the game before the game goes away, so nothing flickers
            curtain.BeginAnimation(OpacityProperty, null); curtain.Opacity = 1; oldPage.Opacity = 0;
            await Task.Delay(50);
            h.Visibility = Visibility.Hidden; oldPage.Visibility = Visibility.Hidden;     // the menu comes back at once; the game closes behind it
            gamePage = null; playing = false; UpdatePaused();
            if (player != null) { player.Dispose(); player = null; }
            ShowMain(); Fade(curtain, 0, 0.35);
            await h.Stop();
            gamePage = oldPage;
            DropGamePage();
        }

        void GameClosed()
        {
            if (leaving) return;                     // LeaveGame tidies up
            bool opened = playing, crashed = true;
            try { crashed = host.Process.ExitCode != 0; } catch { }
            DropGamePage();
            ShowMain();
            Front();
            Toast(!opened ? "The game closed before it opened. Please try again." : crashed ? "The game stopped unexpectedly. Press PLAY to start again." : "Thanks for playing!");
        }

        // The whole app, menu and game alike.
        void SetFullScreen(bool on)
        {
            if (fullScreen == on) return;
            fullScreen = on; ClosePause();
            if (gameBar != null) gameBar.Visibility = on ? Visibility.Collapsed : Visibility.Visible;
            if (on) { before = WindowState == WindowState.Maximized ? WindowState.Maximized : WindowState.Normal; WindowState = WindowState.Normal; WindowStyle = WindowStyle.None; ResizeMode = ResizeMode.NoResize; WindowState = WindowState.Maximized; }
            else { WindowState = WindowState.Normal; WindowStyle = WindowStyle.SingleBorderWindow; ResizeMode = ResizeMode.CanResize; WindowState = before; }
            root.Focus();
        }

        // ------------------------------------------------------------ how to play
        void ShowHowTo()
        {
            var grid = new Grid();
            grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(12) });
            grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });

            var left = new StackPanel();
            left.Children.Add(Heading("WITH THE BOARDS", Theme.Lanes[3]));
            string[] steps = {
                "Press PLAY. This laptop lets the boards in and turns on the " + settings["WifiName"] + " Wi-Fi (password " + settings["WifiPassword"] + "). Only one laptop in the room should do this.",
                "Turn the boards on. Each one joins by itself and its name goes green.",
                "Press SPACE. Play each note when it reaches the line, and hold the long ones.",
            };
            for (int i = 0; i < steps.Length; i++) left.Children.Add(Bullet((i + 1) + ".", steps[i]));
            left.Children.Add(Heading("WITHOUT A BOARD", Theme.Lanes[4]));
            left.Children.Add(Bullet("•", "PRACTICE lets you play any instrument on this keyboard. It shows the keys to press.", 22));
            left.Children.Add(Heading("KEYS IN THE GAME", Theme.Lanes[2]));
            string[,] keyList = { { "SPACE", "start / stop" }, { "R", "restart" }, { "M", "music on / off" }, { "I", "setup info and all keys" }, { "-   =", "slower / faster notes" },
                                  { "1 - 9", "test an instrument" }, { "F11", "full screen" }, { "Esc", "game menu" } };
            for (int i = 0; i < keyList.GetLength(0); i++) left.Children.Add(Bullet(keyList[i, 0], keyList[i, 1], 90));
            var leftBox = InfoBox(left, Theme.Lanes[3]); Grid.SetColumn(leftBox, 0); grid.Children.Add(leftBox);

            var right = new StackPanel();
            right.Children.Add(Heading("THE BAND", Theme.Lanes[6]));
            string[,] band = {
                { "Drums", "4 pads: crash, hat, high tom, low tom" }, { "Bass", "3 fret buttons + strum (8 chords)" },
                { "GLOCK", "3 moles: shine a light on a mole" }, { "Theremin", "move your hand over the sensor" },
                { "Piano", "7 chord buttons" }, { "Viola", "3 buttons (low, mid, high) + bow" }, { "Violin", "4 strings" },
                { "Shaker", "shake it, or hold the button" }, { "Guitar", "press low, mid or high, or strum" } };
            for (int i = 0; i < band.GetLength(0); i++) right.Children.Add(Bullet(band[i, 0], band[i, 1], 110, Theme.Lanes[i]));
            right.Children.Add(Heading("SOMETHING WRONG?", Theme.Lanes[0]));
            right.Children.Add(Bullet("•", "Slow or choppy: plug the laptop in, and turn Glow off in SETTINGS > DISPLAY.", 22));
            right.Children.Add(Bullet("•", "Hits feel early or late: SETTINGS > SOUND & SYNC.", 22));
            right.Children.Add(Bullet("•", "A board won't connect: it needs the same Wi-Fi name and password as SETTINGS > WI-FI.", 22));
            var rightBox = InfoBox(right, Theme.Lanes[6]); Grid.SetColumn(rightBox, 2); grid.Children.Add(rightBox);

            var outer = new DockPanel();
            var back = new PillButton("BACK", Theme.Lanes[4], false, ShowMain) { HorizontalAlignment = HorizontalAlignment.Left, Margin = new Thickness(0, 10, 0, 0) };
            DockPanel.SetDock(back, Dock.Bottom); outer.Children.Add(back);
            var scroll = new ScrollViewer { Content = grid, VerticalScrollBarVisibility = ScrollBarVisibility.Auto, Focusable = false };
            outer.Children.Add(scroll);
            SetPage(outer, e =>
            {
                e.Handled = true;
                if (e.Key == Key.Escape || e.Key == Key.Enter || e.Key == Key.Back) ShowMain();
                else if (e.Key == Key.Down) scroll.ScrollToVerticalOffset(scroll.VerticalOffset + 60);
                else if (e.Key == Key.Up) scroll.ScrollToVerticalOffset(scroll.VerticalOffset - 60);
                else e.Handled = false;
            });
        }

        static Border InfoBox(UIElement inside, Color c)
        {
            return new Border { Child = inside, Background = Theme.Solid(Theme.Panel, 225), BorderBrush = Theme.Solid(c), BorderThickness = new Thickness(5, 0, 0, 0), CornerRadius = Theme.Corner, Padding = new Thickness(18, 8, 16, 8) };
        }

        static TextBlock Heading(string text, Color c, double size = 22)
        {
            var t = Theme.Text(text, size, Theme.Solid(c), FontWeights.Bold);
            t.Margin = new Thickness(0, 6, 0, 8);
            return t;
        }

        static UIElement Bullet(string head, string text, double headWidth = 30, Color? color = null)
        {
            var g = new Grid { Margin = new Thickness(0, 0, 0, 6) };
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(headWidth) });
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            var h = Theme.Text(head, 16, color.HasValue ? Theme.Solid(color.Value) : Theme.White(230), FontWeights.Bold);
            var b = Theme.Text(text, 16, Theme.White(200));
            Grid.SetColumn(b, 1);
            g.Children.Add(h); g.Children.Add(b);
            return g;
        }

        // ------------------------------------------------------------ settings
        // the rows on the open tab, so the arrow keys can move through them: what left/right and Enter do
        class RowItem { public Border Box; public Action<int> Step; public Action Press; public TextBox Field; }
        readonly List<RowItem> rowItems = new List<RowItem>(); int rowAt;
        static readonly string[] Tabs = { "DISPLAY", "GAMEPLAY", "SOUND & SYNC", "WI-FI" };

        void ShowSettings() { editing = settings.Copy(); BuildSettingsPage(); }

        void BuildSettingsPage()
        {
            rowItems.Clear(); rowAt = 0;
            var grid = new Grid();
            grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(230) });
            grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            grid.RowDefinitions.Add(new RowDefinition { Height = new GridLength(1, GridUnitType.Star) });
            grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });

            var tabStack = new StackPanel();
            tabStack.Children.Add(Heading("SETTINGS", Theme.Lanes[5]));
            for (int i = 0; i < Tabs.Length; i++)
            {
                var n = Tabs[i];
                var entry = new MenuEntry(n, "", Theme.Lanes[i * 2 % 9], 20) { MinWidth = 206, Margin = new Thickness(0, 0, 0, 7) };
                entry.SetSelected(n == settingsTab);
                entry.Activate = () => { settingsTab = n; BuildSettingsPage(); };
                tabStack.Children.Add(entry);
            }
            Grid.SetColumn(tabStack, 0); grid.Children.Add(tabStack);

            var rows = new StackPanel { Margin = new Thickness(10, 0, 6, 0) };
            switch (settingsTab)
            {
                case "DISPLAY": DisplayRows(rows); break;
                case "GAMEPLAY": GameplayRows(rows); break;
                case "SOUND & SYNC": SoundRows(rows); break;
                default: WifiRows(rows); break;
            }
            var scroll = new ScrollViewer { Content = rows, VerticalScrollBarVisibility = ScrollBarVisibility.Auto, Focusable = false };
            Grid.SetColumn(scroll, 1); grid.Children.Add(scroll);

            var bottom = new DockPanel { Margin = new Thickness(0, 12, 0, 0) };
            var buttons = new StackPanel { Orientation = Orientation.Horizontal };
            buttons.Children.Add(new PillButton("RESET TO DEFAULTS", Theme.Lanes[0], false, () => { editing.Reset(); BuildSettingsPage(); Toast("Back to the defaults"); }));
            buttons.Children.Add(new PillButton("SAVE AND GO BACK", Theme.Lanes[3], true, SaveSettings));
            DockPanel.SetDock(buttons, Dock.Right); bottom.Children.Add(buttons);
            var hint = Theme.Text("↑ ↓  choose    ← →  change    Tab  next page    Esc  save and go back", 13, Theme.Soft(170)); hint.VerticalAlignment = VerticalAlignment.Center;
            bottom.Children.Add(hint);
            Grid.SetRow(bottom, 1); Grid.SetColumnSpan(bottom, 2); grid.Children.Add(bottom);

            SetPage(grid, SettingsKey);
            MarkRow();
        }

        void SettingsKey(KeyEventArgs e)
        {
            bool typing = Keyboard.FocusedElement is TextBox; var row = rowAt < rowItems.Count ? rowItems[rowAt] : null;
            e.Handled = true;
            if (e.Key == Key.Escape) SaveSettings();
            else if (e.Key == Key.Tab)
            {
                int d = Keyboard.Modifiers == ModifierKeys.Shift ? Tabs.Length - 1 : 1;
                settingsTab = Tabs[(Array.IndexOf(Tabs, settingsTab) + d) % Tabs.Length]; BuildSettingsPage();
            }
            else if (e.Key == Key.Down || e.Key == Key.Up) { if (rowItems.Count > 0) { rowAt = (rowAt + (e.Key == Key.Down ? 1 : rowItems.Count - 1)) % rowItems.Count; root.Focus(); MarkRow(); } }
            else if (typing || row == null) e.Handled = false;
            else if ((e.Key == Key.Left || e.Key == Key.Right) && row.Step != null) row.Step(e.Key == Key.Left ? -1 : 1);
            else if ((e.Key == Key.Enter || e.Key == Key.Space) && row.Field != null) { row.Field.Focus(); row.Field.SelectAll(); }
            else if ((e.Key == Key.Enter || e.Key == Key.Space) && row.Press != null) row.Press();
            else e.Handled = false;
        }
        void MarkRow()
        {
            for (int i = 0; i < rowItems.Count; i++) rowItems[i].Box.BorderBrush = i == rowAt ? Theme.Solid(Theme.Accent) : Theme.White(26);
            if (rowAt < rowItems.Count && rowItems[rowAt].Box.IsLoaded) rowItems[rowAt].Box.BringIntoView();
        }

        void SaveSettings()
        {
            if (editing["WifiName"].Length == 0) { Toast("The Wi-Fi needs a name"); return; }
            if (editing["WifiPassword"].Length < 8) { Toast("The Wi-Fi password needs at least 8 characters"); return; }
            int port;
            if (!int.TryParse(editing["Port"], out port) || port < 1024 || port > 65535) { Toast("The port must be a number from 1024 to 65535"); return; }
            bool window = editing["WindowMode"] != settings["WindowMode"];
            settings = editing.Copy();
            UpdateFooter();
            ShowMain();
            if (window) SetFullScreen(settings["WindowMode"] == "Fullscreen");
            try { if (Test.Folder == null) settings.Save(Paths.SettingsFile); Toast("Settings saved"); }
            catch (Exception) { Toast("Settings are on for now, but couldn't be saved in this folder"); }
        }

        // a settings row: name and help on the left, the control on the right
        Border Row(string label, string help, FrameworkElement control)
        {
            var g = new Grid();
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1.35, GridUnitType.Star) });
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star), MaxWidth = 370 });
            var left = new StackPanel { Margin = new Thickness(0, 0, 20, 0), VerticalAlignment = VerticalAlignment.Center };
            left.Children.Add(Theme.Text(label, 19, Brushes.White, FontWeights.Bold));
            if (!string.IsNullOrEmpty(help)) { var h = Theme.Text(help, 14, Theme.Soft()); h.Margin = new Thickness(0, 2, 0, 0); left.Children.Add(h); }
            control.VerticalAlignment = VerticalAlignment.Center;
            Grid.SetColumn(control, 1);
            g.Children.Add(left); g.Children.Add(control);
            var box = new Border
            {
                Child = g, Background = Theme.Solid(Theme.Panel, 232), BorderBrush = Theme.White(26), BorderThickness = new Thickness(3, 0, 0, 0),
                CornerRadius = Theme.Corner, Padding = new Thickness(18, 9, 16, 9), Margin = new Thickness(0, 0, 0, 8)
            };
            var item = new RowItem { Box = box };
            foreach (var c in control is Grid && !(control is Stepper) ? ((Grid)control).Children.Cast<UIElement>() : new UIElement[] { control })
            {
                var s = c as Stepper; var t = c as Toggle; var f = c as TextBox;
                if (s != null) item.Step = s.Step;
                if (t != null) { item.Press = t.Flip; if (item.Step == null) item.Step = d => t.Flip(); }
                if (f != null) item.Field = f;
            }
            int at = rowItems.Count; rowItems.Add(item);
            box.MouseEnter += (s, e) => { rowAt = at; MarkRow(); };
            return box;
        }

        static List<KeyValuePair<string, string>> Opts(params string[] pairs)
        {
            var l = new List<KeyValuePair<string, string>>();
            for (int i = 0; i + 1 < pairs.Length; i += 2) l.Add(new KeyValuePair<string, string>(pairs[i], pairs[i + 1]));
            return l;
        }
        static List<KeyValuePair<string, string>> Range(double from, double to, double step, Func<double, string> label)
        {
            var l = new List<KeyValuePair<string, string>>();
            for (double x = from; x <= to + step / 2; x += step)
            {
                double r = Math.Round(x, 3);
                l.Add(new KeyValuePair<string, string>(r.ToString(CultureInfo.InvariantCulture), label(r)));
            }
            return l;
        }
        Stepper Choice(string key, List<KeyValuePair<string, string>> options, bool wrap = true)
        {
            var s = new Stepper(options, editing[key], wrap);
            s.Changed = value => editing[key] = value;
            return s;
        }
        Toggle Switch(string key)
        {
            var t = new Toggle(editing.Bool(key));
            t.Changed = on => editing[key] = on ? "True" : "False";
            return t;
        }
        TextBox Field(string key)
        {
            var t = new TextBox
            {
                Text = editing[key], FontFamily = Theme.Font, FontSize = 18, Foreground = Brushes.White, Background = Theme.White(25),
                BorderBrush = Theme.White(70), BorderThickness = new Thickness(1.5), CaretBrush = Brushes.White, Padding = new Thickness(10, 6, 10, 6),
                SelectionBrush = Theme.Solid(Theme.Accent),
            };
            t.TextChanged += (s, e) => editing[key] = t.Text.Trim();
            return t;
        }

        void DisplayRows(Panel rows)
        {
            rows.Children.Add(Row("Window", "F11 switches at any time, in the menu and in the game.",
                Choice("WindowMode", Opts("Windowed", "Windowed", "Fullscreen", "Full screen"))));
            rows.Children.Add(Row("Frame rate", "Matching the screen looks smoothest. Lower it if the laptop gets hot.",
                Choice("MaxFps", Opts("Screen", "Match this screen (" + Settings.ScreenHz() + " fps)", "30", "30 fps", "60", "60 fps", "120", "120 fps", "144", "144 fps"))));
            rows.Children.Add(Row("Glow", "Soft light around the notes. Turn it off if the game feels slow.", Switch("Glow")));
            rows.Children.Add(Row("Smooth mode", "Much faster on some laptops. Turn it off only if the picture looks wrong.", Switch("SmoothMode")));
            rows.Children.Add(Row("Opening logo", "Any key skips it, too.", Switch("Intro")));
        }
        void GameplayRows(Panel rows)
        {
            var songs = Opts("song.mid", "4:00, every instrument plays");
            string[,] known = {
                { "song_4m00_no_fill.mid", "4:00, original parts only" },
                { "song_1m36.mid", "1:36, short version" },
                { "song_full_10min.mid", "Full song, about 10 minutes" } };
            try
            {
                foreach (var f in Directory.GetFiles(Paths.MusicFolder, "*.mid").Select(System.IO.Path.GetFileName).OrderBy(x => x))
                {
                    if (f.Equals("song.mid", StringComparison.OrdinalIgnoreCase)) continue;
                    string label = f.Substring(0, f.Length - 4).Replace('_', ' ');
                    for (int i = 0; i < known.GetLength(0); i++) if (known[i, 0].Equals(f, StringComparison.OrdinalIgnoreCase)) label = known[i, 1];
                    songs.Add(new KeyValuePair<string, string>(f, label));
                }
            }
            catch { }
            rows.Children.Add(Row("Song", "The short version has no piano part.", Choice("Song", songs)));
            rows.Children.Add(Row("Difficulty", "How close to the line a hit has to be.",
                Choice("Difficulty", Opts("Easy", "Easy", "Normal", "Normal", "Hard", "Hard", "Expert", "Expert"), false)));
            rows.Children.Add(Row("Note speed", "How fast the notes come down the road. Slower gives more time to see what's coming.",
                Choice("NoteSpeed", Range(2, 8, 0.5, x => (x <= 2.5 ? "Very fast" : x <= 3.5 ? "Fast" : x <= 4.5 ? "Normal" : x <= 6 ? "Slow" : "Very slow") +
                    "  (" + x.ToString("0.#", CultureInfo.InvariantCulture) + " s)"), false)));
            rows.Children.Add(Row("Count-in", "Seconds before the first note after pressing SPACE.",
                Choice("LeadInSeconds", Range(0, 10, 1, x => x + " s"), false)));
            rows.Children.Add(Row("Strict lanes", "On: only the right lane counts. Off: any lane of the right instrument counts.", Switch("StrictLanes")));
        }

        void SoundRows(Panel rows)
        {
            rows.Children.Add(Row("Music", "Play the song through the speakers.", Switch("PlayMusic")));
            rows.Children.Add(Row("Song plays every part", "On: the song plays all the instruments. " +
                "Off: a connected player's part is left out, and their hits make the sound.", Switch("SongPlaysEveryPart")));
            var hit = new Grid();
            hit.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            hit.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            var hitSwitch = Switch("HitSounds"); hitSwitch.HorizontalAlignment = HorizontalAlignment.Left;
            var volume = Choice("HitSoundVolume", Range(0, 1, 0.1, x => Math.Round(x * 100) + " %"), false);
            volume.Margin = new Thickness(8, 0, 0, 0);
            Grid.SetColumn(volume, 1);
            hit.Children.Add(hitSwitch); hit.Children.Add(volume);
            rows.Children.Add(Row("Hit sounds", "The game plays a note for every hit. Best with the setting above off.", hit));
            rows.Children.Add(Row("Input timing", "If good hits keep being judged wrong, move this 10-20 ms at a time.",
                Choice("LatencyOffsetMs", Range(-300, 300, 10, x => (x > 0 ? "+" : "") + x + " ms"), false)));
            rows.Children.Add(Row("Music timing", "If the music and the notes don't line up (common with Bluetooth speakers), move this until they do.",
                Choice("MusicOffsetMs", Range(-500, 500, 10, x => (x > 0 ? "+" : "") + x + " ms"), false)));
        }

        void WifiRows(Panel rows)
        {
            rows.Children.Add(Row("Turn on the hotspot", "On: PLAY turns on this laptop's hotspot with the name below. " +
                "Off: the laptop is already on a router with that name.", Switch("AutoHotspot")));
            rows.Children.Add(Row("Wi-Fi name", null, Field("WifiName")));
            rows.Children.Add(Row("Wi-Fi password", "At least 8 characters.", Field("WifiPassword")));
            rows.Children.Add(Row("Port", "The port the boards send to (default 8000).", Field("Port")));
            var note = Theme.Text("The boards have this Wi-Fi name, password and port written in their code (MusicMachineWiFi.h). " +
                                  "If you change them here, change them in every board's code too, or the boards won't find the game.", 15, Theme.Solid(Theme.Gold));
            note.Margin = new Thickness(4, 6, 4, 0);
            rows.Children.Add(note);
        }
    }
}
