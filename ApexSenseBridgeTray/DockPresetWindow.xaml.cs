using ApexSenseBridge.Common;
using ApexSenseBridgeTray.Common;
using ApexSenseBridgeTray.Services;
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Shapes;
using System.Windows.Threading;

namespace ApexSenseBridgeTray
{
    public partial class DockPresetWindow : Window
    {
        private const int LedCount = 162;
        private const double LedPitchX = 26.0;
        private const double LedPitchY = 22.0;
        private const double LedRadius = 8.6;
        private const double GridCenterX = 228.0;
        private const double GridTop = 16.0;

        private static readonly int[] RowLengths = DockAnimationImporter.RowLengths;
        private static readonly int[] RowFirstLed = BuildRowFirstLed();
        // Logical grid-step radius for brush/figure thickness 1..5.
        private static readonly double[] BrushRadii = { 0.0, 1.05, 1.55, 2.10, 2.70 };
        private static readonly string[] PaletteColors =
        {
            "#FFFFFF", "#CFEFFF", "#8FE1FF", "#5AC8FA", "#2F6BFF", "#7C4DFF", "#E056FD", "#FF3DDC",
            "#FF9EB8", "#FF4D8D", "#FF0000", "#FF5A5A", "#FF8A3D", "#FFB86B", "#FFD166", "#FFE9A8",
            "#B6FF6B", "#A0FF3D", "#4BE38A", "#2ED3C6", "#00E5FF", "#9AA7BD", "#5B6B85", "#3A4660"
        };

        private readonly double[] ledX = new double[LedCount];
        private readonly double[] ledY = new double[LedCount];
        private readonly int[] ledRow = new int[LedCount];
        private readonly Ellipse[] leds = new Ellipse[LedCount];
        private readonly List<ThumbnailRow> presetRows = new List<ThumbnailRow>();

        private DockPresetSet set;
        private DockPreset current;
        private int selectedPreset = -1;
        private int selectedFrame;
        private bool updatingUi;
        private bool dirty;
        private bool editorPaused;
        private bool closedCleanupDone;
        private byte brushR = 0x8F;
        private byte brushG = 0xE1;
        private byte brushB = 0xFF;
        private const int MaxGradientColors = 4;
        private readonly List<Color> gradientColors = new List<Color>
        {
            Color.FromRgb(0x8F, 0xE1, 0xFF), Color.FromRgb(0x9C, 0x62, 0xFF)
        };
        private int selectedGradientColor;
        private bool draggingGradient;
        private DockPresetFrame gradientDragFrame;
        private List<int> gradientDragTarget;
        private bool painting;
        private bool paintingErase;
        private int lastPaintedLed = -1;
        private bool replaceMode;
        private DockPresetFrame selectionFrame;
        private readonly HashSet<int> selectedLeds = new HashSet<int>();
        private DispatcherTimer playTimer;
        private bool playing;
        private int playFrame;
        private DockAnimationSource activeSource;
        private readonly Dictionary<int, DockAnimationSource> sourceCache =
            new Dictionary<int, DockAnimationSource>();
        private bool moveMode;
        private bool movingSource;
        private Point lastMovePoint;
        private int brushSize = 1;
        private PaintTool paintTool = PaintTool.Brush;
        private bool shapeDragging;
        private int shapeStartLed = -1;
        private int shapeCurrentLed = -1;
        private bool shapeErase;
        private byte[] shapeBaseRgb;
        private bool movePixelsDragging;
        private Point movePixelsStart;
        private int movePixelsStepX;
        private int movePixelsStepY;
        private int movePixelsFrameIndex = -1;
        private DockPresetFrame movePixelsFrame;
        private byte[] movePixelsBaseRgb;
        private PresetHistoryEntry movePixelsUndoEntry;
        private List<int> movePixelsLit;
        private int movePixelsMinY;
        private int movePixelsMaxY;
        private const int MoveStepIndexOffset = 15;
        private const int MoveStepRangeCount = 31;
        private readonly int[] movePixelsMinX = new int[MoveStepRangeCount];
        private readonly int[] movePixelsMaxX = new int[MoveStepRangeCount];
        private bool onionSkin;
        private readonly List<PresetHistoryEntry> undoHistory = new List<PresetHistoryEntry>();
        private readonly List<PresetHistoryEntry> redoHistory = new List<PresetHistoryEntry>();
        private const int UndoLimit = 40;
        private const int MaxBrushSize = 5;

        private enum PaintTool
        {
            Brush,
            Line,
            Rectangle,
            Ellipse,
            Move
        }

        private sealed class PresetHistoryEntry
        {
            public int SelectedFrame;
            public int Brightness;
            public int FrameDelayMs;
            public List<byte[]> Frames;
            public string SourcePath;
            public double OffsetX, OffsetY, Zoom;
            public DockImageFilter Filter;
        }

        private sealed class ThumbnailRow
        {
            public string Title { get; set; }
            public string Badge { get; set; }
            public string Number { get; set; }
            public DrawingImage Preview { get; } = new DrawingImage(new DrawingGroup());
        }

        // Draw the stored frame directly. Selection outlines, onion skin and
        // canvas effects belong to the editor only.
        private void DrawThumbnail(ThumbnailRow row, DockPreset preset, int index)
        {
            if (index >= preset.Frames.Count) return;
            var frame = preset.Frames[index];
            var brightness = DockColorTools.BrightnessByteToPercent(preset.Brightness);
            using (var dc = ((DrawingGroup)row.Preview.Drawing).Open())
            {
                dc.DrawRectangle(Brushes.Transparent, null, new Rect(0, 0, 456, 368));
                var off = new SolidColorBrush(Color.FromRgb(37, 52, 74));
                for (int i = 0; i < LedCount; ++i)
                {
                    var color = off;
                    if (frame.IsPixelOn(i))
                    {
                        byte r, g, b;
                        DockColorTools.PreviewColor(frame.Rgb[3*i], frame.Rgb[3*i+1], frame.Rgb[3*i+2],
                                                    brightness, out r, out g, out b);
                        color = new SolidColorBrush(Color.FromRgb(r, g, b));
                    }
                    dc.DrawEllipse(color, null, new Point(ledX[i], ledY[i]), 10.5, 10.5);
                }
            }
        }

        private readonly HashSet<int> pendingFrames = new HashSet<int>();

        private void QueueThumbnails(bool all = false)
        {
            if (current == null) return;
            bool queued = pendingFrames.Count > 0;
            if (all)
                for (int i = 0; i < current.Frames.Count; i++) pendingFrames.Add(i);
            else pendingFrames.Add(selectedFrame);
            if (queued) return;
            Dispatcher.BeginInvoke(DispatcherPriority.Background, new Action(() =>
            {
                if (current != null)
                {
                    foreach (var index in pendingFrames)
                    {
                        if (index >= 0 && index < LstFrames.Items.Count)
                            DrawThumbnail((ThumbnailRow)LstFrames.Items[index], current, index);
                    }
                    if (selectedPreset >= 0 && selectedPreset < presetRows.Count)
                        DrawThumbnail(presetRows[selectedPreset], current, 0);
                    if (!playing) UpdateLedCount(CurrentFrame);
                }
                pendingFrames.Clear();
            }));
        }

        private void UpdateLedCount(DockPresetFrame frame)
        {
            if (frame == null) return;
            int count = 0;
            for (int i = 0; i < LedCount; i++) if (frame.IsPixelOn(i)) count++;
            TxtLedCount.Text = count + " / " + LedCount + " LED";
        }

        private readonly double designWidth;
        private readonly double designHeight;

        public DockPresetWindow()
        {
            InitializeComponent();
            designWidth = Width;
            designHeight = Height;
            var work = SystemParameters.WorkArea;
            Width = Math.Min(designWidth, work.Width - 16);
            Height = Math.Min(designHeight, work.Height - 16);
            MinWidth = Math.Min(Width, designWidth * 0.75);
            MinHeight = Math.Min(Height, designHeight * 0.75);
        }

        [StructLayout(LayoutKind.Sequential)]
        private struct NativePoint
        {
            public int X, Y;
        }

        [StructLayout(LayoutKind.Sequential)]
        private struct MinMaxInfo
        {
            public NativePoint Reserved, MaxSize, MaxPosition, MinTrackSize, MaxTrackSize;
        }

        protected override void OnSourceInitialized(EventArgs e)
        {
            base.OnSourceInitialized(e);
            var source = PresentationSource.FromVisual(this) as HwndSource;
            if (source != null) source.AddHook(ApplyMaximizedWorkArea);
        }

        private IntPtr ApplyMaximizedWorkArea(IntPtr hwnd, int message, IntPtr wParam,
                                             IntPtr lParam, ref bool handled)
        {
            const int WM_GETMINMAXINFO = 0x0024;
            if (message != WM_GETMINMAXINFO || lParam == IntPtr.Zero) return IntPtr.Zero;

            var monitor = System.Windows.Forms.Screen.FromHandle(hwnd);
            var work = monitor.WorkingArea;
            var bounds = monitor.Bounds;
            var info = (MinMaxInfo)Marshal.PtrToStructure(lParam, typeof(MinMaxInfo));
            info.MaxPosition = new NativePoint { X = work.Left - bounds.Left, Y = work.Top - bounds.Top };
            info.MaxSize = new NativePoint { X = work.Width, Y = work.Height };
            // Handling this message also takes over the native minimum tracking size.
            var source = HwndSource.FromHwnd(hwnd);
            if (source != null && source.CompositionTarget != null)
            {
                var dpi = source.CompositionTarget.TransformToDevice;
                info.MinTrackSize.X = Math.Max(info.MinTrackSize.X, (int)Math.Ceiling(MinWidth * dpi.M11));
                info.MinTrackSize.Y = Math.Max(info.MinTrackSize.Y, (int)Math.Ceiling(MinHeight * dpi.M22));
            }
            Marshal.StructureToPtr(info, lParam, false);
            handled = true;
            return IntPtr.Zero;
        }

        private static string L(string key, string fallback)
        {
            try
            {
                var value = LocalizationManager.Get(key);
                if (!string.IsNullOrEmpty(value) && !string.Equals(value, key, StringComparison.Ordinal) &&
                    !value.StartsWith("Loc_", StringComparison.Ordinal)) return value;
            }
            catch { }
            return fallback;
        }

        private static string F(string key, string fallback, params object[] args)
        {
            try
            {
                var value = LocalizationManager.Format(key, args);
                if (!string.IsNullOrEmpty(value) && !value.StartsWith("Loc_", StringComparison.Ordinal)) return value;
            }
            catch { }
            try { return string.Format(fallback, args); } catch { return fallback; }
        }

        private void OnWindowLoaded(object sender, RoutedEventArgs e)
        {
            try
            {
                DockProfileSyncService.PauseForEditor();
                editorPaused = true;
                set = DockPresetStore.Load();
                BuildLedGrid();
                BuildPalette();
                playTimer = new DispatcherTimer();
                playTimer.Tick += OnPlayTick;
                UpdateBrushUi();
                RefreshPresetList();
                SelectPreset(0);
                TxtStatus.Text = L("Loc_DockPresetReady", "Select a preset to edit it.");
            }
            catch (Exception ex)
            {
                MessageBox.Show(this, ex.Message, L("Loc_DockPresetEditorTitle", "Charging dock presets"),
                                MessageBoxButton.OK, MessageBoxImage.Error);
                Close();
            }
        }

        private void OnWindowClosed(object sender, EventArgs e)
        {
            StopPlayback();
            ResumeEditor();
        }

        private void ResumeEditor()
        {
            if (!editorPaused || closedCleanupDone) return;
            closedCleanupDone = true;
            editorPaused = false;
            DockProfileSyncService.ResumeAfterEditor();
        }

        private void OnWindowClosing(object sender, System.ComponentModel.CancelEventArgs e)
        {
            StopPlayback();
            if (movePixelsDragging) CancelMovePixels(false);
            if (dirty)
            {
                var answer = MessageBox.Show(this,
                    L("Loc_DockPresetUnsavedQuestion", "Save the preset changes before closing?"),
                    L("Loc_DockPresetEditorTitle", "Charging dock presets"),
                    MessageBoxButton.YesNoCancel, MessageBoxImage.Question);
                if (answer == MessageBoxResult.Cancel) { e.Cancel = true; return; }
                if (answer == MessageBoxResult.Yes && !SavePresets(false)) { e.Cancel = true; return; }
            }
            ResumeEditor();
        }

        private void OnPreviewKeyDown(object sender, KeyEventArgs e)
        {
            if (e.Key == Key.Escape && BtnPick.IsChecked == true)
            {
                BtnPick.IsChecked = false;
                e.Handled = true;
            }
            else if (e.Key == Key.Escape)
            {
                // Escape cancels an unfinished Move-all drag instead of closing
                // the editor and its preview.
                if (movePixelsDragging) CancelMovePixels(true);
                else Close();
                e.Handled = true;
            }
            else if (e.Key == Key.S && (Keyboard.Modifiers & ModifierKeys.Control) == ModifierKeys.Control)
            {
                OnSaveClick(null, null);
                e.Handled = true;
            }
            else if (!(Keyboard.FocusedElement is TextBox) &&
                     (Keyboard.Modifiers & ModifierKeys.Control) == ModifierKeys.Control)
            {
                if (e.Key == Key.Z)
                {
                    if ((Keyboard.Modifiers & ModifierKeys.Shift) == ModifierKeys.Shift) OnRedo();
                    else OnUndo();
                    e.Handled = true;
                }
                else if (e.Key == Key.Y)
                {
                    OnRedo();
                    e.Handled = true;
                }
            }
        }

        private void OnEditorSizeChanged(object sender, SizeChangedEventArgs e)
        {
            // Shrink the controls on small screens. Extra space goes to the flexible grid cells.
            double scale = Math.Min(1, Math.Min(e.NewSize.Width / designWidth, e.NewSize.Height / designHeight));
            if (scale <= 0) return;
            EditorScale.ScaleX = EditorScale.ScaleY = scale;
        }

        private void OnMaximizeClick(object sender, RoutedEventArgs e)
        {
            WindowState = WindowState == WindowState.Maximized ? WindowState.Normal : WindowState.Maximized;
        }

        private void OnCloseClick(object sender, RoutedEventArgs e)
        {
            Close();
        }

        // ---------- LED matrix ----------

