// The look shared by every page: the game's font, colours, panels, its road and its sky.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;

namespace MusicMachineMenu
{
    static class Theme
    {
        // Roboto is the game's own font (Apache licence). It is packed inside the exe by build.ps1.
        public static readonly FontFamily Font = new FontFamily(new Uri("pack://application:,,,/"), "./fonts/#Roboto, Segoe UI");
        public static readonly FontFamily Symbols = new FontFamily("Segoe UI Symbol");
        public static readonly Color Night = Color.FromRgb(7, 10, 28), Dusk = Color.FromRgb(26, 10, 48), Panel = Color.FromRgb(10, 9, 32);
        public static readonly Color Lavender = Color.FromRgb(172, 156, 214), Gold = Color.FromRgb(255, 216, 74), Accent = Color.FromRgb(255, 92, 170);
        // the instruments' colours from the game: drums, bass, glock, theremin, piano, viola, violin, shaker, guitar
        public static readonly Color[] Lanes = {
            Color.FromRgb(255, 92, 122), Color.FromRgb(255, 158, 64), Color.FromRgb(255, 227, 92), Color.FromRgb(92, 224, 138),
            Color.FromRgb(92, 199, 255), Color.FromRgb(140, 115, 255), Color.FromRgb(217, 115, 255), Color.FromRgb(255, 140, 204),
            Color.FromRgb(153, 242, 242) };
        public static readonly CornerRadius Corner = new CornerRadius(3);

        public static Color A(Color c, byte alpha) { return Color.FromArgb(alpha, c.R, c.G, c.B); }
        public static Color Mix(Color a, Color b, double t)
        {
            t = Math.Max(0, Math.Min(1, t));
            return Color.FromArgb((byte)(a.A + (b.A - a.A) * t), (byte)(a.R + (b.R - a.R) * t), (byte)(a.G + (b.G - a.G) * t), (byte)(a.B + (b.B - a.B) * t));
        }
        public static SolidColorBrush Solid(Color c, byte alpha = 255) { var b = new SolidColorBrush(A(c, alpha)); b.Freeze(); return b; }
        public static SolidColorBrush White(byte alpha) { return Solid(Colors.White, alpha); }
        public static SolidColorBrush Soft(byte alpha = 255) { return Solid(Lavender, alpha); }

        // hue 0..1 to a bright colour, like the game's rainbow lettering
        public static Color Hue(double h, double sat = 0.68)
        {
            h = (h - Math.Floor(h)) * 6;
            double x = 1 - Math.Abs(h % 2 - 1), r = 0, g = 0, b = 0;
            if (h < 1) { r = 1; g = x; } else if (h < 2) { r = x; g = 1; } else if (h < 3) { g = 1; b = x; }
            else if (h < 4) { g = x; b = 1; } else if (h < 5) { r = x; b = 1; } else { r = 1; b = x; }
            return Color.FromRgb((byte)(255 * (1 - sat + sat * r)), (byte)(255 * (1 - sat + sat * g)), (byte)(255 * (1 - sat + sat * b)));
        }

        public static LinearGradientBrush Rainbow(double angleDeg = 0)
        {
            var stops = new GradientStopCollection();
            for (int i = 0; i < 7; i++) stops.Add(new GradientStop(Lanes[i], i / 6.0));
            var b = new LinearGradientBrush(stops, angleDeg); b.Freeze();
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

        public static Geometry Outline(string text, double size, FontWeight weight, out double width)
        {
            var f = new FormattedText(text, CultureInfo.InvariantCulture, FlowDirection.LeftToRight, new Typeface(Font, FontStyles.Normal, weight, FontStretches.Normal), size, Brushes.White, 1.0);
            width = f.WidthIncludingTrailingWhitespace;
            var g = f.BuildGeometry(new Point(0, 0)); g.Freeze();
            return g;
        }
        public static double CapHeight(double size) { return size * 0.711; }   // Roboto
        public static double Ascent(double size) { return size * 0.927; }
    }

    // Once for every new frame. WPF's own event can come several times for the same frame, and answering each one by
    // changing something makes it draw again and again: use this instead.
    static class Frames
    {
        public static event Action Tick; static TimeSpan last;
        static Frames()
        {
            CompositionTarget.Rendering += (s, e) =>
            {
                var now = ((RenderingEventArgs)e).RenderingTime; if (now == last) return; last = now;
                if (Tick != null) Tick();
            };
        }
    }

