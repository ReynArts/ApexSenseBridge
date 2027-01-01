using ApexSenseBridgeTray.Common;
using ApexSenseBridgeTray.Services;
using System;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Shapes;
using System.Windows.Threading;

namespace ApexSenseBridgeTray
{
    public partial class DockImportWindow : Window
    {
        private readonly DockAnimationSource source;
        private readonly DispatcherTimer timer = new DispatcherTimer();
        private readonly Ellipse[] dots = new Ellipse[DockPresetFrame.LedCount];
        private readonly BitmapSource[] images;
        private bool updating = true;
        private Point origin;
        private double startX, startY;
        private int Index => (int)FrameSlider.Value - 1;
        internal double OffsetX => Math.Round(PanX.Value * 10) / 1000;
        internal double OffsetY => Math.Round(PanY.Value * 10) / 1000;
        internal double Zoom => ScaleSlider.Value / 100;
        internal DockImageFilter Filter => new DockImageFilter(
            OriginalMode.IsChecked == true ? DockSampling.Original :
            MonoMode.IsChecked == true ? DockSampling.Monochrome : DockSampling.Matrix, (int)Shadow.Value);
        internal int DelayMs => (int)DelaySlider.Value;
        private DockAnimationSourceFrame Frame => source.Frames[Index];
        private const double SpanX = 15 * 26.0;
        private const double SpanY = 15 * 22.0;
        private const double CenterX = 228;
        private const double CenterY = 181;

        internal DockImportWindow(DockAnimationSource source, string presetName)
        {
            if (source.Frames.Count == 0) throw new System.IO.InvalidDataException(LocalizationManager.Get("Loc_DockPresetImportEmpty"));
            this.source = source;
            images = new BitmapSource[source.Frames.Count];
            InitializeComponent();
            FileInfo.Text = System.IO.Path.GetFileName(source.Path);
            if (source.Downsampled) FileInfo.Text += "   ·   " +
                LocalizationManager.Format("Loc_DockPresetImportedDownsampled", source.SourceFrameCount, source.Frames.Count);
            Dimensions.Text = source.SourceWidth + " × " + source.SourceHeight + " px";
            Destination.Text = LocalizationManager.Format("Loc_DockImportTarget", presetName);
            FrameSlider.Maximum = source.Frames.Count;
            FrameSlider.Value = 1;
            DelaySlider.Value = source.FrameDelayMs;
            Shadow.Value = DockImageFilter.Default.ShadowPercent;
            if (source.Frames.Count == 1)
            {
                Timeline.Visibility = Visibility.Collapsed;
                Height = Surface.Height = 646;
            }
            var work = SystemParameters.WorkArea;
            double scale = Math.Min(1.0, Math.Min((work.Width - 16) / Width, (work.Height - 16) / Height));
            Width *= scale;
            Height *= scale;

            int i = 0;
            var rows = DockAnimationImporter.RowLengths;
            for (int row = 0; row < rows.Length; row++)
            {
                for (int col = 0; col < rows[row]; col++)
                {
                    var dot = new Ellipse { Width = 17.2, Height = 17.2, IsHitTestVisible = false,
                        Stroke = new SolidColorBrush(Color.FromRgb(42, 54, 74)), StrokeThickness = 1 };
                    Canvas.SetLeft(dot, CenterX + (col - (rows[row] - 1) / 2.0) * SpanX / 15 - dot.Width / 2);
                    Canvas.SetTop(dot, CenterY + (row - 7.5) * SpanY / 15 - dot.Height / 2);
                    Stage.Children.Add(dot);
                    dots[i++] = dot;
                }
            }
            timer.Tick += OnTick;
            updating = false;
            OnDelay(null, null);
            ShowFrame();
        }

        internal bool IsAdjusting { get; private set; }
        private int brightnessPercent = 100;