        private void BuildLedGrid()
        {
            LedCanvas.Children.Clear();
            int led = 0;
            for (int row = 0; row < RowLengths.Length; row++)
            {
                int length = RowLengths[row];
                for (int col = 0; col < length; col++)
                {
                    double x = GridCenterX + (col - (length - 1) / 2.0) * LedPitchX;
                    double y = GridTop + row * LedPitchY;
                    ledX[led] = x;
                    ledY[led] = y;
                    ledRow[led] = row;
                    var ellipse = new Ellipse
                    {
                        Width = LedRadius * 2,
                        Height = LedRadius * 2,
                        Fill = new SolidColorBrush(Color.FromRgb(0x1B, 0x23, 0x32)),
                        Stroke = new SolidColorBrush(Color.FromRgb(0x2A, 0x36, 0x4A)),
                        StrokeThickness = 1,
                        IsHitTestVisible = false
                    };
                    Canvas.SetLeft(ellipse, x - LedRadius);
                    Canvas.SetTop(ellipse, y - LedRadius);
                    LedCanvas.Children.Add(ellipse);
                    leds[led] = ellipse;
                    led++;
                }
            }
        }

        private static int[] BuildRowFirstLed()
        {
            var result = new int[RowLengths.Length];
            int led = 0;
            for (int row = 0; row < RowLengths.Length; row++)
            {
                result[row] = led;
                led += RowLengths[row];
            }
            return result;
        }

        private int LedAt(Point point)
        {
            int best = -1;
            double bestDistance = (LedRadius + 4.0) * (LedRadius + 4.0);
            for (int index = 0; index < LedCount; index++)
            {
                double dx = point.X - ledX[index];
                double dy = point.Y - ledY[index];
                double distance = dx * dx + dy * dy;
                if (distance <= bestDistance)
                {
                    bestDistance = distance;
                    best = index;
                }
            }
            return best;
        }

        private Color FrameColor(DockPresetFrame frame, int index)
        {
            if (index < 0 || index >= LedCount) return Color.FromRgb(0x1B, 0x23, 0x32);
            byte r = frame.Rgb[index * 3];
            byte g = frame.Rgb[index * 3 + 1];
            byte b = frame.Rgb[index * 3 + 2];
            int physicalBrightness = DockColorTools.BrightnessByteToPercent(
                current != null ? current.Brightness : DockColorTools.MaxBrightnessByte);
            if (r == 0 && g == 0 && b == 0)
            {
                // Onion skin: show the previous frame's lit LEDs as a dim ghost
                // where the current frame is dark.
                if (onionSkin && !playing && current != null && current.Frames.Count > 1 &&
                    selectedFrame > 0 && selectedFrame < current.Frames.Count &&
                    ReferenceEquals(frame, CurrentFrame))
                {
                    var previous = current.Frames[selectedFrame - 1];
                    if (previous != null)
                    {
                        byte pr = previous.Rgb[index * 3];
                        byte pg = previous.Rgb[index * 3 + 1];
                        byte pb = previous.Rgb[index * 3 + 2];
                        if (pr != 0 || pg != 0 || pb != 0)
                        {
                            byte gr, gg, gb;
                            DockColorTools.PreviewColor(pr, pg, pb,
                                Math.Max(1, (int)Math.Round(physicalBrightness * 0.08)),
                                out gr, out gg, out gb);
                            return Color.FromRgb(gr, gg, gb);
                        }
                    }
                }
                return Color.FromRgb(0x1B, 0x23, 0x32);
            }
            byte previewR, previewG, previewB;
            DockColorTools.PreviewColor(r, g, b, physicalBrightness,
                out previewR, out previewG, out previewB);
            return Color.FromRgb(previewR, previewG, previewB);
        }

        private bool IsSelectedLed(DockPresetFrame frame, int index)
        {
            return replaceMode && selectionFrame != null &&
                   ReferenceEquals(selectionFrame, frame) && selectedLeds.Contains(index);
        }

        private void ApplyLedVisual(int index, DockPresetFrame frame)
        {
            if (index < 0 || index >= LedCount || leds[index] == null || frame == null) return;
            bool selected = IsSelectedLed(frame, index);
            leds[index].Fill = new SolidColorBrush(FrameColor(frame, index));
            leds[index].Stroke = new SolidColorBrush(selected
                ? Color.FromRgb(0xFF, 0xD1, 0x66)
                : Color.FromRgb(0x2A, 0x36, 0x4A));
            leds[index].StrokeThickness = selected ? 2.4 : 1.0;
        }

        private void DrawFrame(DockPresetFrame frame)
        {
            if (frame == null) return;
            if (!ReferenceEquals(frame, selectionFrame))
            {
                selectedLeds.Clear();
                selectionFrame = frame;
                UpdateReplaceCount();
            }
            for (int index = 0; index < LedCount; index++)
            {
                ApplyLedVisual(index, frame);
            }
            UpdateLedCount(frame);
        }

        private void UpdateLed(int index, DockPresetFrame frame)
        {
            ApplyLedVisual(index, frame);
        }

        private DockPresetFrame CurrentFrame
        {
            get
            {
                if (current == null || current.Frames == null || current.Frames.Count == 0) return null;
                if (selectedFrame < 0 || selectedFrame >= current.Frames.Count) selectedFrame = 0;
                return current.Frames[selectedFrame];
            }
        }

        private void OnLedMouseDown(object sender, MouseButtonEventArgs e)
        {
            var frame = CurrentFrame;
            if (frame == null) return;
            StopPlayback();
            var position = e.GetPosition(LedCanvas);
            if (movePixelsDragging)
            {
                // A second button pressed during a move: right click cancels it,
                // any other button is ignored.
                if (e.ChangedButton == MouseButton.Right) CancelMovePixels(true);
                e.Handled = true;
                return;
            }
            if (BtnPick.IsChecked == true || (Keyboard.Modifiers & ModifierKeys.Alt) != 0)
            {
                if (e.ChangedButton == MouseButton.Right) BtnPick.IsChecked = false;
                else PickColor(LedAt(position));
                e.Handled = true;
                return;
            }
            if (paintTool == PaintTool.Move && !replaceMode)
            {
                // The Move tool works from anywhere on the canvas: no lit LED
                // has to be grabbed.
                if (e.ChangedButton == MouseButton.Left) BeginMovePixels(frame, position);
                e.Handled = true;
                return;
            }
            if (moveMode && activeSource != null && e.ChangedButton == MouseButton.Left)
            {
                movingSource = true;
                lastMovePoint = position;
                LedCanvas.CaptureMouse();
                e.Handled = true;
                return;
            }
            int led = LedAt(position);
            if (led < 0) return;
            if (replaceMode)
            {
                StopPlayback();
                ToggleColorGroup(led, frame, e.ChangedButton == MouseButton.Right);
                e.Handled = true;
                return;
            }
            if (paintTool != PaintTool.Brush)
            {
                BeginShape(led, frame, e.ChangedButton == MouseButton.Right);
                e.Handled = true;
                return;
            }
            PushUndo();
            // Painting makes the LED frames independent of the imported GIF.
            InvalidateSourceForCurrent();
            painting = true;
            paintingErase = e.ChangedButton == MouseButton.Right;
            lastPaintedLed = led;
            ApplyPaint(led, frame, paintingErase);
            LedCanvas.CaptureMouse();
            e.Handled = true;
        }

        private void OnLedMouseMove(object sender, MouseEventArgs e)
        {
            if (movingSource)
            {
                if (current == null || activeSource == null)
                {
                    movingSource = false;
                    return;
                }
                var position = e.GetPosition(LedCanvas);
                double dx = position.X - lastMovePoint.X;
                double dy = position.Y - lastMovePoint.Y;
                lastMovePoint = position;
                var sourceFrame = activeSource.Frames[Math.Min(selectedFrame, activeSource.Frames.Count - 1)];
                double width, height;
                DockAnimationImporter.GetExtent(sourceFrame.Width, sourceFrame.Height, current.SourceZoom, out width, out height);
                width *= LedPitchX * 15;
                height *= LedPitchY * 15;
                current.SourceOffsetX = Clamp(current.SourceOffsetX + dx / width, -1.0, 1.0);
                current.SourceOffsetY = Clamp(current.SourceOffsetY + dy / height, -1.0, 1.0);
                updatingUi = true;
                try
                {
                    SliderOffsetX.Value = Math.Round(current.SourceOffsetX * 100.0, 1);
                    SliderOffsetY.Value = Math.Round(current.SourceOffsetY * 100.0, 1);
                    TxtOffsetX.Text = FormatSignedPercent(current.SourceOffsetX);
                    TxtOffsetY.Text = FormatSignedPercent(current.SourceOffsetY);
                }
                finally { updatingUi = false; }
                RenderCurrentFromSource();
                MarkDirty();
                return;
            }
            if (movePixelsDragging)
            {
                UpdateMovePixelsPreview(e.GetPosition(LedCanvas));
                return;
            }
            if (shapeDragging)
            {
                var shapeFrame = CurrentFrame;
                if (shapeFrame == null) return;
                int shapeLed = LedAt(e.GetPosition(LedCanvas));
                if (shapeLed >= 0 && shapeLed != shapeCurrentLed)
                {
                    shapeCurrentLed = shapeLed;
                    ApplyShapePreview(shapeFrame, shapeLed);
                }
                return;
            }
            if (!painting) return;
            var frame = CurrentFrame;
            if (frame == null) return;
            int led = LedAt(e.GetPosition(LedCanvas));
            if (led >= 0 && led != lastPaintedLed)
            {
                lastPaintedLed = led;
                ApplyPaint(led, frame, paintingErase);
            }
        }

        private void OnLedMouseUp(object sender, MouseButtonEventArgs e)
        {
            if (movePixelsDragging)
            {
                if (e.ChangedButton == MouseButton.Right)
                {
                    CancelMovePixels(true);
                    return;
                }
                // Use the release position so a fast final movement still snaps
                // to the cell under the pointer.
                UpdateMovePixelsPreview(e.GetPosition(LedCanvas));
                CommitMovePixels();
                return;
            }
            if (movingSource)
            {
                movingSource = false;
                try { LedCanvas.ReleaseMouseCapture(); } catch { }
                return;
            }
            if (shapeDragging)
            {
                shapeDragging = false;
                shapeBaseRgb = null;
                shapeStartLed = -1;
                shapeCurrentLed = -1;
                try { LedCanvas.ReleaseMouseCapture(); } catch { }
                if (CurrentFrame != null) DrawFrame(CurrentFrame);
                MarkDirty();
                return;
            }
            if (!painting) return;
            painting = false;
            lastPaintedLed = -1;
            try { LedCanvas.ReleaseMouseCapture(); } catch { }
        }

        private void OnLedMouseLostCapture(object sender, MouseEventArgs e)
        {
            // Capture can be stolen (Alt+Tab, another window): restore the frame
            // instead of leaving a preview that was never committed.
            if (movePixelsDragging) CancelMovePixels(false);
        }

        private void ApplyPaint(int index, DockPresetFrame frame, bool erase)
        {
            InvalidateSourceForCurrent();
            byte sr = 0, sg = 0, sb = 0;
            if (!erase) GetStoredBrush(out sr, out sg, out sb);
            var indices = BrushIndices(index, brushSize);
            foreach (int led in indices)
            {
                frame.SetPixel(led, sr, sg, sb);
                UpdateLed(led, frame);
            }
            MarkDirty();
        }

        // ---------- Drawing tools: brush size, shapes, undo ----------

        private void GetStoredBrush(out byte r, out byte g, out byte b)
        {
            r = DockColorTools.SrgbToLinearByte(brushR);
            g = DockColorTools.SrgbToLinearByte(brushG);
            b = DockColorTools.SrgbToLinearByte(brushB);
        }

        private List<int> BrushIndices(int center, int size)
        {
            var result = new List<int>();
            if (center < 0 || center >= LedCount) return result;
            int clamped = Math.Max(1, Math.Min(MaxBrushSize, size));
            double radius = BrushRadii[clamped - 1];
            for (int index = 0; index < LedCount; index++)
            {
                double dx = (ledX[index] - ledX[center]) / LedPitchX;
                double dy = (ledY[index] - ledY[center]) / LedPitchY;
                if (dx * dx + dy * dy <= radius * radius + 0.001) result.Add(index);
            }
            return result;
        }

        private void OnBrushSizeChanged(object sender, RoutedPropertyChangedEventArgs<double> e)
        {
            brushSize = Math.Max(1, Math.Min(MaxBrushSize,
                SliderBrushSize != null ? (int)Math.Round(SliderBrushSize.Value) : 1));
            if (TxtBrushSize != null) TxtBrushSize.Text = brushSize.ToString();
        }

        private List<int> ShapeLedIndices(int startLed, int endLed, PaintTool tool, int size)
        {
            var result = new List<int>();
            if (startLed < 0 || startLed >= LedCount) return result;
            if (endLed < 0 || endLed >= LedCount) endLed = startLed;
            int clamped = Math.Max(1, Math.Min(MaxBrushSize, size));
            double radius = BrushRadii[clamped - 1];
            double pad = radius * LedPitchX * 0.48;
            double x1 = ledX[startLed], y1 = ledY[startLed];
            double x2 = ledX[endLed], y2 = ledY[endLed];
            if (tool == PaintTool.Line)
            {
                // At least one LED pitch wide so a 1-LED line never breaks on
                // diagonals; larger brush sizes thicken it.
                double half = LedPitchY * 0.55 + radius * LedPitchX * 0.42;
                double dx = x2 - x1, dy = y2 - y1;
                double lengthSq = dx * dx + dy * dy;
                for (int index = 0; index < LedCount; index++)
                {
                    double px = ledX[index], py = ledY[index];
                    double t = lengthSq <= 0.0001 ? 0.0 : ((px - x1) * dx + (py - y1) * dy) / lengthSq;
                    t = Math.Max(0.0, Math.Min(1.0, t));
                    double qx = x1 + dx * t, qy = y1 + dy * t;
                    double ddx = px - qx, ddy = py - qy;
                    if (ddx * ddx + ddy * ddy <= half * half) result.Add(index);
                }
                return result;
            }
            double minX = Math.Min(x1, x2) - pad;
            double maxX = Math.Max(x1, x2) + pad;
            double minY = Math.Min(y1, y2) - pad;
            double maxY = Math.Max(y1, y2) + pad;
            if (tool == PaintTool.Rectangle)
            {
                for (int index = 0; index < LedCount; index++)
                {
                    if (ledX[index] >= minX && ledX[index] <= maxX &&
                        ledY[index] >= minY && ledY[index] <= maxY)
                        result.Add(index);
                }
            }
            else
            {
                double cx = (minX + maxX) / 2.0, cy = (minY + maxY) / 2.0;
                double rx = Math.Max(LedPitchX * 0.55, (maxX - minX) / 2.0);
                double ry = Math.Max(LedPitchY * 0.55, (maxY - minY) / 2.0);
                for (int index = 0; index < LedCount; index++)
                {
                    double nx = (ledX[index] - cx) / rx;
                    double ny = (ledY[index] - cy) / ry;
                    if (nx * nx + ny * ny <= 1.0) result.Add(index);
                }
            }
            if (!result.Contains(startLed)) result.Add(startLed);
            return result;
        }