    // ------------------------------------------------------------------ the sky and the road
    // The same picture as the game, playing itself: its drifting colours, stars, lanes, rainbow rails, gems and hit line.
    // Split in layers. The ones that don't change are kept as finished pictures (Cache), so every frame only the moving
    // parts are worked out again: that keeps the menu light on slow laptops.
    class RoadBackground : Grid
    {
        public static bool Paused;       // true while nothing of the menu can be seen
        public static double Dim;        // 0 on the main menu; darker behind the other pages
        double dimNow;
        readonly Stopwatch clock = Stopwatch.StartNew();
        readonly Layer moving, shade; readonly Layer[] still, soft;

        // lanes per instrument, like the game's road
        static readonly int[] LaneCount = { 4, 3, 3, 1, 7, 3, 4, 2, 1 };
        struct Lane { public int Group; public double From, To; }
        readonly List<Lane> lanes = new List<Lane>();
        readonly double[] groupFrom = new double[9], groupTo = new double[9];

        // brushes made once
        readonly Brush[,] gem = new Brush[9, 9]; readonly Pen[,] rim = new Pen[9, 9];
        readonly Brush[] halo = new Brush[9], tail = new Brush[9], star = new Brush[17];
        readonly Pen[] ring = new Pen[9], beat = new Pen[12];
        readonly RadialGradientBrush[] cloud = new RadialGradientBrush[4];
        readonly double[,] stars = new double[130, 4];
        readonly Brush hole = Theme.Solid(Color.FromRgb(4, 3, 16), 225);

        const double Strike = 0.865;     // where the hit line is, from the horizon (0) to the bottom (1)
        double W, H, hy, vx, topW, botW;

        class Layer : FrameworkElement
        {
            public Action<DrawingContext> Draw;
            protected override void OnRender(DrawingContext dc) { if (ActualWidth > 10 && ActualHeight > 10) Draw(dc); }
        }

        public RoadBackground()
        {
            IsHitTestVisible = false; ClipToBounds = true;
            double u = 0; const double gap = 0.38;
            for (int g = 0; g < 9; g++)
            {
                double size = LaneCount[g] == 1 ? 1.5 : 1.0;
                groupFrom[g] = u;
                for (int k = 0; k < LaneCount[g]; k++) { lanes.Add(new Lane { Group = g, From = u, To = u + size }); u += size; }
                groupTo[g] = u; u += gap;
            }
            double total = u - gap;
            for (int i = 0; i < lanes.Count; i++) { var l = lanes[i]; l.From /= total; l.To /= total; lanes[i] = l; }
            for (int g = 0; g < 9; g++) { groupFrom[g] /= total; groupTo[g] /= total; }

            for (int g = 0; g < 9; g++)
            {
                var c = Theme.Lanes[g]; var light = Theme.Mix(c, Colors.White, 0.45); var dark = Theme.Mix(c, Colors.Black, 0.28);
                for (int a = 0; a < 9; a++)
                {
                    byte al = (byte)(a * 255 / 8);
                    gem[g, a] = Frozen(new LinearGradientBrush(new GradientStopCollection {
                        new GradientStop(Theme.A(light, al), 0), new GradientStop(Theme.A(c, al), 0.35), new GradientStop(Theme.A(dark, al), 1) }, 90));
                    rim[g, a] = new Pen(Theme.Solid(light, al), 1.3); rim[g, a].Freeze();
                }
                halo[g] = Frozen(new RadialGradientBrush(Theme.A(c, 105), Theme.A(c, 0)));
                tail[g] = Theme.Solid(c, 150);
                ring[g] = new Pen(Theme.Solid(c, 190), 1.8); ring[g].Freeze();
            }
            for (int i = 0; i < star.Length; i++) star[i] = Theme.White((byte)(i * 255 / 16));
            for (int i = 0; i < beat.Length; i++) { beat[i] = new Pen(Theme.White((byte)(6 + i * 6)), 0.6 + i * 0.18); beat[i].Freeze(); }
            for (int i = 0; i < cloud.Length; i++) cloud[i] = new RadialGradientBrush(Colors.Transparent, Colors.Transparent);
            var r = new Random(7);
            for (int i = 0; i < stars.GetLength(0); i++) { stars[i, 0] = r.NextDouble(); stars[i, 1] = r.NextDouble(); stars[i, 2] = 1 + r.NextDouble() * 1.8; stars[i, 3] = r.NextDouble() * 6.3; }

            for (int i = 0; i < rail.GetLength(0); i++) for (int k = 0; k < Bands; k++)
            {
                double p0 = k / (double)Bands; var c = Theme.Hue(i / (double)rail.GetLength(0), 0.85);
                rail[i, k] = Theme.Solid(c, (byte)(40 + 150 * p0));
                railEdge[i, k] = new Pen(Theme.Solid(Theme.Mix(c, Colors.White, 0.3), (byte)(60 + 190 * p0)), 0.8 + 2.2 * p0); railEdge[i, k].Freeze();
            }

            var sky = new Layer { Draw = dc => dc.DrawRectangle(Frozen(new LinearGradientBrush(Color.FromRgb(16, 12, 48), Color.FromRgb(8, 5, 26), 90)), null, new Rect(0, 0, W, H)) };
            var clouds = new Layer { Draw = DrawClouds }; var starry = new Layer { Draw = DrawStars };
            var road = new Layer { Draw = DrawRoad };
            moving = new Layer { Draw = DrawMoving };
            shade = new Layer { Draw = DrawShade };
            foreach (var l in new[] { sky, clouds, starry, road, moving, shade }) Children.Add(l);
            still = new[] { sky, road }; soft = new[] { clouds };
            Loaded += (s, e) => Cache();

            int n = 0;
            Frames.Tick += () =>
            {
                if (!IsVisible || Paused) return;
                n++;
                if (Dim == 0 || n % 2 == 0) moving.InvalidateVisual();     // half as often behind the other pages
                if (n % 4 == 0) clouds.InvalidateVisual();                 // slow things don't need every frame
                if (n % 4 == 2) starry.InvalidateVisual();
                if (Math.Abs(dimNow - Dim) > 0.004) { dimNow += (Dim - dimNow) * 0.16; shade.InvalidateVisual(); }
            };
        }
        static Brush Frozen(Brush b) { b.Freeze(); return b; }

