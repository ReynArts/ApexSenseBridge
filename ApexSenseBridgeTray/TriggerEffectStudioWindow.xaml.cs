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
    // Dropdown item for a vibration section: its text and the exact colour the
    // section uses on the trigger timeline.
    public sealed class TriggerVibrationSegmentChoice
    {
        public string Text { get; set; }
        public Brush Brush { get; set; }
        public override string ToString() { return Text; }
    }

    internal enum TriggerEditorPresetKind
    {
        Resistance,
        Snap,
        Pulsation,
        Bow
    }

    // Automatic weapons use native pulse trains. Additional modes use
    // vibration curves with their own frequency, except for the Snap click.
    internal sealed class TriggerEditorPreset
    {
        public string Id;
        public string NameKey;
        public TriggerEditorPresetKind Kind;
        public bool IsWeapon;
        public int DefaultStartRaw = 80;
        public bool IsBand => !IsWeapon && Kind != TriggerEditorPresetKind.Snap;

        public int LegacyMedium(int strength)
        {
            int level = strength <= 60 ? 1 : strength <= 78 ? 2 : strength <= 92 ? 3 : 4;
            return level * (Kind == TriggerEditorPresetKind.Pulsation ? 100 :
                Kind == TriggerEditorPresetKind.Bow ? 60 : 80);
        }
        public int DefaultHz => Kind == TriggerEditorPresetKind.Pulsation ? 130 : 85;
    }

    internal static class TriggerEditorPresets
    {
        public static readonly IReadOnlyList<TriggerEditorPreset> All = new[]
        {
            new TriggerEditorPreset { Id = "mode:resistance", NameKey = "Loc_TriggerModeResistance", Kind = TriggerEditorPresetKind.Resistance },
            new TriggerEditorPreset { Id = "mode:snap", NameKey = "Loc_TriggerModeWeapon", Kind = TriggerEditorPresetKind.Snap },
            new TriggerEditorPreset { Id = "mode:pulsation", NameKey = "Loc_TriggerModeVibration", Kind = TriggerEditorPresetKind.Pulsation },
            new TriggerEditorPreset { Id = "mode:bow", NameKey = "Loc_TriggerModeBow", Kind = TriggerEditorPresetKind.Bow },
            // Controller Test normalises these four weapon names to its vibration mode (0x26).
            new TriggerEditorPreset { Id = "weapon:machinegun", NameKey = "Loc_TriggerPresetMachineGun", Kind = TriggerEditorPresetKind.Pulsation, IsWeapon = true },
            new TriggerEditorPreset { Id = "weapon:rifle", NameKey = "Loc_TriggerPresetRifle", Kind = TriggerEditorPresetKind.Pulsation, IsWeapon = true },
            new TriggerEditorPreset { Id = "weapon:smg", NameKey = "Loc_TriggerPresetSubmachineGun", Kind = TriggerEditorPresetKind.Pulsation, IsWeapon = true },
            new TriggerEditorPreset { Id = "weapon:lmg", NameKey = "Loc_TriggerPresetLightMachineGun", Kind = TriggerEditorPresetKind.Pulsation, IsWeapon = true },
            // The other eight weapon names normalise to Controller Test's weapon (Snap) mode (0x25).
            new TriggerEditorPreset { Id = "weapon:pistol", NameKey = "Loc_TriggerPresetPistol", Kind = TriggerEditorPresetKind.Snap, IsWeapon = true, DefaultStartRaw = 50 },
            new TriggerEditorPreset { Id = "weapon:shotgun", NameKey = "Loc_TriggerPresetShotgun", Kind = TriggerEditorPresetKind.Snap, IsWeapon = true, DefaultStartRaw = 50 },
            new TriggerEditorPreset { Id = "weapon:sniperrifle", NameKey = "Loc_TriggerPresetSniperRifle", Kind = TriggerEditorPresetKind.Snap, IsWeapon = true, DefaultStartRaw = 178 },
            new TriggerEditorPreset { Id = "weapon:sword", NameKey = "Loc_TriggerPresetSword", Kind = TriggerEditorPresetKind.Snap, IsWeapon = true },
            new TriggerEditorPreset { Id = "weapon:blade", NameKey = "Loc_TriggerPresetBlade", Kind = TriggerEditorPresetKind.Snap, IsWeapon = true },
            new TriggerEditorPreset { Id = "weapon:dagger", NameKey = "Loc_TriggerPresetDagger", Kind = TriggerEditorPresetKind.Snap, IsWeapon = true, DefaultStartRaw = 50 },
            new TriggerEditorPreset { Id = "weapon:axe", NameKey = "Loc_TriggerPresetAxe", Kind = TriggerEditorPresetKind.Snap, IsWeapon = true },
            new TriggerEditorPreset { Id = "weapon:club", NameKey = "Loc_TriggerPresetClub", Kind = TriggerEditorPresetKind.Snap, IsWeapon = true }
        };

        public static TriggerEditorPreset Find(string id)
        {
            if (string.IsNullOrWhiteSpace(id)) return null;
            foreach (var preset in All)
                if (string.Equals(preset.Id, id, StringComparison.OrdinalIgnoreCase)) return preset;
            return null;
        }
    }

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
        private List<TriggerWeaponPresetEffect> weaponPresetItems = new List<TriggerWeaponPresetEffect>();
        private List<TriggerVibrationSegment> vibrationSegments = new List<TriggerVibrationSegment>();
        private int selectedVibrationSegmentIndex;
        private bool updatingVibrationSegments;
        private byte editorVibrationMode = 0x21;
        private enum TimelineDragMode { None, Move, ResizeStart, ResizeEnd }
        private TimelineDragMode timelineDragMode = TimelineDragMode.None;
        private int timelineDragSegmentIndex = -1;
        private Point timelineDragOrigin;
        private double timelineDragTrackWidth = 1.0;
        private int timelineDragStartStart;
        private int timelineDragStartEnd;
        private bool timelineDragMoved;
        private const string TriggerPresetDataFormat = "ApexSenseBridge.TriggerEditorPreset";
        private Point? presetDragStart;
        private string presetDragId;
        private string selectedPresetCardId = "weapon:machinegun";
        private bool updatingPresetControls;
        private bool presetDragMoved;
        private bool presetDragOverTimeline;
        private FrameworkElement presetDragElement;
        private bool presetHeaderDragging;
        private Point presetHeaderDragStart;
        private double presetHeaderStartOffsetX;
        private double presetHeaderStartOffsetY;
        private int presetPreviewVersion;
        private bool presetPreviewRunning;
        private string presetPreviewPresetId = "";
        private DispatcherTimer presetPreviewDebounceTimer;
        private int presetPendingStrength = 100;
        private bool normalizedModePower;
        private int presetPendingFrequency = 2;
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
        // 16 distinct section colours (teal, blue, violet, pink, ...).
        // Segment N uses the same colour on the timeline and in the dropdown.
        private static readonly Brush[] VibrationSegmentBrushes =
        {
            Frozen(Color.FromRgb(0x1D, 0xC8, 0xB8)),
            Frozen(Color.FromRgb(0x4D, 0x8D, 0xFF)),
            Frozen(Color.FromRgb(0xBD, 0x7C, 0xFF)),
            Frozen(Color.FromRgb(0xFF, 0x6F, 0xAE)),
            Frozen(Color.FromRgb(0xFF, 0xB4, 0x54)),
            Frozen(Color.FromRgb(0xA6, 0xE3, 0x6D)),
            Frozen(Color.FromRgb(0xFF, 0x6B, 0x6B)),
            Frozen(Color.FromRgb(0x5A, 0xD1, 0xE6)),
            Frozen(Color.FromRgb(0xE5, 0xD8, 0x5A)),
            Frozen(Color.FromRgb(0x8F, 0x7C, 0xFF)),
            Frozen(Color.FromRgb(0xF7, 0x8F, 0xB3)),
            Frozen(Color.FromRgb(0x3D, 0xDC, 0x97)),
            Frozen(Color.FromRgb(0xFF, 0x95, 0x6B)),
            Frozen(Color.FromRgb(0x9B, 0xB7, 0xFF)),
            Frozen(Color.FromRgb(0xD9, 0xA7, 0xFF)),
            Frozen(Color.FromRgb(0xB8, 0xE9, 0x86))
        };
        private static readonly Brush VibrationNumberBrush = Frozen(Color.FromRgb(0x07, 0x12, 0x22));
        private static readonly Brush ClickBrush = Frozen(Color.FromRgb(0xFF, 0xC8, 0x57));
        private static readonly Brush NativePresetBrush = Frozen(Color.FromRgb(0xFF, 0x9D, 0x5A));
        private static readonly Brush PresetCardBg = Frozen(Color.FromRgb(0x14, 0x1F, 0x36));
        private static readonly Brush PresetCardSelBg = Frozen(Color.FromRgb(0x15, 0x28, 0x4E));
        private static readonly Brush PresetCardBorder = Frozen(Color.FromRgb(0x26, 0x33, 0x50));
        private static readonly Brush PresetCardSelBorder = Frozen(Color.FromRgb(0x4C, 0x8D, 0xFF));
        private static readonly Brush PresetIconBg = Frozen(Color.FromRgb(0x1A, 0x2D, 0x50));
        private static readonly Brush PresetIconSelBg = Frozen(Color.FromRgb(0x1D, 0x3B, 0x73));
        private static readonly Brush PresetIconStroke = Frozen(Color.FromRgb(0x7F, 0xB4, 0xFF));
        private static readonly Brush PresetDropBrush = Frozen(Color.FromArgb(0x38, 0x4C, 0x8D, 0xFF));
        private static readonly Brush ModeChipBg = Frozen(Color.FromRgb(0x13, 0x3E, 0x47));
        private static readonly Brush MutedBrush = Frozen(Color.FromRgb(0x6E, 0x79, 0x95));
        private static readonly Brush TextBrush = Frozen(Color.FromRgb(0xF4, 0xF6, 0xFB));
        private static readonly Brush SoftTextBrush = Frozen(Color.FromRgb(0xAA, 0xB4, 0xCC));
        private static readonly Brush LeftIndicatorBrush = Frozen(Color.FromRgb(0x8D, 0xB7, 0xFF));
        private static readonly Brush RightIndicatorBrush = Frozen(Color.FromRgb(0xFF, 0xFF, 0xFF));

        private static Brush VibrationSegmentBrush(int index)
        {
            if (index < 0) index = 0;
            return VibrationSegmentBrushes[index % VibrationSegmentBrushes.Length];
        }

        public TriggerEffectStudioWindow(TraySettings settings, EngineSessionManager sessionManager,
                                         ProcessMonitorService monitorService = null)
        {
            this.settings = settings ?? TraySettings.Load();
            this.sessionManager = sessionManager;
            this.monitorService = monitorService;
            InitializeComponent();
            Height = Math.Min(Height, SystemParameters.WorkArea.Height - 16);
            Width = Math.Min(Width, SystemParameters.WorkArea.Width - 16);
            WindowCorners.ApplyRounded(this);
            PreviewKeyDown += OnEditorPreviewKeyDown;
            if (PresetPopup != null) PresetPopup.Closed += OnPresetPopupClosed;
            Closed += (s, e) => StopPresetPreview();

            testService = new ControllerTestService(() => this.settings.SelectedControllerKey);
            profiles = TriggerStudioProfiles.Load(TriggerStudioPaths.ProfilesPath);
            presetNames = TriggerEffectPreset.All
                .Select(preset => LocalizationManager.Get(preset.LocalizationKey))
                .ToArray();
            InitializePresetPalette();
            LoadUserPresets();
            presetPreviewDebounceTimer = new DispatcherTimer
            {
                Interval = TimeSpan.FromMilliseconds(220)
            };
            presetPreviewDebounceTimer.Tick += OnPresetPreviewDebounceTick;

            this.settings.TriggerStudioGameProcess =
                TriggerGameDetector.NormalizeProcessName(this.settings.TriggerStudioGameProcess);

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
            RefreshGamesUi(this.settings.TriggerStudioGameProcess, null);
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
            if (selectedRecorded == null && selectedModified == null)
            {
                TabModified.IsChecked = true;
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
            if (RangePanel != null) RangePanel.IsEnabled = editable;
            BtnPlay.IsEnabled = editable;
            BtnStopPlayback.IsEnabled = playbackRunning || presetPreviewRunning;
            BtnSave.IsEnabled = editable;
            BtnDelete.IsEnabled = EditorEditable && !Busy && HasSavedProfileForSelection;
            UpdateVibrationSegmentButtons();
            UpdatePresetChipAvailability();
            ChkApplyBoth.IsEnabled = editable;
            ChkGlobal.IsEnabled = editable && (editingModified
                ? TriggerKickdownProfile.ValidEffectId(selectedModified.EffectId, selectedModified.Mode)
                : TriggerKickdownProfile.ValidEffectId(selectedRecorded.BytesDisplay, selectedRecorded.Mode));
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
                BtnImportGame.IsEnabled = !Busy;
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
                        selectedRecorded.Mode, selectedRecorded.Mask, selectedRecorded.Packed, selectedRecorded.BytesDisplay) != null;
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
                effect.Mask, effect.Packed, effect.BytesDisplay);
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
                var bands = profile.VibrationSegments != null && profile.VibrationSegments.Count > 0
                    ? profile.VibrationSegments
                    : new List<TriggerVibrationSegment>
                    {
                        new TriggerVibrationSegment
                        {
                            StartPercent = profile.StartPercent,
                            EndPercent = profile.ClickPercent
                        }
                    };
                for (var bandIndex = 0; bandIndex < bands.Count; ++bandIndex)
                {
                    var bandLeft = trackWidth * Clamp(bands[bandIndex].StartPercent, 0, 100) / 100.0;
                    var bandRight = trackWidth * Clamp(bands[bandIndex].EndPercent, 0, 100) / 100.0;
                    var bandWidth = Math.Max(2.0, bandRight - bandLeft);
                    var band = new Rectangle
                    {
                        Width = bandWidth,
                        Height = trackHeight, RadiusX = 6, RadiusY = 6,
                        Fill = VibrationSegmentBrush(bandIndex)
                    };
                    Canvas.SetLeft(band, left + bandLeft);
                    Canvas.SetTop(band, trackY);
                    canvas.Children.Add(band);
                    if (bandWidth >= 14.0)
                    {
                        var numberLabel = MakeText(
                            (bandIndex + 1).ToString(CultureInfo.InvariantCulture),
                            9.5, VibrationNumberBrush, FontWeights.Bold);
                        numberLabel.Measure(new Size(double.PositiveInfinity, double.PositiveInfinity));
                        Canvas.SetLeft(numberLabel, left + bandLeft +
                            (bandWidth - numberLabel.DesiredSize.Width) / 2.0);
                        Canvas.SetTop(numberLabel, trackY +
                            (trackHeight - numberLabel.DesiredSize.Height) / 2.0);
                        canvas.Children.Add(numberLabel);
                    }
                }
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
                VibrationBoostPercent = 100,
                Frequency = 85,
                Effects = new List<TriggerEffectItem>(),
                VibrationSegments = new List<TriggerVibrationSegment>(),
                WeaponPresets = new List<TriggerWeaponPresetEffect>()
            };
            var hasBand = false;
            foreach (var entry in selected)
            {
                var profile = ProfileForTimelineEntry(entry);
                if (entry.Effect.Mode != 0x25)
                {
                    hasBand = true;
                    if (entry.Effect.Mode == 0x21 && merged.VibrationSegments.Count < 16)
                    {
                        var sourceSegments = profile.VibrationSegments != null &&
                                             profile.VibrationSegments.Count > 0
                            ? profile.VibrationSegments
                            : new List<TriggerVibrationSegment>
                            {
                                new TriggerVibrationSegment
                                {
                                    StartPercent = profile.StartPercent,
                                    EndPercent = profile.ClickPercent,
                                    MediumPercent = profile.MediumPercent,
                                    Frequency = profile.Frequency
                                }
                            };
                        foreach (var segment in sourceSegments)
                        {
                            if (merged.VibrationSegments.Count >= 16) break;
                            merged.VibrationSegments.Add(segment.Clone());
                        }
                    }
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
                        Clamp((int)Math.Round(equivalent), 0, 400));
                    merged.VibrationBoostPercent = Math.Max(merged.VibrationBoostPercent,
                        Clamp(profile.VibrationBoostPercent, 100, 1000));
                    if (entry.Effect.Mode == 0x26 || entry.Effect.Mode == 0x22)
                        merged.Frequency = profile.Frequency;
                }
                foreach (var item in profile.Effects ?? new List<TriggerEffectItem>())
                {
                    if (merged.Effects.Count >= 8) break;
                    if (merged.Effects.Any(existing =>
                            existing.PositionPercent == item.PositionPercent &&
                            existing.EndPercent == item.EndPercent && existing.Shape == item.Shape)) continue;
                    merged.Effects.Add(item.Clone());
                }
                foreach (var weaponPreset in profile.WeaponPresets ?? new List<TriggerWeaponPresetEffect>())
                {
                    if (merged.WeaponPresets.Count >= 8) break;
                    merged.WeaponPresets.Add(weaponPreset.Clone());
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
                if (merged.VibrationSegments.Count > 0)
                {
                    merged.StartPercent = merged.VibrationSegments[0].StartPercent;
                    merged.ClickPercent = merged.VibrationSegments[0].EndPercent;
                    merged.MediumPercent = merged.VibrationSegments[0].MediumPercent;
                    merged.Frequency = merged.VibrationSegments[0].Frequency;
                }
            }
            merged.Effects = merged.Effects.OrderBy(item => item.PositionPercent).ToList();
            if (merged.MediumPercent == 0 && merged.Effects.Count == 0)
                merged.MediumPercent = 80;
            return merged;
        }

        private async void OnPlaySelectedClick(object sender, RoutedEventArgs e)
        {
            if (Busy) return;
            StopPresetPreview();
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
            string playbackGame = selected[0].Effect.GameProcess;
            string resolvedTuningGame;
            var strength = ResolvePlaybackTriggerStrength(playbackGame, out resolvedTuningGame);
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
            try
            {
                AppLog.WriteLine("tray_detection.log",
                    "[TriggerStudio] Playback started (mix): gameProcess='" +
                    (playbackGame ?? string.Empty) + "' tuningGame='" +
                    (resolvedTuningGame ?? string.Empty) + "' strength=" + strength +
                    " count=" + selected.Count + " stoppedBridge=" + hadBridge);
            }
            catch { }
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
            var updated = profiles.Copy();
            var drafts = new Dictionary<string, TriggerKickdownProfile>();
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
                        effect.Mode, effect.Mask, effect.Packed, effect.BytesDisplay);
                    profile = existing ?? profiles.BuildDefault(effect, effect.GameProcess);
                }
                if (string.IsNullOrWhiteSpace(profile.Name))
                {
                    profile.Name = string.IsNullOrWhiteSpace(effect.Name)
                        ? effect.GameProcess : effect.Name;
                }
                if (!TryUpsertProfile(updated, profile)) return;
                drafts[key] = profile.Clone();
                game = profile.Game;
                savedCount++;
            }
            try
            {
                updated.Save(TriggerStudioPaths.ProfilesPath);
                profiles = updated;
                foreach (var pair in drafts) timelineDrafts[pair.Key] = pair.Value;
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
            if (PresetPopup != null && PresetPopup.IsOpen && !string.IsNullOrEmpty(text))
            {
                PresetStatus.Text = text;
                if (sequence != null) SeqStatus.Text = text;
            }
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
            string recordedMessage = string.Format(
                LocalizationManager.Get("Loc_TriggerStudioRecordedFormat"), recordedEffects.Count);
            if (recordedEffects
                .GroupBy(effect => effect.Side ?? string.Empty, StringComparer.OrdinalIgnoreCase)
                .Any(group => group.Count() > 1))
            {
                recordedMessage += " " + LocalizationManager.Get(
                    "Loc_TriggerStudioRecordedMultiStageHint");
            }
            SetRecordStatus(recordedMessage);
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
            ClearEditorSelection();
            PopulateModifiedList(game, null);
            if (ModifiedList.Items.Count > 0) ModifiedList.SelectedIndex = 0;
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

        private void OnGuideClick(object sender, RoutedEventArgs e)
        {
            MessageBox.Show(this, LocalizationManager.Get("Loc_TriggerStudioFlowHint"),
                LocalizationManager.Get("Loc_TriggerStudioGuide"), MessageBoxButton.OK, MessageBoxImage.Information);
        }

        private void OnExportGameClick(object sender, RoutedEventArgs e)
        {
            if (!string.IsNullOrWhiteSpace(SelectedGame)) ExportConfig(SelectedGame);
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
            var count = scoped ? profiles.ForGame(game).Count : profiles.All.Count;
            if (count == 0)
            {
                SetConfigStatus(LocalizationManager.Get("Loc_TriggerStudioConfigNoProfiles"));
                return;
            }
            string process = null;
            if (scoped)
            {
                var prompt = new TriggerProcessWindow(profiles, game) { Owner = this };
                if (prompt.ShowDialog() != true) return;
                process = prompt.TargetGame;
            }
            var dialog = new SaveFileDialog
            {
                Title = LocalizationManager.Get("Loc_TriggerStudioExportDialogTitle"),
                Filter = "ApexSenseBridge vibration config (*.ini)|*.ini|All files (*.*)|*.*",
                DefaultExt = ".ini",
                AddExtension = true,
                OverwritePrompt = true,
                FileName = scoped
                    ? "ApexSenseBridge-" + SafeConfigFileName(process) + ".ini"
                    : "ApexSenseBridge-all-games.ini",
                InitialDirectory = Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments)
            };
            if (dialog.ShowDialog(this) != true) return;
            try
            {
                if (string.Equals(System.IO.Path.GetFullPath(dialog.FileName),
                    TriggerStudioPaths.ProfilesPath, StringComparison.OrdinalIgnoreCase))
                {
                    SetConfigStatus(LocalizationManager.Get("Loc_TriggerStudioProtectedFile"));
                    return;
                }
                var exported = profiles.Export(dialog.FileName, game, process);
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
            ImportConfig(true);
        }

        private void OnImportAllClick(object sender, RoutedEventArgs e)
        {
            ImportConfig(false);
        }

        private void ImportConfig(bool scoped)
        {
            if (Busy) return;
            var dialog = new OpenFileDialog
            {
                Title = LocalizationManager.Get("Loc_TriggerStudioImportDialogTitle"),
                Filter = "ApexSenseBridge vibration config (*.ini)|*.ini|All files (*.*)|*.*",
                CheckFileExists = true,
                Multiselect = false,
                InitialDirectory = Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments)
            };
            if (dialog.ShowDialog(this) != true) return;
            IList<string> affected;
            int imported;
            try
            {
                var file = TriggerStudioProfiles.Load(dialog.FileName, migrate: false);
                if (!file.HasProfiles)
                {
                    SetConfigStatus(LocalizationManager.Get("Loc_TriggerStudioConfigEmptyFile"));
                    return;
                }
                string source = null, target = null;
                if (scoped)
                {
                    var prompt = new TriggerProcessWindow(file, file.Games.First(), profiles) { Owner = this };
                    if (prompt.ShowDialog() != true) return;
                    source = prompt.SourceGame;
                    target = prompt.TargetGame;
                }
                var updated = profiles.WithImport(file, source, target, out affected);
                if (updated == null)
                {
                    SetConfigStatus(LocalizationManager.Get("Loc_TriggerStudioConfigInvalidFile"));
                    return;
                }
                if (!scoped)
                {
                    var replaced = affected.Intersect(profiles.Games, StringComparer.OrdinalIgnoreCase).ToList();
                    if (replaced.Count > 0 && MessageBox.Show(this,
                        LocalizationManager.Format("Loc_TriggerStudioReplaceAll", string.Join(", ", replaced)),
                        dialog.Title, MessageBoxButton.YesNo, MessageBoxImage.Warning, MessageBoxResult.No)
                        != MessageBoxResult.Yes) return;
                }
                imported = scoped ? file.ForGame(source).Count : file.All.Count;
                updated.Save(TriggerStudioPaths.ProfilesPath);
                profiles = updated;
            }
            catch (Exception ex)
            {
                SetConfigStatus(string.Format(
                    LocalizationManager.Get("Loc_TriggerStudioConfigImportFailed"), ex.Message));
                return;
            }
            foreach (var key in timelineDrafts
                .Where(pair => affected.Any(game =>
                    string.Equals(pair.Value.Game, game, StringComparison.OrdinalIgnoreCase)))
                .Select(pair => pair.Key).ToList())
            {
                timelineDrafts.Remove(key);
            }
            var firstGame = affected.First();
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
            ChkGlobal.IsChecked = false;
            isLoading = false;
            UpdateTriggerTargetBadge();
            if (PresetPopup != null) PresetPopup.IsOpen = false;
            StopPresetPreview();
            effectItems = new List<TriggerEffectItem>();
            weaponPresetItems = new List<TriggerWeaponPresetEffect>();
            modeBands.Clear();
            vibrationSegments = new List<TriggerVibrationSegment>();
            selectedVibrationSegmentIndex = 0;
            updatingVibrationSegments = true;
            if (CboVibrationSegments != null) CboVibrationSegments.Items.Clear();
            updatingVibrationSegments = false;
            if (VibrationSegmentsBar != null) VibrationSegmentsBar.Visibility = Visibility.Collapsed;
            RebuildRanges();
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
                effect.Mask, effect.Packed, effect.BytesDisplay);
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
            ChkGlobal.IsChecked = profile.Global;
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
            ChkGlobal.IsChecked = profile.Global;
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

        // ---------- Multi-section vibration (Feedback profiles) ----------

        private bool SupportsVibrationSegments
        {
            get { return editorVibrationMode == 0x21; }
        }

        private static string DisplayFrequency(TriggerVibrationSegment band)
        {
            if (band.Rhythm == null) return band.Frequency.ToString(CultureInfo.InvariantCulture);
            int low = band.Rhythm.Frequencies.Min(), high = band.Rhythm.Frequencies.Max();
            return low == high ? low.ToString() : low + "–" + high;
        }

        private static string CurveTitle(TriggerVibrationSegment band)
        {
            if (string.IsNullOrEmpty(band.Curve)) return "";
            var preset = TriggerEditorPresets.Find("mode:" + band.Curve);
            return preset == null ? "" : LocalizationManager.Get(preset.NameKey) + "  ";
        }

        private int BandPower(TriggerVibrationSegment band) =>
            VibrationPower.Display(band.MediumPercent, band.NormalizedPower, legacyBoost,
                editorVibrationMode, band.Frequency);

        private string FormatVibrationSegment(int index, TriggerVibrationSegment segment)
        {
            return string.Format(CultureInfo.InvariantCulture,
                LocalizationManager.Get("Loc_TriggerStudioVibrationSegmentItemFormat"),
                index + 1, segment.StartPercent, segment.EndPercent,
                BandPower(segment), DisplayFrequency(segment));
        }

        private TriggerVibrationSegmentChoice MakeVibrationSegmentChoice(
            int index, TriggerVibrationSegment segment)
        {
            return new TriggerVibrationSegmentChoice
            {
                Text = (segment.PressOnly ? "→  " : "") + CurveTitle(segment) + FormatVibrationSegment(index, segment),
                Brush = VibrationSegmentBrush(index)
            };
        }

        private void InitializeVibrationSegments(TriggerKickdownProfile profile)
        {
            vibrationSegments = new List<TriggerVibrationSegment>();
            modeBands.Clear();
            if (profile.VibrationSegments != null)
            {
                foreach (var segment in profile.VibrationSegments)
                {
                    if (segment == null) continue;
                    if (BandCount >= 16) break;
                    var destination = SupportsVibrationSegments && !string.IsNullOrEmpty(segment.Curve)
                        ? modeBands : vibrationSegments;
                    destination.Add(segment.Clone());
                }
            }
            if (BandCount == 0 && !profile.VibrationSegmentsSpecified)
            {
                vibrationSegments.Add(new TriggerVibrationSegment
                {
                    StartPercent = Clamp(profile.StartPercent, 0, 99),
                    EndPercent = Clamp(profile.ClickPercent, 1, 100),
                    MediumPercent = profile.MediumPercent,
                    NormalizedPower = profile.NormalizedPower,
                    Frequency = Clamp(profile.Frequency, 1, 180)
                });
            }
            // A legacy profile can contain a single rhythm shared by all zones.
            if (SupportsVibrationSegments && profile.Rhythm != null)
                foreach (var band in vibrationSegments)
                    if (band.Rhythm == null) band.Rhythm = profile.Rhythm.Clone();
            // Number and colour sections in trigger-travel order (1 = leftmost).
            vibrationSegments = vibrationSegments
                .OrderBy(segment => segment.StartPercent)
                .ThenBy(segment => segment.EndPercent)
                .ToList();
            selectedVibrationSegmentIndex = 0;
            RebuildVibrationSegmentSelector();
            LoadSelectedVibrationSegmentIntoSliders();
            UpdateVibrationSegmentButtons();
        }

        private void RebuildVibrationSegmentSelector()
        {
            updatingVibrationSegments = true;
            try
            {
                CboVibrationSegments.Items.Clear();
                for (var index = 0; index < vibrationSegments.Count; ++index)
                    CboVibrationSegments.Items.Add(
                        MakeVibrationSegmentChoice(index, vibrationSegments[index]));
                if (vibrationSegments.Count > 0)
                    CboVibrationSegments.SelectedIndex =
                        Clamp(selectedVibrationSegmentIndex, 0, vibrationSegments.Count - 1);
            }
            finally
            {
                updatingVibrationSegments = false;
            }
            UpdateVibrationSegmentButtons();
        }

        private void RefreshSelectedVibrationSegmentText()
        {
            if (selectedVibrationSegmentIndex < 0 ||
                selectedVibrationSegmentIndex >= vibrationSegments.Count ||
                selectedVibrationSegmentIndex >= CboVibrationSegments.Items.Count) return;
            updatingVibrationSegments = true;
            try
            {
                CboVibrationSegments.Items[selectedVibrationSegmentIndex] =
                    MakeVibrationSegmentChoice(selectedVibrationSegmentIndex,
                        vibrationSegments[selectedVibrationSegmentIndex]);
                CboVibrationSegments.SelectedIndex = selectedVibrationSegmentIndex;
            }
            finally
            {
                updatingVibrationSegments = false;
            }
        }

        private void LoadSelectedVibrationSegmentIntoSliders()
        {
            if (selectedVibrationSegmentIndex < 0 ||
                selectedVibrationSegmentIndex >= vibrationSegments.Count) return;
            var segment = vibrationSegments[selectedVibrationSegmentIndex];
            isLoading = true;
            try
            {
                ChkBandPressOnly.IsChecked = segment.PressOnly;
                LoadBandSteps(segment);
                SliderStart.Value = Clamp(segment.StartPercent, 0, 99);
                SliderEnd.Value = Clamp(segment.EndPercent, 1, 100);
                if (SliderStart.Value >= SliderEnd.Value)
                    SliderStart.Value = Math.Max(0, SliderEnd.Value - 1);
                SliderMedium.Value = BandPower(segment);
                SliderFrequency.Value = Clamp(segment.Frequency, 1, 180);
            }
            finally
            {
                isLoading = false;
            }
            UpdateValueLabels();
        }

        private void CaptureSlidersIntoSelectedSegment()
        {
            if (selectedVibrationSegmentIndex < 0 ||
                selectedVibrationSegmentIndex >= vibrationSegments.Count) return;
            var segment = vibrationSegments[selectedVibrationSegmentIndex];
            segment.PressOnly = ChkBandPressOnly.IsChecked == true;
            segment.StartPercent = Clamp((int)Math.Round(SliderStart.Value), 0, 99);
            segment.EndPercent = Clamp((int)Math.Round(SliderEnd.Value), 1, 100);
            if (segment.StartPercent >= segment.EndPercent)
                segment.StartPercent = Math.Max(0, segment.EndPercent - 1);
            segment.Frequency = Clamp((int)Math.Round(SliderFrequency.Value), 1, 180);
        }

        private void UpdateVibrationSegmentButtons()
        {
            if (VibrationSegmentsBar == null) return;
            var editable = EditorEditable && !Busy && SupportsVibrationSegments;
            VibrationSegmentsBar.Visibility = SupportsVibrationSegments && HasEditorSelection
                ? Visibility.Visible : Visibility.Collapsed;
            CboVibrationSegments.IsEnabled = editable && vibrationSegments.Count > 0;
            ChkBandPressOnly.Visibility = vibrationSegments.Count > 0 ? Visibility.Visible : Visibility.Collapsed;
            BtnAddVibrationSegment.IsEnabled = editable && BandCount < 16;
            BtnRemoveVibrationSegment.IsEnabled = editable && vibrationSegments.Count > 0;
            bool hasBand = SupportsVibrationSegments && vibrationSegments.Count > 0;
            BandContainer.Visibility = HasEditorSelection && !IsWeaponEditor ? Visibility.Visible : Visibility.Collapsed;
            BandPanel.Visibility = hasBand || (!SupportsVibrationSegments && !IsWeaponEditor)
                ? Visibility.Visible : Visibility.Collapsed;
            ZoneDesigner.Visibility = hasBand ? Visibility.Visible : Visibility.Collapsed;
            FixedBandFields.Visibility = SupportsVibrationSegments ? Visibility.Collapsed : Visibility.Visible;
            FixedFrequency.Visibility = FixedBandFields.Visibility;
        }

        private void OnVibrationSegmentSelectionChanged(object sender, SelectionChangedEventArgs e)
        {
            if (updatingVibrationSegments || isLoading || !IsInitialized) return;
            var next = CboVibrationSegments.SelectedIndex;
            if (next < 0 || next >= vibrationSegments.Count ||
                next == selectedVibrationSegmentIndex) return;
            CaptureSlidersIntoSelectedSegment();
            selectedVibrationSegmentIndex = next;
            LoadSelectedVibrationSegmentIntoSliders();
            UpdateTriggerVisual();
        }

        private void OnAddVibrationSegmentClick(object sender, RoutedEventArgs e)
        {
            if (Busy || !EditorEditable || !SupportsVibrationSegments ||
                BandCount >= 16) return;
            CaptureSlidersIntoSelectedSegment();
            var previous = vibrationSegments.Count > 0
                ? vibrationSegments[Clamp(selectedVibrationSegmentIndex, 0, vibrationSegments.Count - 1)]
                : new TriggerVibrationSegment();
            int start, end;
            // Copy the previous section's length (start..end span), place the
            // new section directly after it; if there is no room after, place
            // an equally long section directly before it.
            var length = Math.Max(1, previous.EndPercent - previous.StartPercent);
            if (previous.EndPercent + length <= 100)
            {
                start = previous.EndPercent;
                end = previous.EndPercent + length;
            }
            else if (previous.StartPercent - length >= 0)
            {
                start = previous.StartPercent - length;
                end = previous.StartPercent;
            }
            else if (previous.EndPercent < 100)
            {
                start = previous.EndPercent;
                end = 100;
            }
            else if (previous.StartPercent > 0)
            {
                start = 0;
                end = previous.StartPercent;
            }
            else
            {
                // A 0-100% section leaves no free room; create a 0-50% copy.
                start = 0;
                end = 50;
            }
            var created = new TriggerVibrationSegment
            {
                StartPercent = start,
                EndPercent = end,
                MediumPercent = previous.MediumPercent,
                NormalizedPower = previous.NormalizedPower,
                Frequency = previous.Frequency
            };
            vibrationSegments.Add(created);
            vibrationSegments = vibrationSegments
                .OrderBy(segment => segment.StartPercent)
                .ThenBy(segment => segment.EndPercent)
                .ToList();
            selectedVibrationSegmentIndex = vibrationSegments.IndexOf(created);
            RebuildVibrationSegmentSelector();
            LoadSelectedVibrationSegmentIntoSliders();
            editorDirty = true;
            UpdateTriggerVisual();
        }

        private void OnRemoveVibrationSegmentClick(object sender, RoutedEventArgs e)
        {
            RemoveSelectedVibrationSegment();
        }

        private void RemoveSelectedVibrationSegment()
        {
            if (Busy || !EditorEditable || !SupportsVibrationSegments ||
                vibrationSegments.Count == 0) return;
            CaptureSlidersIntoSelectedSegment();
            selectedVibrationSegmentIndex = Clamp(selectedVibrationSegmentIndex, 0,
                vibrationSegments.Count - 1);
            vibrationSegments.RemoveAt(selectedVibrationSegmentIndex);
            selectedVibrationSegmentIndex = Math.Min(selectedVibrationSegmentIndex,
                vibrationSegments.Count - 1);
            if (selectedVibrationSegmentIndex < 0) selectedVibrationSegmentIndex = 0;
            RebuildVibrationSegmentSelector();
            LoadSelectedVibrationSegmentIntoSliders();
            UpdateVibrationSegmentButtons();
            editorDirty = true;
            UpdateTriggerVisual();
        }

        private void OnTriggerTimelineRightButtonDown(object sender, MouseButtonEventArgs e)
        {
            if (Busy || !EditorEditable || !SupportsVibrationSegments) return;
            var point = e.GetPosition(TriggerBarCanvas);
            var trackWidth = Math.Max(20.0, TriggerBarCanvas.ActualWidth - 10.0);
            TimelineDragMode mode;
            var hit = HitTestTimelineSegment(point, trackWidth, out mode);
            if (hit < 0 || mode == TimelineDragMode.None) { e.Handled = true; return; }
            if (hit != selectedVibrationSegmentIndex)
            {
                CaptureSlidersIntoSelectedSegment();
                selectedVibrationSegmentIndex = hit;
                updatingVibrationSegments = true;
                try { CboVibrationSegments.SelectedIndex = hit; }
                finally { updatingVibrationSegments = false; }
                LoadSelectedVibrationSegmentIntoSliders();
                UpdateTriggerVisual();
            }
            var menu = new ContextMenu
            {
                PlacementTarget = TriggerBarCanvas,
                Placement = System.Windows.Controls.Primitives.PlacementMode.MousePoint
            };
            var remove = new MenuItem
            {
                Header = LocalizationManager.Get("Loc_TriggerStudioRemoveVibrationMenu")
            };
            remove.Click += (s, args) => RemoveSelectedVibrationSegment();
            menu.Items.Add(remove);
            menu.IsOpen = true;
            e.Handled = true;
        }

        // ---------- Dragging vibration sections on the trigger timeline ----------

        private bool CanDragTimelineSegments
        {
            get
            {
                return SupportsVibrationSegments && EditorEditable && !Busy &&
                       !playbackRunning && !isLoading && HasEditorSelection &&
                       vibrationSegments.Count > 0;
            }
        }

        private const double TimelineTrackY = 12.0;
        private const double TimelineTrackHeight = 20.0;

        private int HitTestTimelineSegment(Point point, double trackWidth,
                                           out TimelineDragMode mode)
        {
            mode = TimelineDragMode.None;
            if (point.Y < TimelineTrackY - 10 || point.Y > TimelineTrackY + TimelineTrackHeight + 12) return -1;
            var percent = ClampDouble(point.X / Math.Max(20.0, trackWidth) * 100.0, 0.0, 100.0);
            var edgePercent = Math.Max(0.8, 8.0 / Math.Max(20.0, trackWidth) * 100.0);
            Func<double, double, bool> nearStart = (value, start) =>
                Math.Abs(value - start) <= edgePercent;
            if (selectedVibrationSegmentIndex >= 0 &&
                selectedVibrationSegmentIndex < vibrationSegments.Count)
            {
                var selected = vibrationSegments[selectedVibrationSegmentIndex];
                if (Math.Abs(percent - selected.StartPercent) <= edgePercent)
                {
                    mode = TimelineDragMode.ResizeStart;
                    return selectedVibrationSegmentIndex;
                }
                if (Math.Abs(percent - selected.EndPercent) <= edgePercent)
                {
                    mode = TimelineDragMode.ResizeEnd;
                    return selectedVibrationSegmentIndex;
                }
            }
            for (var index = vibrationSegments.Count - 1; index >= 0; --index)
            {
                var segment = vibrationSegments[index];
                if (percent < segment.StartPercent - edgePercent ||
                    percent > segment.EndPercent + edgePercent) continue;
                var closeToStart = nearStart(percent, segment.StartPercent);
                var closeToEnd = Math.Abs(percent - segment.EndPercent) <= edgePercent;
                if (closeToStart && (!closeToEnd ||
                    Math.Abs(percent - segment.StartPercent) <=
                    Math.Abs(percent - segment.EndPercent)))
                    mode = TimelineDragMode.ResizeStart;
                else if (closeToEnd) mode = TimelineDragMode.ResizeEnd;
                else mode = TimelineDragMode.Move;
                return index;
            }
            return -1;
        }

        private void OnTriggerTimelineMouseDown(object sender, MouseButtonEventArgs e)
        {
            if (TriggerBarCanvas.Background == null)
                TriggerBarCanvas.Background = Brushes.Transparent;
            if (!CanDragTimelineSegments) return;
            var position = e.GetPosition(TriggerBarCanvas);
            var trackWidth = Math.Max(20.0, TriggerBarCanvas.ActualWidth - 10.0);
            TimelineDragMode mode;
            var hit = HitTestTimelineSegment(position, trackWidth, out mode);
            if (hit < 0 || mode == TimelineDragMode.None) return;
            TriggerBarCanvas.Focus();
            if (hit != selectedVibrationSegmentIndex)
            {
                CaptureSlidersIntoSelectedSegment();
                selectedVibrationSegmentIndex = hit;
                updatingVibrationSegments = true;
                try
                {
                    if (hit < CboVibrationSegments.Items.Count)
                        CboVibrationSegments.SelectedIndex = hit;
                }
                finally
                {
                    updatingVibrationSegments = false;
                }
                LoadSelectedVibrationSegmentIntoSliders();
            }
            timelineDragMode = mode;
            timelineDragSegmentIndex = hit;
            timelineDragOrigin = position;
            timelineDragTrackWidth = trackWidth;
            timelineDragStartStart = vibrationSegments[hit].StartPercent;
            timelineDragStartEnd = vibrationSegments[hit].EndPercent;
            timelineDragMoved = false;
            TriggerBarCanvas.CaptureMouse();
            e.Handled = true;
            UpdateTriggerVisual();
        }

        private void OnTriggerTimelineMouseMove(object sender, MouseEventArgs e)
        {
            if (timelineDragMode == TimelineDragMode.None)
            {
                if (!CanDragTimelineSegments)
                {
                    TriggerBarCanvas.Cursor = null;
                    return;
                }
                var hover = e.GetPosition(TriggerBarCanvas);
                var hoverWidth = Math.Max(20.0, TriggerBarCanvas.ActualWidth - 10.0);
                TimelineDragMode hoverMode;
                var hoverIndex = HitTestTimelineSegment(hover, hoverWidth, out hoverMode);
                TriggerBarCanvas.Cursor = hoverIndex < 0 ? null :
                    (hoverMode == TimelineDragMode.Move ? Cursors.SizeAll : Cursors.SizeWE);
                return;
            }
            var position = e.GetPosition(TriggerBarCanvas);
            var delta = (int)Math.Round((position.X - timelineDragOrigin.X) /
                                        Math.Max(20.0, timelineDragTrackWidth) * 100.0);
            if (!ApplyTimelineDragDelta(delta)) return;
            e.Handled = true;
        }

        private bool ApplyTimelineDragDelta(int delta)
        {
            if (timelineDragMode == TimelineDragMode.None ||
                timelineDragSegmentIndex < 0 ||
                timelineDragSegmentIndex >= vibrationSegments.Count) return false;
            var newStart = timelineDragStartStart;
            var newEnd = timelineDragStartEnd;
            switch (timelineDragMode)
            {
                case TimelineDragMode.Move:
                    var shift = Clamp(delta, -timelineDragStartStart, 100 - timelineDragStartEnd);
                    newStart = timelineDragStartStart + shift;
                    newEnd = timelineDragStartEnd + shift;
                    break;
                case TimelineDragMode.ResizeStart:
                    newStart = Clamp(timelineDragStartStart + delta, 0, timelineDragStartEnd - 1);
                    break;
                case TimelineDragMode.ResizeEnd:
                    newEnd = Clamp(timelineDragStartEnd + delta, timelineDragStartStart + 1, 100);
                    break;
            }
            var segment = vibrationSegments[timelineDragSegmentIndex];
            if (segment.StartPercent == newStart && segment.EndPercent == newEnd) return false;
            timelineDragMoved = true;
            segment.StartPercent = newStart;
            segment.EndPercent = newEnd;
            isLoading = true;
            try
            {
                SliderStart.Value = newStart;
                SliderEnd.Value = newEnd;
            }
            finally
            {
                isLoading = false;
            }
            UpdateValueLabels();
            RefreshSelectedVibrationSegmentText();
            editorDirty = true;
            UpdateTriggerVisual();
            return true;
        }

        private void SortVibrationSegmentsKeepingSelected(int selectedIndex)
        {
            if (selectedIndex < 0 || selectedIndex >= vibrationSegments.Count) return;
            var selected = vibrationSegments[selectedIndex];
            vibrationSegments = vibrationSegments
                .OrderBy(segment => segment.StartPercent)
                .ThenBy(segment => segment.EndPercent)
                .ToList();
            selectedVibrationSegmentIndex = Math.Max(0, vibrationSegments.IndexOf(selected));
            RebuildVibrationSegmentSelector();
            LoadSelectedVibrationSegmentIntoSliders();
        }

        private void FinishTimelineDrag(bool releaseCapture)
        {
            if (timelineDragMode == TimelineDragMode.None) return;
            var moved = timelineDragMoved;
            var index = timelineDragSegmentIndex;
            timelineDragMode = TimelineDragMode.None;
            timelineDragSegmentIndex = -1;
            timelineDragMoved = false;
            if (releaseCapture && TriggerBarCanvas.IsMouseCaptured)
                TriggerBarCanvas.ReleaseMouseCapture();
            TriggerBarCanvas.Cursor = null;
            if (moved)
            {
                SortVibrationSegmentsKeepingSelected(index);
                editorDirty = true;
                UpdateTriggerVisual();
            }
        }

        private void OnTriggerTimelineMouseUp(object sender, MouseButtonEventArgs e)
        {
            if (timelineDragMode == TimelineDragMode.None) return;
            FinishTimelineDrag(true);
            e.Handled = true;
        }

        private void OnTriggerTimelineLostMouseCapture(object sender, MouseEventArgs e)
        {
            FinishTimelineDrag(false);
        }

        private void OnTriggerTimelineMouseLeave(object sender, MouseEventArgs e)
        {
            if (timelineDragMode == TimelineDragMode.None) TriggerBarCanvas.Cursor = null;
        }

        private static double ClampDouble(double value, double minimum, double maximum)
        {
            return Math.Max(minimum, Math.Min(maximum, value));
        }

        // ---------- Trigger / weapon preset palette (1:1 Controller Test mapping) ----------

        private void InitializePresetPalette()
        {
            if (PresetModesPanel == null || PresetWeaponsPanel == null) return;
            PresetModesPanel.Children.Clear();
            PresetWeaponsPanel.Children.Clear();
            foreach (var preset in TriggerEditorPresets.All)
            {
                var name = LocalizationManager.Get(preset.NameKey);
                var panel = preset.IsWeapon ? PresetWeaponsPanel : PresetModesPanel;
                panel.Children.Add(CreatePresetCard(preset, name));
            }
            if (TriggerEditorPresets.Find(selectedPresetCardId) == null ||
                !TriggerEditorPresets.Find(selectedPresetCardId).IsWeapon)
                selectedPresetCardId = "weapon:machinegun";
            SyncPresetControls(TriggerEditorPresets.Find(selectedPresetCardId));
            UpdatePresetCardSelectionStyles();
            UpdatePresetChipAvailability();
        }

        private static string PresetDescriptionKey(TriggerEditorPreset preset)
        {
            switch (preset.Id)
            {
                case "mode:resistance": return "Loc_PaletteDescResistance";
                case "mode:pulsation": return "Loc_PaletteDescPulsation";
                case "mode:snap": return "Loc_PaletteDescSnap";
                case "mode:bow": return "Loc_PaletteDescBow";
                case "weapon:machinegun": return "Loc_TriggerPresetDescMachineGun";
                case "weapon:rifle": return "Loc_TriggerPresetDescRifle";
                case "weapon:smg": return "Loc_TriggerPresetDescSubmachineGun";
                case "weapon:lmg": return "Loc_TriggerPresetDescLightMachineGun";
                case "weapon:pistol": return "Loc_TriggerPresetDescPistol";
                case "weapon:shotgun": return "Loc_TriggerPresetDescShotgun";
                case "weapon:sniperrifle": return "Loc_TriggerPresetDescSniperRifle";
                case "weapon:sword": return "Loc_TriggerPresetDescSword";
                case "weapon:blade": return "Loc_TriggerPresetDescBlade";
                case "weapon:dagger": return "Loc_TriggerPresetDescDagger";
                case "weapon:axe": return "Loc_TriggerPresetDescAxe";
                default: return "Loc_TriggerPresetDescClub";
            }
        }

        // Two layers share a fixed 40-unit artboard so the family keeps the
        // same optical size and line weight at different display scales.
        private static string[] PresetArtwork(string id)
        {
            switch (id)
            {
                case "weapon:machinegun": return new[] {
                    "M2,15 H8 L11,12 H26 V14 H35 V17 H26 V20 H13 L10,27 H6 L8,20 H6 L2,22 Z M14,12 L16,8 H23 L25,12 Z",
                    "M14,21 H24 V29 H14 Z M31,12 V10 H35 V12 Z M36,14 L40,12 V19 L36,17 Z",
                    "M16,23 V27 M19,23 V27 M22,23 V27 M17,11 H22" };
                case "weapon:rifle": return new[] {
                    "M1,18 L9,15 H13 V13 H24 L26,15 H34 V17 H27 L24,20 H14 L12,26 H8 L10,20 L2,24 Z M17,13 V10 H23 V13 Z M29,15 V12 H31 V15 Z",
                    "M16,21 H21 Q21,25 25,28 L21,31 Q17,28 16,21 Z M34,14 H39 V18 H34 Z",
                    "M14,16 H21 M25,16 H29" };
                case "weapon:smg": return new[] {
                    "M2,14 H10 L13,11 H16 V14 H26 V12 H29 V15 H35 V19 H30 V22 H19 L17,29 H11 L12,21 H6 L2,24 Z M8,16 H4 V19 H8 Z",
                    "M22,23 H27 L29,33 H24 Z M33,14 H38 V20 H33 Z",
                    "M14,17 H18 M21,17 H27 M24,26 L25,30" };
                case "weapon:lmg": return new[] {
                    "M1,16 H9 L12,13 H27 V15 H37 V18 H28 V20 H12 L10,27 H6 L7,21 L1,23 Z M13,13 V9 H23 V13 H21 V11 H15 V13 Z M29,17 L35,29 H32 L28,22 L26,29 H23 L27,17 Z",
                    "M13,24 A5.5,5.5 0 1 0 24,24 A5.5,5.5 0 1 0 13,24 Z M36,14 H39 V19 H36 Z",
                    "M17,24 A1.5,1.5 0 1 0 20,24 A1.5,1.5 0 1 0 17,24 Z M13,16 H24" };
                case "weapon:pistol": return new[] {
                    "M7,10 H10 V12 H30 V10 H33 V12 H36 V19 H23 L21,24 H17 L15,31 H6 L10,20 H5 V16 L7,15 Z M17,20 V22 H20 L21,20 Z",
                    "M7,13 H35 V16 H7 Z M11,22 H15 L13,29 H9 Z",
                    "M10,14 L9,16 M13,14 L12,16 M16,14 L15,16 M25,18 H31" };
                case "weapon:shotgun": return new[] {
                    "M1,24 L10,19 H14 L18,16 H38 V19 H20 L17,22 H13 L11,25 L9,24 L3,30 Z M23,20 H35 V22 H23 Z",
                    "M18,20 H30 V24 H18 Z M30,12 H37 V15 H30 Z M23,12 H29 V15 H23 Z",
                    "M21,21 V23 M24,21 V23 M27,21 V23" };
                case "weapon:sniperrifle": return new[] {
                    "M1,20 L9,17 H25 V19 H36 V17 H39 V22 H36 V21 H23 L20,23 H13 L11,28 H8 L9,22 L2,25 Z M10,11 H14 V15 H10 Z M14,12 H22 L26,10 V16 L22,14 H14 Z M16,14 H19 V17 H16 Z",
                    "M24,21 L29,30 H26 L23,25 L21,30 H18 Z M14,23 H18 V27 H14 Z M17,10 V8 H21 V10 Z",
                    "M12,19 H20" };
                case "weapon:sword": return new[] {
                    "M11,24 L28,7 L36,4 L33,12 L16,29 Z M4,32 L10,26 L14,30 L8,36 L6,38 L2,34 Z",
                    "M6,21 L9,19 L21,31 L19,34 Z M15,26 L33,8 L17,28 Z",
                    "M7,30 L10,33 M10,27 L13,30" };
                case "weapon:blade": return new[] {
                    "M4,27 Q22,24 35,4 Q35,23 17,30 L12,31 Z M10,29 L15,32 L7,38 L3,34 Z",
                    "M10,27 Q25,24 34,9 Q29,24 16,29 Z M8,24 L11,23 L18,33 L15,35 Z",
                    "M7,33 L9,35" };
                case "weapon:dagger": return new[] {
                    "M20,2 L26,17 L22,23 H18 L14,17 Z M17,24 H23 V34 H17 Z",
                    "M20,6 L24,17 L20,21 Z M10,21 H30 L29,25 L21,24 H18 L11,25 Z M16,34 H24 V37 H16 Z",
                    "M17,29 L23,27 M17,32 L23,30" };
                case "weapon:axe": return new[] {
                    "M22,6 L26,4 Q30,10 37,9 Q37,20 28,24 Q28,17 20,15 L14,12 L17,7 Z M20,13 L24,16 L10,37 L5,34 Z",
                    "M33,10 L37,9 Q37,20 28,24 L28,20 Q34,16 33,10 Z M7,31 L12,34 L10,37 L5,34 Z",
                    "M19,10 L23,12 M11,28 L14,30" };
                case "weapon:club": return new[] {
                    "M6,32 L17,20 Q20,11 29,5 Q34,2 37,8 Q39,12 32,18 L22,25 L10,36 L8,38 L3,33 Z",
                    "M15,22 L19,18 L25,24 L21,27 Z M23,11 L26,8 L34,16 L31,19 Z M4,31 L11,36 L8,39 L2,34 Z",
                    "M25,16 L28,13 M11,29 L14,32" };
                case "mode:resistance": return new[] {
                    "M4,26 H10 V34 H4 Z M13,21 H19 V34 H13 Z M22,16 H28 V34 H22 Z M31,11 H37 V34 H31 Z",
                    "M3,20 L25,5 L23,2 H33 L30,12 L27,8 L5,23 Z", "" };
                case "mode:snap": return new[] {
                    "M21,2 L7,23 H18 L14,38 L33,15 H22 L27,2 Z",
                    "M4,10 L6,8 L12,14 L10,16 Z M2,27 L10,25 L11,28 L3,30 Z M29,25 L36,30 L34,33 L27,27 Z M32,11 L38,7 L39,10 L33,14 Z", "" };
                case "mode:pulsation": return new[] {
                    "M1,18 H8 L13,5 H16 L22,29 L26,12 H29 L33,19 H39 V22 H31 L28,18 L24,35 H20 L14,12 L10,22 H1 Z",
                    "M3,27 H6 V31 H3 Z M9,27 H12 V31 H9 Z M30,5 H33 V9 H30 Z M36,5 H39 V9 H36 Z", "" };
                case "mode:bow": return new[] {
                    "M9,2 Q19,6 23,18 V22 Q19,34 9,38 L8,35 Q18,29 19,20 Q18,11 8,5 Z M9,4 L5,20 L9,36 H7 L3,20 L7,4 Z",
                    "M2,18 H30 V14 L39,20 L30,26 V22 H2 Z", "" };
                case "rhythm": return new[] {
                    "M2,17 H6 V24 H2 Z M10,9 H14 V31 H10 Z M18,4 H22 V36 H18 Z M26,12 H30 V28 H26 Z M34,17 H38 V24 H34 Z", "", "" };
                default: return new[] {
                    "M3,11 L20,3 L37,11 L20,19 Z M3,26 L20,34 L37,26 V30 L20,38 L3,30 Z",
                    "M3,17 L20,25 L37,17 V21 L20,29 L3,21 Z", "" };
            }
        }

        private static Border PresetBadge(string id)
        {
            bool mode = !id.StartsWith("weapon:", StringComparison.Ordinal);
            var art = PresetArtwork(id);
            var canvas = new Canvas { Width = 40, Height = 40 };
            for (int i = 0; i < art.Length; ++i)
            {
                if (art[i].Length == 0) continue;
                var color = mode ? ModeAccent : PresetIconStroke;
                canvas.Children.Add(new System.Windows.Shapes.Path
                {
                    Data = Geometry.Parse(art[i]),
                    Fill = i == 0 ? TextBrush : i == 1 ? color : null,
                    Stroke = i == 2 ? PresetIconBg : null,
                    StrokeThickness = 1.65, StrokeStartLineCap = PenLineCap.Round, StrokeEndLineCap = PenLineCap.Round
                });
            }
            return new Border
            {
                Width = 39, Height = 39, CornerRadius = new CornerRadius(9),
                Background = mode ? ModeChipBg : PresetIconBg,
                VerticalAlignment = VerticalAlignment.Center,
                Child = new Viewbox { Width = 32, Height = 32, Child = canvas }
            };
        }

        private void OnPresetBadgeChanged(object sender, DependencyPropertyChangedEventArgs e)
        {
            var item = e.NewValue as UserTriggerPreset;
            ((Border)sender).Child = item == null ? null :
                PresetBadge(item.BaseId ?? (item.Pattern?.Rhythm == null ? "pattern" : "rhythm"));
        }

        private Border CreatePresetCard(TriggerEditorPreset preset, string name)
        {
            var card = new Border
            {
                Tag = preset.Id,
                Height = 54, Margin = new Thickness(3),
                CornerRadius = new CornerRadius(10),
                ToolTip = name + " · " + LocalizationManager.Get(PresetDescriptionKey(preset)),
                BorderThickness = new Thickness(1),
                BorderBrush = PresetCardBorder,
                Background = PresetCardBg,
                Padding = new Thickness(7, 2, 5, 2),
                Cursor = Cursors.Hand
            };
            var grid = new Grid();
            grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(50) });
            grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            var badge = PresetBadge(preset.Id);
            Grid.SetColumn(badge, 0);
            var texts = new StackPanel { VerticalAlignment = VerticalAlignment.Center };
            var title = MakeText(name, 12.5, TextBrush, FontWeights.SemiBold);
            title.TextTrimming = TextTrimming.CharacterEllipsis;
            var desc = MakeText(LocalizationManager.Get(PresetDescriptionKey(preset)), 11, SoftTextBrush);
            desc.TextWrapping = TextWrapping.NoWrap;
            desc.TextTrimming = TextTrimming.CharacterEllipsis;
            desc.MaxHeight = 34;
            desc.Margin = new Thickness(0, 1, 0, 0);
            desc.LineHeight = 14;
            texts.Children.Add(title);
            texts.Children.Add(desc);
            Grid.SetColumn(texts, 1);
            grid.Children.Add(badge);
            grid.Children.Add(texts);
            card.Child = grid;
            card.PreviewMouseLeftButtonDown += OnPresetElementMouseDown;
            card.PreviewMouseMove += OnPresetElementMouseMove;
            card.PreviewMouseLeftButtonUp += OnPresetElementMouseUp;
            return card;
        }

        // Unified custom drag + double-click handling for weapon cards and
        // the additional mode cards. A DoDragDrop from a WPF Popup was unreliable
        // (and cards lost MouseMove as soon as the pointer left them), so the
        // pressed element captures the mouse and we hit-test the timeline in
        // main-window coordinates. Releasing over the timeline adds the preset
        // at that point; double-click adds it at the native test start.
        private void OnPresetElementMouseDown(object sender, MouseButtonEventArgs e)
        {
            if (Busy || !EditorEditable) return;
            var element = sender as FrameworkElement;
            var id = element != null ? element.Tag as string : null;
            if (string.IsNullOrEmpty(id)) return;
            var preset = TriggerEditorPresets.Find(id);
            if (preset == null) return;
            if (presetPreviewDebounceTimer != null) presetPreviewDebounceTimer.Stop();
            SelectPresetCard(id);
            if (e.ClickCount == 2)
            {
                ResetPresetDrag();
                AddTriggerPreset(id, null);
                e.Handled = true;
                return;
            }
            presetDragStart = e.GetPosition(this);
            presetDragId = id;
            presetDragElement = element;
            presetDragMoved = false;
            presetDragOverTimeline = false;
            try { element.CaptureMouse(); } catch { }
            e.Handled = true;
        }

        private void OnPresetElementMouseMove(object sender, MouseEventArgs e)
        {
            if (!presetDragStart.HasValue || string.IsNullOrEmpty(presetDragId)) return;
            if (!presetDragMoved)
            {
                if (e.LeftButton != MouseButtonState.Pressed)
                {
                    ResetPresetDrag();
                    return;
                }
                var current = e.GetPosition(this);
                if (Math.Abs(current.X - presetDragStart.Value.X) < SystemParameters.MinimumHorizontalDragDistance &&
                    Math.Abs(current.Y - presetDragStart.Value.Y) < SystemParameters.MinimumVerticalDragDistance)
                    return;
                presetDragMoved = true;
                Mouse.OverrideCursor = Cursors.Cross;
            }
            UpdatePresetDragHover(e);
            e.Handled = true;
        }

        private void OnPresetElementMouseUp(object sender, MouseButtonEventArgs e)
        {
            if (string.IsNullOrEmpty(presetDragId)) return;
            var id = presetDragId;
            var moved = presetDragMoved;
            var over = presetDragOverTimeline;
            var point = TriggerBarCanvas != null ? e.GetPosition(TriggerBarCanvas) : new Point(-1, -1);
            ResetPresetDrag();
            if (moved && over && CanAddTriggerPreset)
            {
                var trackWidth = Math.Max(20.0, TriggerBarCanvas.ActualWidth - 10.0);
                var percent = Clamp((int)Math.Round(point.X / trackWidth * 100.0), 1, 100);
                AddTriggerPreset(id, percent);
                StopPresetPreview();
            }
            else if (!moved && !Busy)
            {
                // A plain click selects the card/chip and immediately auditions
                // that preset on the gamepad (no need to drag it in first).
                var preset = TriggerEditorPresets.Find(id);
                if (preset != null && EditorEditable)
                    _ = PreviewPresetOnGamepadAsync(preset);
            }
            e.Handled = true;
        }

        // ---------- Instant gamepad audition on card/mode selection ----------

        private TriggerKickdownProfile BuildPresetPreviewProfile(TriggerEditorPreset preset,
            int strengthPercent, int periodPercent)
        {
            var source = ReadEditorProfile();
            if (source == null)
            {
                source = new TriggerKickdownProfile
                {
                    Game = SelectedGame ?? settings.TriggerStudioGameProcess ?? string.Empty,
                    Name = SelectedGame ?? string.Empty,
                    Mode = 0x21,
                    SourceSide = selectedRecorded != null ? selectedRecorded.Side : "rt",
                    StartPercent = 0, ClickPercent = 1, MediumPercent = 0, Frequency = 85,
                    Effects = new List<TriggerEffectItem>(),
                    WeaponPresets = new List<TriggerWeaponPresetEffect>(),
                    VibrationSegments = new List<TriggerVibrationSegment>(),
                    VibrationSegmentsSpecified = true,
                    VibrationBoostPercent = 100
                };
            }
            var preview = source.Clone();
            preview.Rhythm = null;
            preview.Mode = 0x21;
            preview.Effects = new List<TriggerEffectItem>();
            preview.WeaponPresets = new List<TriggerWeaponPresetEffect>();
            preview.VibrationSegments = new List<TriggerVibrationSegment>();
            preview.VibrationSegmentsSpecified = true;
            preview.StartPercent = 0;
            preview.ClickPercent = 1;
            preview.MediumPercent = 0;
            preview.NormalizedPower = false;
            preview.Frequency = 85;
            if (preset.IsWeapon)
            {
                var presetName = preset.Id.StartsWith("weapon:", StringComparison.OrdinalIgnoreCase)
                    ? preset.Id.Substring("weapon:".Length) : preset.Id;
                preview.WeaponPresets.Add(new TriggerWeaponPresetEffect
                {
                    Preset = presetName,
                    Level = 4,
                    StartRaw = PresetStartRaw(preset),
                    StrengthPercent = Clamp(strengthPercent, 25, 150),
                    PeriodPercent = PresetHasFrequencyControl(preset)
                        ? Clamp(periodPercent, 25, 200) : 100
                });
                return preview;
            }
            if (preset.Kind == TriggerEditorPresetKind.Snap)
            {
                preview.Effects.Add(new TriggerEffectItem
                {
                    PositionPercent = ModeStart(preset), Shape = 1,
                    StrengthPercent = Clamp(strengthPercent, 25, 150)
                });
                return preview;
            }
            var band = MakeModeBand(preset, strengthPercent, null);
            preview.VibrationSegments.Add(band);
            preview.StartPercent = band.StartPercent;
            preview.ClickPercent = band.EndPercent;
            preview.MediumPercent = band.MediumPercent;
            preview.NormalizedPower = band.NormalizedPower;
            preview.Frequency = band.Frequency;
            return preview;
        }

        private async Task PreviewPresetOnGamepadAsync(TriggerEditorPreset preset, UserTriggerPreset pattern = null)
        {
            if ((preset == null && pattern == null) || Busy || !EditorEditable) return;
            var version = ++presetPreviewVersion;
            presetPreviewPresetId = preset == null ? "" : preset.Id;
            var startRaw = (int)PresetStart.Value;
            var frequencySetting = SliderPresetFrequency.Value;
            var strengthPercent = PresetStrengthPercentValue();
            var periodPercent = PresetHasFrequencyControl(preset)
                ? PresetFrequencyPeriodPercent() : 100;
            TriggerKickdownProfile preview;
            try
            {
                preview = pattern != null ? pattern.Pattern.ApplyTo(ReadEditorProfile())
                    : BuildPresetPreviewProfile(preset, strengthPercent, periodPercent);
                if (pattern?.Pattern?.VibrationOnly == true || sequence != null)
                {
                    // Hear the designed rhythm even if the target has a weapon train.
                    preview.WeaponPresets.Clear();
                    preview.Effects.Clear();
                    preview.VibrationSegments.RemoveAll(b => !string.IsNullOrEmpty(b.Curve));
                    if (preview.VibrationSegments.Count == 1)
                    {
                        var band = preview.VibrationSegments[0];
                        preview.StartPercent = band.StartPercent;
                        preview.ClickPercent = band.EndPercent;
                        preview.MediumPercent = band.MediumPercent;
                        preview.NormalizedPower = band.NormalizedPower;
                        preview.Frequency = band.Frequency;
                    }
                }
            }
            catch (Exception ex)
            {
                SetEditorStatus(string.Format(
                    LocalizationManager.Get("Loc_TriggerStudioSimulateFailed"), ex.Message));
                return;
            }
            var game = string.IsNullOrWhiteSpace(preview.Game) ? SelectedGame : preview.Game;
            var playbackSide = "both";
            if (ChkApplyBoth.IsChecked != true)
                playbackSide = string.Equals(preview.SourceSide, "lt", StringComparison.OrdinalIgnoreCase)
                    ? "lt" : "rt";
            var hadBridge = SessionActive || (sessionManager != null && sessionManager.IsSessionActive);
            if (hadBridge || (sessionManager != null && sessionManager.IsBusy))
            {
                sessionOperationPending = true;
                UpdateEditorEnabledState();
                SetEditorStatus(LocalizationManager.Get("Loc_TriggerStudioStoppingBridgeForPlay"));
                var stopped = await StopBridgeForPlaybackAsync();
                sessionOperationPending = false;
                UpdateEditorEnabledState();
                if (version != presetPreviewVersion) return;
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
            if (version != presetPreviewVersion) return;
            try
            {
                TriggerStudioProfiles.WriteSinglePreview(TriggerStudioPaths.PreviewProfilePath, preview);
            }
            catch (Exception ex)
            {
                SetEditorStatus(string.Format(
                    LocalizationManager.Get("Loc_TriggerStudioSimulateFailed"), ex.Message));
                return;
            }
            string resolvedTuningGame;
            var strength = ResolvePlaybackTriggerStrength(game, out resolvedTuningGame);
            if (presetPreviewRunning)
            {
                // Let the previous audition exit off the UI thread before the
                // next preset is started; StopPresetPreview bumps the version.
                await Task.Run(() => testService.StopCustomTriggerPlayback());
                if (version != presetPreviewVersion) return;
            }
            presetPreviewRunning = false;
            bool started;
            try
            {
                started = testService.StartCustomTriggerPlayback(
                    TriggerStudioPaths.PreviewProfilePath, playbackSide, strength);
            }
            catch (Exception ex)
            {
                SetEditorStatus(string.Format(
                    LocalizationManager.Get("Loc_TriggerStudioSimulateFailed"), ex.Message));
                UpdateEditorEnabledState();
                return;
            }
            if (version != presetPreviewVersion) return;
            if (!started)
            {
                var reason = testService.LastCliError;
                if (string.IsNullOrWhiteSpace(reason))
                    reason = LocalizationManager.Get("Loc_TriggerStudioSimulateFailedGeneric");
                SetEditorStatus(string.Format(
                    LocalizationManager.Get("Loc_TriggerStudioSimulateFailed"), reason));
                UpdateEditorEnabledState();
                return;
            }
            presetPreviewRunning = true;
            UpdateEditorEnabledState();
            SetEditorStatus(string.Format(
                LocalizationManager.Get("Loc_TriggerStudioPresetPreviewing"),
                pattern != null ? pattern.Name : LocalizationManager.Get(preset.NameKey)));
            if (preset != null && version == presetPreviewVersion &&
                ((int)PresetStart.Value != startRaw || PresetStrengthPercentValue() != strengthPercent ||
                 SliderPresetFrequency.Value != frequencySetting))
            {
                // Sliders moved while a bridge stop or the start was in flight.
                SchedulePresetPreviewRefresh();
            }
            try
            {
                AppLog.WriteLine("tray_detection.log",
                    "[TriggerStudio] Preset preview: id='" + (preset == null ? "pattern" : preset.Id) + "' strength=" + strength +
                    " side=" + playbackSide + " game='" + (game ?? string.Empty) + "'");
            }
            catch { }
        }

        private void SchedulePresetPreviewRefresh()
        {
            if (presetPreviewDebounceTimer == null) return;
            // Debounce slider ticks: restart the audition once the user pauses.
            presetPreviewDebounceTimer.Stop();
            presetPreviewDebounceTimer.Start();
        }

        private void OnPresetPreviewDebounceTick(object sender, EventArgs e)
        {
            if (presetPreviewDebounceTimer != null) presetPreviewDebounceTimer.Stop();
            if (string.IsNullOrEmpty(presetPreviewPresetId)) return;
            if (PresetPopup == null || !PresetPopup.IsOpen) return;
            if (Busy)
            {
                if (sessionOperationPending) SchedulePresetPreviewRefresh();
                return;
            }
            if (!EditorEditable) return;
            var preset = TriggerEditorPresets.Find(presetPreviewPresetId);
            if (preset != null) _ = PreviewPresetOnGamepadAsync(preset);
        }

        private void StopPresetPreview()
        {
            presetPreviewVersion++;
            presetPreviewPresetId = "";
            if (presetPreviewDebounceTimer != null) presetPreviewDebounceTimer.Stop();
            if (!presetPreviewRunning) return;
            presetPreviewRunning = false;
            try { testService.StopCustomTriggerPlayback(); } catch { }
            try { UpdateEditorEnabledState(); } catch { }
        }

        private void UpdatePresetDragHover(MouseEventArgs e)
        {
            if (!presetDragMoved || TriggerBarCanvas == null || !CanAddTriggerPreset)
            {
                presetDragOverTimeline = false;
                if (TriggerBarCanvas != null) TriggerBarCanvas.Background = Brushes.Transparent;
                return;
            }
            var point = e.GetPosition(TriggerBarCanvas);
            var over = point.X >= 0 && point.Y >= 0 &&
                       point.X <= TriggerBarCanvas.ActualWidth &&
                       point.Y <= TriggerBarCanvas.ActualHeight;
            presetDragOverTimeline = over;
            TriggerBarCanvas.Background = over ? PresetDropBrush : Brushes.Transparent;
            if (over)
            {
                var trackWidth = Math.Max(20.0, TriggerBarCanvas.ActualWidth - 10.0);
                var percent = Clamp((int)Math.Round(point.X / trackWidth * 100.0), 1, 100);
                var preset = TriggerEditorPresets.Find(presetDragId);
                if (preset != null)
                    SetEditorStatus(string.Format(
                        LocalizationManager.Get("Loc_TriggerStudioPresetDragDropHint"),
                        LocalizationManager.Get(preset.NameKey), percent));
            }
        }

        private void ResetPresetDrag()
        {
            presetDragMoved = false;
            presetDragOverTimeline = false;
            if (presetDragElement != null)
            {
                try { presetDragElement.ReleaseMouseCapture(); } catch { }
                presetDragElement = null;
            }
            presetDragStart = null;
            presetDragId = null;
            Mouse.OverrideCursor = null;
            // Every timeline child is IsHitTestVisible=false so the Canvas is the
            // single mouse target. A null Background makes the Canvas invisible
            // to hit testing, which broke section click/drag after closing the
            // presets window (ResetPresetDrag runs from the close path). Always
            // keep the transparent hit surface.
            if (TriggerBarCanvas != null) TriggerBarCanvas.Background = Brushes.Transparent;
        }

        private void SelectPresetCard(string id)
        {
            var preset = TriggerEditorPresets.Find(id);
            if (preset == null) return;
            if (selectedPresetCardId != id)
            {
                selectedPresetCardId = id;
                SyncPresetControls(preset);
                UpdatePresetCardSelectionStyles();
            }
            UpdatePresetChipAvailability();
        }

        private void UpdatePresetCardSelectionStyles()
        {
            if (PresetWeaponsPanel == null) return;
            foreach (var panel in new[] { PresetWeaponsPanel, PresetModesPanel })
            foreach (Border card in panel.Children)
            {
                bool selected = string.Equals((string)card.Tag, selectedPresetCardId, StringComparison.OrdinalIgnoreCase);
                card.Background = selected ? PresetCardSelBg : PresetCardBg;
                card.BorderBrush = selected ? PresetCardSelBorder : PresetCardBorder;
                var badge = (Border)((Grid)card.Child).Children[0];
                badge.Background = selected ? PresetIconSelBg : panel == PresetModesPanel ? ModeChipBg : PresetIconBg;
            }
        }

        private static bool PresetHasFrequencyControl(TriggerEditorPreset preset)
        {
            return preset != null && preset.IsWeapon && preset.Kind == TriggerEditorPresetKind.Pulsation;
        }

        private int PresetFrequencyPeriodPercent()
        {
            return PeriodForRate(presetPendingFrequency);
        }

        private static int PeriodForRate(int rate) => 150 - 25 * Clamp(rate, 0, 2);

        private static string RateLabel(int rate)
        {
            return LocalizationManager.Get(rate == 0 ? "Loc_TriggerStudioPresetFreqLow" :
                rate == 1 ? "Loc_TriggerStudioPresetFreqMedium" : "Loc_TriggerStudioPresetFreqHigh");
        }

        private int PresetStartRaw(TriggerEditorPreset preset)
        {
            return preset.Id == selectedPresetCardId ? (int)PresetStart.Value : preset.DefaultStartRaw;
        }

        private int ModeStart(TriggerEditorPreset preset)
        {
            if (preset.Id == selectedPresetCardId) return (int)PresetStart.Value;
            return preset.IsBand ? 10 : DefaultSnapPosition();
        }

        private void SyncPresetControls(TriggerEditorPreset preset, UserTriggerPreset saved = null)
        {
            if (preset == null || SliderPresetFrequency == null ||
                SliderPresetStrength == null) return;
            updatingPresetControls = true;
            try
            {
                presetPendingFrequency = saved == null ? 2 : saved.Rate;
                presetPendingStrength = saved == null ? 100 : saved.Strength;
                SliderPresetFrequency.Minimum = preset.IsBand ? 1 : 0;
                SliderPresetFrequency.Maximum = preset.IsBand ? 180 : 2;
                SliderPresetFrequency.Value = preset.IsBand ? (saved?.FrequencyHz ?? preset.DefaultHz) : presetPendingFrequency;
                normalizedModePower = preset.IsBand && saved?.NormalizedPower == true;
                SliderPresetStrength.Minimum = preset.IsBand ? 0 : 25;
                SliderPresetStrength.Maximum = preset.IsBand ? 100 : 150;
                SliderPresetStrength.TickFrequency = preset.IsBand ? 1 : 5;
                SliderPresetStrength.Value = preset.IsBand && !normalizedModePower
                    ? VibrationPower.Display(preset.LegacyMedium(presetPendingStrength), false, legacyBoost)
                    : presetPendingStrength;
                PresetStart.Minimum = preset.IsWeapon || preset.IsBand ? 0 : 1;
                PresetStart.Maximum = preset.IsWeapon ? 255 : preset.IsBand ? 99 : 100;
                PresetStart.Value = preset.IsWeapon ? (saved?.StartRaw ?? preset.DefaultStartRaw) :
                    (saved?.ModeStart ?? (preset.IsBand ? 10 : DefaultSnapPosition()));
            }
            finally
            {
                updatingPresetControls = false;
            }
            UpdatePresetSliderLabels();
        }

        private void OnPresetSliderChanged(object sender, RoutedPropertyChangedEventArgs<double> e)
        {
            if (!IsInitialized || updatingPresetControls) return;
            if (SliderPresetFrequency != null)
                presetPendingFrequency = Clamp((int)Math.Round(SliderPresetFrequency.Value), 0, 2);
            if (sender == SliderPresetStrength && SliderPresetStrength != null)
            {
                normalizedModePower = TriggerEditorPresets.Find(selectedPresetCardId)?.IsBand == true;
                presetPendingStrength = (int)Math.Round(SliderPresetStrength.Value);
            }
            UpdatePresetSliderLabels();
            if (PresetPopup != null && PresetPopup.IsOpen &&
                !string.IsNullOrEmpty(presetPreviewPresetId))
                SchedulePresetPreviewRefresh();
        }

        private void UpdatePresetSliderLabels()
        {
            if (PresetStart == null || SliderPresetFrequency == null || TxtPresetFrequencyValue == null ||
                SliderPresetStrength == null || TxtPresetStrengthValue == null) return;
            var preset = TriggerEditorPresets.Find(selectedPresetCardId);
            if (preset == null) return;
            var auto = PresetHasFrequencyControl(preset) || preset.IsBand;
            PresetStartValue.Text = (preset.IsWeapon ? Math.Round(PresetStart.Value * 100 / 255) : PresetStart.Value) + "%";
            // Keep the Frequency row in the layout for every preset (dimmed and
            // disabled for single-shot/melee) so selecting another card never
            // changes the window height or shifts the controls below.
            if (PresetFrequencyPanel != null)
            {
                PresetFrequencyPanel.Visibility = Visibility.Visible;
                PresetFrequencyPanel.Opacity = auto ? 1.0 : 0.42;
            }
            SliderPresetFrequency.IsEnabled = auto && CanUseSnapPresets;
            var freq = Clamp(presetPendingFrequency, 0, 2);
            TxtPresetFrequencyValue.Text = preset.IsBand ? Label("RhythmHz", (int)SliderPresetFrequency.Value) :
                auto ? RateLabel(freq) : "—";
            var strength = (int)Math.Round(SliderPresetStrength.Value);
            TxtPresetStrengthValue.Text = strength.ToString(CultureInfo.InvariantCulture) + "%";
        }

        private int PresetStrengthPercentValue()
        {
            return presetPendingStrength;
        }

        private bool CanUseSnapPresets
        {
            get { return SupportsVibrationSegments || IsWeaponEditor; }
        }

        private void UpdatePresetChipAvailability()
        {
            if (PresetModesPanel == null || PresetWeaponsPanel == null) return;
            var editable = EditorEditable && !Busy && HasEditorSelection && !isLoading;
            foreach (var panel in new Panel[] { PresetModesPanel, PresetWeaponsPanel })
            {
                foreach (var child in panel.Children)
                {
                    var chip = child as FrameworkElement;
                    if (chip == null) continue;
                    var preset = TriggerEditorPresets.Find(chip.Tag as string);
                    if (preset == null) continue;
                    var allowed = editable && (preset.IsWeapon ||
                        preset.Kind == TriggerEditorPresetKind.Snap
                            ? CanUseSnapPresets
                            : SupportsVibrationSegments);
                    chip.IsEnabled = allowed;
                    chip.Opacity = allowed ? 1.0 : 0.45;
                }
            }
            if (BtnPresets != null)
                BtnPresets.IsEnabled = EditorEditable && !Busy && HasEditorSelection && CanUseSnapPresets;
            UpdatePaletteActions();
        }

        private void OnPresetHeaderMouseDown(object sender, MouseButtonEventArgs e)
        {
            if (e.LeftButton != MouseButtonState.Pressed) return;
            if (BtnClosePresets != null && BtnClosePresets.IsMouseOver) return;
            presetHeaderDragging = true;
            presetHeaderDragStart = e.GetPosition(this);
            presetHeaderStartOffsetX = PresetPopup.HorizontalOffset;
            presetHeaderStartOffsetY = PresetPopup.VerticalOffset;
            try { PresetHeader.CaptureMouse(); } catch { }
            e.Handled = true;
        }

        private void OnPresetHeaderMouseMove(object sender, MouseEventArgs e)
        {
            if (!presetHeaderDragging) return;
            if (e.LeftButton != MouseButtonState.Pressed) { EndPresetHeaderDrag(); return; }
            var point = e.GetPosition(this);
            PresetPopup.HorizontalOffset = presetHeaderStartOffsetX +
                (point.X - presetHeaderDragStart.X);
            PresetPopup.VerticalOffset = presetHeaderStartOffsetY +
                (point.Y - presetHeaderDragStart.Y);
            e.Handled = true;
        }

        private void OnPresetHeaderMouseUp(object sender, MouseButtonEventArgs e)
        {
            if (!presetHeaderDragging) return;
            EndPresetHeaderDrag();
            e.Handled = true;
        }

        private void EndPresetHeaderDrag()
        {
            presetHeaderDragging = false;
            try { if (PresetHeader != null) PresetHeader.ReleaseMouseCapture(); } catch { }
        }

        private void OnPresetCloseClick(object sender, RoutedEventArgs e)
        {
            EndPresetHeaderDrag();
            ResetPresetDrag();
            if (PresetPopup != null) PresetPopup.IsOpen = false;
            StopPresetPreview();
            e.Handled = true;
        }

        private void OnEditorPreviewKeyDown(object sender, KeyEventArgs e)
        {
            if (e.Key == Key.Escape && PresetPopup != null && PresetPopup.IsOpen)
            {
                if (sequence != null)
                {
                    OnRhythmBack(null, null);
                    e.Handled = true;
                    return;
                }
                if (PresetForm.IsVisible)
                {
                    OnCancelPreset(null, null);
                    e.Handled = true;
                    return;
                }
                EndPresetHeaderDrag();
                ResetPresetDrag();
                PresetPopup.IsOpen = false;
                StopPresetPreview();
                e.Handled = true;
                return;
            }
            if (e.Key != Key.Delete && e.Key != Key.Back) return;
            if (PresetPopup != null && PresetPopup.IsOpen) return;
            if (Keyboard.FocusedElement is TextBox || Keyboard.FocusedElement is PasswordBox) return;
            if (RangePanel.IsKeyboardFocusWithin && activeRange != null)
            {
                OnRangeRemove(null, null);
                e.Handled = true;
                return;
            }
            if (Busy || !EditorEditable || !SupportsVibrationSegments ||
                vibrationSegments.Count == 0) return;
            e.Handled = true;
            RemoveSelectedVibrationSegment();
        }

        private void OnPresetsClick(object sender, RoutedEventArgs e)
        {
            if (Busy || !EditorEditable || !CanUseSnapPresets) return;
            UpdatePresetChipAvailability();
            PresetPopup.IsOpen = !PresetPopup.IsOpen;
            if (PresetPopup.IsOpen) UpdatePresetSliderLabels();
            else
            {
                EndPresetHeaderDrag();
                ResetPresetDrag();
                StopPresetPreview();
            }
        }

        private void OnPresetPopupClosed(object sender, EventArgs e)
        {
            CloseRhythm();
            PresetForm.Visibility = Visibility.Collapsed;
            // Covers every close path (✕, Esc, toggle, implicit popup close):
            // release any popup drag state and always restore the timeline's
            // transparent hit-test surface.
            EndPresetHeaderDrag();
            ResetPresetDrag();
            StopPresetPreview();
        }

        private bool CanAddTriggerPreset
        {
            get
            {
                return EditorEditable && !Busy && !isLoading && HasEditorSelection &&
                       !playbackRunning && CanUseSnapPresets;
            }
        }

        private void OnTriggerTimelineDragOver(object sender, DragEventArgs e)
        {
            var accepted = CanAddTriggerPreset &&
                           e.Data.GetDataPresent(TriggerPresetDataFormat);
            e.Effects = accepted ? DragDropEffects.Copy : DragDropEffects.None;
            e.Handled = true;
        }

        private void OnTriggerTimelineDrop(object sender, DragEventArgs e)
        {
            if (!CanAddTriggerPreset || !e.Data.GetDataPresent(TriggerPresetDataFormat)) return;
            var id = e.Data.GetData(TriggerPresetDataFormat) as string;
            if (string.IsNullOrEmpty(id)) return;
            var position = e.GetPosition(TriggerBarCanvas);
            var trackWidth = Math.Max(20.0, TriggerBarCanvas.ActualWidth - 10.0);
            var percent = Clamp((int)Math.Round(position.X / trackWidth * 100.0), 1, 100);
            AddTriggerPreset(id, percent);
            e.Handled = true;
        }

        private void AddTriggerPreset(string id, int? dropPercent)
        {
            if (!CanAddTriggerPreset) return;
            var preset = TriggerEditorPresets.Find(id);
            if (preset == null) return;
            var strength = PresetStrengthPercentValue();
            int added;
            if (preset.IsWeapon)
            {
                var period = PresetHasFrequencyControl(preset)
                    ? PresetFrequencyPeriodPercent() : 100;
                added = AddWeaponPresetEffect(preset, strength, period,
                    PresetStartRaw(preset), dropPercent);
            }
            else if (preset.Kind == TriggerEditorPresetKind.Snap)
                added = AddSnapPresetClick(preset, strength, dropPercent);
            else added = AddModePreset(preset, strength, dropPercent);
            if (added <= 0) return;
            editorDirty = true;
            UpdateEditorEnabledState();
            UpdateTriggerVisual();
        }

        private int DefaultSnapPosition()
        {
            if (effectItems.Count == 0) return 60; // Controller Test weapon break: zone 6 end = 154/255 = 60.4%
            return Clamp(effectItems.Max(item => item.PositionPercent) + 10, 1, 100);
        }

        // Detailed Controller Test weapon presets: the engine's native
        // makeApex6WeaponPreset table, including machinegun/rifle/smg/lmg
        // trains, multi-segment pistol/shotgun/melee waveforms and the sniper
        // echo tail. Position is stored as raw trigger axis 0..255 so default
        // starts (50, 80, 178) match the test exactly; drop maps x to raw.
        private int AddWeaponPresetEffect(TriggerEditorPreset preset, int strengthPercent,
                                          int periodPercent, int defaultStartRaw,
                                          int? dropPercent)
        {
            if (weaponPresetItems.Count >= 8)
            {
                SetEditorStatus(LocalizationManager.Get("Loc_TriggerStudioEffectLimit"));
                return 0;
            }
            var presetName = preset.Id.StartsWith("weapon:", StringComparison.OrdinalIgnoreCase)
                ? preset.Id.Substring("weapon:".Length)
                : preset.Id;
            var startRaw = dropPercent.HasValue
                ? Clamp((int)Math.Round(dropPercent.Value / 100.0 * 255.0), 0, 255)
                : Clamp(defaultStartRaw, 0, 255);
            var addedWeapon = new TriggerWeaponPresetEffect
            {
                Preset = presetName,
                Level = 4,
                StartRaw = startRaw,
                StrengthPercent = Clamp(strengthPercent, 25, 150),
                PeriodPercent = Clamp(periodPercent, 25, 200)
            };
            weaponPresetItems.Add(addedWeapon);
            weaponPresetItems = weaponPresetItems
                .OrderBy(item => item.StartRaw).ThenBy(item => item.Preset).ToList();
            RebuildRanges(addedWeapon);
            SetEditorStatus(string.Format(LocalizationManager.Get("Loc_TriggerStudioPresetAddedWeapon"),
                LocalizationManager.Get(preset.NameKey),
                (int)Math.Round(startRaw * 100.0 / 255.0), startRaw, strengthPercent));
            return 1;
        }

        // Controller Test weapon / Snap raw effect: 0x25 zones 2 & 6, strength 2/4/6/8.
        // It starts the default Apex6ImpactShape (same as click character "Выстрел",
        // id 1) with burstDriveForForce(level*8): drive 81/104/127/127 -> click
        // strength 64/82/100/100%. This reproduces the test waveform 1:1.
        private int AddSnapPresetClick(TriggerEditorPreset preset, int strengthPercent, int? dropPercent)
        {
            if (effectItems.Count >= 8)
            {
                SetEditorStatus(LocalizationManager.Get("Loc_TriggerStudioEffectLimit"));
                return 0;
            }
            var position = Clamp(dropPercent ?? ModeStart(preset), 1, 100);
            var strength = Clamp(strengthPercent, 25, 150);
            var addedClick = new TriggerEffectItem
            {
                PositionPercent = position,
                Shape = 1, // "Выстрел" = Apex6ImpactShape{}, identical to native Weapon burst
                StrengthPercent = strength
            };
            effectItems.Add(addedClick);
            effectItems = effectItems.OrderBy(item => item.PositionPercent)
                .ThenBy(item => item.Shape).ToList();
            RebuildRanges(addedClick);
            SetEditorStatus(string.Format(LocalizationManager.Get("Loc_TriggerStudioPresetAddedEffect"),
                LocalizationManager.Get(preset.NameKey), position, strength));
            return 1;
        }

        // Keep the entire drive curve on one resizable timeline section.
        private TriggerVibrationSegment MakeModeBand(TriggerEditorPreset preset, int strength, int? dropPercent)
        {
            bool bow = preset.Kind == TriggerEditorPresetKind.Bow;
            bool normalized = preset.Id == selectedPresetCardId && normalizedModePower;
            int start = Clamp(dropPercent ?? ModeStart(preset), 0, 99);
            return new TriggerVibrationSegment
            {
                Curve = preset.Id.Substring("mode:".Length),
                StartPercent = start, EndPercent = bow ? Math.Min(start + 60, 100) : 100,
                MediumPercent = normalized ? strength : preset.LegacyMedium(strength),
                NormalizedPower = normalized,
                Frequency = preset.Id == selectedPresetCardId ? (int)SliderPresetFrequency.Value : preset.DefaultHz
            };
        }

        private int AddModePreset(TriggerEditorPreset preset, int strength, int? dropPercent)
        {
            if (!SupportsVibrationSegments) return 0;
            var added = MakeModeBand(preset, strength, dropPercent);
            if (BandCount >= 16)
            {
                SetEditorStatus(Label("BandLimit"));
                return 0;
            }
            modeBands.Add(added);
            RebuildRanges(added);
            UpdateVibrationSegmentButtons();
            SetEditorStatus(string.Format(LocalizationManager.Get("Loc_TriggerStudioPresetAdded"),
                LocalizationManager.Get(preset.NameKey)));
            return 1;
        }

        private void PopulateEditor(TriggerKickdownProfile profile)
        {
            isLoading = true;
            try
            {
                if (PresetPopup != null) PresetPopup.IsOpen = false;
                StopPresetPreview();
                var weapon = profile.Mode == 0x25;
                editorVibrationMode = profile.Mode;
                BandPanel.Visibility = weapon ? Visibility.Collapsed : Visibility.Visible;
                SliderStart.Value = weapon ? 0 : Clamp(profile.StartPercent, 0, 99);
                SliderEnd.Value = weapon ? 100 : Clamp(profile.ClickPercent, 1, 100);
                if (SliderStart.Value >= SliderEnd.Value)
                    SliderStart.Value = Math.Max(0, SliderEnd.Value - 1);
                legacyBoost = Clamp(profile.VibrationBoostPercent, 100, 1000);
                fixedMedium = profile.MediumPercent;
                fixedNormalized = profile.NormalizedPower;
                SliderMedium.Value = weapon ? 0 : VibrationPower.Display(fixedMedium, fixedNormalized,
                    legacyBoost, profile.Mode, profile.Frequency);
                hadSharedRhythm = profile.Rhythm != null;
                SliderFrequency.Value = weapon ? 85 : Clamp(profile.Frequency, 1, 180);
                InitializeVibrationSegments(profile);
                effectItems = new List<TriggerEffectItem>();
                if (profile.Effects != null)
                {
                    foreach (var item in profile.Effects.OrderBy(item => item.PositionPercent))
                        effectItems.Add(item.Clone());
                }
                weaponPresetItems = new List<TriggerWeaponPresetEffect>();
                if (profile.WeaponPresets != null)
                {
                    foreach (var presetItem in profile.WeaponPresets.OrderBy(item => item.StartRaw))
                        weaponPresetItems.Add(presetItem.Clone());
                }
                RebuildRanges();
            }
            finally
            {
                isLoading = false;
            }
            UpdateValueLabels();
            UpdateVibrationSegmentButtons();
            UpdatePresetChipAvailability();
            UpdateTriggerVisual();
        }

        private static int Clamp(int value, int minimum, int maximum)
        {
            return Math.Max(minimum, Math.Min(maximum, value));
        }

        private void OnEditorValueChanged(object sender, RoutedPropertyChangedEventArgs<double> e)
        {
            if (isLoading || !IsInitialized) return;
            if (sender == SliderMedium)
            {
                // Commit the new unit only for an intentional strength edit.
                int power = (int)Math.Round(SliderMedium.Value);
                if (SupportsVibrationSegments && SelectedBand != null)
                {
                    SelectedBand.MediumPercent = power;
                    SelectedBand.NormalizedPower = true;
                }
                else
                {
                    fixedMedium = power;
                    fixedNormalized = true;
                }
            }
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
            if (SupportsVibrationSegments && HasEditorSelection)
            {
                CaptureSlidersIntoSelectedSegment();
                RefreshSelectedVibrationSegmentText();
            }
            editorDirty = true;
            UpdateValueLabels();
            UpdateTriggerVisual();
        }

        private void OnBandPressOnly(object sender, RoutedEventArgs e)
        {
            if (isLoading || !EditorEditable || Busy) return;
            CaptureSlidersIntoSelectedSegment();
            editorDirty = true;
            RefreshSelectedVibrationSegmentText();
            UpdateTriggerVisual();
        }

        private void OnGlobalChanged(object sender, RoutedEventArgs e)
        {
            if (isLoading || !IsLoaded) return;
            editorDirty = true;
            SetEditorStatus(Label(ChkGlobal.IsChecked == true ? "GlobalHint" : "GlobalOff"));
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
                selectedRecorded.Mask, selectedRecorded.Packed, selectedRecorded.BytesDisplay);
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

        // Older profiles applied this multiplier to clicks and built-in modes
        // too. Keep it intact when editing the selected zone's strength.
        private int legacyBoost = 100;
        private int fixedMedium;
        private bool fixedNormalized;
        private bool hadSharedRhythm;

        private void ApplyBandFields(TriggerKickdownProfile profile)
        {
            profile.Global = ChkGlobal.IsChecked == true;
            profile.Rhythm = null;
            profile.VibrationBoostPercent = legacyBoost;
            profile.NormalizedPower = false;
            profile.VibrationSegmentsSpecified = true;
            profile.WeaponPresets = weaponPresetItems
                .OrderBy(item => item.StartRaw).ThenBy(item => item.Preset)
                .Select(item => item.Clone()).ToList();
            if (profile.Mode == 0x25)
            {
                profile.StartPercent = 0;
                profile.ClickPercent = 100;
                profile.MediumPercent = 0;
                profile.Frequency = 85;
                profile.VibrationSegments = new List<TriggerVibrationSegment>();
                return;
            }
            if (profile.Mode == 0x21 && BandCount > 0)
            {
                CaptureSlidersIntoSelectedSegment();
                profile.VibrationSegments = vibrationSegments.Concat(modeBands)
                    .OrderBy(b => b.StartPercent).ThenBy(b => b.EndPercent)
                    .Select(b => b.Clone()).ToList();
                // Retain the timing of legacy shared rhythms across adjacent zones.
                // New independent sequences restart at each zone boundary.
                if (vibrationSegments.Count == 1 || (hadSharedRhythm && vibrationSegments.Count > 1 &&
                    vibrationSegments.All(b => b.Rhythm != null &&
                        b.Rhythm.Encode() == vibrationSegments[0].Rhythm?.Encode())))
                {
                    profile.Rhythm = vibrationSegments[0].Rhythm?.Clone();
                    foreach (var band in profile.VibrationSegments) band.Rhythm = null;
                }
                var first = profile.VibrationSegments[0];
                profile.StartPercent = Clamp(first.StartPercent, 0, 99);
                profile.ClickPercent = Clamp(first.EndPercent, 1, 100);
                profile.MediumPercent = first.MediumPercent;
                profile.NormalizedPower = first.NormalizedPower;
                profile.Frequency = Clamp(first.Frequency, 1, 180);
                return;
            }
            if (profile.Mode == 0x21)
            {
                // The last vibration section was deleted: save an explicit empty
                // list so the engine plays no band (not the legacy start/medium).
                profile.StartPercent = 0;
                profile.ClickPercent = 1;
                profile.MediumPercent = 0;
                profile.Frequency = 85;
                profile.VibrationSegments = new List<TriggerVibrationSegment>();
                return;
            }
            profile.StartPercent = Clamp((int)Math.Round(SliderStart.Value), 0, 99);
            profile.ClickPercent = Clamp((int)Math.Round(SliderEnd.Value), 1, 100);
            if (profile.StartPercent >= profile.ClickPercent)
                profile.StartPercent = Math.Max(0, profile.ClickPercent - 1);
            profile.MediumPercent = fixedMedium;
            profile.NormalizedPower = fixedNormalized;
            profile.Frequency = Clamp((int)Math.Round(SliderFrequency.Value), 1, 180);
            profile.VibrationSegments = new List<TriggerVibrationSegment>();
        }

        // ---------- Save / delete ----------

        private bool TryUpsertProfile(TriggerStudioProfiles updated, TriggerKickdownProfile profile)
        {
            var conflict = updated.GlobalConflict(profile);
            if (conflict != null)
            {
                SetEditorStatus(Label("GlobalConflict", conflict.Game, conflict.Name));
                return false;
            }
            updated.Upsert(profile);
            return true;
        }

        private void OnSaveClick(object sender, RoutedEventArgs e)
        {
            if (Busy || !EditorEditable) return;
            var profile = ReadEditorProfile();
            if (profile == null) return;
            var updated = profiles.Copy();
            if (!TryUpsertProfile(updated, profile)) return;
            try
            {
                updated.Save(TriggerStudioPaths.ProfilesPath);
                profiles = updated;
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
            var target = ModifiedList.Items.OfType<TriggerKickdownProfile>().FirstOrDefault(item =>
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
                    selectedRecorded.Mode, selectedRecorded.Mask, selectedRecorded.Packed, selectedRecorded.BytesDisplay);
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

        // Preview playback runs after the bridge is stopped, so it cannot rely
        // on the engine's live per-game tuning. Resolve the game behind the
        // recorded process and use its per-game trigger strength; otherwise a
        // disabled global slider (0%) would silently mute every preview even
        // though the game itself has an enabled override.
        private GameTuning ResolvePlaybackGameTuning(string gameProcess, out string resolvedGame)
        {
            resolvedGame = null;
            if (settings == null) return null;
            string process = TriggerGameDetector.NormalizeProcessName(gameProcess);
            string stem = string.IsNullOrWhiteSpace(process)
                ? string.Empty
                : System.IO.Path.GetFileNameWithoutExtension(process);
            lock (settings)
            {
                if (!string.IsNullOrWhiteSpace(process))
                {
                    var learned = monitorService?.FindLearnedTriggerGame(process);
                    if (learned != null)
                    {
                        resolvedGame = learned.GameTitle;
                        return settings.GetGameTuning(learned.GameNormalized) ??
                               settings.GetGameTuning(learned.GameTitle);
                    }
                    var direct = settings.GetGameTuning(process);
                    if (direct == null && !string.IsNullOrWhiteSpace(stem))
                        direct = settings.GetGameTuning(stem);
                    // An unrelated running game must not affect a selected profile.
                    resolvedGame = process;
                    return direct;
                }
                if (monitorService != null)
                {
                    try
                    {
                        IntPtr handle;
                        string running;
                        if (monitorService.TryGetRunningGameWindow(out handle, out running) &&
                            !string.IsNullOrWhiteSpace(running))
                        {
                            var runningTuning = settings.GetGameTuning(running.Trim());
                            if (runningTuning != null)
                            {
                                resolvedGame = running.Trim();
                                return runningTuning;
                            }
                        }
                    }
                    catch { }
                }
            }
            return null;
        }

        private int ResolvePlaybackTriggerStrength(string gameProcess, out string resolvedGame)
        {
            var tuning = ResolvePlaybackGameTuning(gameProcess, out resolvedGame);
            return tuning != null ? tuning.TriggerStrengthPercent :
                settings?.GetControllerCalibration("apex6").TriggerStrengthPercent ?? 100;
        }

        private async void OnPlayClick(object sender, RoutedEventArgs e)
        {
            if (Busy || !EditorEditable) return;
            StopPresetPreview();
            var profile = ReadEditorProfile();
            if (profile == null) return;
            settings.TriggerStudioGameProcess = TriggerGameDetector.NormalizeProcessName(profile.Game);
            settings.Save();
            var useNativeRecorded = !editingModified && selectedRecorded != null &&
                                    !editorDirty &&
                                    !timelineDrafts.ContainsKey(DraftKey(selectedRecorded)) &&
                                    profiles.FindMatch(selectedRecorded.GameProcess, selectedRecorded.Side,
                                        selectedRecorded.Mode, selectedRecorded.Mask,
                                        selectedRecorded.Packed, selectedRecorded.BytesDisplay) == null;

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

            string playbackGame = !string.IsNullOrWhiteSpace(profile.Game) ? profile.Game : SelectedGame;
            string resolvedTuningGame;
            var strength = ResolvePlaybackTriggerStrength(playbackGame, out resolvedTuningGame);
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
            try
            {
                AppLog.WriteLine("tray_detection.log",
                    "[TriggerStudio] Playback started: gameProcess='" + (playbackGame ?? string.Empty) +
                    "' tuningGame='" + (resolvedTuningGame ?? string.Empty) +
                    "' strength=" + strength + " side=" + playbackSide +
                    " native=" + useNativeRecorded + " stoppedBridge=" + hadBridge);
            }
            catch { }
            SetEditorStatus(LocalizationManager.Get(useNativeRecorded
                ? "Loc_TriggerStudioSimulatingNative"
                : "Loc_TriggerStudioSimulating"));
            UpdateTriggerVisual();
        }

        private async void OnStopPlaybackClick(object sender, RoutedEventArgs e)
        {
            if (!playbackRunning && presetPreviewRunning)
            {
                StopPresetPreview();
                SetEditorStatus(LocalizationManager.Get("Loc_TriggerStudioPlaybackStopped"));
                return;
            }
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
            if (presetPreviewRunning && !testService.IsCustomPlaybackRunning)
            {
                // The audition process exited on its own (device lost/error):
                // just restore the buttons; the Popup stays open for another try.
                presetPreviewRunning = false;
                UpdateEditorEnabledState();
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
            if (string.Equals(previousForced, "standard", StringComparison.OrdinalIgnoreCase))
            {
                // A manual bridge stops with a deferred physical reconnect.
                // Wait for the immediate playback reconnect (see App's
                // SessionStopped handler) so the preview CLI sees the pad.
                for (var attempt = 0; attempt < 60; ++attempt)
                {
                    if (ControllerDetectionService.ReadConnectedControllerCount() > 0) break;
                    await Task.Delay(250);
                }
                await Task.Delay(500);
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
                    selectedRecorded.Mode, selectedRecorded.Mask, selectedRecorded.Packed, selectedRecorded.BytesDisplay);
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
            // The Canvas must keep a non-null (transparent) Background: all of
            // its children are IsHitTestVisible=false, so a null background
            // would make the whole timeline ignore mouse clicks/drags.
            if (canvas.Background == null) canvas.Background = Brushes.Transparent;
            var width = canvas.ActualWidth;
            if (width < 40) return;
            canvas.Children.Clear();
            var trackWidth = Math.Max(20.0, width - 10.0);
            const double trackY = TimelineTrackY;
            const double trackHeight = TimelineTrackHeight;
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
                    // Named modes have their own lanes and independent drag handles.
                    var bands = SupportsVibrationSegments ? vibrationSegments :
                        profile.VibrationSegments != null &&
                        (profile.VibrationSegments.Count > 0 || profile.VibrationSegmentsSpecified)
                        ? profile.VibrationSegments
                        : new List<TriggerVibrationSegment>
                        {
                            new TriggerVibrationSegment
                            {
                                StartPercent = profile.StartPercent,
                                EndPercent = profile.ClickPercent,
                                MediumPercent = profile.MediumPercent,
                                Frequency = profile.Frequency
                            }
                        };
                    for (var bandIndex = 0; bandIndex < bands.Count; ++bandIndex)
                    {
                        var bandLeft = trackWidth * Clamp(bands[bandIndex].StartPercent, 0, 100) / 100.0;
                        var bandRight = trackWidth * Clamp(bands[bandIndex].EndPercent, 0, 100) / 100.0;
                        var bandWidth = Math.Max(2.0, bandRight - bandLeft);
                        var band = new Rectangle
                        {
                            Width = bandWidth,
                            Height = trackHeight,
                            RadiusX = 8, RadiusY = 8,
                            Fill = VibrationSegmentBrush(bandIndex)
                        };
                        if (!weaponMode)
                        {
                            Canvas.SetLeft(band, bandLeft);
                            Canvas.SetTop(band, trackY);
                            canvas.Children.Add(band);
                            if (bandWidth >= 18.0)
                            {
                                var numberLabel = MakeText(
                                    (bandIndex + 1).ToString(CultureInfo.InvariantCulture),
                                    11.5, VibrationNumberBrush, FontWeights.Bold);
                                numberLabel.Measure(new Size(double.PositiveInfinity, double.PositiveInfinity));
                                Canvas.SetLeft(numberLabel, bandLeft +
                                    (bandWidth - numberLabel.DesiredSize.Width) / 2.0);
                                Canvas.SetTop(numberLabel, trackY +
                                    (trackHeight - numberLabel.DesiredSize.Height) / 2.0);
                                canvas.Children.Add(numberLabel);
                            }
                        }
                    }

                    if (!weaponMode && SupportsVibrationSegments &&
                        selectedVibrationSegmentIndex >= 0 &&
                        selectedVibrationSegmentIndex < bands.Count)
                    {
                        var selectedBand = bands[selectedVibrationSegmentIndex];
                        var selectedLeft = trackWidth *
                            Clamp(selectedBand.StartPercent, 0, 100) / 100.0;
                        var selectedRight = trackWidth *
                            Clamp(selectedBand.EndPercent, 0, 100) / 100.0;
                        var selectionOutline = new Rectangle
                        {
                            Width = Math.Max(2.0, selectedRight - selectedLeft),
                            Height = trackHeight, RadiusX = 8, RadiusY = 8,
                            Fill = Brushes.Transparent,
                            Stroke = TextBrush, StrokeThickness = 1.5
                        };
                        Canvas.SetLeft(selectionOutline, selectedLeft);
                        Canvas.SetTop(selectionOutline, trackY);
                        canvas.Children.Add(selectionOutline);
                        foreach (var handleX in new[] { selectedLeft, selectedRight })
                        {
                            var grip = new Rectangle
                            {
                                Width = 5, Height = trackHeight + 8,
                                RadiusX = 2.5, RadiusY = 2.5,
                                Fill = TextBrush,
                                Stroke = VibrationNumberBrush, StrokeThickness = 1
                            };
                            Canvas.SetLeft(grip, handleX - 2.5);
                            Canvas.SetTop(grip, trackY - 4);
                            canvas.Children.Add(grip);
                        }
                    }

                    if (!weaponMode)
                    {
                        for (var bandIndex = 0; bandIndex < bands.Count; ++bandIndex)
                        {
                            var band = bands[bandIndex];
                            string bandTextValue;
                            if (bands.Count == 1)
                            {
                                bandTextValue =
                                    LocalizationManager.Get("Loc_TriggerStudioLegendVibration") + " " +
                                    band.StartPercent.ToString(CultureInfo.InvariantCulture) + "–" +
                                    band.EndPercent.ToString(CultureInfo.InvariantCulture) + "%";
                            }
                            else if (bands.Count > 4)
                            {
                                var labelWidth = trackWidth *
                                    (Clamp(band.EndPercent, 0, 100) -
                                     Clamp(band.StartPercent, 0, 100)) / 100.0;
                                if (labelWidth < 34.0) continue;
                                bandTextValue = band.StartPercent.ToString(CultureInfo.InvariantCulture) +
                                    "–" + band.EndPercent.ToString(CultureInfo.InvariantCulture) + "%";
                            }
                            else
                            {
                                bandTextValue = string.Format(CultureInfo.InvariantCulture,
                                    LocalizationManager.Get("Loc_TriggerStudioVibrationSegmentTimelineFormat"),
                                    band.StartPercent, band.EndPercent,
                                    BandPower(band), DisplayFrequency(band));
                            }
                            if (!string.IsNullOrEmpty(band.Curve))
                                bandTextValue = CurveTitle(band) + band.StartPercent + "–" + band.EndPercent + "%";
                            var bandText = MakeText(bandTextValue, bands.Count > 4 ? 10.5 : 11.5,
                                VibrationSegmentBrush(bandIndex));
                            bandText.Measure(new Size(double.PositiveInfinity, double.PositiveInfinity));
                            var bandLeft = trackWidth * Clamp(band.StartPercent, 0, 100) / 100.0;
                            if (bands.Count > 1)
                            {
                                bandText.TextTrimming = TextTrimming.CharacterEllipsis;
                                bandText.TextWrapping = TextWrapping.NoWrap;
                                bandText.MaxWidth = Math.Max(1, trackWidth * (band.EndPercent - band.StartPercent) / 100.0 - 4);
                                bandText.Measure(new Size(bandText.MaxWidth, double.PositiveInfinity));
                            }
                            var bandX = Math.Min(Math.Max(2.0, bandLeft),
                                width - bandText.DesiredSize.Width - 2.0);
                            Canvas.SetLeft(bandText, bandX);
                            Canvas.SetTop(bandText, trackY + trackHeight + 10);
                            canvas.Children.Add(bandText);
                        }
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
            // Keep the timeline itself as the single mouse target so section
            // click/drag and cursor updates work anywhere over the track.
            foreach (UIElement child in canvas.Children) child.IsHitTestVisible = false;
            DrawRanges();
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
