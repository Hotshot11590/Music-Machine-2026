// Music Machine start menu, VERSION 2
// Opens before the game: PLAY / SETTINGS / HOW TO PLAY / QUIT. Settings are saved in Setup\Settings.ini (next to the
// game, so they travel with the folder). PLAY runs Setup\Connect.ps1 -SetupOnly (firewall, Wi-Fi hotspot, game
// settings file) and then runs the game INSIDE this window (GameHost), under a thin bar of buttons. The menu window keeps
// the keyboard and passes the keys on to the game. Esc goes back to the menu. Build with Setup\Menu\build.ps1.
// v2: the game plays inside the menu's window; full screen for the whole app (F11); smooth mode and glow (Setup\Smooth).
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Media.Animation;
using System.Windows.Media.Effects;
using System.Windows.Media.Imaging;
using System.Windows.Shapes;
using System.Windows.Threading;

namespace MusicMachineMenu
{
    static class Program
    {
        public const string Version = "2.0";

        [STAThread]
        static void Main(string[] args)
        {
            string shot = null, page = "main", tab = null;
            for (int i = 0; i + 1 < args.Length; i++)
            {
                if (args[i] == "--test") Test.Folder = args[i + 1];   // for testing: PLAY skips the Wi-Fi setup and uses this folder for the game's saves
                if (args[i] == "--root") Paths.Root = System.IO.Path.GetFullPath(args[i + 1]);
                if (args[i] == "--shot") shot = args[i + 1];       // for testing: save a picture of a page and close
                if (args[i] == "--page") page = args[i + 1];
                if (args[i] == "--tab") tab = args[i + 1];
                if (args[i] == "--dump")   // for testing: write the game settings file and game options the menu would use
                {
                    var s = new Settings(); s.Load(Paths.SettingsFile);
                    File.WriteAllText(args[i + 1], s.BuildGameIni() + "\r\n; game options: " + s.GameArguments(1600, 900) + "\r\n");
                    return;
                }
            }
            var app = new Application { ShutdownMode = ShutdownMode.OnMainWindowClose };
            if (shot != null)
            {
                var w = new MenuWindow();
                w.ShowInTaskbar = false; w.Left = -4000; w.WindowStartupLocation = WindowStartupLocation.Manual;
                w.Loaded += async (s, e) =>
                {
                    w.OpenPage(page, tab);
                    await Task.Delay(900);
                    var root = (FrameworkElement)w.Content;
                    var bmp = new RenderTargetBitmap((int)root.ActualWidth, (int)root.ActualHeight, 96, 96, PixelFormats.Pbgra32);
                    bmp.Render(root);
                    var png = new PngBitmapEncoder(); png.Frames.Add(BitmapFrame.Create(bmp));
                    using (var f = File.Create(shot)) png.Save(f);
                    w.Close();
                };
                app.Run(w);
                return;
            }
            app.DispatcherUnhandledException += (s, e) =>
            {
                MessageBox.Show("Something went wrong in the menu:\n\n" + e.Exception.Message, "Music Machine");
                e.Handled = true;
            };
            app.Run(new MenuWindow());
        }
    }

    static class Test { public static string Folder; }

    // ------------------------------------------------------------------ files and settings
    static class Paths
    {
        public static string Root = AppDomain.CurrentDomain.BaseDirectory.TrimEnd('\\');
        public static string Setup { get { return System.IO.Path.Combine(Root, "Setup"); } }
        public static string SettingsFile { get { return System.IO.Path.Combine(Setup, "Settings.ini"); } }
        public static string Lanes { get { return System.IO.Path.Combine(Setup, "InstrumentLanes.ini"); } }
        public static string Connect { get { return System.IO.Path.Combine(Setup, "Connect.ps1"); } }
        public static string GameExe { get { return System.IO.Path.Combine(Root, @"MusicMachine\Binaries\Win64\MusicMachine.exe"); } }
        public static string MusicFolder { get { return System.IO.Path.Combine(Root, @"MusicMachine\Content\MusicFiles"); } }
    }

    class Settings
    {
        // key, default. The order here is the order in Settings.ini.
        public static readonly string[,] Defaults = {
            { "WindowMode", "Windowed" }, { "Graphics", "Safe" }, { "MaxFps", "Screen" }, { "SmoothMode", "True" }, { "Glow", "True" },
            { "Song", "song.mid" }, { "NoteSpeed", "4" }, { "Difficulty", "Normal" }, { "LeadInSeconds", "3" }, { "StrictLanes", "False" },
            { "PlayMusic", "True" }, { "SongPlaysEveryPart", "True" }, { "HitSounds", "False" }, { "HitSoundVolume", "0.9" },
            { "LatencyOffsetMs", "0" }, { "MusicOffsetMs", "0" },
            { "AutoHotspot", "True" }, { "WifiName", "MusicMachine" }, { "WifiPassword", "rainbowroad" }, { "Port", "8000" },
        };
        // Difficulty = the game's PerfectWindowMs / GoodWindowMs (how far from the note a hit still counts)
        public static readonly Dictionary<string, int[]> Windows = new Dictionary<string, int[]> {
            { "Easy", new[] { 130, 300 } }, { "Normal", new[] { 90, 220 } }, { "Hard", new[] { 60, 150 } }, { "Expert", new[] { 40, 100 } },
        };

        readonly Dictionary<string, string> v = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        public Settings() { Reset(); }
        public void Reset() { v.Clear(); for (int i = 0; i < Defaults.GetLength(0); i++) v[Defaults[i, 0]] = Defaults[i, 1]; }
        public Settings Copy() { var s = new Settings(); foreach (var kv in v) s.v[kv.Key] = kv.Value; return s; }
        public string this[string k] { get { string s; return v.TryGetValue(k, out s) ? s : ""; } set { v[k] = value; } }
        public bool Bool(string k) { return this[k].Equals("true", StringComparison.OrdinalIgnoreCase); }
        public double Num(string k) { double d; double.TryParse(this[k], NumberStyles.Float, CultureInfo.InvariantCulture, out d); return d; }

        public void Load(string path)
        {
            if (!File.Exists(path)) return;
            foreach (var raw in File.ReadAllLines(path))
            {
                var t = raw.Trim();
                if (t.Length == 0 || t[0] == ';' || t[0] == '#' || t[0] == '[') continue;
                int i = t.IndexOf('=');
                if (i > 0) v[t.Substring(0, i).Trim()] = t.Substring(i + 1).Trim();
            }
        }
        public void Save(string path)
        {
            var sb = new StringBuilder();
            sb.AppendLine("; Music Machine settings. The start menu writes this file (SETTINGS > SAVE).");
            sb.AppendLine("; Delete it to go back to the defaults.");
            sb.AppendLine("[Menu]");
            for (int i = 0; i < Defaults.GetLength(0); i++) sb.AppendLine(Defaults[i, 0] + "=" + this[Defaults[i, 0]]);
            File.WriteAllText(path, sb.ToString());
        }

        static string F(double d) { return d.ToString("0.######", CultureInfo.InvariantCulture); }
        static string B(bool b) { return b ? "True" : "False"; }

        // The game's own settings that the menu controls (section /Script/MusicMachine.MusicMachineSettings).
        public Dictionary<string, string> GameValues()
        {
            int[] w; if (!Windows.TryGetValue(this["Difficulty"], out w)) w = Windows["Normal"];
            return new Dictionary<string, string> {
                { "SongFile", "MusicFiles/" + this["Song"] },
                { "bPlayMusic", B(Bool("PlayMusic")) },
                { "bMuteConnectedParts", B(!Bool("SongPlaysEveryPart")) },
                { "bPlayHitSounds", B(Bool("HitSounds")) },
                { "HitSoundVolume", F(Num("HitSoundVolume")) },
                { "PerfectWindowMs", F(w[0]) },
                { "GoodWindowMs", F(w[1]) },
                { "bStrictLanes", B(Bool("StrictLanes")) },
                { "LookaheadSeconds", F(Num("NoteSpeed")) },
                { "LeadInSeconds", F(Num("LeadInSeconds")) },
                { "LatencyOffsetMs", F(Num("LatencyOffsetMs")) },
                { "MusicOffsetMs", F(Num("MusicOffsetMs")) },
                { "OscPort", this["Port"] },
                { "WifiName", this["WifiName"] },
                { "WifiPassword", this["WifiPassword"] },
            };
        }

