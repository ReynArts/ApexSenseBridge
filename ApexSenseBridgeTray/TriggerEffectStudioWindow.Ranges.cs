using ApexSenseBridgeTray.Common;
using ApexSenseBridgeTray.Services;
using System;
using System.Collections.Generic;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Shapes;

namespace ApexSenseBridgeTray
{
    public partial class TriggerEffectStudioWindow
    {
        // Weapon positions stay on the controller's 0..255 axis. A click uses
        // whole percentages, as in the original profile format.
        private sealed class EffectRange
        {
            public TriggerWeaponPresetEffect Weapon;
            public TriggerEffectItem Click;
            public TriggerVibrationSegment Band;
            public int Max => Weapon != null ? 255 : 100;
            public int Min => Click != null ? 1 : 0;
            public bool IsAutomatic => Weapon != null && PresetHasFrequencyControl(TriggerEditorPresets.Find("weapon:" + Weapon.Preset));
            public int Start
            {
                get { return Weapon?.StartRaw ?? Band?.StartPercent ?? Click.PositionPercent; }
                set { if (Weapon != null) Weapon.StartRaw = value; else if (Band != null) Band.StartPercent = value; else Click.PositionPercent = value; }
            }
            public int End
            {
                get { return Weapon?.EndRaw ?? Band?.EndPercent ?? Click.EndPercent; }
                set { if (Weapon != null) Weapon.EndRaw = value; else if (Band != null) Band.EndPercent = value; else Click.EndPercent = value; }
            }
            public bool PressOnly
            {
                get { return Weapon?.PressOnly ?? Band?.PressOnly ?? Click.PressOnly; }
                set { if (Weapon != null) Weapon.PressOnly = value; else if (Band != null) Band.PressOnly = value; else Click.PressOnly = value; }
            }
            public int Strength
            {
                get { return Weapon?.StrengthPercent ?? Band?.MediumPercent ?? Click.StrengthPercent; }
                set { if (Weapon != null) Weapon.StrengthPercent = value; else if (Band != null) { Band.MediumPercent = value; Band.NormalizedPower = true; } else Click.StrengthPercent = value; }
            }

            public void Drag(TimelineDragMode mode, int start, int end, int delta)
            {
                if (mode == TimelineDragMode.ResizeStart)
                    Start = Clamp(start + delta, Min, end - 1);
                else if (mode == TimelineDragMode.ResizeEnd)
                    End = Clamp(end + delta, Math.Min(Max, start + 1), Max);
                else if (mode == TimelineDragMode.Move)
                {
                    int width = Math.Max(1, end - start);
                    Start = Clamp(start + delta, Min, Max - width);
                    End = Start + width;
                }
            }
        }

        private readonly List<EffectRange> effectRanges = new List<EffectRange>();
        private readonly List<TriggerVibrationSegment> modeBands = new List<TriggerVibrationSegment>();
        private int BandCount => vibrationSegments.Count + modeBands.Count;
        private EffectRange activeRange;
        private const double RangeHeight = 33;
        private TimelineDragMode rangeDrag;
        private double rangeOrigin;
        private int rangeStart, rangeEnd;
        private bool syncingRange;
        private static readonly Brush RangeRail = Frozen(Color.FromRgb(22, 34, 57));
        private static readonly Brush ShotFill = Frozen(Color.FromRgb(95, 74, 30));
        private static readonly Brush WeaponFill = Frozen(Color.FromRgb(110, 56, 27));
        private static readonly Brush ModeFill = Frozen(Color.FromRgb(19, 76, 80));
        private static readonly Brush ModeAccent = Frozen(Color.FromRgb(87, 222, 200));
        private bool CanEditRange => EditorEditable && HasEditorSelection && !Busy && !isLoading;

