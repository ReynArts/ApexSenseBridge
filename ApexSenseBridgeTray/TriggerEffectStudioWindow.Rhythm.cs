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
        private VibrationRhythm sequence;
        private UserTriggerPreset editingRhythm;
        private bool syncingSequence;
        private int currentStep;
        private int sequencePower;
        private bool normalizedSequencePower;
        private readonly Random rhythmRandom = new Random();
        private sealed class RhythmSnapshot
        {
            public VibrationRhythm Rhythm;
            public int Step;
            public double Start, End;
            public int Power;
            public bool NormalizedPower;
        }
        private readonly List<RhythmSnapshot> rhythmHistory = new List<RhythmSnapshot>();

        private void OnNewRhythm(object sender, RoutedEventArgs e) { OpenRhythm(null); }

        private void OpenRhythm(UserTriggerPreset saved)
        {
            if (!CanAddTriggerPreset || presetLoadFailed) return;
            StopPresetPreview();
            editingRhythm = saved;
            currentStep = 0;
            rhythmHistory.Clear();
            syncingSequence = true;
            var band = saved?.Pattern.Bands[0] ?? (SupportsVibrationSegments ? SelectedBand : null);
            sequence = saved?.Pattern.Rhythm.Clone() ?? band?.Rhythm?.Clone() ?? RhythmTemplate("Heartbeat");
            SeqName.Text = saved?.Name ?? "";
            SeqDrawLevel.IsChecked = true;
            SeqFrom.Value = band?.StartPercent ?? 10;
            SeqTo.Value = band?.EndPercent ?? 100;
            sequencePower = band?.MediumPercent ?? 100;
            normalizedSequencePower = band?.NormalizedPower ?? false;
            SeqPower.Value = VibrationPower.Display(sequencePower, normalizedSequencePower, legacyBoost);
            SeqSave.Content = Label("Save");
            SeqCopy.Visibility = saved == null ? Visibility.Collapsed : Visibility.Visible;
            PaletteBody.Visibility = Visibility.Collapsed;
            RhythmPanel.Visibility = Visibility.Visible;
            SeqScroll.ScrollToTop();
            SyncSequence();
            SeqName.Focus();
            SeqName.SelectAll();
        }

        private void CloseRhythm()
        {
            if (sequence == null) return;
            if (SeqGraph.IsMouseCaptured) SeqGraph.ReleaseMouseCapture();
            sequence = null;
            editingRhythm = null;
            rhythmHistory.Clear();
            RhythmPanel.Visibility = Visibility.Collapsed;
            PaletteBody.Visibility = Visibility.Visible;
            StopPresetPreview();
        }

        private void OnRhythmBack(object sender, RoutedEventArgs e)
        {
            CloseRhythm();
        }

        private void OnRhythmKey(object sender, KeyEventArgs e)
        {
            if (e.Key == Key.Escape) { OnRhythmBack(null, null); e.Handled = true; }
        }

        private VibrationRhythm RhythmTemplate(string key, VibrationRhythm source = null)
        {
            switch (key)
            {
                case "Pulse":
                    return new VibrationRhythm { StepMs = 64, Levels = new[] { 95, 55, 0, 0 },
                        Frequencies = new[] { 110, 75, 75, 75 } };
                case "Engine":
                    return new VibrationRhythm { StepMs = 40, Levels = new[] { 100, 40, 65, 30, 85, 35, 55, 25 },
                        Frequencies = new[] { 64, 54, 72, 63, 55, 60, 75, 62 } };
                case "Rise":
                    return new VibrationRhythm { StepMs = 120, Smooth = true, Loop = false,
                        Levels = new[] { 10, 20, 32, 46, 60, 72, 90, 100 },
                        Frequencies = new[] { 25, 40, 55, 70, 95, 115, 135, 160 } };
                case "Wave":
                    return new VibrationRhythm { StepMs = 128, Smooth = true,
                        Levels = new[] { 10, 25, 55, 85, 100, 85, 55, 25 },
                        Frequencies = new[] { 45, 50, 70, 110, 130, 110, 70, 50 } };
                case "Surprise":
                    int count = source.Levels.Length;
                    return new VibrationRhythm { StepMs = source.StepMs, Loop = source.Loop, Smooth = source.Smooth,
                        Levels = Enumerable.Range(0, count).Select(i => rhythmRandom.Next(0, 101)).ToArray(),
                        Frequencies = Enumerable.Range(0, count).Select(i => rhythmRandom.Next(15, 161)).ToArray() };
                default:
                    return new VibrationRhythm { StepMs = 88, Levels = new[] { 100, 18, 68, 12, 0, 0, 0, 0 },
                        Frequencies = new[] { 74, 52, 94, 65, 55, 55, 55, 55 } };
            }
        }

        private void RememberSequence(object changedSlider = null, double previous = 0)
        {
            StopPresetPreview();
            if (rhythmHistory.Count == 50) rhythmHistory.RemoveAt(0);
            rhythmHistory.Add(new RhythmSnapshot
            {
                Rhythm = sequence.Clone(), Step = currentStep,
                Start = changedSlider == SeqFrom ? previous : SeqFrom.Value,
                End = changedSlider == SeqTo ? previous : SeqTo.Value,
                Power = sequencePower, NormalizedPower = normalizedSequencePower
            });
        }

        private void OnRhythmTemplate(object sender, RoutedEventArgs e)
        {
            RememberSequence();
            sequence = RhythmTemplate((string)((Button)sender).Tag, sequence);
            currentStep = 0;
            SyncSequence();
        }

        private void OnRhythmUndo(object sender, RoutedEventArgs e)
        {
            if (rhythmHistory.Count == 0) return;
            StopPresetPreview();
            var snapshot = rhythmHistory.Last();
            rhythmHistory.RemoveAt(rhythmHistory.Count - 1);
            syncingSequence = true;
            sequence = snapshot.Rhythm;
            currentStep = snapshot.Step;
            SeqFrom.Value = snapshot.Start;
            SeqTo.Value = snapshot.End;
            sequencePower = snapshot.Power;
            normalizedSequencePower = snapshot.NormalizedPower;
            SeqPower.Value = VibrationPower.Display(sequencePower, normalizedSequencePower, legacyBoost);
            SyncSequence();
        }

        private void OnRhythmReverse(object sender, RoutedEventArgs e)
        {
            RememberSequence();
            Array.Reverse(sequence.Levels);
            Array.Reverse(sequence.Frequencies);
            currentStep = sequence.Levels.Length - 1 - currentStep;
            SyncSequence();
        }

        private void OnRhythmOption(object sender, RoutedEventArgs e)
        {
            RememberSequence();
            sequence.Loop = SeqLoop.IsChecked == true;
            sequence.Smooth = SeqSmooth.IsChecked == true;
            SyncSequence();
        }

        private void OnSequenceSlider(object sender, RoutedPropertyChangedEventArgs<double> e)
        {
            if (syncingSequence || sequence == null) return;
            int value = (int)Math.Round(e.NewValue);
            RememberSequence(sender, e.OldValue);
            if (sender == SeqFrom || sender == SeqTo || sender == SeqPower)
            {
                syncingSequence = true;
                if (sender == SeqPower)
                {
                    sequencePower = value;
                    normalizedSequencePower = true;
                }
                if (SeqFrom.Value >= SeqTo.Value)
                {
                    if (sender == SeqFrom) SeqTo.Value = SeqFrom.Value + 1;
                    else SeqFrom.Value = SeqTo.Value - 1;
                }
            }
            else
            {
                if (sender == SeqSteps) sequence.Resize(value);
                else if (sender == SeqTime) sequence.StepMs = value;
                else if (sender == SeqLevel) sequence.Levels[currentStep] = value;
                else if (sender == SeqHz) sequence.Frequencies[currentStep] = value;
            }
            SyncSequence();
        }

        private void SyncSequence()
        {
            syncingSequence = true;
            int count = sequence.Levels.Length;
            currentStep = Clamp(currentStep, 0, count - 1);
            SeqLoop.IsChecked = sequence.Loop;
            SeqSmooth.IsChecked = sequence.Smooth;
            SeqTime.Value = sequence.StepMs;
            SeqSteps.Value = count;
            SeqLevel.Value = sequence.Levels[currentStep];
            SeqHz.Value = sequence.Frequencies[currentStep];
            SeqTimeValue.Text = Label("RhythmDuration", sequence.StepMs);
            SeqDuration.Text = Label("RhythmTotal", count * sequence.StepMs);
            SeqStepsValue.Text = count.ToString();
            SeqSelected.Text = Label("RhythmStep", currentStep + 1, count);
            SeqLevelValue.Text = sequence.Levels[currentStep] + "%";
            SeqHzValue.Text = Label("RhythmHz", sequence.Frequencies[currentStep]);
            SeqFromValue.Text = SeqFrom.Value + "%";
            SeqToValue.Text = SeqTo.Value + "%";
            SeqPowerValue.Text = SeqPower.Value + "%";
            SeqUndo.IsEnabled = rhythmHistory.Count > 0;
            syncingSequence = false;
            DrawSequence();
            UpdateRhythmActions();
        }

        private void OnRhythmChannel(object sender, RoutedEventArgs e) { DrawSequence(); }
        private void OnRhythmGraphSize(object sender, SizeChangedEventArgs e) { DrawSequence(); }

        private void DrawSequence()
        {
            if (sequence != null) DrawSteps(SeqGraph, sequence, currentStep, SeqDrawHz.IsChecked == true);
        }

        private static void DrawSteps(Canvas graph, VibrationRhythm sequence, int currentStep, bool hz)
        {
            if (sequence == null || graph.ActualWidth <= 0 || graph.ActualHeight <= 26) return;
            graph.Children.Clear();
            var data = hz ? sequence.Frequencies : sequence.Levels;
            double width = graph.ActualWidth / data.Length;
            double height = graph.ActualHeight - 26;
            var normal = new SolidColorBrush(hz ? Color.FromRgb(26, 155, 151) : Color.FromRgb(48, 113, 227));
            var selected = new SolidColorBrush(hz ? Color.FromRgb(86, 230, 199) : Color.FromRgb(121, 185, 255));
            var guide = new SolidColorBrush(Color.FromRgb(37, 57, 91));
            for (int i = 0; i <= 4; ++i)
            {
                double y = 21 + i * height / 4;
                graph.Children.Add(new Line { X2 = graph.ActualWidth, Y1 = y, Y2 = y, Stroke = guide });
            }
            var line = new Polyline { Stroke = Brushes.White, StrokeThickness = 1.6, Opacity = .8 };
            for (int i = 0; i < data.Length; ++i)
            {
                double top = 21 + height * (1 - data[i] / (hz ? 180.0 : 100.0));
                var bar = new Rectangle { Width = Math.Max(1, width - 8), Height = Math.Max(3, 21 + height - top),
                    RadiusX = 4, RadiusY = 4, Fill = i == currentStep ? selected : normal };
                Canvas.SetLeft(bar, i * width + 4);
                Canvas.SetTop(bar, top);
                graph.Children.Add(bar);
                var number = new TextBlock { Text = data[i].ToString(), Foreground = i == currentStep ? selected : Brushes.White,
                    FontWeight = FontWeights.SemiBold, FontSize = 12, Width = width, TextAlignment = TextAlignment.Center };
                Canvas.SetTop(number, top - 19);
                Canvas.SetLeft(number, i * width);
                graph.Children.Add(number);
                line.Points.Add(new Point((i + .5) * width, top + 1));
            }
            if (sequence.Smooth) graph.Children.Add(line);
        }

        private static int GraphIndex(Canvas graph, VibrationRhythm rhythm, Point point)
        {
            int steps = rhythm.Levels.Length;
            return Clamp((int)(point.X * steps / Math.Max(1, graph.ActualWidth)), 0, steps - 1);
        }

        private void OnRhythmDown(object sender, MouseButtonEventArgs e)
        {
            if (sequence == null) return;
            var p = e.GetPosition(SeqGraph);
            currentStep = GraphIndex(SeqGraph, sequence, p);
            if (e.ChangedButton == MouseButton.Left)
            {
                RememberSequence();
                SeqGraph.CaptureMouse();
                PaintStep(p);
            }
            else SyncSequence();
            e.Handled = true;
        }

        private void OnRhythmMove(object sender, MouseEventArgs e)
        {
            if (sequence != null && SeqGraph.IsMouseCaptured && e.LeftButton == MouseButtonState.Pressed)
                PaintStep(e.GetPosition(SeqGraph));
        }

        private void OnRhythmUp(object sender, MouseButtonEventArgs e) { SeqGraph.ReleaseMouseCapture(); }

        private void PaintStep(Point p)
        {
            currentStep = PaintSteps(SeqGraph, sequence, currentStep, SeqDrawHz.IsChecked == true, p);
            SyncSequence();
        }

        private static int PaintSteps(Canvas graph, VibrationRhythm sequence, int currentStep, bool hz, Point p)
        {
            int end = GraphIndex(graph, sequence, p);
            var data = hz ? sequence.Frequencies : sequence.Levels;
            int max = hz ? 180 : 100;
            int value = Clamp((int)Math.Round(max * (1 - (p.Y - 21) / Math.Max(1, graph.ActualHeight - 26))), hz ? 1 : 0, max);
            // Fill skipped bars on a fast drag.
            int distance = Math.Abs(end - currentStep);
            int start = data[currentStep];
            for (int i = 1; i < distance; ++i)
                data[currentStep + i * Math.Sign(end - currentStep)] = start + (value - start) * i / distance;
            data[end] = value;
            return end;
        }

        private void OnRhythmName(object sender, TextChangedEventArgs e)
        {
            if (sequence != null && !syncingSequence) UpdateRhythmActions();
        }

        private string UniqueRhythmName()
        {
            var name = SeqName.Text.Trim();
            for (int i = 2; ; ++i)
            {
                string suffix = " (" + i + ")";
                string copy = name.Substring(0, Math.Min(name.Length, 48 - suffix.Length)) + suffix;
                if (!userPresets.Any(p => string.Equals(copy, p.Name, StringComparison.OrdinalIgnoreCase))) return copy;
            }
        }

        private void UpdateRhythmActions()
        {
            var name = SeqName.Text.Trim();
            bool duplicate = userPresets.Any(p => p != editingRhythm &&
                string.Equals(name, p.Name, StringComparison.OrdinalIgnoreCase));
            bool silent = !sequence.Levels.Any(level => level > 0);
            bool enabled = CanAddTriggerPreset && !silent;
            SeqSave.IsEnabled = enabled && !duplicate && name.Length > 0;
            SeqCopy.IsEnabled = enabled && name.Length > 0 && !duplicate;
            SeqPreview.IsEnabled = (enabled && SupportsVibrationSegments) || presetPreviewRunning;
            SeqPreview.Content = Label(presetPreviewRunning ? "Stop" : "Preview");
            SeqStatus.Foreground = duplicate || silent ? Brushes.Orange : SoftTextBrush;
            SeqStatus.Text = duplicate ? Label("Duplicate") : silent ? Label("Silent") :
                !SupportsVibrationSegments ? Label("RhythmMode") : Label("DesignerHelp");
        }

        private UserTriggerPreset RhythmDraft()
        {
            var name = SeqName.Text.Trim();
            var pattern = new TriggerPattern
            {
                Boost = 100, VibrationOnly = true,
                Clicks = new List<TriggerEffectItem>(), Weapons = new List<TriggerWeaponPresetEffect>(),
                Bands = new List<TriggerVibrationSegment> { new TriggerVibrationSegment
                {
                    StartPercent = (int)SeqFrom.Value, EndPercent = (int)SeqTo.Value,
                    MediumPercent = sequencePower, NormalizedPower = normalizedSequencePower, Frequency = 85
                }}
            };
            pattern.Rhythm = sequence.Clone();
            return new UserTriggerPreset { Name = name.Length == 0 ? Label("RhythmTitle") : name, Pattern = pattern };
        }

        private void OnPreviewRhythm(object sender, RoutedEventArgs e)
        {
            if (presetPreviewRunning) { StopPresetPreview(); return; }
            if (!SeqPreview.IsEnabled || sequence == null || !CanAddTriggerPreset) return;
            _ = PreviewPresetOnGamepadAsync(null, RhythmDraft());
        }

        private void OnSaveRhythm(object sender, RoutedEventArgs e)
        {
            if (sequence == null || !SeqSave.IsEnabled || !CanAddTriggerPreset) return;
            StopPresetPreview();
            if (presetLoadFailed) return;
            var draft = RhythmDraft();
            if (!draft.IsValid()) { SeqStatus.Text = Label("Invalid"); return; }
            var next = userPresets.ToList();
            if (editingRhythm != null && sender != SeqCopy)
                next[next.IndexOf(editingRhythm)] = draft;
            else
            {
                if (editingRhythm != null && string.Equals(editingRhythm.Name, draft.Name, StringComparison.OrdinalIgnoreCase))
                    draft.Name = UniqueRhythmName();
                next.Insert(0, draft);
            }
            try { TriggerPresetLibrary.Save(presetFile, next); }
            catch (Exception ex) { SeqStatus.Text = ex.Message; return; }
            CloseRhythm();
            userPresets = next;
            RefreshPersonalList(draft);
            TabPersonal.IsChecked = true;
            PresetStatus.Text = Label("Saved", draft.Name);
        }
    }
}