        void Cache()
        {
            double scale = PresentationSource.FromVisual(this).CompositionTarget.TransformToDevice.M11;
            pixelScale = scale;
            foreach (var l in still) l.CacheMode = new BitmapCache(scale);
            foreach (var l in soft) l.CacheMode = new BitmapCache(0.25);          // only soft colours: a small picture is enough
        }

        protected override Size ArrangeOverride(Size size)
        {
            if (size.Width != W || size.Height != H)
            {
                W = size.Width; H = size.Height; hy = H * 0.315; vx = W * 0.665; topW = W * 0.17; botW = W * 0.98;
                foreach (UIElement l in Children) l.InvalidateVisual();
                for (int side = 0; side < 2; side++) for (int k = 0; k < Bands; k++)
                    railShape[side, k] = Quad(side == 0 ? -0.008 : 1.008, side == 0 ? -0.034 : 1.034, Depth(k / (double)Bands), Depth((k + 1) / (double)Bands));
            }
            return base.ArrangeOverride(size);
        }

        double X(double u, double s) { return vx + (u - 0.5) * (topW + (botW - topW) * s); }
        double Y(double s) { return hy + (H * 1.02 - hy) * s; }
        static double Depth(double p) { return p <= 0 ? 0 : Math.Pow(p, 2.3); }

        void DrawClouds(DrawingContext dc)
        {
            double t = clock.Elapsed.TotalSeconds, h = t * 0.035;
            Cloud(dc, 0, Theme.Hue(h + 0.72, 0.8), 95, W * 0.12, H * 0.36, W * 0.34, H * 0.46);
            Cloud(dc, 1, Theme.Hue(h + 0.50, 0.8), 80, W * 0.98, H * 0.34, W * 0.30, H * 0.44);
            Cloud(dc, 2, Theme.Hue(h + 0.62, 0.7), 95, W * 0.60, -H * 0.01, W * 0.36, H * 0.17);
            Cloud(dc, 3, Theme.Hue(h + 0.16, 0.6), 235, vx, hy + H * 0.01, W * 0.21, H * 0.12);
        }
        void DrawStars(DrawingContext dc)
        {
            double t = clock.Elapsed.TotalSeconds;
            for (int i = 0; i < stars.GetLength(0); i++)
            {
                double drift = stars[i, 1] + t * 0.004 * stars[i, 2]; drift -= Math.Floor(drift);
                double a = 0.42 + 0.40 * Math.Sin(t * 1.1 + stars[i, 3]), z = stars[i, 2];
                dc.DrawRectangle(star[(int)(Math.Max(0, Math.Min(1, a)) * 16)], null, new Rect(stars[i, 0] * W, drift * H, z, z));
            }
        }
        void Cloud(DrawingContext dc, int i, Color c, byte alpha, double x, double y, double rx, double ry)
        {
            cloud[i].GradientStops[0].Color = Theme.A(c, alpha); cloud[i].GradientStops[1].Color = Theme.A(c, 0);
            dc.DrawEllipse(cloud[i], null, new Point(x, y), rx, ry);
        }

