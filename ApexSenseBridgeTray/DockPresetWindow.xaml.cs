using ApexSenseBridge.Common;
using ApexSenseBridgeTray.Common;
using ApexSenseBridgeTray.Services;
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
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

        private static readonly int[] RowLengths = { 14, 15, 16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3 };
        // Logical grid-step radius for brush/figure thickness 1..5.
        private static readonly double[] BrushRadii = { 0.0, 1.05, 1.55, 2.10, 2.70 };
        private static readonly string[] PaletteColors =
        {
            "#FFFFFF", "#CFEFFF", "#8FE1FF", "#5AC8FA", "#2F6BFF", "#7C4DFF",
            "#FF4D8D", "#FF5A5A", "#FF8A3D", "#FFD166", "#B6FF6B", "#4BE38A",
            "#2ED3C6", "#00E5FF", "#FF3DDC", "#FF9EB8", "#9AA7BD", "#5B6B85",
            "#3A4660", "#FFE9A8", "#FFB86B", "#E056FD", "#A0FF3D", "#FF0000"
        };

        private readonly double[] ledX = new double[LedCount];
        private readonly double[] ledY = new double[LedCount];
        private readonly Ellipse[] leds = new Ellipse[LedCount];
        private readonly List<PresetRow> presetRows = new List<PresetRow>();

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
            Ellipse
        }

        private sealed class PresetHistoryEntry
        {
            public int SelectedFrame;
            public int Brightness;
            public int FrameDelayMs;
            public List<byte[]> Frames;
        }

        private sealed class PresetRow
        {
            public string Title { get; set; }
            public string Badge { get; set; }
        }

        public DockPresetWindow()
        {
            InitializeComponent();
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
            if (e.Key == Key.Escape)
            {
                Close();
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

        private void OnHeaderDrag(object sender, MouseButtonEventArgs e)
        {
            if (e.LeftButton != MouseButtonState.Pressed) return;
            try { DragMove(); } catch { }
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
                double width = LedCanvas.ActualWidth > 1.0 ? LedCanvas.ActualWidth : 456.0;
                double height = LedCanvas.ActualHeight > 1.0 ? LedCanvas.ActualHeight : 368.0;
                current.SourceOffsetX = Clamp(current.SourceOffsetX + dx / width, -1.0, 1.0);
                current.SourceOffsetY = Clamp(current.SourceOffsetY + dy / height, -1.0, 1.0);
                updatingUi = true;
                try
                {
                    SliderOffsetX.Value = Math.Round(current.SourceOffsetX * 100.0);
                    SliderOffsetY.Value = Math.Round(current.SourceOffsetY * 100.0);
                    TxtOffsetX.Text = FormatSignedPercent(current.SourceOffsetX);
                    TxtOffsetY.Text = FormatSignedPercent(current.SourceOffsetY);
                }
                finally { updatingUi = false; }
                RenderCurrentFromSource();
                MarkDirty();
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

        private void OnToolChanged(object sender, RoutedEventArgs e)
        {
            if (updatingUi) return;
            var box = sender as System.Windows.Controls.Primitives.ToggleButton;
            if (box == null || box.IsChecked != true) return;
            PaintTool tool = paintTool;
            if (ReferenceEquals(box, BtnToolLine)) tool = PaintTool.Line;
            else if (ReferenceEquals(box, BtnToolRect)) tool = PaintTool.Rectangle;
            else if (ReferenceEquals(box, BtnToolEllipse)) tool = PaintTool.Ellipse;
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
                              (BtnToolEllipse != null && BtnToolEllipse.IsChecked == true);
            if (!anyChecked) SelectPaintTool(paintTool);
        }

        private void SelectPaintTool(PaintTool tool)
        {
            if (shapeDragging)
            {
                shapeDragging = false;
                shapeBaseRgb = null;
                try { LedCanvas.ReleaseMouseCapture(); } catch { }
                if (CurrentFrame != null) DrawFrame(CurrentFrame);
            }
            paintTool = tool;
            updatingUi = true;
            try
            {
                if (BtnToolBrush != null) BtnToolBrush.IsChecked = tool == PaintTool.Brush;
                if (BtnToolLine != null) BtnToolLine.IsChecked = tool == PaintTool.Line;
                if (BtnToolRect != null) BtnToolRect.IsChecked = tool == PaintTool.Rectangle;
                if (BtnToolEllipse != null) BtnToolEllipse.IsChecked = tool == PaintTool.Ellipse;
            }
            finally { updatingUi = false; }
            if (TxtPaintHint != null && !replaceMode)
            {
                TxtPaintHint.Text = tool == PaintTool.Brush
                    ? L("Loc_DockPresetPaintHint", "Left click paints, right click erases; drag to paint several LEDs")
                    : L("Loc_DockPresetShapeHint", "Drag on the canvas to draw the shape; right click draws it in black (erase)");
            }
        }

        private PresetHistoryEntry CaptureHistory()
        {
            if (current == null) return null;
            var entry = new PresetHistoryEntry
            {
                SelectedFrame = selectedFrame,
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
            bool want = BtnReplaceColor != null && BtnReplaceColor.IsChecked == true;
            if (want && playing) StopPlayback();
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
            if (LedCanvas != null)
                LedCanvas.Cursor = moveMode ? Cursors.SizeAll : Cursors.Cross;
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
                BrushSwatch.Background = new SolidColorBrush(Color.FromRgb(brushR, brushG, brushB));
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
                BrushSwatch.Background = new SolidColorBrush(Color.FromRgb(brushR, brushG, brushB));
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
                BrushSwatch.Background = new SolidColorBrush(Color.FromRgb(brushR, brushG, brushB));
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

        private void OnFillFrameClick(object sender, RoutedEventArgs e)
        {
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

        private void OnBrightnessChanged(object sender, RoutedPropertyChangedEventArgs<double> e)
        {
            if (updatingUi || current == null) return;
            // The slider is physical brightness: 100 % is the dock's maximum,
            // stored as the protocol byte 60.
            int physical = (int)Math.Max(1, Math.Min(100, Math.Round(SliderBrightness.Value)));
            current.Brightness = DockColorTools.BrightnessPercentToByte(physical);
            TxtBrightness.Text = physical + "%";
            if (CurrentFrame != null) DrawFrame(CurrentFrame);
            MarkDirty();
        }

        // ---------- Preset list ----------

        private string SlotBadge(int presetIndex)
        {
            var slots = new List<int>();
            if (set != null && set.SlotMap != null)
            {
                for (int slot = 0; slot < set.SlotMap.Length; slot++)
                {
                    if (set.SlotMap[slot] == presetIndex) slots.Add(slot + 1);
                }
            }
            string slotText = slots.Count == 0
                ? L("Loc_DockPresetBadgeNone", "not assigned")
                : F("Loc_DockPresetBadgeSlot", "profile {0}", string.Join(", ", slots));
            bool standard = presetIndex < DockPresetSet.StandardCount;
            return (standard ? L("Loc_DockPresetBadgeStandard", "standard")
                             : L("Loc_DockPresetBadgeCustom", "custom")) + " · " + slotText;
        }

        private void RefreshPresetList()
        {
            if (set == null) return;
            presetRows.Clear();
            for (int index = 0; index < set.Presets.Count; index++)
            {
                var preset = set.Presets[index];
                presetRows.Add(new PresetRow
                {
                    Title = preset.Name,
                    Badge = SlotBadge(index)
                });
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

        private void UpdateSlotRadios()
        {
            int slot = 0;
            if (set != null && set.SlotMap != null && selectedPreset >= 0)
            {
                for (int index = 0; index < set.SlotMap.Length; index++)
                {
                    if (set.SlotMap[index] == selectedPreset) { slot = index + 1; break; }
                }
            }
            RbSlotNone.IsChecked = slot == 0;
            RbSlot1.IsChecked = slot == 1;
            RbSlot2.IsChecked = slot == 2;
            RbSlot3.IsChecked = slot == 3;
            RbSlot4.IsChecked = slot == 4;
        }

        private void OnSlotRadioChecked(object sender, RoutedEventArgs e)
        {
            if (updatingUi || set == null || selectedPreset < 0) return;
            int slot = 0;
            if (sender == RbSlot1) slot = 1;
            else if (sender == RbSlot2) slot = 2;
            else if (sender == RbSlot3) slot = 3;
            else if (sender == RbSlot4) slot = 4;
            for (int index = 0; index < set.SlotMap.Length; index++)
            {
                if (index + 1 == slot) continue;
                if (set.SlotMap[index] == selectedPreset) set.SlotMap[index] = -1;
            }
            if (slot > 0)
            {
                set.SlotMap[slot - 1] = selectedPreset;
            }
            RefreshPresetList();
            MarkDirty();
        }

        private void OnAddPresetClick(object sender, RoutedEventArgs e)
        {
            if (set == null) return;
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
            current.SourceOffsetX = 0.0;
            current.SourceOffsetY = 0.0;
            current.SourceZoom = 1.0;
            current.Frames.Clear();
            if (standard)
            {
                current.Name = F("Loc_DockPresetDefaultName", "Preset {0}", selectedPreset + 1);
                current.Frames.Add(DockPresetStore.RenderDigitFrame(selectedPreset + 1));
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
                var items = new List<string>();
                for (int index = 0; index < current.Frames.Count; index++)
                    items.Add(F("Loc_DockPresetFrameName", "Frame {0}", index + 1));
                LstFrames.ItemsSource = null;
                LstFrames.ItemsSource = items;
                if (selectedFrame >= 0 && selectedFrame < items.Count) LstFrames.SelectedIndex = selectedFrame;
                BtnAddFrame.IsEnabled = !playing && current.Frames.Count < DockPresetSet.MaxFrames;
                BtnDeleteFrame.IsEnabled = !playing && current.Frames.Count > 1;
                BtnPlayFrames.IsEnabled = current.Frames.Count > 1;
                BtnImportAnimation.IsEnabled = !playing;
                BtnMoveSource.IsEnabled = activeSource != null && !playing;
                BtnCenterSource.IsEnabled = activeSource != null;
                if (BtnOnionSkin != null) BtnOnionSkin.IsEnabled = !playing && current.Frames.Count > 1;
                if (BtnFireEffect != null) BtnFireEffect.IsEnabled = !playing;
                TxtAnimationInfo.Text = current.Frames.Count > 1
                    ? F("Loc_DockPresetAnimationInfo", "{0} frames · {1} ms", current.Frames.Count, current.FrameDelayMs)
                    : F("Loc_DockPresetAnimationInfoStatic", "1 frame · {0} ms", current.FrameDelayMs);
                UpdateSourceNote();
            }
            finally { updatingUi = false; }
        }

        private void SelectFrame(int index)
        {
            if (current == null || current.Frames.Count == 0) return;
            selectedFrame = Math.Max(0, Math.Min(index, current.Frames.Count - 1));
            updatingUi = true;
            try { LstFrames.SelectedIndex = selectedFrame; }
            finally { updatingUi = false; }
            DrawFrame(current.Frames[selectedFrame]);
            BtnDeleteFrame.IsEnabled = current.Frames.Count > 1 && !playing;
        }

        private void OnFrameSelectionChanged(object sender, SelectionChangedEventArgs e)
        {
            if (updatingUi || current == null) return;
            int index = LstFrames.SelectedIndex;
            if (index < 0 || index >= current.Frames.Count) return;
            if (playing) StopPlayback();
            selectedFrame = index;
            DrawFrame(current.Frames[selectedFrame]);
            BtnDeleteFrame.IsEnabled = current.Frames.Count > 1;
        }

        private void OnFrameDelayChanged(object sender, RoutedPropertyChangedEventArgs<double> e)
        {
            if (updatingUi || current == null) return;
            int value = (int)Math.Max(DockPresetSet.MinFrameDelayMs,
                        Math.Min(DockPresetSet.MaxFrameDelayMs, Math.Round(SliderDelay.Value)));
            current.FrameDelayMs = value;
            TxtDelay.Text = value + " " + L("Loc_DockPresetMs", "ms");
            TxtAnimationInfo.Text = current.Frames.Count > 1
                ? F("Loc_DockPresetAnimationInfo", "{0} frames · {1} ms", current.Frames.Count, current.FrameDelayMs)
                : F("Loc_DockPresetAnimationInfoStatic", "1 frame · {0} ms", current.FrameDelayMs);
            if (playing && playTimer != null) playTimer.Interval = TimeSpan.FromMilliseconds(value);
            MarkDirty();
        }

        private void OnAddFrameClick(object sender, RoutedEventArgs e)
        {
            if (current == null) return;
            if (current.Frames.Count >= DockPresetSet.MaxFrames)
            {
                TxtStatus.Text = F("Loc_DockPresetFrameLimit", "At most {0} frames.", DockPresetSet.MaxFrames);
                return;
            }
            StopPlayback();
            PushUndo();
            InvalidateSourceForCurrent();
            var frame = CurrentFrame;
            var copy = frame != null ? frame.Clone() : DockPresetStore.BlankFrame();
            current.Frames.Add(copy);
            selectedFrame = current.Frames.Count - 1;
            RefreshFrameList();
            SelectFrame(selectedFrame);
            MarkDirty();
        }

        private void OnDeleteFrameClick(object sender, RoutedEventArgs e)
        {
            if (current == null || current.Frames.Count <= 1) return;
            StopPlayback();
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
            BtnAddFrame.IsEnabled = false;
            BtnDeleteFrame.IsEnabled = false;
            BtnImportAnimation.IsEnabled = false;
            BtnMoveSource.IsEnabled = false;
            BtnPlayFrames.IsEnabled = true;
            if (BtnOnionSkin != null) BtnOnionSkin.IsEnabled = false;
            if (BtnFireEffect != null) BtnFireEffect.IsEnabled = false;
        }

        private void OnPlayTick(object sender, EventArgs e)
        {
            if (!playing || current == null || current.Frames.Count == 0) { StopPlayback(); return; }
            if (playFrame < 0 || playFrame >= current.Frames.Count) playFrame = 0;
            DrawFrame(current.Frames[playFrame]);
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

        private void OnFireEffectClick(object sender, RoutedEventArgs e)
        {
            if (current == null) return;
            StopPlayback();
            bool hasContent = current.Frames.Count > 1;
            if (!hasContent && CurrentFrame != null)
            {
                for (int index = 0; index < LedCount; index++)
                {
                    if (DockColorTools.IsLit(CurrentFrame.Rgb[index * 3], CurrentFrame.Rgb[index * 3 + 1],
                            CurrentFrame.Rgb[index * 3 + 2]))
                    {
                        hasContent = true;
                        break;
                    }
                }
            }
            if (hasContent)
            {
                var question = F("Loc_DockPresetFireConfirm",
                    "Replace the frames of preset \"{0}\" with the \"Campfire\" animation ({1} frames)?\n\nThe current frames can be restored with Undo.",
                    current.Name, DockFireGenerator.DefaultFrameCount);
                if (MessageBox.Show(this, question,
                        L("Loc_DockPresetEditorTitle", "Charging dock presets"),
                        MessageBoxButton.YesNo, MessageBoxImage.Question) != MessageBoxResult.Yes)
                    return;
            }
            PushUndo();
            InvalidateSourceForCurrent();
            int seed = Environment.TickCount ^ (int)DateTime.Now.Ticks;
            var generated = DockFireGenerator.Generate(DockFireGenerator.DefaultFrameCount, seed);
            current.Frames.Clear();
            foreach (var rgb in generated) current.Frames.Add(new DockPresetFrame(rgb));
            current.Brightness = DockColorTools.MaxBrightnessByte;
            current.FrameDelayMs = DockFireGenerator.DefaultDelayMs;
            selectedFrame = 0;
            updatingUi = true;
            try
            {
                SliderBrightness.Value = 100;
                TxtBrightness.Text = "100%";
                SliderDelay.Value = DockFireGenerator.DefaultDelayMs;
                TxtDelay.Text = DockFireGenerator.DefaultDelayMs + " " + L("Loc_DockPresetMs", "ms");
                if (BtnMoveSource != null) BtnMoveSource.IsChecked = false;
            }
            finally { updatingUi = false; }
            RefreshFrameList();
            SelectFrame(0);
            MarkDirty();
            TxtStatus.Text = F("Loc_DockPresetFireDone",
                "Campfire: {0} frames x {1} ms. Press Play; Undo restores the previous frames.",
                current.Frames.Count, current.FrameDelayMs);
            UpdateUndoUi();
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
            int percent = (int)Math.Round(value * 100.0);
            return (percent > 0 ? "+" : string.Empty) + percent.ToString() + "%";
        }

        private void EnsureSourceForCurrent()
        {
            activeSource = null;
            if (current == null || selectedPreset < 0 ||
                string.IsNullOrEmpty(current.SourcePath)) return;
            DockAnimationSource cached;
            if (sourceCache.TryGetValue(selectedPreset, out cached))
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
                    "Frames and animation work in every preset, including the four standard ones: add frames, paint each one, or load a GIF/PNG/JPG/BMP file. The dock loops all frames; a long GIF is shortened to 48 frames while keeping its length.");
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
                if (LedCanvas != null) LedCanvas.Cursor = Cursors.Cross;
                UpdateSourceNote();
                return;
            }
            updatingUi = true;
            try
            {
                SliderOffsetX.Value = Math.Round(current.SourceOffsetX * 100.0);
                SliderOffsetY.Value = Math.Round(current.SourceOffsetY * 100.0);
                SliderZoom.Value = Math.Round(current.SourceZoom * 100.0);
                TxtOffsetX.Text = FormatSignedPercent(current.SourceOffsetX);
                TxtOffsetY.Text = FormatSignedPercent(current.SourceOffsetY);
                TxtZoom.Text = ((int)Math.Round(current.SourceZoom * 100.0)).ToString() + "%";
                BtnMoveSource.IsChecked = moveMode;
            }
            finally { updatingUi = false; }
            if (LedCanvas != null) LedCanvas.Cursor = moveMode ? Cursors.SizeAll : Cursors.Cross;
            UpdateSourceNote();
        }

        private void InvalidateSourceForCurrent()
        {
            if (current == null) return;
            bool had = activeSource != null || !string.IsNullOrEmpty(current.SourcePath);
            activeSource = null;
            if (selectedPreset >= 0) sourceCache.Remove(selectedPreset);
            current.SourcePath = string.Empty;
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
            if (LedCanvas != null) LedCanvas.Cursor = Cursors.Cross;
            UpdateSourceNote();
        }

        private void OnMoveModeChanged(object sender, RoutedEventArgs e)
        {
            if (updatingUi) return;
            bool want = BtnMoveSource.IsChecked == true && activeSource != null;
            if (want && playing) StopPlayback();
            if (want && replaceMode && BtnReplaceColor != null)
            {
                BtnReplaceColor.IsChecked = false;
            }
            if (want)
            {
                selectedLeds.Clear();
                selectionFrame = null;
                if (CurrentFrame != null) DrawFrame(CurrentFrame);
            }
            moveMode = want;
            movingSource = false;
            if (LedCanvas != null) LedCanvas.Cursor = moveMode ? Cursors.SizeAll : Cursors.Cross;
            UpdateSourceNote();
        }

        private void OnCenterSourceClick(object sender, RoutedEventArgs e)
        {
            if (current == null || activeSource == null) return;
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
            current.SourceOffsetX = Clamp(Math.Round(SliderOffsetX.Value) / 100.0, -1.0, 1.0);
            current.SourceOffsetY = Clamp(Math.Round(SliderOffsetY.Value) / 100.0, -1.0, 1.0);
            current.SourceZoom = Clamp(Math.Round(SliderZoom.Value) / 100.0, 0.5, 3.0);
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
                    current.SourceOffsetX, current.SourceOffsetY, current.SourceZoom);
            }
            catch
            {
                return;
            }
            if (rendered == null || rendered.Count == 0) return;
            current.Frames.Clear();
            current.Frames.AddRange(rendered);
            if (selectedFrame < 0 || selectedFrame >= current.Frames.Count) selectedFrame = 0;
            if (selectedFrame >= LstFrames.Items.Count)
            {
                RefreshFrameList();
                SelectFrame(selectedFrame);
            }
            else if (CurrentFrame != null)
            {
                DrawFrame(CurrentFrame);
            }
        }

        private void OnImportAnimationClick(object sender, RoutedEventArgs e)
        {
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
            if (current == null || set == null || string.IsNullOrWhiteSpace(path)) return;
            string fileName = System.IO.Path.GetFileName(path);
            DockAnimationSource source;
            List<DockPresetFrame> frames;
            try
            {
                source = DockAnimationImporter.LoadSource(path);
                frames = DockAnimationImporter.Render(source, 0.0, 0.0, 1.0);
            }
            catch (Exception ex)
            {
                var message = L("Loc_DockPresetImportFailed", "Could not import the file: ") + ex.Message;
                TxtStatus.Text = message;
                MessageBox.Show(this, message, L("Loc_DockPresetEditorTitle", "Charging dock presets"),
                                MessageBoxButton.OK, MessageBoxImage.Error);
                return;
            }
            if (frames == null || frames.Count == 0)
            {
                TxtStatus.Text = L("Loc_DockPresetImportEmpty", "The file contains no usable frames.");
                return;
            }
            var question = F("Loc_DockPresetImportReplaceQuestion",
                "Replace the frames of preset \"{0}\" with \"{1}\"?\n\n{2} frames × {3} ms will replace the current frames.",
                current.Name, fileName, frames.Count, source.FrameDelayMs);
            if (MessageBox.Show(this, question,
                    L("Loc_DockPresetEditorTitle", "Charging dock presets"),
                    MessageBoxButton.YesNo, MessageBoxImage.Question) != MessageBoxResult.Yes)
                return;

            StopPlayback();
            PushUndo();
            moveMode = false;
            movingSource = false;
            activeSource = source;
            sourceCache[selectedPreset] = source;
            current.SourcePath = System.IO.Path.GetFullPath(path);
            current.SourceOffsetX = 0.0;
            current.SourceOffsetY = 0.0;
            current.SourceZoom = 1.0;
            current.Frames.Clear();
            current.Frames.AddRange(frames);
            current.Brightness = DockColorTools.MaxBrightnessByte;
            current.FrameDelayMs = source.FrameDelayMs;
            selectedFrame = 0;
            updatingUi = true;
            try
            {
                SliderBrightness.Value = 100;
                TxtBrightness.Text = "100%";
                SliderDelay.Value = source.FrameDelayMs;
                TxtDelay.Text = source.FrameDelayMs + " " + L("Loc_DockPresetMs", "ms");
                BtnMoveSource.IsChecked = false;
            }
            finally { updatingUi = false; }

            bool standard = selectedPreset >= 0 && selectedPreset < DockPresetSet.StandardCount;
            int mappedSlot = SlotOfPreset(selectedPreset);
            if (standard && mappedSlot == 0 && set.SlotMap != null)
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
            TxtStatus.ToolTip = status;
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
                TxtStatus.ToolTip = status;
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
            if (slot >= 1 && slot <= 4)
            {
                int holderIndex = set.SlotMap != null && slot - 1 < set.SlotMap.Length
                    ? set.SlotMap[slot - 1] : -1;
                string holderName = holderIndex >= 0 && holderIndex < set.Presets.Count
                    ? set.Presets[holderIndex].Name : string.Empty;
                var question = holderName.Length > 0
                    ? F("Loc_DockPresetImportProfileBusyQuestion",
                        "Import preset «{0}» ({1} frames × {2} ms)?\n\nYes — add it as a new preset and show it for profile {3}; the current preset «{4}» will stay in the list but will no longer be shown on the dock.\nNo — add it as a new preset without a profile.\nCancel — do not import.",
                        data.Name, data.Frames.Count, data.FrameDelayMs, slot, holderName)
                    : F("Loc_DockPresetImportProfileFreeQuestion",
                        "Import preset «{0}» ({1} frames × {2} ms)?\n\nYes — add it as a new preset and show it for profile {3}.\nNo — add it as a new preset without a profile.\nCancel — do not import.",
                        data.Name, data.Frames.Count, data.FrameDelayMs, slot);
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
                    "Preset {0} is shown for profile {1}.", newIndex + 1, slot);
            else
                status += " " + L("Loc_DockPresetImportUnassigned",
                    "Assign the preset to a profile slot to show it on the dock.");
            TxtStatus.Text = status;
            TxtStatus.ToolTip = status;
        }

        // ---------- Save / preview ----------

        private void MarkDirty()
        {
            dirty = true;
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
            SavePresets(true);
            RefreshFrameList();
        }

        private void OnPreviewClick(object sender, RoutedEventArgs e)
        {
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