        // Setup\InstrumentLanes.ini (the instruments and their lanes) with the menu's values put in.
        public string BuildGameIni()
        {
            const string section = "[/Script/MusicMachine.MusicMachineSettings]";
            var lines = File.Exists(Paths.Lanes) ? File.ReadAllLines(Paths.Lanes).ToList() : new List<string> { section };
            var game = GameValues();
            var output = new List<string>();
            bool added = false;
            foreach (var line in lines)
            {
                int i = line.IndexOf('=');
                if (i > 0 && game.ContainsKey(line.Substring(0, i).Trim())) continue;   // the menu's value wins
                output.Add(line);
                if (!added && line.Trim().Equals(section, StringComparison.OrdinalIgnoreCase))
                {
                    foreach (var kv in game) output.Add(kv.Key + "=" + kv.Value);
                    added = true;
                }
            }
            if (!added) { output.Insert(0, section); output.InsertRange(1, game.Select(kv => kv.Key + "=" + kv.Value)); }
            return string.Join("\r\n", output) + "\r\n";
        }

        [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
        struct DevMode
        {
            [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string Device;
            public short SpecVersion, DriverVersion, Size, DriverExtra; public int Fields, X, Y, Orientation, FixedOutput;
            public short Color, Duplex, YResolution, TTOption, Collate;
            [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string Form;
            public short LogPixels; public int BitsPerPel, Width, Height, Flags, Frequency, a, b, c, d, e, f, g, h;
        }
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern bool EnumDisplaySettings(string device, int mode, ref DevMode m);
        public static int ScreenHz()
        {
            var m = new DevMode(); m.Size = (short)Marshal.SizeOf(typeof(DevMode));
            try { if (EnumDisplaySettings(null, -1, ref m) && m.Frequency >= 30) return m.Frequency; } catch { }
            return 60;
        }
        public int Fps() { return this["MaxFps"] == "Screen" ? ScreenHz() : (int)Num("MaxFps"); }

        // Direct3D 12 hangs the graphics driver on some laptops (Qualcomm Adreno), so "Safe" runs Direct3D 11.
        // The game draws everything in 2D, so the 3D scene behind it is never seen: it is switched off (ShowFlag.Rendering 0).
        // The frame cap goes in ExecCmds because the game's saved settings reset it otherwise.
        const string NoHeavyLighting = "r.DynamicGlobalIlluminationMethod=0,r.ReflectionMethod=0,r.Lumen.DiffuseIndirect.Allow=0," +
                                    "r.Lumen.Reflections.Allow=0,r.RayTracing.Enable=0,r.AntiAliasingMethod=1,r.MotionBlurQuality=0";
        public string GameArguments(int width, int height)
        {
            var a = new List<string>();
            if (this["Graphics"] != "Full") a.Add("-d3d11");
            a.Add("-dpcvars=" + NoHeavyLighting);
            a.Add("-windowed -nosplash -ResX=" + width + " -ResY=" + height);
            a.Add("\"-ini:Engine:[/Script/Engine.UserInterfaceSettings]:bAllowHighDPIInGameMode=True\"");   // sharp on high-resolution screens
            a.Add("\"-ini:Engine:[Audio]:UnfocusedVolumeMultiplier=1.0\"");   // the menu window has the keyboard, so the game counts as "in the background"
            a.Add("\"-ini:Input:[/Script/Engine.InputSettings]:DefaultViewportMouseCaptureMode=NoCapture\"");
            a.Add("\"-ini:Input:[/Script/Engine.InputSettings]:DefaultViewportMouseLockMode=DoNotLock\"");
            a.Add("\"-ini:Input:[/Script/Engine.InputSettings]:bCaptureMouseOnLaunch=False\"");
            a.Add("-ExecCmds=\"t.MaxFPS " + Fps() + ",r.VSync " + (this["MaxFps"] == "Screen" ? 1 : 0) + ",ShowFlag.Rendering 0\"");
            if (Test.Folder != null) a.Add("-nosound \"-UserDir=" + Test.Folder + "\" \"-abslog=" + Test.Folder + "\\log.txt\"");
            return string.Join(" ", a);
        }
    }
    // ------------------------------------------------------------------ look
    static class Theme
    {
        public static readonly FontFamily Font = new FontFamily("Bahnschrift, Segoe UI");
        public static readonly FontFamily Symbols = new FontFamily("Segoe UI Symbol");
        public static readonly Color Night = Color.FromRgb(7, 10, 28), Dusk = Color.FromRgb(26, 10, 48);
        // the instruments' colours from the game: drums, bass, glock, theremin, piano, viola, violin, shaker, guitar
        public static readonly Color[] Lanes = {
            Color.FromRgb(255, 92, 122), Color.FromRgb(255, 158, 64), Color.FromRgb(255, 227, 92), Color.FromRgb(92, 224, 138),
            Color.FromRgb(92, 199, 255), Color.FromRgb(140, 115, 255), Color.FromRgb(217, 115, 255), Color.FromRgb(255, 140, 204),
            Color.FromRgb(153, 242, 242) };
        public static readonly Color Accent = Color.FromRgb(255, 92, 170);

        public static Color A(Color c, byte alpha) { return Color.FromArgb(alpha, c.R, c.G, c.B); }
        public static SolidColorBrush Solid(Color c, byte alpha = 255) { return new SolidColorBrush(A(c, alpha)); }
        public static SolidColorBrush White(byte alpha) { return new SolidColorBrush(Color.FromArgb(alpha, 255, 255, 255)); }

        public static LinearGradientBrush Rainbow(double angleDeg = 0)
        {
            var stops = new GradientStopCollection();
            int[] order = { 0, 1, 2, 3, 4, 5, 6 };
            for (int i = 0; i < order.Length; i++) stops.Add(new GradientStop(Lanes[order[i]], i / (double)(order.Length - 1)));
            var b = new LinearGradientBrush(stops, angleDeg);
            return b;
        }

        public static TextBlock Text(string text, double size, Brush brush = null, FontWeight? weight = null)
        {
            return new TextBlock
            {
                Text = text, FontSize = size, FontFamily = Font, Foreground = brush ?? Brushes.White,
                FontWeight = weight ?? FontWeights.Normal, TextWrapping = TextWrapping.Wrap,
            };
        }
    }

    // The animated "rainbow road" behind everything: a highway of instrument lanes with gems rolling toward you.
    class RoadBackground : FrameworkElement
    {
        readonly Stopwatch clock = Stopwatch.StartNew();
        readonly double[,] stars;
        public RoadBackground()
        {
            IsHitTestVisible = false;
            var r = new Random(7);
            stars = new double[140, 4];
            for (int i = 0; i < 140; i++) { stars[i, 0] = r.NextDouble(); stars[i, 1] = r.NextDouble(); stars[i, 2] = 0.6 + r.NextDouble() * 1.4; stars[i, 3] = r.NextDouble() * 6.3; }
            CompositionTarget.Rendering += (s, e) => { if (IsVisible && !Paused) InvalidateVisual(); };
        }
        public static bool Paused;   // true while the menu is minimized (the game is running)

        protected override void OnRender(DrawingContext dc)
        {
            double W = ActualWidth, H = ActualHeight;
            if (W < 10 || H < 10) return;
            double t = clock.Elapsed.TotalSeconds;
            dc.DrawRectangle(new LinearGradientBrush(Theme.Night, Theme.Dusk, 90), null, new Rect(0, 0, W, H));

            double hy = H * 0.40, vx = W * 0.64;   // horizon height and vanishing point (right of the menu)
            for (int i = 0; i < stars.GetLength(0); i++)
            {
                double a = 0.25 + 0.3 * Math.Sin(t * 1.2 + stars[i, 3]);
                double y = stars[i, 1] * hy * 0.98;
                dc.DrawEllipse(Theme.White((byte)(Math.Max(0, a) * 255)), null, new Point(stars[i, 0] * W, y), stars[i, 2], stars[i, 2]);
            }
            dc.DrawEllipse(new RadialGradientBrush(Color.FromArgb(110, 255, 110, 210), Color.FromArgb(0, 255, 110, 210)), null, new Point(vx, hy), W * 0.38, H * 0.11);

            const int n = 9;
            double bw = W * 1.15, bx0 = vx - bw / 2;
            var road = new StreamGeometry();
            using (var g = road.Open())
            {
                g.BeginFigure(new Point(vx, hy), true, true);
                g.LineTo(new Point(bx0 + bw, H), true, false);
                g.LineTo(new Point(bx0, H), true, false);
            }
            dc.DrawGeometry(new LinearGradientBrush(Color.FromArgb(20, 40, 20, 90), Color.FromArgb(230, 14, 10, 40), 90), null, road);

            // beat lines rolling toward the viewer
            for (int k = 0; k < 8; k++)
            {
                double ph = t * 0.45 + k / 8.0, p = ph - Math.Floor(ph), s = p * p;
                double y = hy + (H - hy) * s, half = bw / 2 * s;
                dc.DrawLine(new Pen(Theme.White((byte)(70 * s)), 1 + 2 * s), new Point(vx - half, y), new Point(vx + half, y));
            }
            for (int i = 0; i <= n; i++)
            {
                var c = Theme.Lanes[Math.Min(i, n - 1)];
                var pen = new Pen(new LinearGradientBrush(Theme.A(c, 0), Theme.A(c, 190), 90), 1.6);
                dc.DrawLine(pen, new Point(vx, hy), new Point(bx0 + bw * i / n, H));
            }
            // gems
            for (int i = 0; i < n; i++)
            {
                var c = Theme.Lanes[i];
                double laneX = bx0 + bw * (i + 0.5) / n;
                for (int k = 0; k < 4; k++)
                {
                    double ph = t * 0.22 + k * 0.25 + i * 0.137;
                    long cycle = (long)Math.Floor(ph);
                    if ((cycle * 7 + i * 3 + k * 5) % 3 == 0) continue;   // leave holes so it looks like a song
                    double p = ph - cycle, s = p * p;
                    double y = hy + (H - hy) * s, x = vx + (laneX - vx) * s;
                    double r = 2 + bw / n * 0.2 * s;
                    byte alpha = (byte)(255 * Math.Min(1, s * 4));
                    dc.DrawEllipse(new RadialGradientBrush(Theme.A(c, (byte)(alpha * 0.55)), Theme.A(c, 0)), null, new Point(x, y), r * 2.6, r * 1.5);
                    dc.DrawEllipse(Theme.Solid(c, alpha), new Pen(Theme.White((byte)(alpha * 0.8)), 1 + s), new Point(x, y), r, r * 0.55);
                }
            }
            // darken the left side so the menu text stays easy to read
            var shade = new LinearGradientBrush(new GradientStopCollection {
                new GradientStop(Color.FromArgb(240, 7, 10, 28), 0), new GradientStop(Color.FromArgb(200, 7, 10, 28), 0.42),
                new GradientStop(Color.FromArgb(30, 7, 10, 28), 0.85) }, new Point(0, 0), new Point(1, 0));
            dc.DrawRectangle(shade, null, new Rect(0, 0, W, H));
            if (Dim > 0) dc.DrawRectangle(new SolidColorBrush(Color.FromArgb((byte)(Dim * 255), 7, 10, 28)), null, new Rect(0, 0, W, H));
        }
        public static double Dim;   // 0 on the main menu; darker behind the other pages
    }

    // A big menu entry: an accent bar, a title and a line under it. Highlights when selected (mouse or arrow keys).
    class MenuEntry : Border
    {
        readonly TextBlock title, sub;
        readonly Border bar;
        readonly TranslateTransform shift = new TranslateTransform();
        readonly Color accent;
        public Action Activate;

        public MenuEntry(string titleText, string subText, Color accent, double size)
        {
            this.accent = accent;
            CornerRadius = new CornerRadius(12);
            Padding = new Thickness(18, 10, 24, 12);
            Margin = new Thickness(0, 0, 0, 10);
            Cursor = Cursors.Hand;
            HorizontalAlignment = HorizontalAlignment.Left;
            MinWidth = 420;
            RenderTransform = shift;
            title = Theme.Text(titleText, size, Theme.White(200), FontWeights.Bold);
            sub = Theme.Text(subText, Math.Max(14, size * 0.36), Theme.White(130));
            bar = new Border { Width = 6, CornerRadius = new CornerRadius(3), Background = Theme.Solid(accent), Margin = new Thickness(0, 4, 16, 4), Opacity = 0 };
            var stack = new StackPanel(); stack.Children.Add(title); if (!string.IsNullOrEmpty(subText)) stack.Children.Add(sub);
            var dock = new DockPanel(); DockPanel.SetDock(bar, Dock.Left); dock.Children.Add(bar); dock.Children.Add(stack);
            Child = dock;
            Background = Brushes.Transparent;
            MouseLeftButtonUp += (s, e) => { if (Activate != null) Activate(); };
        }

        public void SetSelected(bool on)
        {
            Background = on
                ? (Brush)new LinearGradientBrush(Theme.A(accent, 70), Theme.A(accent, 0), 0)
                : Brushes.Transparent;
            bar.Opacity = on ? 1 : 0;
            title.Foreground = on ? Brushes.White : Theme.White(200);
            Effect = on ? new DropShadowEffect { Color = accent, BlurRadius = 24, ShadowDepth = 0, Opacity = 0.35 } : null;
            shift.BeginAnimation(TranslateTransform.XProperty, new DoubleAnimation(on ? 14 : 0, TimeSpan.FromMilliseconds(140)));
        }
    }

    // A rounded button for the bottom bars.
    class PillButton : Border
    {
        public PillButton(string text, Color color, bool filled, Action click)
        {
            CornerRadius = new CornerRadius(22);
            Padding = new Thickness(26, 10, 26, 10);
            Margin = new Thickness(10, 0, 0, 0);
            Cursor = Cursors.Hand;
            BorderThickness = new Thickness(2);
            BorderBrush = Theme.Solid(color, filled ? (byte)255 : (byte)150);
            Background = filled ? Theme.Solid(color, 235) : Theme.Solid(Color.FromRgb(20, 17, 46), 245);
            Child = Theme.Text(text, 17, filled ? new SolidColorBrush(Theme.Night) : Brushes.White, FontWeights.Bold);
            MouseEnter += (s, e) => Opacity = 0.85;
            MouseLeave += (s, e) => Opacity = 1;
            MouseLeftButtonUp += (s, e) => click();
        }
    }

    // A small button for the bar above the game: a label and its key.
    class BarButton : Border
    {
        public BarButton(string text, string key, Color color, Action click)
        {
            CornerRadius = new CornerRadius(17); Padding = new Thickness(16, 6, 10, 6); Margin = new Thickness(4, 0, 4, 0); Cursor = Cursors.Hand;
            BorderThickness = new Thickness(1.5); BorderBrush = Theme.Solid(color, 120); Background = Theme.Solid(color, 26);
            var row = new StackPanel { Orientation = Orientation.Horizontal };
            var label = Theme.Text(text, 14, Brushes.White, FontWeights.Bold); label.VerticalAlignment = VerticalAlignment.Center;
            row.Children.Add(label);
            row.Children.Add(new Border
            {
                CornerRadius = new CornerRadius(6), Background = Theme.White(28), Padding = new Thickness(7, 1, 7, 1), Margin = new Thickness(10, 0, 0, 0),
                Child = Theme.Text(key, 12, Theme.White(190)),
            });
            Child = row;
            MouseEnter += (s, e) => Background = Theme.Solid(color, 80);
            MouseLeave += (s, e) => Background = Theme.Solid(color, 26);
            MouseLeftButtonUp += (s, e) => click();
        }
    }

    // ◀ value ▶ : steps through a list of choices (like a game's options screen).
    class Stepper : Grid
    {
        readonly List<KeyValuePair<string, string>> options;
        readonly TextBlock label;
        readonly bool wrap;
        int index;
        public Action<string> Changed;

        public Stepper(List<KeyValuePair<string, string>> options, string current, bool wrap)
        {
            this.options = options; this.wrap = wrap;
            index = Math.Max(0, options.FindIndex(o => o.Key == current));
            if (options.FindIndex(o => o.Key == current) < 0 && current != null)
            {
                double cur, best = double.MaxValue;
                if (double.TryParse(current, NumberStyles.Float, CultureInfo.InvariantCulture, out cur))
                    for (int i = 0; i < options.Count; i++)
                    {
                        double o; if (!double.TryParse(options[i].Key, NumberStyles.Float, CultureInfo.InvariantCulture, out o)) continue;
                        if (Math.Abs(o - cur) < best) { best = Math.Abs(o - cur); index = i; }
                    }
            }
            ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            var left = Arrow("◀", -1); var right = Arrow("▶", +1);
            label = Theme.Text("", 18, Brushes.White, FontWeights.SemiBold);
            label.TextAlignment = TextAlignment.Center; label.VerticalAlignment = VerticalAlignment.Center; label.Margin = new Thickness(10, 0, 10, 0);
            var mid = new Border { Child = label, Background = Brushes.Transparent, Cursor = Cursors.Hand };
            mid.MouseLeftButtonUp += (s, e) => Step(+1);
            SetColumn(left, 0); SetColumn(mid, 1); SetColumn(right, 2);
            Children.Add(left); Children.Add(mid); Children.Add(right);
            Show();
        }

        Border Arrow(string glyph, int dir)
        {
            var t = new TextBlock { Text = glyph, FontFamily = Theme.Symbols, FontSize = 16, Foreground = Brushes.White, HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center };
            var b = new Border { Width = 40, Height = 40, CornerRadius = new CornerRadius(20), Background = Theme.White(22), Child = t, Cursor = Cursors.Hand };
            b.MouseEnter += (s, e) => b.Background = Theme.Solid(Theme.Accent, 150);
            b.MouseLeave += (s, e) => b.Background = Theme.White(22);
            b.MouseLeftButtonUp += (s, e) => Step(dir);
            return b;
        }

        void Step(int dir)
        {
            int n = options.Count, next = index + dir;
            if (wrap) next = (next + n) % n; else next = Math.Max(0, Math.Min(n - 1, next));
            if (next == index) return;
            index = next; Show();
            if (Changed != null) Changed(options[index].Key);
        }
        void Show() { label.Text = options[index].Value; }
    }

    // An on/off switch.
    class Toggle : StackPanel
    {
        bool on;
        readonly Border track; readonly Ellipse knob; readonly TextBlock word;
        public Action<bool> Changed;
        public Toggle(bool value)
        {
            Orientation = Orientation.Horizontal; Cursor = Cursors.Hand; Background = Brushes.Transparent;
            on = value;
            knob = new Ellipse { Width = 24, Height = 24, Fill = Brushes.White, Margin = new Thickness(4, 0, 4, 0) };
            track = new Border { Width = 64, Height = 32, CornerRadius = new CornerRadius(16), Child = knob };
            word = Theme.Text("", 17, Brushes.White, FontWeights.SemiBold);
            word.VerticalAlignment = VerticalAlignment.Center; word.Margin = new Thickness(12, 0, 0, 0); word.Width = 50;
            Children.Add(track); Children.Add(word);
            MouseLeftButtonUp += (s, e) => { on = !on; Show(); if (Changed != null) Changed(on); };
            HorizontalAlignment = HorizontalAlignment.Center;
            Show();
        }
        void Show()
        {
            track.Background = on ? Theme.Solid(Color.FromRgb(92, 224, 138)) : Theme.White(40);
            knob.HorizontalAlignment = on ? HorizontalAlignment.Right : HorizontalAlignment.Left;
            word.Text = on ? "ON" : "OFF";
        }
    }

    // ------------------------------------------------------------------ the game, inside this window
    // Starts the game with its window hidden, makes that window a child of ours and keeps it the same size as the page.
    class GameHost : HwndHost
    {
        [StructLayout(LayoutKind.Sequential)] struct Rectangle { public int Left, Top, Right, Bottom; }
        [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
        struct StartupInfo { public int cb; public string a, desktop, title; public int x, y, w, h, cx, cy, fill, flags; public short show, b; public IntPtr c, i, o, e; }
        [StructLayout(LayoutKind.Sequential)] struct ProcessInfo { public IntPtr process, thread; public int pid, tid; }
        delegate bool WindowProc(IntPtr window, IntPtr data);
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
        static extern bool CreateProcess(string app, StringBuilder command, IntPtr pa, IntPtr ta, bool inherit, uint flags, IntPtr env, string dir, ref StartupInfo si, out ProcessInfo pi);
        [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr h);
        [DllImport("kernel32.dll")] static extern uint ResumeThread(IntPtr h);
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode)] static extern IntPtr CreateJobObject(IntPtr a, string name);
        [DllImport("kernel32.dll")] static extern bool AssignProcessToJobObject(IntPtr job, IntPtr process);
        [DllImport("kernel32.dll")] static extern bool SetInformationJobObject(IntPtr job, int cls, IntPtr info, int size);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr CreateWindowEx(int ex, string cls, string name, int style, int x, int y, int w, int h, IntPtr parent, IntPtr menu, IntPtr inst, IntPtr p);
        [DllImport("user32.dll")] static extern bool DestroyWindow(IntPtr w);
        [DllImport("user32.dll")] static extern bool EnumWindows(WindowProc p, IntPtr data);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassName(IntPtr w, StringBuilder s, int n);
        [DllImport("user32.dll")] static extern int GetWindowThreadProcessId(IntPtr w, out int pid);
        [DllImport("user32.dll", SetLastError = true)] static extern IntPtr SetParent(IntPtr w, IntPtr parent);
        [DllImport("user32.dll")] static extern int SetWindowLong(IntPtr w, int index, int value);
        [DllImport("user32.dll")] static extern int GetWindowLong(IntPtr w, int index);
        [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr w, IntPtr after, int x, int y, int cx, int cy, uint flags);
        [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr w, out Rectangle r);
        [DllImport("user32.dll")] static extern bool PostMessage(IntPtr w, int msg, IntPtr wp, IntPtr lp);
        [DllImport("user32.dll")] static extern uint MapVirtualKey(uint code, uint type);
        [DllImport("user32.dll")] static extern bool LockSetForegroundWindow(uint code);
        // While the game loads it tries to bring its own window to the front, which would take the keyboard away from us.
        public static void KeepFront(bool on) { LockSetForegroundWindow(on ? 1u : 2u); }

        static readonly IntPtr job = MakeJob();      // if the menu ever crashes, Windows closes the game too
        IntPtr holder, game;
        public Process Process;
        public bool Ready { get { return game != IntPtr.Zero; } }

        static IntPtr MakeJob()
        {
            var j = CreateJobObject(IntPtr.Zero, null);
            int size = IntPtr.Size == 8 ? 144 : 112;
            var info = Marshal.AllocHGlobal(size);
            for (int i = 0; i < size; i++) Marshal.WriteByte(info, i, 0);
            Marshal.WriteInt32(info, 16, 0x2000);    // KILL_ON_JOB_CLOSE
            SetInformationJobObject(j, 9, info, size);
            Marshal.FreeHGlobal(info);
            return j;
        }

        protected override HandleRef BuildWindowCore(HandleRef parent)
        {
            holder = CreateWindowEx(0, "static", "", 0x40000000 | 0x10000000 | 0x02000000 | 0x04000000, 0, 0, 10, 10, parent.Handle, IntPtr.Zero, IntPtr.Zero, IntPtr.Zero);
            return new HandleRef(this, holder);
        }
        protected override void DestroyWindowCore(HandleRef hwnd) { DestroyWindow(hwnd.Handle); }

        public void Start(string exe, string arguments)
        {
            var si = new StartupInfo(); si.cb = Marshal.SizeOf(typeof(StartupInfo)); si.flags = 1; si.show = 0;   // start hidden
            ProcessInfo pi;
            if (!CreateProcess(exe, new StringBuilder("\"" + exe + "\" " + arguments), IntPtr.Zero, IntPtr.Zero, false, 4, IntPtr.Zero, System.IO.Path.GetDirectoryName(exe), ref si, out pi))
                throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
            AssignProcessToJobObject(job, pi.process);
            Process = Process.GetProcessById(pi.pid);
            var keep = Process.Handle;
            ResumeThread(pi.thread);
            CloseHandle(pi.thread); CloseHandle(pi.process);
        }

        // Takes over the game's window as soon as it exists. Returns true once it is inside.
        public bool TryAdopt()
        {
            if (Ready || Process == null || Process.HasExited) return Ready;
            IntPtr found = IntPtr.Zero; int pid = Process.Id;
            EnumWindows((w, d) =>
            {
                int p; GetWindowThreadProcessId(w, out p);
                if (p != pid) return true;
                var c = new StringBuilder(64); GetClassName(w, c, 64);
                if (c.ToString() != "UnrealWindow") return true;
                found = w; return false;
            }, IntPtr.Zero);
            if (found == IntPtr.Zero) return false;
            // child, visible, and disabled: mouse clicks and the keyboard stay with the menu window
            SetWindowLong(found, -16, 0x40000000 | 0x08000000 | 0x04000000 | 0x02000000);
            SetWindowLong(found, -20, GetWindowLong(found, -20) & ~(0x00040000 | 0x00000100 | 0x00000200 | 0x00000001));
            if (SetParent(found, holder) == IntPtr.Zero && Marshal.GetLastWin32Error() != 0) return false;
            game = found;
            Fit();
            return true;
        }

        public void Fit()
        {
            Rectangle r;
            if (!Ready || !GetClientRect(holder, out r) || r.Right < 1 || r.Bottom < 1) return;
            SetWindowPos(game, IntPtr.Zero, 0, 0, r.Right, r.Bottom, 0x0020 | 0x0010 | 0x0040 | 0x4000);   // frame changed, no activate, show, async
        }
        protected override void OnWindowPositionChanged(Rect box) { base.OnWindowPositionChanged(box); Fit(); }

        public void Key(int vk, bool down)
        {
            if (!Ready) return;
            uint scan = MapVirtualKey((uint)vk, 0);
            PostMessage(game, down ? 0x100 : 0x101, (IntPtr)vk, (IntPtr)(int)((scan << 16) | 1u | (down ? 0u : 0xC0000000u)));
        }
        public void Tap(int vk) { Key(vk, true); var t = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(60) }; t.Tick += (s, e) => { t.Stop(); Key(vk, false); }; t.Start(); }

        // Asks the game to close; ends it if it hasn't after a few seconds.
        public async Task Stop()
        {
            var p = Process;
            if (p == null) return;
            try
            {
                if (!p.HasExited && Ready) PostMessage(game, 0x10, IntPtr.Zero, IntPtr.Zero);
                for (int i = 0; i < 40 && !p.HasExited && Ready; i++) await Task.Delay(100);
                if (!p.HasExited) p.Kill();
            }
            catch { }
        }
        public void Kill() { try { if (Process != null && !Process.HasExited) Process.Kill(); } catch { } }
    }