        private void BeginShape(int led, DockPresetFrame frame, bool erase)
        {
            if (frame == null) return;
            shapeDragging = true;
            shapeStartLed = led;
            shapeCurrentLed = led;
            shapeErase = erase;
            shapeBaseRgb = (byte[])frame.Rgb.Clone();
            painting = false;
            lastPaintedLed = -1;
            selectedLeds.Clear();
            selectionFrame = null;
            PushUndo();
            InvalidateSourceForCurrent();
            ApplyShapePreview(frame, led);
            try { LedCanvas.CaptureMouse(); } catch { }
        }

        private void ApplyShapePreview(DockPresetFrame frame, int targetLed)
        {
            if (frame == null || shapeBaseRgb == null || shapeBaseRgb.Length != frame.Rgb.Length) return;
            Array.Copy(shapeBaseRgb, frame.Rgb, shapeBaseRgb.Length);
            byte sr = 0, sg = 0, sb = 0;
            if (!shapeErase) GetStoredBrush(out sr, out sg, out sb);
            foreach (int index in ShapeLedIndices(shapeStartLed, targetLed, paintTool, brushSize))
                frame.SetPixel(index, sr, sg, sb);
            DrawFrame(frame);
        }

        // ---------- Move-all tool (current frame) ----------

        // The first grid cell is reached after 30 % of a pitch so a normal drag
        // starts moving right away; every following cell needs one full pitch.
        private static int SnapMoveSteps(double delta, double pitch)
        {
            double distance = Math.Abs(delta);
            double first = pitch * 0.3;
            if (distance < first) return 0;
            int steps = 1 + (int)((distance - first) / pitch);
            return delta > 0 ? steps : -steps;
        }

        private static double RowLeftX(int row)
        {
            return GridCenterX - (RowLengths[row] - 1) / 2.0 * LedPitchX;
        }

        // Maps a lit LED to the nearest LED cell in the row it lands on after a
        // (stepX, stepY) block shift. Ties resolve toward the larger column, so
        // every LED of a row moves by the same whole cell and the shape stays
        // rigid on the triangular grid. Returns false if that cell is outside
        // the 162-LED layout.
        private bool TryMoveTarget(int sourceLed, int stepX, int stepY, out int targetLed)
        {
            targetLed = -1;
            if (sourceLed < 0 || sourceLed >= LedCount) return false;
            int row = ledRow[sourceLed] + stepY;
            if (row < 0 || row >= RowLengths.Length) return false;
            double x = ledX[sourceLed] + stepX * LedPitchX;
            int col = (int)Math.Floor((x - RowLeftX(row)) / LedPitchX + 0.5);
            if (col < 0 || col >= RowLengths[row]) return false;
            targetLed = RowFirstLed[row] + col;
            return true;
        }

        private bool MoveStepValid(List<int> lit, int stepX, int stepY)
        {
            if (lit == null) return false;
            for (int i = 0; i < lit.Count; i++)
            {
                int target;
                if (!TryMoveTarget(lit[i], stepX, stepY, out target)) return false;
            }
            return true;
        }

        // For every row step that keeps the lit set inside the triangle, cache
        // the inclusive range of valid column steps. (0, 0) is always valid for
        // an arbitrary frame, so a move always has a safe fallback.
        private void PrepareMoveStepRanges(List<int> lit)
        {
            for (int i = 0; i < MoveStepRangeCount; i++)
            {
                movePixelsMinX[i] = 0;
                movePixelsMaxX[i] = -1;
            }
            movePixelsMinY = 0;
            movePixelsMaxY = 0;
            if (lit == null || lit.Count == 0) return;
            int minRow = RowLengths.Length - 1;
            int maxRow = 0;
            foreach (int index in lit)
            {
                int row = ledRow[index];
                if (row < minRow) minRow = row;
                if (row > maxRow) maxRow = row;
            }
            int lowY = -minRow;
            int highY = RowLengths.Length - 1 - maxRow;
            bool anyY = false;
            for (int stepY = lowY; stepY <= highY; stepY++)
            {
                int minX = 0, maxX = -1;
                for (int stepX = -16; stepX <= 16; stepX++)
                {
                    if (!MoveStepValid(lit, stepX, stepY)) continue;
                    if (maxX < minX) { minX = stepX; maxX = stepX; }
                    else
                    {
                        if (stepX < minX) minX = stepX;
                        if (stepX > maxX) maxX = stepX;
                    }
                }
                if (maxX < minX) continue;
                int slot = stepY + MoveStepIndexOffset;
                movePixelsMinX[slot] = minX;
                movePixelsMaxX[slot] = maxX;
                if (!anyY)
                {
                    movePixelsMinY = stepY;
                    movePixelsMaxY = stepY;
                    anyY = true;
                }
                else
                {
                    if (stepY < movePixelsMinY) movePixelsMinY = stepY;
                    if (stepY > movePixelsMaxY) movePixelsMaxY = stepY;
                }
            }
        }

        private void BeginMovePixels(DockPresetFrame frame, Point position)
        {
            if (frame == null || movePixelsDragging) return;
            var lit = new List<int>();
            for (int index = 0; index < LedCount; index++)
            {
                if (DockColorTools.IsLit(frame.Rgb[index * 3], frame.Rgb[index * 3 + 1], frame.Rgb[index * 3 + 2]))
                    lit.Add(index);
            }
            if (lit.Count == 0)
            {
                if (TxtStatus != null)
                    TxtStatus.Text = L("Loc_DockPresetMoveNoPixels", "No lit pixels to move.");
                return;
            }
            PrepareMoveStepRanges(lit);
            movePixelsDragging = true;
            movePixelsStart = position;
            movePixelsStepX = 0;
            movePixelsStepY = 0;
            movePixelsFrameIndex = selectedFrame;
            movePixelsFrame = frame;
            movePixelsLit = lit;
            movePixelsBaseRgb = (byte[])frame.Rgb.Clone();
            movePixelsUndoEntry = CaptureHistory();
            painting = false;
            lastPaintedLed = -1;
            selectedLeds.Clear();
            selectionFrame = null;
            try { LedCanvas.CaptureMouse(); } catch { }
            if (TxtStatus != null)
                TxtStatus.Text = L("Loc_DockPresetMoveHint",
                    "Drag anywhere on the canvas to move all lit pixels of this frame; snaps to the LED grid; right click cancels");
        }

        private void UpdateMovePixelsPreview(Point position)
        {
            if (!movePixelsDragging) return;
            var frame = CurrentFrame;
            if (frame == null || movePixelsBaseRgb == null || movePixelsLit == null ||
                !ReferenceEquals(frame, movePixelsFrame) || selectedFrame != movePixelsFrameIndex)
            {
                CancelMovePixels(false);
                return;
            }
            int wantX = SnapMoveSteps(position.X - movePixelsStart.X, LedPitchX);
            int wantY = SnapMoveSteps(position.Y - movePixelsStart.Y, LedPitchY);
            int stepY = wantY < movePixelsMinY ? movePixelsMinY : wantY > movePixelsMaxY ? movePixelsMaxY : wantY;
            // An irregular frame can leave gaps in the valid row steps; walk
            // back toward the unshifted row, which is always valid.
            int guard = 0;
            while (stepY != 0 && movePixelsMaxX[stepY + MoveStepIndexOffset] < 0 && guard++ < MoveStepRangeCount)
                stepY += stepY > 0 ? -1 : 1;
            int slot = stepY + MoveStepIndexOffset;
            int minX = movePixelsMinX[slot];
            int maxX = movePixelsMaxX[slot];
            int stepX;
            if (maxX < minX)
            {
                stepX = 0;
                stepY = 0;
            }
            else
            {
                stepX = wantX < minX ? minX : wantX > maxX ? maxX : wantX;
            }
            bool clamped = stepX != wantX || stepY != wantY;
            if (stepX != movePixelsStepX || stepY != movePixelsStepY)
            {
                movePixelsStepX = stepX;
                movePixelsStepY = stepY;
                ApplyMovePixelsPreview(frame, stepX, stepY);
            }
            if (TxtStatus != null)
            {
                TxtStatus.Text = clamped
                    ? L("Loc_DockPresetMoveClamped", "The move stops at the edge of the LED matrix.")
                    : L("Loc_DockPresetMoveHint",
                        "Drag anywhere on the canvas to move all lit pixels of this frame; snaps to the LED grid; right click cancels");
            }
        }

        private void ApplyMovePixelsPreview(DockPresetFrame frame, int stepX, int stepY)
        {
            if (frame == null || movePixelsBaseRgb == null || movePixelsLit == null ||
                movePixelsBaseRgb.Length != frame.Rgb.Length) return;
            if (stepX == 0 && stepY == 0)
            {
                Array.Copy(movePixelsBaseRgb, frame.Rgb, movePixelsBaseRgb.Length);
                DrawFrame(frame);
                return;
            }
            // The moved frame is rebuilt on a dark canvas: only the lit pixels
            // travel, so their old cells must not keep the original picture.
            Array.Clear(frame.Rgb, 0, frame.Rgb.Length);
            for (int i = 0; i < movePixelsLit.Count; i++)
            {
                int source = movePixelsLit[i];
                int target;
                if (!TryMoveTarget(source, stepX, stepY, out target)) continue;
                frame.SetPixel(target,
                    movePixelsBaseRgb[source * 3],
                    movePixelsBaseRgb[source * 3 + 1],
                    movePixelsBaseRgb[source * 3 + 2]);
            }
            DrawFrame(frame);
        }

        private void CommitMovePixels()
        {
            if (!movePixelsDragging) return;
            movePixelsDragging = false;
            try { LedCanvas.ReleaseMouseCapture(); } catch { }
            bool moved = movePixelsStepX != 0 || movePixelsStepY != 0;
            bool sameFrame = movePixelsFrame != null && ReferenceEquals(CurrentFrame, movePixelsFrame) &&
                             selectedFrame == movePixelsFrameIndex;
            if (!moved || !sameFrame)
            {
                // A plain click, or the frame changed mid-drag: restore the
                // original bytes and leave the undo history untouched.
                if (movePixelsFrame != null && movePixelsBaseRgb != null &&
                    movePixelsBaseRgb.Length == movePixelsFrame.Rgb.Length)
                    Array.Copy(movePixelsBaseRgb, movePixelsFrame.Rgb, movePixelsBaseRgb.Length);
                ResetMovePixelsState();
                if (CurrentFrame != null) DrawFrame(CurrentFrame);
                if (TxtStatus != null)
                    TxtStatus.Text = L("Loc_DockPresetMoveHint",
                        "Drag anywhere on the canvas to move all lit pixels of this frame; snaps to the LED grid; right click cancels");
                return;
            }
            if (movePixelsUndoEntry != null)
            {
                undoHistory.Add(movePixelsUndoEntry);
                if (undoHistory.Count > UndoLimit) undoHistory.RemoveAt(0);
                redoHistory.Clear();
                UpdateUndoUi();
            }
            ResetMovePixelsState();
            // A pixel edit detaches the current frame from its imported GIF,
            // exactly like painting: the source sliders must not overwrite it.
            InvalidateSourceForCurrent();
            UpdateCanvasCursor();
            MarkDirty();
            if (TxtStatus != null)
                TxtStatus.Text = L("Loc_DockPresetMoveDone", "Moved all lit pixels of the frame.");
        }

        private void CancelMovePixels(bool showStatus)
        {
            if (!movePixelsDragging) return;
            movePixelsDragging = false;
            try { LedCanvas.ReleaseMouseCapture(); } catch { }
            if (movePixelsFrame != null && movePixelsBaseRgb != null &&
                movePixelsBaseRgb.Length == movePixelsFrame.Rgb.Length)
                Array.Copy(movePixelsBaseRgb, movePixelsFrame.Rgb, movePixelsBaseRgb.Length);
            ResetMovePixelsState();
            if (CurrentFrame != null) DrawFrame(CurrentFrame);
            if (showStatus && TxtStatus != null)
                TxtStatus.Text = L("Loc_DockPresetMoveCancelled", "Move cancelled.");
        }

        private void ResetMovePixelsState()
        {
            movePixelsDragging = false;
            movePixelsStepX = 0;
            movePixelsStepY = 0;
            movePixelsFrameIndex = -1;
            movePixelsFrame = null;
            movePixelsBaseRgb = null;
            movePixelsUndoEntry = null;
            movePixelsLit = null;
            movePixelsMinY = 0;
            movePixelsMaxY = 0;
        }

        private void UpdateCanvasCursor()
        {
            if (LedCanvas == null) return;
            bool moving = moveMode || (!replaceMode && paintTool == PaintTool.Move);
            LedCanvas.Cursor = moving ? Cursors.SizeAll : Cursors.Cross;
        }

        private void OnToolChanged(object sender, RoutedEventArgs e)
        {
            if (updatingUi) return;
            var box = sender as System.Windows.Controls.Primitives.ToggleButton;
            if (box == null || box.IsChecked != true) return;
            if (BtnPick != null) BtnPick.IsChecked = false;
            PaintTool tool = paintTool;
            if (ReferenceEquals(box, BtnToolLine)) tool = PaintTool.Line;
            else if (ReferenceEquals(box, BtnToolRect)) tool = PaintTool.Rectangle;
            else if (ReferenceEquals(box, BtnToolEllipse)) tool = PaintTool.Ellipse;
            else if (ReferenceEquals(box, BtnToolMove)) tool = PaintTool.Move;
            else tool = PaintTool.Brush;
            if (tool != PaintTool.Brush && replaceMode && BtnReplaceColor != null)
                BtnReplaceColor.IsChecked = false;
            SelectPaintTool(tool);
        }

        private void OnToolUnchecked(object sender, RoutedEventArgs e)
        {
            if (updatingUi) return;
            bool anyChecked = (BtnToolBrush != null && BtnToolBrush.IsChecked == true) ||
                              (BtnToolLine != null && BtnToolLine.IsChecked == true) ||
                              (BtnToolRect != null && BtnToolRect.IsChecked == true) ||
                              (BtnToolEllipse != null && BtnToolEllipse.IsChecked == true) ||
                              (BtnToolMove != null && BtnToolMove.IsChecked == true);
            if (!anyChecked)
            {
                if (BtnPick != null) BtnPick.IsChecked = false;
                SelectPaintTool(paintTool);
            }
        }