        Geometry Quad(double u0, double u1, double s0, double s1)
        {
            var g = new StreamGeometry();
            using (var c = g.Open())
            {
                c.BeginFigure(new Point(X(u0, s0), Y(s0)), true, true);
                c.LineTo(new Point(X(u1, s0), Y(s0)), true, false);
                c.LineTo(new Point(X(u1, s1), Y(s1)), true, false);
                c.LineTo(new Point(X(u0, s1), Y(s1)), true, false);
            }
            g.Freeze(); return g;
        }

        void DrawRoad(DrawingContext dc)
        {
            dc.DrawGeometry(Frozen(new LinearGradientBrush(Color.FromArgb(150, 3, 2, 12), Color.FromArgb(255, 3, 2, 12), 90)), null, Quad(-0.005, 1.005, 0, 1));
            for (int g = 0; g < 9; g++)
            {
                var c = Theme.Lanes[g];
                dc.DrawGeometry(Frozen(new LinearGradientBrush(Theme.A(c, 0), Theme.A(c, 74), 90)), null, Quad(groupFrom[g], groupTo[g], 0, 1));
                Side(dc, groupFrom[g], c, 10, 200, 1.8); Side(dc, groupTo[g], c, 10, 200, 1.8);
                foreach (var l in lanes) if (l.Group == g && l.From > groupFrom[g] + 1e-6) Side(dc, l.From, c, 0, 60, 1);
            }
            // the hit line and its targets
            double sy = Y(Strike), unit = X(lanes[1].To, Strike) - X(lanes[1].From, Strike);
            dc.DrawLine(beat[11], new Point(X(0, Strike), sy), new Point(X(1, Strike), sy));
            foreach (var l in lanes) dc.DrawEllipse(hole, ring[l.Group], new Point((X(l.From, Strike) + X(l.To, Strike)) / 2, sy), unit * 0.40, unit * 0.26);
        }
        void Side(DrawingContext dc, double u, Color c, byte far, byte near, double thick)
        {
            var b = new LinearGradientBrush(Theme.A(c, far), Theme.A(c, near), new Point(0, Y(0)), new Point(0, Y(1))) { MappingMode = BrushMappingMode.Absolute };
            var p = new Pen(Frozen(b), thick); p.Freeze();
            dc.DrawLine(p, new Point(X(u, 0), Y(0)), new Point(X(u, 1), Y(1)));
        }

        const int Bands = 14;
        readonly Brush[,] rail = new Brush[96, Bands]; readonly Pen[,] railEdge = new Pen[96, Bands]; readonly Geometry[,] railShape = new Geometry[2, Bands];