    // ------------------------------------------------------------------ the window
    class MenuWindow : Window
    {
        Settings settings = new Settings();
        Settings editing;          // the copy the settings screen changes until SAVE
        readonly Grid page = new Grid();
        readonly TextBlock footerLeft;
        readonly StackPanel header;
        readonly TextBlock title, subtitle;
        readonly Border toast;
        Action<KeyEventArgs> keys;
        readonly Grid root;
        Grid gamePage;             // the game and its button bar, over everything else
        Border gameBar;
        TextBlock gameNote;
        GameHost host;
        bool leaving, fullScreen;
        DateTime escPressed;
        string settingsTab = "DISPLAY";

        public MenuWindow()
        {
            settings.Load(Paths.SettingsFile);
            if (Test.Folder != null) { settings["Port"] = "8123"; settings["PlayMusic"] = "False"; }
            Title = "Music Machine";
            var work = SystemParameters.WorkArea;
            Width = Math.Min(1280, work.Width * 0.95); Height = Math.Min(800, work.Height * 0.95);
            MinWidth = Math.Min(1050, work.Width); MinHeight = Math.Min(640, work.Height);
            WindowStartupLocation = WindowStartupLocation.CenterScreen;
            Background = new SolidColorBrush(Theme.Night);
            try
            {
                var icon = System.Drawing.Icon.ExtractAssociatedIcon(System.Reflection.Assembly.GetExecutingAssembly().Location);
                Icon = Imaging.CreateBitmapSourceFromHIcon(icon.Handle, Int32Rect.Empty, BitmapSizeOptions.FromEmptyOptions());
            }
            catch { }

            root = new Grid { Focusable = true, FocusVisualStyle = null };
            root.Children.Add(new RoadBackground());

            var layout = new Grid { Margin = new Thickness(64, 40, 64, 28) };
            layout.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
            layout.RowDefinitions.Add(new RowDefinition { Height = new GridLength(1, GridUnitType.Star) });
            layout.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });

            header = new StackPanel { Margin = new Thickness(0, 0, 0, 26) };
            title = Theme.Text("MUSIC MACHINE", 78, Theme.Rainbow(), FontWeights.Bold);
            title.Effect = new DropShadowEffect { Color = Theme.Accent, BlurRadius = 36, ShadowDepth = 0, Opacity = 0.55 };
            title.TextWrapping = TextWrapping.NoWrap;
            header.Children.Add(title);
            subtitle = Theme.Text("R A I N B O W   R O A D", 20, Theme.White(170), FontWeights.SemiBold);
            header.Children.Add(subtitle);
            Grid.SetRow(header, 0); layout.Children.Add(header);

            Grid.SetRow(page, 1); layout.Children.Add(page);

            var footer = new DockPanel();
            var version = Theme.Text("menu v" + Program.Version, 14, Theme.White(90));
            DockPanel.SetDock(version, Dock.Right);
            footer.Children.Add(version);
            footerLeft = Theme.Text("", 15, Theme.White(150));
            footer.Children.Add(footerLeft);
            Grid.SetRow(footer, 2); layout.Children.Add(footer);
            root.Children.Add(layout);

            toast = new Border
            {
                CornerRadius = new CornerRadius(18), Padding = new Thickness(22, 10, 22, 10), Background = Theme.Solid(Color.FromRgb(30, 22, 60), 240),
                BorderBrush = Theme.Solid(Theme.Accent, 180), BorderThickness = new Thickness(1.5), HorizontalAlignment = HorizontalAlignment.Center,
                VerticalAlignment = VerticalAlignment.Bottom, Margin = new Thickness(0, 0, 0, 70), Opacity = 0, IsHitTestVisible = false,
                Child = Theme.Text("", 17, Brushes.White, FontWeights.SemiBold),
            };
            root.Children.Add(toast);