        internal void RestoreSettings(DockPreset preset)
        {
            IsAdjusting = true;
            brightnessPercent = DockColorTools.BrightnessByteToPercent(preset.Brightness);
            DelaySlider.Value = preset.FrameDelayMs;
            updating = true;
            var filter = preset.SourceFilter;
            OriginalMode.IsChecked = filter.Mode == DockSampling.Original;
            MonoMode.IsChecked = filter.Mode == DockSampling.Monochrome;
            MatrixMode.IsChecked = filter.Mode == DockSampling.Matrix;
            Shadow.Value = filter.Mode == DockSampling.Original
                ? DockImageFilter.Default.ShadowPercent : filter.ShadowPercent;
            Place(preset.SourceOffsetX, preset.SourceOffsetY, preset.SourceZoom);
        }

        private void OnHeaderDrag(object sender, MouseButtonEventArgs e)
        {
            if (e.LeftButton == MouseButtonState.Pressed) DragMove();
        }

        private void OnLoaded(object sender, RoutedEventArgs e) { SetPlaying(source.Frames.Count > 1); }
        private void OnClosed(object sender, EventArgs e)
        {
            timer.Stop();
            timer.Tick -= OnTick;
        }
        private void OnCancel(object sender, RoutedEventArgs e) { DialogResult = false; }
        private void OnAccept(object sender, RoutedEventArgs e) { DialogResult = true; }

        private void OnKey(object sender, KeyEventArgs e)
        {
            if (e.Key == Key.Escape) DialogResult = false;
            else if (e.Key == Key.Space && source.Frames.Count > 1) SetPlaying(!timer.IsEnabled);
            else return;
            e.Handled = true;
        }

        private void SetPlaying(bool play)
        {
            timer.IsEnabled = play && source.Frames.Count > 1;
            Play.Content = LocalizationManager.Get(timer.IsEnabled ? "Loc_DockImportPause" : "Loc_DockPresetPlay");
        }

        private void OnPlay(object sender, RoutedEventArgs e) { SetPlaying(!timer.IsEnabled); }
        private void OnScrub(object sender, MouseButtonEventArgs e) { SetPlaying(false); }

        private void OnDelay(object sender, RoutedPropertyChangedEventArgs<double> e)
        {
            if (updating) return;
            DelayText.Text = DelayMs + " " + LocalizationManager.Get("Loc_DockPresetMs");
            timer.Interval = TimeSpan.FromMilliseconds(DelayMs);
        }

        private void OnTick(object sender, EventArgs e)
        {
            updating = true;
            FrameSlider.Value = (Index + 1) % source.Frames.Count + 1;
            updating = false;
            ShowFrame();
        }

        private void OnFrame(object sender, RoutedPropertyChangedEventArgs<double> e)
        {
            if (updating) return;
            SetPlaying(false);
            ShowFrame();
        }

        private void ShowFrame()
        {
            var frame = Frame;
            if (images[Index] == null)
            {
                images[Index] = BitmapSource.Create(frame.Width, frame.Height, 96, 96, PixelFormats.Bgra32,
                    null, frame.Bgra, frame.Width * 4);
                images[Index].Freeze();
            }
            Original.Source = Guide.Source = images[Index];
            FrameText.Text = (Index + 1) + " / " + source.Frames.Count;
            RefreshPreview();
        }

        private void ImageSize(out double width, out double height)
        {
            DockAnimationImporter.GetExtent(Frame.Width, Frame.Height, Zoom, out width, out height);
            width *= SpanX;
            height *= SpanY;
        }