        void DrawMoving(DrawingContext dc)
        {
            double t = clock.Elapsed.TotalSeconds;
            // rainbow rails: bands of colour running toward you on both sides
            for (int side = 0; side < 2; side++)
            {
                double uIn = side == 0 ? -0.008 : 1.008;
                for (int k = 0; k < Bands; k++)
                {
                    double p0 = k / (double)Bands, s0 = Depth(p0), s1 = Depth((k + 1) / (double)Bands), hue = p0 * 0.9 - t * 0.16 + side * 0.08;
                    int i = (int)((hue - Math.Floor(hue)) * rail.GetLength(0)) % rail.GetLength(0);
                    dc.DrawGeometry(rail[i, k], null, railShape[side, k]);
                    dc.DrawLine(railEdge[i, k], new Point(X(uIn, s0), Y(s0)), new Point(X(uIn, s1), Y(s1)));
                }
            }
            // beat lines
            const double speed = 0.21;           // trips from the horizon to the bottom, per second
            for (int k = 0; k < 9; k++)
            {
                double p = t * speed + k / 9.0; p -= Math.Floor(p);
                double s = Depth(p);
                dc.DrawLine(beat[(int)(p * 11)], new Point(X(0, s), Y(s)), new Point(X(1, s), Y(s)));
            }
            double sy = Y(Strike), unit = X(lanes[1].To, Strike) - X(lanes[1].From, Strike);

            // gems on a made-up tune: each lane has its own rhythm, with a flash when the gem reaches the line
            double strikeP = Math.Pow(Strike, 1 / 2.3);
            for (int i = 0; i < lanes.Count; i++)
            {
                var l = lanes[i]; int g = l.Group; double mid = (l.From + l.To) / 2;
                int every = LaneCount[g] == 1 ? 3 : LaneCount[g] + 3;
                for (int k = 0; k < 9; k++)
                {
                    double ph = t * speed + k / 9.0; long cycle = (long)Math.Floor(ph); double p = ph - cycle;
                    long beatNo = cycle * 9 - k;
                    long slot = (beatNo * 5 + i * 7 + (beatNo / 4) * 3) % every;
                    if (slot != 0) continue;
                    if (p < strikeP)
                    {
                        double s = Depth(p), x = X(mid, s), y = Y(s), w = (X(l.To, s) - X(l.From, s)) * 0.72 * (LaneCount[g] == 1 ? 0.72 : 1), h = w * 0.40;
                        int a = Math.Min(8, (int)(p * 22));
                        if ((beatNo + i) % 5 == 0)       // a held note: a tail behind the gem
                        {
                            double s2 = Depth(Math.Max(0.02, p - 0.10)), x2 = X(mid, s2), w2 = (X(l.To, s2) - X(l.From, s2)) * 0.22;
                            var tg = new StreamGeometry();
                            using (var c = tg.Open())
                            {
                                c.BeginFigure(new Point(x2 - w2 / 2, Y(s2)), true, true);
                                c.LineTo(new Point(x2 + w2 / 2, Y(s2)), false, false); c.LineTo(new Point(x + w * 0.15, y), false, false); c.LineTo(new Point(x - w * 0.15, y), false, false);
                            }
                            tg.Freeze(); dc.DrawGeometry(tail[g], null, tg);
                        }
                        dc.DrawImage(GemPicture(g, a, w), new Rect(x - w * GemWide / 2, y - h * GemTall / 2, w * GemWide, h * GemTall));
                    }
                    else
                    {
                        double f = (p - strikeP) / 0.055; if (f >= 1) continue;
                        double x = X(mid, Strike);
                        dc.PushOpacity((1 - f) * (1 - f));
                        dc.DrawEllipse(halo[g], null, new Point(x, sy), unit * (0.8 + f * 1.1), unit * (0.6 + f * 0.9));
                        dc.DrawEllipse(null, rim[g, 8], new Point(x, sy), unit * (0.42 + f * 0.5), unit * (0.27 + f * 0.35));
                        dc.Pop();
                    }
                }
            }
        }

        // A gem with its light around it, made once for each colour, strength and size, and then only copied.
        const double GemWide = 2.1, GemTall = 3.4; static readonly double[] GemSizes = { 12, 28, 64, 140 };
        readonly ImageSource[,,] gemPicture = new ImageSource[9, 9, 4];
        ImageSource GemPicture(int g, int a, double w)
        {
            double pixels = w * pixelScale; int size = 0; while (size < 3 && GemSizes[size] < pixels) size++;
            if (gemPicture[g, a, size] != null) return gemPicture[g, a, size];
            double gw = GemSizes[size], gh = gw * 0.40, W2 = Math.Ceiling(gw * GemWide), H2 = Math.Ceiling(gh * GemTall); var middle = new Point(W2 / 2, H2 / 2);
            var v = new DrawingVisual();
            using (var dc = v.RenderOpen())
            {
                if (a > 4) dc.DrawEllipse(halo[g], null, middle, gw * 1.05, gh * 1.7);
                var edge = new Pen(rim[g, a].Brush, Math.Max(0.7, gw * 0.022));
                dc.DrawRoundedRectangle(gem[g, a], edge, new Rect(middle.X - gw / 2, middle.Y - gh / 2, gw, gh), gh * 0.36, gh * 0.36);
            }
            var b = new System.Windows.Media.Imaging.RenderTargetBitmap((int)W2, (int)H2, 96, 96, PixelFormats.Pbgra32); b.Render(v); b.Freeze();
            return gemPicture[g, a, size] = b;
        }
        double pixelScale = 1;

        void DrawShade(DrawingContext dc)
        {
            // darker on the left so the menu text stays easy to read
            dc.DrawRectangle(Frozen(new LinearGradientBrush(new GradientStopCollection {
                new GradientStop(Color.FromArgb(226, 7, 6, 26), 0), new GradientStop(Color.FromArgb(186, 7, 6, 26), 0.30), new GradientStop(Color.FromArgb(0, 7, 6, 26), 0.62) }, 0)),
                null, new Rect(0, 0, W, H));
            if (dimNow > 0.005) dc.DrawRectangle(Theme.Solid(Color.FromRgb(7, 6, 26), (byte)(dimNow * 255)), null, new Rect(0, 0, W, H));
        }
    }

