using ApexSenseBridgeTray.Common;
using ApexSenseBridgeTray.Models;
using ApexSenseBridgeTray.Services;
using Microsoft.Win32;
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Shapes;
using System.Windows.Threading;

namespace ApexSenseBridgeTray
{
    internal sealed class TriggerTimelineEntry : INotifyPropertyChanged
    {
        private bool isSelected;
        public RecordedTriggerEffect Effect { get; set; }
        public string Title { get; set; }
        public string Detail { get; set; }

        public bool IsSelected
        {
            get { return isSelected; }
            set
            {
                if (isSelected == value) return;
                isSelected = value;
                var handler = PropertyChanged;
                if (handler != null) handler(this, new PropertyChangedEventArgs("IsSelected"));
            }
        }

        public event PropertyChangedEventHandler PropertyChanged;
    }

    public partial class TriggerEffectStudioWindow : Window
    {
        private readonly TraySettings settings;
        private readonly EngineSessionManager sessionManager;
        private readonly ProcessMonitorService monitorService;
        private readonly ControllerTestService testService;
        private readonly DispatcherTimer recordTimer;
        private readonly DispatcherTimer previewTimer;
        private readonly string[] presetNames;
        private TriggerStudioProfiles profiles;
        private TriggerRecordingSession recording;
        private List<RecordedTriggerEffect> recordedEffects = new List<RecordedTriggerEffect>();
        private List<TriggerEffectItem> effectItems = new List<TriggerEffectItem>();
        private RecordedTriggerEffect selectedRecorded;
        private TriggerKickdownProfile selectedModified;
        private bool editingModified;
        private bool editorDirty;
        private bool timelineVisible;
        private readonly Dictionary<string, TriggerKickdownProfile> timelineDrafts =
            new Dictionary<string, TriggerKickdownProfile>(StringComparer.OrdinalIgnoreCase);
        private List<TriggerTimelineEntry> timelineEntries = new List<TriggerTimelineEntry>();
        private bool isLoading;
        private bool playbackRunning;
        private bool stoppingPlayback;
        private bool sessionOperationPending;
        private string lastBridgeError;
        private bool livePositionVisible;
        private int leftPosition;
        private int rightPosition;
        private string recordingGameProcess = string.Empty;
        private string lastForegroundGameProcess = string.Empty;

        private static readonly Brush TrackBrush = Frozen(Color.FromRgb(42, 53, 82));
        private static readonly Brush GameZoneBrush = Frozen(Color.FromArgb(0x55, 0x2E, 0x6B, 0xFF));
        private static readonly Brush BandBrush = Frozen(Color.FromArgb(0xCC, 0x1E, 0x6F, 0xE8));
        private static readonly Brush ClickBrush = Frozen(Color.FromRgb(0xFF, 0xC8, 0x57));
        private static readonly Brush MutedBrush = Frozen(Color.FromRgb(0x6E, 0x79, 0x95));
        private static readonly Brush TextBrush = Frozen(Color.FromRgb(0xF4, 0xF6, 0xFB));
        private static readonly Brush SoftTextBrush = Frozen(Color.FromRgb(0xAA, 0xB4, 0xCC));
        private static readonly Brush LeftIndicatorBrush = Frozen(Color.FromRgb(0x8D, 0xB7, 0xFF));
        private static readonly Brush RightIndicatorBrush = Frozen(Color.FromRgb(0xFF, 0xFF, 0xFF));

        public TriggerEffectStudioWindow(TraySettings settings, EngineSessionManager sessionManager,
                                         ProcessMonitorService monitorService = null)
        {
            this.settings = settings ?? TraySettings.Load();
            this.sessionManager = sessionManager;
            this.monitorService = monitorService;
            InitializeComponent();
            WindowCorners.ApplyRounded(this);

            testService = new ControllerTestService(() => this.settings.SelectedControllerKey);
            profiles = TriggerStudioProfiles.Load(TriggerStudioPaths.ProfilesPath);
            presetNames = TriggerEffectPreset.All
                .Select(preset => LocalizationManager.Get(preset.LocalizationKey))
                .ToArray();

            settings.TriggerStudioGameProcess =
                TriggerGameDetector.NormalizeProcessName(settings.TriggerStudioGameProcess);

            recordTimer = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(250) };
            recordTimer.Tick += (s, e) =>
            {
                if (recording != null && recording.IsRecording)
                {
                    var elapsed = DateTime.Now - recording.StartedAt;
                    TxtRecordTimer.Text = string.Format(CultureInfo.InvariantCulture, "{0:00}:{1:00}",
                        (int)elapsed.TotalMinutes, elapsed.Seconds);
                }
            };
            previewTimer = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(33) };
            previewTimer.Tick += OnPreviewTick;

