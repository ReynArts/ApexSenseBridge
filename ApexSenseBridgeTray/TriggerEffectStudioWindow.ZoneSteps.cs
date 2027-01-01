using ApexSenseBridgeTray.Services;
using System;
using System.Collections.Generic;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;

namespace ApexSenseBridgeTray
{
    public partial class TriggerEffectStudioWindow
    {
        private TriggerVibrationSegment SelectedBand =>
            selectedVibrationSegmentIndex >= 0 && selectedVibrationSegmentIndex < vibrationSegments.Count
                ? vibrationSegments[selectedVibrationSegmentIndex] : null;

        // A flat preview is just a drawing surface until the first edit.
        // Opening an old profile must not start a rhythm or change its timing.
        private TriggerVibrationSegment zoneOwner;
        private VibrationRhythm zoneSteps;
        private int zoneStep;
        private bool syncingZone;
        private readonly List<RhythmSnapshot> zoneHistory = new List<RhythmSnapshot>();

        private bool CanEditSteps => !syncingZone && SupportsVibrationSegments && CanEditRange &&
            zoneOwner != null && zoneOwner == SelectedBand;

        private void LoadBandSteps(TriggerVibrationSegment band)
        {
            if (!SupportsVibrationSegments || zoneOwner == band) return;
            zoneOwner = band;
            zoneSteps = band.Rhythm ?? VibrationRhythm.Flat(band.Frequency);
            zoneStep = 0;
            zoneHistory.Clear();
            SyncZone();
        }

        private void SyncZone()
        {
            syncingZone = true;
            int count = zoneSteps.Levels.Length;
            zoneStep = Clamp(zoneStep, 0, count - 1);
            ZoneStep.Text = Label("RhythmStep", zoneStep + 1, count);
            ZoneDuration.Text = Label("RhythmTotal", count * zoneSteps.StepMs);
            ZoneLevel.Value = zoneSteps.Levels[zoneStep];
            ZoneHz.Value = zoneSteps.Frequencies[zoneStep];
            ZoneSteps.Value = count;
            ZoneTime.Value = zoneSteps.StepMs;
            ZoneLoop.IsChecked = zoneSteps.Loop;
            ZoneSmooth.IsChecked = zoneSteps.Smooth;
            ZoneLevelValue.Text = zoneSteps.Levels[zoneStep] + "%";
            ZoneHzValue.Text = Label("RhythmHz", zoneSteps.Frequencies[zoneStep]);
            ZoneTimeValue.Text = Label("RhythmDuration", zoneSteps.StepMs);
            ZoneStepsValue.Text = count.ToString();
            ZoneUndo.IsEnabled = zoneHistory.Count > 0;
            syncingZone = false;
            DrawZone();
        }

        private void RememberZone()
        {
            if (zoneHistory.Count == 50) zoneHistory.RemoveAt(0);
            zoneHistory.Add(new RhythmSnapshot { Rhythm = zoneOwner.Rhythm?.Clone(), Step = zoneStep });
        }

        private void ChangeZone(VibrationRhythm rhythm)
        {
            zoneOwner.Rhythm = rhythm;
            zoneSteps = rhythm ?? VibrationRhythm.Flat(zoneOwner.Frequency);
            editorDirty = true;
            SyncZone();
            RefreshSelectedVibrationSegmentText();
            UpdateTriggerVisual();
        }

        private void OnZoneUndo(object sender, RoutedEventArgs e)
        {
            if (!CanEditSteps || zoneHistory.Count == 0) return;
            int last = zoneHistory.Count - 1;
            var snapshot = zoneHistory[last];
            zoneHistory.RemoveAt(last);
            zoneStep = snapshot.Step;
            ChangeZone(snapshot.Rhythm);
        }

        private void OnZoneTemplate(object sender, SelectionChangedEventArgs e)
        {
            if (ZoneTemplate == null || ZoneTemplate.SelectedIndex <= 0) return;
            var key = (string)((ComboBoxItem)ZoneTemplate.SelectedItem).Tag;
            ZoneTemplate.SelectedIndex = 0;
            if (!CanEditSteps) return;
            RememberZone();
            zoneStep = 0;
            ChangeZone(key == "Flat" ? null : RhythmTemplate(key, zoneSteps));
        }

        private void OnZoneReverse(object sender, RoutedEventArgs e)
        {
            if (!CanEditSteps) return;
            RememberZone();
            Array.Reverse(zoneSteps.Levels);
            Array.Reverse(zoneSteps.Frequencies);
            zoneStep = zoneSteps.Levels.Length - 1 - zoneStep;
            ChangeZone(zoneSteps);
        }

        private void OnZoneOption(object sender, RoutedEventArgs e)
        {
            if (!CanEditSteps) return;
            RememberZone();
            zoneSteps.Loop = ZoneLoop.IsChecked == true;
            zoneSteps.Smooth = ZoneSmooth.IsChecked == true;
            ChangeZone(zoneSteps);
        }

        private void OnZoneSlider(object sender, RoutedPropertyChangedEventArgs<double> e)
        {
            if (zoneSteps == null || !CanEditSteps) return;
            RememberZone();
            int value = (int)Math.Round(e.NewValue);
            if (sender == ZoneLevel)
            {
                zoneSteps.Levels[zoneStep] = value;
                ZoneDrawLevel.IsChecked = true;
            }
            else if (sender == ZoneHz)
            {
                zoneSteps.Frequencies[zoneStep] = value;
                ZoneDrawHz.IsChecked = true;
            }
            else if (sender == ZoneTime) zoneSteps.StepMs = value;
            else if (sender == ZoneSteps) zoneSteps.Resize(value);
            ChangeZone(zoneSteps);
        }

        private void DrawZone()
        {
            if (zoneSteps != null) DrawSteps(ZoneGraph, zoneSteps, zoneStep, ZoneDrawHz.IsChecked == true);
        }

        private void OnZoneChannel(object sender, RoutedEventArgs e) { DrawZone(); }
        private void OnZoneSize(object sender, SizeChangedEventArgs e) { DrawZone(); }

        private void OnZoneDown(object sender, MouseButtonEventArgs e)
        {
            if (!CanEditSteps) return;
            var point = e.GetPosition(ZoneGraph);
            if (e.ChangedButton == MouseButton.Left)
            {
                RememberZone();
                ZoneGraph.CaptureMouse();
                zoneStep = GraphIndex(ZoneGraph, zoneSteps, point);
                PaintZone(point);
            }
            else
            {
                zoneStep = GraphIndex(ZoneGraph, zoneSteps, point);
                SyncZone();
            }
            e.Handled = true;
        }

        private void PaintZone(Point point)
        {
            zoneStep = PaintSteps(ZoneGraph, zoneSteps, zoneStep, ZoneDrawHz.IsChecked == true, point);
            ChangeZone(zoneSteps);
        }

        private void OnZoneMove(object sender, MouseEventArgs e)
        {
            if (CanEditSteps && ZoneGraph.IsMouseCaptured && e.LeftButton == MouseButtonState.Pressed)
                PaintZone(e.GetPosition(ZoneGraph));
        }

        private void OnZoneUp(object sender, MouseButtonEventArgs e) { ZoneGraph.ReleaseMouseCapture(); }
    }
}
