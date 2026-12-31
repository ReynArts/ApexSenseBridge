using ApexSenseBridgeTray.Common;
using ApexSenseBridgeTray.Models;
using System;
using System.Collections.Generic;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;

namespace ApexSenseBridgeTray
{
    public partial class LightbarColorWindow : Window
    {
        internal static readonly string[] Presets =
        {
            "0040FF", "00A2FF", "00E5FF", "00E676", "76FF03", "FFEA00",
            "FFB300", "FF6D00", "FF1A1A", "FF2D95", "9D4EDD", "FFFFFF"
        };
        private const int ColorsPerRow = 6;

        private readonly GamepadNavigationService gamepadNav;
        private readonly List<Button> choices = new List<Button>();

        public string SelectedColor { get; private set; }

        public LightbarColorWindow(string color, string noneKey)
        {
            InitializeComponent();
            TxtNone.SetResourceReference(TextBlock.TextProperty, noneKey);
            foreach (var preset in Presets)
            {
                var choice = new Button { Tag = preset, Background = CreateBrush(preset), Style = (Style)FindResource("ColorChoice") };
                choice.Click += OnPresetClick;
                choices.Add(choice);
                PnlColors.Children.Add(choice);
            }
            var current = TraySettings.NormalizeLightbarColor(color);
            TxtHex.Text = current ?? Presets[0];

            gamepadNav = new GamepadNavigationService(this);
            gamepadNav.UpPressed += () => MoveFocus(0, -1);
            gamepadNav.DownPressed += () => MoveFocus(0, 1);
            gamepadNav.LeftPressed += () => MoveFocus(-1, 0);
            gamepadNav.RightPressed += () => MoveFocus(1, 0);
            gamepadNav.ActionPressed += OnGamepadAction;
            gamepadNav.DirectionNavigated += direction => { };
            Loaded += (sender, args) => (choices.FirstOrDefault(choice => (string)choice.Tag == current) ?? choices[0]).Focus();
        }

        internal static Brush CreateBrush(string color)
        {
            var value = Convert.ToUInt32(color, 16);
            var brush = new SolidColorBrush(Color.FromRgb((byte)(value >> 16), (byte)(value >> 8), (byte)value));
            brush.Freeze();
            return brush;
        }

        internal static int NextStop(int index, int columns, int rows, int colorCount)
        {
            if (index < 0) return 0;
            if (index >= colorCount)
            {
                if (rows < 0) return colorCount - ColorsPerRow;
                return Math.Max(colorCount, Math.Min(colorCount + 1, index + columns));
            }
            if (rows > 0) return index + ColorsPerRow < colorCount ? index + ColorsPerRow : colorCount;
            if (rows < 0) return index >= ColorsPerRow ? index - ColorsPerRow : index;
            int row = index / ColorsPerRow * ColorsPerRow;
            return Math.Max(row, Math.Min(row + ColorsPerRow - 1, index + columns));
        }

        private void MoveFocus(int columns, int rows)
        {
            var stops = choices.Concat(new[] { BtnNone, BtnSave }).ToArray();
            stops[NextStop(Array.IndexOf(stops, Keyboard.FocusedElement as Button), columns, rows, choices.Count)].Focus();
        }

        private void OnGamepadAction(GamepadButtonAction action)
        {
            if (action == GamepadButtonAction.Back) DialogResult = false;
            else if (action == GamepadButtonAction.Select)
            {
                var button = Keyboard.FocusedElement as Button;
                if (button != null) button.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
            }
        }

        private void OnPreviewKeyDown(object sender, KeyEventArgs e)
        {
            if (e.Key == Key.Escape) DialogResult = false;
            else if (TxtHex.IsKeyboardFocused) return;
            else if (e.Key == Key.Up) MoveFocus(0, -1);
            else if (e.Key == Key.Down) MoveFocus(0, 1);
            else if (e.Key == Key.Left) MoveFocus(-1, 0);
            else if (e.Key == Key.Right) MoveFocus(1, 0);
            else return;
            e.Handled = true;
        }

        private void OnPresetClick(object sender, RoutedEventArgs e)
        {
            Accept((string)((Button)sender).Tag);
        }

        private void OnHexChanged(object sender, TextChangedEventArgs e)
        {
            var color = TraySettings.NormalizeLightbarColor(TxtHex.Text);
            SwatchPreview.Background = color != null ? CreateBrush(color) : null;
            BtnSave.IsEnabled = color != null;
            BtnSave.Opacity = color != null ? 1.0 : 0.45;
        }

        private void OnNoneClick(object sender, RoutedEventArgs e)
        {
            Accept(null);
        }

        private void OnSaveClick(object sender, RoutedEventArgs e)
        {
            var color = TraySettings.NormalizeLightbarColor(TxtHex.Text);
            if (color != null) Accept(color);
        }

        private void Accept(string color)
        {
            SelectedColor = color;
            DialogResult = true;
        }

        private void OnWindowDrag(object sender, MouseButtonEventArgs e)
        {
            if (e.LeftButton != MouseButtonState.Pressed) return;
            try { DragMove(); } catch (InvalidOperationException) { }
        }

        private void OnCancelClick(object sender, RoutedEventArgs e)
        {
            DialogResult = false;
        }

        protected override void OnClosed(EventArgs e)
        {
            gamepadNav.Dispose();
            base.OnClosed(e);
        }
    }
}