            Content = root;
            PreviewKeyDown += (s, e) =>
            {
                var key = e.Key == Key.System ? e.SystemKey : e.Key;
                if (key == Key.F11 || (key == Key.Enter && Keyboard.Modifiers == ModifierKeys.Alt)) { if (!e.IsRepeat) SetFullScreen(!fullScreen); e.Handled = true; return; }
                if (gamePage != null) { GameKey(e, true); return; }
                if (keys != null) keys(e);
            };
            PreviewKeyUp += (s, e) => { if (gamePage != null) GameKey(e, false); };
            Closing += (s, e) => { if (host != null) host.Kill(); };
            Loaded += (s, e) => { if (settings["WindowMode"] == "Fullscreen") SetFullScreen(true); };
            SourceInitialized += (s, e) => DarkTitleBar();
            StateChanged += (s, e) => RoadBackground.Paused = WindowState == WindowState.Minimized || gamePage != null;
            UpdateFooter();
            ShowMain();
        }

        public void OpenPage(string name, string tab)
        {
            if (name == "settings") { if (tab != null) settingsTab = tab; ShowSettings(); }
            else if (name == "howto") ShowHowTo();
            else ShowMain();
        }

        [DllImport("dwmapi.dll")] static extern int DwmSetWindowAttribute(IntPtr hwnd, int attr, ref int value, int size);
        void DarkTitleBar()
        {
            try { int on = 1; DwmSetWindowAttribute(new WindowInteropHelper(this).Handle, 20, ref on, 4); } catch { }
        }

        void UpdateFooter()
        {
            footerLeft.Text = "Boards join the Wi-Fi  " + settings["WifiName"] + "   •   password  " + settings["WifiPassword"] +
                              "   •   port " + settings["Port"];
        }

        void Toast(string text)
        {
            ((TextBlock)toast.Child).Text = text;
            var a = new DoubleAnimationUsingKeyFrames();
            a.KeyFrames.Add(new LinearDoubleKeyFrame(1, KeyTime.FromTimeSpan(TimeSpan.FromMilliseconds(180))));
            a.KeyFrames.Add(new LinearDoubleKeyFrame(1, KeyTime.FromTimeSpan(TimeSpan.FromMilliseconds(2400))));
            a.KeyFrames.Add(new LinearDoubleKeyFrame(0, KeyTime.FromTimeSpan(TimeSpan.FromMilliseconds(2900))));
            toast.BeginAnimation(OpacityProperty, a);
        }

        void SetPage(UIElement content, Action<KeyEventArgs> keyHandler, bool dim = true)
        {
            page.Children.Clear();
            page.Children.Add(content);
            RoadBackground.Dim = dim ? 0.55 : 0;
            // the big title on the main menu; a smaller one on the other pages so they have room
            title.FontSize = dim ? 44 : 78;
            subtitle.Visibility = dim ? Visibility.Collapsed : Visibility.Visible;
            header.Margin = new Thickness(0, 0, 0, dim ? 16 : 26);
            keys = keyHandler;
            content.Opacity = 0;
            content.BeginAnimation(OpacityProperty, new DoubleAnimation(1, TimeSpan.FromMilliseconds(220)));
        }

        // ------------------------------------------------------------ main menu
        void ShowMain()
        {
            var entries = new List<MenuEntry> {
                new MenuEntry("PLAY", "Get the Wi-Fi ready and hit the road", Theme.Lanes[3], 46) { Activate = Play },
                new MenuEntry("SETTINGS", "Screen, graphics, difficulty, sound, Wi-Fi", Theme.Lanes[4], 34) { Activate = ShowSettings },
                new MenuEntry("HOW TO PLAY", "Keys, boards and instruments", Theme.Lanes[2], 34) { Activate = ShowHowTo },
                new MenuEntry("QUIT", "", Theme.Lanes[0], 34) { Activate = Close },
            };
            int selected = 0;
            Action<int> select = i => { selected = i; for (int k = 0; k < entries.Count; k++) entries[k].SetSelected(k == i); };
            var stack = new StackPanel { VerticalAlignment = VerticalAlignment.Center };
            for (int i = 0; i < entries.Count; i++)
            {
                int k = i;
                entries[i].MouseEnter += (s, e) => select(k);
                stack.Children.Add(entries[i]);
            }
            var hint = Theme.Text("↑ ↓  choose     Enter  select", 14, Theme.White(90));
            hint.Margin = new Thickness(20, 18, 0, 0);
            stack.Children.Add(hint);
            select(0);
            SetPage(stack, e =>
            {
                if (e.Key == Key.Down) { select((selected + 1) % entries.Count); e.Handled = true; }
                else if (e.Key == Key.Up) { select((selected + entries.Count - 1) % entries.Count); e.Handled = true; }
                else if (e.Key == Key.Enter || e.Key == Key.Space) { entries[selected].Activate(); e.Handled = true; }
            }, false);
        }

