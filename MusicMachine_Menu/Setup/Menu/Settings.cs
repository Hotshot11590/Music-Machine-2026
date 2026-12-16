// Where the files are, and the settings: saved in Setup\Settings.ini, turned into the game's own settings and options.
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
    static class Paths
    {
        // The download keeps the game in a folder called Game, next to Music Machine.exe. The working copy has everything side by side.
        public static string Root = Find();
        static string Find()
        {
            string here = AppDomain.CurrentDomain.BaseDirectory.TrimEnd('\\'), game = System.IO.Path.Combine(here, "Game");
            return Directory.Exists(System.IO.Path.Combine(game, "MusicMachine")) ? game : here;
        }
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
        // AutoPlay has no switch in the menu: the instruments that play by themselves when nobody has them ("theremin,viola", or "none").
        public static readonly string[,] Defaults = {
            { "WindowMode", "Windowed" }, { "Graphics", "Safe" }, { "MaxFps", "Screen" }, { "SmoothMode", "True" }, { "Glow", "True" }, { "Intro", "True" },
            { "Song", "song.mid" }, { "NoteSpeed", "4" }, { "Difficulty", "Normal" }, { "LeadInSeconds", "3" }, { "StrictLanes", "False" }, { "AutoPlay", "theremin" },
            { "PlayMusic", "True" }, { "SongPlaysEveryPart", "True" }, { "HitSounds", "False" }, { "HitSoundVolume", "0.9" },
            { "LatencyOffsetMs", "0" }, { "MusicOffsetMs", "0" },
            { "AutoHotspot", "True" }, { "WifiName", "MusicMachine" }, { "WifiPassword", "rainbowroad" }, { "Port", "8000" },
        };
        // Difficulty = the game's PerfectWindowMs / GoodWindowMs (how far from the note a hit still counts)
        public static readonly Dictionary<string, int[]> Windows = new Dictionary<string, int[]> {
            { "Easy", new[] { 130, 300 } }, { "Normal", new[] { 115, 260 } }, { "Hard", new[] { 60, 150 } }, { "Expert", new[] { 40, 100 } },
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
        public Dictionary<string, string> GameValues(bool practice)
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
                { "AutoPlay", practice || this["AutoPlay"].Length == 0 ? "none" : this["AutoPlay"] },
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
        public string BuildGameIni(bool practice)
        {
            const string section = "[/Script/MusicMachine.MusicMachineSettings]";
            var lines = File.Exists(Paths.Lanes) ? File.ReadAllLines(Paths.Lanes).ToList() : new List<string> { section };
            var game = GameValues(practice);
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

        // Puts the settings where the game reads them. The game deletes its copy when it closes, so it is marked read-only:
        // that way it is still there if someone opens MusicMachine.exe directly.
        public void InstallGameIni(bool practice)
        {
            string saved = Test.Folder ?? System.IO.Path.Combine(Paths.Root, "MusicMachine");
            string ini = System.IO.Path.Combine(saved, @"Saved\Config\Windows\Game.ini");
            Directory.CreateDirectory(System.IO.Path.GetDirectoryName(ini));
            if (File.Exists(ini)) File.SetAttributes(ini, FileAttributes.Normal);
            File.WriteAllText(ini, BuildGameIni(practice));
            File.SetAttributes(ini, FileAttributes.ReadOnly);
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
            a.Add("-ExecCmds=\"t.MaxFPS " + Fps() + ",r.VSync " + (this["MaxFps"] == "Screen" ? 1 : 0) + ",ShowFlag.Rendering 0,DisableAllScreenMessages\"");
            if (Test.Folder != null) a.Add("-nosound \"-UserDir=" + Test.Folder + "\" \"-abslog=" + Test.Folder + "\\log.txt\"");
            return string.Join(" ", a);
        }
    }
}
