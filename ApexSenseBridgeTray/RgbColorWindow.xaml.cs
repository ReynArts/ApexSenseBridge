using ApexSenseBridgeTray.Models;
using System;
using System.Globalization;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;

namespace ApexSenseBridgeTray
{
    /// <summary>
    /// Modal RGB picker shared by the default color and the per-game color.
    /// Editing state is local until the caller accepts the dialog; the resulting
    /// canonical #RRGGBB color is exposed through <see cref="SelectedHex"/>.
    /// </summary>
    public partial class RgbColorWindow : Window
    {
        private bool updatingControls;
        private bool hexValid = true;

        /// <summary>Canonical uppercase #RRGGBB result, valid after OK.</summary>
        public string SelectedHex { get; private set; }

        public RgbColorWindow() : this(TraySettings.DefaultRgbColorHex, null)
        {
        }

        /// <summary>
        /// Creates the picker with an optional starting color and a context label
        /// (for example the default color name or the game title).
        /// </summary>
        public RgbColorWindow(string initialHex, string title = null)
        {
            SelectedHex = TraySettings.DefaultRgbColorHex;
            InitializeComponent();

            string normalized = TraySettings.NormalizeRgbHex(initialHex);
            if (normalized.Length == 0) normalized = TraySettings.DefaultRgbColorHex;

            if (TxtRgbContext != null)
            {
                if (!string.IsNullOrWhiteSpace(title))
                {
                    TxtRgbContext.Text = title.Trim();
                    TxtRgbContext.Visibility = Visibility.Visible;
                }
                else
                {
                    TxtRgbContext.Text = string.Empty;
                    TxtRgbContext.Visibility = Visibility.Collapsed;
                }
            }

            ApplyRgbHex(normalized, true);
            Loaded += (sender, args) =>
            {
                try
                {
                    TxtHex.Focus();
                    TxtHex.SelectAll();
                }
                catch
                {
                }
            };
        }

        private void OnWindowDrag(object sender, MouseButtonEventArgs e)
        {
            if (e.LeftButton != MouseButtonState.Pressed) return;
            try { DragMove(); } catch (InvalidOperationException) { }
        }

        private void OnCancelClick(object sender, RoutedEventArgs e)
        {
            CloseWithResult(false);
        }

        private void OnOkClick(object sender, RoutedEventArgs e)
        {
            string normalized = TraySettings.NormalizeRgbHex(TxtHex != null ? TxtHex.Text : SelectedHex);
            if (normalized.Length == 0)
            {
                SetHexValid(false);
                return;
            }
            SelectedHex = normalized;
            CloseWithResult(true);
        }

        private void OnPreviewKeyDown(object sender, KeyEventArgs e)
        {
            if (e.Key != Key.Escape) return;
            e.Handled = true;
            CloseWithResult(false);
        }

        private void CloseWithResult(bool result)
        {
            try
            {
                DialogResult = result;
            }
            catch (InvalidOperationException)
            {
                // The picker can also be opened with Show() (no modal loop).
                Close();
            }
        }

        private void OnColorPresetClick(object sender, RoutedEventArgs e)
        {
            var button = sender as Button;
            if (button == null || button.Tag == null) return;
            string hex = TraySettings.NormalizeRgbHex(button.Tag.ToString());
            if (hex.Length == 0) return;
            ApplyRgbHex(hex, true);
        }

        private void OnRgbSliderChanged(object sender, RoutedPropertyChangedEventArgs<double> e)
        {
            if (updatingControls || SliderR == null || SliderG == null || SliderB == null ||
                TxtHex == null || BoxColorPreview == null) return;

            byte r = ToColorByte(SliderR.Value);
            byte g = ToColorByte(SliderG.Value);
            byte b = ToColorByte(SliderB.Value);
            string hex = ToHex(r, g, b);

            updatingControls = true;
            try
            {
                TxtHex.Text = hex;
                UpdateRgbPreview(r, g, b);
                SelectedHex = hex;
                SetHexValid(true);
            }
            finally
            {
                updatingControls = false;
            }
        }

        private void OnHexTextChanged(object sender, TextChangedEventArgs e)
        {
            if (updatingControls || TxtHex == null || SliderR == null || SliderG == null ||
                SliderB == null || BoxColorPreview == null) return;

            string normalized = TraySettings.NormalizeRgbHex(TxtHex.Text);
            byte r, g, b;
            if (normalized.Length == 0 || !TraySettings.TryParseRgbHex(normalized, out r, out g, out b))
            {
                // Keep the previous preview/sliders; just flag the input and block OK.
                SetHexValid(false);
                return;
            }

            updatingControls = true;
            try
            {
                SliderR.Value = r;
                SliderG.Value = g;
                SliderB.Value = b;
                UpdateRgbPreview(r, g, b);
                SelectedHex = normalized;
                SetHexValid(true);
            }
            finally
            {
                updatingControls = false;
            }
        }

        private void ApplyRgbHex(string hex, bool updateTextBox)
        {
            string normalized = TraySettings.NormalizeRgbHex(hex);
            byte r, g, b;
            if (normalized.Length == 0 || !TraySettings.TryParseRgbHex(normalized, out r, out g, out b)) return;

            updatingControls = true;
            try
            {
                if (SliderR != null) SliderR.Value = r;
                if (SliderG != null) SliderG.Value = g;
                if (SliderB != null) SliderB.Value = b;
                if (updateTextBox && TxtHex != null) TxtHex.Text = normalized;
                UpdateRgbPreview(r, g, b);
                SelectedHex = normalized;
                SetHexValid(true);
            }
            finally
            {
                updatingControls = false;
            }
        }

        private void UpdateRgbPreview(byte r, byte g, byte b)
        {
            if (TxtRgbR != null) TxtRgbR.Text = r.ToString(CultureInfo.InvariantCulture);
            if (TxtRgbG != null) TxtRgbG.Text = g.ToString(CultureInfo.InvariantCulture);
            if (TxtRgbB != null) TxtRgbB.Text = b.ToString(CultureInfo.InvariantCulture);
            if (BoxColorPreview != null) BoxColorPreview.Background = new SolidColorBrush(Color.FromRgb(r, g, b));
        }

        private void SetHexValid(bool valid)
        {
            hexValid = valid;
            if (TxtHexError != null) TxtHexError.Visibility = valid ? Visibility.Collapsed : Visibility.Visible;
            if (BtnOk != null) BtnOk.IsEnabled = valid;
        }

        /// <summary>True while the hex box holds a parseable color.</summary>
        public bool IsHexValid
        {
            get { return hexValid; }
        }

        private static byte ToColorByte(double value)
        {
            double rounded = Math.Round(value);
            if (rounded < 0) rounded = 0;
            if (rounded > 255) rounded = 255;
            return (byte)rounded;
        }

        private static string ToHex(byte r, byte g, byte b)
        {
            return "#" + r.ToString("X2", CultureInfo.InvariantCulture) +
                   g.ToString("X2", CultureInfo.InvariantCulture) +
                   b.ToString("X2", CultureInfo.InvariantCulture);
        }
    }
}