        private void SelectPaintTool(PaintTool tool)
        {
            if (movePixelsDragging) CancelMovePixels(true);
            if (shapeDragging)
            {
                shapeDragging = false;
                shapeBaseRgb = null;
                try { LedCanvas.ReleaseMouseCapture(); } catch { }
                if (CurrentFrame != null) DrawFrame(CurrentFrame);
            }
            if (movingSource)
            {
                movingSource = false;
                try { LedCanvas.ReleaseMouseCapture(); } catch { }
            }
            paintTool = tool;
            updatingUi = true;
            try
            {
                if (BtnToolBrush != null) BtnToolBrush.IsChecked = tool == PaintTool.Brush;
                if (BtnToolLine != null) BtnToolLine.IsChecked = tool == PaintTool.Line;
                if (BtnToolRect != null) BtnToolRect.IsChecked = tool == PaintTool.Rectangle;
                if (BtnToolEllipse != null) BtnToolEllipse.IsChecked = tool == PaintTool.Ellipse;
                if (BtnToolMove != null) BtnToolMove.IsChecked = tool == PaintTool.Move;
            }
            finally { updatingUi = false; }
            if (tool == PaintTool.Move && moveMode)
            {
                // The Move tool shifts the pixels of the current frame; the GIF
                // source offset stays the separate «Move GIF» control.
                moveMode = false;
                movingSource = false;
                updatingUi = true;
                try { if (BtnMoveSource != null) BtnMoveSource.IsChecked = false; }
                finally { updatingUi = false; }
                UpdateSourceNote();
            }
            if (TxtPaintHint != null && !replaceMode)
            {
                TxtPaintHint.Text = tool == PaintTool.Brush
                    ? L("Loc_DockPresetPaintHint", "Left click paints, right click erases; drag to paint several LEDs")
                    : tool == PaintTool.Move
                        ? L("Loc_DockPresetMoveHint",
                            "Drag anywhere on the canvas to move all lit pixels of this frame; snaps to the LED grid; right click cancels")
                        : L("Loc_DockPresetShapeHint", "Drag on the canvas to draw the shape; right click draws it in black (erase)");
            }
            UpdateCanvasCursor();
        }

        private PresetHistoryEntry CaptureHistory()
        {
            if (current == null) return null;
            var entry = new PresetHistoryEntry
            {
                SelectedFrame = selectedFrame,
                SourcePath = current.SourcePath,
                OffsetX = current.SourceOffsetX,
                OffsetY = current.SourceOffsetY,
                Zoom = current.SourceZoom,
                Filter = current.SourceFilter,
                Brightness = current.Brightness,
                FrameDelayMs = current.FrameDelayMs,
                Frames = new List<byte[]>()
            };
            foreach (var frame in current.Frames)
                entry.Frames.Add((byte[])frame.Rgb.Clone());
            return entry;
        }

        private void PushUndo()
        {
            var entry = CaptureHistory();
            if (entry == null) return;
            undoHistory.Add(entry);
            if (undoHistory.Count > UndoLimit) undoHistory.RemoveAt(0);
            redoHistory.Clear();
            UpdateUndoUi();
        }

        private void ClearHistory()
        {
            undoHistory.Clear();
            redoHistory.Clear();
            UpdateUndoUi();
        }

        private void UpdateUndoUi()
        {
            if (BtnUndo != null) BtnUndo.IsEnabled = undoHistory.Count > 0;
            if (BtnRedo != null) BtnRedo.IsEnabled = redoHistory.Count > 0;
        }

        private void OnUndoClick(object sender, RoutedEventArgs e) { OnUndo(); }
        private void OnRedoClick(object sender, RoutedEventArgs e) { OnRedo(); }

        private void OnUndo()
        {
            if (movePixelsDragging) CancelMovePixels(true);
            if (undoHistory.Count == 0)
            {
                if (TxtStatus != null) TxtStatus.Text = L("Loc_DockPresetNothingToUndo", "Nothing to undo.");
                return;
            }
            StopPlayback();
            var previous = CaptureHistory();
            var entry = undoHistory[undoHistory.Count - 1];
            undoHistory.RemoveAt(undoHistory.Count - 1);
            if (previous != null) redoHistory.Add(previous);
            RestoreHistory(entry);
            TxtStatus.Text = L("Loc_DockPresetUndone", "Action undone.");
            UpdateUndoUi();
        }

        private void OnRedo()
        {
            if (movePixelsDragging) CancelMovePixels(true);
            if (redoHistory.Count == 0)
            {
                if (TxtStatus != null) TxtStatus.Text = L("Loc_DockPresetNothingToRedo", "Nothing to redo.");
                return;
            }
            StopPlayback();
            var next = CaptureHistory();
            var entry = redoHistory[redoHistory.Count - 1];
            redoHistory.RemoveAt(redoHistory.Count - 1);
            if (next != null) undoHistory.Add(next);
            RestoreHistory(entry);
            TxtStatus.Text = L("Loc_DockPresetRedone", "Action redone.");
            UpdateUndoUi();
        }

        private void RestoreHistory(PresetHistoryEntry entry)
        {
            if (entry == null || current == null) return;
            InvalidateSourceForCurrent();
            current.Frames.Clear();
            foreach (var rgb in entry.Frames)
                current.Frames.Add(new DockPresetFrame(rgb));
            if (current.Frames.Count == 0) current.Frames.Add(DockPresetStore.BlankFrame());
            current.Brightness = DockColorTools.BrightnessPercentToByte(
                DockColorTools.BrightnessByteToPercent(entry.Brightness));
            current.FrameDelayMs = Math.Max(DockPresetSet.MinFrameDelayMs,
                Math.Min(DockPresetSet.MaxFrameDelayMs, entry.FrameDelayMs));
            selectedFrame = Math.Max(0, Math.Min(entry.SelectedFrame, current.Frames.Count - 1));
            current.SourcePath = entry.SourcePath;
            current.SourceOffsetX = entry.OffsetX;
            current.SourceOffsetY = entry.OffsetY;
            current.SourceZoom = entry.Zoom;
            current.SourceFilter = entry.Filter;
            EnsureSourceForCurrent();
            UpdateSourceUi();
            updatingUi = true;
            try
            {
                int physical = DockColorTools.BrightnessByteToPercent(current.Brightness);
                SliderBrightness.Value = physical;
                TxtBrightness.Text = physical + "%";
                SliderDelay.Value = current.FrameDelayMs;
                TxtDelay.Text = current.FrameDelayMs + " " + L("Loc_DockPresetMs", "ms");
            }
            finally { updatingUi = false; }
            RefreshFrameList();
            SelectFrame(selectedFrame);
            MarkDirty();
        }

        // ---------- Replacing a colour group in the current frame ----------

        private void OnReplaceModeChanged(object sender, RoutedEventArgs e)
        {
            if (updatingUi) return;
            if (movePixelsDragging) CancelMovePixels(false);
            bool want = BtnReplaceColor != null && BtnReplaceColor.IsChecked == true;
            if (want && playing) StopPlayback();
            if (want) BtnPick.IsChecked = false;
            replaceMode = want;
            if (replaceMode && paintTool != PaintTool.Brush) SelectPaintTool(PaintTool.Brush);
            painting = false;
            lastPaintedLed = -1;
            try { LedCanvas.ReleaseMouseCapture(); } catch { }
            if (replaceMode && moveMode)
            {
                moveMode = false;
                movingSource = false;
                updatingUi = true;
                try { if (BtnMoveSource != null) BtnMoveSource.IsChecked = false; }
                finally { updatingUi = false; }
            }
            selectedLeds.Clear();
            selectionFrame = null;
            if (ReplacePanel != null)
                ReplacePanel.Visibility = replaceMode ? Visibility.Visible : Visibility.Collapsed;
            if (TxtPaintHint != null)
                TxtPaintHint.Text = replaceMode
                    ? L("Loc_DockPresetReplaceHint",
                        "Click selects a colour group; right click removes it.")
                    : L("Loc_DockPresetPaintHint", "Left click/drag paints, right click erases");
            UpdateCanvasCursor();
            UpdateReplaceCount();
            if (CurrentFrame != null) DrawFrame(CurrentFrame);
            if (replaceMode)
                TxtStatus.Text = L("Loc_DockPresetReplaceModeOn",
                    "Colour replacement: select a colour group on the canvas, then replace it with the brush colour.");
            else
                TxtStatus.Text = L("Loc_DockPresetReady", "Select a preset to edit it.");
        }

        private int ColorTolerance()
        {
            return SliderColorTolerance != null
                ? (int)Math.Max(0, Math.Min(64, Math.Round(SliderColorTolerance.Value)))
                : 16;
        }

        private void UpdateReplaceCount()
        {
            if (TxtReplaceCount == null) return;
            if (!replaceMode)
            {
                TxtReplaceCount.Text = string.Empty;
                return;
            }
            TxtReplaceCount.Text = selectedLeds.Count == 0
                ? L("Loc_DockPresetReplaceNone", "No colours selected")
                : F("Loc_DockPresetReplaceSelected", "Selected LEDs: {0}", selectedLeds.Count);
        }

        private void ToggleColorGroup(int led, DockPresetFrame frame, bool removeOnly)
        {
            if (frame == null || led < 0 || led >= LedCount) return;
            byte r = frame.Rgb[led * 3];
            byte g = frame.Rgb[led * 3 + 1];
            byte b = frame.Rgb[led * 3 + 2];
            int tolerance = ColorTolerance();
            var group = new List<int>();
            for (int index = 0; index < LedCount; index++)
            {
                if (DockColorTools.IsSameColorGroup(r, g, b,
                        frame.Rgb[index * 3], frame.Rgb[index * 3 + 1], frame.Rgb[index * 3 + 2],
                        tolerance))
                {
                    group.Add(index);
                }
            }
            if (selectionFrame == null || !ReferenceEquals(selectionFrame, frame))
            {
                selectedLeds.Clear();
                selectionFrame = frame;
            }
            bool allSelected = group.Count > 0 && group.All(index => selectedLeds.Contains(index));
            if (removeOnly || allSelected)
            {
                foreach (int index in group) selectedLeds.Remove(index);
            }
            else
            {
                foreach (int index in group) selectedLeds.Add(index);
            }
            foreach (int index in group) ApplyLedVisual(index, frame);
            UpdateReplaceCount();
        }

        private void OnColorToleranceChanged(object sender, RoutedPropertyChangedEventArgs<double> e)
        {
            if (TxtTolerance != null) TxtTolerance.Text = "\u00B1" + ColorTolerance();
        }

        private void OnSelectAllColoredClick(object sender, RoutedEventArgs e)
        {
            if (!replaceMode) return;
            var frame = CurrentFrame;
            if (frame == null) return;
            StopPlayback();
            selectedLeds.Clear();
            selectionFrame = frame;
            for (int index = 0; index < LedCount; index++)
            {
                if (DockColorTools.IsLit(frame.Rgb[index * 3], frame.Rgb[index * 3 + 1], frame.Rgb[index * 3 + 2]))
                    selectedLeds.Add(index);
            }
            DrawFrame(frame);
            UpdateReplaceCount();
        }

        private void OnClearColorSelectionClick(object sender, RoutedEventArgs e)
        {
            StopPlayback();
            selectedLeds.Clear();
            selectionFrame = null;
            if (CurrentFrame != null) DrawFrame(CurrentFrame);
            UpdateReplaceCount();
        }

        private void OnApplyColorReplaceClick(object sender, RoutedEventArgs e)
        {
            if (!replaceMode) return;
            var frame = CurrentFrame;
            if (frame == null) return;
            if (selectedLeds.Count == 0)
            {
                TxtStatus.Text = L("Loc_DockPresetReplaceSelectFirst",
                    "Select a colour group or use \"All lit\" first.");
                UpdateReplaceCount();
                return;
            }
            StopPlayback();
            int replaced = selectedLeds.Count;
            PushUndo();
            InvalidateSourceForCurrent();
            foreach (int index in selectedLeds)
            {
                frame.SetPixel(index, DockColorTools.SrgbToLinearByte(brushR),
                    DockColorTools.SrgbToLinearByte(brushG),
                    DockColorTools.SrgbToLinearByte(brushB));
            }
            selectedLeds.Clear();
            selectionFrame = null;
            DrawFrame(frame);
            MarkDirty();
            TxtStatus.Text = F("Loc_DockPresetReplaceDone", "Replaced LEDs: {0}", replaced);
            UpdateReplaceCount();
        }

        // ---------- Color brush ----------

        private void BuildPalette()
        {
            foreach (var hex in PaletteColors)
            {
                Color color;
                if (!TryParseHex(hex, out color)) continue;
                var button = new Button
                {
                    Style = (Style)FindResource("DockSwatchButton"),
                    Background = new SolidColorBrush(color),
                    Tag = hex,
                    ToolTip = string.Format("RGB {0}, {1}, {2}", color.R, color.G, color.B)
                };
                button.Click += OnPaletteClick;
                PalettePanel.Children.Add(button);
            }
        }

        private static bool TryParseHex(string text, out Color color)
        {
            color = Colors.Black;
            if (text == null) return false;
            string value = text.Trim();
            if (value.StartsWith("#", StringComparison.Ordinal)) value = value.Substring(1);
            if (value.Length != 6) return false;
            try
            {
                byte r = Convert.ToByte(value.Substring(0, 2), 16);
                byte g = Convert.ToByte(value.Substring(2, 2), 16);
                byte b = Convert.ToByte(value.Substring(4, 2), 16);
                color = Color.FromRgb(r, g, b);
                return true;
            }
            catch { return false; }
        }

        private void OnPickChecked(object sender, RoutedEventArgs e)
        {
            StopPlayback();
            if (movePixelsDragging) CancelMovePixels(false);
        }

        private void PickColor(int index)
        {
            var frame = CurrentFrame;
            if (frame == null || index < 0 || index >= LedCount || !frame.IsPixelOn(index)) return;
            // Do not sample the brightness-adjusted preview, or painting with
            // this color would apply the brightness a second time.
            SetBrush(DockColorTools.LinearToSrgbByte(frame.Rgb[3*index]),
                     DockColorTools.LinearToSrgbByte(frame.Rgb[3*index+1]),
                     DockColorTools.LinearToSrgbByte(frame.Rgb[3*index+2]));
            BtnPick.IsChecked = false;
        }

        private string BrushHex => string.Format("#{0:X2}{1:X2}{2:X2}", brushR, brushG, brushB);
        private bool editingHex;

        private void OnHexChanged(object sender, TextChangedEventArgs e)
        {
            if (updatingUi) return;
            Color color;
            if (!TryParseHex(TxtHex.Text, out color)) return;
            editingHex = true;
            try { SetBrush(color.R, color.G, color.B); }
            finally { editingHex = false; }
        }