        private void RefreshPreview()
        {
            double width, height;
            ImageSize(out width, out height);
            // Scale the guide via the render transform, keeping its layout inside
            // the canvas even for panoramic source files.
            Guide.Width = Frame.Width;
            Guide.Height = Frame.Height;
            Guide.RenderTransform = new ScaleTransform(width / Frame.Width, height / Frame.Height);
            Canvas.SetLeft(Guide, CenterX + (OffsetX - 0.5) * width);
            Canvas.SetTop(Guide, CenterY + (OffsetY - 0.5) * height);
            var filter = Filter;
            Shadow.IsEnabled = filter.Mode != DockSampling.Original;
            ShadowText.Text = Shadow.IsEnabled ? filter.ShadowPercent + "%" : "—";
            var result = DockAnimationImporter.RenderFrame(Frame, OffsetX, OffsetY, Zoom, filter);
            for (int i = 0; i < dots.Length; i++)
            {
                Color color = Color.FromRgb(27, 35, 50);
                if (result.IsPixelOn(i))
                {
                    byte r, g, b;
                    DockColorTools.PreviewColor(result.Rgb[i*3], result.Rgb[i*3+1], result.Rgb[i*3+2], brightnessPercent, out r, out g, out b);
                    color = Color.FromRgb(r, g, b);
                }
                dots[i].Fill = new SolidColorBrush(color);
            }
            ZoomText.Text = ScaleSlider.Value + "%";
            XText.Text = OffsetX.ToString("+0.#%;-0.#%;0%");
            YText.Text = OffsetY.ToString("+0.#%;-0.#%;0%");
        }

        private void OnOverlay(object sender, RoutedEventArgs e)
        {
            if (!updating) Guide.Visibility = Overlay.IsChecked == true ? Visibility.Visible : Visibility.Collapsed;
        }

        private void OnFilter(object sender, RoutedEventArgs e)
        {
            if (!updating) RefreshPreview();
        }

        private void OnChange(object sender, RoutedPropertyChangedEventArgs<double> e)
        {
            if (!updating) RefreshPreview();
        }

        private void Place(double x, double y, double zoom)
        {
            updating = true;
            PanX.Value = Math.Max(-100, Math.Min(100, Math.Round(x * 1000) / 10));
            PanY.Value = Math.Max(-100, Math.Min(100, Math.Round(y * 1000) / 10));
            ScaleSlider.Value = Math.Round(DockAnimationImporter.ClampZoom(zoom) * 100);
            updating = false;
            RefreshPreview();
        }

        private void OnCenter(object sender, RoutedEventArgs e) { Place(0, 0, Zoom); }
        private void OnCover(object sender, RoutedEventArgs e) { Place(0, 0, 1); }
        private void OnFit(object sender, RoutedEventArgs e)
        {
            // At row y the triangle has 18-y columns (14 at the narrowest
            // top corner). Fit a centred rectangle inside its lower edge.
            double aspect = (double)Frame.Width / Frame.Height;
            double height = Math.Min(15, 10.5 / (aspect + 0.5));
            double zoom = height * Math.Min(1, aspect) / 15;
            Place(0, 0, Math.Floor(zoom * 100) / 100);
        }

        private void OnZoom(object sender, RoutedEventArgs e)
        {
            Place(OffsetX, OffsetY, Zoom + (((Button)sender).Tag.ToString() == "1" ? 0.1 : -0.1));
        }

        private void OnWheel(object sender, MouseWheelEventArgs e)
        {
            var point = e.GetPosition(Stage);
            double width, height;
            ImageSize(out width, out height);
            double next = Math.Round(DockAnimationImporter.ClampZoom(Zoom * Math.Pow(1.12, e.Delta / 120.0)) * 100) / 100;
            double shift = Zoom / next - 1;
            Place(OffsetX + (point.X - CenterX) * shift / width,
                  OffsetY + (point.Y - CenterY) * shift / height, next);
            e.Handled = true;
        }

        private void OnPress(object sender, MouseButtonEventArgs e)
        {
            origin = e.GetPosition(Stage);
            startX = OffsetX;
            startY = OffsetY;
            Stage.CaptureMouse();
        }

        private void OnDrag(object sender, MouseEventArgs e)
        {
            if (!Stage.IsMouseCaptured || e.LeftButton != MouseButtonState.Pressed) return;
            var delta = e.GetPosition(Stage) - origin;
            double width, height;
            ImageSize(out width, out height);
            Place(startX + delta.X / width, startY + delta.Y / height, Zoom);
        }

        private void OnRelease(object sender, MouseButtonEventArgs e) { Stage.ReleaseMouseCapture(); }
    }
}
