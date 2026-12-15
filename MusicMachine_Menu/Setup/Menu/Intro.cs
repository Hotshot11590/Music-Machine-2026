// The opening: "MADE BY / IXD / COHORT 10". Nine coloured slices, one for each instrument, snap together into the
// letters, flash white, and the name fades in. Any key or click skips it. SETTINGS > DISPLAY turns it off.
using System;
using System.Diagnostics;
using System.IO;
using System.Media;
using System.Windows;
using System.Windows.Media;

namespace MusicMachineMenu
{
    class Intro : FrameworkElement
    {
        const double First = 0.35, Step = 0.105, Fly = 0.42, Flash = First + 8 * Step + Fly - 0.04, End = 4.3, FadeOut = 0.55;
        const string Top = "MADE BY", Bottom = "COHORT 10";
        readonly Stopwatch clock = new Stopwatch();
        readonly Geometry logo; readonly Rect box;
        readonly Geometry[] small; readonly double[] smallW;      // MADE BY and COHORT 10, letter by letter so the spacing can move
        readonly Action done;
        double fixedTime = -1, leaveAt = End; bool finished; SoundPlayer player;

        public Intro(Action done, bool sound)
        {
            this.done = done; Cursor = System.Windows.Input.Cursors.None;
            double w; logo = Theme.Outline("IXD", 300, FontWeights.Black, out w); box = logo.Bounds;
            string all = Top + Bottom; small = new Geometry[all.Length]; smallW = new double[all.Length];
            for (int i = 0; i < all.Length; i++) small[i] = Theme.Outline(all[i].ToString(), 100, FontWeights.Bold, out smallW[i]);
            Frames.Tick += Tick;
            Loaded += (s, e) =>
            {
                clock.Start();
                if (sound) { try { player = new SoundPlayer(Chime()); player.Play(); } catch { } }
            };
            MouseDown += (s, e) => Skip();
        }
        public void ShowAt(double seconds) { fixedTime = seconds; InvalidateVisual(); }   // for testing
        double T { get { return fixedTime >= 0 ? fixedTime : clock.Elapsed.TotalSeconds; } }

        public Action Leaving;           // called when the logo starts to fade, so what is behind it can start moving
        bool told;
        public void Skip()
        {
            if (finished || T > leaveAt) return;
            leaveAt = T; try { if (player != null) player.Stop(); } catch { }
        }
        void Tick()
        {
            if (finished) return;
            InvalidateVisual();
            if (!told && fixedTime < 0 && T >= leaveAt) { told = true; if (Leaving != null) Leaving(); }
            if (fixedTime < 0 && T >= leaveAt + FadeOut) { finished = true; Frames.Tick -= Tick; done(); }
        }

        static double Clamp(double x) { return Math.Max(0, Math.Min(1, x)); }
        static double Ease(double x) { x = Clamp(x); return 1 - Math.Pow(1 - x, 3); }
        static double Back(double x) { x = Clamp(x); const double c = 1.25; return 1 + (c + 1) * Math.Pow(x - 1, 3) + c * Math.Pow(x - 1, 2); }

        protected override void OnRender(DrawingContext dc)
        {
            double W = ActualWidth, H = ActualHeight, t = T; if (W < 10 || H < 10) return;
            dc.PushOpacity(1 - Ease((t - leaveAt) / FadeOut));
            dc.DrawRectangle(Brushes.Black, null, new Rect(0, 0, W, H));
            double flash = t < Flash ? 0 : Math.Exp(-(t - Flash) * 3.2), lit = Clamp((t - Flash) / 0.35);

            double cx = W / 2, cy = H * 0.48, scale = Math.Min(W * 0.46 / box.Width, H * 0.32 / box.Height) * (1 + 0.022 * Clamp((t - Flash) / 3.2));
            double lw = box.Width * scale, lh = box.Height * scale, left = cx - lw / 2, top = cy - lh / 2;
            var place = new MatrixTransform(scale, 0, 0, scale, left - box.X * scale, top - box.Y * scale);

            // soft coloured light behind the letters
            if (lit > 0)
            {
                double a = 255 * Clamp(0.20 * lit + 0.45 * flash);
                Light(dc, Theme.Lanes[5], a, cx - lw * 0.35, cy, lw * 0.75, lh * 1.5);
                Light(dc, Theme.Lanes[0], a * 0.8, cx + lw * 0.35, cy, lw * 0.75, lh * 1.5);
            }

            // the nine slices of IXD
            for (int i = 0; i < 9; i++)
            {
                double p = (t - First - i * Step) / Fly; if (p <= 0) continue;
                double off = (1 - Back(p)) * H * 0.62 * (i % 2 == 0 ? -1 : 1);
                dc.PushTransform(new TranslateTransform(0, off));
                dc.PushClip(new RectangleGeometry(new Rect(left + lw * i / 9 - 0.4, top - 4, lw / 9 + 0.8, lh + 8)));
                dc.PushTransform(place);
                dc.DrawGeometry(Theme.Solid(Theme.Mix(Theme.Lanes[i], Colors.White, lit), (byte)(255 * Clamp(p * 3))), null, logo);
                dc.Pop(); dc.Pop(); dc.Pop();
            }

            if (lit > 0)
            {
                // a rainbow gleam across the letters
                double g = (t - Flash - 0.75) / 0.8;
                if (g > 0 && g < 1)
                {
                    var clip = logo.Clone(); clip.Transform = place;
                    dc.PushClip(clip);
                    double x = left - lw * 0.3 + lw * 1.6 * g;
                    dc.PushTransform(new SkewTransform(-18, 0, x, cy));
                    dc.DrawRectangle(Theme.Rainbow(), null, new Rect(x - lw * 0.09, top - 20, lw * 0.18, lh + 40));
                    dc.Pop(); dc.Pop();
                }
                // the line of light under them, and the words
                double line = Ease((t - Flash) / 0.6) * lw * 0.5, ly = top + lh + lh * 0.20;
                dc.DrawRectangle(Theme.Rainbow(), null, new Rect(cx - line, ly, line * 2, Math.Max(2, lh * 0.016)));
                double n = Clamp((t - Flash - 0.15) / 0.7), spread = 1 - Ease(n);
                Spaced(dc, 0, Top.Length, cx, top - lh * 0.30, lh * 0.125, 0.42 + spread * 0.5, Theme.Lavender, n);
                Spaced(dc, Top.Length, Bottom.Length, cx, ly + lh * 0.27, lh * 0.25, 0.30 + spread * 0.5, Colors.White, n);
            }
            dc.Pop();
        }