        // ------------------------------------------------------------ play
        async void Play()
        {
            if (!File.Exists(Paths.GameExe))
            {
                MessageBox.Show("The game isn't next to the menu:\n" + Paths.GameExe + "\n\nKeep the whole Music Machine folder together.", "Music Machine");
                return;
            }
            if (Test.Folder == null && Process.GetProcessesByName("MusicMachine").Any())
            {
                Toast("The game is already open");
                return;
            }

            var panel = new StackPanel { VerticalAlignment = VerticalAlignment.Top, MaxWidth = 820, HorizontalAlignment = HorizontalAlignment.Left };
            var heading = Theme.Text("GETTING READY", 40, Theme.Solid(Theme.Lanes[3]), FontWeights.Bold);
            panel.Children.Add(heading);
            var log = new StackPanel { Margin = new Thickness(0, 14, 0, 0) };
            panel.Children.Add(log);
            var bar = new ProgressBar { IsIndeterminate = true, Height = 6, Margin = new Thickness(0, 18, 0, 0), Foreground = Theme.Solid(Theme.Lanes[3]), Background = Theme.White(25), BorderThickness = new Thickness(0) };
            panel.Children.Add(bar);
            SetPage(panel, null);

            Action<string> add = line =>
            {
                var t = line.Trim();
                if (t.Length == 0) return;
                Brush color = Theme.White(200);
                if (t.StartsWith("[OK]")) { color = Theme.Solid(Theme.Lanes[3]); t = "✔  " + t.Substring(4).Trim(); }
                else if (t.StartsWith("[!!]")) { color = Theme.Solid(Theme.Lanes[2]); t = "⚠  " + t.Substring(4).Trim(); }
                else if (t.StartsWith("MUSIC MACHINE")) return;
                var tb = Theme.Text(t, 17, color);
                tb.Margin = new Thickness(0, 3, 0, 3);
                log.Children.Add(tb);
            };

            // 1) the game's settings file and the network, done by Setup\Connect.ps1
            string gameIni = System.IO.Path.Combine(System.IO.Path.GetTempPath(), "MusicMachine_Game.ini");
            try { File.WriteAllText(gameIni, settings.BuildGameIni()); }
            catch (Exception ex) { add("[!!] Couldn't write the game settings: " + ex.Message); }
            add("Checking the firewall and Wi-Fi (if Windows asks, click Yes)...");
            string q = "\"";
            string args = "-NoProfile -ExecutionPolicy Bypass -File " + q + Paths.Connect + q + " -SetupOnly -GameIni " + q + gameIni + q +
                          " -WifiName " + q + settings["WifiName"].Replace("\"", "") + q + " -WifiPassword " + q + settings["WifiPassword"].Replace("\"", "") + q +
                          " -Port " + (int)settings.Num("Port") + (settings.Bool("AutoHotspot") ? "" : " -NoHotspot");
            if (Test.Folder != null)
            {
                var ini = System.IO.Path.Combine(Test.Folder, @"Saved\Config\Windows\Game.ini");
                Directory.CreateDirectory(System.IO.Path.GetDirectoryName(ini));
                File.WriteAllText(ini, settings.BuildGameIni());
                add("[OK] Test run: Wi-Fi setup skipped");
            }
            else await Task.Run(() =>
            {
                try
                {
                    var psi = new ProcessStartInfo("powershell.exe", args)
                    {
                        UseShellExecute = false, RedirectStandardOutput = true, RedirectStandardError = true, CreateNoWindow = true,
                        WorkingDirectory = Paths.Setup,
                    };
                    using (var p = Process.Start(psi))
                    {
                        p.ErrorDataReceived += (s, e) => { if (!string.IsNullOrWhiteSpace(e.Data)) Dispatcher.Invoke(() => add("[!!] " + e.Data)); };
                        p.BeginErrorReadLine();
                        string line;
                        while ((line = p.StandardOutput.ReadLine()) != null) { var l = line; Dispatcher.Invoke(() => add(l)); }
                        p.WaitForExit();
                    }
                }
                catch (Exception ex) { Dispatcher.Invoke(() => add("[!!] Couldn't run the setup: " + ex.Message)); }
            });

            // 2) the game, inside this window
            heading.Text = "LOADING";
            add("Opening the road...");
            try
            {
                OpenGamePage();
                Environment.SetEnvironmentVariable("MM_SMOOTH", settings.Bool("SmoothMode") ? "1" : "0");   // read by Setup\Smooth's d3d11.dll
                Environment.SetEnvironmentVariable("MM_GLOW", settings.Bool("Glow") ? "1" : "0");
                var size = PresentationSource.FromVisual(this).CompositionTarget.TransformToDevice;
                GameHost.KeepFront(true);
                host.Start(Paths.GameExe, settings.GameArguments((int)(root.ActualWidth * size.M11), (int)((root.ActualHeight - BarHeight) * size.M22)));
                var started = host; var process = host.Process;
                process.EnableRaisingEvents = true;
                process.Exited += (s, e) => Dispatcher.BeginInvoke(new Action(() => { if (host == started) GameClosed(); }));
                for (int i = 0; i < 1500 && host == started && !leaving && !started.TryAdopt(); i++) await Task.Delay(20);
                if (host != started || leaving) return;
                if (!started.Ready) throw new Exception("the game didn't open its window");
                await Task.Delay(1100);              // let it draw its first pictures before showing it
                if (host != started || leaving) return;
                ShowGamePage();
            }
            catch (Exception ex)
            {
                if (host != null) host.Kill();
                DropGamePage();
                add("[!!] Couldn't open the game: " + ex.Message);
                bar.IsIndeterminate = false;
                var back = new PillButton("BACK", Theme.Lanes[4], false, ShowMain) { HorizontalAlignment = HorizontalAlignment.Left, Margin = new Thickness(0, 20, 0, 0) };
                panel.Children.Add(back);
                keys = e => { if (e.Key == Key.Escape || e.Key == Key.Enter) ShowMain(); };
            }
        }

        const double BarHeight = 58;

        // The page the game plays in: a bar of buttons on top, a rainbow line, and the game under it.
        void OpenGamePage()
        {
            leaving = false;
            gamePage = new Grid { Visibility = Visibility.Visible };
            gamePage.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
            gamePage.RowDefinitions.Add(new RowDefinition { Height = new GridLength(1, GridUnitType.Star) });

            var buttons = new DockPanel { Margin = new Thickness(16, 0, 16, 0), VerticalAlignment = VerticalAlignment.Center, LastChildFill = true };
            var menu = new BarButton("‹  MENU", "Esc", Theme.Lanes[0], AskToLeave);
            DockPanel.SetDock(menu, Dock.Left); buttons.Children.Add(menu);
            var right = new StackPanel { Orientation = Orientation.Horizontal };
            right.Children.Add(new BarButton("START / STOP", "Space", Theme.Lanes[3], () => { Note("", 0); host.Tap(0x20); }));
            right.Children.Add(new BarButton("RESTART", "R", Theme.Lanes[4], () => host.Tap(0x52)));
            right.Children.Add(new BarButton("MUSIC", "M", Theme.Lanes[6], () => host.Tap(0x4D)));
            right.Children.Add(new BarButton("FULL SCREEN", "F11", Theme.Lanes[2], () => SetFullScreen(true)));
            DockPanel.SetDock(right, Dock.Right); buttons.Children.Add(right);
            gameNote = Theme.Text("", 16, Theme.Solid(Theme.Lanes[2]), FontWeights.SemiBold);
            gameNote.VerticalAlignment = VerticalAlignment.Center; gameNote.HorizontalAlignment = HorizontalAlignment.Center; gameNote.TextWrapping = TextWrapping.NoWrap;
            buttons.Children.Add(gameNote);

            var barGrid = new Grid { Height = BarHeight };
            barGrid.Children.Add(new Border { Background = new LinearGradientBrush(Theme.Dusk, Theme.Night, 0) });
            barGrid.Children.Add(buttons);
            barGrid.Children.Add(new Border { Height = 3, VerticalAlignment = VerticalAlignment.Bottom, Background = Theme.Rainbow() });
            gameBar = new Border { Child = barGrid, Visibility = fullScreen ? Visibility.Collapsed : Visibility.Visible };
            Grid.SetRow(gameBar, 0); gamePage.Children.Add(gameBar);

            host = new GameHost();
            Grid.SetRow(host, 1); gamePage.Children.Add(host);
            gamePage.Opacity = 0; gamePage.IsHitTestVisible = false;
            host.Visibility = Visibility.Hidden;     // the loading page stays in view until the game is drawing
            root.Children.Add(gamePage);
            gamePage.UpdateLayout();
            root.Focus();
        }