    // Rainbow lettering that ripples, like RAINBOW ROAD on the game's title screen. Each letter is kept as a picture that
    // only moves; their colours are redrawn one letter per frame, in turn.
    class RainbowTitle : Canvas
    {
        class Letter : FrameworkElement
        {
            public Geometry Shape, Shadow; public double Size; public Color Colour; public readonly TranslateTransform Move = new TranslateTransform();
            public Letter() { RenderTransform = Move; IsHitTestVisible = false; }
            protected override void OnRender(DrawingContext dc)
            {
                for (int k = 3; k >= 1; k--) { var p = new Pen(Theme.Solid(Colour, (byte)(30 - k * 6)), Size * 0.075 * k) { LineJoin = PenLineJoin.Round }; p.Freeze(); dc.DrawGeometry(null, p, Shape); }
                dc.DrawGeometry(Theme.Solid(Color.FromRgb(4, 3, 16), 200), null, Shadow);
                dc.DrawGeometry(Theme.Solid(Colour), null, Shape);
            }
        }
        readonly string text; readonly Stopwatch clock = Stopwatch.StartNew(); readonly List<Letter> letters = new List<Letter>();
        double size; int turn;
        public RainbowTitle(string text, double size)
        {
            this.text = text; IsHitTestVisible = false; HorizontalAlignment = HorizontalAlignment.Left;
            SetSize(size);
            Loaded += (s, e) => { double scale = PresentationSource.FromVisual(this).CompositionTarget.TransformToDevice.M11; foreach (var l in letters) l.CacheMode = new BitmapCache(scale); };
            Frames.Tick += () => { if (IsVisible && !RoadBackground.Paused && ++turn % 2 == 0) Ripple(); };   // it moves slowly: every other frame is plenty
        }
        void Ripple()
        {
            double t = clock.Elapsed.TotalSeconds, lift = (Theme.Ascent(size) - Theme.CapHeight(size)) * 0.6;
            for (int i = 0; i < letters.Count; i++) letters[i].Move.Y = Math.Sin(t * 1.9 + i * 0.55) * size * 0.035 - lift;
            Tint(turn / 2 % letters.Count, t);
        }
        void Tint(int i, double t) { letters[i].Colour = Theme.Hue(0.80 + i * 0.062 - t * 0.07, 0.66); letters[i].InvalidateVisual(); }
        public void SetSize(double newSize)
        {
            if (size == newSize) return;
            size = newSize; double x = 0; int i = 0; double t = clock.Elapsed.TotalSeconds;
            foreach (char c in text)
            {
                if (letters.Count <= i) { letters.Add(new Letter()); Children.Add(letters[i]); }
                var l = letters[i]; double w;
                l.Shape = Theme.Outline(c.ToString(), size, FontWeights.Bold, out w); l.Size = size;
                l.Shadow = l.Shape.Clone(); l.Shadow.Transform = new TranslateTransform(size * 0.022, size * 0.022); l.Shadow.Freeze();
                SetLeft(l, x); x += w + size * 0.012; Tint(i++, t);
            }
            Width = x; Height = size * 1.02; Ripple();
        }
    }

    // The loading bar: the nine instruments' colours chasing along a line.
    class RainbowBar : FrameworkElement
    {
        readonly Stopwatch clock = Stopwatch.StartNew();
        public bool Running = true;
        public RainbowBar() { Height = 6; Loaded += (s, e) => Frames.Tick += Next; Unloaded += (s, e) => Frames.Tick -= Next; }
        void Next() { if (IsVisible && !RoadBackground.Paused) InvalidateVisual(); }
        protected override void OnRender(DrawingContext dc)
        {
            const int n = 36; double t = clock.Elapsed.TotalSeconds, w = ActualWidth / n;
            for (int i = 0; i < n; i++)
            {
                double p = t * 0.75 - i / (double)n; p -= Math.Floor(p);
                double a = Running ? 0.14 + 0.86 * Math.Pow(1 - p, 5) : 0.14;
                dc.DrawRectangle(Theme.Solid(Theme.Lanes[i * 9 / n], (byte)(a * 255)), null, new Rect(i * w, 0, Math.Max(1, w - 2), ActualHeight));
            }
        }
    }
}