        static void Light(DrawingContext dc, Color c, double alpha, double x, double y, double rx, double ry)
        {
            dc.DrawEllipse(new RadialGradientBrush(Theme.A(c, (byte)alpha), Theme.A(c, 0)), null, new Point(x, y), rx, ry);
        }

        // small capitals, centred, with wide spacing that closes in
        void Spaced(DrawingContext dc, int from, int count, double cx, double cy, double cap, double spacing, Color color, double alpha)
        {
            double s = cap / Theme.CapHeight(100), w = 0;
            for (int i = 0; i < count; i++) w += smallW[from + i] * s + (i < count - 1 ? spacing * cap : 0);
            double x = cx - w / 2, y = cy - Theme.Ascent(100) * s + cap / 2;
            var b = Theme.Solid(color, (byte)(255 * Clamp(alpha)));
            for (int i = 0; i < count; i++)
            {
                dc.PushTransform(new MatrixTransform(s, 0, 0, s, x, y)); dc.DrawGeometry(b, null, small[from + i]); dc.Pop();
                x += smallW[from + i] * s + spacing * cap;
            }
        }

        // The sound, made here so there's no file to lose: nine soft plucks going up, then a warm chord.
        static MemoryStream Chime()
        {
            const int rate = 44100; int n = (int)(rate * 4.2); var mix = new double[n];
            double[] up = { 261.63, 293.66, 329.63, 392.00, 440.00, 523.25, 587.33, 659.26, 783.99 };
            for (int i = 0; i < 9; i++) Note(mix, rate, First + i * Step + Fly * 0.55, up[i], 0.10, 0.35);
            foreach (double f in new[] { 130.81, 196.00, 261.63, 329.63, 392.00, 587.33 }) Note(mix, rate, Flash, f, 0.13, 1.5);
            var ms = new MemoryStream(); var w = new BinaryWriter(ms);
            w.Write(Encoding("RIFF")); w.Write(36 + n * 2); w.Write(Encoding("WAVEfmt ")); w.Write(16); w.Write((short)1); w.Write((short)1);
            w.Write(rate); w.Write(rate * 2); w.Write((short)2); w.Write((short)16); w.Write(Encoding("data")); w.Write(n * 2);
            for (int i = 0; i < n; i++)
            {
                double end = Math.Min(1, (n - i) / (rate * 0.4));
                w.Write((short)(Math.Tanh(mix[i] * 0.85) * end * 0.42 * 32767));
            }
            ms.Position = 0; return ms;
        }
        static byte[] Encoding(string s) { return System.Text.Encoding.ASCII.GetBytes(s); }
        static void Note(double[] mix, int rate, double at, double f, double level, double decay)
        {
            int start = (int)(at * rate);
            for (int i = start; i < mix.Length; i++)
            {
                double t = (i - start) / (double)rate, env = Math.Min(1, t / 0.012) * Math.Exp(-t / decay), w = 2 * Math.PI * f * t;
                if (t > decay * 7) break;
                mix[i] += level * env * (Math.Sin(w) + 0.35 * Math.Sin(2 * w) * Math.Exp(-t * 3) + 0.12 * Math.Sin(3 * w) * Math.Exp(-t * 6));
            }
        }
    }
}