        private void RebuildRanges(object select = null)
        {
            if (RangeCanvas == null) return;
            EndRangeDrag();
            effectRanges.Clear();
            effectRanges.AddRange(weaponPresetItems.Select(w => new EffectRange { Weapon = w }));
            effectRanges.AddRange(effectItems.Select(c => new EffectRange { Click = c }));
            effectRanges.AddRange(modeBands.Select(b => new EffectRange { Band = b }));
            RangePanel.Visibility = effectRanges.Count == 0 ? Visibility.Collapsed : Visibility.Visible;
            RangeCanvas.Height = RangeHeight * effectRanges.Count;
            var target = select == null ? null :
                effectRanges.FirstOrDefault(r => r.Click == select || r.Weapon == select || r.Band == select);
            SelectRange(target ?? effectRanges.FirstOrDefault());
            RangeScroll.ScrollToVerticalOffset(Math.Max(0, effectRanges.IndexOf(activeRange) - 2) * RangeHeight);
        }

        private string RangeTitle(EffectRange range)
        {
            if (range.Band != null) return CurveTitle(range.Band).Trim();
            if (range.Weapon == null) return presetNames[Clamp(range.Click.Shape, 0, presetNames.Length - 1)];
            var preset = TriggerEditorPresets.Find("weapon:" + range.Weapon.Preset);
            return preset == null ? range.Weapon.Preset : LocalizationManager.Get(preset.NameKey);
        }

        private void SelectRange(EffectRange range)
        {
            activeRange = range;
            if (range == null) { RangeCanvas.Children.Clear(); return; }
            syncingRange = true;
            RangeShape.Visibility = range.Click != null ? Visibility.Visible : Visibility.Collapsed;
            RangeName.Visibility = range.Click == null ? Visibility.Visible : Visibility.Collapsed;
            ChkRangePressOnly.IsChecked = range.PressOnly;
            RangeName.Text = RangeTitle(range);
            RangeName.ToolTip = RangeName.Text;
            RangeName.Foreground = range.Band != null ? ModeAccent : NativePresetBrush;
            RangeShape.ItemsSource = presetNames;
            RangeShape.SelectedIndex = range.Click?.Shape ?? -1;
            RangeLevel.Minimum = range.Weapon != null ? 25 : 0;
            RangeLevel.Maximum = range.Band != null ? 100 : 200;
            RangeLevel.SmallChange = RangeLevel.TickFrequency = range.Band != null ? 1 : 5;
            RangeLevel.Value = range.Band != null ? BandPower(range.Band) : range.Strength;
            RangeLevelValue.Text = RangeLevel.Value + "%";
            bool band = range.Band != null;
            RangeFrequencyPanel.Visibility = band || range.IsAutomatic ? Visibility.Visible : Visibility.Collapsed;
            if (band || range.IsAutomatic)
            {
                RangeFrequency.Minimum = band ? 1 : 0;
                RangeFrequency.Maximum = band ? 180 : 2;
                RangeFrequency.Value = band ? range.Band.Frequency :
                    Clamp((int)Math.Round((150 - range.Weapon.PeriodPercent) / 25.0), 0, 2);
                UpdateRangeFrequencyLabel();
            }
            syncingRange = false;
            DrawRanges();
        }

        private double RangeWidth => Math.Max(20, Math.Min(RangeCanvas.ActualWidth,
            TriggerBarCanvas.ActualWidth > 40 ? TriggerBarCanvas.ActualWidth - 10 : RangeCanvas.ActualWidth - 10));

        private void OnRangeSize(object sender, SizeChangedEventArgs e) { DrawRanges(); }