        private void OnHexLostFocus(object sender, RoutedEventArgs e)
        {
            TxtHex.Text = BrushHex;
        }

        private void OnHexKey(object sender, KeyEventArgs e)
        {
            if (e.Key != Key.Enter) return;
            TxtHex.Text = BrushHex;
            TxtHex.SelectAll();
            e.Handled = true;
        }

        private void RefreshSwatch()
        {
            if (!editingHex) TxtHex.Text = BrushHex;
            var brushColor = Color.FromRgb(brushR, brushG, brushB);
            BrushSwatch.Background = new SolidColorBrush(brushColor);
            gradientColors[selectedGradientColor] = brushColor;
            RefreshGradientColors();
            RefreshGradientPreview();
            foreach (Button button in PalettePanel.Children)
            {
                bool active = (string)button.Tag == BrushHex;
                button.BorderThickness = new Thickness(active ? 2 : 1);
                button.BorderBrush = active ? Brushes.White : new SolidColorBrush(Color.FromArgb(48, 255, 255, 255));
            }
        }

        private void OnPaletteClick(object sender, RoutedEventArgs e)
        {
            var button = sender as Button;
            if (button == null) return;
            Color color;
            if (!TryParseHex(button.Tag as string, out color)) return;
            SetBrush(color.R, color.G, color.B);
        }

        private void SetBrush(byte r, byte g, byte b)
        {
            brushR = r;
            brushG = g;
            brushB = b;
            UpdateBrushUi();
        }

        private void UpdateBrushUi()
        {
            updatingUi = true;
            try
            {
                SliderR.Value = brushR;
                SliderG.Value = brushG;
                SliderB.Value = brushB;
                TxtR.Text = brushR.ToString();
                TxtG.Text = brushG.ToString();
                TxtB.Text = brushB.ToString();
                RefreshSwatch();
            }
            finally { updatingUi = false; }
        }

        private void OnBrushComponentChanged(object sender, RoutedPropertyChangedEventArgs<double> e)
        {
            if (updatingUi) return;
            brushR = (byte)Math.Max(0, Math.Min(255, (int)Math.Round(SliderR.Value)));
            brushG = (byte)Math.Max(0, Math.Min(255, (int)Math.Round(SliderG.Value)));
            brushB = (byte)Math.Max(0, Math.Min(255, (int)Math.Round(SliderB.Value)));
            updatingUi = true;
            try
            {
                TxtR.Text = brushR.ToString();
                TxtG.Text = brushG.ToString();
                TxtB.Text = brushB.ToString();
                RefreshSwatch();
            }
            finally { updatingUi = false; }
        }

        private void OnRgbTextChanged(object sender, TextChangedEventArgs e)
        {
            if (updatingUi) return;
            var box = sender as TextBox;
            if (box == null) return;
            string tag = box.Tag as string;
            if (!int.TryParse((box.Text ?? string.Empty).Trim(), out int value) ||
                value < 0 || value > 255)
            {
                return;
            }
            if (tag == "R") brushR = (byte)value;
            else if (tag == "G") brushG = (byte)value;
            else if (tag == "B") brushB = (byte)value;
            else return;
            updatingUi = true;
            try
            {
                SliderR.Value = brushR;
                SliderG.Value = brushG;
                SliderB.Value = brushB;
                if (tag != "R") TxtR.Text = brushR.ToString();
                if (tag != "G") TxtG.Text = brushG.ToString();
                if (tag != "B") TxtB.Text = brushB.ToString();
                RefreshSwatch();
            }
            finally { updatingUi = false; }
        }

        private void OnRgbLostFocus(object sender, RoutedEventArgs e)
        {
            if (TxtR == null || TxtG == null || TxtB == null) return;
            updatingUi = true;
            try
            {
                TxtR.Text = brushR.ToString();
                TxtG.Text = brushG.ToString();
                TxtB.Text = brushB.ToString();
            }
            finally { updatingUi = false; }
        }

        // ---------- Frame actions ----------

        private void RefreshGradientColors()
        {
            var buttons = GradientColorsPanel.Children;
            while (buttons.Count > gradientColors.Count) buttons.RemoveAt(buttons.Count - 1);
            while (buttons.Count < gradientColors.Count)
            {
                int index = buttons.Count;
                var button = new Button
                {
                    Style = (Style)FindResource("DockButton"),
                    ContentTemplate = (DataTemplate)FindResource("GradientColorTemplate"),
                    Padding = new Thickness(0),
                    Margin = new Thickness(2, 0, 2, 0),
                    ToolTip = L("Loc_DockPresetGradientEdit", "Select a color, then edit it in the palette above.")
                };
                button.Click += (s, e) => SelectGradientColor(index);
                buttons.Add(button);
            }
            string label = L("Loc_DockPresetGradientColor", "Gradient · color {0}");
            for (int i = 0; i < buttons.Count; i++)
            {
                var button = (Button)buttons[i];
                var color = gradientColors[i];
                button.Content = new { Number = i + 1, Swatch = new SolidColorBrush(color) };
                button.BorderBrush = i == selectedGradientColor ? Brushes.White : Brushes.Transparent;
                button.BorderThickness = new Thickness(2);
                System.Windows.Automation.AutomationProperties.SetName(button,
                    string.Format(label, i + 1) + " " + color.ToString());
            }
            TxtGradientColor.Text = string.Format(label, selectedGradientColor + 1);
            TxtGradientCount.Text = gradientColors.Count + "/" + MaxGradientColors;
            BtnAddGradientColor.IsEnabled = gradientColors.Count < MaxGradientColors;
            BtnRemoveGradientColor.IsEnabled = gradientColors.Count > 2;
        }

        private void SelectGradientColor(int index)
        {
            selectedGradientColor = index;
            var color = gradientColors[index];
            SetBrush(color.R, color.G, color.B);
        }

        private void OnAddGradientColor(object sender, RoutedEventArgs e)
        {
            if (gradientColors.Count >= MaxGradientColors) return;
            var choices = new[] { Color.FromRgb(255, 77, 141), Color.FromRgb(255, 209, 102),
                                  Color.FromRgb(75, 227, 138), Color.FromRgb(90, 200, 250) };
            gradientColors.Add(choices.First(c => !gradientColors.Contains(c)));
            SelectGradientColor(gradientColors.Count - 1);
        }

        private void OnRemoveGradientColor(object sender, RoutedEventArgs e)
        {
            if (gradientColors.Count <= 2) return;
            gradientColors.RemoveAt(selectedGradientColor);
            SelectGradientColor(Math.Min(selectedGradientColor, gradientColors.Count - 1));
        }

        private void OnSwapColorsClick(object sender, RoutedEventArgs e)
        {
            gradientColors.Reverse();
            SelectGradientColor(selectedGradientColor);
        }

        private void OnGradientAngleChanged(object sender, RoutedPropertyChangedEventArgs<double> e)
        {
            RefreshGradientPreview();
            PaintGradient(SliderGradientAngle.Value, true);
        }

        private void OnGradientDragStarted(object sender, System.Windows.Controls.Primitives.DragStartedEventArgs e)
        {
            draggingGradient = true;
        }

        private void OnGradientDragCompleted(object sender, System.Windows.Controls.Primitives.DragCompletedEventArgs e)
        {
            draggingGradient = false;
            gradientDragFrame = null;
            gradientDragTarget = null;
        }

        private void RefreshGradientPreview()
        {
            var direction = GradientDirection(SliderGradientAngle.Value);
            double width = GradientSwatch.Width, height = GradientSwatch.Height;
            var center = new Point(width / 2, height / 2);
            var extent = direction * ((width * Math.Abs(direction.X) + height * Math.Abs(direction.Y)) / 2);
            var preview = new LinearGradientBrush
            {
                StartPoint = center - extent, EndPoint = center + extent, MappingMode = BrushMappingMode.Absolute
            };
            for (int i = 0; i < gradientColors.Count; i++)
                preview.GradientStops.Add(new GradientStop(gradientColors[i], (double)i / (gradientColors.Count - 1)));
            GradientSwatch.Background = preview;
        }

        private static Vector GradientDirection(double degrees)
        {
            // Keep cardinal directions exact even for a single row or column.
            double radians = degrees * Math.PI / 180;
            return new Vector(Math.Round(Math.Cos(radians), 12), Math.Round(Math.Sin(radians), 12));
        }

        private void OnGradientClick(object sender, RoutedEventArgs e)
        {
            ApplyGradient((Keyboard.Modifiers & ModifierKeys.Shift) != 0);
        }

        private void ApplyGradient(bool vertical)
        {
            PaintGradient(vertical ? 90 : SliderGradientAngle.Value, false);
        }

        private void PaintGradient(double angle, bool live)
        {
            if (movePixelsDragging) CancelMovePixels(false);
            StopPlayback();
            var frame = CurrentFrame;
            if (frame == null) return;
            // Freeze the mask for a drag, even when a black endpoint turns LEDs off.
            var target = live && frame == gradientDragFrame ? gradientDragTarget : null;
            if (target == null)
            {
                bool selection = replaceMode && selectedLeds.Count != 0 && frame == selectionFrame;
                target = Enumerable.Range(0, LedCount)
                    .Where(i => selection ? selectedLeds.Contains(i) : frame.IsPixelOn(i)).ToList();
                if (target.Count == 0) target.AddRange(Enumerable.Range(0, LedCount));
                PushUndo();
                InvalidateSourceForCurrent();
                if (live && draggingGradient)
                {
                    gradientDragFrame = frame;
                    gradientDragTarget = target;
                }
            }

            // Project the staggered LED positions onto the chosen direction, then fit to the artwork.
            var direction = GradientDirection(angle);
            Func<int, double> project = i => ledX[i] * direction.X + ledY[i] * direction.Y;
            double start = target.Min(project);
            double span = target.Max(project) - start;
            foreach (int i in target)
            {
                double position = span > 0 ? (project(i) - start) / span * (gradientColors.Count - 1) : 0;
                int segment = Math.Min((int)position, gradientColors.Count - 2);
                double t = position - segment;
                Color from = gradientColors[segment], to = gradientColors[segment + 1];
                frame.SetPixel(i, GradientChannel(from.R, to.R, t),
                    GradientChannel(from.G, to.G, t), GradientChannel(from.B, to.B, t));
            }
            if (!live)
            {
                selectedLeds.Clear();
                selectionFrame = null;
            }
            DrawFrame(frame);
            MarkDirty();
        }

        private static byte GradientChannel(byte from, byte to, double t)
        {
            return DockColorTools.SrgbToLinearByte((byte)Math.Round(from + (to - from) * t));
        }

        private void OnFlipClick(object sender, RoutedEventArgs e)
        {
            if (movePixelsDragging) CancelMovePixels(false);
            if (CurrentFrame == null) return;
            StopPlayback();
            PushUndo();
            InvalidateSourceForCurrent();
            selectedLeds.Clear();
            var frame = CurrentFrame;
            for (int row = 0; row < RowLengths.Length; row++)
            {
                int first = RowFirstLed[row];
                for (int col = 0; col < RowLengths[row] / 2; col++)
                {
                    int left = (first + col) * 3;
                    int right = (first + RowLengths[row] - 1 - col) * 3;
                    for (int channel = 0; channel < 3; channel++)
                    {
                        byte temp = frame.Rgb[left + channel];
                        frame.Rgb[left + channel] = frame.Rgb[right + channel];
                        frame.Rgb[right + channel] = temp;
                    }
                }
            }
            DrawFrame(frame);
            MarkDirty();
        }

        private void OnFillFrameClick(object sender, RoutedEventArgs e)
        {
            if (movePixelsDragging) CancelMovePixels(false);
            var frame = CurrentFrame;
            if (frame == null) return;
            StopPlayback();
            PushUndo();
            InvalidateSourceForCurrent();
            selectedLeds.Clear();
            selectionFrame = null;
            for (int index = 0; index < LedCount; index++)
            {
                frame.SetPixel(index, DockColorTools.SrgbToLinearByte(brushR),
                    DockColorTools.SrgbToLinearByte(brushG),
                    DockColorTools.SrgbToLinearByte(brushB));
            }
            DrawFrame(frame);
            MarkDirty();
        }

        private void OnClearFrameClick(object sender, RoutedEventArgs e)
        {
            if (movePixelsDragging) CancelMovePixels(false);
            var frame = CurrentFrame;
            if (frame == null) return;
            StopPlayback();
            PushUndo();
            InvalidateSourceForCurrent();
            selectedLeds.Clear();
            selectionFrame = null;
            for (int index = 0; index < LedCount; index++) frame.SetPixel(index, 0, 0, 0);
            DrawFrame(frame);
            MarkDirty();
        }

        private void OnInsertDigitClick(object sender, RoutedEventArgs e)
        {
            if (movePixelsDragging) CancelMovePixels(false);
            var frame = CurrentFrame;
            var button = sender as Button;
            if (frame == null || button == null) return;
            int digit;
            if (!int.TryParse(button.Tag as string, out digit)) return;
            StopPlayback();
            PushUndo();
            InvalidateSourceForCurrent();
            selectedLeds.Clear();
            selectionFrame = null;
            var rendered = DockPresetStore.RenderDigitFrame(digit);
            Array.Copy(rendered.Rgb, frame.Rgb, DockPresetFrame.RgbLength);
            DrawFrame(frame);
            MarkDirty();
        }

        private void OnInsertOffClick(object sender, RoutedEventArgs e)
        {
            if (movePixelsDragging) CancelMovePixels(false);
            var frame = CurrentFrame;
            if (frame == null) return;
            StopPlayback();
            PushUndo();
            InvalidateSourceForCurrent();
            selectedLeds.Clear();
            selectionFrame = null;
            var rendered = DockPresetStore.RenderOffFrame();
            Array.Copy(rendered.Rgb, frame.Rgb, DockPresetFrame.RgbLength);
            DrawFrame(frame);
            MarkDirty();
        }

        private void OnBrightnessChanged(object sender, RoutedPropertyChangedEventArgs<double> e)
        {
            if (updatingUi || current == null) return;
            // The slider is physical brightness: 100 % is the dock's maximum,
            // stored as the protocol byte 60.
            int physical = (int)Math.Max(1, Math.Min(100, Math.Round(SliderBrightness.Value)));
            current.Brightness = DockColorTools.BrightnessPercentToByte(physical);
            TxtBrightness.Text = physical + "%";
            QueueThumbnails(true);
            if (CurrentFrame != null) DrawFrame(CurrentFrame);
            MarkDirty();
        }

        // ---------- Preset list ----------