        void ShowGamePage()
        {
            host.Visibility = Visibility.Visible;
            gamePage.IsHitTestVisible = true;
            gamePage.BeginAnimation(OpacityProperty, new DoubleAnimation(1, TimeSpan.FromMilliseconds(250)));
            RoadBackground.Paused = true;            // nothing of the menu is visible: leave the computer to the game
            host.Fit();
            Activate(); root.Focus();
            GameHost.KeepFront(false);
            Note("Press SPACE to start the song", 6);
        }

        void DropGamePage()
        {
            GameHost.KeepFront(false);
            if (gamePage != null) root.Children.Remove(gamePage);
            if (host != null) host.Dispose();
            gamePage = null; host = null; gameBar = null; gameNote = null;
            RoadBackground.Paused = WindowState == WindowState.Minimized;
        }

        void Note(string text, double seconds)
        {
            if (gameNote == null) return;
            gameNote.Text = text;
            var a = new DoubleAnimationUsingKeyFrames();
            a.KeyFrames.Add(new LinearDoubleKeyFrame(1, KeyTime.FromTimeSpan(TimeSpan.FromMilliseconds(120))));
            a.KeyFrames.Add(new LinearDoubleKeyFrame(1, KeyTime.FromTimeSpan(TimeSpan.FromSeconds(seconds))));
            a.KeyFrames.Add(new LinearDoubleKeyFrame(0, KeyTime.FromTimeSpan(TimeSpan.FromSeconds(seconds + 0.4))));
            gameNote.BeginAnimation(OpacityProperty, a);
        }

        // Keys while the game is showing: Esc and F11 are ours, everything else goes to the game.
        void GameKey(KeyEventArgs e, bool down)
        {
            var key = e.Key == Key.System ? e.SystemKey : e.Key;
            if (key == Key.F4 && Keyboard.Modifiers == ModifierKeys.Alt) return;   // Alt+F4 closes the window
            e.Handled = true;
            if (key == Key.Escape)
            {
                if (!down || e.IsRepeat) return;
                if (fullScreen) SetFullScreen(false); else AskToLeave();
                return;
            }
            if (key == Key.Oem3 || key == Key.F11 || key == Key.LeftAlt || key == Key.RightAlt || (down && e.IsRepeat)) return;   // Oem3 (`) would open Unreal's console
            int vk = KeyInterop.VirtualKeyFromKey(key);
            if (vk == 0x20 && down) Note("", 0);
            if (vk != 0) host.Key(vk, down);
        }

        // Twice, so a stray Esc doesn't end the show.
        void AskToLeave()
        {
            if ((DateTime.Now - escPressed).TotalSeconds < 3) { escPressed = DateTime.MinValue; LeaveGame(); return; }
            escPressed = DateTime.Now;
            Note("Press Esc again to go back to the menu", 2.6);
        }

        async void LeaveGame()
        {
            if (leaving || host == null) return;
            leaving = true;
            var h = host;
            h.Visibility = Visibility.Hidden; gamePage.Visibility = Visibility.Hidden;   // the menu comes back at once; the game closes behind it
            RoadBackground.Paused = false;
            var page = gamePage; gamePage = null;
            ShowMain();
            await h.Stop();
            if (host != h) { root.Children.Remove(page); return; }
            gamePage = page;
            DropGamePage();
        }

        void GameClosed()
        {
            if (leaving) return;                     // LeaveGame tidies up
            bool played = host != null && host.Ready;
            DropGamePage();
            ShowMain();
            Activate();
            Toast(played ? "Thanks for playing!" : "The game closed before it opened. Please try again.");
        }