        private void DrawRanges()
        {
            if (RangeCanvas == null || RangeCanvas.ActualWidth < 40 || effectRanges.Count == 0) return;
            var canvas = RangeCanvas;
            canvas.Children.Clear();
            double width = RangeWidth;
            for (int i = 0; i < effectRanges.Count; ++i)
            {
                var range = effectRanges[i];
                bool selected = range == activeRange;
                double left = width * range.Start / range.Max;
                double right = width * range.End / range.Max;
                double top = i * RangeHeight + 3;
                var accent = range.Band != null ? ModeAccent : range.Weapon == null ? ClickBrush : NativePresetBrush;
                var rail = new Rectangle { Width = width, Height = 26, RadiusX = 6, RadiusY = 6,
                    Fill = RangeRail };
                Canvas.SetTop(rail, top);
                canvas.Children.Add(rail);
                var strip = new Rectangle { Width = Math.Max(2, right - left), Height = 26,
                    RadiusX = 6, RadiusY = 6, Fill = range.Band != null ? ModeFill : range.Weapon == null ? ShotFill : WeaponFill,
                    Stroke = selected ? accent : null, StrokeThickness = 1 };
                Canvas.SetLeft(strip, left);
                Canvas.SetTop(strip, top);
                canvas.Children.Add(strip);
                foreach (double x in new[] { left, right })
                {
                    var grip = new Rectangle { Width = 4, Height = 20, RadiusX = 2, RadiusY = 2,
                        Fill = selected ? TextBrush : accent };
                    Canvas.SetLeft(grip, Math.Max(0, Math.Min(width - 4, x - 2)));
                    Canvas.SetTop(grip, top + 3);
                    canvas.Children.Add(grip);
                }
                string title = (range.PressOnly ? "→  " : "") + RangeTitle(range) + "   " + Math.Round(range.Start * 100.0 / range.Max, 1)
                    + "–" + Math.Round(range.End * 100.0 / range.Max, 1) + "%";
                var label = MakeText(title, 12, TextBrush, FontWeights.SemiBold);
                label.Measure(new Size(double.PositiveInfinity, double.PositiveInfinity));
                var span = right - left;
                bool outside = span < label.DesiredSize.Width + 22;
                double xLabel = outside ? (left > width - right ? 8 : right + 10) :
                    left + (span - label.DesiredSize.Width) * .5;
                label.MaxWidth = Math.Max(1, (outside ? Math.Max(left, width - right) : span) - 18);
                label.TextTrimming = TextTrimming.CharacterEllipsis;
                label.TextWrapping = TextWrapping.NoWrap;
                Canvas.SetLeft(label, xLabel);
                Canvas.SetTop(label, top + 5);
                canvas.Children.Add(label);
            }
            if (livePositionVisible)
            {
                foreach (bool left in new[] { true, false })
                {
                    double x = width * (left ? leftPosition : rightPosition) / 255.0;
                    canvas.Children.Add(new Line { X1 = x, X2 = x, Y2 = canvas.Height,
                        Stroke = left ? LeftIndicatorBrush : RightIndicatorBrush, StrokeThickness = 2 });
                }
            }
        }

        private EffectRange HitRange(Point point, out TimelineDragMode mode)
        {
            mode = TimelineDragMode.None;
            int index = (int)Math.Floor(point.Y / RangeHeight);
            if (index < 0 || index >= effectRanges.Count) return null;
            var item = effectRanges[index];
            double left = RangeWidth * item.Start / item.Max, right = RangeWidth * item.End / item.Max;
            if (Math.Min(Math.Abs(point.X - left), Math.Abs(point.X - right)) <= 8)
                mode = Math.Abs(point.X - left) <= Math.Abs(point.X - right)
                    ? TimelineDragMode.ResizeStart : TimelineDragMode.ResizeEnd;
            else if (point.X > left && point.X < right) mode = TimelineDragMode.Move;
            return item;
        }

        private void OnRangeDown(object sender, MouseButtonEventArgs e)
        {
            if (!CanEditRange) return;
            var p = e.GetPosition(RangeCanvas);
            var range = HitRange(p, out rangeDrag);
            if (range == null) return;
            RangeCanvas.Focus();
            SelectRange(range);
            if (rangeDrag != TimelineDragMode.None)
            {
                rangeOrigin = p.X;
                rangeStart = range.Start;
                rangeEnd = range.End;
                RangeCanvas.CaptureMouse();
            }
            e.Handled = true;
        }

        private void OnRangeMove(object sender, MouseEventArgs e)
        {
            var p = e.GetPosition(RangeCanvas);
            if (rangeDrag == TimelineDragMode.None)
            {
                TimelineDragMode mode;
                HitRange(p, out mode);
                RangeCanvas.Cursor = mode == TimelineDragMode.None ? Cursors.Hand :
                    mode == TimelineDragMode.Move ? Cursors.SizeAll : Cursors.SizeWE;
                return;
            }
            if (e.LeftButton != MouseButtonState.Pressed || !CanEditRange || activeRange == null)
            { EndRangeDrag(); return; }
            int delta = (int)Math.Round((p.X - rangeOrigin) * activeRange.Max / RangeWidth);
            int start = activeRange.Start, end = activeRange.End;
            activeRange.Drag(rangeDrag, rangeStart, rangeEnd, delta);
            if (start != activeRange.Start || end != activeRange.End) RangeChanged();
        }