        private string SlotBadge(int presetIndex)
        {
            var slots = new List<string>();
            if (set != null && set.SlotMap != null)
            {
                for (int slot = 0; slot < set.SlotMap.Length; slot++)
                {
                    if (set.SlotMap[slot] == presetIndex) slots.Add(SlotLabel(slot + 1));
                }
            }
            string slotText;
            if (slots.Count == 0) slotText = L("Loc_DockPresetBadgeNone", "not assigned");
            else if (slots.Count == 1 && slots[0] == SlotLabel(DockPresetSet.OffSlot))
                slotText = slots[0];
            else slotText = F("Loc_DockPresetBadgeSlot", "profile {0}", string.Join(", ", slots));
            bool standard = presetIndex < DockPresetSet.StandardCount;
            return (standard ? L("Loc_DockPresetBadgeStandard", "standard")
                             : L("Loc_DockPresetBadgeCustom", "custom")) + " · " + slotText;
        }

        private string SlotLabel(int slot)
        {
            return slot == DockPresetSet.OffSlot
                ? L("Loc_DockPresetSlotOff", "Off")
                : slot.ToString();
        }

        private void RefreshPresetList()
        {
            if (set == null) return;
            presetRows.Clear();
            for (int index = 0; index < set.Presets.Count; index++)
            {
                var preset = set.Presets[index];
                presetRows.Add(new ThumbnailRow
                {
                    Title = preset.Name,
                    Badge = SlotBadge(index)
                });
                DrawThumbnail(presetRows[index], preset, 0);
            }
            updatingUi = true;
            try
            {
                LstPresets.ItemsSource = null;
                LstPresets.ItemsSource = presetRows;
                if (selectedPreset >= 0 && selectedPreset < presetRows.Count)
                    LstPresets.SelectedIndex = selectedPreset;
            }
            finally { updatingUi = false; }
            TxtPresetCount.Text = F("Loc_DockPresetCount", "{0} / {1}", set.Presets.Count, DockPresetSet.MaxPresets);
        }

        private void OnPresetSelectionChanged(object sender, SelectionChangedEventArgs e)
        {
            if (updatingUi) return;
            int index = LstPresets.SelectedIndex;
            if (index < 0 || index == selectedPreset || set == null || index >= set.Presets.Count) return;
            SelectPreset(index);
        }

        private void SelectPreset(int index)
        {
            if (set == null || index < 0 || index >= set.Presets.Count) return;
            StopPlayback();
            if (movePixelsDragging) CancelMovePixels(false);
            if (index != selectedPreset) ClearHistory();
            movingSource = false;
            try { LedCanvas.ReleaseMouseCapture(); } catch { }
            selectedPreset = index;
            current = set.Presets[index];
            selectedFrame = 0;
            moveMode = false;
            EnsureSourceForCurrent();
            updatingUi = true;
            try
            {
                LstPresets.SelectedIndex = index;
                LstPresets.ScrollIntoView(LstPresets.SelectedItem);
                TxtPresetName.Text = current.Name;
                int physicalBrightness = DockColorTools.BrightnessByteToPercent(current.Brightness);
                current.Brightness = DockColorTools.BrightnessPercentToByte(physicalBrightness);
                SliderBrightness.Value = physicalBrightness;
                TxtBrightness.Text = physicalBrightness + "%";
                SliderDelay.Value = current.FrameDelayMs;
                TxtDelay.Text = current.FrameDelayMs + " " + L("Loc_DockPresetMs", "ms");
                bool custom = index >= DockPresetSet.StandardCount;
                BtnDeletePreset.IsEnabled = custom;
                BtnAddFrame.IsEnabled = true;
                SliderDelay.IsEnabled = true;
                BtnImportAnimation.IsEnabled = true;
                BtnMoveSource.IsChecked = false;
                UpdateSlotRadios();
                RefreshFrameList();
                UpdateSourceUi();
            }
            finally { updatingUi = false; }
            SelectFrame(0);
        }

        private void OnPresetNameChanged(object sender, TextChangedEventArgs e)
        {
            if (updatingUi || current == null) return;
            current.Name = TxtPresetName.Text ?? string.Empty;
            if (selectedPreset >= 0 && selectedPreset < presetRows.Count)
            {
                presetRows[selectedPreset].Title = string.IsNullOrWhiteSpace(current.Name)
                    ? L("Loc_DockPresetUnnamed", "(no name)") : current.Name;
                LstPresets.Items.Refresh();
            }
            MarkDirty();
        }

        private System.Windows.Controls.Primitives.ToggleButton[] SlotButtons =>
            new[] { RbSlot1, RbSlot2, RbSlot3, RbSlot4, RbSlotOff };

        private void UpdateSlotRadios()
        {
            var slots = SlotButtons;
            for (int i = 0; i < slots.Length; ++i)
                slots[i].IsChecked = selectedPreset >= 0 && set.SlotMap[i] == selectedPreset;
            bool unassigned = !slots.Any(button => button.IsChecked == true);
            RbSlotNone.IsChecked = unassigned;
            RbSlotNone.SetResourceReference(ContentControl.ContentProperty, unassigned
                ? "Loc_DockPresetUnassigned" : "Loc_DockPresetUnassignAll");
        }

        private void OnSlotRadioChecked(object sender, RoutedEventArgs e)
        {
            if (updatingUi || set == null || selectedPreset < 0) return;
            var slots = SlotButtons;
            for (int i = 0; i < slots.Length; ++i)
            {
                if (sender == slots[i])
                    set.SlotMap[i] = slots[i].IsChecked == true ? selectedPreset : -1;
                else if (sender == RbSlotNone && set.SlotMap[i] == selectedPreset)
                    set.SlotMap[i] = -1;
            }
            UpdateSlotRadios();
            RefreshPresetList();
            MarkDirty();
        }

        private void OnAddPresetClick(object sender, RoutedEventArgs e)
        {
            if (set == null) return;
            if (movePixelsDragging) CancelMovePixels(false);
            if (set.Presets.Count >= DockPresetSet.MaxPresets)
            {
                TxtStatus.Text = F("Loc_DockPresetLimit", "At most {0} presets.", DockPresetSet.MaxPresets);
                return;
            }
            StopPlayback();
            var preset = new DockPreset
            {
                Name = F("Loc_DockPresetNewName", "Custom preset {0}", set.Presets.Count + 1),
                Brightness = 60,
                FrameDelayMs = 150
            };
            preset.Frames.Add(DockPresetStore.BlankFrame());
            set.Presets.Add(preset);
            selectedPreset = set.Presets.Count - 1;
            ClearHistory();
            RefreshPresetList();
            SelectPreset(selectedPreset);
            MarkDirty();
        }

        private void OnDuplicatePresetClick(object sender, RoutedEventArgs e)
        {
            if (set == null || current == null) return;
            if (movePixelsDragging) CancelMovePixels(false);
            if (set.Presets.Count >= DockPresetSet.MaxPresets)
            {
                TxtStatus.Text = F("Loc_DockPresetLimit", "At most {0} presets.", DockPresetSet.MaxPresets);
                return;
            }
            StopPlayback();
            var copy = current.Clone();
            copy.Name = DockPresetStore.LimitName(
                (copy.Name + " " + L("Loc_DockPresetCopySuffix", "(copy)")).Trim());
            set.Presets.Add(copy);
            selectedPreset = set.Presets.Count - 1;
            ClearHistory();
            RefreshPresetList();
            SelectPreset(selectedPreset);
            MarkDirty();
        }

        private void OnDeletePresetClick(object sender, RoutedEventArgs e)
        {
            if (set == null || selectedPreset < DockPresetSet.StandardCount) return;
            if (movePixelsDragging) CancelMovePixels(false);
            StopPlayback();
            InvalidateSourceForCurrent();
            int removed = selectedPreset;
            set.Presets.RemoveAt(removed);
            sourceCache.Clear();
            for (int slot = 0; slot < set.SlotMap.Length; slot++)
            {
                if (set.SlotMap[slot] == removed) set.SlotMap[slot] = -1;
                else if (set.SlotMap[slot] > removed) set.SlotMap[slot]--;
            }
            selectedPreset = Math.Max(0, Math.Min(removed, set.Presets.Count - 1));
            ClearHistory();
            RefreshPresetList();
            SelectPreset(selectedPreset);
            MarkDirty();
        }

        private void OnResetPresetClick(object sender, RoutedEventArgs e)
        {
            if (set == null || current == null) return;
            if (movePixelsDragging) CancelMovePixels(false);
            var answer = MessageBox.Show(this,
                L("Loc_DockPresetResetQuestion", "Reset the selected preset to its default?"),
                L("Loc_DockPresetEditorTitle", "Charging dock presets"),
                MessageBoxButton.YesNo, MessageBoxImage.Question);
            if (answer != MessageBoxResult.Yes) return;
            StopPlayback();
            PushUndo();
            InvalidateSourceForCurrent();
            bool standard = selectedPreset < DockPresetSet.StandardCount;
            current.Brightness = 60;
            current.FrameDelayMs = 100;
            current.SourcePath = string.Empty;
            current.SourceFilter = default(DockImageFilter);
            current.SourceOffsetX = 0.0;
            current.SourceOffsetY = 0.0;
            current.SourceZoom = 1.0;
            current.Frames.Clear();
            if (standard)
            {
                var defaults = DockPresetStore.CreateDefaultStandardPreset(selectedPreset);
                current.Name = defaults.Name;
                current.Frames.AddRange(defaults.Frames);
            }
            else
            {
                current.Frames.Add(DockPresetStore.BlankFrame());
            }
            RefreshPresetList();
            SelectPreset(selectedPreset);
            MarkDirty();
        }

        // ---------- Frames and animation ----------

        private void RefreshFrameList()
        {
            if (current == null) return;
            updatingUi = true;
            try
            {
                var items = new List<ThumbnailRow>();
                for (int index = 0; index < current.Frames.Count; index++)
                {
                    var item = new ThumbnailRow
                    {
                        Title = F("Loc_DockPresetFrameName", "Frame {0}", index + 1),
                        Number = (index + 1).ToString("00")
                    };
                    DrawThumbnail(item, current, index);
                    items.Add(item);
                }
                LstFrames.ItemsSource = null;
                LstFrames.ItemsSource = items;
                if (selectedFrame >= 0 && selectedFrame < items.Count) LstFrames.SelectedIndex = selectedFrame;
                BtnBlankFrame.IsEnabled = BtnAddFrame.IsEnabled = !playing && current.Frames.Count < DockPresetSet.MaxFrames;
                UpdateFrameButtons();
                BtnDeleteFrame.IsEnabled = !playing && current.Frames.Count > 1;
                BtnPlayFrames.IsEnabled = current.Frames.Count > 1;
                BtnImportAnimation.IsEnabled = !playing;
                BtnMoveSource.IsEnabled = activeSource != null && !playing;
                BtnCenterSource.IsEnabled = activeSource != null;
                if (BtnOnionSkin != null) BtnOnionSkin.IsEnabled = !playing && current.Frames.Count > 1;
                TxtAnimationInfo.Text = current.Frames.Count + " / " + DockPresetSet.MaxFrames;
                UpdateSourceNote();
            }
            finally { updatingUi = false; }
        }

        private void SelectFrame(int index)
        {
            if (current == null || current.Frames.Count == 0) return;
            if (movePixelsDragging) CancelMovePixels(false);
            selectedFrame = Math.Max(0, Math.Min(index, current.Frames.Count - 1));
            updatingUi = true;
            try { LstFrames.SelectedIndex = selectedFrame; }
            finally { updatingUi = false; }
            DrawFrame(current.Frames[selectedFrame]);
            UpdateFrameButtons();
            BtnDeleteFrame.IsEnabled = current.Frames.Count > 1 && !playing;
        }

        private void OnFrameSelectionChanged(object sender, SelectionChangedEventArgs e)
        {
            if (updatingUi || current == null) return;
            int index = LstFrames.SelectedIndex;
            if (index < 0 || index >= current.Frames.Count) return;
            if (playing) StopPlayback();
            SelectFrame(index);
        }

        private void UpdateFrameButtons()
        {
            BtnEarlier.IsEnabled = !playing && selectedFrame > 0;
            BtnLater.IsEnabled = !playing && selectedFrame + 1 < current.Frames.Count;
            if (LstFrames.SelectedItem != null) LstFrames.ScrollIntoView(LstFrames.SelectedItem);
        }

        private void OnFrameWheel(object sender, MouseWheelEventArgs e)
        {
            if (playing || current == null || current.Frames.Count < 2) return;
            SelectFrame(selectedFrame + (e.Delta > 0 ? -1 : 1));
            e.Handled = true;
        }

        private void OnShiftFrameClick(object sender, RoutedEventArgs e)
        {
            if (current == null || playing) return;
            int next = selectedFrame + (sender == BtnEarlier ? -1 : 1);
            if (next < 0 || next >= current.Frames.Count) return;
            if (movePixelsDragging) CancelMovePixels(false);
            PushUndo();
            InvalidateSourceForCurrent();
            var frame = CurrentFrame;
            current.Frames[selectedFrame] = current.Frames[next];
            current.Frames[next] = frame;
            selectedFrame = next;
            RefreshFrameList();
            SelectFrame(next);
            MarkDirty();
        }

        private void OnFrameDelayChanged(object sender, RoutedPropertyChangedEventArgs<double> e)
        {
            if (updatingUi || current == null) return;
            int value = (int)Math.Max(DockPresetSet.MinFrameDelayMs,
                        Math.Min(DockPresetSet.MaxFrameDelayMs, Math.Round(SliderDelay.Value)));
            current.FrameDelayMs = value;
            TxtDelay.Text = value + " " + L("Loc_DockPresetMs", "ms");
            if (playing && playTimer != null) playTimer.Interval = TimeSpan.FromMilliseconds(value);
            MarkDirty();
        }

        private void OnBlankFrameClick(object sender, RoutedEventArgs e)
        {
            InsertFrame(true);
        }

        private void OnAddFrameClick(object sender, RoutedEventArgs e)
        {
            InsertFrame(false);
        }

        private void InsertFrame(bool blank)
        {
            if (current == null) return;
            if (current.Frames.Count >= DockPresetSet.MaxFrames)
            {
                TxtStatus.Text = F("Loc_DockPresetFrameLimit", "At most {0} frames.", DockPresetSet.MaxFrames);
                return;
            }
            StopPlayback();
            if (movePixelsDragging) CancelMovePixels(false);
            PushUndo();
            InvalidateSourceForCurrent();
            var frame = CurrentFrame;
            var copy = !blank && frame != null ? frame.Clone() : DockPresetStore.BlankFrame();
            selectedFrame = Math.Min(current.Frames.Count, selectedFrame + 1);
            current.Frames.Insert(selectedFrame, copy);
            RefreshFrameList();
            SelectFrame(selectedFrame);
            MarkDirty();
        }