        // The whole app, menu and game alike.
        void SetFullScreen(bool on)
        {
            if (fullScreen == on) return;
            fullScreen = on;
            if (gameBar != null) gameBar.Visibility = on ? Visibility.Collapsed : Visibility.Visible;
            if (on) { WindowState = WindowState.Normal; WindowStyle = WindowStyle.None; ResizeMode = ResizeMode.NoResize; WindowState = WindowState.Maximized; }
            else { WindowState = WindowState.Normal; WindowStyle = WindowStyle.SingleBorderWindow; ResizeMode = ResizeMode.CanResize; Note("Press Esc again to go back to the menu", 2.6); }
            root.Focus();
        }
        // ------------------------------------------------------------ how to play
        void ShowHowTo()
        {
            var grid = new Grid();
            grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(40) });
            grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            grid.RowDefinitions.Add(new RowDefinition { Height = new GridLength(1, GridUnitType.Star) });
            grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });

            var left = new StackPanel();
            left.Children.Add(Heading("GETTING STARTED", Theme.Lanes[3]));
            string[] steps = {
                "Press PLAY. The laptop lets the boards through the firewall and turns on the " + settings["WifiName"] + " Wi-Fi (password " + settings["WifiPassword"] + ").",
                "Turn the boards on. Each one joins the Wi-Fi by itself; its name goes green and \"CONNECTED!\" pops up.",
                "Press SPACE in the game to start the song. Play the gems when they reach the line.",
                "Press Esc twice to come back to this menu.",
            };
            for (int i = 0; i < steps.Length; i++) left.Children.Add(Bullet((i + 1) + ".", steps[i]));
            left.Children.Add(Heading("KEYS IN THE GAME", Theme.Lanes[4]));
            string[,] keyList = { { "SPACE", "start / stop" }, { "R", "restart" }, { "M", "music on / off" }, { "T", "track list" },
                                  { "1 - 9", "test an instrument" }, { "-  =", "slower / faster notes" }, { "F11", "full screen" }, { "Esc", "back to the menu" } };
            for (int i = 0; i < keyList.GetLength(0); i++) left.Children.Add(Bullet(keyList[i, 0], keyList[i, 1], 110));
            Grid.SetColumn(left, 0); grid.Children.Add(left);

            var right = new StackPanel();
            right.Children.Add(Heading("THE BAND", Theme.Lanes[6]));
            string[,] band = {
                { "Drums", "4 pads: crash, hat, high tom, low tom" }, { "Bass", "3 fret buttons + strum (8 chords)" },
                { "GLOCK", "3 moles: shine a light on a mole" }, { "Theremin", "move your hand over the sensor" },
                { "Piano", "7 chord buttons" }, { "Viola", "3 buttons (low, mid, high) + bow" }, { "Violin", "4 strings" },
                { "Shaker", "shake it, or hold the button" }, { "Guitar", "strum along" } };
            for (int i = 0; i < band.GetLength(0); i++) right.Children.Add(Bullet(band[i, 0], band[i, 1], 110, Theme.Lanes[i]));
            right.Children.Add(Heading("SOMETHING WRONG?", Theme.Lanes[0]));
            right.Children.Add(Bullet("•", "Slow or choppy: SETTINGS > DISPLAY > Smooth mode ON, Glow OFF.", 22));
            right.Children.Add(Bullet("•", "Hits feel early or late: SETTINGS > SOUND & SYNC.", 22));
            right.Children.Add(Bullet("•", "A board won't connect: it must be on the same Wi-Fi name and password as SETTINGS > WI-FI.", 22));
            Grid.SetColumn(right, 2); grid.Children.Add(right);

            var back = new PillButton("BACK", Theme.Lanes[4], true, ShowMain) { HorizontalAlignment = HorizontalAlignment.Left, Margin = new Thickness(0, 8, 0, 0) };
            Grid.SetRow(back, 1); grid.Children.Add(back);
            SetPage(new ScrollViewer { Content = grid, VerticalScrollBarVisibility = ScrollBarVisibility.Auto }, e =>
            {
                if (e.Key == Key.Escape || e.Key == Key.Enter || e.Key == Key.Back) { ShowMain(); e.Handled = true; }
            });
        }

        static TextBlock Heading(string text, Color c)
        {
            var t = Theme.Text(text, 22, Theme.Solid(c), FontWeights.Bold);
            t.Margin = new Thickness(0, 6, 0, 8);
            return t;
        }

        static UIElement Bullet(string head, string text, double headWidth = 36, Color? color = null)
        {
            var g = new Grid { Margin = new Thickness(0, 0, 0, 7) };
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(headWidth) });
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            var h = Theme.Text(head, 16, color.HasValue ? Theme.Solid(color.Value) : Theme.White(230), FontWeights.Bold);
            var b = Theme.Text(text, 16, Theme.White(190));
            Grid.SetColumn(b, 1);
            g.Children.Add(h); g.Children.Add(b);
            return g;
        }

        // ------------------------------------------------------------ settings
        void ShowSettings()
        {
            editing = settings.Copy();
            BuildSettingsPage();
        }

        void BuildSettingsPage()
        {
            var grid = new Grid();
            grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(250) });
            grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            grid.RowDefinitions.Add(new RowDefinition { Height = new GridLength(1, GridUnitType.Star) });
            grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });

            string[] tabs = { "DISPLAY", "GAMEPLAY", "SOUND & SYNC", "WI-FI" };
            var tabStack = new StackPanel();
            tabStack.Children.Add(Heading("SETTINGS", Theme.Lanes[4]));
            foreach (var name in tabs)
            {
                var n = name;
                var entry = new MenuEntry(n, "", Theme.Lanes[Array.IndexOf(tabs, n) * 2 % 9], 22) { MinWidth = 220, Padding = new Thickness(14, 8, 14, 8) };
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
            var scroll = new ScrollViewer { Content = rows, VerticalScrollBarVisibility = ScrollBarVisibility.Auto };
            Grid.SetColumn(scroll, 1); grid.Children.Add(scroll);

            var buttons = new StackPanel { Orientation = Orientation.Horizontal, HorizontalAlignment = HorizontalAlignment.Right, Margin = new Thickness(0, 16, 0, 0) };
            buttons.Children.Add(new PillButton("RESET TO DEFAULTS", Theme.Lanes[0], false, () => { editing.Reset(); BuildSettingsPage(); Toast("Defaults restored - press SAVE to keep them"); }));
            buttons.Children.Add(new PillButton("CANCEL", Theme.Lanes[4], false, ShowMain));
            buttons.Children.Add(new PillButton("SAVE", Theme.Lanes[3], true, SaveSettings));
            Grid.SetRow(buttons, 1); Grid.SetColumnSpan(buttons, 2); grid.Children.Add(buttons);

            SetPage(grid, e =>
            {
                if (e.Key == Key.Escape) { ShowMain(); e.Handled = true; }
            });
        }

        void SaveSettings()
        {
            try
            {
                if (editing["WifiPassword"].Length < 8) { Toast("The Wi-Fi password needs at least 8 characters"); return; }
                int port;
                if (!int.TryParse(editing["Port"], out port) || port < 1024 || port > 65535) { Toast("The port must be a number from 1024 to 65535"); return; }
                editing.Save(Paths.SettingsFile);
                settings = editing.Copy();
                UpdateFooter();
                ShowMain();
                Toast("Settings saved");
            }
            catch (Exception ex) { MessageBox.Show("Couldn't save the settings:\n" + ex.Message, "Music Machine"); }
        }

        // a settings row: name and help on the left, the control on the right
        UIElement Row(string label, string help, UIElement control)
        {
            var g = new Grid();
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(400) });
            var left = new StackPanel { Margin = new Thickness(0, 0, 20, 0), VerticalAlignment = VerticalAlignment.Center };
            left.Children.Add(Theme.Text(label, 20, Brushes.White, FontWeights.SemiBold));
            if (!string.IsNullOrEmpty(help)) { var h = Theme.Text(help, 14, Theme.White(140)); h.Margin = new Thickness(0, 3, 0, 0); left.Children.Add(h); }
            var right = control as FrameworkElement;
            if (right != null) right.VerticalAlignment = VerticalAlignment.Center;
            Grid.SetColumn(control, 1);
            g.Children.Add(left); g.Children.Add(control);
            return new Border
            {
                Child = g, Background = Theme.Solid(Color.FromRgb(18, 16, 44), 238), BorderBrush = Theme.White(22), BorderThickness = new Thickness(1),
                CornerRadius = new CornerRadius(12), Padding = new Thickness(20, 11, 20, 11), Margin = new Thickness(0, 0, 0, 9)
            };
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
            rows.Children.Add(Row("Window", "How Music Machine opens. F11 switches at any time, in the menu and in the game.",
                Choice("WindowMode", Opts("Windowed", "Windowed", "Fullscreen", "Full screen"))));
            rows.Children.Add(Row("Frame rate", "Matching the screen looks smoothest. Lower it if the laptop gets hot.",
                Choice("MaxFps", Opts("Screen", "Match this screen (" + Settings.ScreenHz() + " fps)", "30", "30 fps", "60", "60 fps", "120", "120 fps", "144", "144 fps"))));
            rows.Children.Add(Row("Glow", "Soft light around the notes and a night-blue backdrop, like this menu.", Switch("Glow")));
            rows.Children.Add(Row("Smooth mode", "Reuses graphics memory, so the game runs much faster on some laptops. Turn off only if the picture looks wrong.", Switch("SmoothMode")));
            rows.Children.Add(Row("Graphics", "Use Direct3D 11. Try 12 only if the game won't open (it can crash Snapdragon laptops, and has no glow).",
                Choice("Graphics", Opts("Safe", "Direct3D 11 (recommended)", "Full", "Direct3D 12"))));
        }
        void GameplayRows(Panel rows)
        {
            var songs = Opts("song.mid", "4:00, every instrument plays (default)");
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
            rows.Children.Add(Row("Song", "Any .mid file in MusicMachine\\Content\\MusicFiles shows up here.", Choice("Song", songs)));
            rows.Children.Add(Row("Difficulty", "How close to the line a hit has to be.",
                Choice("Difficulty", Opts("Easy", "Easy", "Normal", "Normal", "Hard", "Hard", "Expert", "Expert"), false)));
            rows.Children.Add(Row("Note speed", "How fast the gems move down the road. Slower = more time to see what's coming.",
                Choice("NoteSpeed", Range(2, 8, 0.5, x => (x <= 2.5 ? "Very fast" : x <= 3.5 ? "Fast" : x <= 4.5 ? "Normal" : x <= 6 ? "Slow" : "Very slow") +
                    "  (" + x.ToString("0.#", CultureInfo.InvariantCulture) + " s)"), false)));
            rows.Children.Add(Row("Count-in", "Seconds before the first note after pressing SPACE.",
                Choice("LeadInSeconds", Range(0, 10, 1, x => x + " s"), false)));
            rows.Children.Add(Row("Strict lanes", "On: only the right lane counts. Off: the right instrument at the right time counts on any of its lanes.",
                Switch("StrictLanes")));
        }

        void SoundRows(Panel rows)
        {
            rows.Children.Add(Row("Music", "Play the song through the speakers.", Switch("PlayMusic")));
            rows.Children.Add(Row("Song plays every part", "On: the song plays all the instruments, so it always sounds right. " +
                "Off: a connected player's part is left out, and their hits make the sound.", Switch("SongPlaysEveryPart")));
            var hit = new Grid();
            hit.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            hit.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            var hitSwitch = Switch("HitSounds"); hitSwitch.HorizontalAlignment = HorizontalAlignment.Left;
            var volume = Choice("HitSoundVolume", Range(0, 1, 0.1, x => "volume " + Math.Round(x * 100) + " %"), false);
            volume.Margin = new Thickness(8, 0, 0, 0);
            Grid.SetColumn(volume, 1);
            hit.Children.Add(hitSwitch); hit.Children.Add(volume);
            rows.Children.Add(Row("Hit sounds", "The game plays a note for every hit. Usually on only when the option above is off.", hit));
            rows.Children.Add(Row("Input timing", "If hits that look right keep being judged wrong on this computer, move this 10-20 ms at a time.",
                Choice("LatencyOffsetMs", Range(-300, 300, 10, x => (x > 0 ? "+" : "") + x + " ms"), false)));
            rows.Children.Add(Row("Music timing", "If the music and the gems don't line up (common with Bluetooth speakers), move this until they do.",
                Choice("MusicOffsetMs", Range(-500, 500, 10, x => (x > 0 ? "+" : "") + x + " ms"), false)));
        }

        void WifiRows(Panel rows)
        {
            rows.Children.Add(Row("Turn on the hotspot", "On: PLAY turns on this laptop's Mobile hotspot with the name and password below. " +
                "Off: the laptop is already on a router with that name.", Switch("AutoHotspot")));
            rows.Children.Add(Row("Wi-Fi name", null, Field("WifiName")));
            rows.Children.Add(Row("Wi-Fi password", "At least 8 characters.", Field("WifiPassword")));
            rows.Children.Add(Row("Port", "The port the boards send to (default 8000).", Field("Port")));
            var note = Theme.Text("The boards have the Wi-Fi name, password and port written in their code (MusicMachineWiFi.h). " +
                                  "If you change them here, change them in every board's code too, or the boards won't find the game.", 15, Theme.Solid(Theme.Lanes[2]));
            note.Margin = new Thickness(4, 6, 4, 0);
            rows.Children.Add(note);
        }
    }
}