        private void EndRangeDrag()
        {
            rangeDrag = TimelineDragMode.None;
            if (RangeCanvas.IsMouseCaptured) RangeCanvas.ReleaseMouseCapture();
            RangeCanvas.Cursor = null;
        }

        private void OnRangeLeave(object sender, MouseEventArgs e)
        {
            if (rangeDrag == TimelineDragMode.None) RangeCanvas.Cursor = null;
        }
        private void OnRangeUp(object sender, MouseButtonEventArgs e) { EndRangeDrag(); }
        private void OnRangeLost(object sender, MouseEventArgs e) { EndRangeDrag(); }

        private void RangeChanged()
        {
            editorDirty = true;
            SetEditorStatus(activeRange == null ? "" : Label("RangeHint"));
            UpdateTriggerVisual();
        }

        private void OnRangePressOnly(object sender, RoutedEventArgs e)
        {
            if (syncingRange || activeRange == null || !CanEditRange) return;
            activeRange.PressOnly = ChkRangePressOnly.IsChecked == true;
            RangeChanged();
        }

        private void OnRangeLevel(object sender, RoutedPropertyChangedEventArgs<double> e)
        {
            if (syncingRange || activeRange == null || !CanEditRange) return;
            activeRange.Strength = (int)Math.Round(RangeLevel.Value);
            RangeLevelValue.Text = activeRange.Strength + "%";
            RangeChanged();
        }

        private void OnRangeShape(object sender, SelectionChangedEventArgs e)
        {
            if (syncingRange || activeRange?.Click == null || !CanEditRange || RangeShape.SelectedIndex < 0) return;
            activeRange.Click.Shape = RangeShape.SelectedIndex;
            RangeChanged();
        }

        private void UpdateRangeFrequencyLabel()
        {
            int value = (int)Math.Round(RangeFrequency.Value);
            RangeFrequencyValue.Text = activeRange.Band != null ? Label("RhythmHz", value) :
                activeRange.Weapon.PeriodPercent == PeriodForRate(value) ? RateLabel(value) :
                Math.Round(10000.0 / activeRange.Weapon.PeriodPercent) + "%";
        }

        private void OnRangeFrequency(object sender, RoutedPropertyChangedEventArgs<double> e)
        {
            if (syncingRange || activeRange == null || !CanEditRange) return;
            int value = (int)Math.Round(RangeFrequency.Value);
            if (activeRange.Band != null) activeRange.Band.Frequency = Clamp(value, 1, 180);
            else if (activeRange.IsAutomatic) activeRange.Weapon.PeriodPercent = PeriodForRate(value);
            else return;
            UpdateRangeFrequencyLabel();
            RangeChanged();
        }

        private void OnRangeMenu(object sender, MouseButtonEventArgs e)
        {
            if (!CanEditRange) return;
            TimelineDragMode mode;
            var range = HitRange(e.GetPosition(RangeCanvas), out mode);
            if (range == null) return;
            SelectRange(range);
            var menu = new ContextMenu { PlacementTarget = RangeCanvas };
            var remove = new MenuItem { Header = Label("Delete") + " · " + RangeTitle(range) };
            remove.Click += (s, args) => { if (activeRange == range) OnRangeRemove(s, args); };
            menu.Items.Add(remove);
            menu.IsOpen = true;
            e.Handled = true;
        }

        private void OnRangeRemove(object sender, RoutedEventArgs e)
        {
            if (!CanEditRange || activeRange == null) return;
            if (activeRange.Weapon != null) weaponPresetItems.Remove(activeRange.Weapon);
            else if (activeRange.Band != null) modeBands.Remove(activeRange.Band);
            else effectItems.Remove(activeRange.Click);
            RebuildRanges();
            UpdateVibrationSegmentButtons();
            RangeChanged();
        }
    }
}