        private void OnDeleteFrameClick(object sender, RoutedEventArgs e)
        {
            if (current == null || current.Frames.Count <= 1) return;
            StopPlayback();
            if (movePixelsDragging) CancelMovePixels(false);
            PushUndo();
            InvalidateSourceForCurrent();
            current.Frames.RemoveAt(selectedFrame);
            selectedFrame = Math.Max(0, Math.Min(selectedFrame, current.Frames.Count - 1));
            RefreshFrameList();
            SelectFrame(selectedFrame);
            MarkDirty();
        }

        private void OnPlayFramesClick(object sender, RoutedEventArgs e)
        {
            if (movePixelsDragging) CancelMovePixels(false);
            if (playing) { StopPlayback(); return; }
            if (current == null || current.Frames.Count < 2) return;
            selectedLeds.Clear();
            selectionFrame = null;
            playFrame = selectedFrame;
            playing = true;
            if (playTimer == null)
            {
                playTimer = new DispatcherTimer();
                playTimer.Tick += OnPlayTick;
            }
            playTimer.Interval = TimeSpan.FromMilliseconds(Math.Max(20, current.FrameDelayMs));
            playTimer.Start();
            BtnPlayFrames.Content = L("Loc_DockPresetStop", "Stop");
            BtnBlankFrame.IsEnabled = BtnAddFrame.IsEnabled = false;
            UpdateFrameButtons();
            BtnDeleteFrame.IsEnabled = false;
            BtnImportAnimation.IsEnabled = false;
            BtnMoveSource.IsEnabled = false;
            BtnPlayFrames.IsEnabled = true;
            if (BtnOnionSkin != null) BtnOnionSkin.IsEnabled = false;
        }

        private void OnPlayTick(object sender, EventArgs e)
        {
            if (!playing || current == null || current.Frames.Count == 0) { StopPlayback(); return; }
            if (playFrame < 0 || playFrame >= current.Frames.Count) playFrame = 0;
            DrawFrame(current.Frames[playFrame]);
            updatingUi = true;
            try
            {
                LstFrames.SelectedIndex = playFrame;
                LstFrames.ScrollIntoView(LstFrames.SelectedItem);
            }
            finally { updatingUi = false; }
            playFrame = (playFrame + 1) % current.Frames.Count;
        }

        private void StopPlayback()
        {
            if (playTimer != null) playTimer.Stop();
            bool wasPlaying = playing;
            playing = false;
            if (BtnPlayFrames != null) BtnPlayFrames.Content = L("Loc_DockPresetPlay", "Play");
            if (wasPlaying && current != null)
            {
                RefreshFrameList();
                if (CurrentFrame != null) DrawFrame(CurrentFrame);
            }
        }

        private void OnOnionSkinChanged(object sender, RoutedEventArgs e)
        {
            if (updatingUi) return;
            onionSkin = BtnOnionSkin != null && BtnOnionSkin.IsChecked == true;
            if (CurrentFrame != null) DrawFrame(CurrentFrame);
        }

        // ---------- Importing GIF / image files ----------

        private int SlotOfPreset(int presetIndex)
        {
            if (set == null || set.SlotMap == null || presetIndex < 0) return 0;
            for (int slot = 0; slot < set.SlotMap.Length; slot++)
            {
                if (set.SlotMap[slot] == presetIndex) return slot + 1;
            }
            return 0;
        }

        private static double Clamp(double value, double minimum, double maximum)
        {
            return value < minimum ? minimum : value > maximum ? maximum : value;
        }

        private static string FormatSignedPercent(double value)
        {
            return value.ToString("+0.#%;-0.#%;0%");
        }

        private void EnsureSourceForCurrent()
        {
            activeSource = null;
            if (current == null || selectedPreset < 0 ||
                string.IsNullOrEmpty(current.SourcePath)) return;
            DockAnimationSource cached;
            if (sourceCache.TryGetValue(selectedPreset, out cached) &&
                string.Equals(cached.Path, current.SourcePath, StringComparison.OrdinalIgnoreCase))
            {
                activeSource = cached;
                return;
            }
            if (!File.Exists(current.SourcePath)) return;
            try
            {
                activeSource = DockAnimationImporter.LoadSource(current.SourcePath);
                sourceCache[selectedPreset] = activeSource;
            }
            catch
            {
                activeSource = null;
            }
        }

        private void UpdateSourceNote()
        {
            if (TxtAnimationNote == null) return;
            if (current != null && activeSource != null)
            {
                TxtAnimationNote.Text = moveMode
                    ? L("Loc_DockPresetSourceMoveActiveHint",
                        "Move mode: left-drag on the matrix to move the GIF; turn off «Move GIF» to paint LEDs again.")
                    : L("Loc_DockPresetSourceMoveHint",
                        "The loaded GIF can be moved: turn on «Move GIF» and drag on the matrix, or change X/Y/Scale. «Center» restores the centred cover fit; painting a pixel switches back to manual LED editing.");
            }
            else if (current != null && !string.IsNullOrEmpty(current.SourcePath) && activeSource == null)
            {
                TxtAnimationNote.Text = L("Loc_DockPresetSourceMissingHint",
                    "The source file of this GIF was not found; the saved frames are shown and the GIF position cannot be changed. Load the file again to move it.");
            }
            else
            {
                TxtAnimationNote.Text = L("Loc_DockPresetAnimationHint",
                    "Frames and animation work in every preset, including the five standard ones: add frames, paint each one, or load a GIF/PNG/JPG/BMP file. The dock loops all frames; a long GIF is shortened to 48 frames while keeping its length.");
            }
        }

        private void UpdateSourceUi()
        {
            if (SourcePositionPanel == null) return;
            bool hasSource = current != null && activeSource != null;
            SourcePositionPanel.Visibility = hasSource ? Visibility.Visible : Visibility.Collapsed;
            if (!hasSource)
            {
                moveMode = false;
                if (BtnMoveSource != null)
                {
                    updatingUi = true;
                    try { BtnMoveSource.IsChecked = false; }
                    finally { updatingUi = false; }
                }
                UpdateCanvasCursor();
                UpdateSourceNote();
                return;
            }
            updatingUi = true;
            try
            {
                SliderOffsetX.Value = Math.Round(current.SourceOffsetX * 100.0, 1);
                SliderOffsetY.Value = Math.Round(current.SourceOffsetY * 100.0, 1);
                SliderZoom.Value = Math.Round(current.SourceZoom * 100.0);
                TxtOffsetX.Text = FormatSignedPercent(current.SourceOffsetX);
                TxtOffsetY.Text = FormatSignedPercent(current.SourceOffsetY);
                TxtZoom.Text = ((int)Math.Round(current.SourceZoom * 100.0)).ToString() + "%";
                BtnMoveSource.IsChecked = moveMode;
            }
            finally { updatingUi = false; }
            UpdateCanvasCursor();
            UpdateSourceNote();
        }

        private void InvalidateSourceForCurrent()
        {
            if (current == null) return;
            bool had = activeSource != null || !string.IsNullOrEmpty(current.SourcePath);
            activeSource = null;
            if (selectedPreset >= 0) sourceCache.Remove(selectedPreset);
            current.SourcePath = string.Empty;
            current.SourceFilter = default(DockImageFilter);
            current.SourceOffsetX = 0.0;
            current.SourceOffsetY = 0.0;
            current.SourceZoom = 1.0;
            moveMode = false;
            movingSource = false;
            if (!had) return;
            if (BtnMoveSource != null)
            {
                updatingUi = true;
                try { BtnMoveSource.IsChecked = false; }
                finally { updatingUi = false; }
            }
            if (SourcePositionPanel != null) SourcePositionPanel.Visibility = Visibility.Collapsed;
            UpdateCanvasCursor();
            UpdateSourceNote();
        }

        private void OnMoveModeChanged(object sender, RoutedEventArgs e)
        {
            if (updatingUi) return;
            if (movePixelsDragging) CancelMovePixels(false);
            bool want = BtnMoveSource.IsChecked == true && activeSource != null;
            if (want && playing) StopPlayback();
            if (want && replaceMode && BtnReplaceColor != null)
            {
                BtnReplaceColor.IsChecked = false;
            }
            if (want && paintTool != PaintTool.Brush)
            {
                // «Move GIF» drags the source layer; the Move-all tool works on
                // the frame pixels, so the two modes are mutually exclusive.
                SelectPaintTool(PaintTool.Brush);
            }
            if (want)
            {
                selectedLeds.Clear();
                selectionFrame = null;
                if (CurrentFrame != null) DrawFrame(CurrentFrame);
            }
            moveMode = want;
            movingSource = false;
            UpdateCanvasCursor();
            UpdateSourceNote();
        }

        private void OnCenterSourceClick(object sender, RoutedEventArgs e)
        {
            if (current == null || activeSource == null) return;
            if (movePixelsDragging) CancelMovePixels(false);
            StopPlayback();
            current.SourceOffsetX = 0.0;
            current.SourceOffsetY = 0.0;
            current.SourceZoom = 1.0;
            updatingUi = true;
            try
            {
                SliderOffsetX.Value = 0;
                SliderOffsetY.Value = 0;
                SliderZoom.Value = 100;
                TxtOffsetX.Text = FormatSignedPercent(0.0);
                TxtOffsetY.Text = FormatSignedPercent(0.0);
                TxtZoom.Text = "100%";
            }
            finally { updatingUi = false; }
            RenderCurrentFromSource();
            MarkDirty();
        }

        private void OnSourceTransformChanged(object sender, RoutedPropertyChangedEventArgs<double> e)
        {
            if (updatingUi || current == null || activeSource == null) return;
            if (movePixelsDragging) CancelMovePixels(false);
            if (sender == SliderOffsetX) current.SourceOffsetX = Math.Round(SliderOffsetX.Value * 10) / 1000;
            if (sender == SliderOffsetY) current.SourceOffsetY = Math.Round(SliderOffsetY.Value * 10) / 1000;
            if (sender == SliderZoom) current.SourceZoom = DockAnimationImporter.ClampZoom(SliderZoom.Value / 100.0);
            TxtOffsetX.Text = FormatSignedPercent(current.SourceOffsetX);
            TxtOffsetY.Text = FormatSignedPercent(current.SourceOffsetY);
            TxtZoom.Text = ((int)Math.Round(current.SourceZoom * 100.0)).ToString() + "%";
            RenderCurrentFromSource();
            MarkDirty();
        }

        private void RenderCurrentFromSource()
        {
            if (current == null || activeSource == null) return;
            List<DockPresetFrame> rendered;
            try
            {
                rendered = DockAnimationImporter.Render(activeSource,
                    current.SourceOffsetX, current.SourceOffsetY, current.SourceZoom, current.SourceFilter);
            }
            catch
            {
                return;
            }
            if (rendered == null || rendered.Count == 0) return;
            current.Frames.Clear();
            current.Frames.AddRange(rendered);
            QueueThumbnails(true);
            if (selectedFrame < 0 || selectedFrame >= current.Frames.Count) selectedFrame = 0;
            if (current.Frames.Count != LstFrames.Items.Count)
            {
                RefreshFrameList();
                SelectFrame(selectedFrame);
            }
            else if (CurrentFrame != null)
            {
                DrawFrame(CurrentFrame);
            }
        }

        private void OnAdjustSource(object sender, RoutedEventArgs e)
        {
            if (movePixelsDragging) CancelMovePixels(false);
            if (activeSource == null || current == null) return;
            StopPlayback();
            var preview = new DockImportWindow(activeSource, current.Name) { Owner = this };
            preview.RestoreSettings(current);
            if (preview.ShowDialog() == true) ApplyImport(activeSource, preview);
        }

        private void OnImportAnimationClick(object sender, RoutedEventArgs e)
        {
            if (movePixelsDragging) CancelMovePixels(false);
            if (current == null || playing) return;
            var dialog = new Microsoft.Win32.OpenFileDialog
            {
                Title = L("Loc_DockPresetImportDialogTitle", "Choose an animation or image file"),
                Filter = L("Loc_DockPresetImportFilter",
                    "Animations and images (*.gif;*.png;*.jpg;*.jpeg;*.bmp)|*.gif;*.png;*.jpg;*.jpeg;*.bmp|Animated GIF (*.gif)|*.gif|Images (*.png;*.jpg;*.jpeg;*.bmp)|*.png;*.jpg;*.jpeg;*.bmp|All files (*.*)|*.*"),
                CheckFileExists = true,
                Multiselect = false,
                AddExtension = false
            };
            if (dialog.ShowDialog(this) != true) return;
            ImportAnimationFile(dialog.FileName);
        }

        private void ImportAnimationFile(string path)
        {
            if (movePixelsDragging) CancelMovePixels(false);
            if (current == null || set == null || string.IsNullOrWhiteSpace(path)) return;
            try
            {
                var source = DockAnimationImporter.LoadSource(path);
                var preview = new DockImportWindow(source, current.Name) { Owner = this };
                if (preview.ShowDialog() == true) ApplyImport(source, preview);
            }
            catch (Exception ex)
            {
                var message = L("Loc_DockPresetImportFailed", "Could not import the file: ") + ex.Message;
                TxtStatus.Text = message;
                MessageBox.Show(this, message, L("Loc_DockPresetEditorTitle", "Charging dock presets"),
                                MessageBoxButton.OK, MessageBoxImage.Error);
                return;
            }
        }

