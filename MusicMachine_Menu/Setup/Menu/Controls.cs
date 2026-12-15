// The menu's buttons, switches and lists, styled like the panels in the game.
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
            CornerRadius = Theme.Corner;
            Padding = new Thickness(0, 0, 24, 0);
            Margin = new Thickness(0, 0, 0, 9);
            Cursor = Cursors.Hand;
            HorizontalAlignment = HorizontalAlignment.Left;
            MinWidth = 470;
            RenderTransform = shift;
            title = Theme.Text(titleText, size, Theme.White(215), FontWeights.Bold);
            sub = Theme.Text(subText, Math.Max(14, size * 0.38), Theme.Soft());
            bar = new Border { Width = 6, Background = Theme.Solid(accent), Margin = new Thickness(0, 0, 16, 0) };
            var stack = new StackPanel { Margin = new Thickness(0, size * 0.20, 0, size * 0.22) }; stack.Children.Add(title); if (!string.IsNullOrEmpty(subText)) stack.Children.Add(sub);
            var dock = new DockPanel(); DockPanel.SetDock(bar, Dock.Left); dock.Children.Add(bar); dock.Children.Add(stack);
            Child = dock;
            SetSelected(false);
            MouseLeftButtonUp += (s, e) => { if (Activate != null) Activate(); };
        }

        public void SetSelected(bool on)
        {
            Background = on
                ? (Brush)new LinearGradientBrush(Theme.A(accent, 130), Theme.A(accent, 18), 0)
                : Theme.Solid(Theme.Panel, 150);
            bar.Opacity = on ? 1 : 0.6;
            title.Foreground = on ? Brushes.White : Theme.White(215);
            sub.Foreground = on ? Theme.White(225) : Theme.Soft();
            shift.BeginAnimation(TranslateTransform.XProperty, new DoubleAnimation(on ? 10 : 0, TimeSpan.FromMilliseconds(140)));
        }
    }

    // A rounded button for the bottom bars.
    class PillButton : Border
    {
        public PillButton(string text, Color color, bool filled, Action click)
        {
            CornerRadius = Theme.Corner;
            Padding = new Thickness(26, 10, 26, 10);
            Margin = new Thickness(10, 0, 0, 0);
            Cursor = Cursors.Hand;
            BorderThickness = new Thickness(2);
            BorderBrush = Theme.Solid(color, filled ? (byte)255 : (byte)150);
            Background = filled ? Theme.Solid(color, 235) : Theme.Solid(Theme.Panel, 235);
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
            CornerRadius = Theme.Corner; Padding = new Thickness(16, 6, 10, 6); Margin = new Thickness(4, 0, 4, 0); Cursor = Cursors.Hand;
            BorderThickness = new Thickness(1.5); BorderBrush = Theme.Solid(color, 120); Background = Theme.Solid(color, 26);
            var row = new StackPanel { Orientation = Orientation.Horizontal };
            var label = Theme.Text(text, 14, Brushes.White, FontWeights.Bold); label.VerticalAlignment = VerticalAlignment.Center;
            row.Children.Add(label);
            row.Children.Add(new Border
            {
                CornerRadius = Theme.Corner, Background = Theme.White(28), Padding = new Thickness(7, 1, 7, 1), Margin = new Thickness(10, 0, 0, 0),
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
            var b = new Border { Width = 40, Height = 40, CornerRadius = Theme.Corner, Background = Theme.White(22), Child = t, Cursor = Cursors.Hand };
            b.MouseEnter += (s, e) => b.Background = Theme.Solid(Theme.Accent, 150);
            b.MouseLeave += (s, e) => b.Background = Theme.White(22);
            b.MouseLeftButtonUp += (s, e) => Step(dir);
            return b;
        }

        public void Step(int dir)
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
        readonly Border track; readonly Border knob; readonly TextBlock word;
        public Action<bool> Changed;
        public Toggle(bool value)
        {
            Orientation = Orientation.Horizontal; Cursor = Cursors.Hand; Background = Brushes.Transparent;
            on = value;
            knob = new Border { Width = 28, Height = 22, CornerRadius = new CornerRadius(5), Margin = new Thickness(4, 0, 4, 0), Background = new LinearGradientBrush(Colors.White, Color.FromRgb(196, 190, 226), 90) };
            track = new Border { Width = 64, Height = 32, CornerRadius = new CornerRadius(5), Child = knob };
            word = Theme.Text("", 17, Brushes.White, FontWeights.SemiBold);
            word.VerticalAlignment = VerticalAlignment.Center; word.Margin = new Thickness(12, 0, 0, 0); word.Width = 50;
            Children.Add(track); Children.Add(word);
            MouseLeftButtonUp += (s, e) => Flip();
            HorizontalAlignment = HorizontalAlignment.Center;
            Show();
        }
        public void Flip() { on = !on; Show(); if (Changed != null) Changed(on); }
        void Show()
        {
            track.Background = on ? Theme.Solid(Color.FromRgb(92, 224, 138)) : Theme.White(40);
            knob.HorizontalAlignment = on ? HorizontalAlignment.Right : HorizontalAlignment.Left;
            word.Text = on ? "ON" : "OFF";
        }
    }
}