            Loaded += OnWindowLoaded;
            Closed += OnWindowClosed;
            TxtSelectionHint.Text = LocalizationManager.Get("Loc_TriggerStudioSelectEffect");
            TxtRecordStatus.Text = LocalizationManager.Get("Loc_TriggerStudioRecordHint");
            TxtGamesStatus.Text = LocalizationManager.Get("Loc_TriggerStudioGamesHint");
            RecordPanel.Visibility = Visibility.Visible;
            GamesPanel.Visibility = Visibility.Collapsed;
            EffectList.ItemsSource = recordedEffects;
            SetEditorStatus(string.Empty);
            RefreshGamesUi(settings.TriggerStudioGameProcess, null);
            ClearEditorSelection();
        }

        private static Brush Frozen(Color color)
        {
            var brush = new SolidColorBrush(color);
            brush.Freeze();
            return brush;
        }

        private void OnWindowLoaded(object sender, RoutedEventArgs e)
        {
            GamepadNavigationService.IsNavigationSuspended = true;
            previewTimer.Start();
            if (profiles.HasProfiles && selectedRecorded == null && selectedModified == null)
            {
                TabModified.IsChecked = true;
                OnLeftTabChanged(null, null);
            }
            UpdateTriggerVisual();
        }

        private void OnWindowClosed(object sender, EventArgs e)
        {
            GamepadNavigationService.IsNavigationSuspended = false;
            recordTimer.Stop();
            previewTimer.Stop();
            try
            {
                testService.StopCustomTriggerPlayback();
                testService.Dispose();
            }
            catch { }
        }

        private void OnWindowDrag(object sender, MouseButtonEventArgs e)
        {
            if (e.LeftButton == MouseButtonState.Pressed)
            {
                try { DragMove(); } catch { }
            }
        }

        private void OnCloseClick(object sender, RoutedEventArgs e)
        {
            Close();
        }

        private bool SessionActive
        {
            get { return sessionManager != null && sessionManager.IsSessionActive; }
        }

        private bool Busy
        {
            get { return playbackRunning || stoppingPlayback || sessionOperationPending; }
        }

        private string SelectedGame
        {
            get { return GameCombo == null ? null : GameCombo.SelectedItem as string; }
        }

        private byte SelectedMode
        {
            get
            {
                if (editingModified && selectedModified != null) return selectedModified.Mode;
                if (selectedRecorded != null) return selectedRecorded.Mode;
                return 0;
            }
        }

        private bool IsWeaponEditor
        {
            get { return SelectedMode == 0x25; }
        }

        private void OnLeftTabChanged(object sender, RoutedEventArgs e)
        {
            if (RecordPanel == null || GamesPanel == null) return;
            timelineVisible = false;
            if (TimelinePanel != null) TimelinePanel.Visibility = Visibility.Collapsed;
            ShowSingleTrackVisual();
            UpdatePlaySelectedButton();
            var showGames = TabModified.IsChecked == true;
            RecordPanel.Visibility = showGames ? Visibility.Collapsed : Visibility.Visible;
            GamesPanel.Visibility = showGames ? Visibility.Visible : Visibility.Collapsed;
            if (showGames && IsLoaded)
            {
                RefreshGamesUi(SelectedGame ?? settings.TriggerStudioGameProcess,
                    editingModified && selectedModified != null ? selectedModified.Id : null);
                if (!editingModified && selectedRecorded == null && ModifiedList.Items.Count > 0)
                {
                    isLoading = true;
                    ModifiedList.SelectedIndex = 0;
                    isLoading = false;
                    var first = ModifiedList.SelectedItem as TriggerKickdownProfile;
                    if (first != null) LoadModifiedSelection(first);
                }
            }
        }

        private void UpdateRecordButtons()
        {
            var rec = recording != null && recording.IsRecording;
            BtnRecord.IsEnabled = !rec && !Busy;
            BtnStop.IsEnabled = rec;
        }

        private bool HasEditorSelection
        {
            get { return editingModified ? selectedModified != null : selectedRecorded != null; }
        }

        private bool EditorEditable
        {
            get
            {
                if (editingModified) return selectedModified != null;
                return selectedRecorded != null;
            }
        }

        private void UpdateEditorEnabledState()
        {
            var editable = EditorEditable && !Busy;
            EditorPanel.IsEnabled = editable;
            BtnPlay.IsEnabled = editable;
            BtnStopPlayback.IsEnabled = playbackRunning;
            BtnSave.IsEnabled = editable;
            BtnDelete.IsEnabled = EditorEditable && !Busy && HasSavedProfileForSelection;
            BtnAddEffect.IsEnabled = editable && effectItems.Count < 8;
            ChkApplyBoth.IsEnabled = editable;
            TxtName.IsEnabled = editable;
            EffectList.IsHitTestVisible = !Busy;
            EffectList.Focusable = !Busy;
            ModifiedList.IsHitTestVisible = !Busy;
            ModifiedList.Focusable = !Busy;
            GameCombo.IsEnabled = !Busy;
            BtnRestore.IsEnabled = !Busy && !string.IsNullOrWhiteSpace(SelectedGame) &&
                                   profiles.ForGame(SelectedGame).Count > 0;
            BtnEditAll.IsEnabled = recordedEffects.Count > 0 && !Busy;
            if (BtnExportGame != null)
            {
                BtnExportGame.IsEnabled = !Busy && !string.IsNullOrWhiteSpace(SelectedGame) &&
                                          profiles.ForGame(SelectedGame).Count > 0;
                BtnImportGame.IsEnabled = !Busy && !string.IsNullOrWhiteSpace(SelectedGame);
                BtnExportAll.IsEnabled = !Busy && profiles.HasProfiles;
                BtnImportAll.IsEnabled = !Busy;
            }
            UpdatePlaySelectedButton();
            UpdateRecordButtons();
        }

        private bool HasSavedProfileForSelection
        {
            get
            {
                if (editingModified && selectedModified != null) return true;
                if (selectedRecorded != null)
                {
                    return profiles.FindMatch(selectedRecorded.GameProcess, selectedRecorded.Side,
                        selectedRecorded.Mode, selectedRecorded.Mask, selectedRecorded.Packed) != null;
                }
                return false;
            }
        }

        private static string DraftKey(RecordedTriggerEffect effect)
        {
            return effect == null ? string.Empty
                : (effect.GameProcess ?? string.Empty) + "|" + effect.MatchKey;
        }

        private void CaptureEditorDraft()
        {
            if (selectedRecorded == null || !EditorEditable) return;
            timelineDrafts[DraftKey(selectedRecorded)] = ReadEditorProfile();
        }

        private List<TriggerTimelineEntry> BuildTimelineEntries()
        {
            var ordered = recordedEffects.OrderBy(effect => effect.FirstMs).ToList();
            var entries = new List<TriggerTimelineEntry>();
            if (ordered.Count == 0) return entries;
            var baseMs = ordered.Min(effect => effect.FirstMs);
            for (var index = 0; index < ordered.Count; ++index)
            {
                var effect = ordered[index];
                var seconds = (effect.FirstMs - baseMs) / 1000.0;
                entries.Add(new TriggerTimelineEntry
                {
                    Effect = effect,
                    IsSelected = true,
                    Title = string.Format(
                        LocalizationManager.Get("Loc_TriggerStudioTimelineEntryFormat"),
                        index + 1,
                        seconds.ToString("0.00", CultureInfo.InvariantCulture),
                        effect.Label),
                    Detail = effect.BytesDisplay + " · " + string.Format(
                        LocalizationManager.Get("Loc_TriggerStudioOccurrencesFormat"),
                        effect.Occurrences)
                });
            }
            return entries;
        }

        private void OnEditAllClick(object sender, RoutedEventArgs e)
        {
            if (Busy || recordedEffects.Count == 0) return;
            CaptureEditorDraft();
            timelineEntries = BuildTimelineEntries();
            TimelineList.ItemsSource = null;
            isLoading = true;
            TimelineList.ItemsSource = timelineEntries;
            isLoading = false;
            timelineVisible = true;
            RecordPanel.Visibility = Visibility.Collapsed;
            GamesPanel.Visibility = Visibility.Collapsed;
            TimelinePanel.Visibility = Visibility.Visible;
            if (timelineEntries.Count > 0)
            {
                isLoading = true;
                TimelineList.SelectedIndex = 0;
                isLoading = false;
                selectedModified = null;
                editingModified = false;
                LoadRecordedSelection(timelineEntries[0].Effect);
            }
            UpdateEditorEnabledState();
            UpdateMultiTrackVisibility();
            UpdatePlaySelectedButton();
        }

        private void OnTimelineSelectionChanged(object sender, SelectionChangedEventArgs e)
        {
            if (isLoading) return;
            var entry = TimelineList.SelectedItem as TriggerTimelineEntry;
            if (entry == null) return;
            if (selectedRecorded != null && !ReferenceEquals(selectedRecorded, entry.Effect))
            {
                CaptureEditorDraft();
            }
            selectedModified = null;
            editingModified = false;
            isLoading = true;
            EffectList.SelectedItem = null;
            ModifiedList.SelectedItem = null;
            isLoading = false;
            LoadRecordedSelection(entry.Effect);
            if (timelineVisible) UpdateMultiTrackTracks();
        }

        private void OnTimelineBackClick(object sender, RoutedEventArgs e)
        {
            timelineVisible = false;
            TimelinePanel.Visibility = Visibility.Collapsed;
            RecordPanel.Visibility = Visibility.Visible;
            ShowSingleTrackVisual();
            if (TabRecord != null) TabRecord.IsChecked = true;
            if (selectedRecorded != null) LoadRecordedSelection(selectedRecorded);
            UpdateEditorEnabledState();
        }

        private List<TriggerTimelineEntry> GetSelectedTimelineEntries()
        {
            return timelineEntries.Where(entry => entry.IsSelected).ToList();
        }

        private TriggerKickdownProfile ProfileForTimelineEntry(TriggerTimelineEntry entry)
        {
            var effect = entry.Effect;
            if (selectedRecorded != null && ReferenceEquals(selectedRecorded, effect) &&
                !editingModified && EditorEditable)
            {
                return ReadEditorProfile();
            }
            TriggerKickdownProfile draft;
            if (timelineDrafts.TryGetValue(DraftKey(effect), out draft)) return draft.Clone();
            var saved = profiles.FindMatch(effect.GameProcess, effect.Side, effect.Mode,
                effect.Mask, effect.Packed);
            return saved != null
                ? saved.Clone()
                : profiles.BuildDefault(effect, effect.GameProcess);
        }

        private void UpdatePlaySelectedButton()
        {
            if (BtnPlaySelected == null) return;
            var selected = GetSelectedTimelineEntries();
            var count = selected.Count;
            BtnPlaySelected.Content = count > 0
                ? string.Format(LocalizationManager.Get("Loc_TriggerStudioPlaySelectedFormat"), count)
                : LocalizationManager.Get("Loc_TriggerStudioPlaySelected");
            BtnPlaySelected.IsEnabled = timelineVisible && count > 0 && !Busy;
            if (BtnSelectAll != null)
            {
                var all = timelineEntries.Count > 0 && count == timelineEntries.Count;
                BtnSelectAll.Content = LocalizationManager.Get(all
                    ? "Loc_TriggerStudioClearSelection"
                    : "Loc_TriggerStudioSelectAll");
                BtnSelectAll.IsEnabled = timelineEntries.Count > 0 && !Busy;
            }
        }

        private void ShowSingleTrackVisual()
        {
            if (SingleVisualBorder != null) SingleVisualBorder.Visibility = Visibility.Visible;
            if (MultiTrackBorder != null) MultiTrackBorder.Visibility = Visibility.Collapsed;
        }

        private void UpdateMultiTrackVisibility()
        {
            if (SingleVisualBorder == null || MultiTrackBorder == null) return;
            if (!timelineVisible)
            {
                ShowSingleTrackVisual();
                UpdatePlaySelectedButton();
                return;
            }
            var selected = GetSelectedTimelineEntries();
            if (selected.Count >= 2)
            {
                SingleVisualBorder.Visibility = Visibility.Collapsed;
                MultiTrackBorder.Visibility = Visibility.Visible;
                UpdateMultiTrackTracks();
            }
            else
            {
                ShowSingleTrackVisual();
            }
            UpdatePlaySelectedButton();
        }

        private void RefreshTracksIfNeeded()
        {
            if (isLoading || !timelineVisible || MultiTrackBorder == null ||
                MultiTrackBorder.Visibility != Visibility.Visible)
                return;
            UpdateMultiTrackTracks();
        }

        private void UpdateMultiTrackTracks()
        {
            if (TracksPanel == null || !timelineVisible) return;
            TracksPanel.Children.Clear();
            var selected = GetSelectedTimelineEntries();
            foreach (var entry in selected)
            {
                var profile = ProfileForTimelineEntry(entry);
                var row = new StackPanel { Margin = new Thickness(0, 0, 0, 8) };
                var header = new DockPanel { Margin = new Thickness(0, 0, 0, 3) };
                var meta = MakeText(TriggerEffectStudioService.DescribeProfile(profile),
                    10, MutedBrush);
                DockPanel.SetDock(meta, Dock.Right);
                header.Children.Add(meta);
                header.Children.Add(MakeText(entry.Effect.Label, 11, SoftTextBrush, FontWeights.SemiBold));
                row.Children.Add(header);
                var border = new Border
                {
                    Background = Frozen(Color.FromRgb(0x0C, 0x14, 0x28)),
                    BorderBrush = Frozen(Color.FromRgb(0x1F, 0x2F, 0x52)),
                    BorderThickness = new Thickness(1),
                    CornerRadius = new CornerRadius(6),
                    Padding = new Thickness(4, 3, 4, 3)
                };
                var canvas = new Canvas { Height = 32 };
                border.Child = canvas;
                row.Children.Add(border);
                TracksPanel.Children.Add(row);
                var capturedProfile = profile;
                var capturedEntry = entry;
                canvas.SizeChanged += (s, a) =>
                    DrawTrackTimeline(canvas, capturedEntry, capturedProfile);
                DrawTrackTimeline(canvas, capturedEntry, capturedProfile);
            }
        }

        private void DrawTrackTimeline(Canvas canvas, TriggerTimelineEntry entry,
                                       TriggerKickdownProfile profile)
        {
            var width = canvas.ActualWidth;
            if (width < 40 || profile == null) return;
            canvas.Children.Clear();
            const double left = 4.0;
            var trackWidth = Math.Max(20.0, width - 8.0);
            const double trackY = 8.0;
            const double trackHeight = 16.0;
            var track = new Rectangle
            {
                Width = trackWidth, Height = trackHeight, RadiusX = 6, RadiusY = 6,
                Fill = TrackBrush
            };
            Canvas.SetLeft(track, left);
            Canvas.SetTop(track, trackY);
            canvas.Children.Add(track);

            var mask = entry.Effect.Mask;
            if (mask != 0)
            {
                var zoneWidth = trackWidth / 10.0;
                for (var zone = 0; zone < 10; ++zone)
                {
                    if ((mask & (1 << zone)) == 0) continue;
                    var zoneRect = new Rectangle
                    {
                        Width = Math.Max(1.0, zoneWidth - 1.0), Height = trackHeight,
                        RadiusX = 3, RadiusY = 3, Fill = GameZoneBrush
                    };
                    Canvas.SetLeft(zoneRect, left + zone * zoneWidth + 0.5);
                    Canvas.SetTop(zoneRect, trackY);
                    canvas.Children.Add(zoneRect);
                }
            }
            if (entry.Effect.Mode != 0x25)
            {
                var bandLeft = trackWidth * Clamp(profile.StartPercent, 0, 100) / 100.0;
                var bandRight = trackWidth * Clamp(profile.ClickPercent, 0, 100) / 100.0;
                var band = new Rectangle
                {
                    Width = Math.Max(2.0, bandRight - bandLeft),
                    Height = trackHeight, RadiusX = 6, RadiusY = 6, Fill = BandBrush
                };
                Canvas.SetLeft(band, left + bandLeft);
                Canvas.SetTop(band, trackY);
                canvas.Children.Add(band);
            }
            var positions = (profile.Effects ?? new List<TriggerEffectItem>())
                .Select(item => Clamp(item.PositionPercent, 1, 100))
                .OrderBy(position => position).ToList();
            foreach (var position in positions)
            {
                var x = left + trackWidth * position / 100.0;
                var marker = new Line
                {
                    X1 = x, X2 = x, Y1 = 3, Y2 = trackY + trackHeight + 4,
                    Stroke = ClickBrush, StrokeThickness = 2.5,
                    StrokeStartLineCap = PenLineCap.Round, StrokeEndLineCap = PenLineCap.Round
                };
                canvas.Children.Add(marker);
            }
        }

        private void OnTimelineCheckClicked(object sender, RoutedEventArgs e)
        {
            if (!timelineVisible) return;
            var checkBox = sender as CheckBox;
            var entry = checkBox != null ? checkBox.DataContext as TriggerTimelineEntry : null;
            if (entry != null) entry.IsSelected = checkBox.IsChecked == true;
            var selected = GetSelectedTimelineEntries();
            if (selected.Count == 1)
            {
                isLoading = true;
                TimelineList.SelectedItem = selected[0];
                isLoading = false;
                selectedModified = null;
                editingModified = false;
                LoadRecordedSelection(selected[0].Effect);
            }
            UpdateMultiTrackVisibility();
        }

        private void OnSelectAllClick(object sender, RoutedEventArgs e)
        {
            if (!timelineVisible || timelineEntries.Count == 0) return;
            var selected = GetSelectedTimelineEntries();
            var selectAll = selected.Count != timelineEntries.Count;
            foreach (var entry in timelineEntries) entry.IsSelected = selectAll;
            if (selectAll && timelineEntries.Count == 1)
            {
                isLoading = true;
                TimelineList.SelectedItem = timelineEntries[0];
                isLoading = false;
                LoadRecordedSelection(timelineEntries[0].Effect);
            }
            UpdateMultiTrackVisibility();
        }

        private TriggerKickdownProfile BuildCombinedPreviewProfile(
            List<TriggerTimelineEntry> selected)
        {
            var first = selected[0];
            var merged = new TriggerKickdownProfile
            {
                Game = first.Effect.GameProcess ?? string.Empty,
                Name = first.Effect.GameProcess ?? string.Empty,
                Mode = 0x21,
                SourceSide = first.Effect.Side,
                MatchAnyFeedback = true,
                StartPercent = 100,
                ClickPercent = 1,
                MediumPercent = 0,
                Frequency = 85,
                Effects = new List<TriggerEffectItem>()
            };
            var hasBand = false;
            foreach (var entry in selected)
            {
                var profile = ProfileForTimelineEntry(entry);
                if (entry.Effect.Mode != 0x25)
                {
                    hasBand = true;
                    merged.StartPercent = Math.Min(merged.StartPercent, profile.StartPercent);
                    merged.ClickPercent = Math.Max(merged.ClickPercent, profile.ClickPercent);
                    double equivalent;
                    if (entry.Effect.Mode == 0x26)
                    {
                        var level = Clamp((int)Math.Round(profile.MediumPercent / 300.0 * 8.0), 1, 8);
                        equivalent = level * 100.0;
                    }
                    else if (entry.Effect.Mode == 0x22)
                    {
                        var level = Clamp((int)Math.Round(profile.MediumPercent / 300.0 * 8.0), 1, 8);
                        equivalent = level * 60.0;
                    }
                    else
                    {
                        equivalent = profile.MediumPercent;
                    }
                    merged.MediumPercent = Math.Max(merged.MediumPercent,
                        Clamp((int)Math.Round(equivalent), 0, 300));
                    if (entry.Effect.Mode == 0x26 || entry.Effect.Mode == 0x22)
                        merged.Frequency = profile.Frequency;
                }
                foreach (var item in profile.Effects ?? new List<TriggerEffectItem>())
                {
                    if (merged.Effects.Count >= 8) break;
                    if (merged.Effects.Any(existing =>
                            existing.PositionPercent == item.PositionPercent &&
                            existing.Shape == item.Shape)) continue;
                    merged.Effects.Add(item.Clone());
                }
            }
            if (!hasBand)
            {
                merged.StartPercent = 0;
                merged.ClickPercent = 100;
                merged.MediumPercent = 0;
            }
            else
            {
                merged.StartPercent = Clamp(merged.StartPercent, 0, 99);
                merged.ClickPercent = Clamp(merged.ClickPercent, 1, 100);
                if (merged.StartPercent >= merged.ClickPercent)
                    merged.StartPercent = Math.Max(0, merged.ClickPercent - 1);
            }
            merged.Effects = merged.Effects.OrderBy(item => item.PositionPercent).ToList();
            if (merged.MediumPercent == 0 && merged.Effects.Count == 0)
                merged.MediumPercent = 80;
            return merged;
        }

        private async void OnPlaySelectedClick(object sender, RoutedEventArgs e)
        {
            if (Busy) return;
            var selected = GetSelectedTimelineEntries();
            if (selected.Count == 0) return;
            if (selected.Count == 1)
            {
                isLoading = true;
                TimelineList.SelectedItem = selected[0];
                isLoading = false;
                selectedModified = null;
                editingModified = false;
                LoadRecordedSelection(selected[0].Effect);
                OnPlayClick(null, null);
                return;
            }
            CaptureEditorDraft();
            var mixProfiles = selected.Select(ProfileForTimelineEntry).ToList();
            settings.TriggerStudioGameProcess =
                TriggerGameDetector.NormalizeProcessName(selected[0].Effect.GameProcess);
            settings.Save();

            var hadBridge = SessionActive || (sessionManager != null && sessionManager.IsSessionActive);
            if (hadBridge || (sessionManager != null && sessionManager.IsBusy))
            {
                sessionOperationPending = true;
                UpdateEditorEnabledState();
                SetEditorStatus(LocalizationManager.Get("Loc_TriggerStudioStoppingBridgeForPlay"));
                var stopped = await StopBridgeForPlaybackAsync();
                sessionOperationPending = false;
                UpdateEditorEnabledState();
                if (!stopped)
                {
                    var stopReason = string.IsNullOrWhiteSpace(lastBridgeError)
                        ? LocalizationManager.Get("Loc_TriggerStudioSimulateFailedGeneric")
                        : lastBridgeError;
                    SetEditorStatus(string.Format(
                        LocalizationManager.Get("Loc_TriggerStudioSimulateFailed"), stopReason));
                    return;
                }
            }
            try
            {
                TriggerStudioProfiles.WritePreviewMix(TriggerStudioPaths.PreviewProfilePath, mixProfiles);
            }
            catch (Exception ex)
            {
                SetEditorStatus(string.Format(
                    LocalizationManager.Get("Loc_TriggerStudioSimulateFailed"), ex.Message));
                return;
            }
            var strength = 100;
            try
            {
                strength = settings.GetControllerCalibration("apex6").TriggerStrengthPercent;
            }
            catch { }
            if (!testService.StartMixedTriggerPlayback(
                    TriggerStudioPaths.PreviewProfilePath, strength))
            {
                var reason = testService.LastCliError;
                if (string.IsNullOrWhiteSpace(reason))
                    reason = LocalizationManager.Get("Loc_TriggerStudioSimulateFailedGeneric");
                SetEditorStatus(string.Format(
                    LocalizationManager.Get("Loc_TriggerStudioSimulateFailed"), reason));
                return;
            }
            playbackRunning = true;
            livePositionVisible = false;
            leftPosition = 0;
            rightPosition = 0;
            UpdateEditorEnabledState();
            SetEditorStatus(LocalizationManager.Get("Loc_TriggerStudioSimulatingSelected"));
            UpdateTriggerVisual();
            UpdateMultiTrackTracks();
        }

        private void OnSaveAllClick(object sender, RoutedEventArgs e)
        {
            if (Busy) return;
            if (timelineEntries.Count == 0) timelineEntries = BuildTimelineEntries();
            if (timelineEntries.Count == 0) return;
            CaptureEditorDraft();
            string game = null;
            var savedCount = 0;
            foreach (var entry in timelineEntries)
            {
                var effect = entry.Effect;
                var key = DraftKey(effect);
                TriggerKickdownProfile profile;
                TriggerKickdownProfile draft;
                if (timelineDrafts.TryGetValue(key, out draft))
                {
                    profile = draft.Clone();
                }
                else
                {
                    var existing = profiles.FindMatch(effect.GameProcess, effect.Side,
                        effect.Mode, effect.Mask, effect.Packed);
                    profile = existing ?? profiles.BuildDefault(effect, effect.GameProcess);
                }
                if (string.IsNullOrWhiteSpace(profile.Name))
                {
                    profile.Name = string.IsNullOrWhiteSpace(effect.Name)
                        ? effect.GameProcess : effect.Name;
                }
                profiles.Upsert(profile);
                var stored = profiles.All.FirstOrDefault(item =>
                    string.Equals(item.Id, profile.Id, StringComparison.OrdinalIgnoreCase));
                timelineDrafts[key] = (stored ?? profile).Clone();
                game = profile.Game;
                savedCount++;
            }
            try
            {
                profiles.Save(TriggerStudioPaths.ProfilesPath);
            }
            catch (Exception ex)
            {
                SetEditorStatus(ex.Message);
                return;
            }
            if (!string.IsNullOrWhiteSpace(game))
            {
                settings.TriggerStudioGameProcess = TriggerGameDetector.NormalizeProcessName(game);
                settings.Save();
                RefreshGamesUi(game, null);
            }
            if (selectedRecorded != null)
            {
                editorDirty = false;
                UpdateEditorEnabledState();
            }
            SetEditorStatus(string.Format(
                LocalizationManager.Get("Loc_TriggerStudioSavedAllFormat"), savedCount));
            UpdateMultiTrackTracks();
            UpdatePlaySelectedButton();
        }

        private void SetRecordStatus(string text)
        {
            TxtRecordStatus.Text = text ?? string.Empty;
        }

        private void SetGamesStatus(string text)
        {
            TxtGamesStatus.Text = text ?? string.Empty;
        }

        private void SetEditorStatus(string text)
        {
            TxtEditorStatus.Text = text ?? string.Empty;
        }

        // ---------- Recording ----------

        private async void OnRecordStartClick(object sender, RoutedEventArgs e)
        {
            AppLog.WriteLine("tray_detection.log",
                "[TriggerStudio] Record button pressed: sessionActive=" + SessionActive);
            if (Busy) return;
            if (!SessionActive)
            {
                sessionOperationPending = true;
                UpdateRecordButtons();
                UpdateEditorEnabledState();
                SetRecordStatus(LocalizationManager.Get("Loc_TriggerStudioActivatingBridge"));
                var active = await EnsureBridgeActiveAsync();
                sessionOperationPending = false;
                UpdateRecordButtons();
                UpdateEditorEnabledState();
                if (!active)
                {
                    var reason = string.IsNullOrWhiteSpace(lastBridgeError)
                        ? LocalizationManager.Get("Loc_TriggerStudioBridgeActivationFailedGeneric")
                        : lastBridgeError;
                    SetRecordStatus(string.Format(
                        LocalizationManager.Get("Loc_TriggerStudioBridgeActivationFailed"), reason));
                    return;
                }
                SetRecordStatus(LocalizationManager.Get("Loc_TriggerStudioRecordHint"));
                await WaitForTriggerLogReadyAsync();
            }
            StartRecordingCore();
        }

        private async Task WaitForTriggerLogReadyAsync()
        {
            for (var attempt = 0; attempt < 25; ++attempt)
            {
                try
                {
                    if (File.Exists(TriggerStudioPaths.EventLogPath))
                    {
                        await Task.Delay(250);
                        return;
                    }
                }
                catch { }
                await Task.Delay(100);
            }
        }

        private void StartRecordingCore()
        {
            if (!SessionActive)
            {
                SetRecordStatus(LocalizationManager.Get("Loc_TriggerStudioNotActive"));
                return;
            }
            recording = new TriggerRecordingSession(TriggerStudioPaths.EventLogPath);
            recording.Start();
            recordedEffects = new List<RecordedTriggerEffect>();
            timelineDrafts.Clear();
            timelineEntries = new List<TriggerTimelineEntry>();
            timelineVisible = false;
            if (TimelinePanel != null) TimelinePanel.Visibility = Visibility.Collapsed;
            ShowSingleTrackVisual();
            UpdatePlaySelectedButton();
            EffectList.ItemsSource = recordedEffects;
            TxtRecordTimer.Text = "00:00";
            SetEditorStatus(string.Empty);
            recordingGameProcess = TriggerGameDetector.DetectKnownGameProcess(monitorService)
                                   ?? TriggerGameDetector.DetectLargestWindowProcess()
                                   ?? settings.TriggerStudioGameProcess
                                   ?? string.Empty;
            recordingGameProcess = TriggerGameDetector.NormalizeProcessName(recordingGameProcess);
            lastForegroundGameProcess = string.Empty;
            ClearEditorSelection();
            recordTimer.Start();
            UpdateRecordButtons();
            SetRecordStatus(LocalizationManager.Get("Loc_TriggerStudioRecording"));
            UpdateTriggerVisual();
        }

        private void OnRecordStopClick(object sender, RoutedEventArgs e)
        {
            if (recording == null) return;
            recordTimer.Stop();
            var effects = recording.Stop();
            recording = null;
            recordedEffects = effects != null
                ? new List<RecordedTriggerEffect>(effects)
                : new List<RecordedTriggerEffect>();
            timelineDrafts.Clear();
            timelineEntries = new List<TriggerTimelineEntry>();
            timelineVisible = false;
            if (TimelinePanel != null) TimelinePanel.Visibility = Visibility.Collapsed;
            ShowSingleTrackVisual();
            UpdatePlaySelectedButton();

            var game = lastForegroundGameProcess;
            if (string.IsNullOrWhiteSpace(game)) game = TriggerGameDetector.DetectKnownGameProcess(monitorService);
            if (string.IsNullOrWhiteSpace(game)) game = TriggerGameDetector.DetectLargestWindowProcess();
            if (string.IsNullOrWhiteSpace(game)) game = recordingGameProcess;
            if (string.IsNullOrWhiteSpace(game)) game = settings.TriggerStudioGameProcess;
            game = TriggerGameDetector.NormalizeProcessName(game);
            if (string.IsNullOrWhiteSpace(game)) game = "unknown.exe";
            foreach (var effect in recordedEffects)
            {
                effect.GameProcess = game;
                effect.Name = game;
            }
            settings.TriggerStudioGameProcess = game;
            settings.Save();

            EffectList.ItemsSource = null;
            EffectList.ItemsSource = recordedEffects;
            RefreshGamesUi(game, null);
            AppLog.WriteLine("tray_detection.log",
                "[TriggerStudio] Stop button: effects=" + recordedEffects.Count +
                ", game=" + game);

            if (recordedEffects.Count == 0)
            {
                SetRecordStatus(LocalizationManager.Get("Loc_TriggerStudioNoEvents"));
                ClearEditorSelection();
                UpdateRecordButtons();
                return;
            }
            SetRecordStatus(string.Format(
                LocalizationManager.Get("Loc_TriggerStudioRecordedFormat"), recordedEffects.Count));
            var preferred = recordedEffects.FirstOrDefault(item => item.IsLocalizedFeedback)
                            ?? recordedEffects.FirstOrDefault(item => item.IsFeedback)
                            ?? recordedEffects.First();
            selectedModified = null;
            editingModified = false;
            isLoading = true;
            ModifiedList.SelectedItem = null;
            EffectList.SelectedItem = preferred;
            isLoading = false;
            LoadRecordedSelection(preferred);
            UpdateRecordButtons();
        }

        // ---------- Games and modified triggers ----------

        private void RefreshGamesUi(string selectGame, string selectProfileId)
        {
            if (GameCombo == null || ModifiedList == null) return;
            var games = new List<string>();
            foreach (var game in profiles.Games) games.Add(game);
            var preferred = TriggerGameDetector.NormalizeProcessName(selectGame);
            if (string.IsNullOrWhiteSpace(preferred))
                preferred = TriggerGameDetector.NormalizeProcessName(settings.TriggerStudioGameProcess);
            if (string.IsNullOrWhiteSpace(preferred) && !string.IsNullOrWhiteSpace(selectedRecorded?.GameProcess))
                preferred = selectedRecorded.GameProcess;
            foreach (var recording in recordedEffects)
            {
                if (!string.IsNullOrWhiteSpace(recording.GameProcess))
                {
                    if (!games.Any(item => string.Equals(item, recording.GameProcess, StringComparison.OrdinalIgnoreCase)))
                        games.Add(recording.GameProcess);
                }
            }
            if (!string.IsNullOrWhiteSpace(preferred) &&
                !games.Any(item => string.Equals(item, preferred, StringComparison.OrdinalIgnoreCase)))
            {
                games.Add(preferred);
            }
            games = games.OrderBy(item => item, StringComparer.OrdinalIgnoreCase).ToList();

            isLoading = true;
            GameCombo.ItemsSource = games;
            string targetGame = games.FirstOrDefault(item =>
                string.Equals(item, preferred, StringComparison.OrdinalIgnoreCase));
            if (targetGame == null && games.Count > 0) targetGame = games[0];
            GameCombo.SelectedItem = targetGame;
            isLoading = false;
            PopulateModifiedList(targetGame, selectProfileId);
        }

        private void PopulateModifiedList(string game, string selectProfileId)
        {
            if (ModifiedList == null) return;
            var items = profiles.ForGame(game);
            isLoading = true;
            ModifiedList.ItemsSource = items;
            TriggerKickdownProfile target = null;
            if (!string.IsNullOrWhiteSpace(selectProfileId))
            {
                target = items.FirstOrDefault(item =>
                    string.Equals(item.Id, selectProfileId, StringComparison.OrdinalIgnoreCase));
            }
            ModifiedList.SelectedItem = target;
            isLoading = false;
            if (items.Count == 0)
            {
                SetGamesStatus(string.IsNullOrWhiteSpace(game)
                    ? LocalizationManager.Get("Loc_TriggerStudioNoModifiedYet")
                    : string.Format(LocalizationManager.Get("Loc_TriggerStudioNoModifiedForGame"), game));
            }
            else
            {
                SetGamesStatus(string.Format(
                    LocalizationManager.Get("Loc_TriggerStudioModifiedCountFormat"), game, items.Count));
            }
            UpdateEditorEnabledState();
        }

        private void OnGameSelectionChanged(object sender, SelectionChangedEventArgs e)
        {
            if (isLoading) return;
            var game = GameCombo.SelectedItem as string;
            if (string.IsNullOrWhiteSpace(game)) return;
            settings.TriggerStudioGameProcess = TriggerGameDetector.NormalizeProcessName(game);
            settings.Save();
            PopulateModifiedList(game, null);
            if (editingModified && selectedModified != null &&
                !string.Equals(selectedModified.Game, game, StringComparison.OrdinalIgnoreCase))
            {
                ClearEditorSelection();
            }
            UpdateEditorEnabledState();
        }

        private void OnModifiedSelectionChanged(object sender, SelectionChangedEventArgs e)
        {
            if (isLoading) return;
            var item = ModifiedList.SelectedItem as TriggerKickdownProfile;
            if (item == null) return;
            selectedRecorded = null;
            isLoading = true;
            EffectList.SelectedItem = null;
            isLoading = false;
            LoadModifiedSelection(item);
        }

        private void OnRecordedSelectionChanged(object sender, SelectionChangedEventArgs e)
        {
            if (isLoading) return;
            var item = EffectList.SelectedItem as RecordedTriggerEffect;
            if (item == null) return;
            selectedModified = null;
            editingModified = false;
            isLoading = true;
            ModifiedList.SelectedItem = null;
            isLoading = false;
            LoadRecordedSelection(item);
        }

        private static string SafeConfigFileName(string game)
        {
            var invalid = System.IO.Path.GetInvalidFileNameChars();
            var raw = string.IsNullOrWhiteSpace(game) ? "all-games" : game.Trim();
            return new string(raw.Select(ch => invalid.Contains(ch) ? '_' : ch).ToArray());
        }

        private void SetConfigStatus(string message)
        {
            SetGamesStatus(message);
            SetEditorStatus(message);
        }

        private void OnExportGameClick(object sender, RoutedEventArgs e)
        {
            ExportConfig(SelectedGame);
        }

        private void OnExportAllClick(object sender, RoutedEventArgs e)
        {
            ExportConfig(null);
        }

        private void ExportConfig(string game)
        {
            if (Busy) return;
            var scoped = !string.IsNullOrWhiteSpace(game);
            if (scoped && string.IsNullOrWhiteSpace(SelectedGame))
            {
                SetConfigStatus(LocalizationManager.Get("Loc_TriggerStudioConfigNoSelectedGame"));
                return;
            }
            var count = scoped ? profiles.ForGame(SelectedGame).Count : profiles.All.Count;
            if (count == 0)
            {
                SetConfigStatus(LocalizationManager.Get("Loc_TriggerStudioConfigNoProfiles"));
                return;
            }
            var dialog = new SaveFileDialog
            {
                Title = LocalizationManager.Get("Loc_TriggerStudioExportDialogTitle"),
                Filter = "ApexSenseBridge vibration config (*.ini)|*.ini|All files (*.*)|*.*",
                DefaultExt = ".ini",
                AddExtension = true,
                OverwritePrompt = true,
                FileName = scoped
                    ? "ApexSenseBridge-" + SafeConfigFileName(SelectedGame) + ".ini"
                    : "ApexSenseBridge-all-games.ini",
                InitialDirectory = Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments)
            };
            if (dialog.ShowDialog(this) != true) return;
            try
            {
                var exported = profiles.Export(dialog.FileName, scoped ? SelectedGame : null);
                if (exported == 0)
                {
                    SetConfigStatus(LocalizationManager.Get("Loc_TriggerStudioConfigNoProfiles"));
                    return;
                }
                SetConfigStatus(string.Format(
                    LocalizationManager.Get("Loc_TriggerStudioConfigExportedFormat"),
                    exported, dialog.FileName));
            }
            catch (Exception ex)
            {
                SetConfigStatus(ex.Message);
            }
        }

        private void OnImportGameClick(object sender, RoutedEventArgs e)
        {
            ImportConfig(SelectedGame);
        }

        private void OnImportAllClick(object sender, RoutedEventArgs e)
        {
            ImportConfig(null);
        }

        private void ImportConfig(string targetGame)
        {
            if (Busy) return;
            if (!string.IsNullOrWhiteSpace(targetGame) && string.IsNullOrWhiteSpace(SelectedGame))
            {
                SetConfigStatus(LocalizationManager.Get("Loc_TriggerStudioConfigNoSelectedGame"));
                return;
            }
            var dialog = new OpenFileDialog
            {
                Title = LocalizationManager.Get("Loc_TriggerStudioImportDialogTitle"),
                Filter = "ApexSenseBridge vibration config (*.ini)|*.ini|All files (*.*)|*.*",
                CheckFileExists = true,
                Multiselect = false,
                InitialDirectory = Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments)
            };
            if (dialog.ShowDialog(this) != true) return;
            string error;
            IList<string> affected;
            int imported;
            try
            {
                imported = profiles.Import(dialog.FileName, targetGame, out error, out affected);
                if (imported == 0)
                {
                    var message = string.Equals(error, "no_profiles", StringComparison.Ordinal)
                        ? LocalizationManager.Get("Loc_TriggerStudioConfigEmptyFile")
                        : LocalizationManager.Get("Loc_TriggerStudioConfigInvalidFile");
                    SetConfigStatus(string.Format(
                        LocalizationManager.Get("Loc_TriggerStudioConfigImportFailed"), message));
                    return;
                }
                profiles.Save(TriggerStudioPaths.ProfilesPath);
            }
            catch (Exception ex)
            {
                SetConfigStatus(string.Format(
                    LocalizationManager.Get("Loc_TriggerStudioConfigImportFailed"), ex.Message));
                return;
            }
            foreach (var key in timelineDrafts
                .Where(pair => affected.Any(game =>
                    string.Equals(pair.Value.Game, game, StringComparison.OrdinalIgnoreCase) ||
                    string.Equals(pair.Value.Game, SelectedGame, StringComparison.OrdinalIgnoreCase)))
                .Select(pair => pair.Key).ToList())
            {
                timelineDrafts.Remove(key);
            }
            var firstGame = targetGame ?? affected.FirstOrDefault();
            var firstProfile = profiles.ForGame(firstGame).FirstOrDefault();
            if (!string.IsNullOrWhiteSpace(firstGame))
            {
                settings.TriggerStudioGameProcess =
                    TriggerGameDetector.NormalizeProcessName(firstGame);
                settings.Save();
            }
            ClearEditorSelection();
            RefreshGamesUi(firstGame, firstProfile != null ? firstProfile.Id : null);
            if (firstProfile != null)
            {
                var target = ModifiedList.Items.OfType<TriggerKickdownProfile>().FirstOrDefault(item =>
                    string.Equals(item.Id, firstProfile.Id, StringComparison.OrdinalIgnoreCase));
                if (target != null)
                {
                    isLoading = true;
                    ModifiedList.SelectedItem = target;
                    isLoading = false;
                    LoadModifiedSelection(target);
                }
            }
            SetConfigStatus(string.Format(
                LocalizationManager.Get("Loc_TriggerStudioConfigImportedFormat"),
                imported, string.Join(", ", affected)));
        }

        private void OnRestoreClick(object sender, RoutedEventArgs e)
        {
            if (Busy) return;
            var game = SelectedGame;
            if (string.IsNullOrWhiteSpace(game))
            {
                SetEditorStatus(LocalizationManager.Get("Loc_TriggerStudioNoGameSelected"));
                return;
            }
            var removed = profiles.DeleteGame(game);
            foreach (var key in timelineDrafts
                .Where(pair => string.Equals(pair.Value.Game, game, StringComparison.OrdinalIgnoreCase))
                .Select(pair => pair.Key).ToList())
            {
                timelineDrafts.Remove(key);
            }
            try
            {
                profiles.Save(TriggerStudioPaths.ProfilesPath);
            }
            catch (Exception ex)
            {
                SetEditorStatus(ex.Message);
                return;
            }
            var previousModified = editingModified ? selectedModified : null;
            var previousRecorded = selectedRecorded;
            selectedModified = null;
            editingModified = false;
            if (previousModified != null &&
                string.Equals(previousModified.Game, game, StringComparison.OrdinalIgnoreCase))
            {
                ClearEditorSelection();
            }
            RefreshGamesUi(game, null);
            if (previousRecorded != null &&
                string.Equals(previousRecorded.GameProcess, game, StringComparison.OrdinalIgnoreCase))
            {
                selectedModified = null;
                editingModified = false;
                selectedRecorded = previousRecorded;
                LoadRecordedSelection(previousRecorded);
            }
            var message = string.Format(LocalizationManager.Get("Loc_TriggerStudioRestoredFormat"), game);
            SetGamesStatus(message);
            SetEditorStatus(message);
            UpdateEditorEnabledState();
        }

        // ---------- Editor selection ----------

        private void ClearEditorSelection()
        {
            selectedRecorded = null;
            selectedModified = null;
            editingModified = false;
            isLoading = true;
            if (EffectList != null) EffectList.SelectedItem = null;
            if (ModifiedList != null) ModifiedList.SelectedItem = null;
            isLoading = false;
            if (TxtName == null) return;
            TxtName.Text = string.Empty;
            TxtGameInfo.Text = string.Empty;
            TxtSelectedEffect.Text = string.Empty;
            TxtRawBytes.Text = string.Empty;
            TxtSelectionHint.Text = LocalizationManager.Get("Loc_TriggerStudioSelectEffect");
            editorDirty = false;
            EditorPanel.Visibility = Visibility.Visible;
            TxtNotEditable.Visibility = Visibility.Collapsed;
            isLoading = true;
            ChkApplyBoth.IsChecked = false;
            isLoading = false;
            UpdateTriggerTargetBadge();
            effectItems = new List<TriggerEffectItem>();
            BuildEffectRows();
            TxtNoEffects.Visibility = Visibility.Collapsed;
            UpdateEditorEnabledState();
            UpdateValueLabels();
            UpdateTriggerVisual();
        }

        private void LoadRecordedSelection(RecordedTriggerEffect effect)
        {
            if (effect == null) { ClearEditorSelection(); return; }
            selectedRecorded = effect;
            selectedModified = null;
            editingModified = false;
            TxtNotEditable.Visibility = Visibility.Collapsed;
            if (string.IsNullOrWhiteSpace(effect.GameProcess))
            {
                effect.GameProcess = TriggerGameDetector.NormalizeProcessName(
                    settings.TriggerStudioGameProcess);
            }
            if (string.IsNullOrWhiteSpace(effect.Name)) effect.Name = effect.GameProcess;

            TriggerKickdownProfile draft;
            var fromDraft = timelineDrafts.TryGetValue(DraftKey(effect), out draft);
            var saved = profiles.FindMatch(effect.GameProcess, effect.Side, effect.Mode,
                effect.Mask, effect.Packed);
            var profile = fromDraft
                ? draft.Clone()
                : (saved ?? profiles.BuildDefault(effect, effect.GameProcess));
            TxtSelectedEffect.Text = effect.Label;
            TxtRawBytes.Text = effect.BytesDisplay;
            TxtSelectionHint.Text = string.Format(
                LocalizationManager.Get("Loc_TriggerStudioOccurrencesFormat"), effect.Occurrences);
            EditorPanel.Visibility = Visibility.Visible;
            PopulateEditor(profile);
            TxtName.Text = profile.Name;
            ChkApplyBoth.IsChecked = profile.MatchAnyFeedback;
            UpdateTriggerTargetBadge();
            TxtGameInfo.Text = FormatGameInfo(effect.GameProcess, effect.BytesDisplay);
            editorDirty = fromDraft;
            UpdateEditorEnabledState();
        }

        private void LoadModifiedSelection(TriggerKickdownProfile profile)
        {
            if (profile == null) { ClearEditorSelection(); return; }
            selectedModified = profile.Clone();
            selectedRecorded = null;
            editingModified = true;
            TxtNotEditable.Visibility = Visibility.Collapsed;
            EditorPanel.Visibility = Visibility.Visible;
            TxtSelectedEffect.Text = profile.DisplayName;
            TxtRawBytes.Text = profile.EffectId;
            TxtSelectionHint.Text = profile.Game;
            PopulateEditor(profile);
            TxtName.Text = profile.Name;
            ChkApplyBoth.IsChecked = profile.MatchAnyFeedback;
            UpdateTriggerTargetBadge();
            TxtGameInfo.Text = FormatGameInfo(profile.Game, profile.EffectId);
            editorDirty = false;
            UpdateEditorEnabledState();
        }

        private string FormatGameInfo(string game, string effectId)
        {
            var gameText = string.IsNullOrWhiteSpace(game)
                ? LocalizationManager.Get("Loc_TriggerStudioUnknownGame")
                : game;
            return string.Format(LocalizationManager.Get("Loc_TriggerStudioGameInfoFormat"),
                gameText, effectId ?? string.Empty);
        }

        private void PopulateEditor(TriggerKickdownProfile profile)
        {
            isLoading = true;
            try
            {
                var weapon = profile.Mode == 0x25;
                BandPanel.Visibility = weapon ? Visibility.Collapsed : Visibility.Visible;
                TxtEffectsTitle.Text = LocalizationManager.Get(weapon
                    ? "Loc_TriggerStudioWeaponEffectsTitle"
                    : "Loc_TriggerStudioEffectsTitle");
                TxtEffectsHint.Text = LocalizationManager.Get(weapon
                    ? "Loc_TriggerStudioWeaponEffectsHint"
                    : "Loc_TriggerStudioEffectsHint");
                SliderStart.Value = weapon ? 0 : Clamp(profile.StartPercent, 0, 99);
                SliderEnd.Value = weapon ? 100 : Clamp(profile.ClickPercent, 1, 100);
                if (SliderStart.Value >= SliderEnd.Value)
                    SliderStart.Value = Math.Max(0, SliderEnd.Value - 1);
                SliderMedium.Value = weapon ? 0 : Clamp(profile.MediumPercent, 0, 300);
                SliderFrequency.Value = weapon ? 85 : Clamp(profile.Frequency, 1, 180);
                effectItems = new List<TriggerEffectItem>();
                if (profile.Effects != null)
                {
                    foreach (var item in profile.Effects.OrderBy(item => item.PositionPercent))
                        effectItems.Add(item.Clone());
                }
                BuildEffectRows();
            }
            finally
            {
                isLoading = false;
            }
            UpdateValueLabels();
            UpdateTriggerVisual();
        }

        private static int Clamp(int value, int minimum, int maximum)
        {
            return Math.Max(minimum, Math.Min(maximum, value));
        }

        private void OnEditorValueChanged(object sender, RoutedPropertyChangedEventArgs<double> e)
        {
            if (isLoading || !IsLoaded) return;
            if (sender == SliderEnd && SliderEnd.Value <= SliderStart.Value)
            {
                isLoading = true;
                SliderStart.Value = Math.Max(0, SliderEnd.Value - 1);
                isLoading = false;
            }
            else if (sender == SliderStart && SliderStart.Value >= SliderEnd.Value)
            {
                isLoading = true;
                SliderEnd.Value = Math.Min(100, SliderStart.Value + 1);
                isLoading = false;
            }
            editorDirty = true;
            UpdateValueLabels();
            UpdateTriggerVisual();
        }

        private void OnNameChanged(object sender, TextChangedEventArgs e)
        {
        }

        private void OnApplyBothChanged(object sender, RoutedEventArgs e)
        {
            if (isLoading || !IsLoaded) return;
            UpdateTriggerVisual();
            UpdateTriggerTargetBadge();
        }

        private void UpdateTriggerTargetBadge()
        {
            if (TxtTriggerTargetBadge == null) return;
            string side = null;
            if (selectedRecorded != null) side = selectedRecorded.Side;
            else if (selectedModified != null) side = selectedModified.SourceSide;
            string label = ChkApplyBoth.IsChecked == true || side == null
                ? "L + R"
                : (string.Equals(side, "lt", StringComparison.OrdinalIgnoreCase) ? "L" : "R");
            TxtTriggerTargetBadge.Text = "APEX 6 Pro · " + label;
        }

        private void UpdateValueLabels()
        {
            TxtStartValue.Text = ((int)Math.Round(SliderStart.Value)).ToString(CultureInfo.InvariantCulture) + "%";
            TxtEndValue.Text = ((int)Math.Round(SliderEnd.Value)).ToString(CultureInfo.InvariantCulture) + "%";
            TxtMediumValue.Text = ((int)Math.Round(SliderMedium.Value)).ToString(CultureInfo.InvariantCulture) + "%";
            TxtFrequencyValue.Text = ((int)Math.Round(SliderFrequency.Value)).ToString(CultureInfo.InvariantCulture) + " Hz";
        }

        private void OnAddEffectClick(object sender, RoutedEventArgs e)
        {
            if (Busy || !EditorEditable) return;
            if (effectItems.Count >= 8)
            {
                SetEditorStatus(LocalizationManager.Get("Loc_TriggerStudioEffectLimit"));
                return;
            }
            int position;
            if (IsWeaponEditor)
            {
                if (effectItems.Count == 0)
                {
                    position = selectedRecorded != null
                        ? selectedRecorded.DefaultWeaponPositionPercent
                        : 50;
                }
                else
                {
                    position = Clamp(effectItems.Max(item => item.PositionPercent) + 10, 1, 100);
                }
            }
            else
            {
                position = effectItems.Count == 0
                    ? Clamp((int)Math.Round(SliderEnd.Value), 1, 100)
                    : Clamp(effectItems.Max(item => item.PositionPercent) + 10, 1, 100);
            }
            effectItems.Add(new TriggerEffectItem
            {
                PositionPercent = position,
                Shape = IsWeaponEditor ? 1 : 0,
                StrengthPercent = 100
            });
            effectItems = effectItems.OrderBy(item => item.PositionPercent).ToList();
            editorDirty = true;
            BuildEffectRows();
            UpdateEditorEnabledState();
            UpdateTriggerVisual();
        }

        private void BuildEffectRows()
        {
            if (EffectsPanel == null) return;
            EffectsPanel.Children.Clear();
            for (var index = 0; index < effectItems.Count; ++index)
            {
                var item = effectItems[index];
                var grid = new Grid { Margin = new Thickness(0, 2, 0, 2), Height = 28 };
                grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(24) });
                grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(130) });
                grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(42) });
                grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(190) });
                grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(100) });
                grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(42) });
                grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(26) });

                var number = MakeText((index + 1).ToString(CultureInfo.InvariantCulture), 11, MutedBrush);
                number.HorizontalAlignment = HorizontalAlignment.Center;
                number.VerticalAlignment = VerticalAlignment.Center;
                Grid.SetColumn(number, 0);
                grid.Children.Add(number);

                var positionSlider = new Slider
                {
                    Minimum = 1, Maximum = 100, TickFrequency = 1, IsSnapToTickEnabled = true,
                    Value = Clamp(item.PositionPercent, 1, 100),
                    Style = (Style)FindResource("EffectSlider"),
                    VerticalAlignment = VerticalAlignment.Center,
                    Margin = new Thickness(0, 0, 6, 0)
                };
                Grid.SetColumn(positionSlider, 1);
                grid.Children.Add(positionSlider);

                var positionValue = MakeText(
                    Clamp(item.PositionPercent, 1, 100).ToString(CultureInfo.InvariantCulture) + "%",
                    11.5, TextBrush, FontWeights.SemiBold);
                positionValue.HorizontalAlignment = HorizontalAlignment.Right;
                positionValue.VerticalAlignment = VerticalAlignment.Center;
                Grid.SetColumn(positionValue, 2);
                grid.Children.Add(positionValue);

                var preset = new ComboBox
                {
                    ItemsSource = presetNames,
                    SelectedIndex = Clamp(item.Shape, 0, presetNames.Length - 1),
                    Style = (Style)FindResource("StudioCombo"),
                    VerticalAlignment = VerticalAlignment.Center,
                    Margin = new Thickness(4, 0, 6, 0)
                };
                Grid.SetColumn(preset, 3);
                grid.Children.Add(preset);

                var strengthSlider = new Slider
                {
                    Minimum = 0, Maximum = 200, TickFrequency = 5, IsSnapToTickEnabled = true,
                    Value = Clamp(item.StrengthPercent, 0, 200),
                    Style = (Style)FindResource("EffectSlider"),
                    VerticalAlignment = VerticalAlignment.Center,
                    Margin = new Thickness(0, 0, 6, 0)
                };
                Grid.SetColumn(strengthSlider, 4);
                grid.Children.Add(strengthSlider);

                var strengthValue = MakeText(
                    Clamp(item.StrengthPercent, 0, 200).ToString(CultureInfo.InvariantCulture) + "%",
                    11.5, TextBrush, FontWeights.SemiBold);
                strengthValue.HorizontalAlignment = HorizontalAlignment.Right;
                strengthValue.VerticalAlignment = VerticalAlignment.Center;
                Grid.SetColumn(strengthValue, 5);
                grid.Children.Add(strengthValue);

                var remove = new Button
                {
                    Content = "\u2715",
                    Style = (Style)FindResource("StudioRemoveButton"),
                    Width = 24, Height = 24,
                    VerticalAlignment = VerticalAlignment.Center,
                    ToolTip = LocalizationManager.Get("Loc_TriggerStudioRemoveEffect")
                };
                Grid.SetColumn(remove, 6);
                grid.Children.Add(remove);

                positionSlider.ValueChanged += (s, args) =>
                {
                    if (isLoading) return;
                    item.PositionPercent = Clamp((int)Math.Round(positionSlider.Value), 1, 100);
                    positionValue.Text = item.PositionPercent.ToString(CultureInfo.InvariantCulture) + "%";
                    editorDirty = true;
                    UpdateTriggerVisual();
                };
                preset.SelectionChanged += (s, args) =>
                {
                    if (isLoading) return;
                    item.Shape = Clamp(preset.SelectedIndex, 0, presetNames.Length - 1);
                    editorDirty = true;
                    UpdateTriggerVisual();
                };
                strengthSlider.ValueChanged += (s, args) =>
                {
                    if (isLoading) return;
                    item.StrengthPercent = Clamp((int)Math.Round(strengthSlider.Value), 0, 200);
                    strengthValue.Text = item.StrengthPercent.ToString(CultureInfo.InvariantCulture) + "%";
                    editorDirty = true;
                    UpdateTriggerVisual();
                };
                remove.Click += (s, args) =>
                {
                    if (isLoading || Busy) return;
                    effectItems.Remove(item);
                    editorDirty = true;
                    BuildEffectRows();
                    UpdateEditorEnabledState();
                    UpdateTriggerVisual();
                };

                EffectsPanel.Children.Add(grid);
            }
            TxtNoEffects.Text = LocalizationManager.Get(IsWeaponEditor
                ? "Loc_TriggerStudioWeaponNoEffects"
                : "Loc_TriggerStudioNoEffects");
            TxtNoEffects.Visibility = effectItems.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
            if (BtnAddEffect != null)
            {
                BtnAddEffect.IsEnabled = effectItems.Count < 8 && EditorEditable && !Busy;
            }
        }

        private TriggerKickdownProfile ReadEditorProfile()
        {
            if (!HasEditorSelection) return null;
            if (editingModified && selectedModified != null)
            {
                var profile = selectedModified.Clone();
                profile.Name = string.IsNullOrWhiteSpace(TxtName.Text)
                    ? (string.IsNullOrWhiteSpace(profile.Game) ? "unknown.exe" : profile.Game)
                    : TxtName.Text.Trim();
                profile.MatchAnyFeedback = ChkApplyBoth.IsChecked == true;
                ApplyBandFields(profile);
                profile.Effects = effectItems.Select(item => item.Clone())
                    .OrderBy(item => item.PositionPercent).ToList();
                return profile;
            }
            if (selectedRecorded == null) return null;
            var game = string.IsNullOrWhiteSpace(selectedRecorded.GameProcess)
                ? TriggerGameDetector.NormalizeProcessName(settings.TriggerStudioGameProcess)
                : selectedRecorded.GameProcess;
            var existing = profiles.FindMatch(game, selectedRecorded.Side, selectedRecorded.Mode,
                selectedRecorded.Mask, selectedRecorded.Packed);
            var result = new TriggerKickdownProfile
            {
                Id = existing != null ? existing.Id : string.Empty,
                Game = game,
                Name = string.IsNullOrWhiteSpace(TxtName.Text) ? game : TxtName.Text.Trim(),
                EffectId = selectedRecorded.BytesDisplay,
                SourceSide = selectedRecorded.Side,
                MatchAnyFeedback = ChkApplyBoth.IsChecked == true,
                Mode = selectedRecorded.Mode,
                Mask = selectedRecorded.Mask,
                Packed = selectedRecorded.Packed,
                Effects = effectItems.Select(item => item.Clone())
                    .OrderBy(item => item.PositionPercent).ToList()
            };
            ApplyBandFields(result);
            return result;
        }

        private void ApplyBandFields(TriggerKickdownProfile profile)
        {
            if (profile.Mode == 0x25)
            {
                profile.StartPercent = 0;
                profile.ClickPercent = 100;
                profile.MediumPercent = 0;
                profile.Frequency = 85;
                return;
            }
            profile.StartPercent = Clamp((int)Math.Round(SliderStart.Value), 0, 99);
            profile.ClickPercent = Clamp((int)Math.Round(SliderEnd.Value), 1, 100);
            if (profile.StartPercent >= profile.ClickPercent)
                profile.StartPercent = Math.Max(0, profile.ClickPercent - 1);
            profile.MediumPercent = Clamp((int)Math.Round(SliderMedium.Value), 0, 300);
            profile.Frequency = Clamp((int)Math.Round(SliderFrequency.Value), 1, 180);
        }

        // ---------- Save / delete ----------

        private void OnSaveClick(object sender, RoutedEventArgs e)
        {
            if (Busy || !EditorEditable) return;
            var profile = ReadEditorProfile();
            if (profile == null) return;
            profiles.Upsert(profile);
            try
            {
                profiles.Save(TriggerStudioPaths.ProfilesPath);
            }
            catch (Exception ex)
            {
                SetEditorStatus(ex.Message);
                return;
            }
            settings.TriggerStudioGameProcess = TriggerGameDetector.NormalizeProcessName(profile.Game);
            settings.Save();
            var saved = profiles.All.FirstOrDefault(item =>
                string.Equals(item.Id, profile.Id, StringComparison.OrdinalIgnoreCase));
            if (saved == null) saved = profile;
            if (selectedRecorded != null)
            {
                timelineDrafts[DraftKey(selectedRecorded)] = saved.Clone();
            }
            RefreshGamesUi(saved.Game, saved.Id);
            if (timelineVisible)
            {
                editorDirty = false;
                UpdateEditorEnabledState();
                SetEditorStatus(LocalizationManager.Get("Loc_TriggerStudioSaved"));
                UpdateMultiTrackTracks();
                UpdatePlaySelectedButton();
                return;
            }
            if (TabModified != null && TabModified.IsChecked != true)
            {
                TabModified.IsChecked = true;
            }
            else
            {
                OnLeftTabChanged(null, null);
            }
            var items = profiles.ForGame(saved.Game);
            var target = items.FirstOrDefault(item =>
                string.Equals(item.Id, saved.Id, StringComparison.OrdinalIgnoreCase));
            isLoading = true;
            ModifiedList.SelectedItem = target;
            isLoading = false;
            LoadModifiedSelection(target ?? saved);
            editorDirty = false;
            SetEditorStatus(LocalizationManager.Get("Loc_TriggerStudioSaved"));
        }

        private void OnDeleteClick(object sender, RoutedEventArgs e)
        {
            if (Busy || !EditorEditable) return;
            TriggerKickdownProfile profile = null;
            if (editingModified && selectedModified != null)
            {
                profile = profiles.All.FirstOrDefault(item =>
                    string.Equals(item.Id, selectedModified.Id, StringComparison.OrdinalIgnoreCase));
                if (profile == null) profile = selectedModified;
            }
            else if (selectedRecorded != null)
            {
                profile = profiles.FindMatch(selectedRecorded.GameProcess, selectedRecorded.Side,
                    selectedRecorded.Mode, selectedRecorded.Mask, selectedRecorded.Packed);
            }
            if (profile == null)
            {
                SetEditorStatus(LocalizationManager.Get("Loc_TriggerStudioNoProfileToDelete"));
                return;
            }
            profiles.Delete(profile);
            try
            {
                profiles.Save(TriggerStudioPaths.ProfilesPath);
            }
            catch (Exception ex)
            {
                SetEditorStatus(ex.Message);
                return;
            }
            var game = profile.Game;
            var recorded = selectedRecorded;
            if (recorded != null) timelineDrafts.Remove(DraftKey(recorded));
            RefreshGamesUi(game, null);
            if (recorded != null)
            {
                selectedModified = null;
                editingModified = false;
                selectedRecorded = recorded;
                LoadRecordedSelection(recorded);
            }
            else
            {
                ClearEditorSelection();
            }
            if (timelineVisible) UpdateMultiTrackTracks();
            UpdatePlaySelectedButton();
            SetEditorStatus(LocalizationManager.Get("Loc_TriggerStudioDeleted"));
        }

        // ---------- Playback ----------

        private async void OnPlayClick(object sender, RoutedEventArgs e)
        {
            if (Busy || !EditorEditable) return;
            var profile = ReadEditorProfile();
            if (profile == null) return;
            settings.TriggerStudioGameProcess = TriggerGameDetector.NormalizeProcessName(profile.Game);
            settings.Save();
            var useNativeRecorded = !editingModified && selectedRecorded != null &&
                                    !editorDirty &&
                                    !timelineDrafts.ContainsKey(DraftKey(selectedRecorded)) &&
                                    profiles.FindMatch(selectedRecorded.GameProcess, selectedRecorded.Side,
                                        selectedRecorded.Mode, selectedRecorded.Mask,
                                        selectedRecorded.Packed) == null;

            var hadBridge = SessionActive || (sessionManager != null && sessionManager.IsSessionActive);
            if (hadBridge || (sessionManager != null && sessionManager.IsBusy))
            {
                sessionOperationPending = true;
                UpdateEditorEnabledState();
                SetEditorStatus(LocalizationManager.Get("Loc_TriggerStudioStoppingBridgeForPlay"));
                var stopped = await StopBridgeForPlaybackAsync();
                sessionOperationPending = false;
                UpdateEditorEnabledState();
                if (!stopped)
                {
                    var stopReason = string.IsNullOrWhiteSpace(lastBridgeError)
                        ? LocalizationManager.Get("Loc_TriggerStudioSimulateFailedGeneric")
                        : lastBridgeError;
                    SetEditorStatus(string.Format(
                        LocalizationManager.Get("Loc_TriggerStudioSimulateFailed"), stopReason));
                    return;
                }
            }

            if (!useNativeRecorded)
            {
                try
                {
                    TriggerStudioProfiles.WriteSinglePreview(TriggerStudioPaths.PreviewProfilePath, profile);
                }
                catch (Exception ex)
                {
                    SetEditorStatus(string.Format(
                        LocalizationManager.Get("Loc_TriggerStudioSimulateFailed"), ex.Message));
                    return;
                }
            }

            var strength = 100;
            try
            {
                strength = settings.GetControllerCalibration("apex6").TriggerStrengthPercent;
            }
            catch { }
            // "Apply to both triggers" is honoured by the live preview: when it
            // is off, play only on the recorded/edited trigger; when on, send
            // the effect to both L and R.
            string playbackSide = "both";
            if (ChkApplyBoth.IsChecked != true)
            {
                string sourceSide = useNativeRecorded
                    ? selectedRecorded.Side
                    : profile.SourceSide;
                playbackSide = string.Equals(sourceSide, "lt", StringComparison.OrdinalIgnoreCase)
                    ? "lt"
                    : "rt";
            }
            var started = useNativeRecorded
                ? testService.StartRecordedTriggerPlayback(selectedRecorded.Bytes, playbackSide, strength)
                : testService.StartCustomTriggerPlayback(
                    TriggerStudioPaths.PreviewProfilePath, playbackSide, strength);
            if (!started)
            {
                var reason = testService.LastCliError;
                if (string.IsNullOrWhiteSpace(reason))
                    reason = LocalizationManager.Get("Loc_TriggerStudioSimulateFailedGeneric");
                SetEditorStatus(string.Format(
                    LocalizationManager.Get("Loc_TriggerStudioSimulateFailed"), reason));
                return;
            }
            playbackRunning = true;
            livePositionVisible = false;
            leftPosition = 0;
            rightPosition = 0;
            UpdateEditorEnabledState();
            SetEditorStatus(LocalizationManager.Get(useNativeRecorded
                ? "Loc_TriggerStudioSimulatingNative"
                : "Loc_TriggerStudioSimulating"));
            UpdateTriggerVisual();
        }

        private async void OnStopPlaybackClick(object sender, RoutedEventArgs e)
        {
            if (!playbackRunning) return;
            playbackRunning = false;
            stoppingPlayback = true;
            UpdateEditorEnabledState();
            SetEditorStatus(LocalizationManager.Get("Loc_TriggerStudioPlaybackStopping"));
            try
            {
                await Task.Run(() => testService.StopCustomTriggerPlayback());
            }
            catch { }
            stoppingPlayback = false;
            leftPosition = 0;
            rightPosition = 0;
            livePositionVisible = false;
            UpdateTriggerVisual();
            UpdateEditorEnabledState();
            SetEditorStatus(LocalizationManager.Get("Loc_TriggerStudioPlaybackStopped"));
        }

        private void OnPreviewTick(object sender, EventArgs e)
        {
            if (recording != null && recording.IsRecording)
            {
                var foreground = TriggerGameDetector.GetForegroundProcessName();
                if (!string.IsNullOrWhiteSpace(foreground)) lastForegroundGameProcess = foreground;
            }

            if (playbackRunning && !testService.IsCustomPlaybackRunning)
            {
                playbackRunning = false;
                var error = testService.CustomPlaybackError;
                UpdateEditorEnabledState();
                UpdateTriggerVisual();
                if (!string.IsNullOrWhiteSpace(error))
                {
                    SetEditorStatus(string.Format(
                        LocalizationManager.Get("Loc_TriggerStudioSimulateFailed"), error));
                }
                else
                {
                    SetEditorStatus(LocalizationManager.Get("Loc_TriggerStudioPlaybackStopped"));
                }
            }

            if (!playbackRunning && SessionActive)
            {
                if (livePositionVisible || leftPosition != 0 || rightPosition != 0)
                {
                    livePositionVisible = false;
                    leftPosition = 0;
                    rightPosition = 0;
                    TxtLivePosition.Text = string.Empty;
                    UpdateTriggerVisual();
                }
                return;
            }

            var state = testService.PollInputState();
            var visible = state.Connected;
            var left = visible ? (int)state.LeftTrigger : 0;
            var right = visible ? (int)state.RightTrigger : 0;
            if (left != leftPosition || right != rightPosition || visible != livePositionVisible)
            {
                leftPosition = left;
                rightPosition = right;
                livePositionVisible = visible;
                UpdateTriggerVisual();
            }
            TxtLivePosition.Text = visible
                ? string.Format(LocalizationManager.Get("Loc_TriggerStudioLivePositionFormat"),
                    (int)Math.Round(leftPosition * 100.0 / 255.0),
                    (int)Math.Round(rightPosition * 100.0 / 255.0))
                : string.Empty;
        }

        private async Task<bool> EnsureBridgeActiveAsync()
        {
            lastBridgeError = null;
            if (sessionManager == null)
            {
                lastBridgeError = "Session manager is unavailable.";
                return false;
            }
            if (sessionManager.IsSessionActive) return true;
            for (var attempt = 0; attempt < 80 && sessionManager.IsBusy; ++attempt)
                await Task.Delay(250);
            if (sessionManager.IsSessionActive) return true;

            var previousForced = settings.ForcedProfile;
            settings.ForcedProfile = "standard";
            settings.Save();
            string error = null;
            bool started;
            try
            {
                started = await Task.Run(() => sessionManager.StartSession(
                    LocalizationManager.Get("Loc_ManualBridgeGameTitle"), "standard",
                    settings, out error));
            }
            catch (Exception ex)
            {
                started = false;
                error = ex.Message;
            }
            for (var attempt = 0; attempt < 40 && sessionManager.IsBusy; ++attempt)
                await Task.Delay(250);
            if (!started || !sessionManager.IsSessionActive)
            {
                lastBridgeError = string.IsNullOrWhiteSpace(error)
                    ? LocalizationManager.Get("Loc_TriggerStudioBridgeActivationFailedGeneric")
                    : error;
                try
                {
                    settings.ForcedProfile = previousForced;
                    settings.Save();
                }
                catch { }
                return false;
            }
            try { monitorService?.ForceCheck(); } catch { }
            return true;
        }

        private async Task<bool> StopBridgeForPlaybackAsync()
        {
            lastBridgeError = null;
            if (sessionManager == null || !sessionManager.IsSessionActive) return true;
            for (var attempt = 0; attempt < 80 && sessionManager.IsBusy; ++attempt)
                await Task.Delay(250);
            if (!sessionManager.IsSessionActive) return true;
            var previousForced = settings.ForcedProfile;
            settings.ForcedProfile = "none";
            settings.Save();
            try
            {
                await Task.Run(() => sessionManager.StopSession("Trigger effect playback"));
            }
            catch (Exception ex)
            {
                lastBridgeError = ex.Message;
            }
            for (var attempt = 0; attempt < 80 && sessionManager.IsSessionActive; ++attempt)
                await Task.Delay(250);
            if (sessionManager.IsSessionActive)
            {
                if (string.IsNullOrWhiteSpace(lastBridgeError))
                    lastBridgeError = "The bridge did not stop in time.";
                try
                {
                    settings.ForcedProfile = previousForced;
                    settings.Save();
                }
                catch { }
                return false;
            }
            try { monitorService?.ForceCheck(); } catch { }
            return true;
        }

        // ---------- Visualisation ----------

        private void OnTriggerBarSizeChanged(object sender, SizeChangedEventArgs e)
        {
            UpdateTriggerVisual();
        }

        private TriggerKickdownProfile CurrentVisualProfile()
        {
            if (!HasEditorSelection) return null;
            if (editingModified && selectedModified != null) return ReadEditorProfile();
            if (selectedRecorded != null)
            {
                var saved = profiles.FindMatch(selectedRecorded.GameProcess, selectedRecorded.Side,
                    selectedRecorded.Mode, selectedRecorded.Mask, selectedRecorded.Packed);
                if (saved != null)
                {
                    saved.Name = string.IsNullOrWhiteSpace(TxtName.Text) ? saved.Name : TxtName.Text.Trim();
                    saved.MatchAnyFeedback = ChkApplyBoth.IsChecked == true;
                    ApplyBandFields(saved);
                    saved.Effects = effectItems.Select(item => item.Clone())
                        .OrderBy(item => item.PositionPercent).ToList();
                    return saved;
                }
                var fallback = profiles.BuildDefault(selectedRecorded, selectedRecorded.GameProcess);
                ApplyBandFields(fallback);
                fallback.Effects = effectItems.Select(item => item.Clone())
                    .OrderBy(item => item.PositionPercent).ToList();
                return fallback;
            }
            return null;
        }

        private void UpdateTriggerVisual()
        {
            var canvas = TriggerBarCanvas;
            if (canvas == null) return;
            var width = canvas.ActualWidth;
            if (width < 40) return;
            canvas.Children.Clear();
            var trackWidth = Math.Max(20.0, width - 10.0);
            const double trackY = 38.0;
            const double trackHeight = 20.0;
            var totalHeight = canvas.Height;

            var track = new Rectangle
            {
                Width = trackWidth, Height = trackHeight, RadiusX = 10, RadiusY = 10,
                Fill = TrackBrush
            };
            Canvas.SetLeft(track, 0);
            Canvas.SetTop(track, trackY);
            canvas.Children.Add(track);

            var mask = 0;
            var hasFeedback = false;
            var weaponMode = SelectedMode == 0x25;
            if (editingModified && selectedModified != null)
            {
                mask = selectedModified.Mask;
                hasFeedback = true;
            }
            else if (selectedRecorded != null)
            {
                mask = selectedRecorded.Mask;
                hasFeedback = true;
            }

            if (mask != 0)
            {
                for (var zone = 0; zone < 10; ++zone)
                {
                    if ((mask & (1 << zone)) == 0) continue;
                    var zoneWidth = trackWidth / 10.0;
                    var zoneRect = new Rectangle
                    {
                        Width = Math.Max(1.0, zoneWidth - 1.0),
                        Height = trackHeight,
                        RadiusX = 3, RadiusY = 3,
                        Fill = GameZoneBrush
                    };
                    Canvas.SetLeft(zoneRect, zone * zoneWidth + 0.5);
                    Canvas.SetTop(zoneRect, trackY);
                    canvas.Children.Add(zoneRect);
                    if (zoneWidth >= 24)
                    {
                        var zoneLabel = MakeText(zone.ToString(CultureInfo.InvariantCulture), 10, SoftTextBrush);
                        zoneLabel.Measure(new Size(double.PositiveInfinity, double.PositiveInfinity));
                        Canvas.SetLeft(zoneLabel, zone * zoneWidth + zoneWidth / 2.0 - zoneLabel.DesiredSize.Width / 2.0);
                        Canvas.SetTop(zoneLabel, trackY + 3);
                        canvas.Children.Add(zoneLabel);
                    }
                }
            }

            if (hasFeedback && (!Busy || playbackRunning))
            {
                var profile = CurrentVisualProfile();
                if (profile != null)
                {
                    var bandLeft = trackWidth * profile.StartPercent / 100.0;
                    var bandRight = trackWidth * profile.ClickPercent / 100.0;
                    var band = new Rectangle
                    {
                        Width = Math.Max(2.0, bandRight - bandLeft),
                        Height = trackHeight,
                        RadiusX = 8, RadiusY = 8,
                        Fill = BandBrush
                    };
                    if (!weaponMode)
                    {
                        Canvas.SetLeft(band, bandLeft);
                        Canvas.SetTop(band, trackY);
                        canvas.Children.Add(band);
                    }

                    var positions = (profile.Effects ?? new List<TriggerEffectItem>())
                        .Select(item => Clamp(item.PositionPercent, 1, 100))
                        .OrderBy(position => position)
                        .ToList();
                    for (var index = 0; index < positions.Count; ++index)
                    {
                        var effectX = trackWidth * positions[index] / 100.0;
                        var marker = new Line
                        {
                            X1 = effectX, X2 = effectX,
                            Y1 = 22, Y2 = trackY + trackHeight + 8,
                            Stroke = ClickBrush, StrokeThickness = 3,
                            StrokeStartLineCap = PenLineCap.Round,
                            StrokeEndLineCap = PenLineCap.Round
                        };
                        canvas.Children.Add(marker);
                    }
                    if (positions.Count > 0)
                    {
                        string clickText;
                        if (positions.Count == 1)
                        {
                            clickText = LocalizationManager.Get(weaponMode
                                            ? "Loc_TriggerStudioShot"
                                            : "Loc_TriggerStudioLegendClick") + " " +
                                        positions[0].ToString(CultureInfo.InvariantCulture) + "%";
                        }
                        else
                        {
                            clickText = LocalizationManager.Get(weaponMode
                                            ? "Loc_TriggerStudioShots"
                                            : "Loc_TriggerStudioEffectsLabel") + ": " +
                                        string.Join(", ", positions.Select(position =>
                                            position.ToString(CultureInfo.InvariantCulture))) + "%";
                        }
                        var label = MakeText(clickText, 11.5, ClickBrush, FontWeights.SemiBold);
                        label.Measure(new Size(double.PositiveInfinity, double.PositiveInfinity));
                        var firstX = trackWidth * positions[0] / 100.0;
                        var labelX = Math.Min(Math.Max(2.0, firstX - label.DesiredSize.Width / 2.0),
                            width - label.DesiredSize.Width - 2.0);
                        Canvas.SetLeft(label, labelX);
                        Canvas.SetTop(label, 3);
                        canvas.Children.Add(label);
                    }

                    if (!weaponMode)
                    {
                        var bandText = MakeText(
                            LocalizationManager.Get("Loc_TriggerStudioLegendVibration") + " " +
                            profile.StartPercent.ToString(CultureInfo.InvariantCulture) + "–" +
                            profile.ClickPercent.ToString(CultureInfo.InvariantCulture) + "%",
                            11.5, TextBrush);
                        bandText.Measure(new Size(double.PositiveInfinity, double.PositiveInfinity));
                        var bandX = Math.Min(Math.Max(2.0, bandLeft),
                            width - bandText.DesiredSize.Width - 2.0);
                        Canvas.SetLeft(bandText, bandX);
                        Canvas.SetTop(bandText, trackY + trackHeight + 10);
                        canvas.Children.Add(bandText);
                    }
                }
            }

            for (var step = 0; step <= 4; ++step)
            {
                var percent = step * 25;
                var label = MakeText(percent.ToString(CultureInfo.InvariantCulture) + "%", 10, MutedBrush);
                label.Measure(new Size(double.PositiveInfinity, double.PositiveInfinity));
                var x = trackWidth * percent / 100.0;
                if (step == 0) x = 0;
                else if (step == 4) x = width - label.DesiredSize.Width - 2;
                else x -= label.DesiredSize.Width / 2.0;
                Canvas.SetLeft(label, Math.Max(0, x));
                Canvas.SetTop(label, totalHeight - 18);
                canvas.Children.Add(label);
            }

            if (livePositionVisible)
            {
                var leftLine = new Line
                {
                    X1 = trackWidth * leftPosition / 255.0,
                    X2 = trackWidth * leftPosition / 255.0,
                    Y1 = trackY - 5,
                    Y2 = trackY + trackHeight + 5,
                    Stroke = LeftIndicatorBrush,
                    StrokeThickness = 2.5,
                    StrokeStartLineCap = PenLineCap.Round,
                    StrokeEndLineCap = PenLineCap.Round
                };
                canvas.Children.Add(leftLine);
                var rightLine = new Line
                {
                    X1 = trackWidth * rightPosition / 255.0,
                    X2 = trackWidth * rightPosition / 255.0,
                    Y1 = trackY - 2,
                    Y2 = trackY + trackHeight + 2,
                    Stroke = RightIndicatorBrush,
                    StrokeThickness = 2.5,
                    StrokeStartLineCap = PenLineCap.Round,
                    StrokeEndLineCap = PenLineCap.Round
                };
                canvas.Children.Add(rightLine);
            }
            RefreshTracksIfNeeded();
        }

        private static TextBlock MakeText(string text, double fontSize, Brush foreground,
                                         FontWeight? weight = null)
        {
            return new TextBlock
            {
                Text = text,
                FontSize = fontSize,
                Foreground = foreground,
                FontWeight = weight ?? FontWeights.Normal,
                FontFamily = new FontFamily("Segoe UI Variable Display, Segoe UI, sans-serif")
            };
        }
    }
}