        private void ApplyImport(DockAnimationSource source, DockImportWindow preview)
        {
            var path = source.Path;
            string fileName = System.IO.Path.GetFileName(path);
            var frames = DockAnimationImporter.Render(source, preview.OffsetX, preview.OffsetY, preview.Zoom, preview.Filter);
            if (frames.Count == 0) return;
            source.FrameDelayMs = preview.DelayMs;
            StopPlayback();
            PushUndo();
            moveMode = false;
            movingSource = false;
            activeSource = source;
            sourceCache[selectedPreset] = source;
            current.SourcePath = System.IO.Path.GetFullPath(path);
            current.SourceOffsetX = preview.OffsetX;
            current.SourceOffsetY = preview.OffsetY;
            current.SourceZoom = preview.Zoom;
            current.SourceFilter = preview.Filter;
            current.Frames.Clear();
            current.Frames.AddRange(frames);
            if (!preview.IsAdjusting) current.Brightness = DockColorTools.MaxBrightnessByte;
            current.FrameDelayMs = source.FrameDelayMs;
            selectedFrame = 0;
            updatingUi = true;
            try
            {
                SliderBrightness.Value = DockColorTools.BrightnessByteToPercent(current.Brightness);
                TxtBrightness.Text = SliderBrightness.Value + "%";
                SliderDelay.Value = source.FrameDelayMs;
                TxtDelay.Text = source.FrameDelayMs + " " + L("Loc_DockPresetMs", "ms");
                BtnMoveSource.IsChecked = false;
            }
            finally { updatingUi = false; }

            bool standard = selectedPreset >= 0 && selectedPreset < DockPresetSet.StandardCount;
            int mappedSlot = SlotOfPreset(selectedPreset);
            if (!preview.IsAdjusting && standard && mappedSlot == 0 && set.SlotMap != null)
            {
                int targetSlot = selectedPreset + 1;
                // Importing an animation into a standard preset that is not
                // assigned anywhere maps it to its own profile slot if that
                // slot is still free; an existing custom assignment is kept.
                if (targetSlot >= 1 && targetSlot <= set.SlotMap.Length &&
                    set.SlotMap[targetSlot - 1] < 0)
                {
                    set.SlotMap[targetSlot - 1] = selectedPreset;
                    mappedSlot = targetSlot;
                }
            }
            RefreshPresetList();
            UpdateSlotRadios();
            RefreshFrameList();
            UpdateSourceUi();
            SelectFrame(0);
            MarkDirty();

            var status = F("Loc_DockPresetImported",
                "Imported {0}: {1} frames × {2} ms (source: {3} frames, {4}×{5} px).",
                fileName, frames.Count, source.FrameDelayMs,
                source.SourceFrameCount, source.SourceWidth, source.SourceHeight);
            if (source.Downsampled)
            {
                status += " " + F("Loc_DockPresetImportedDownsampled",
                    "Shortened from {0} to {1} frames to fit the 48-frame dock limit.",
                    source.SourceFrameCount, frames.Count);
            }
            if (mappedSlot > 0)
            {
                status += " " + F("Loc_DockPresetImportAssigned",
                    "Preset {0} is shown for profile {1}.", selectedPreset + 1, mappedSlot);
            }
            else
            {
                status += " " + L("Loc_DockPresetImportUnassigned",
                    "Assign the preset to a profile slot to show it on the dock.");
            }
            TxtStatus.Text = status;
        }

        // ---------- Sharing a profile: export / import ----------

        private string UniqueImportedName(string name)
        {
            string baseName;
            if (string.IsNullOrWhiteSpace(name))
                baseName = F("Loc_DockPresetNewName", "Custom preset {0}", set.Presets.Count + 1);
            else
                baseName = DockPresetExchange.LimitName(name.Trim());
            if (baseName.Length == 0)
                baseName = F("Loc_DockPresetNewName", "Custom preset {0}", set.Presets.Count + 1);
            bool clash = set.Presets.Any(p => string.Equals(p.Name, baseName, StringComparison.OrdinalIgnoreCase));
            if (clash)
                baseName = DockPresetStore.LimitName(
                    baseName + " " + L("Loc_DockPresetImportedSuffix", "(imported)"));
            string candidate = baseName;
            int counter = 2;
            while (set.Presets.Any(p => string.Equals(p.Name, candidate, StringComparison.OrdinalIgnoreCase)))
                candidate = DockPresetStore.LimitName(baseName + " " + counter++);
            return candidate;
        }

        private void OnExportPresetClick(object sender, RoutedEventArgs e)
        {
            if (movePixelsDragging) CancelMovePixels(false);
            if (current == null || set == null) return;
            StopPlayback();
            var dialog = new Microsoft.Win32.SaveFileDialog
            {
                Title = L("Loc_DockPresetExportDialogTitle", "Export profile"),
                Filter = L("Loc_DockPresetExportFilter",
                    "Charging dock preset (*.asbdockpreset)|*.asbdockpreset|JSON (*.json)|*.json|All files (*.*)|*.*"),
                FileName = DockPresetExchange.DefaultFileName(current.Name),
                DefaultExt = DockPresetExchange.FileExtension,
                AddExtension = true,
                OverwritePrompt = true
            };
            if (dialog.ShowDialog(this) != true) return;
            try
            {
                var frames = new List<byte[]>();
                foreach (var frame in current.Frames)
                    frames.Add((byte[])frame.Rgb.Clone());
                var data = new DockPresetExportData
                {
                    Name = current.Name,
                    ProfileSlot = SlotOfPreset(selectedPreset),
                    Brightness = current.Brightness,
                    FrameDelayMs = current.FrameDelayMs,
                    Frames = frames
                };
                File.WriteAllText(dialog.FileName, DockPresetExchange.ToJson(data),
                                  new UTF8Encoding(false));
                var status = F("Loc_DockPresetExported",
                    "Exported preset «{0}» ({1} frames × {2} ms) to {3}.",
                    current.Name, frames.Count, current.FrameDelayMs,
                    System.IO.Path.GetFileName(dialog.FileName));
                TxtStatus.Text = status;
            }
            catch (Exception ex)
            {
                var message = L("Loc_DockPresetExportFailed", "Could not export the preset: ") + ex.Message;
                TxtStatus.Text = message;
                MessageBox.Show(this, message, L("Loc_DockPresetEditorTitle", "Charging dock presets"),
                                MessageBoxButton.OK, MessageBoxImage.Error);
            }
        }

        private void OnImportPresetClick(object sender, RoutedEventArgs e)
        {
            if (movePixelsDragging) CancelMovePixels(false);
            if (set == null) return;
            StopPlayback();
            var dialog = new Microsoft.Win32.OpenFileDialog
            {
                Title = L("Loc_DockPresetImportProfileDialogTitle", "Import profile"),
                Filter = L("Loc_DockPresetImportProfileFilter",
                    "Charging dock preset (*.asbdockpreset;*.json)|*.asbdockpreset;*.json|JSON (*.json)|*.json|All files (*.*)|*.*"),
                CheckFileExists = true,
                Multiselect = false,
                AddExtension = false
            };
            if (dialog.ShowDialog(this) != true) return;
            DockPresetExportData data;
            try
            {
                var info = new FileInfo(dialog.FileName);
                if (info.Length > DockPresetExchange.MaxFileBytes)
                    throw new InvalidDataException("The preset file is too large.");
                data = DockPresetExchange.FromJson(File.ReadAllText(dialog.FileName, Encoding.UTF8));
            }
            catch (Exception ex)
            {
                var message = L("Loc_DockPresetImportFileFailed", "Could not import the preset: ") + ex.Message;
                TxtStatus.Text = message;
                MessageBox.Show(this, message, L("Loc_DockPresetEditorTitle", "Charging dock presets"),
                                MessageBoxButton.OK, MessageBoxImage.Error);
                return;
            }
            if (set.Presets.Count >= DockPresetSet.MaxPresets)
            {
                var message = F("Loc_DockPresetLimit", "At most {0} presets.", DockPresetSet.MaxPresets);
                TxtStatus.Text = message;
                MessageBox.Show(this, message, L("Loc_DockPresetEditorTitle", "Charging dock presets"),
                                MessageBoxButton.OK, MessageBoxImage.Warning);
                return;
            }

            int slot = data.ProfileSlot;
            bool assignProfile = false;
            if (slot >= 1 && slot <= DockPresetSet.OffSlot)
            {
                int holderIndex = set.SlotMap != null && slot - 1 < set.SlotMap.Length
                    ? set.SlotMap[slot - 1] : -1;
                string holderName = holderIndex >= 0 && holderIndex < set.Presets.Count
                    ? set.Presets[holderIndex].Name : string.Empty;
                var question = holderName.Length > 0
                    ? F("Loc_DockPresetImportProfileBusyQuestion",
                        "Import preset «{0}» ({1} frames × {2} ms)?\n\nYes — add it as a new preset and show it for profile {3}; the current preset «{4}» will stay in the list but will no longer be shown on the dock.\nNo — add it as a new preset without a profile.\nCancel — do not import.",
                        data.Name, data.Frames.Count, data.FrameDelayMs, SlotLabel(slot), holderName)
                    : F("Loc_DockPresetImportProfileFreeQuestion",
                        "Import preset «{0}» ({1} frames × {2} ms)?\n\nYes — add it as a new preset and show it for profile {3}.\nNo — add it as a new preset without a profile.\nCancel — do not import.",
                        data.Name, data.Frames.Count, data.FrameDelayMs, SlotLabel(slot));
                var answer = MessageBox.Show(this, question,
                    L("Loc_DockPresetEditorTitle", "Charging dock presets"),
                    MessageBoxButton.YesNoCancel, MessageBoxImage.Question);
                if (answer == MessageBoxResult.Cancel) return;
                assignProfile = answer == MessageBoxResult.Yes;
            }
            else
            {
                var question = F("Loc_DockPresetImportFileQuestion",
                    "Import preset «{0}» ({1} frames × {2} ms) as a new preset?",
                    data.Name, data.Frames.Count, data.FrameDelayMs);
                if (MessageBox.Show(this, question,
                        L("Loc_DockPresetEditorTitle", "Charging dock presets"),
                        MessageBoxButton.YesNo, MessageBoxImage.Question) != MessageBoxResult.Yes)
                    return;
            }

            movingSource = false;
            try { LedCanvas.ReleaseMouseCapture(); } catch { }
            var preset = new DockPreset
            {
                Name = UniqueImportedName(data.Name),
                Brightness = data.Brightness,
                FrameDelayMs = data.FrameDelayMs
            };
            foreach (var rgb in data.Frames) preset.Frames.Add(new DockPresetFrame(rgb));
            int newIndex = set.Presets.Count;
            set.Presets.Add(preset);
            if (assignProfile && set.SlotMap != null && slot >= 1 && slot <= set.SlotMap.Length)
                set.SlotMap[slot - 1] = newIndex;
            RefreshPresetList();
            SelectPreset(newIndex);
            ClearHistory();
            MarkDirty();
            var status = F("Loc_DockPresetImportedFile",
                "Imported preset «{0}»: {1} frames × {2} ms.",
                preset.Name, preset.Frames.Count, preset.FrameDelayMs);
            if (assignProfile)
                status += " " + F("Loc_DockPresetImportAssigned",
                    "Preset {0} is shown for profile {1}.", newIndex + 1, SlotLabel(slot));
            else
                status += " " + L("Loc_DockPresetImportUnassigned",
                    "Assign the preset to a profile slot to show it on the dock.");
            TxtStatus.Text = status;
        }

        // ---------- Save / preview ----------

        private void MarkDirty()
        {
            dirty = true;
            QueueThumbnails();
            StatusDot.Fill = Brushes.Orange;
            if (TxtStatus != null) TxtStatus.Text = L("Loc_DockPresetUnsaved", "Unsaved changes");
        }

        private bool SavePresets(bool showStatus)
        {
            if (set == null) return false;
            try
            {
                if (current != null && TxtPresetName != null)
                    current.Name = (TxtPresetName.Text ?? string.Empty).Trim();
                set.Normalize();
                DockPresetStore.Save(set);
                if (current != null && TxtPresetName != null)
                {
                    updatingUi = true;
                    try { TxtPresetName.Text = current.Name; }
                    finally { updatingUi = false; }
                }
                dirty = false;
                StatusDot.Fill = Brushes.MediumSpringGreen;
                RefreshPresetList();
                if (showStatus && TxtStatus != null)
                    TxtStatus.Text = L("Loc_DockPresetSaved", "Saved. The dock helper will apply the preset when the editor closes.");
                return true;
            }
            catch (Exception ex)
            {
                if (TxtStatus != null) TxtStatus.Text = L("Loc_DockPresetSaveFailed", "Could not save presets: ") + ex.Message;
                if (showStatus)
                    MessageBox.Show(this, ex.Message, L("Loc_DockPresetEditorTitle", "Charging dock presets"),
                                    MessageBoxButton.OK, MessageBoxImage.Error);
                return false;
            }
        }

        private void OnSaveClick(object sender, RoutedEventArgs e)
        {
            if (movePixelsDragging) CommitMovePixels();
            SavePresets(true);
            RefreshFrameList();
        }

        private void OnPreviewClick(object sender, RoutedEventArgs e)
        {
            if (movePixelsDragging) CommitMovePixels();
            if (!SavePresets(false)) return;
            if (selectedPreset < 0) return;
            StopPlayback();
            TxtStatus.Text = L("Loc_DockPresetUploading", "Uploading the preset to the dock...");
            BtnPreview.IsEnabled = false;
            try
            {
                var engine = InstallLocator.ResolveEngine();
                if (string.IsNullOrWhiteSpace(engine) || !File.Exists(engine))
                {
                    TxtStatus.Text = L("Loc_DockPresetEngineMissing", "ApexSenseBridge.exe was not found.");
                    return;
                }
                var startInfo = new ProcessStartInfo(engine,
                    "dock-show-preset " + (selectedPreset + 1).ToString())
                {
                    UseShellExecute = false,
                    CreateNoWindow = true,
                    RedirectStandardOutput = true,
                    RedirectStandardError = true,
                    StandardOutputEncoding = Encoding.UTF8,
                    StandardErrorEncoding = Encoding.UTF8,
                    WorkingDirectory = System.IO.Path.GetDirectoryName(engine)
                };
                using (var process = Process.Start(startInfo))
                {
                    if (process == null)
                    {
                        TxtStatus.Text = L("Loc_DockPresetUploadFailed", "Could not start the engine.");
                        return;
                    }
                    string output = process.StandardOutput.ReadToEnd();
                    string error = process.StandardError.ReadToEnd();
                    if (!process.WaitForExit(45000))
                    {
                        try { process.Kill(); } catch { }
                        TxtStatus.Text = L("Loc_DockPresetUploadTimeout", "The dock upload timed out.");
                        return;
                    }
                    if (process.ExitCode != 0)
                    {
                        TxtStatus.Text = (string.IsNullOrWhiteSpace(error) ? output : error).Trim();
                        return;
                    }
                    // Remember which preset (and which file content) the dock
                    // is already showing. While this editor is open the bridge
                    // dock sync must not overwrite it; when the editor closes it
                    // can skip a redundant re-upload and let an animation keep
                    // looping without a visible restart/flicker.
                    DockProfileSyncService.RecordEditorPreview(selectedPreset + 1);
                    TxtStatus.Text = string.IsNullOrWhiteSpace(output)
                        ? L("Loc_DockPresetUploaded", "The preset is shown on the dock.")
                        : output.Trim();
                }
            }
            catch (Exception ex)
            {
                TxtStatus.Text = ex.Message;
            }
            finally
            {
                BtnPreview.IsEnabled = true;
            }
        }
    }
}
