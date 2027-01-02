using ApexSenseBridgeTray.Common;
using ApexSenseBridgeTray.Models;
using ApexSenseBridgeTray.Services;
using ApexSenseBridge.Common;
using Microsoft.Win32;
using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.ComponentModel;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Effects;
using System.Windows.Media.Imaging;
using System.Windows.Shapes;

namespace ApexSenseBridgeTray
{
    public partial class GameListWindow : Window
    {
        private readonly CloudGameListService gameListService;
        private readonly TraySettings settings;
        private readonly ExecutableLearningService learningService;
        private readonly EngineSessionManager sessionManager;
        private readonly ProcessMonitorService monitorService;
        private readonly UpdateCheckerService updateChecker;
        private readonly ControllerDetectionService controllerDetection;
        private readonly List<AudioDeviceEntry> audioPlaybackDevices = new List<AudioDeviceEntry>();
        private readonly List<AudioDeviceEntry> audioRecordingDevices = new List<AudioDeviceEntry>();
        private bool updatingAudioSettings;
        private bool audioDevicesLoading;
        private string audioDevicesError;

        private readonly List<GameItemViewModel> allGameViewModels = new List<GameItemViewModel>();
        private readonly ObservableCollection<GameItemViewModel> filteredGames = new ObservableCollection<GameItemViewModel>();
        private readonly List<LearnedItemViewModel> allLearnedViewModels = new List<LearnedItemViewModel>();
        private readonly ObservableCollection<LearnedItemViewModel> filteredLearned = new ObservableCollection<LearnedItemViewModel>();
        private readonly ObservableCollection<GameItemViewModel> dashboardFeaturedGames = new ObservableCollection<GameItemViewModel>();

        private readonly GamepadNavigationService gamepadNav;
        private int currentTabIndex = 0;
        private int selectedGameIndex = -1;
        private bool addGameFocused;
        private GameItemViewModel detailCoverViewModel;
        private bool coverRefreshPending;
        private bool initialControllerStatus = true;
        private bool windowClosed;
        private const int CoverPrefetchRows = 2;
        private bool updatingEffectSettings;
        private bool preparedLaunchPending;
        private bool viewInitialized;
        private Brush hintErrorBrush;
        private readonly System.Windows.Threading.DispatcherTimer statusTimer = new System.Windows.Threading.DispatcherTimer { Interval = TimeSpan.FromSeconds(1) };

        public GameListWindow(
            CloudGameListService gameListService,
            TraySettings settings,
            ExecutableLearningService learningService = null,
            EngineSessionManager sessionManager = null,
            ProcessMonitorService monitorService = null,
            UpdateCheckerService updateChecker = null,
            string initialTab = "dashboard")
        {
            this.gameListService = gameListService;
            this.settings = settings;
            this.learningService = learningService;
            this.sessionManager = sessionManager;
            this.monitorService = monitorService;
            this.updateChecker = updateChecker;

            InitializeComponent();
            WindowCorners.ApplyRounded(this);
            viewInitialized = true;

            LstGames.ItemsSource = filteredGames;
            LstLearned.ItemsSource = filteredLearned;
            if (LstDashboardFeatured != null) LstDashboardFeatured.ItemsSource = dashboardFeaturedGames;
            if (ScrollCertified != null) ScrollCertified.ScrollChanged += OnCertifiedScrollChanged;

            gamepadNav = new GamepadNavigationService(this);
            gamepadNav.TabCycleRequested += OnGamepadTabCycle;
            gamepadNav.UpPressed += OnGamepadUp;
            gamepadNav.DownPressed += OnGamepadDown;
            gamepadNav.LeftPressed += OnGamepadLeft;
            gamepadNav.RightPressed += OnGamepadRight;
            gamepadNav.ActionPressed += OnGamepadAction;
            gamepadNav.ScrollRequested += OnGamepadScroll;
            gamepadNav.InputModeChanged += OnGamepadModeChanged;
            gamepadNav.ConnectionChanged += OnGamepadConnectionChanged;
            gamepadNav.DirectionNavigated += dir => { };
            PreviewKeyDown += OnWindowPreviewKeyDown;
            PreviewMouseDown += (sender, args) => StopChoosingKeys();
            Deactivated += (sender, args) => StopChoosingKeys();
            Loaded += (sender, args) => ScheduleSupportHint();
            Loaded += async (sender, args) => await RefreshAudioDevicesAsync();
            Loaded += (sender, args) => RefreshInstalledGames();
            Activated += (sender, args) => { if (IsLoaded) RefreshInstalledGames(); };

            UpdateGamepadHudVisibility(gamepadNav.IsGamepadActive);
            UpdateGamepadConnectionVisibility(gamepadNav.IsControllerConnected);
            Loaded += (sender, args) => UpdateGamepadConnectionVisibility(gamepadNav.IsControllerConnected);

            if (learningService != null)
            {
                learningService.StateChanged += OnLearningStateChanged;
            }

            if (sessionManager != null)
            {
                sessionManager.SessionStarted += OnSessionStarted;
                sessionManager.SessionStopped += OnSessionStopped;
                sessionManager.SessionError += OnSessionError;
            }

            if (gameListService != null)
            {
                gameListService.GamesUpdated += OnGamesUpdated;
            }

            LoadGames();
            LoadLearnedItems();
            UpdateDashboardStatus();
            PopulateAudioDeviceCombos();
            UpdateSettingsView();

            controllerDetection = new ControllerDetectionService
            {
                Paused = () => sessionManager != null && sessionManager.FirmwareUpdateRunning
            };
            controllerDetection.Select(settings != null ? settings.SelectedControllerKey : null);
            controllerDetection.ControllersChanged += OnDetectionControllersChanged;
            controllerDetection.StatusChanged += OnDetectionStatusChanged;
            controllerDetection.BatteryChanged += OnDetectionBatteryChanged;
            UpdateControllerStatus("disconnected");
            statusTimer.Tick += (s, e) => { UpdateDashboardStatus(); UpdateAudioHapticsStatus(); };
            IsVisibleChanged += (s, e) => UpdateStatusTimer();
            StateChanged += (s, e) => UpdateStatusTimer();
            UpdateStatusTimer();

            if (string.Equals(initialTab, "games", StringComparison.OrdinalIgnoreCase) ||
                string.Equals(initialTab, "certified", StringComparison.OrdinalIgnoreCase))
            {
                SetCurrentTab(1);
            }
            else if (string.Equals(initialTab, "learned", StringComparison.OrdinalIgnoreCase))
            {
                SetCurrentTab(2);
            }
            else if (string.Equals(initialTab, "settings", StringComparison.OrdinalIgnoreCase))
            {
                SetCurrentTab(3);
            }
            else
            {
                SetCurrentTab(0);
            }

            LocalizationManager.LanguageChanged += OnLanguageChanged;
        }

        private void PostToUi(Action action)
        {
            Dispatcher.BeginInvoke(new Action(() =>
            {
                if (!windowClosed) action();
            }));
        }

        private void OnLearningStateChanged()
        {
            PostToUi(() =>
            {
                LoadLearnedItems();
                UpdateExecutableChoices();
            });
        }

        private void OnSessionStarted(string game, string profile) => PostToUi(UpdateDashboardStatus);

        private void OnSessionStopped(string reason) => PostToUi(UpdateDashboardStatus);

        private void OnSessionError(string error) => PostToUi(UpdateDashboardStatus);

        private void OnGamesUpdated() => PostToUi(LoadGames);

        private void OnDetectionControllersChanged() => PostToUi(OnControllersChanged);

        private void OnDetectionBatteryChanged() => PostToUi(UpdateHeaderBattery);

        private void OnDetectionStatusChanged(string status)
        {
            if (!initialControllerStatus) monitorService?.ReportControllerStatus(status);
            initialControllerStatus = false;
            PostToUi(() => UpdateControllerStatus(status));
        }

        private void OnLanguageChanged()
        {
            PostToUi(() =>
            {
                try
                {
                    ApplyFilter();
                    ApplyLearnedFilter();
                    foreach (var item in allGameViewModels)
                    {
                        item.RefreshLocalization();
                    }
                    UpdateTabTitles();
                    UpdateDashboardStatus();
                    PopulateAudioDeviceCombos();
                    UpdateSettingsView();
                    UpdateDetailPane();
                    UpdateControllerStatus(lastControllerStatus);
                    UpdateContextualGamepadHints();
                }
                catch { }
            });
        }

        #region Gamepad Handling

        private bool isGamepadMode;

        // Dashboard navigation: row 0 = action tiles (or recovery buttons), row 1 = game shelf (col 0..N)
        private int dashboardNavRow = 0;
        private int dashboardJumpCol = 0;
        private int dashboardShelfIndex = 0;

        // Settings navigation: 2 columns
        private int settingsCol = 0;
        private int settingsRow0 = 0;
        private int settingsRow1 = 0;

        // Learned navigation
        // section 0 = Toolbar (col 0: SelectAll, col 1: Export, col 2: Delete)
        // section 1 = Cards list (index 0..N)
        private int learnedSection = 1;
        private int learnedToolbarIndex = 0;
        private int learnedNavIndex = -1;

        private void OnGamepadModeChanged(bool isGamepad)
        {
            isGamepadMode = isGamepad;
            Resources["FocusRingOpacity"] = isGamepad ? 1.0 : 0.0;
            UpdateGamepadHudVisibility(isGamepad);
            if (isGamepad) InitTabNavigation();
            else ClearAllNavHighlights();
        }

        private void UpdateGamepadHudVisibility(bool isGamepad)
        {
            if (PnlGamepadHud != null) PnlGamepadHud.Opacity = isGamepad ? 1.0 : 0.6;
        }

        private void OnGamepadConnectionChanged(bool isConnected)
        {
            if (Dispatcher.CheckAccess()) UpdateGamepadConnectionVisibility(isConnected);
            else Dispatcher.BeginInvoke(new Action(() => UpdateGamepadConnectionVisibility(isConnected)));
        }

        private void UpdateGamepadConnectionVisibility(bool isConnected)
        {
            Visibility visibility = isConnected ? Visibility.Visible : Visibility.Collapsed;
            if (HintBumperLeft != null) HintBumperLeft.Visibility = visibility;
            if (HintBumperRight != null) HintBumperRight.Visibility = visibility;
            if (HintSupportMenu != null) HintSupportMenu.Visibility = visibility;
            if (PnlGamepadHud != null) PnlGamepadHud.Visibility = visibility;
            SetXboxGlyphVisibility(this, visibility);
            UpdateContextualGamepadHints();
        }

        private void UpdateContextualGamepadHints()
        {
            bool connected = gamepadNav != null && gamepadNav.IsControllerConnected;
            Visibility common = connected ? Visibility.Visible : Visibility.Collapsed;
            Visibility listOnly = connected && (currentTabIndex == 1 || currentTabIndex == 2)
                ? Visibility.Visible : Visibility.Collapsed;
            Visibility scrollable = connected ? Visibility.Visible : Visibility.Collapsed;

            if (HudTabs != null) HudTabs.Visibility = common;
            if (HudSelect != null) HudSelect.Visibility = common;
            if (HudBack != null) HudBack.Visibility = common;
            if (HudActionX != null) HudActionX.Visibility = listOnly;
            if (HudActionY != null) HudActionY.Visibility = listOnly;
            if (HudScroll != null) HudScroll.Visibility = scrollable;
            if (HudSupport != null) HudSupport.Visibility = common;
            if (HudFilter != null) HudFilter.Visibility = connected && currentTabIndex == 1 ? Visibility.Visible : Visibility.Collapsed;
            if (HudController != null)
            {
                HudController.Visibility = connected && currentTabIndex != 1 && controllerDetection != null && controllerDetection.CandidateCount > 1
                    ? Visibility.Visible : Visibility.Collapsed;
            }
            if (HudAdjust != null)
            {
                HudAdjust.Visibility = connected && currentTabIndex == 3 && GetFocusedSettingsSlider() != null
                    ? Visibility.Visible : Visibility.Collapsed;
            }
            if (TxtHudActionX != null)
            {
                TxtHudActionX.Text = LocalizationManager.Get(
                    currentTabIndex == 2 ? "Loc_BtnDeleteLearned" : "Loc_Gamepad_ToggleExclude");
            }
        }

        private void SetXboxGlyphVisibility(DependencyObject parent, Visibility visibility)
        {
            if (parent == null) return;
            Style styleA = TryFindResource("XboxBtnA") as Style;
            Style styleB = TryFindResource("XboxBtnB") as Style;
            Style styleX = TryFindResource("XboxBtnX") as Style;
            Style styleY = TryFindResource("XboxBtnY") as Style;

            int count = VisualTreeHelper.GetChildrenCount(parent);
            for (int i = 0; i < count; i++)
            {
                DependencyObject child = VisualTreeHelper.GetChild(parent, i);
                Border border = child as Border;
                if (border != null &&
                    (ReferenceEquals(border.Style, styleA) || ReferenceEquals(border.Style, styleB) ||
                     ReferenceEquals(border.Style, styleX) || ReferenceEquals(border.Style, styleY)))
                {
                    border.Visibility = visibility;
                }
                SetXboxGlyphVisibility(child, visibility);
            }
        }

        private void InitTabNavigation()
        {
            if (currentTabIndex == 0) SetDashboardNav(dashboardNavRow, dashboardNavRow == 0 ? dashboardJumpCol : dashboardShelfIndex);
            else if (currentTabIndex == 1)
            {
                if (filteredGames.Count == 0) SetAddGameFocus(true);
                else if (selectedGameIndex < 0) SelectGame(0);
            }
            else if (currentTabIndex == 2)
            {
                if (filteredLearned.Count > 0) SetLearnedNav(learnedNavIndex >= 0 ? learnedNavIndex : 0);
                else SetLearnedToolbarNav(0);
            }
            else if (currentTabIndex == 3) SetSettingsNav(settingsCol, settingsCol == 0 ? settingsRow0 : settingsRow1);
        }

        private void OnGamepadTabCycle(int delta)
        {
            if (NavigateOpenStickTouchpadCombo(0)) return;
            ClearAllNavHighlights();
            int next = currentTabIndex + delta;
            if (next < 0) next = 3;
            else if (next > 3) next = 0;
            SetCurrentTab(next);
            if (isGamepadMode) InitTabNavigation();
        }

        // --- Dashboard Navigation ---
        private void SetDashboardNav(int row, int col = -1)
        {
            ClearDashboardNavHighlights();
            dashboardNavRow = Math.Max(0, Math.Min(1, row));

            if (dashboardNavRow == 0)
            {
                var items = GetDashboardActionItems();
                if (items.Length == 0) return;
                if (col >= 0) dashboardJumpCol = col;
                dashboardJumpCol = Math.Max(0, Math.Min(items.Length - 1, dashboardJumpCol));
                ApplyHighlight(items[dashboardJumpCol]);
            }
            else
            {
                if (dashboardFeaturedGames.Count == 0)
                {
                    SetDashboardNav(0, dashboardJumpCol);
                    return;
                }
                if (col >= 0) dashboardShelfIndex = Math.Max(0, Math.Min(dashboardFeaturedGames.Count - 1, col));
                HighlightShelfItem(dashboardShelfIndex);
            }
        }

        // Row 0 of the home screen: the quick-action tiles, replaced by the
        // recovery buttons while an interrupted session awaits a decision.
        private FrameworkElement[] GetDashboardActionItems(bool navigableOnly = true)
        {
            var items = new List<FrameworkElement>();
            if (!navigableOnly || (PnlSessionRecovery != null && PnlSessionRecovery.Visibility == Visibility.Visible))
            {
                if (BtnResumeSession != null) items.Add(BtnResumeSession);
                if (BtnDismissRecovery != null) items.Add(BtnDismissRecovery);
            }
            if (!navigableOnly || PnlSessionRecovery == null || PnlSessionRecovery.Visibility != Visibility.Visible)
            {
                if (TileManualBridge != null) items.Add(TileManualBridge);
            }
            return navigableOnly ? items.Where(IsNavigable).ToArray() : items.ToArray();
        }

        private static bool IsNavigable(FrameworkElement element)
        {
            // Walk the logical parents so hidden sections are skipped even before layout runs.
            for (FrameworkElement current = element; current != null && !(current is Window); current = current.Parent as FrameworkElement)
            {
                if (current.Visibility != Visibility.Visible || !current.IsEnabled) return false;
                if (current is ScrollViewer) break;
            }
            return true;
        }

        private void HighlightShelfItem(int index)
        {
            if (index < 0 || index >= dashboardFeaturedGames.Count) return;
            for (int i = 0; i < dashboardFeaturedGames.Count; i++)
            {
                dashboardFeaturedGames[i].IsSelected = (i == index);
            }

            if (ScrollDashboardShelf != null && LstDashboardFeatured != null)
            {
                double cardWidth = 148.0; // 132 + 16 margin
                double targetOffset = index * cardWidth;
                double viewWidth = ScrollDashboardShelf.ViewportWidth > 0 ? ScrollDashboardShelf.ViewportWidth : ScrollDashboardShelf.ActualWidth;
                if (viewWidth <= 0) viewWidth = 800.0;
                double currentOffset = shelfScrollTarget ?? ScrollDashboardShelf.HorizontalOffset;

                if (targetOffset < currentOffset)
                    SmoothScrollShelfTo(Math.Max(0, targetOffset - 16));
                else if (targetOffset + cardWidth > currentOffset + viewWidth)
                    SmoothScrollShelfTo(targetOffset + cardWidth - viewWidth + 24);
            }
        }

        // --- Shelf scrolling (mouse wheel, arrows, focus) with a short ease-out ---
        private double? shelfScrollTarget;
        private double shelfScrollFrom;
        private DateTime shelfScrollStart;
        private const double ShelfScrollDurationMs = 220.0;

        private void SmoothScrollShelfTo(double offset)
        {
            if (ScrollDashboardShelf == null) return;
            double max = Math.Max(0, ScrollDashboardShelf.ExtentWidth - ScrollDashboardShelf.ViewportWidth);
            offset = Math.Max(0, Math.Min(max > 0 ? max : offset, offset));
            if (!IsLoaded)
            {
                ScrollDashboardShelf.ScrollToHorizontalOffset(offset);
                return;
            }
            shelfScrollFrom = ScrollDashboardShelf.HorizontalOffset;
            shelfScrollStart = DateTime.UtcNow;
            bool running = shelfScrollTarget.HasValue;
            shelfScrollTarget = offset;
            if (!running) CompositionTarget.Rendering += OnShelfScrollFrame;
        }

        private void OnShelfScrollFrame(object sender, EventArgs e)
        {
            if (!shelfScrollTarget.HasValue || ScrollDashboardShelf == null)
            {
                CompositionTarget.Rendering -= OnShelfScrollFrame;
                shelfScrollTarget = null;
                return;
            }
            double t = Math.Min(1.0, (DateTime.UtcNow - shelfScrollStart).TotalMilliseconds / ShelfScrollDurationMs);
            double eased = 1 - Math.Pow(1 - t, 3);
            ScrollDashboardShelf.ScrollToHorizontalOffset(shelfScrollFrom + (shelfScrollTarget.Value - shelfScrollFrom) * eased);
            if (t >= 1.0)
            {
                CompositionTarget.Rendering -= OnShelfScrollFrame;
                shelfScrollTarget = null;
            }
        }

        // The shelf only scrolls horizontally: map the vertical wheel (and tilt wheels) to it.
        private void OnShelfMouseWheel(object sender, MouseWheelEventArgs e)
        {
            double current = shelfScrollTarget ?? ScrollDashboardShelf.HorizontalOffset;
            SmoothScrollShelfTo(current - e.Delta * 1.4);
            e.Handled = true;
        }

        private void OnShelfHoverChanged(object sender, MouseEventArgs e) => UpdateShelfArrows();
        private void OnShelfScrollChanged(object sender, ScrollChangedEventArgs e) => UpdateShelfArrows();

        private void UpdateShelfArrows()
        {
            if (ScrollDashboardShelf == null || BtnShelfLeft == null || BtnShelfRight == null) return;
            bool hover = ShelfHost != null && ShelfHost.IsMouseOver;
            double max = ScrollDashboardShelf.ExtentWidth - ScrollDashboardShelf.ViewportWidth;
            BtnShelfLeft.Visibility = hover && ScrollDashboardShelf.HorizontalOffset > 1 ? Visibility.Visible : Visibility.Collapsed;
            BtnShelfRight.Visibility = hover && ScrollDashboardShelf.HorizontalOffset < max - 1 ? Visibility.Visible : Visibility.Collapsed;
        }

        private void OnShelfLeftClick(object sender, RoutedEventArgs e) => PageShelf(-1);
        private void OnShelfRightClick(object sender, RoutedEventArgs e) => PageShelf(1);

        private void PageShelf(int direction)
        {
            if (ScrollDashboardShelf == null) return;
            double page = Math.Max(148.0, Math.Floor(ScrollDashboardShelf.ViewportWidth * 0.8 / 148.0) * 148.0);
            double current = shelfScrollTarget ?? ScrollDashboardShelf.HorizontalOffset;
            SmoothScrollShelfTo(current + direction * page);
        }

        private void ClearDashboardNavHighlights()
        {
            foreach (var item in GetDashboardActionItems(false)) ClearElementHighlight(item);
            for (int i = 0; i < dashboardFeaturedGames.Count; i++)
            {
                dashboardFeaturedGames[i].IsSelected = false;
            }
        }

        // --- Settings Navigation (2 Columns) ---
        private FrameworkElement[] GetSettingsCol0Items(bool navigableOnly = true)
        {
            var items = new FrameworkElement[]
            {
                NavSettingsGeneral, NavSettingsController, NavSettingsSound, NavSettingsAudio, NavSettingsHelp
            }.Where(item => item != null);
            return (navigableOnly ? items.Where(IsNavigable) : items).ToArray();
        }

        private FrameworkElement[] GetSettingsCol1Items(bool navigableOnly = true)
        {
            // Only the capabilities of the identified controller are shown (and therefore navigable).
            var items = new FrameworkElement[]
            {
                TileSettingAutoDetect, TileSettingAdaptive, TileSettingHaptic,
                TileSettingNotifications, TileSettingRecentGames, TileSettingAutostart, TileSettingStartBridge,
                TileSettingWaitController, TileSettingPreReleases, TileSettingVersionStats, TileSettingLanguage,
                TileSettingXboxIcons, TileXboxIconsSearchKeys, TileXboxIconsOriginalKeys,
                RowGripVibrations, RowTriggerStrength, RowVibrationStrength, RowVibrationThreshold,
                TileSettingZoneEmulation, TileSettingApex6Rate2kHz,
                TileSettingSyncLightbar, TileSettingLightbarColor, RowLightbarBrightness,
                RowGyroStrength, RowGyroYawStrength, TileStickTouchpadMode, TileStickTouchpadButton,
                TileSettingDualBridge, TileSettingDualRumbleMirror,
                TileAudioHaptics, RowAudioHapticsStrength, RowAudioHapticsDelay, TileAudioHapticsKeepVibration,
                TileSpeakerAudioRouting, RowAudioGain, TileMicrophoneAudioRouting,
                BtnOpenControllerTest, BtnPreparedLaunch, BtnReportBug, BtnCheckUpdates
            }.Where(item => item != null);
            return (navigableOnly ? items.Where(IsNavigable) : items).ToArray();
        }

        private void OnSettingsPageChanged(object sender, RoutedEventArgs e)
        {
            if (!viewInitialized) return;
            UpdateSettingsPage();
            int row = Array.IndexOf(GetSettingsCol0Items(), sender as FrameworkElement);
            settingsRow1 = 0;
            if (row < 0) return;
            settingsRow0 = row;
            if (isGamepadMode && currentTabIndex == 3) SetSettingsNav(0, row);
        }

        private void UpdateSettingsPage()
        {
            if (NavSettingsSound.IsChecked == true && NavSettingsSound.Visibility != Visibility.Visible)
            {
                NavSettingsController.IsChecked = true;
                return;
            }
            Action<StackPanel, RadioButton> show = (page, nav) =>
                page.Visibility = nav.IsChecked == true ? Visibility.Visible : Visibility.Collapsed;
            show(PageSettingsGeneral, NavSettingsGeneral);
            show(PageSettingsController, NavSettingsController);
            show(PageSettingsSound, NavSettingsSound);
            show(PageSettingsAudio, NavSettingsAudio);
            show(PageSettingsHelp, NavSettingsHelp);
            ScrollSettings.ScrollToTop();
            if (NavSettingsSound.IsChecked != true) StopAudioHapticsTest();
            UpdateAudioHapticsStatus();
        }

        private FrameworkElement GetFocusedSettingsItem()
        {
            var items = settingsCol == 0 ? GetSettingsCol0Items() : GetSettingsCol1Items();
            int row = settingsCol == 0 ? settingsRow0 : settingsRow1;
            return row >= 0 && row < items.Length ? items[row] : null;
        }

        private Slider GetFocusedSettingsSlider()
        {
            var row = GetFocusedSettingsItem();
            if (row == null) return null;
            if (row == RowLightbarBrightness) return SliderLightbarBrightness;
            if (row == RowTriggerStrength) return SliderTriggerStrength;
            if (row == RowVibrationStrength) return SliderVibrationStrength;
            if (row == RowGyroStrength) return SliderApex4GyroStrength;
            if (row == RowGyroYawStrength) return SliderApex4GyroYawStrength;
            if (row == RowVibrationThreshold) return SliderVibrationThreshold;
            if (row == RowAudioGain) return SliderAudioGain;
            if (row == RowAudioHapticsStrength) return SliderAudioHapticsStrength;
            if (row == RowAudioHapticsDelay) return SliderAudioHapticsDelay;

            return null;
        }

        // D-pad left/right on a slider row changes the value by one tick (auto-repeat while held).
        private bool TryAdjustFocusedSlider(int direction)
        {
            var slider = GetFocusedSettingsSlider();
            if (slider == null) return false;
            if (!slider.IsEnabled) return true;
            double step = slider.TickFrequency > 0 ? slider.TickFrequency : 1;
            slider.Value = Math.Max(slider.Minimum, Math.Min(slider.Maximum, slider.Value + direction * step));
            return true;
        }

        private void SetSettingsNav(int col, int row)
        {
            ClearSettingsNavHighlights();
            settingsCol = Math.Max(0, Math.Min(1, col));
            var items = settingsCol == 0 ? GetSettingsCol0Items() : GetSettingsCol1Items();
            if (items.Length == 0 && settingsCol == 1)
            {
                settingsCol = 0;
                items = GetSettingsCol0Items();
                row = settingsRow0;
            }
            if (items.Length == 0) return;

            int clampedRow = Math.Max(0, Math.Min(items.Length - 1, row));
            if (settingsCol == 0)
            {
                settingsRow0 = clampedRow;
                var nav = items[clampedRow] as RadioButton;
                if (nav.IsChecked != true) nav.IsChecked = true;
                ClearSettingsNavHighlights();
            }
            else settingsRow1 = clampedRow;

            ApplyHighlight(items[clampedRow]);
            if (settingsCol == 1) ScrollElementIntoView(ScrollSettings, items[clampedRow]);
            UpdateContextualGamepadHints();
        }

        private void ClearSettingsNavHighlights()
        {
            foreach (var item in GetSettingsCol0Items(false)) ClearElementHighlight(item);
            foreach (var item in GetSettingsCol1Items(false)) ClearElementHighlight(item);
        }

        // --- Learned Navigation ---
        private void SetLearnedNav(int index)
        {
            ClearLearnedToolbarHighlights();
            if (filteredLearned.Count == 0)
            {
                learnedNavIndex = -1;
                learnedSection = 0;
                SetLearnedToolbarNav(0);
                return;
            }
            learnedSection = 1;
            int clamped = Math.Max(0, Math.Min(filteredLearned.Count - 1, index));
            learnedNavIndex = clamped;
            for (int i = 0; i < filteredLearned.Count; i++)
                filteredLearned[i].IsGamepadFocused = (i == learnedNavIndex);

            if (ScrollLearned != null)
            {
                double itemHeight = 90.0;
                double targetOffset = learnedNavIndex * itemHeight;
                double viewHeight = ScrollLearned.ViewportHeight > 0 ? ScrollLearned.ViewportHeight : ScrollLearned.ActualHeight;
                if (viewHeight <= 0) viewHeight = 400.0;
                double currentOffset = ScrollLearned.VerticalOffset;

                if (targetOffset < currentOffset)
                    ScrollLearned.ScrollToVerticalOffset(Math.Max(0, targetOffset - 8));
                else if (targetOffset + itemHeight > currentOffset + viewHeight)
                    ScrollLearned.ScrollToVerticalOffset(targetOffset - viewHeight + itemHeight + 16);
            }
        }

        private void SetLearnedToolbarNav(int index)
        {
            ClearLearnedCardHighlights();
            ClearLearnedToolbarHighlights();
            learnedSection = 0;
            learnedToolbarIndex = Math.Max(0, Math.Min(2, index));
            Button[] btns = new Button[] { BtnSelectAllLearned, BtnExportLearned, BtnDeleteLearned };
            if (learnedToolbarIndex < btns.Length && btns[learnedToolbarIndex] != null)
            {
                ApplyHighlight(btns[learnedToolbarIndex]);
            }
            if (ScrollLearned != null)
            {
                ScrollLearned.ScrollToVerticalOffset(0);
            }
        }

        private void ClearLearnedToolbarHighlights()
        {
            Button[] btns = new Button[] { BtnSelectAllLearned, BtnExportLearned, BtnDeleteLearned };
            foreach (var b in btns)
            {
                if (b != null) ClearElementHighlight(b);
            }
        }

        private void ClearLearnedCardHighlights()
        {
            learnedNavIndex = -1;
            foreach (var item in filteredLearned)
            {
                item.IsGamepadFocused = false;
            }
        }

        // --- Highlight Helpers ---
        // Local Background values replaced while a tile is focused, restored exactly afterwards.
        private readonly Dictionary<Border, object> focusedBackgrounds = new Dictionary<Border, object>();

        private void ApplyHighlight(FrameworkElement element)
        {
            // Console focus: lifted fill plus a crisp white ring drawn just outside the element
            // (no blurred glow: it smeared and was clipped by scroll viewers).
            if (element is Border border)
            {
                if (!focusedBackgrounds.ContainsKey(border))
                    focusedBackgrounds[border] = border.ReadLocalValue(Border.BackgroundProperty);
                border.Background = (Brush)FindResource("GamepadFocusFill");
                border.BorderBrush = Brushes.Transparent;
                border.BorderThickness = new Thickness(2);
                border.Effect = null;
            }
            else if (element is Button btn)
            {
                btn.BorderBrush = Brushes.Transparent;
                btn.BorderThickness = new Thickness(2);
                btn.Effect = null;
            }
            FocusRingAdorner.Show(element);
        }

        private void ClearElementHighlight(FrameworkElement element)
        {
            FocusRingAdorner.Hide(element);
            if (element is Border border)
            {
                object original;
                if (focusedBackgrounds.TryGetValue(border, out original))
                {
                    if (original == DependencyProperty.UnsetValue) border.ClearValue(Border.BackgroundProperty);
                    else border.SetValue(Border.BackgroundProperty, original); // also restores resource references
                    focusedBackgrounds.Remove(border);
                }
                border.BorderBrush = Brushes.Transparent;
                border.BorderThickness = new Thickness(2);
                border.Effect = null;
            }
            else if (element is Button btn)
            {
                btn.BorderBrush = Brushes.Transparent;
                btn.BorderThickness = new Thickness(2);
                btn.Effect = null;
            }
        }

        private void SetAddGameFocus(bool focused)
        {
            if (addGameFocused == focused) return;
            addGameFocused = focused;
            if (focused) ApplyHighlight(BtnAddCustomGame);
            else ClearElementHighlight(BtnAddCustomGame);
            var game = SelectedGame;
            if (game != null) game.IsSelected = !focused;
        }

        private void ClearAllNavHighlights()
        {
            SetAddGameFocus(false);
            ClearDashboardNavHighlights();
            ClearSettingsNavHighlights();
            ClearLearnedToolbarHighlights();
            ClearLearnedCardHighlights();
        }

        private void ScrollElementIntoView(ScrollViewer scroll, FrameworkElement element)
        {
            if (scroll == null || element == null) return;
            try
            {
                var transform = element.TransformToAncestor(scroll);
                var position = transform.Transform(new Point(0, 0));
                double itemTop = position.Y + scroll.VerticalOffset;
                double itemBottom = itemTop + element.ActualHeight;
                double viewTop = scroll.VerticalOffset;
                double viewBottom = viewTop + scroll.ActualHeight;

                if (itemTop < viewTop)
                    scroll.ScrollToVerticalOffset(itemTop - 8);
                else if (itemBottom > viewBottom)
                    scroll.ScrollToVerticalOffset(itemBottom - scroll.ActualHeight + 8);
            }
            catch { }
        }

        // --- Directional Input ---
        private void OnGamepadUp()
        {
            if (NavigateOpenStickTouchpadCombo(-1)) return;
                if (currentTabIndex == 0)
                {
                    if (dashboardNavRow == 1) SetDashboardNav(0, dashboardJumpCol);
                }
                else if (currentTabIndex == 1)
                {
                    if (selectedGameIndex <= 0) SetAddGameFocus(true);
                    else SelectGame(selectedGameIndex - 1);
                }
                else if (currentTabIndex == 2)
                {
                    if (learnedSection == 1)
                    {
                        if (learnedNavIndex > 0)
                        {
                            SetLearnedNav(learnedNavIndex - 1);
                        }
                        else
                        {
                            SetLearnedToolbarNav(learnedToolbarIndex);
                        }
                    }
                }
                else if (currentTabIndex == 3)
                {
                    int currentRow = settingsCol == 0 ? settingsRow0 : settingsRow1;
                    if (currentRow > 0) SetSettingsNav(settingsCol, currentRow - 1);
                }
        }

        private void OnGamepadDown()
        {
            if (NavigateOpenStickTouchpadCombo(1)) return;
                if (currentTabIndex == 0)
                {
                    if (dashboardNavRow == 0) SetDashboardNav(1, dashboardShelfIndex);
                }
                else if (currentTabIndex == 1)
                {
                    SelectGame(addGameFocused ? selectedGameIndex : selectedGameIndex + 1);
                }
                else if (currentTabIndex == 2)
                {
                    if (learnedSection == 0)
                    {
                        if (filteredLearned.Count > 0)
                        {
                            SetLearnedNav(0);
                        }
                    }
                    else if (learnedSection == 1)
                    {
                        if (learnedNavIndex < filteredLearned.Count - 1)
                        {
                            SetLearnedNav(learnedNavIndex + 1);
                        }
                    }
                }
                else if (currentTabIndex == 3)
                {
                    var items = settingsCol == 0 ? GetSettingsCol0Items() : GetSettingsCol1Items();
                    int currentRow = settingsCol == 0 ? settingsRow0 : settingsRow1;
                    if (currentRow < items.Length - 1) SetSettingsNav(settingsCol, currentRow + 1);
                }
        }

        private void OnGamepadLeft()
        {
            if (NavigateOpenStickTouchpadCombo(0)) return;
                if (currentTabIndex == 0)
                {
                    if (dashboardNavRow == 0)
                    {
                        if (dashboardJumpCol > 0) SetDashboardNav(0, dashboardJumpCol - 1);
                    }
                    else if (dashboardShelfIndex > 0)
                    {
                        SetDashboardNav(1, dashboardShelfIndex - 1);
                    }
                }
                else if (currentTabIndex == 1)
                {
                    if (!addGameFocused) CycleSelectedApexProfile(-1);
                }
                else if (currentTabIndex == 2)
                {
                    if (learnedSection == 0)
                    {
                        if (learnedToolbarIndex > 0)
                        {
                            SetLearnedToolbarNav(learnedToolbarIndex - 1);
                        }
                    }
                    else if (learnedSection == 1)
                    {
                        if (learnedNavIndex > 4) SetLearnedNav(learnedNavIndex - 5);
                        else SetLearnedNav(0);
                    }
                }
                else if (currentTabIndex == 3)
                {
                    if (TryAdjustFocusedSlider(-1)) return;
                    if (settingsCol == 1) SetSettingsNav(0, settingsRow0);
                }
        }

        private void OnGamepadRight()
        {
            if (NavigateOpenStickTouchpadCombo(0)) return;
                if (currentTabIndex == 0)
                {
                    if (dashboardNavRow == 0)
                    {
                        SetDashboardNav(0, dashboardJumpCol + 1);
                    }
                    else if (dashboardShelfIndex < dashboardFeaturedGames.Count - 1)
                    {
                        SetDashboardNav(1, dashboardShelfIndex + 1);
                    }
                }
                else if (currentTabIndex == 1)
                {
                    if (!addGameFocused) CycleSelectedApexProfile(1);
                }
                else if (currentTabIndex == 2)
                {
                    if (learnedSection == 0)
                    {
                        if (learnedToolbarIndex < 2)
                        {
                            SetLearnedToolbarNav(learnedToolbarIndex + 1);
                        }
                    }
                    else if (learnedSection == 1)
                    {
                        if (learnedNavIndex + 5 < filteredLearned.Count) SetLearnedNav(learnedNavIndex + 5);
                        else SetLearnedNav(filteredLearned.Count - 1);
                    }
                }
                else if (currentTabIndex == 3)
                {
                    if (TryAdjustFocusedSlider(1)) return;
                    if (settingsCol == 0) SetSettingsNav(1, settingsRow1);
                }
        }

        private void OnGamepadAction(GamepadButtonAction action)
        {
                if (StopChoosingKeys()) return;
                var openCombo = OpenStickTouchpadCombo();
                if (openCombo != null)
                {
                    if (action == GamepadButtonAction.Select) CloseStickTouchpadCombo(openCombo, false);
                    else if (action == GamepadButtonAction.Back) CloseStickTouchpadCombo(openCombo, true);
                    return;
                }
                switch (action)
                {
                    case GamepadButtonAction.Back:
                        if (HideSupportHint()) break;
                        if (TxtSearch != null && (TxtSearch.IsFocused || !string.IsNullOrEmpty(TxtSearch.Text)))
                        {
                            TxtSearch.Text = string.Empty;
                            Keyboard.ClearFocus();
                        }
                        else if (TxtSearchLearned != null && (TxtSearchLearned.IsFocused || !string.IsNullOrEmpty(TxtSearchLearned.Text)))
                        {
                            TxtSearchLearned.Text = string.Empty;
                            Keyboard.ClearFocus();
                        }
                        else if (currentTabIndex == 3 && settingsCol == 1)
                        {
                            SetSettingsNav(0, settingsRow0);
                        }
                        else
                        {
                            Close();
                        }
                        break;

                    case GamepadButtonAction.ActionY:
                        if (currentTabIndex == 1 && TxtSearch != null)
                        {
                            TxtSearch.Focus();
                            TxtSearch.SelectAll();
                            VirtualKeyboardService.Show();
                        }
                        else if (currentTabIndex == 2 && TxtSearchLearned != null)
                        {
                            TxtSearchLearned.Focus();
                            TxtSearchLearned.SelectAll();
                            VirtualKeyboardService.Show();
                        }
                        break;

                    case GamepadButtonAction.ActionX:
                        if (currentTabIndex == 1)
                        {
                            if (!addGameFocused) ToggleCurrentGameExclusion();
                        }
                        else if (currentTabIndex == 2)
                        {
                            if (learnedSection == 1 && learnedNavIndex >= 0 && learnedNavIndex < filteredLearned.Count)
                            {
                                var item = filteredLearned[learnedNavIndex];
                                DeleteLearnedItemPrompt(item);
                            }
                            else if (learnedSection == 0 && learnedToolbarIndex == 2)
                            {
                                OnDeleteLearnedClick(null, null);
                            }
                        }
                        break;

                    case GamepadButtonAction.Select:
                        ActivateCurrentItem();
                        break;

                    case GamepadButtonAction.Menu:
                        // Options/Menu opens the support page from any tab.
                        OnSupportKofiClick(null, null);
                        break;

                    case GamepadButtonAction.View:
                        if (currentTabIndex == 1) CycleGameFilter();
                        else OpenControllerPicker();
                        break;
                }
        }

        // Keyboard mirrors the gamepad: arrows move the focus ring, Enter/Space validate,
        // Escape goes back, Ctrl+Tab switches tabs, Ctrl+F searches. The first arrow press
        // only reveals the focus ring so the user sees where they are before anything moves.
        private void OnWindowPreviewKeyDown(object sender, KeyEventArgs e)
        {
            Key key = e.Key == Key.System ? e.SystemKey : e.Key;
            bool ctrl = (Keyboard.Modifiers & ModifierKeys.Control) != 0;
            bool shift = (Keyboard.Modifiers & ModifierKeys.Shift) != 0;
            bool inTextBox = Keyboard.FocusedElement is TextBox;

            if (choosingKeysFor != null)
            {
                if (!e.IsRepeat) ChooseKeys(key);
                e.Handled = true;
                return;
            }
            if (OpenStickTouchpadCombo() != null)
            {
                if (key == Key.Up) OnGamepadUp();
                else if (key == Key.Down) OnGamepadDown();
                else if (key == Key.Enter || key == Key.Space) OnGamepadAction(GamepadButtonAction.Select);
                else if (key == Key.Escape) OnGamepadAction(GamepadButtonAction.Back);
                else if (key != Key.Tab && key != Key.Left && key != Key.Right) return;
                e.Handled = true;
                return;
            }
            if (key == Key.Tab && ctrl)
            {
                RevealKeyboardFocus();
                OnGamepadTabCycle(shift ? -1 : 1);
                e.Handled = true;
                return;
            }
            if (key == Key.F && ctrl)
            {
                RevealKeyboardFocus();
                OnGamepadAction(GamepadButtonAction.ActionY);
                e.Handled = true;
                return;
            }
            if (key == Key.Escape)
            {
                OnGamepadAction(GamepadButtonAction.Back);
                e.Handled = true;
                return;
            }
            if (inTextBox)
            {
                // Typing stays in the search box; Down or Enter hand control back to the list.
                if (key != Key.Down && key != Key.Enter) return;
                Focus();
                bool revealed = RevealKeyboardFocus();
                if (!revealed && key == Key.Down) OnGamepadDown();
                e.Handled = true;
                return;
            }

            switch (key)
            {
                case Key.Left:
                case Key.Right:
                case Key.Up:
                case Key.Down:
                    if (!RevealKeyboardFocus())
                    {
                        if (key == Key.Left) OnGamepadLeft();
                        else if (key == Key.Right) OnGamepadRight();
                        else if (key == Key.Up) OnGamepadUp();
                        else OnGamepadDown();
                    }
                    e.Handled = true;
                    break;
                case Key.Enter:
                case Key.Space:
                    if (!RevealKeyboardFocus()) ActivateCurrentItem();
                    e.Handled = true;
                    break;
            }
        }

        /// <summary>Switches to focus-ring mode. Returns true when the ring was just revealed.</summary>
        private bool RevealKeyboardFocus()
        {
            bool wasHidden = !isGamepadMode;
            if (gamepadNav != null) gamepadNav.NotifyKeyboardNavigation();
            if (!isGamepadMode) OnGamepadModeChanged(true);
            return wasHidden;
        }

        private void CycleGameFilter()
        {
            var filters = new[] { RadAll, RadInstalled, RadCustom, RadAdaptive, RadHaptic, RadExcluded }
                .Where(f => f != null && f.Visibility == Visibility.Visible).ToArray();
            int current = Array.FindIndex(filters, f => f.IsChecked == true);
            var next = filters[(current + 1) % filters.Length];
            next.IsChecked = true;
        }

        private void ActivateCurrentItem()
        {
            if (currentTabIndex == 0)
            {
                if (dashboardNavRow == 0)
                {
                    var items = GetDashboardActionItems();
                    var item = dashboardJumpCol >= 0 && dashboardJumpCol < items.Length ? items[dashboardJumpCol] : null;
                    if (item == TileManualBridge) OnToggleManualBridgeClick(null, null);
                    else if (item is Button button) button.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                }
                else
                {
                    if (dashboardShelfIndex >= 0 && dashboardShelfIndex < dashboardFeaturedGames.Count)
                    {
                        var featured = dashboardFeaturedGames[dashboardShelfIndex];
                        OpenGameInCertifiedList(featured);
                    }
                }
            }
            else if (currentTabIndex == 1)
            {
                var game = SelectedGame;
                if (!addGameFocused && SelectPlaysGame(game))
                {
                    PlaySelectedGame();
                }
                else if (addGameFocused || (game != null && game.IsCustom))
                {
                    OpenCustomGameDialog(addGameFocused ? null : game);
                }
                else if (game != null && GameActivationPolicy.CanToggleManualFix(game.Game, game.IsExcluded))
                {
                    ToggleSelectedManualFix();
                }
                else
                {
                    CycleSelectedApexProfile(1);
                }
            }
            else if (currentTabIndex == 2)
            {
                if (learnedSection == 0)
                {
                    if (learnedToolbarIndex == 0) OnSelectAllLearnedClick(null, null);
                    else if (learnedToolbarIndex == 1) OnExportLearnedClick(null, null);
                    else if (learnedToolbarIndex == 2) OnDeleteLearnedClick(null, null);
                }
                else if (learnedSection == 1)
                {
                    if (learnedNavIndex >= 0 && learnedNavIndex < filteredLearned.Count)
                    {
                        var item = filteredLearned[learnedNavIndex];
                        item.IsSelected = !item.IsSelected;
                        UpdateLearnedButtons();
                    }
                }
            }
            else if (currentTabIndex == 3)
            {
                // Dispatch on the focused element, not on its index: rows appear and
                // disappear with the detected controller and the detection toggle.
                var item = GetFocusedSettingsItem();
                if (settingsCol == 0)
                {
                    SetSettingsNav(1, 0);
                    return;
                }
                if (item == TileSettingAutoDetect) OnSettingAutoDetectToggled(null, null);
                else if (item == TileSettingAdaptive) OnSettingAdaptiveToggled(null, null);
                else if (item == TileSettingHaptic) OnSettingHapticToggled(null, null);
                else if (item == TileSettingNotifications) OnSettingNotificationsToggled(null, null);
                else if (item == TileSettingRecentGames) OnSettingRecentGamesToggled(null, null);
                else if (item == TileSettingAutostart) OnSettingAutostartToggled(null, null);
                else if (item == TileSettingStartBridge) OnSettingStartBridgeToggled(null, null);
                else if (item == TileSettingWaitController) OnSettingWaitControllerToggled(null, null);
                else if (item == TileSettingPreReleases) OnSettingPreReleasesToggled(null, null);
                else if (item == TileSettingVersionStats) OnSettingVersionStatsToggled(null, null);
                else if (item == TileSettingSyncLightbar) OnSettingSyncLightbarToggled(null, null);
                else if (item == TileSettingLightbarColor) OnSettingLightbarColorClick(null, null);
                else if (item == TileSettingZoneEmulation) OnSettingZoneEmulationToggled(null, null);
                else if (item == TileSettingApex6Rate2kHz) OnSettingApex6Rate2kHzToggled(null, null);
                else if (item == TileSettingDualBridge) OnSettingDualBridgeToggled(null, null);
                else if (item == TileSettingDualRumbleMirror) OnSettingDualRumbleMirrorToggled(null, null);
                else if (item == TileSettingLanguage) OpenLanguagePicker();
                else if (item == TileSettingXboxIcons) OnSettingXboxIconsToggled(null, null);
                else if (item == TileXboxIconsSearchKeys || item == TileXboxIconsOriginalKeys) OnXboxIconsKeysClick(item, null);
                else if (item == RowGripVibrations) ToggleGripVibrations();
                else if (item == TileStickTouchpadMode) CmbStickTouchpadMode.IsDropDownOpen = true;
                else if (item == TileStickTouchpadButton) CmbStickTouchpadButton.IsDropDownOpen = true;
                else if (item == TileAudioHaptics) OnAudioHapticsRowClick(null, null);
                else if (item == RowAudioHapticsDelay) ToggleAudioHapticsTest();
                else if (item == TileAudioHapticsKeepVibration) OnAudioHapticsKeepVibrationRowClick(null, null);
                else if (item == TileSpeakerAudioRouting) ToggleSpeakerAudioRouting();
                else if (item == TileMicrophoneAudioRouting) ToggleMicrophoneAudioRouting();
                else if (item is Button button) button.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                // Keep the focus ring on the same element after a toggle changed which rows are visible.
                if (item != null)
                {
                    var items = settingsCol == 0 ? GetSettingsCol0Items() : GetSettingsCol1Items();
                    int index = Array.IndexOf(items, item);
                    SetSettingsNav(settingsCol, index >= 0 ? index : (settingsCol == 0 ? settingsRow0 : settingsRow1));
                }
            }
        }

        private void DeleteLearnedItemPrompt(LearnedItemViewModel item)
        {
            if (item == null || learningService == null) return;
            var result = MessageBox.Show(
                this,
                LocalizationManager.Format("Loc_LearnedDeleteConfirm", 1),
                LocalizationManager.Get("Loc_LearnedWindowTitle"),
                MessageBoxButton.YesNo,
                MessageBoxImage.Warning);
            if (result != MessageBoxResult.Yes) return;
            learningService.DeleteBindings(new[] { item.Path });
            LoadLearnedItems();
            if (filteredLearned.Count > 0)
            {
                SetLearnedNav(Math.Min(learnedNavIndex, filteredLearned.Count - 1));
            }
            else
            {
                SetLearnedToolbarNav(0);
            }
        }

        private void OnGamepadScroll(double deltaY)
        {
            if (currentTabIndex == 0)
            {
                if (dashboardFeaturedGames.Count > 0 && ScrollDashboardShelf != null)
                {
                    ScrollDashboardShelf.ScrollToHorizontalOffset(
                        Math.Max(0, ScrollDashboardShelf.HorizontalOffset + deltaY));
                }
            }
            else
            {
                ScrollViewer targetScroll = null;
                if (currentTabIndex == 1) targetScroll = ScrollCertified;
                else if (currentTabIndex == 2) targetScroll = ScrollLearned;
                else if (currentTabIndex == 3) targetScroll = ScrollSettings;

                if (targetScroll != null)
                {
                    targetScroll.ScrollToVerticalOffset(targetScroll.VerticalOffset + deltaY);
                }
            }
        }

        #endregion

        #region Navigation Tabs

        private void SetCurrentTab(int index)
        {
            // XAML raises Checked while named controls are still being created.
            // The constructor selects the initial tab once the whole view exists.
            if (!viewInitialized) return;
            bool changed = currentTabIndex != index;
            currentTabIndex = index;
            if (NavTabDashboard != null) NavTabDashboard.IsChecked = (index == 0);
            if (NavTabCertified != null) NavTabCertified.IsChecked = (index == 1);
            if (NavTabLearned != null) NavTabLearned.IsChecked = (index == 2);
            if (NavTabSettings != null) NavTabSettings.IsChecked = (index == 3);

            if (PanelDashboard != null) PanelDashboard.Visibility = (index == 0) ? Visibility.Visible : Visibility.Collapsed;
            if (PanelCertifiedGames != null) PanelCertifiedGames.Visibility = (index == 1) ? Visibility.Visible : Visibility.Collapsed;
            if (PanelLearnedExecutables != null) PanelLearnedExecutables.Visibility = (index == 2) ? Visibility.Visible : Visibility.Collapsed;
            if (PanelSettings != null) PanelSettings.Visibility = (index == 3) ? Visibility.Visible : Visibility.Collapsed;
            if (index != 3) StopAudioHapticsTest();
            UpdateContextualGamepadHints();
            if (changed)
            {
                FrameworkElement[] panels = { PanelDashboard, PanelCertifiedGames, PanelLearnedExecutables, PanelSettings };
                AnimatePanelIn(panels[index]);
            }

            if (index == 0)
            {
                UpdateDashboardStatus();
            }
            else if (index == 1)
            {
                if (selectedGameIndex < 0 && filteredGames.Count > 0)
                {
                    SelectGame(0);
                }
                else
                {
                    EnsureSelectedGameVisible();
                }
            }
            ScheduleCoverRefresh();
            if (isGamepadMode) InitTabNavigation();
        }

        // Console-style page transition: short fade with a slight upward slide.
        private static void AnimatePanelIn(FrameworkElement panel)
        {
            if (panel == null) return;
            var ease = new System.Windows.Media.Animation.CubicEase { EasingMode = System.Windows.Media.Animation.EasingMode.EaseOut };
            var duration = TimeSpan.FromMilliseconds(220);
            var slide = new TranslateTransform(0, 14);
            panel.RenderTransform = slide;
            panel.BeginAnimation(OpacityProperty, new System.Windows.Media.Animation.DoubleAnimation(0, 1, duration) { EasingFunction = ease });
            var slideIn = new System.Windows.Media.Animation.DoubleAnimation(14, 0, duration) { EasingFunction = ease };
            EventHandler followSlide = (s, e) => FocusRingAdorner.RefreshAll();
            CompositionTarget.Rendering += followSlide;
            slideIn.Completed += (s, e) =>
            {
                CompositionTarget.Rendering -= followSlide;
                FocusRingAdorner.RefreshAll();
            };
            slide.BeginAnimation(TranslateTransform.YProperty, slideIn);
        }

        private void OnNavTabChanged(object sender, RoutedEventArgs e)
        {
            if (NavTabDashboard != null && NavTabDashboard.IsChecked == true) SetCurrentTab(0);
            else if (NavTabCertified != null && NavTabCertified.IsChecked == true) SetCurrentTab(1);
            else if (NavTabLearned != null && NavTabLearned.IsChecked == true) SetCurrentTab(2);
            else if (NavTabSettings != null && NavTabSettings.IsChecked == true) SetCurrentTab(3);
        }

        #endregion

        #region Dashboard View

        private string lastControllerStatus = "disconnected";
        private bool controllerSwitchPending;

        private void UpdateControllerStatus(string status)
        {
            if (string.IsNullOrWhiteSpace(status)) status = "disconnected";
            lastControllerStatus = status;

            bool isApex4 = string.Equals(status, "apex4", StringComparison.OrdinalIgnoreCase);
            bool isApex5 = string.Equals(status, "apex5", StringComparison.OrdinalIgnoreCase);
            bool isApex6 = string.Equals(status, "apex6", StringComparison.OrdinalIgnoreCase);
            bool isConnected = isApex4 || isApex5 || isApex6;
            sessionManager?.UpdateRecoveryController(isConnected);
            if (isConnected && resonanceController != isApex6)
            {
                resonanceController = isApex6;
                UpdateGameLaunches();
            }
            UpdateSettingsView();
            UpdateApexProfileSelector();

            string shortLabel;

            if (isApex4)
            {
                shortLabel = "Apex 4";
            }
            else if (isApex5)
            {
                shortLabel = "Apex 5";
            }
            else if (isApex6)
            {
                shortLabel = "Apex 6 Pro";
            }
            else if (string.Equals(status, "unsupported", StringComparison.OrdinalIgnoreCase))
            {
                shortLabel = LocalizationManager.Get("Loc_StatusUnknown");
            }
            else if (string.Equals(status, "unavailable", StringComparison.OrdinalIgnoreCase))
            {
                shortLabel = LocalizationManager.Get("Loc_StatusUnavailable");
            }
            else
            {
                shortLabel = "APEX";
            }

            int connectedControllers = controllerDetection != null ? controllerDetection.CandidateCount : 0;
            bool hasChoice = connectedControllers > 1;

            Brush mutedStroke = (Brush)FindResource("TextMuted");
            Brush activeText = (Brush)FindResource("TextPrimary");

            // 1. Hero banner on Dashboard (exact model image; never substitute another model)
            if (ImgDashboardController != null)
            {
                bool hasExactControllerImage = isApex4 || isApex5 || isApex6;
                ImgDashboardController.Visibility = hasExactControllerImage ? Visibility.Visible : Visibility.Collapsed;
                if (hasExactControllerImage)
                {
                    string asset = isApex4
                        ? "Resources/controller-apex4.png"
                        : isApex5
                            ? "Resources/controller-apex5.png"
                            : "Resources/controller-apex6-pro.png";
                    ImgDashboardController.Source = LoadControllerHero(asset);
                }
                else
                {
                    ImgDashboardController.Source = null;
                }
            }

            // 2. Persistent Header Indicator (visible on all tabs, flat with no outline)
            if (TxtHeaderController != null)
            {
                TxtHeaderController.Text = hasChoice ? shortLabel + " + " + (connectedControllers - 1) : shortLabel;
                TxtHeaderController.Foreground = isConnected ? activeText : mutedStroke;
            }
            if (BtnHeaderController != null)
            {
                BtnHeaderController.Visibility = isConnected || hasChoice ? Visibility.Visible : Visibility.Collapsed;
                BtnHeaderController.IsEnabled = hasChoice;
                BtnHeaderController.ToolTip = !hasChoice ? null
                    : BridgedControllerKey() != null
                        ? LocalizationManager.Format("Loc_ControllerBridgedOneOfMany", shortLabel, connectedControllers)
                        : LocalizationManager.Get("Loc_ControllerPickerHint");
            }
            if (IconHeaderChevron != null)
            {
                IconHeaderChevron.Visibility = hasChoice ? Visibility.Visible : Visibility.Collapsed;
            }
            if (BadgeHeaderController != null)
            {
                if (isConnected)
                {
                    BadgeHeaderController.Background = new SolidColorBrush(Color.FromArgb(0x28, 0x00, 0x70, 0xD1));
                }
                else
                {
                    BadgeHeaderController.Background = new SolidColorBrush(Color.FromArgb(0x14, 0xFF, 0xFF, 0xFF));
                }
            }
            UpdateHeaderBattery();
            UpdateContextualGamepadHints();
        }

        private void UpdateHeaderBattery()
        {
            ShowHeaderBattery(controllerDetection != null && ControllerDetectionService.IsApexModel(lastControllerStatus)
                ? controllerDetection.Battery : null);
        }

        private void ShowHeaderBattery(ControllerBattery battery)
        {
            if (BadgeHeaderBattery == null || TxtHeaderBattery == null) return;
            BadgeHeaderBattery.Visibility = battery != null ? Visibility.Visible : Visibility.Collapsed;
            if (battery == null) return;
            TxtHeaderBattery.Text = battery.Percent + " %";
            BarHeaderBattery.Width = Math.Max(2, 23 * battery.Percent / 100.0);
            if (battery.Charging) BarHeaderBattery.SetResourceReference(Shape.FillProperty, "BadgeActiveFg");
            else if (battery.Percent <= 20) BarHeaderBattery.Fill = new SolidColorBrush(Color.FromRgb(0xF8, 0x71, 0x71));
            else BarHeaderBattery.SetResourceReference(Shape.FillProperty, "TextPrimary");
            IconHeaderBatteryCharging.Visibility = battery.Charging ? Visibility.Visible : Visibility.Collapsed;
            var description = LocalizationManager.Format(
                battery.Charging ? "Loc_HeaderBatteryCharging" : "Loc_HeaderBattery", battery.Percent);
            BadgeHeaderBattery.ToolTip = description;
            AutomationProperties.SetName(TxtHeaderBattery, description);
        }

        private static readonly Dictionary<string, ImageSource> controllerHeroCache = new Dictionary<string, ImageSource>();

        internal static ImageSource LoadControllerHero(string asset)
        {
            ImageSource cached;
            if (controllerHeroCache.TryGetValue(asset, out cached)) return cached;
            var image = new BitmapImage(new Uri("pack://application:,,,/" + asset, UriKind.Absolute));
            ImageSource result = image;
            try { result = TrimTransparentMargins(image); }
            catch (Exception ex) { AppLog.WriteLine("tray_crash.log", "[WARN] Controller image trim failed for " + asset + ": " + ex); }
            controllerHeroCache[asset] = result;
            return result;
        }

        private static BitmapSource TrimTransparentMargins(BitmapSource source)
        {
            var converted = new FormatConvertedBitmap(source, PixelFormats.Pbgra32, null, 0);
            int width = converted.PixelWidth, height = converted.PixelHeight, stride = width * 4;
            var data = new byte[stride * height];
            converted.CopyPixels(data, stride, 0);
            int left = width, right = -1, top = height, bottom = -1;
            for (int y = 0; y < height; y++)
            {
                int row = y * stride;
                for (int x = 0; x < width; x++)
                {
                    if (data[row + x * 4 + 3] <= 24) continue;
                    if (x < left) left = x;
                    if (x > right) right = x;
                    if (y < top) top = y;
                    if (y > bottom) bottom = y;
                }
            }
            if (right < left || bottom < top) return source;
            const int margin = 4;
            left = Math.Max(0, left - margin);
            top = Math.Max(0, top - margin);
            right = Math.Min(width - 1, right + margin);
            bottom = Math.Min(height - 1, bottom + margin);
            var cropped = new CroppedBitmap(source, new Int32Rect(left, top, right - left + 1, bottom - top + 1));
            cropped.Freeze();
            return cropped;
        }

        private bool BridgeInUse()
        {
            return sessionManager != null && (sessionManager.IsSessionActive || sessionManager.IsBusy || sessionManager.HasExternalSession) ||
                   BridgeSession.ReadActiveSession() != null;
        }

        private void OnControllersChanged()
        {
            if (controllerDetection == null) return;
            PersistDefaultControllerSelection();
            UpdateControllerStatus(lastControllerStatus);
        }

        private void PersistDefaultControllerSelection()
        {
            if (settings == null) return;
            var list = controllerDetection.Controllers;
            if (list.Count < 2) return;
            string saved = settings.SelectedControllerKey ?? string.Empty;
            foreach (var controller in list)
                if (string.Equals(controller.Key, saved, StringComparison.Ordinal)) return;
            var selected = controllerDetection.SelectedController;
            if (selected == null || !ControllerDetectionService.IsApexModel(selected.Model)) return;
            settings.SelectedControllerKey = selected.Key;
            settings.Save();
        }

        private void OnHeaderControllerClick(object sender, RoutedEventArgs e)
        {
            OpenControllerPicker();
        }

        private bool CanSwitchBridgeController()
        {
            if (controllerSwitchPending) return false;
            if (sessionManager != null && sessionManager.IsSessionActive) return !sessionManager.IsBusy;
            return !BridgeInUse();
        }

        private async void OpenControllerPicker()
        {
            if (controllerDetection == null || settings == null || controllerSwitchPending) return;
            var list = controllerDetection.Controllers;
            if (list.Count < 2) return;
            string bridgedKey = BridgedControllerKey();
            var selected = controllerDetection.SelectedController;
            string currentKey = bridgedKey ?? (selected != null ? selected.Key : null);
            var picker = new ControllerPickerWindow(list, currentKey, CanSwitchBridgeController(), bridgedKey != null) { Owner = this };
            if (picker.ShowDialog() != true || string.IsNullOrEmpty(picker.SelectedKey)) return;
            if (string.Equals(picker.SelectedKey, currentKey, StringComparison.Ordinal) || !CanSwitchBridgeController()) return;

            bool running = sessionManager != null && sessionManager.IsSessionActive;
            settings.SelectedControllerKey = picker.SelectedKey;
            settings.Save();
            controllerDetection.Select(picker.SelectedKey);
            if (running) await SwitchBridgeControllerAsync(picker.SelectedKey);
        }

        private string BridgedControllerKey()
        {
            if (sessionManager != null && sessionManager.IsSessionActive) return sessionManager.ActiveControllerKey;
            var external = BridgeSession.ReadActiveSession();
            return external != null ? external.ControllerKey : null;
        }

        private async Task SwitchBridgeControllerAsync(string key)
        {
            controllerSwitchPending = true;
            string error = null;
            bool switched = false;
            try
            {
                switched = await Task.Run(() => sessionManager.SwitchController(key, settings, out error));
            }
            catch (Exception ex)
            {
                AppLog.WriteLine("tray_crash.log", "[ControllerSwitch] " + ex);
                error = ex.Message;
            }
            finally { controllerSwitchPending = false; }
            if (windowClosed) return;
            if (!switched)
            {
                if (settings.ForcedProfile != "none" && !sessionManager.IsSessionActive)
                {
                    settings.ForcedProfile = "none";
                    settings.Save();
                    monitorService?.ForceCheck();
                }
                if (error != "Loc_ErrStartCancelled")
                    MessageBox.Show(this, SessionErrorMessage.Localize(error) ?? LocalizationManager.Get("Loc_ErrBridgeStartFailed"),
                        "ApexSenseBridge", MessageBoxButton.OK, MessageBoxImage.Warning);
            }
            UpdateControllerStatus(lastControllerStatus);
            UpdateDashboardStatus();
            UpdateSettingsView();
        }

        private void UpdateDashboardStatus()
        {
            if (!viewInitialized) return;
            sessionManager?.UpdateRecoveryController(lastControllerStatus == "apex4" || lastControllerStatus == "apex5" || lastControllerStatus == "apex6");
            var recovery = sessionManager != null ? sessionManager.Recovery : null;
            UpdateRecoveryPanel(recovery);
            bool isActive = sessionManager != null && sessionManager.IsSessionActive;
            var external = !isActive ? BridgeSession.ReadActiveSession() : null;
            string phase = external != null ? external.Phase.ToString() : sessionManager != null ? sessionManager.StateName : "Stopped";
            bool unknownExternal = !isActive && external == null && phase != "Starting" && phase != "Stopping" && sessionManager != null && sessionManager.HasExternalSession;
            if (unknownExternal) phase = "External";
            bool anyActive = isActive || external != null || unknownExternal;
            bool interrupted = recovery != null && recovery.Pending && !recovery.Resuming && external == null;
            bool controllerLost = external != null ? external.ControllerLost : isActive && sessionManager.ControllerLost;
            bool waitingForReturn = !anyActive && !interrupted && phase != "Starting" && IsWaitingForController();
            bool waitingForController = waitingForReturn || (!interrupted && EngineSessionManager.IsWaitingForController(phase, controllerLost));
            bool activeStyle = anyActive && !waitingForController;
            if (BadgeDashboardStatus != null)
            {
                BadgeDashboardStatus.Background = (Brush)FindResource(activeStyle ? "BadgeActiveBg" : "BadgeStandbyBg");
            }
            if (TxtDashboardStatus != null)
            {
                TxtDashboardStatus.Text = LocalizationManager.Get(waitingForReturn ? "Loc_SessionControllerLost" : EngineSessionManager.SessionStatusKey(phase, controllerLost, interrupted));
                TxtDashboardStatus.Foreground = (Brush)FindResource(activeStyle ? "BadgeActiveFg" : "BadgeStandbyFg");
            }

            if (external != null && TxtDashboardGameTitle != null)
                TxtDashboardGameTitle.Text = string.IsNullOrWhiteSpace(external.Game) ? LocalizationManager.Get("Loc_NotificationGame") : external.Game;
            else if (TxtDashboardGameTitle != null && sessionManager != null &&
                (phase == "Starting" || phase == "Failed"))
                TxtDashboardGameTitle.Text = sessionManager.ActiveGameTitle;
            if (TxtDashboardHint != null)
            {
                string profile = external != null ? external.Profile : unknownExternal ? null : sessionManager != null ? sessionManager.ActiveProfile : null;
                string selectedController = external != null ? external.Controller : unknownExternal ? null : sessionManager != null ? sessionManager.ActiveController : null;
                string owner = external != null ? external.Owner : unknownExternal ? LocalizationManager.Get("Loc_ExternalOwner") : recovery != null && recovery.Pending ? recovery.Owner : (isActive || phase == "Starting") ? "Tray" : null;
                string reason = waitingForReturn ? null : external != null ? (external.Phase == SessionPhase.Ready ? null : external.Message) : unknownExternal ? null : sessionManager != null ? sessionManager.LastReason : null;
                string profileText = string.IsNullOrWhiteSpace(profile) || profile == "none" ? null : profile;
                string controllerText = string.IsNullOrWhiteSpace(selectedController) ? null : selectedController;
                string ownerText = string.IsNullOrWhiteSpace(owner) ? null : owner;
                // Full labelled details stay available in the tooltip; the home shows only compact chips.
                string details = LocalizationManager.Format("Loc_SessionDetails", ownerText ?? "·", profileText ?? "·", controllerText ?? "·");
                string readable = null;
                if (!string.IsNullOrWhiteSpace(reason))
                {
                    readable = SessionErrorMessage.Localize(reason);
                    if (readable != reason && !reason.StartsWith("Loc_"))
                        details += "\n" + reason;
                }
                string waitingText = waitingForController && readable == null
                    ? LocalizationManager.Get(waitingForReturn ? "Loc_ManualBridgeWaitingInfo" : "Loc_SessionControllerLostHint") : null;
                string hintText = readable ?? waitingText;
                if (BtnRetryStart != null)
                    BtnRetryStart.Visibility = !isActive && external == null && sessionManager != null &&
                        (sessionManager.CanRetryHidHideBusy || (monitorService != null && monitorService.HasPausedAutomaticStart))
                        ? Visibility.Visible : Visibility.Collapsed;
                // Idle home stays clean; chips appear for a live, starting, failed or interrupted session.
                bool showDetails = anyActive || phase == "Starting" || (phase == "Failed" && !waitingForReturn) || readable != null ||
                    (recovery != null && (recovery.Pending || recovery.Recovered));
                SetSessionChip(ChipSessionOwner, TxtSessionOwner, ownerText);
                SetSessionChip(ChipSessionProfile, TxtSessionProfile, profileText);
                SetSessionChip(ChipSessionController, TxtSessionController, controllerText);
                if (PnlSessionChips != null)
                {
                    PnlSessionChips.Visibility = showDetails && (ownerText != null || profileText != null || controllerText != null)
                        ? Visibility.Visible : Visibility.Collapsed;
                    PnlSessionChips.ToolTip = details;
                }
                if (hintErrorBrush == null) hintErrorBrush = TxtDashboardHint.Foreground;
                TxtDashboardHint.Foreground = waitingText != null || reason == EngineSessionManager.FirmwareUpdateReason ? (Brush)FindResource("TextSecondary") : hintErrorBrush;
                TxtDashboardHint.Text = hintText ?? string.Empty;
                TxtDashboardHint.Visibility = hintText != null ? Visibility.Visible : Visibility.Collapsed;
                TxtDashboardHint.ToolTip = readable != null ? details + "\n" + LocalizationManager.Get("Loc_SessionReason") + " " + readable : waitingText;
            }

            if (isActive && sessionManager != null)
            {
                if (TxtDashboardGameTitle != null) TxtDashboardGameTitle.Text = sessionManager.ActiveGameTitle ?? LocalizationManager.Get("Loc_NotificationGame");

                var activeGame = allGameViewModels.FirstOrDefault(g => string.Equals(g.Title, sessionManager.ActiveGameTitle, StringComparison.OrdinalIgnoreCase));
                if (activeGame != null) activeGame.EnsureCoverLoaded();
                if (activeGame != null && activeGame.HasCoverImage && BrushDashboardActiveCover != null)
                {
                    BrushDashboardActiveCover.ImageSource = activeGame.CoverImage;
                    PnlDashboardActiveCover.Visibility = Visibility.Visible;
                    PnlDashboardStandbyCover.Visibility = Visibility.Collapsed;
                }
                else
                {
                    if (BrushDashboardActiveCover != null) BrushDashboardActiveCover.ImageSource = null;
                    if (PnlDashboardActiveCover != null) PnlDashboardActiveCover.Visibility = Visibility.Collapsed;
                    if (PnlDashboardStandbyCover != null) PnlDashboardStandbyCover.Visibility = Visibility.Visible;
                }

                if (BadgeDashAdaptive != null) BadgeDashAdaptive.Visibility = (activeGame != null && activeGame.AdaptiveTriggers) ? Visibility.Visible : Visibility.Collapsed;
                if (BadgeDashHaptic != null) BadgeDashHaptic.Visibility = (activeGame != null && activeGame.HapticFeedback) ? Visibility.Visible : Visibility.Collapsed;
                if (BadgeDashTouchpad != null) BadgeDashTouchpad.Visibility = (activeGame != null && activeGame.HasCustomRemapping) ? Visibility.Visible : Visibility.Collapsed;
            }
            else
            {
                if (TxtDashboardGameTitle != null && external == null && phase != "Starting" && phase != "Failed") TxtDashboardGameTitle.Text = LocalizationManager.Get("Loc_NoActiveGame");
                if (BrushDashboardActiveCover != null) BrushDashboardActiveCover.ImageSource = null;
                if (PnlDashboardActiveCover != null) PnlDashboardActiveCover.Visibility = Visibility.Collapsed;
                if (PnlDashboardStandbyCover != null) PnlDashboardStandbyCover.Visibility = Visibility.Visible;
                if (BadgeDashAdaptive != null) BadgeDashAdaptive.Visibility = Visibility.Collapsed;
                if (BadgeDashHaptic != null) BadgeDashHaptic.Visibility = Visibility.Collapsed;
                if (BadgeDashTouchpad != null) BadgeDashTouchpad.Visibility = Visibility.Collapsed;
            }

            UpdateManualBridgeTile();
            UpdateTabTitles();
        }

        private static void SetSessionChip(Border chip, TextBlock text, string value)
        {
            if (chip == null || text == null) return;
            text.Text = value ?? string.Empty;
            chip.Visibility = value != null ? Visibility.Visible : Visibility.Collapsed;
        }

        private void UpdateRecoveryPanel(SessionRecoveryState recovery)
        {
            if (PnlSessionRecovery == null || PnlDashboardCounts == null) return;
            bool visible = recovery != null && (recovery.Pending || recovery.Recovered);
            PnlSessionRecovery.Visibility = visible ? Visibility.Visible : Visibility.Collapsed;
            PnlDashboardCounts.Visibility = visible ? Visibility.Collapsed : Visibility.Visible;
            if (!visible) return;
            TxtRecoveryTitle.Text = LocalizationManager.Get(recovery.Recovered ? "Loc_RecoveryReady" : recovery.Resuming ? "Loc_RecoveryStarting" : "Loc_RecoveryInterrupted");
            var steps = new[] { "Loc_RecoveryController", "Loc_RecoveryVirtual", "Loc_RecoveryIsolation", "Loc_RecoveryRuntime" };
            TxtRecoverySteps.Text = string.Join("   ·   ", steps.Select((key, index) =>
                ((recovery.Stages & (1u << index)) != 0 ? "✓ " : "○ ") + LocalizationManager.Get(key)));
            TxtRecoveryHint.Text = LocalizationManager.Get(recovery.Owner != "Tray" ? "Loc_RecoveryPlaynite" : recovery.Recovered ? "Loc_RecoveryGameHint" : recovery.Resuming ? "Loc_RecoveryChecking" :
                recovery.ControllerAvailable ? "Loc_RecoveryControllerFound" : "Loc_RecoveryWaiting");
            BtnResumeSession.Visibility = recovery.Pending && recovery.Owner == "Tray" ? Visibility.Visible : Visibility.Collapsed;
            BtnResumeSession.IsEnabled = !recovery.Resuming;
            BtnDismissRecovery.IsEnabled = !recovery.Resuming;
        }

        private async void OnResumeSessionClick(object sender, RoutedEventArgs e)
        {
            if (sessionManager == null || settings == null) return;
            if (MessageBox.Show(this, LocalizationManager.Get("Loc_RecoveryConfirm"), "ApexSenseBridge",
                MessageBoxButton.YesNo, MessageBoxImage.Warning) != MessageBoxResult.Yes) return;
            string error = null;
            BtnResumeSession.IsEnabled = false;
            bool success = await Task.Run(() => sessionManager.ResumeSession(settings, out error));
            if (!success) MessageBox.Show(this, SessionErrorMessage.Localize(error),
                "ApexSenseBridge", MessageBoxButton.OK, MessageBoxImage.Warning);
            UpdateDashboardStatus();
        }

        private async void OnRetryStartClick(object sender, RoutedEventArgs e)
        {
            if (sessionManager == null || settings == null) return;
            BtnRetryStart.IsEnabled = false;
            try
            {
                if (monitorService != null && monitorService.HasPausedAutomaticStart)
                {
                    monitorService.RetryPausedStarts();
                    return;
                }
                string error = null;
                await Task.Run(() => sessionManager.RetryLastStart(settings, out error));
            }
            finally
            {
                BtnRetryStart.IsEnabled = true;
                UpdateDashboardStatus();
            }
        }

        private void OnDismissRecoveryClick(object sender, RoutedEventArgs e)
        {
            sessionManager?.DismissRecovery();
            UpdateDashboardStatus();
        }

        private void UpdateManualBridgeTile()
        {
            bool isManual = settings != null && settings.ForcedProfile == "standard";
            if (BadgeManualBridgeToggle != null)
            {
                BadgeManualBridgeToggle.Background = isManual ? (Brush)FindResource("PlayStationBlue") : (Brush)FindResource("ControlBackground");
            }
            if (DotManualBridgeToggle != null)
            {
                DotManualBridgeToggle.HorizontalAlignment = isManual ? HorizontalAlignment.Right : HorizontalAlignment.Left;
                DotManualBridgeToggle.Margin = isManual ? new Thickness(0, 0, 4, 0) : new Thickness(4, 0, 0, 0);
                DotManualBridgeToggle.Fill = isManual ? Brushes.White : (Brush)FindResource("TextMuted");
            }
        }

        private void OnToggleManualBridgeClick(object sender, MouseButtonEventArgs e)
        {
            ToggleManualBridge();
        }

        private async void OnPreparedLaunchClick(object sender, RoutedEventArgs e)
        {
            if (settings == null || sessionManager == null) return;
            if (preparedLaunchPending || sessionManager.IsBusy)
            {
                MessageBox.Show(this, LocalizationManager.Get("Loc_PreparedLaunchBusy"),
                    "ApexSenseBridge", MessageBoxButton.OK, MessageBoxImage.Information);
                return;
            }
            bool replaceCurrent = sessionManager.IsSessionActive;
            if (replaceCurrent && MessageBox.Show(this,
                    LocalizationManager.Format("Loc_PreparedLaunchStopCurrent", sessionManager.ActiveGameTitle),
                    "ApexSenseBridge", MessageBoxButton.YesNo, MessageBoxImage.Question) != MessageBoxResult.Yes)
                return;

            var picker = new OpenFileDialog
            {
                Filter = "Programs (*.exe)|*.exe",
                CheckFileExists = true,
                Multiselect = false
            };
            if (picker.ShowDialog(this) != true) return;

            SupportedGame launchGame = null;
            string gameKey;
            if (settings.TryGetGameForExecutable(picker.FileName, out gameKey))
                gameListService.TryFindConfiguredGame(gameKey, out launchGame);
            if (launchGame == null && learningService != null)
                learningService.TryResolve(picker.FileName, gameListService, out launchGame);
            var title = launchGame != null ? launchGame.Title : System.IO.Path.GetFileNameWithoutExtension(picker.FileName);
            await StartBridgeThenGameAsync(title, launchGame, GameLaunch.Direct(picker.FileName), replaceCurrent, false);
        }

        private async Task StartBridgeThenGameAsync(string title, SupportedGame game, GameLaunch launch,
            bool replaceCurrent, bool offerWithoutBridge)
        {
            (Application.Current as App)?.CancelStartupBridge();
            monitorService?.CancelPreparedLaunch();
            if (replaceCurrent && sessionManager.IsSessionActive)
            {
                settings.ForcedProfile = "standard";
                preparedLaunchPending = true;
                try { await Task.Run(() => sessionManager.StopSession("Replaced by a prepared game launch")); }
                finally { preparedLaunchPending = false; }
                if (sessionManager.IsSessionActive || sessionManager.IsBusy)
                {
                    UpdateDashboardStatus();
                    return;
                }
            }

            var profile = game != null ? game.Profile : "standard";
            var slot = game != null ? settings.GetApexProfileSlot(game.Normalized) : 0;
            settings.ForcedProfile = "standard";
            preparedLaunchPending = true;
            string error = null;
            bool started = false;
            try
            {
                started = await Task.Run(() => sessionManager.StartSession(title, profile, settings, slot, out error));
            }
            finally { preparedLaunchPending = false; }
            if (!started)
            {
                settings.ForcedProfile = "none";
                UpdateManualBridgeTile();
                var message = SessionErrorMessage.Localize(error);
                if (!offerWithoutBridge)
                    MessageBox.Show(this, message, "ApexSenseBridge", MessageBoxButton.OK, MessageBoxImage.Warning);
                else if (MessageBox.Show(this, LocalizationManager.Format("Loc_PlayWithoutBridge", message),
                             "ApexSenseBridge", MessageBoxButton.YesNo, MessageBoxImage.Warning) == MessageBoxResult.Yes)
                    StartGameOnly(title, launch, false);
                return;
            }

            try
            {
                StartGameProcess(title, launch, true);
            }
            catch (Exception ex)
            {
                monitorService?.CancelPreparedLaunch();
                sessionManager.StopSession("Prepared game launch failed");
                settings.ForcedProfile = "none";
                MessageBox.Show(this,
                    LocalizationManager.Format("Loc_PreparedLaunchError", ex.Message),
                    "ApexSenseBridge", MessageBoxButton.OK, MessageBoxImage.Warning);
            }
            UpdateManualBridgeTile();
            UpdateDashboardStatus();
        }

        private void StartGameProcess(string title, GameLaunch launch, bool track)
        {
            uint processId = 0;
            using (var launched = Process.Start(new ProcessStartInfo
            {
                FileName = launch.FileName,
                Arguments = launch.Arguments,
                WorkingDirectory = launch.WorkingDirectory,
                UseShellExecute = true
            }))
            {
                if (launched != null && launch.IsDirect) processId = (uint)launched.Id;
            }
            lastPlayedTitle = title;
            lastPlayedUtc = DateTime.UtcNow;
            if (!track) return;
            if (launch.IsDirect) monitorService?.TrackPreparedLaunch(launch.FileName, title, processId);
            else monitorService?.TrackStoreLaunch(launch, title);
        }

        private void StartGameOnly(string title, GameLaunch launch, bool track)
        {
            try
            {
                StartGameProcess(title, launch, track);
            }
            catch (Exception ex)
            {
                MessageBox.Show(this, LocalizationManager.Format("Loc_PreparedLaunchError", ex.Message),
                    "ApexSenseBridge", MessageBoxButton.OK, MessageBoxImage.Warning);
            }
        }

        private static readonly TimeSpan PlayRepeatDelay = TimeSpan.FromSeconds(10);
        private static readonly TimeSpan InstalledGamesLifetime = TimeSpan.FromSeconds(30);
        private InstalledGameLibrary installedGames = new InstalledGameLibrary(null);
        private bool installedGamesLoading;
        private bool resonanceController;
        private DateTime installedGamesReadUtc = DateTime.MinValue;
        private DateTime lastPlayedUtc = DateTime.MinValue;
        private string lastPlayedTitle;

        private async void RefreshInstalledGames()
        {
            if (installedGamesLoading || windowClosed || DateTime.UtcNow - installedGamesReadUtc < InstalledGamesLifetime) return;
            installedGamesLoading = true;
            try
            {
                installedGames = await Task.Run(() => InstalledGameLibrary.Scan());
            }
            finally
            {
                installedGamesLoading = false;
                installedGamesReadUtc = DateTime.UtcNow;
            }
            if (!windowClosed) UpdateGameLaunches();
        }

        private void UpdateGameLaunches()
        {
            var learned = (learningService != null ? learningService.GetBindings() : new LearnedExecutableBinding[0])
                .ToLookup(binding => binding.GameNormalized ?? string.Empty, binding => binding.Path, StringComparer.OrdinalIgnoreCase);
            bool changed = false;
            foreach (var game in allGameViewModels)
            {
                bool wasInstalled = game.IsInstalled;
                game.Launch = installedGames.Find(game.Game, settings.GetGameExecutable(game.Normalized), learned[game.Normalized]);
                changed |= wasInstalled != game.IsInstalled;
            }
            bool listChanged = UpdateUncataloguedGames();
            bool any = allGameViewModels.Any(g => g.IsInstalled);
            RadInstalled.Visibility = any ? Visibility.Visible : Visibility.Collapsed;
            if (!any && RadInstalled.IsChecked == true) RadAll.IsChecked = true;
            else if (listChanged || (changed && RadInstalled.IsChecked == true))
            {
                var selected = SelectedGame;
                ApplyFilter();
                int index = filteredGames.IndexOf(selected);
                if (index > 0) SelectGame(index);
            }
            UpdatePlayButton();
        }

        private bool UpdateUncataloguedGames()
        {
            var listed = allGameViewModels.Where(g => !g.IsUncatalogued).ToList();
            var wanted = settings.AudioHapticsEnabled && resonanceController
                ? installedGames.FindUncatalogued(listed.Select(g => g.Game), listed.Select(g => g.Launch))
                : new List<SupportedGame>();
            var keys = new HashSet<string>(wanted.Select(g => g.Normalized));
            bool changed = allGameViewModels.RemoveAll(g => g.IsUncatalogued && !keys.Contains(g.Normalized)) > 0;
            foreach (var game in wanted)
            {
                if (allGameViewModels.Any(g => g.IsUncatalogued && g.Normalized == game.Normalized)) continue;
                allGameViewModels.Add(new GameItemViewModel
                {
                    Game = game,
                    IsExcluded = settings.IsGameExcluded(game.Normalized),
                    SelectedApexProfileSlot = settings.GetApexProfileSlot(game.Normalized),
                    Launch = installedGames.Find(game, null, null)
                });
                changed = true;
            }
            return changed;
        }

        private bool SelectPlaysGame(GameItemViewModel game)
        {
            return game != null && game.IsInstalled &&
                   (game.IsManualFixAllowed || !GameActivationPolicy.CanToggleManualFix(game.Game, game.IsExcluded));
        }

        private void UpdatePlayButton()
        {
            var game = SelectedGame;
            BtnDetailPlay.Visibility = game != null && game.IsInstalled ? Visibility.Visible : Visibility.Collapsed;
            PnlDetailPlayGlyph.Visibility = SelectPlaysGame(game) ? Visibility.Visible : Visibility.Collapsed;
        }

        private void OnDetailPlayClick(object sender, RoutedEventArgs e)
        {
            PlaySelectedGame();
        }

        private async void PlaySelectedGame()
        {
            var item = SelectedGame;
            if (item == null || item.Launch == null || settings == null) return;
            var title = item.Title;
            var launch = item.Launch;
            if (title == lastPlayedTitle && DateTime.UtcNow - lastPlayedUtc < PlayRepeatDelay) return;
            if (preparedLaunchPending || controllerSwitchPending || (sessionManager != null && sessionManager.IsBusy))
            {
                MessageBox.Show(this, LocalizationManager.Get("Loc_PreparedLaunchBusy"),
                    "ApexSenseBridge", MessageBoxButton.OK, MessageBoxImage.Information);
                return;
            }

            bool prepared = monitorService != null && monitorService.HasPreparedLaunch;
            bool keptOn = settings.ForcedProfile == "standard" && !prepared;
            bool active = sessionManager != null && sessionManager.IsSessionActive;
            bool sameGame = active && string.Equals(sessionManager.ActiveGameTitle, title, StringComparison.OrdinalIgnoreCase);
            if (sessionManager == null || keptOn || sameGame ||
                !GameActivationPolicy.ShouldActivate(item.Game, settings, null, null, null))
            {
                StartGameOnly(title, launch, sameGame && prepared);
                return;
            }
            if (active && MessageBox.Show(this,
                    LocalizationManager.Format("Loc_PlayStopCurrent", sessionManager.ActiveGameTitle, title),
                    "ApexSenseBridge", MessageBoxButton.YesNo, MessageBoxImage.Question) != MessageBoxResult.Yes)
                return;
            await StartBridgeThenGameAsync(title, item.Game, launch, active, true);
        }

        private void ToggleManualBridge()
        {
            if (settings == null) return;
            bool enable = settings.ForcedProfile != "standard";
            (Application.Current as App)?.CancelStartupBridge();
            monitorService?.CancelPreparedLaunch();

            if (enable)
            {
                if (sessionManager != null && !controllerSwitchPending && sessionManager.AutomaticActivationBlocked)
                    sessionManager.StopSession("Fresh manual activation requested");
                if (sessionManager != null && (sessionManager.IsSessionActive || controllerSwitchPending))
                {
                    MessageBox.Show(this, LocalizationManager.Get("Loc_PreparedLaunchBusy"),
                        "ApexSenseBridge", MessageBoxButton.OK,
                        MessageBoxImage.Information);
                    return;
                }
                settings.ForcedProfile = "standard";
                settings.Save();
                if (sessionManager != null && !sessionManager.IsSessionActive)
                {
                    string error;
                    int exitCode;
                    var title = LocalizationManager.Get("Loc_ManualBridgeGameTitle");
                    if (!sessionManager.StartSession(title, "standard", settings, 0,
                            (code, reason) => settings.ManualBridgeWaitForever && code == StartRetryPolicy.IdentityCheckFailedExitCode,
                            out error, out exitCode) &&
                        (Application.Current as App)?.WaitForController(new BridgeRequest { Title = title, Profile = "standard" }, exitCode) != true)
                    {
                        settings.ForcedProfile = "none";
                        settings.Save();
                        MessageBox.Show(this, SessionErrorMessage.Localize(error), "ApexSenseBridge", MessageBoxButton.OK, MessageBoxImage.Warning);
                    }
                }
            }
            else
            {
                settings.ForcedProfile = "none";
                settings.Save();
                if (sessionManager != null && (sessionManager.IsSessionActive || sessionManager.IsBusy || controllerSwitchPending))
                    sessionManager.StopSession("Manual bridge disabled");
                monitorService?.ForceCheck();
            }

            UpdateManualBridgeTile();
            UpdateDashboardStatus();
            UpdateSettingsView();
        }

        private void OnDashboardFeaturedGameClicked(object sender, MouseButtonEventArgs e)
        {
            if (sender is FrameworkElement fe && fe.DataContext is GameItemViewModel game)
            {
                OpenGameInCertifiedList(game);
            }
        }

        private void OpenGameInCertifiedList(GameItemViewModel target)
        {
            if (target == null) return;
            if (TxtSearch != null) TxtSearch.Text = "";
            if (RadAll != null) RadAll.IsChecked = true;
            ApplyFilter();
            SetCurrentTab(1);

            int targetIndex = filteredGames.IndexOf(target);
            if (targetIndex >= 0)
            {
                SelectGame(targetIndex);
            }
        }

        #endregion

        #region Certified Games (Master-Detail)

        public GameItemViewModel SelectedGame =>
            (selectedGameIndex >= 0 && selectedGameIndex < filteredGames.Count) ? filteredGames[selectedGameIndex] : null;

        private void LoadGames()
        {
            allGameViewModels.Clear();
            var list = gameListService?.GetAllGames() ?? new List<SupportedGame>();

            foreach (var g in list)
            {
                var vm = new GameItemViewModel
                {
                    Game = g,
                    IsExcluded = settings.IsGameExcluded(g.Normalized),
                    IsManualFixAllowed = settings.IsManualFixAllowed(g.Normalized),
                    SelectedApexProfileSlot = settings.GetApexProfileSlot(g.Normalized)
                };
                allGameViewModels.Add(vm);
            }

            bool hasCustomGames = allGameViewModels.Any(g => g.IsCustom);
            RadCustom.Visibility = hasCustomGames ? Visibility.Visible : Visibility.Collapsed;
            if (!hasCustomGames && RadCustom.IsChecked == true) RadAll.IsChecked = true;
            ApplyFilter();
            UpdateGameLaunches();
            UpdateTabTitles();

            // Issue #29: the home shelf leads with the latest catalogue additions.
            // The earliest "addedAt" is the initial import, so only later dates are real additions.
            DateTime? baseline = allGameViewModels.Min(g => g.AddedAt);
            DateTime today = DateTime.UtcNow.Date;
            foreach (var g in allGameViewModels)
            {
                g.IsRecentlyAdded = baseline.HasValue && g.AddedAt.HasValue && g.AddedAt.Value > baseline.Value &&
                    (today - g.AddedAt.Value).TotalDays <= NewGameBadgeDays;
            }
            RebuildDashboardShelf(baseline);

        }

        private void RebuildDashboardShelf(DateTime? baseline)
        {
            bool hidden = settings.HideRecentGames;
            CompositionTarget.Rendering -= OnShelfScrollFrame;
            shelfScrollTarget = null;
            dashboardShelfIndex = 0;
            dashboardNavRow = 0;
            dashboardFeaturedGames.Clear();
            ScrollDashboardShelf.ScrollToHorizontalOffset(0);
            ShelfHost.Visibility = hidden ? Visibility.Collapsed : Visibility.Visible;
            HeroRow.Height = hidden ? new GridLength(1, GridUnitType.Star) : GridLength.Auto;
            ShelfRow.Height = hidden ? GridLength.Auto : new GridLength(1, GridUnitType.Star);
            if (hidden)
            {
                shelfShowsAdditions = false;
                UpdateLoadedGameCovers();
                return;
            }

            var additions = allGameViewModels
                .Where(g => !g.IsExcluded && baseline.HasValue && g.AddedAt.HasValue && g.AddedAt.Value > baseline.Value)
                .OrderByDescending(g => g.AddedAt.Value)
                .ThenBy(g => g.Title, StringComparer.OrdinalIgnoreCase)
                .Take(DashboardShelfSize)
                .ToList();
            shelfShowsAdditions = additions.Count > 0;
            var featured = additions.Concat(allGameViewModels
                    .Where(g => !g.IsExcluded && g.HasReadyFeature && !additions.Contains(g))
                    .OrderByDescending(GetFeaturedScore)
                    .ThenBy(g => GetStableSelectionKey(g.Normalized)))
                .Take(DashboardShelfSize)
                .ToList();

            foreach (var f in featured)
            {
                dashboardFeaturedGames.Add(f);
                f.EnsureCoverLoaded();
            }
            UpdateShelfTitle();
            ScheduleCoverRefresh();

        }

        private const int DashboardShelfSize = 14;
        private const int NewGameBadgeDays = 30;
        private bool shelfShowsAdditions;

        private void UpdateShelfTitle()
        {
            if (TxtShelfTitle != null)
                TxtShelfTitle.Text = LocalizationManager.Get(shelfShowsAdditions ? "Loc_ShelfRecentlyAdded" : "Loc_NavCertifiedGames");
        }

        private static int GetFeaturedScore(GameItemViewModel game)
        {
            int score = 0;
            if (game.AdaptiveTriggers) score += 4;
            if (game.HapticFeedback) score += 4;
            if (game.HasCustomRemapping) score += 2;
            if (!string.IsNullOrWhiteSpace(game.IconUrl)) score += 1;
            return score;
        }

        private static uint GetStableSelectionKey(string value)
        {
            unchecked
            {
                uint hash = 2166136261;
                foreach (char character in value ?? string.Empty)
                {
                    hash ^= char.ToLowerInvariant(character);
                    hash *= 16777619;
                }
                return hash;
            }
        }

        private void ApplyFilter()
        {
            string query = TxtSearch?.Text?.Trim()?.ToLowerInvariant() ?? "";
            bool filterAdaptive = RadAdaptive?.IsChecked == true;
            bool filterHaptic = RadHaptic?.IsChecked == true;
            bool filterExcluded = RadExcluded?.IsChecked == true;
            bool filterCustom = RadCustom?.IsChecked == true;
            bool filterInstalled = RadInstalled?.IsChecked == true;

            var matching = allGameViewModels.Where(g =>
            {
                if (filterExcluded && !g.IsExcluded) return false;
                if (!filterExcluded && !filterCustom && !filterInstalled && g.IsExcluded && RadAll?.IsChecked != true) return false;
                if (filterCustom && !g.IsCustom) return false;
                if (filterInstalled && !g.IsInstalled) return false;
                if (filterAdaptive && !g.AdaptiveTriggers) return false;
                if (filterHaptic && !g.HapticFeedback) return false;

                if (!string.IsNullOrEmpty(query))
                {
                    return g.Title.ToLowerInvariant().Contains(query) ||
                           g.Normalized.ToLowerInvariant().Contains(query);
                }
                return true;
            }).OrderBy(g => g.Title).ToList();

            filteredGames.Clear();
            foreach (var item in matching)
            {
                item.IsSelected = false;
                filteredGames.Add(item);
            }

            if (TxtStats != null)
            {
                TxtStats.Text = string.Format("{0} / {1}", filteredGames.Count, allGameViewModels.Count);
            }

            if (filteredGames.Count > 0)
            {
                SelectGame(0);
            }
            else
            {
                selectedGameIndex = -1;
                UpdateDetailPane();
                if (isGamepadMode && currentTabIndex == 1) SetAddGameFocus(true);
            }
            ScheduleCoverRefresh();
        }

        private void SelectGame(int newIndex)
        {
            if (filteredGames.Count == 0)
            {
                selectedGameIndex = -1;
                UpdateDetailPane();
                return;
            }

            int clamped = Math.Max(0, Math.Min(filteredGames.Count - 1, newIndex));
            SetAddGameFocus(false);

            if (selectedGameIndex >= 0 && selectedGameIndex < filteredGames.Count)
            {
                filteredGames[selectedGameIndex].IsSelected = false;
            }

            selectedGameIndex = clamped;
            var selected = filteredGames[selectedGameIndex];
            selected.IsSelected = true;

            UpdateDetailPane();
            EnsureSelectedGameVisible();
        }

        private void EnsureSelectedGameVisible()
        {
            if (currentTabIndex != 1 || ScrollCertified == null || LstGames == null ||
                selectedGameIndex < 0 || selectedGameIndex >= filteredGames.Count)
            {
                return;
            }

            ScrollCertified.UpdateLayout();
            if (ScrollCertified.ActualHeight <= 0) return;
            ScrollElementIntoView(ScrollCertified,
                LstGames.ItemContainerGenerator.ContainerFromIndex(selectedGameIndex) as FrameworkElement);
        }

        private void UpdateDetailPane()
        {
            var game = SelectedGame;
            if (!ReferenceEquals(detailCoverViewModel, game))
            {
                if (detailCoverViewModel != null)
                {
                    detailCoverViewModel.PropertyChanged -= OnDetailCoverPropertyChanged;
                }
                detailCoverViewModel = game;
                if (detailCoverViewModel != null)
                {
                    detailCoverViewModel.PropertyChanged += OnDetailCoverPropertyChanged;
                }
            }
            if (game == null)
            {
                if (TxtDetailEmpty != null) TxtDetailEmpty.Visibility = Visibility.Visible;
                if (ScrollDetail != null) ScrollDetail.Visibility = Visibility.Collapsed;
                return;
            }

            if (TxtDetailEmpty != null) TxtDetailEmpty.Visibility = Visibility.Collapsed;
            if (ScrollDetail != null) ScrollDetail.Visibility = Visibility.Visible;

            if (TxtDetailTitle != null) TxtDetailTitle.Text = game.Title;
            if (TxtDetailInitials != null) TxtDetailInitials.Text = game.Initials;
            if (PnlDetailMonogram != null) PnlDetailMonogram.Background = game.MonogramBackground;

            game.EnsureCoverLoaded();
            UpdateDetailCover(game);

            UpdatePlayButton();
            BadgeDetailCustom.Visibility = game.CustomVisibility;
            BadgeDetailResonance.Visibility = game.IsUncatalogued ? Visibility.Visible : Visibility.Collapsed;
            RowGameExecutable.Visibility = game.IsUncatalogued ? Visibility.Collapsed : Visibility.Visible;
            if (BadgeDetailAdaptive != null) BadgeDetailAdaptive.Visibility = game.AdaptiveVisibility;
            if (BadgeDetailHaptic != null) BadgeDetailHaptic.Visibility = game.HapticVisibility;
            if (BadgeDetailTouchpad != null) BadgeDetailTouchpad.Visibility = game.RemappingVisibility;
            if (BadgeDetailManualFix != null) BadgeDetailManualFix.Visibility = game.ManualFixPendingVisibility;
            if (BadgeDetailManualFixApplied != null) BadgeDetailManualFixApplied.Visibility = game.ManualFixAppliedVisibility;

            if (TxtDetailApexProfile != null) TxtDetailApexProfile.Text = game.SelectedApexProfileDisplay;
            UpdateApexProfileSelector();
            UpdateGameTuningPanel();
            UpdateExecutableChoices();

            if (TxtDetailExcludeAction != null)
            {
                TxtDetailExcludeAction.Text = game.IsExcluded
                    ? LocalizationManager.Get("Loc_StateIncluded")
                    : LocalizationManager.Get("Loc_BtnExcludeCurrent");
            }

            if (BtnDetailToggleManualFix != null)
            {
                BtnDetailToggleManualFix.Visibility = game.ManualFixVisibility;
                BtnDetailToggleManualFix.IsEnabled = GameActivationPolicy.CanToggleManualFix(game.Game, game.IsExcluded);
            }
            if (TxtDetailManualFixAction != null)
            {
                TxtDetailManualFixAction.Text = LocalizationManager.Get(
                    game.IsManualFixAllowed
                        ? "Loc_BtnManualFixBlock"
                        : "Loc_BtnManualFixAllow");
            }
            UpdateManualFixGuide(game);
            UpdateTouchpadGuide(game);
        }

        private void OnDetailCoverPropertyChanged(object sender, PropertyChangedEventArgs e)
        {
            if (e.PropertyName == "CoverImage" || e.PropertyName == "HasCoverImage")
            {
                UpdateDetailCover(sender as GameItemViewModel);
            }
        }

        private void UpdateDetailCover(GameItemViewModel game)
        {
            if (ImgDetailCover == null || game == null || !ReferenceEquals(game, SelectedGame)) return;
            ImgDetailCover.Source = game.CoverImage;
            bool hasCover = game.HasCoverImage;
            ImgDetailCover.Visibility = hasCover ? Visibility.Visible : Visibility.Collapsed;
            if (PnlDetailMonogram != null)
            {
                PnlDetailMonogram.Visibility = hasCover ? Visibility.Collapsed : Visibility.Visible;
            }
        }

        private void OnCertifiedScrollChanged(object sender, ScrollChangedEventArgs e)
        {
            ScheduleCoverRefresh();
        }

        private void ScheduleCoverRefresh()
        {
            if (coverRefreshPending || windowClosed) return;
            coverRefreshPending = true;
            Dispatcher.BeginInvoke(new Action(() =>
            {
                coverRefreshPending = false;
                if (!windowClosed) UpdateLoadedGameCovers();
            }), System.Windows.Threading.DispatcherPriority.Background);
        }

        private void UpdateLoadedGameCovers()
        {
            var visibleGames = new HashSet<GameItemViewModel>();
            if (currentTabIndex == 1 && ScrollCertified != null && LstGames != null && filteredGames.Count > 0)
            {
                if (!TryGetVisibleGameRange(out int first, out int last))
                {
                    return;
                }
                for (int i = first; i <= last; i++)
                {
                    visibleGames.Add(filteredGames[i]);
                }
            }
            foreach (var item in allGameViewModels)
            {
                if (visibleGames.Contains(item) || ShouldKeepCoverLoaded(item))
                {
                    item.EnsureCoverLoaded();
                }
                else
                {
                    item.ReleaseCover();
                }
            }
        }

        private bool TryGetVisibleGameRange(out int first, out int last)
        {
            first = -1;
            last = -1;
            if (ScrollCertified == null || LstGames == null) return false;
            double viewHeight = ScrollCertified.ViewportHeight;
            if (viewHeight <= 0) return false;

            for (int i = 0; i < filteredGames.Count; i++)
            {
                var container = LstGames.ItemContainerGenerator.ContainerFromIndex(i) as FrameworkElement;
                if (container == null) continue;
                Rect bounds;
                try
                {
                    bounds = container.TransformToAncestor(ScrollCertified).TransformBounds(new Rect(container.RenderSize));
                }
                catch (InvalidOperationException)
                {
                    continue;
                }
                if (bounds.Bottom <= 0) continue;
                if (bounds.Top >= viewHeight) break;
                if (first < 0) first = i;
                last = i;
            }
            if (first < 0) return false;
            first = Math.Max(0, first - CoverPrefetchRows);
            last = Math.Min(filteredGames.Count - 1, last + CoverPrefetchRows);
            return true;
        }

        private bool ShouldKeepCoverLoaded(GameItemViewModel item)
        {
            if (item == null) return false;
            if (dashboardFeaturedGames.Contains(item)) return true;
            if (ReferenceEquals(SelectedGame, item)) return true;
            if (sessionManager != null && sessionManager.IsSessionActive &&
                !string.IsNullOrEmpty(sessionManager.ActiveGameTitle) &&
                string.Equals(item.Title, sessionManager.ActiveGameTitle, StringComparison.OrdinalIgnoreCase))
            {
                return true;
            }
            return false;
        }

        private void UpdateExecutableChoices()
        {
            if (BtnGameExecutable == null || SelectedGame == null || settings == null) return;
            bool custom = SelectedGame.IsCustom;
            TxtGameExecutableLabel.SetResourceReference(TextBlock.TextProperty,
                custom ? "Loc_CustomGameExecutableLabel" : "Loc_GameExecutable");
            BtnGameExecutable.Visibility = custom ? Visibility.Collapsed : Visibility.Visible;
            BtnEditCustomGame.Visibility = SelectedGame.CustomVisibility;
            var configured = settings.GetGameExecutable(SelectedGame.Normalized);
            bool hasExecutable = !string.IsNullOrWhiteSpace(configured);
            TxtExecutablePath.Visibility = hasExecutable ? Visibility.Visible : Visibility.Collapsed;
            TxtExecutablePath.Text = configured + (hasExecutable && !File.Exists(configured)
                ? "\n" + LocalizationManager.Get("Loc_ExecutableMissing") : string.Empty);
            TxtGameExecutableAction.Text = LocalizationManager.Get(
                hasExecutable ? "Loc_ExecutableUseAutomatic" : "Loc_BrowseExecutable");
        }

        private void OnGameExecutableButtonClick(object sender, RoutedEventArgs e)
        {
            if (SelectedGame == null || settings == null) return;
            string path = string.Empty;
            if (string.IsNullOrWhiteSpace(settings.GetGameExecutable(SelectedGame.Normalized)))
            {
                var picker = new OpenFileDialog { Filter = "Programs (*.exe)|*.exe", CheckFileExists = true, Multiselect = false };
                if (picker.ShowDialog(this) != true) return;
                path = picker.FileName;
                if (settings.IsExecutableUsedByOther(path, SelectedGame.Normalized))
                {
                    MessageBox.Show(this, LocalizationManager.Get("Loc_CustomGameDuplicateExecutable"),
                        "ApexSenseBridge", MessageBoxButton.OK, MessageBoxImage.Warning);
                    return;
                }
            }
            settings.SetGameExecutable(SelectedGame.Normalized, path);
            settings.Save();
            UpdateExecutableChoices();
            UpdateGameLaunches();
            monitorService?.ForceCheck();
        }

        private void OnAddCustomGameClick(object sender, RoutedEventArgs e)
        {
            OpenCustomGameDialog(null);
        }

        private void OnEditCustomGameClick(object sender, RoutedEventArgs e)
        {
            if (SelectedGame != null && SelectedGame.IsCustom) OpenCustomGameDialog(SelectedGame);
        }

        private void OpenCustomGameDialog(GameItemViewModel game)
        {
            if (settings == null || gameListService == null) return;
            string previousTitle = game?.Title;
            var dialog = new CustomGameWindow(previousTitle, settings.GetGameExecutable(game?.Normalized),
                (title, path) => CustomGameValidator.FindError(
                    previousTitle, title, path, settings, gameListService, learningService)) { Owner = this };
            gamepadNav?.Stop();
            try
            {
                if (dialog.ShowDialog() != true) return;
            }
            finally
            {
                gamepadNav?.Start();
            }

            ApplyCustomGame(previousTitle, dialog.RemoveRequested ? null : dialog.GameTitle, dialog.ExecutablePath);
        }

        private void ApplyCustomGame(string previousTitle, string title, string executable)
        {
            bool changed = title == null
                ? settings.RemoveCustomGame(previousTitle)
                : settings.SaveCustomGame(previousTitle, title, executable);
            if (!changed) return;
            settings.Save();
            gameListService.SetCustomGames(settings.GetCustomGameTitles());

            int previousIndex = selectedGameIndex;
            LoadGames();
            if (title == null) SelectGame(previousIndex);
            else
            {
                var key = CloudGameListService.Normalize(title);
                var saved = allGameViewModels.FirstOrDefault(g => g.Normalized == key);
                int index = filteredGames.IndexOf(saved);
                if (index >= 0) SelectGame(index);
                else OpenGameInCertifiedList(saved);
            }
            monitorService?.ForceCheck();
        }

        private void OnGameCardClicked(object sender, MouseButtonEventArgs e)
        {
            if (sender is FrameworkElement el && el.DataContext is GameItemViewModel vm)
            {
                int idx = filteredGames.IndexOf(vm);
                if (idx >= 0)
                {
                    SelectGame(idx);
                }
            }
        }

        private void OnCycleProfileLeftClick(object sender, RoutedEventArgs e)
        {
            CycleSelectedApexProfile(-1);
        }

        private void OnCycleProfileRightClick(object sender, RoutedEventArgs e)
        {
            CycleSelectedApexProfile(1);
        }

        private bool IsApexProfileLocked()
        {
            return ControllerDetectionService.LocksOnboardProfile(lastControllerStatus);
        }

        private void CycleSelectedApexProfile(int delta)
        {
            var game = SelectedGame;
            if (game == null || IsApexProfileLocked()) return;
            game.CycleApexProfile(delta);
            settings.SetApexProfileSlot(game.Normalized, game.SelectedApexProfileSlot);
            settings.Save();
            UpdateDetailPane();
        }

        private bool updatingGameTuning;

        private GameTuning GlobalGameTuning()
        {
            var calibration = settings.GetControllerCalibration(lastControllerStatus);
            return new GameTuning
            {
                TriggerStrengthPercent = calibration != null ? calibration.TriggerStrengthPercent : settings.TriggerStrengthPercent,
                VibrationStrengthPercent = calibration != null ? calibration.VibrationStrengthPercent : settings.VibrationStrengthPercent,
                HapticThresholdPercent = calibration != null ? calibration.HapticThresholdPercent : settings.HapticThresholdPercent
            }.Clone();
        }

        private bool IsVibrationEnabled()
        {
            var calibration = settings.GetControllerCalibration(lastControllerStatus);
            return calibration == null || calibration.EnableRumble;
        }

        private static void ShowLightbarColor(Border swatch, TextBlock text, string color)
        {
            swatch.Visibility = color != null ? Visibility.Visible : Visibility.Collapsed;
            text.Visibility = color != null ? Visibility.Collapsed : Visibility.Visible;
            swatch.Background = color != null ? LightbarColorWindow.CreateBrush(color) : null;
        }

        private bool PickLightbarColor(string current, string noneKey, out string color)
        {
            gamepadNav?.Stop();
            try
            {
                var dialog = new LightbarColorWindow(current, noneKey) { Owner = this };
                bool accepted = dialog.ShowDialog() == true;
                color = accepted ? dialog.SelectedColor : current;
                return accepted;
            }
            finally { gamepadNav?.Start(); }
        }

        private void OnSettingLightbarColorClick(object sender, MouseButtonEventArgs e)
        {
            string color;
            if (settings == null || !PickLightbarColor(settings.LightbarColor, "Loc_LightbarColorOriginal", out color)) return;
            settings.LightbarColor = color;
            settings.Save();
            ApplyLiveTuningToSession();
            UpdateSettingsView();
        }

        private void OnGameLightbarColorClick(object sender, MouseButtonEventArgs e)
        {
            var game = SelectedGame;
            if (game == null || settings == null) return;
            var tuning = settings.GetGameTuning(game.Normalized) ?? GlobalGameTuning();
            string color;
            if (!PickLightbarColor(tuning.LightbarColor, "Loc_GameTuningUseGlobal", out color)) return;
            tuning.LightbarColor = color;
            settings.SetGameTuning(game.Normalized, game.Title, tuning);
            settings.Save();
            ApplyLiveTuningToSession();
            UpdateGameTuningPanel();
        }

        private void UpdateGameTuningLabels()
        {
            TxtGameTrigger.Text = ((int)SliderGameTrigger.Value) + " %";
            TxtGameVibration.Text = ((int)SliderGameVibration.Value) + " %";
            TxtGameThreshold.Text = ((int)SliderGameThreshold.Value) + " %";
            UpdateExtendedVibrationLook(SliderGameTrigger, TxtGameTrigger, TxtGameTriggerWarning);
            UpdateExtendedVibrationLook(SliderGameVibration, TxtGameVibration, TxtGameVibrationWarning);
        }

        private static readonly Brush ExtendedVibrationBrush = CreateExtendedVibrationBrush();
        private bool extendedVibrationPromptPending;
        private bool extendedVibrationConfirmed;

        private static Brush CreateExtendedVibrationBrush()
        {
            var brush = new SolidColorBrush(Color.FromRgb(0xFB, 0xBF, 0x24));
            brush.Freeze();
            return brush;
        }

        private static void UpdateExtendedVibrationLook(Slider slider, TextBlock value, TextBlock warning)
        {
            bool extended = slider.Value > 100;
            warning.Visibility = extended ? Visibility.Visible : Visibility.Collapsed;
            if (extended)
            {
                slider.Foreground = ExtendedVibrationBrush;
                value.Foreground = ExtendedVibrationBrush;
            }
            else
            {
                slider.ClearValue(Control.ForegroundProperty);
                value.ClearValue(TextBlock.ForegroundProperty);
            }
        }

        private bool TryInterceptExtendedVibration(Slider slider, RoutedPropertyChangedEventArgs<double> e, bool perGame)
        {
            if (extendedVibrationConfirmed ||
                !TraySettings.CrossesExtendedVibration(lastControllerStatus, e.OldValue, e.NewValue)) return false;
            SetVibrationSliderSilently(slider, e.OldValue, perGame);
            if (extendedVibrationPromptPending) return true;
            extendedVibrationPromptPending = true;
            double requested = e.NewValue;
            Mouse.Capture(null);
            Dispatcher.BeginInvoke(new Action(() => ConfirmExtendedVibration(slider, requested)),
                System.Windows.Threading.DispatcherPriority.Input);
            return true;
        }

        private void SetVibrationSliderSilently(Slider slider, double value, bool perGame)
        {
            if (perGame)
            {
                bool previous = updatingGameTuning;
                updatingGameTuning = true;
                try { slider.Value = value; }
                finally { updatingGameTuning = previous; }
                UpdateGameTuningLabels();
            }
            else
            {
                bool previous = updatingEffectSettings;
                updatingEffectSettings = true;
                try { slider.Value = value; }
                finally { updatingEffectSettings = previous; }
                UpdateEffectLabels();
            }
        }

        private void ConfirmExtendedVibration(Slider slider, double requested)
        {
            bool accepted = false;
            gamepadNav?.Stop();
            try
            {
                var dialog = new ExtendedVibrationWindow { Owner = this };
                accepted = dialog.ShowDialog() == true;
            }
            finally
            {
                gamepadNav?.Start();
                extendedVibrationPromptPending = false;
            }
            if (!accepted || settings == null) return;
            settings.ExtendedVibrationAcknowledged = true;
            extendedVibrationConfirmed = true;
            try { slider.Value = requested; }
            finally { extendedVibrationConfirmed = false; }
        }

        private void UpdateGameTuningPanel()
        {
            var game = SelectedGame;
            if (PnlGameTuningSliders == null || settings == null || game == null) return;
            UpdateGameAudioHaptics(game);
            var tuning = settings.GetGameTuning(game.Normalized);
            bool xboxPad = settings.UsesXboxPad(game.Normalized);
            RowGamePad.Visibility = game.IsCustom ? Visibility.Visible : Visibility.Collapsed;
            TxtGamePad.Text = xboxPad ? "Xbox" : "DualSense";
            if (tuning == null && (xboxPad || settings.GetGameAudioHaptics(game.Normalized).HasValue)) tuning = GlobalGameTuning();
            updatingGameTuning = true;
            try
            {
                PnlGameThresholdRow.Visibility = lastControllerStatus == "apex6" ? Visibility.Collapsed : Visibility.Visible;
                PnlGameTuningSliders.Visibility = tuning != null ? Visibility.Visible : Visibility.Collapsed;
                SliderGameTrigger.Maximum = lastControllerStatus == "apex6" ? 200 : 100;
                if (tuning != null)
                {
                    SliderGameTrigger.Value = Math.Min(tuning.TriggerStrengthPercent,
                        settings.MaxTriggerPercent(lastControllerStatus));
                    SliderGameVibration.Value = Math.Min(tuning.EffectiveVibration(IsVibrationEnabled()),
                        settings.MaxVibrationPercent(lastControllerStatus));
                    RowGameLightbarColor.Visibility = TileSettingSyncLightbar.IsEnabled ? Visibility.Visible : Visibility.Collapsed;
                    ShowLightbarColor(SwatchGameLightbarColor, TxtGameLightbarColor, tuning.LightbarColor);
                    SliderGameThreshold.Value = tuning.HapticThresholdPercent;
                }
                UpdateGameTuningLabels();
            }
            finally { updatingGameTuning = false; }
            TxtGameTuningToggle.Text = LocalizationManager.Get(
                tuning != null ? "Loc_GameTuningUseGlobal" : "Loc_GameTuningCustomize");
        }

        private void OnGameTuningToggleClick(object sender, RoutedEventArgs e)
        {
            var game = SelectedGame;
            if (game == null || settings == null) return;
            bool hasCustom = settings.GetGameTuning(game.Normalized) != null ||
                settings.GetGameAudioHaptics(game.Normalized).HasValue || settings.UsesXboxPad(game.Normalized);
            settings.SetGameTuning(game.Normalized, game.Title, hasCustom ? null : GlobalGameTuning());
            if (hasCustom)
            {
                settings.SetGameAudioHaptics(game.Normalized, game.Title, null);
                settings.SetGameXboxPad(game.Normalized, game.Title, false);
            }
            settings.Save();
            ApplyLiveTuningToSession();
            UpdateGameTuningPanel();
        }

        private void ApplyLiveTuningToSession()
        {
            if (sessionManager == null || settings == null) return;
            sessionManager.ApplyLiveTuning(settings);
        }

        private void OnGameTuningChanged(object sender, RoutedPropertyChangedEventArgs<double> e)
        {
            if (updatingGameTuning || settings == null || !IsLoaded) return;
            if ((sender == SliderGameTrigger || sender == SliderGameVibration) &&
                TryInterceptExtendedVibration((Slider)sender, e, true)) return;
            var game = SelectedGame;
            if (game == null) return;
            var tuning = settings.GetGameTuning(game.Normalized) ?? GlobalGameTuning();
            if (sender == SliderGameTrigger) tuning.TriggerStrengthPercent = (int)SliderGameTrigger.Value;
            if (sender == SliderGameVibration) tuning.SetVibration((int)SliderGameVibration.Value, IsVibrationEnabled());
            if (lastControllerStatus != "apex6") tuning.HapticThresholdPercent = (int)SliderGameThreshold.Value;
            settings.SetGameTuning(game.Normalized, game.Title, tuning);
            settings.Save();
            ApplyLiveTuningToSession();
            UpdateGameTuningLabels();
        }

        private void UpdateApexProfileSelector()
        {
            bool locked = IsApexProfileLocked();
            if (BtnProfileLeft != null) BtnProfileLeft.IsEnabled = !locked;
            if (BtnProfileRight != null) BtnProfileRight.IsEnabled = !locked;
            if (PnlApexProfile != null)
            {
                PnlApexProfile.Opacity = locked ? 0.55 : 1.0;
                PnlApexProfile.SetResourceReference(FrameworkElement.ToolTipProperty,
                    locked ? "Loc_ApexProfileApex5Only" : "Loc_ApexProfileHint");
            }
            if (TxtApexProfileLocked != null)
                TxtApexProfileLocked.Visibility = locked ? Visibility.Visible : Visibility.Collapsed;
        }

        private void OnDetailToggleExcludeClick(object sender, RoutedEventArgs e)
        {
            ToggleCurrentGameExclusion();
        }

        private void OnDetailToggleManualFixClick(object sender, RoutedEventArgs e)
        {
            ToggleSelectedManualFix();
        }

        private string manualFixGuideOpenFor = string.Empty;

        private void OnManualFixBadgeClick(object sender, MouseButtonEventArgs e)
        {
            var game = SelectedGame;
            if (game == null || !game.RequiresManualFix) return;

            manualFixGuideOpenFor = manualFixGuideOpenFor == game.Normalized ? string.Empty : game.Normalized;
            UpdateManualFixGuide(game);
            e.Handled = true;
        }

        private void UpdateManualFixGuide(GameItemViewModel game)
        {
            if (PnlManualFixGuide == null || PnlManualFixEntries == null) return;

            PnlManualFixEntries.Children.Clear();
            bool open = game != null && game.RequiresManualFix && manualFixGuideOpenFor == game.Normalized;
            var chevronRotation = new RotateTransform(open ? 180 : 0);
            if (ChevronManualFix != null) ChevronManualFix.RenderTransform = chevronRotation;
            if (ChevronManualFixApplied != null) ChevronManualFixApplied.RenderTransform = chevronRotation;
            if (!open)
            {
                PnlManualFixGuide.Visibility = Visibility.Collapsed;
                return;
            }

            var entries = ManualFixGuide.BuildEntries(game.Game, LocalizationManager.CurrentLanguage);
            foreach (var entry in entries) PnlManualFixEntries.Children.Add(BuildManualFixEntry(entry));
            TxtManualFixNoNote.Visibility = entries.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
            BtnManualFixOpenPage.Visibility = ManualFixGuide.PageUrl(game.Game).Length > 0
                ? Visibility.Visible
                : Visibility.Collapsed;
            PnlManualFixGuide.Visibility = Visibility.Visible;
        }

        private string touchpadGuideOpenFor = string.Empty;

        private void OnTouchpadBadgeClick(object sender, MouseButtonEventArgs e)
        {
            var game = SelectedGame;
            if (game == null || !game.HasCustomRemapping) return;

            touchpadGuideOpenFor = touchpadGuideOpenFor == game.Normalized ? string.Empty : game.Normalized;
            UpdateTouchpadGuide(game);
            e.Handled = true;
        }

        private void UpdateTouchpadGuide(GameItemViewModel game)
        {
            if (PnlTouchpadGuide == null || PnlTouchpadEntries == null) return;

            PnlTouchpadEntries.Children.Clear();
            bool open = game != null && game.HasCustomRemapping && touchpadGuideOpenFor == game.Normalized;
            if (ChevronTouchpad != null) ChevronTouchpad.RenderTransform = new RotateTransform(open ? 180 : 0);
            if (!open)
            {
                PnlTouchpadGuide.Visibility = Visibility.Collapsed;
                return;
            }

            foreach (var entry in TouchpadRemapGuide.BuildEntries(game.Game.Profile))
            {
                PnlTouchpadEntries.Children.Add(BuildTouchpadEntry(entry));
            }
            PnlTouchpadGuide.Visibility = PnlTouchpadEntries.Children.Count > 0
                ? Visibility.Visible
                : Visibility.Collapsed;
        }

        private UIElement BuildTouchpadEntry(TouchpadRemapEntry entry)
        {
            var row = new StackPanel
            {
                Orientation = Orientation.Horizontal,
                Margin = new Thickness(0, 0, 0, 10),
                Background = Brushes.Transparent
            };

            var tooltip = LocalizationManager.Format(
                "Loc_TouchpadRowApex",
                LocalizationManager.Format(entry.ApexKey, (object[])entry.ApexArguments)) + Environment.NewLine +
                LocalizationManager.Format("Loc_TouchpadRowDualSense", LocalizationManager.Get(entry.DualSenseKey));
            var use = entry.UseKey != null ? LocalizationManager.Get(entry.UseKey) : entry.UseText;
            if (!string.IsNullOrEmpty(use)) tooltip += Environment.NewLine + use;
            row.ToolTip = tooltip;
            ToolTipService.SetInitialShowDelay(row, 150);

            if (entry.Hold) row.Children.Add(BuildHoldGlyph());
            for (int i = 0; i < entry.Buttons.Length; i++)
            {
                if (i > 0) row.Children.Add(BuildGuideLabel("+"));
                row.Children.Add(BuildButtonGlyph(entry.Buttons[i]));
            }

            var arrow = new System.Windows.Shapes.Path
            {
                Data = Geometry.Parse("M 1,5 L 15,5 M 10,1 L 15,5 L 10,9"),
                Width = 16,
                Height = 10,
                StrokeThickness = 1.6,
                StrokeStartLineCap = PenLineCap.Round,
                StrokeEndLineCap = PenLineCap.Round,
                StrokeLineJoin = PenLineJoin.Round,
                Margin = new Thickness(10, 0, 10, 0),
                VerticalAlignment = VerticalAlignment.Center
            };
            arrow.SetResourceReference(System.Windows.Shapes.Shape.StrokeProperty, "TextMuted");
            row.Children.Add(arrow);

            row.Children.Add(BuildTouchpadGlyph(entry.Output));
            return row;
        }

        private UIElement BuildGuideLabel(string text)
        {
            var label = new TextBlock
            {
                Text = text,
                FontSize = 12,
                Margin = new Thickness(5, 0, 5, 0),
                VerticalAlignment = VerticalAlignment.Center
            };
            label.SetResourceReference(TextBlock.ForegroundProperty, "TextMuted");
            return label;
        }

        private System.Windows.Shapes.Path BuildGlyphPath(string data, bool filled, string brushKey)
        {
            var path = new System.Windows.Shapes.Path
            {
                Data = Geometry.Parse(data),
                StrokeThickness = 1.6,
                StrokeStartLineCap = PenLineCap.Round,
                StrokeEndLineCap = PenLineCap.Round,
                StrokeLineJoin = PenLineJoin.Round
            };
            path.SetResourceReference(System.Windows.Shapes.Shape.StrokeProperty, brushKey);
            if (filled) path.SetResourceReference(System.Windows.Shapes.Shape.FillProperty, brushKey);
            return path;
        }

        private UIElement BuildFaceButton(string letter, byte r, byte g, byte b)
        {
            var color = Color.FromRgb(r, g, b);
            return new Border
            {
                Width = 26,
                Height = 26,
                CornerRadius = new CornerRadius(13),
                Background = new SolidColorBrush(Color.FromArgb(0x33, color.R, color.G, color.B)),
                Margin = new Thickness(2, 0, 2, 0),
                VerticalAlignment = VerticalAlignment.Center,
                Child = new TextBlock
                {
                    Text = letter,
                    FontSize = 12,
                    LineHeight = 12,
                    LineStackingStrategy = LineStackingStrategy.BlockLineHeight,
                    TextAlignment = TextAlignment.Center,
                    FontWeight = FontWeights.Bold,
                    Foreground = new SolidColorBrush(color),
                    HorizontalAlignment = HorizontalAlignment.Center,
                    VerticalAlignment = VerticalAlignment.Center
                }
            };
        }

        private UIElement BuildStickGlyph()
        {
            var canvas = new Canvas { Width = 36, Height = 36 };
            var cap = new Border
            {
                Width = 20,
                Height = 20,
                CornerRadius = new CornerRadius(10),
                Child = new TextBlock
                {
                    Text = "R",
                    FontSize = 12,
                    LineHeight = 12,
                    LineStackingStrategy = LineStackingStrategy.BlockLineHeight,
                    TextAlignment = TextAlignment.Center,
                    FontWeight = FontWeights.Bold,
                    Foreground = new SolidColorBrush(Color.FromRgb(0x0F, 0x13, 0x18)),
                    HorizontalAlignment = HorizontalAlignment.Center,
                    VerticalAlignment = VerticalAlignment.Center
                }
            };
            cap.SetResourceReference(Border.BackgroundProperty, "BadgeStandbyFg");
            Canvas.SetLeft(cap, 8);
            Canvas.SetTop(cap, 8);
            canvas.Children.Add(cap);
            foreach (var arrow in new[]
            {
                "M 18,0.5 L 22,5.5 L 14,5.5 Z",
                "M 18,35.5 L 22,30.5 L 14,30.5 Z",
                "M 0.5,18 L 5.5,14 L 5.5,22 Z",
                "M 35.5,18 L 30.5,14 L 30.5,22 Z"
            })
            {
                canvas.Children.Add(BuildGlyphPath(arrow, true, "TextPrimary"));
            }
            return new Viewbox
            {
                Width = 30,
                Height = 30,
                Child = canvas,
                Margin = new Thickness(2, 0, 2, 0),
                VerticalAlignment = VerticalAlignment.Center
            };
        }

        private UIElement BuildXboxGlyph(double width, double height, double scale, Action<Canvas> draw)
        {
            var canvas = new Canvas { Width = width, Height = height };
            draw(canvas);
            return new Viewbox
            {
                Width = width * scale,
                Height = height * scale,
                Child = canvas,
                Margin = new Thickness(1, 0, 1, 0),
                VerticalAlignment = VerticalAlignment.Center
            };
        }

        private System.Windows.Shapes.Path XboxPath(string data, double thickness, bool filled)
        {
            var path = new System.Windows.Shapes.Path
            {
                Data = Geometry.Parse(data),
                StrokeThickness = thickness,
                StrokeStartLineCap = PenLineCap.Flat,
                StrokeEndLineCap = PenLineCap.Flat,
                StrokeLineJoin = PenLineJoin.Miter
            };
            if (filled) path.SetResourceReference(System.Windows.Shapes.Shape.FillProperty, "TextPrimary");
            else path.SetResourceReference(System.Windows.Shapes.Shape.StrokeProperty, "TextPrimary");
            return path;
        }

        private UIElement BuildBumperGlyph(bool left)
        {
            string body = left
                ? "m8.4021 50s-2.3172 0.000001 -3.815-1.768-1.117-4.0537-1.117-4.0537l2.9524-17.711s0.49076-2.9453 2.516-5.1393 4.922-2.9184 4.922-2.9184l37.625-9.0888s2.733-0.74932 5.6239 0.22637c2.8908 0.97568 4.6108 3.2279 4.6108 3.2279l2.9909 3.7386s1.3081 1.6351 1.8684 3.7263c0.56033 2.0912 0.09896 4.6922 0.09896 4.6922l-3.482 20.89s-0.3013 1.8083-1.7 2.9932c-1.3988 1.185-3.232 1.185-3.232 1.185z"
                : "m61.598 50s2.3172 0.000001 3.815-1.768 1.117-4.0537 1.117-4.0537l-2.9524-17.711s-0.49076-2.9453-2.516-5.1393-4.922-2.9184-4.922-2.9184l-37.625-9.0888s-2.733-0.74932-5.6239 0.22637c-2.8908 0.97568-4.6108 3.2279-4.6108 3.2279l-2.9909 3.7386s-1.3081 1.6351-1.8684 3.7263-0.098956 4.6922-0.098956 4.6922l3.482 20.89s0.3013 1.8083 1.7001 2.9932c1.3987 1.185 3.232 1.185 3.232 1.185z";
            return BuildXboxGlyph(70, 52, 0.52, canvas =>
            {
                canvas.Children.Add(XboxPath(body, 3, false));
                var label = new TextBlock
                {
                    Text = left ? "LB" : "RB",
                    Width = 70,
                    TextAlignment = TextAlignment.Center,
                    FontSize = 21,
                    LineHeight = 21,
                    LineStackingStrategy = LineStackingStrategy.BlockLineHeight,
                    FontWeight = FontWeights.Bold
                };
                label.SetResourceReference(TextBlock.ForegroundProperty, "TextPrimary");
                Canvas.SetTop(label, 23);
                canvas.Children.Add(label);
            });
        }

        private UIElement BuildDpadGlyph(string pressedArm)
        {
            var canvas = new Canvas { Width = 24, Height = 24 };
            canvas.Children.Add(BuildGlyphPath("M 9,3 L 15,3 L 15,9 L 21,9 L 21,15 L 15,15 L 15,21 L 9,21 L 9,15 L 3,15 L 3,9 L 9,9 Z", false, "TextPrimary"));
            canvas.Children.Add(BuildGlyphPath(pressedArm, true, "BadgeStandbyFg"));
            foreach (System.Windows.Shapes.Path part in canvas.Children) part.StrokeThickness = 1.4;
            return new Viewbox
            {
                Width = 28,
                Height = 28,
                Child = canvas,
                Margin = new Thickness(2, 0, 2, 0),
                VerticalAlignment = VerticalAlignment.Center
            };
        }

        private UIElement BuildButtonGlyph(string token)
        {
            const string cross = "m27.5 12.5h15v15h15v15h-15v15h-15v-15h-15v-15h15z";
            switch (token)
            {
                case "View":
                    return BuildXboxGlyph(70, 70, 0.38, canvas =>
                    {
                        canvas.Children.Add(XboxPath("M 35,2.5 A 32.5,32.5 0 1 1 34.99,2.5 Z", 4.2, false));
                        canvas.Children.Add(XboxPath("M 31.25,32.5 L 51.25,32.5 L 51.25,47.5 L 31.25,47.5 Z", 3.2, false));
                        canvas.Children.Add(XboxPath("m38.75 25v-5h-20v15h5", 3.2, false));
                    });
                case "Menu":
                    return BuildXboxGlyph(70, 70, 0.38, canvas =>
                    {
                        canvas.Children.Add(XboxPath("M 35,2.5 A 32.5,32.5 0 1 1 34.99,2.5 Z", 4.2, false));
                        canvas.Children.Add(XboxPath("m17.5 35h35 M17.5 25h35 M17.5 45h35", 3.2, false));
                    });
                case "DpadUp":
                    return BuildDpadGlyph("M 9,3 L 15,3 L 15,9 L 9,9 Z");
                case "DpadRight":
                    return BuildDpadGlyph("M 15,9 L 21,9 L 21,15 L 15,15 Z");
                case "LB":
                    return BuildBumperGlyph(true);
                case "RB":
                    return BuildBumperGlyph(false);
                case "RS":
                    return BuildStickGlyph();
                case "ABXY":
                    var faces = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
                    faces.Children.Add(BuildFaceButton("A", 0x34, 0xD3, 0x99));
                    faces.Children.Add(BuildFaceButton("B", 0xF8, 0x71, 0x71));
                    faces.Children.Add(BuildFaceButton("X", 0x60, 0xA5, 0xFA));
                    faces.Children.Add(BuildFaceButton("Y", 0xFB, 0xBF, 0x24));
                    return faces;
                default:
                    return new TextBlock
                    {
                        Text = token,
                        FontSize = 12,
                        FontWeight = FontWeights.SemiBold,
                        Foreground = Brushes.White,
                        VerticalAlignment = VerticalAlignment.Center
                    };
            }
        }

        private UIElement BuildHoldGlyph()
        {
            var label = new TextBlock
            {
                Text = LocalizationManager.Get("Loc_TouchpadHoldShort"),
                FontSize = 11.5,
                FontWeight = FontWeights.SemiBold,
                Margin = new Thickness(0, 0, 8, 0),
                VerticalAlignment = VerticalAlignment.Center
            };
            label.SetResourceReference(TextBlock.ForegroundProperty, "BadgeStandbyFg");
            return label;
        }

        private UIElement BuildTouchpadGlyph(TouchpadRemapOutput output)
        {
            const string shape = "M 5,1 L 39,1 Q 43,1 42.8,5 L 41,20.5 Q 40.5,25 36,25 L 8,25 Q 3.5,25 3,20.5 L 1.2,5 Q 1,1 5,1 Z";
            var pad = new Grid { Width = 44, Height = 26, VerticalAlignment = VerticalAlignment.Center };

            var fills = new Grid { Clip = Geometry.Parse(shape) };
            Action<double> fillHalf = left =>
            {
                var fill = new Border
                {
                    Width = 22,
                    HorizontalAlignment = HorizontalAlignment.Left,
                    Margin = new Thickness(left, 0, 0, 0),
                    Opacity = 0.85
                };
                fill.SetResourceReference(Border.BackgroundProperty, "BadgeStandbyFg");
                fills.Children.Add(fill);
            };
            if (output == TouchpadRemapOutput.ClickLeft) fillHalf(0);
            if (output == TouchpadRemapOutput.ClickRight) fillHalf(22);
            pad.Children.Add(fills);

            var frame = new System.Windows.Shapes.Path
            {
                Data = Geometry.Parse(shape),
                StrokeThickness = 1.6,
                StrokeLineJoin = PenLineJoin.Round
            };
            frame.SetResourceReference(System.Windows.Shapes.Shape.StrokeProperty, "TextMuted");
            pad.Children.Add(frame);

            var divider = new Border
            {
                Width = 1,
                Margin = new Thickness(0, 5, 0, 5),
                HorizontalAlignment = HorizontalAlignment.Center,
                Opacity = 0.5
            };
            divider.SetResourceReference(Border.BackgroundProperty, "TextMuted");
            pad.Children.Add(divider);

            string geometry = null;
            switch (output)
            {
                case TouchpadRemapOutput.Click:
                    var dot = new Border
                    {
                        Width = 9,
                        Height = 9,
                        CornerRadius = new CornerRadius(5),
                        HorizontalAlignment = HorizontalAlignment.Center,
                        VerticalAlignment = VerticalAlignment.Center
                    };
                    dot.SetResourceReference(Border.BackgroundProperty, "BadgeStandbyFg");
                    pad.Children.Add(dot);
                    break;
                case TouchpadRemapOutput.SwipeLeft:
                    geometry = "M 34,13 L 10,13 M 16,7 L 10,13 L 16,19";
                    break;
                case TouchpadRemapOutput.SwipeUpDown:
                    geometry = "M 22,4 L 22,22 M 17,9 L 22,4 L 27,9 M 17,17 L 22,22 L 27,17";
                    break;
                case TouchpadRemapOutput.SwipeFlick:
                    geometry = "M 14,20 L 30,6 M 22,6 L 30,6 L 30,14";
                    break;
                case TouchpadRemapOutput.SwipeFour:
                    geometry = "M 22,4 L 22,22 M 18,8 L 22,4 L 26,8 M 18,18 L 22,22 L 26,18 " +
                               "M 9,13 L 35,13 M 13,9 L 9,13 L 13,17 M 31,9 L 35,13 L 31,17";
                    break;
            }
            if (geometry != null)
            {
                var swipe = new System.Windows.Shapes.Path
                {
                    Data = Geometry.Parse(geometry),
                    Width = 44,
                    Height = 26,
                    StrokeThickness = 1.6,
                    StrokeStartLineCap = PenLineCap.Round,
                    StrokeEndLineCap = PenLineCap.Round,
                    StrokeLineJoin = PenLineJoin.Round
                };
                swipe.SetResourceReference(System.Windows.Shapes.Shape.StrokeProperty, "BadgeStandbyFg");
                pad.Children.Add(swipe);
            }
            return pad;
        }

        private UIElement BuildManualFixEntry(ManualFixGuideEntry entry)
        {
            var panel = new StackPanel { Margin = new Thickness(0, 0, 0, 10) };
            panel.Children.Add(new TextBlock
            {
                Text = string.Join(" · ", entry.FeatureKeys.Select(key => LocalizationManager.Get(key))),
                FontSize = 12,
                FontWeight = FontWeights.SemiBold,
                Foreground = Brushes.White,
                Margin = new Thickness(0, 0, 0, 3)
            });

            if (entry.Note.Length > 0)
            {
                var note = new TextBlock
                {
                    Text = entry.Note,
                    FontSize = 11.5,
                    TextWrapping = TextWrapping.Wrap,
                    Margin = new Thickness(0, 0, 0, 4)
                };
                note.SetResourceReference(TextBlock.ForegroundProperty, "TextPrimary");
                panel.Children.Add(note);
            }

            if (entry.Tools.Length > 0)
            {
                var tools = new TextBlock
                {
                    Text = LocalizationManager.Format("Loc_ManualFixTools", string.Join(", ", entry.Tools)),
                    FontSize = 11,
                    TextWrapping = TextWrapping.Wrap,
                    Margin = new Thickness(0, 0, 0, 6)
                };
                tools.SetResourceReference(TextBlock.ForegroundProperty, "TextMuted");
                panel.Children.Add(tools);
            }

            if (entry.Links.Length > 0)
            {
                var links = new WrapPanel();
                foreach (var link in entry.Links)
                {
                    var button = new Button
                    {
                        Style = (Style)FindResource("BtnSecondary"),
                        Tag = link.Url,
                        ToolTip = link.Url,
                        Margin = new Thickness(0, 0, 6, 6),
                        Content = new TextBlock
                        {
                            Text = link.Label,
                            FontSize = 11.5,
                            MaxWidth = 220,
                            TextTrimming = TextTrimming.CharacterEllipsis
                        }
                    };
                    button.Click += OnManualFixLinkClick;
                    links.Children.Add(button);
                }
                panel.Children.Add(links);
            }

            return panel;
        }

        private void OnManualFixLinkClick(object sender, RoutedEventArgs e)
        {
            OpenManualFixUrl((sender as FrameworkElement)?.Tag as string);
        }

        private void OnManualFixOpenPageClick(object sender, RoutedEventArgs e)
        {
            var game = SelectedGame;
            if (game != null) OpenManualFixUrl(ManualFixGuide.PageUrl(game.Game));
        }

        private static void OpenManualFixUrl(string url)
        {
            if (!ManualFixGuide.IsOpenableUrl(url)) return;
            try
            {
                Process.Start(new ProcessStartInfo(url.Trim()) { UseShellExecute = true });
            }
            catch (Exception)
            {
            }
        }

        private void ToggleSelectedManualFix()
        {
            var game = SelectedGame;
            if (game == null || settings == null ||
                !GameActivationPolicy.CanToggleManualFix(game.Game, game.IsExcluded)) return;

            game.IsManualFixAllowed = !game.IsManualFixAllowed;
            settings.SetManualFixAllowed(game.Normalized, game.IsManualFixAllowed);
            settings.Save();
            UpdateDetailPane();
            monitorService?.ForceCheck();
        }

        private void ToggleCurrentGameExclusion()
        {
            var game = SelectedGame;
            if (game == null) return;

            game.IsExcluded = !game.IsExcluded;
            // Exclusion stores both aliases. Remove/add both together,
            // otherwise the title alias keeps a game excluded forever.
            settings.SetGameExcludedAliases(
                game.Normalized, game.Title, game.IsExcluded);
            settings.Save();

            UpdateDetailPane();

            if (RadExcluded?.IsChecked == true && !game.IsExcluded)
            {
                ApplyFilter();
            }
        }

        private void OnSearchTextChanged(object sender, TextChangedEventArgs e)
        {
            bool hasText = !string.IsNullOrEmpty(TxtSearch.Text);
            TxtSearchPlaceholder.Visibility = hasText ? Visibility.Collapsed : Visibility.Visible;
            BtnClearSearch.Visibility = hasText ? Visibility.Visible : Visibility.Collapsed;
            ApplyFilter();
        }

        private void OnClearSearchClick(object sender, RoutedEventArgs e)
        {
            TxtSearch.Text = string.Empty;
        }

        private void OnFilterTabChanged(object sender, RoutedEventArgs e)
        {
            ApplyFilter();
        }

        #endregion

        #region Learned Executables

        private void LoadLearnedItems()
        {
            allLearnedViewModels.Clear();
            var bindings = learningService?.GetBindings() ?? new List<LearnedExecutableBinding>();

            foreach (var b in bindings)
            {
                allLearnedViewModels.Add(new LearnedItemViewModel(b));
            }

            ApplyLearnedFilter();
            UpdateTabTitles();
        }

        private void ApplyLearnedFilter()
        {
            string query = TxtSearchLearned?.Text?.Trim()?.ToLowerInvariant() ?? "";

            var matching = allLearnedViewModels.Where(b =>
            {
                if (string.IsNullOrEmpty(query)) return true;
                return b.GameTitle.ToLowerInvariant().Contains(query) ||
                       b.Executable.ToLowerInvariant().Contains(query) ||
                       b.Path.ToLowerInvariant().Contains(query);
            }).OrderBy(b => b.GameTitle).ToList();

            filteredLearned.Clear();
            foreach (var item in matching)
            {
                filteredLearned.Add(item);
            }

            bool hasItems = filteredLearned.Count > 0;
            if (PnlLearnedEmpty != null) PnlLearnedEmpty.Visibility = hasItems ? Visibility.Collapsed : Visibility.Visible;
            if (LstLearned != null) LstLearned.Visibility = hasItems ? Visibility.Visible : Visibility.Collapsed;

            if (TxtLearnedStats != null)
            {
                TxtLearnedStats.Text = string.Format("{0} / {1}", filteredLearned.Count, allLearnedViewModels.Count);
            }
            UpdateLearnedButtons();
        }

        private void OnSearchLearnedTextChanged(object sender, TextChangedEventArgs e)
        {
            bool hasText = !string.IsNullOrEmpty(TxtSearchLearned.Text);
            TxtSearchLearnedPlaceholder.Visibility = hasText ? Visibility.Collapsed : Visibility.Visible;
            BtnClearSearchLearned.Visibility = hasText ? Visibility.Visible : Visibility.Collapsed;
            ApplyLearnedFilter();
        }

        private void OnClearSearchLearnedClick(object sender, RoutedEventArgs e)
        {
            TxtSearchLearned.Text = string.Empty;
        }

        private void UpdateLearnedButtons()
        {
            int selectedCount = allLearnedViewModels.Count(x => x.IsSelected);
            bool hasSelection = selectedCount > 0;
            if (BtnDeleteLearned != null) BtnDeleteLearned.IsEnabled = hasSelection;
            if (BtnExportLearned != null) BtnExportLearned.IsEnabled = hasSelection || allLearnedViewModels.Count > 0;
        }

        private void OnSelectAllLearnedClick(object sender, RoutedEventArgs e)
        {
            bool allSelected = allLearnedViewModels.Count > 0 && allLearnedViewModels.All(x => x.IsSelected);
            foreach (var item in allLearnedViewModels)
            {
                item.IsSelected = !allSelected;
            }
            UpdateLearnedButtons();
        }

        private void OnDeleteLearnedClick(object sender, RoutedEventArgs e)
        {
            var selected = allLearnedViewModels.Where(x => x.IsSelected).ToArray();
            if (selected.Length == 0 || learningService == null) return;

            var result = MessageBox.Show(
                this,
                LocalizationManager.Format("Loc_LearnedDeleteConfirm", selected.Length),
                LocalizationManager.Get("Loc_LearnedWindowTitle"),
                MessageBoxButton.YesNo,
                MessageBoxImage.Warning);

            if (result != MessageBoxResult.Yes) return;

            learningService.DeleteBindings(selected.Select(x => x.Path));
            LoadLearnedItems();
        }

        private void OnDeleteSingleLearnedItemClick(object sender, RoutedEventArgs e)
        {
            var btn = sender as FrameworkElement;
            var item = btn != null ? btn.DataContext as LearnedItemViewModel : null;
            if (item == null || learningService == null) return;

            var result = MessageBox.Show(
                this,
                LocalizationManager.Format("Loc_LearnedDeleteConfirm", 1),
                LocalizationManager.Get("Loc_LearnedWindowTitle"),
                MessageBoxButton.YesNo,
                MessageBoxImage.Warning);

            if (result != MessageBoxResult.Yes) return;

            learningService.DeleteBindings(new[] { item.Path });
            LoadLearnedItems();
        }

        private async void OnExportLearnedClick(object sender, RoutedEventArgs e)
        {
            if (learningService == null) return;

            var selected = allLearnedViewModels.Where(x => x.IsSelected).Select(x => x.Binding).ToArray();
            if (selected.Length == 0)
            {
                selected = allLearnedViewModels.Select(x => x.Binding).ToArray();
            }
            if (selected.Length == 0) return;

            var dialog = new SaveFileDialog
            {
                Title = LocalizationManager.Get("Loc_BtnExportLearned"),
                FileName = "apexsensebridge-learned-executables.json",
                DefaultExt = ".json",
                Filter = "JSON (*.json)|*.json"
            };

            if (dialog.ShowDialog(this) != true) return;

            BtnExportLearned.IsEnabled = false;
            string error = null;
            bool success = await Task.Run(() => learningService.ExportBindings(selected, dialog.FileName, out error));
            UpdateLearnedButtons();

            MessageBox.Show(
                this,
                success
                    ? LocalizationManager.Get("Loc_LearnedExportSuccess")
                    : LocalizationManager.Format("Loc_LearnedExportFailed", error ?? string.Empty),
                LocalizationManager.Get("Loc_LearnedWindowTitle"),
                MessageBoxButton.OK,
                success ? MessageBoxImage.Information : MessageBoxImage.Error);
        }

        #endregion

        #region Settings View


        private void UpdateSettingsView()
        {
            if (settings == null) return;
            var calibration = settings.GetControllerCalibration(lastControllerStatus);
            bool canEdit = calibration != null;
            var displayed = calibration ?? new ControllerCalibration();
            updatingEffectSettings = true;
            SliderTriggerStrength.Maximum = lastControllerStatus == "apex6" ? 200 : 100;
            SliderTriggerStrength.Value = displayed.TriggerStrengthPercent;
            SliderVibrationStrength.Value = displayed.VibrationStrengthPercent;
            SliderApex4GyroStrength.Value = displayed.GyroStrengthPercent;
            SliderApex4GyroYawStrength.Value = displayed.GyroYawStrengthPercent;
            SliderVibrationThreshold.Value = displayed.HapticThresholdPercent;
            SliderLightbarBrightness.Value = displayed.LightbarBrightnessPercent;
            ChkGripVibrations.IsChecked = displayed.EnableRumble;
            SliderTriggerStrength.IsEnabled = canEdit;
            SliderVibrationStrength.IsEnabled = canEdit;
            ChkGripVibrations.IsEnabled = canEdit;
            SliderApex4GyroStrength.IsEnabled = lastControllerStatus == "apex4";
            SliderApex4GyroYawStrength.IsEnabled = lastControllerStatus == "apex4";
            SliderVibrationThreshold.IsEnabled = canEdit && lastControllerStatus != "apex6";
            BtnResetTrigger.IsEnabled = SliderTriggerStrength.IsEnabled;
            BtnResetVibration.IsEnabled = SliderVibrationStrength.IsEnabled;
            BtnResetGyro.IsEnabled = SliderApex4GyroStrength.IsEnabled;
            BtnResetGyroYaw.IsEnabled = SliderApex4GyroYawStrength.IsEnabled;
            BtnResetThreshold.IsEnabled = SliderVibrationThreshold.IsEnabled;
            TileSettingSyncLightbar.IsEnabled = lastControllerStatus == "apex5" || lastControllerStatus == "apex6";
            // Show only what the identified model supports; keep the locked message otherwise.
            TileSettingSyncLightbar.Visibility = TileSettingSyncLightbar.IsEnabled ? Visibility.Visible : Visibility.Collapsed;
            SliderLightbarBrightness.IsEnabled = TileSettingSyncLightbar.IsEnabled;
            RowLightbarBrightness.Visibility = TileSettingSyncLightbar.IsEnabled && (displayed.SyncLightbar || settings.LightbarColor != null)
                ? Visibility.Visible : Visibility.Collapsed;
            ShowLightbarColor(SwatchLightbarColor, TxtLightbarColor, settings.LightbarColor);
            CardControllerLighting.Visibility = TileSettingSyncLightbar.Visibility;
            CardControllerMotion.Visibility = canEdit ? Visibility.Visible : Visibility.Collapsed;
            TileSettingZoneEmulation.IsEnabled = lastControllerStatus == "apex5";
            TileSettingZoneEmulation.Visibility = TileSettingZoneEmulation.IsEnabled ? Visibility.Visible : Visibility.Collapsed;
            TileSettingApex6Rate2kHz.IsEnabled = lastControllerStatus == "apex6";
            TileSettingApex6Rate2kHz.Visibility = TileSettingApex6Rate2kHz.IsEnabled ? Visibility.Visible : Visibility.Collapsed;
            PnlControllerEffects.Visibility = canEdit ? Visibility.Visible : Visibility.Collapsed;
            PnlApex4GyroSettings.Visibility = lastControllerStatus == "apex4" ? Visibility.Visible : Visibility.Collapsed;
            PnlHapticThresholdSettings.Visibility = SliderVibrationThreshold.IsEnabled ? Visibility.Visible : Visibility.Collapsed;
            TxtControllerModel.Text = !canEdit ? string.Empty
                : lastControllerStatus == "apex4" ? "Apex 4" : lastControllerStatus == "apex5" ? "Apex 5" : "Apex 6 Pro";
            TxtControllerCalibrationStatus.Visibility = canEdit ? Visibility.Collapsed : Visibility.Visible;
            UpdateEffectLabels();
            updatingEffectSettings = false;
            UpdateGameTuningPanel();

            UpdateSettingToggle(BadgeSettingAutoDetect, DotSettingAutoDetect, settings.AutoDetectGames);
            UpdateSettingToggle(BadgeSettingAdaptive, DotSettingAdaptive, settings.TriggerOnAdaptiveTriggers);
            UpdateSettingToggle(BadgeSettingHaptic, DotSettingHaptic, settings.TriggerOnHapticFeedback);
            UpdateSettingToggle(BadgeSettingNotifications, DotSettingNotifications, settings.EnableNotifications);
            UpdateSettingToggle(BadgeSettingRecentGames, DotSettingRecentGames, !settings.HideRecentGames);
            UpdateSettingToggle(BadgeSettingAutostart, DotSettingAutostart, StartupRegistrationService.IsEnabled());
            UpdateSettingToggle(BadgeSettingStartBridge, DotSettingStartBridge, settings.StartBridgeAtStartup);
            UpdateSettingToggle(BadgeSettingWaitController, DotSettingWaitController, settings.ManualBridgeWaitForever);
            UpdateSettingToggle(BadgeSettingPreReleases, DotSettingPreReleases, AcceptsPreReleases());
            UpdateSettingToggle(BadgeSettingVersionStats, DotSettingVersionStats, settings.SendVersionStats);
            UpdateSettingToggle(BadgeSettingDualBridge, DotSettingDualBridge, settings.DualBridgeEnabled);
            UpdateSettingToggle(BadgeSettingDualRumbleMirror, DotSettingDualRumbleMirror, settings.DualRumbleMirrorEnabled);
            CardControllerDual.Visibility = canEdit ? Visibility.Visible : Visibility.Collapsed;
            TileSettingDualRumbleMirror.Visibility = settings.DualBridgeEnabled ? Visibility.Visible : Visibility.Collapsed;
            UpdateSettingToggle(BadgeSettingSyncLightbar, DotSettingSyncLightbar, displayed.SyncLightbar);
            UpdateSettingToggle(BadgeSettingZoneEmulation, DotSettingZoneEmulation, settings.ZoneEmulation);
            UpdateSettingToggle(BadgeSettingApex6Rate2kHz, DotSettingApex6Rate2kHz, settings.Apex6Rate2kHz);
            UpdateStickTouchpadView();
            UpdateAudioHapticsView();
            UpdateXboxIconsView();

            if (PnlSettingCriteria != null)
            {
                PnlSettingCriteria.IsEnabled = settings.AutoDetectGames;
                PnlSettingCriteria.Opacity = settings.AutoDetectGames ? 1.0 : 0.45;
            }

            UpdateLanguageDisplay();
            UpdateAudioSettingsView();

            if (updateChecker != null && TxtVersionInfo != null)
            {
                TxtVersionInfo.Text = string.Format("ApexSenseBridge v{0}", updateChecker.GetCurrentVersion());
            }
        }

        private void UpdateEffectLabels()
        {
            if (TxtTriggerStrength == null || SliderTriggerStrength == null ||
                SliderVibrationStrength == null || SliderApex4GyroStrength == null ||
                SliderApex4GyroYawStrength == null || SliderVibrationThreshold == null ||
                SliderLightbarBrightness == null || TxtVibrationExtendedWarning == null ||
                TxtTriggerExtendedWarning == null) return;
            TxtTriggerStrength.Text = ((int)SliderTriggerStrength.Value) + " %";
            TxtLightbarBrightness.Text = ((int)SliderLightbarBrightness.Value) + " %";
            TxtVibrationStrength.Text = ((int)SliderVibrationStrength.Value) + " %";
            TxtApex4GyroStrength.Text = ((int)SliderApex4GyroStrength.Value) + " %";
            TxtApex4GyroYawStrength.Text = ((int)SliderApex4GyroYawStrength.Value) + " %";
            TxtVibrationThreshold.Text = ((int)SliderVibrationThreshold.Value) + " %";
            UpdateExtendedVibrationLook(SliderTriggerStrength, TxtTriggerStrength, TxtTriggerExtendedWarning);
            UpdateExtendedVibrationLook(SliderVibrationStrength, TxtVibrationStrength, TxtVibrationExtendedWarning);
        }

        private void OnEffectSettingChanged(object sender, RoutedPropertyChangedEventArgs<double> e)
        {
            if (updatingEffectSettings || settings == null || !IsLoaded) return;
            if ((sender == SliderTriggerStrength || sender == SliderVibrationStrength) &&
                TryInterceptExtendedVibration((Slider)sender, e, false)) return;
            lock (settings)
            {
                var calibration = settings.GetControllerCalibration(lastControllerStatus);
                if (calibration == null) return;
                // Guard handlers too (including programmatic/gamepad invocation),
                // not just visual controls. Only write the changed capability.
                if (sender == SliderTriggerStrength) calibration.TriggerStrengthPercent = (int)SliderTriggerStrength.Value;
                else if (sender == SliderVibrationStrength) calibration.VibrationStrengthPercent = (int)SliderVibrationStrength.Value;
                else if (sender == SliderApex4GyroStrength && lastControllerStatus == "apex4") calibration.GyroStrengthPercent = (int)SliderApex4GyroStrength.Value;
                else if (sender == SliderApex4GyroYawStrength && lastControllerStatus == "apex4") calibration.GyroYawStrengthPercent = (int)SliderApex4GyroYawStrength.Value;
                else if (sender == SliderVibrationThreshold && lastControllerStatus != "apex6") calibration.HapticThresholdPercent = (int)SliderVibrationThreshold.Value;
                else if (sender == SliderLightbarBrightness && (lastControllerStatus == "apex5" || lastControllerStatus == "apex6")) calibration.LightbarBrightnessPercent = (int)SliderLightbarBrightness.Value;
                else return;
            }
            settings.Save();
            if (sender == SliderTriggerStrength || sender == SliderVibrationStrength) ApplyLiveTuningToSession();
            UpdateEffectLabels();
        }

        private void OnResetEffectClick(object sender, RoutedEventArgs e)
        {
            var button = sender as Button;
            if (button == null) return;
            var defaults = new ControllerCalibration();
            Slider slider;
            double value;
            switch (button.Tag as string)
            {
                case "Trigger": slider = SliderTriggerStrength; value = defaults.TriggerStrengthPercent; break;
                case "Vibration": slider = SliderVibrationStrength; value = defaults.VibrationStrengthPercent; break;
                case "Gyro": slider = SliderApex4GyroStrength; value = defaults.GyroStrengthPercent; break;
                case "GyroYaw": slider = SliderApex4GyroYawStrength; value = defaults.GyroYawStrengthPercent; break;
                case "Threshold": slider = SliderVibrationThreshold; value = defaults.HapticThresholdPercent; break;
                default: return;
            }
            if (!slider.IsEnabled) return;
            slider.Value = value;
        }

        private void OnGripVibrationsChanged(object sender, RoutedEventArgs e)
        {
            if (settings == null || updatingEffectSettings) return;
            lock (settings)
            {
                var calibration = settings.GetControllerCalibration(lastControllerStatus);
                if (calibration == null) return;
                calibration.EnableRumble = ChkGripVibrations.IsChecked == true;
            }
            settings.Save();
            ApplyLiveTuningToSession();
            UpdateGameTuningPanel();
        }

        private void OnGripVibrationsRowClick(object sender, MouseButtonEventArgs e)
        {
            ToggleGripVibrations();
        }

        private void ToggleGripVibrations()
        {
            if (ChkGripVibrations == null || !ChkGripVibrations.IsEnabled) return;
            ChkGripVibrations.IsChecked = ChkGripVibrations.IsChecked != true;
            OnGripVibrationsChanged(ChkGripVibrations, null);
        }

        private void UpdateStickTouchpadView()
        {
            bool available = lastControllerStatus == "apex5" || lastControllerStatus == "apex6";
            string mode = TraySettings.NormalizeChoice(settings.StickTouchpadMode, TraySettings.StickTouchpadModes);
            TileStickTouchpadMode.Visibility = available ? Visibility.Visible : Visibility.Collapsed;
            TileStickTouchpadButton.Visibility = available && mode != "off" ? Visibility.Visible : Visibility.Collapsed;
            var openCombo = OpenStickTouchpadCombo();
            if (openCombo != null)
            {
                if (!available) CloseStickTouchpadCombo(openCombo, true);
                return;
            }
            FillStickTouchpadCombo(CmbStickTouchpadMode, TraySettings.StickTouchpadModes, mode,
                choice => LocalizationManager.Get("Loc_StickTouchpadMode_" + choice));
            FillStickTouchpadCombo(CmbStickTouchpadButton, TraySettings.StickTouchpadButtonsFor(lastControllerStatus),
                settings.StickTouchpadButton, choice => choice);
        }

        private bool updatingStickTouchpad;

        private void FillStickTouchpadCombo(ComboBox combo, string[] choices, string value, Func<string, string> label)
        {
            updatingStickTouchpad = true;
            try
            {
                combo.ItemsSource = choices.Select(choice => new SettingChoice { Id = choice, Label = label(choice) }).ToList();
                combo.SelectedIndex = Array.IndexOf(choices, TraySettings.NormalizeChoice(value, choices));
            }
            finally { updatingStickTouchpad = false; }
        }

        private ComboBox OpenStickTouchpadCombo()
        {
            return new[] { CmbStickTouchpadMode, CmbStickTouchpadButton }
                .FirstOrDefault(combo => combo != null && combo.IsDropDownOpen);
        }

        private bool NavigateOpenStickTouchpadCombo(int direction)
        {
            var combo = OpenStickTouchpadCombo();
            if (combo == null) return false;
            combo.SelectedIndex = Math.Max(0, Math.Min(combo.Items.Count - 1, combo.SelectedIndex + direction));
            return true;
        }

        private void CloseStickTouchpadCombo(ComboBox combo, bool cancel)
        {
            if (cancel)
            {
                var current = StickTouchpadSetting(combo);
                combo.SelectedItem = combo.Items.Cast<SettingChoice>().First(choice => choice.Id == current);
            }
            combo.IsDropDownOpen = false;
        }

        private void OnStickTouchpadSelectionChanged(object sender, SelectionChangedEventArgs e)
        {
            if (!updatingStickTouchpad && !((ComboBox)sender).IsDropDownOpen) ApplyStickTouchpadChoice((ComboBox)sender);
        }

        private void OnStickTouchpadDropDownClosed(object sender, EventArgs e)
        {
            ApplyStickTouchpadChoice((ComboBox)sender);
            Keyboard.ClearFocus();
        }

        private string StickTouchpadSetting(ComboBox combo)
        {
            return combo == CmbStickTouchpadMode
                ? TraySettings.NormalizeChoice(settings.StickTouchpadMode, TraySettings.StickTouchpadModes)
                : TraySettings.NormalizeChoice(settings.StickTouchpadButton, TraySettings.StickTouchpadButtonsFor(lastControllerStatus));
        }

        private void ApplyStickTouchpadChoice(ComboBox combo)
        {
            var selected = combo.SelectedItem as SettingChoice;
            if (settings == null || selected == null) return;
            if (selected.Id != StickTouchpadSetting(combo))
            {
                if (combo == CmbStickTouchpadMode) settings.StickTouchpadMode = selected.Id;
                else settings.StickTouchpadButton = selected.Id;
                settings.Save();
            }
            UpdateStickTouchpadView();
        }

        private bool updatingAudioHaptics;

        private void UpdateAudioHapticsView()
        {
            if (settings == null || CardAudioHaptics == null) return;
            NavSettingsSound.Visibility = lastControllerStatus == "apex6" ? Visibility.Visible : Visibility.Collapsed;
            if (NavSettingsSound.Visibility != Visibility.Visible && NavSettingsSound.IsChecked == true) UpdateSettingsPage();
            settingsRow0 = Math.Max(0, Array.FindIndex(GetSettingsCol0Items(), item => ((RadioButton)item).IsChecked == true));
            settings.NormalizeAudioHaptics();
            updatingAudioHaptics = true;
            try
            {
                ChkAudioHaptics.IsChecked = settings.AudioHapticsEnabled;
                ChkAudioHapticsKeepVibration.IsChecked = settings.AudioHapticsKeepGameVibration;
                SliderAudioHapticsStrength.Value = settings.AudioHapticsStrengthPercent;
                SliderAudioHapticsDelay.Value = settings.AudioHapticsDelayMs;

            }
            finally { updatingAudioHaptics = false; }
            UpdateAudioHapticsLabels();
            UpdateAudioHapticsStatus();
        }

        private void UpdateAudioHapticsLabels()
        {
            TxtAudioHapticsStrength.Text = ((int)SliderAudioHapticsStrength.Value) + " %";
            TxtAudioHapticsDelay.Text = LocalizationManager.Format("Loc_AudioHapticsMilliseconds", (int)SliderAudioHapticsDelay.Value);
            PnlAudioHapticsOptions.Visibility = settings.AudioHapticsEnabled ? Visibility.Visible : Visibility.Collapsed;
        }

        private void UpdateAudioHapticsStatus()
        {
            if (settings == null || CardAudioHaptics == null) return;
            if (audioHapticsTest != null && audioHapticsTest.Running) audioHapticsTestError = audioHapticsTest.Poll(settings);
            UpdateAudioHapticsTest();
            if (currentTabIndex != 3 || NavSettingsSound.IsChecked != true) return;
            var session = sessionManager != null && sessionManager.IsSessionActive ? sessionManager.ReadLiveState() : null;
            var game = session != null ? sessionManager.AudioHapticsGameTitle : null;
            var calibration = settings.GetControllerCalibration("apex6");
            var key = AudioHapticsText.StatusKey(settings.IsAudioHapticsEnabled(game),
                calibration == null || calibration.EnableRumble, session);
            TxtAudioHapticsStatus.Visibility = key != null ? Visibility.Visible : Visibility.Collapsed;
            if (key != null) TxtAudioHapticsStatus.Text = LocalizationManager.Get(key);
        }

        private AudioHapticsTest audioHapticsTest;
        private string audioHapticsTestError;

        private void OnTestAudioHapticsClick(object sender, RoutedEventArgs e)
        {
            ToggleAudioHapticsTest();
        }

        private void ToggleAudioHapticsTest()
        {
            if (settings == null || !BtnTestAudioHaptics.IsEnabled) return;
            if (audioHapticsTest != null && audioHapticsTest.Running)
            {
                StopAudioHapticsTest();
                return;
            }
            if (audioHapticsTest == null) audioHapticsTest = new AudioHapticsTest(sessionManager);
            audioHapticsTestError = audioHapticsTest.Start(settings);
            UpdateAudioHapticsTest();
        }

        private void StopAudioHapticsTest()
        {
            audioHapticsTestError = null;
            if (audioHapticsTest == null || !audioHapticsTest.Running) return;
            audioHapticsTest.Stop(settings);
            UpdateAudioHapticsTest();
        }

        private void UpdateAudioHapticsTest()
        {
            bool running = audioHapticsTest != null && audioHapticsTest.Running;
            var calibration = settings.GetControllerCalibration("apex6");
            BtnTestAudioHaptics.IsEnabled = calibration == null || calibration.EnableRumble;
            TxtTestAudioHaptics.Text = LocalizationManager.Get(running ? "Loc_AudioHapticsTestStop" : "Loc_BtnTestController");
            var message = running ? "Loc_AudioHapticsTestRunning" : audioHapticsTestError;
            TxtAudioHapticsTest.Visibility = message != null ? Visibility.Visible : Visibility.Collapsed;
            if (message != null) TxtAudioHapticsTest.Text = LocalizationManager.Get(message);
        }

        private void SaveAudioHaptics()
        {
            settings.NormalizeAudioHaptics();
            settings.Save();
            if (audioHapticsTest != null) audioHapticsTest.Update(settings);
            ApplyLiveTuningToSession();
            UpdateAudioHapticsStatus();
        }

        private void OnAudioHapticsSwitchChanged(object sender, RoutedEventArgs e)
        {
            if (settings == null || updatingAudioHaptics) return;
            settings.AudioHapticsEnabled = ChkAudioHaptics.IsChecked == true;
            settings.AudioHapticsKeepGameVibration = ChkAudioHapticsKeepVibration.IsChecked == true;
            if (!settings.AudioHapticsEnabled) StopAudioHapticsTest();
            SaveAudioHaptics();
            UpdateAudioHapticsLabels();
            UpdateGameTuningPanel();
            UpdateGameLaunches();
        }

        private void OnAudioHapticsRowClick(object sender, MouseButtonEventArgs e)
        {
            ChkAudioHaptics.IsChecked = ChkAudioHaptics.IsChecked != true;
            OnAudioHapticsSwitchChanged(ChkAudioHaptics, null);
        }

        private void OnAudioHapticsKeepVibrationRowClick(object sender, MouseButtonEventArgs e)
        {
            ChkAudioHapticsKeepVibration.IsChecked = ChkAudioHapticsKeepVibration.IsChecked != true;
            OnAudioHapticsSwitchChanged(ChkAudioHapticsKeepVibration, null);
        }

        private void OnAudioHapticsSliderChanged(object sender, RoutedPropertyChangedEventArgs<double> e)
        {
            if (updatingAudioHaptics || settings == null || !IsLoaded) return;
            settings.AudioHapticsStrengthPercent = (int)SliderAudioHapticsStrength.Value;
            settings.AudioHapticsDelayMs = (int)SliderAudioHapticsDelay.Value;

            SaveAudioHaptics();
            UpdateAudioHapticsLabels();
        }

        private void OnResetAudioHapticsClick(object sender, RoutedEventArgs e)
        {
            if (sender == BtnResetAudioHapticsStrength) SliderAudioHapticsStrength.Value = 100;
            else if (sender == BtnResetAudioHapticsDelay) SliderAudioHapticsDelay.Value = TraySettings.AudioHapticsDefaultDelayMs;

        }

        private void UpdateGameAudioHaptics(GameItemViewModel game)
        {
            RowGameAudioHaptics.Visibility = lastControllerStatus == "apex6" ? Visibility.Visible : Visibility.Collapsed;
            TxtGameAudioHaptics.Text = LocalizationManager.Get(AudioHapticsText.GameChoiceKey(
                settings.GetGameAudioHaptics(game.Normalized), settings.IsAudioHapticsDefault(game.Normalized)));
        }

        private void OnGameAudioHapticsClick(object sender, MouseButtonEventArgs e)
        {
            var game = SelectedGame;
            if (game == null || settings == null) return;
            settings.SetGameAudioHaptics(game.Normalized, game.Title,
                AudioHapticsText.NextGameChoice(settings.GetGameAudioHaptics(game.Normalized)));
            settings.Save();
            ApplyLiveTuningToSession();
            UpdateGameAudioHaptics(game);
        }

        private void OnGamePadClick(object sender, MouseButtonEventArgs e)
        {
            var game = SelectedGame;
            if (game == null || settings == null || !game.IsCustom) return;
            settings.SetGameXboxPad(game.Normalized, game.Title, !settings.UsesXboxPad(game.Normalized));
            settings.Save();
            UpdateGameTuningPanel();
        }

        private void UpdateAudioSettingsView()
        {
            if (settings == null) return;
            updatingAudioSettings = true;
            try
            {
                if (ChkSpeakerAudioRouting != null)
                    ChkSpeakerAudioRouting.IsChecked = settings.SpeakerAudioRoutingEnabled;
                if (ChkMicrophoneAudioRouting != null)
                    ChkMicrophoneAudioRouting.IsChecked = settings.MicrophoneAudioRoutingEnabled;
                if (SliderAudioGain != null)
                    SliderAudioGain.Value = Math.Max(0, Math.Min(200, settings.SpeakerAudioGainPercent));
                SelectAudioDeviceOption(CmbAudioOutputDevice, settings.SpeakerAudioOutputDeviceId);
                SelectAudioDeviceOption(CmbMicrophoneDevice, settings.MicrophoneAudioDeviceId);
            }
            finally
            {
                updatingAudioSettings = false;
            }
            UpdateAudioGainLabel();
            UpdateAudioRoutingStatus();
        }

        private void PopulateAudioDeviceCombos()
        {
            if (CmbAudioOutputDevice == null || CmbMicrophoneDevice == null) return;
            updatingAudioSettings = true;
            try
            {
                var outputDeviceId = settings != null ? settings.SpeakerAudioOutputDeviceId : null;
                CmbAudioOutputDevice.ItemsSource = BuildAudioDeviceOptions(audioPlaybackDevices, outputDeviceId);
                SelectAudioDeviceOption(CmbAudioOutputDevice, outputDeviceId);
                var microphoneDeviceId = settings != null ? settings.MicrophoneAudioDeviceId : null;
                CmbMicrophoneDevice.ItemsSource = BuildAudioDeviceOptions(audioRecordingDevices, microphoneDeviceId);
                SelectAudioDeviceOption(CmbMicrophoneDevice, microphoneDeviceId);
            }
            finally
            {
                updatingAudioSettings = false;
            }
            UpdateAudioRoutingStatus();
        }

        private static List<AudioDeviceOption> BuildAudioDeviceOptions(
            List<AudioDeviceEntry> devices, string savedDeviceId)
        {
            var options = new List<AudioDeviceOption>
            {
                new AudioDeviceOption
                {
                    Id = string.Empty,
                    Label = LocalizationManager.Get("Loc_AudioFollowDefault")
                }
            };
            var saved = (savedDeviceId ?? string.Empty).Trim();
            bool savedFound = saved.Length == 0;
            foreach (var device in devices ?? new List<AudioDeviceEntry>())
            {
                options.Add(new AudioDeviceOption { Id = device.Id, Label = device.Name });
                if (string.Equals(device.Id, saved, StringComparison.OrdinalIgnoreCase))
                    savedFound = true;
            }
            if (!savedFound)
            {
                options.Add(new AudioDeviceOption
                {
                    Id = saved,
                    Label = LocalizationManager.Get("Loc_AudioDeviceUnavailable")
                });
            }
            return options;
        }

        private static void SelectAudioDeviceOption(ComboBox combo, string deviceId)
        {
            if (combo == null || combo.Items.Count == 0) return;
            var wanted = (deviceId ?? string.Empty).Trim();
            foreach (var item in combo.Items)
            {
                var option = item as AudioDeviceOption;
                if (option != null &&
                    string.Equals((option.Id ?? string.Empty).Trim(), wanted,
                                  StringComparison.OrdinalIgnoreCase))
                {
                    combo.SelectedItem = item;
                    return;
                }
            }
            combo.SelectedIndex = 0;
        }

        private async Task RefreshAudioDevicesAsync()
        {
            if (audioDevicesLoading) return;
            audioDevicesLoading = true;
            UpdateAudioDeviceRefreshButtons();
            try
            {
                var snapshot = await AudioDeviceService.LoadAsync();
                if (snapshot == null) return;
                if (string.IsNullOrEmpty(snapshot.Error))
                {
                    audioPlaybackDevices.Clear();
                    audioPlaybackDevices.AddRange(snapshot.Playback);
                    audioRecordingDevices.Clear();
                    audioRecordingDevices.AddRange(snapshot.Recording);
                    audioDevicesError = null;
                }
                else
                {
                    audioDevicesError = snapshot.Error;
                }
                if (!IsLoaded) return;
                PopulateAudioDeviceCombos();
                UpdateAudioSettingsView();
            }
            catch (Exception exception)
            {
                audioDevicesError = exception.Message;
                if (IsLoaded) UpdateAudioRoutingStatus();
            }
            finally
            {
                audioDevicesLoading = false;
                UpdateAudioDeviceRefreshButtons();
            }
        }

        private void UpdateAudioDeviceRefreshButtons()
        {
            if (BtnRefreshAudioDevices != null) BtnRefreshAudioDevices.IsEnabled = !audioDevicesLoading;
            if (BtnRefreshMicrophoneDevices != null) BtnRefreshMicrophoneDevices.IsEnabled = !audioDevicesLoading;
        }

        private void UpdateAudioGainLabel()
        {
            if (TxtAudioGain == null || SliderAudioGain == null) return;
            TxtAudioGain.Text = string.Format(CultureInfo.InvariantCulture, "x{0:0.00}",
                                              SliderAudioGain.Value / 100.0);
        }

        private void UpdateAudioRoutingStatus()
        {
            if (TxtAudioRoutingStatus == null || settings == null) return;
            string key;
            if (!settings.SpeakerAudioRoutingEnabled && !settings.MicrophoneAudioRoutingEnabled)
                key = "Loc_AudioRoutingStopped";
            else if (!string.IsNullOrEmpty(audioDevicesError))
                key = "Loc_AudioDevicesFailed";
            else
                key = "Loc_AudioRoutingNextSession";
            RowAudioOutput.Visibility = RowAudioGain.Visibility = settings.SpeakerAudioRoutingEnabled
                ? Visibility.Visible : Visibility.Collapsed;
            RowMicrophoneDevice.Visibility = settings.MicrophoneAudioRoutingEnabled ? Visibility.Visible : Visibility.Collapsed;
            TxtAudioRoutingStatus.Visibility = settings.SpeakerAudioRoutingEnabled || settings.MicrophoneAudioRoutingEnabled
                ? Visibility.Visible : Visibility.Collapsed;
            TxtAudioRoutingStatus.Text = LocalizationManager.Get(key);
            TxtAudioRoutingStatus.ToolTip = string.IsNullOrEmpty(audioDevicesError)
                ? null : SessionErrorMessage.Localize(audioDevicesError);
        }

        private void OnSpeakerAudioRoutingRowClick(object sender, MouseButtonEventArgs e)
        {
            ToggleSpeakerAudioRouting();
        }

        private void ToggleSpeakerAudioRouting()
        {
            if (ChkSpeakerAudioRouting == null || !ChkSpeakerAudioRouting.IsEnabled) return;
            ChkSpeakerAudioRouting.IsChecked = ChkSpeakerAudioRouting.IsChecked != true;
            OnSpeakerAudioRoutingChanged(ChkSpeakerAudioRouting, null);
        }

        private void OnSpeakerAudioRoutingChanged(object sender, RoutedEventArgs e)
        {
            if (settings == null || updatingAudioSettings) return;
            settings.SpeakerAudioRoutingEnabled = ChkSpeakerAudioRouting != null &&
                                                  ChkSpeakerAudioRouting.IsChecked == true;
            settings.Save();
            UpdateAudioRoutingStatus();
        }

        private void OnMicrophoneAudioRoutingRowClick(object sender, MouseButtonEventArgs e)
        {
            ToggleMicrophoneAudioRouting();
        }

        private void ToggleMicrophoneAudioRouting()
        {
            if (ChkMicrophoneAudioRouting == null || !ChkMicrophoneAudioRouting.IsEnabled) return;
            ChkMicrophoneAudioRouting.IsChecked = ChkMicrophoneAudioRouting.IsChecked != true;
            OnMicrophoneAudioRoutingChanged(ChkMicrophoneAudioRouting, null);
        }

        private void OnMicrophoneAudioRoutingChanged(object sender, RoutedEventArgs e)
        {
            if (settings == null || updatingAudioSettings) return;
            settings.MicrophoneAudioRoutingEnabled = ChkMicrophoneAudioRouting != null &&
                                                     ChkMicrophoneAudioRouting.IsChecked == true;
            settings.Save();
            UpdateAudioRoutingStatus();
        }

        private void OnAudioOutputDeviceChanged(object sender, SelectionChangedEventArgs e)
        {
            if (settings == null || updatingAudioSettings) return;
            var selected = CmbAudioOutputDevice != null
                ? CmbAudioOutputDevice.SelectedItem as AudioDeviceOption : null;
            if (selected == null) return;
            var id = selected.Id ?? string.Empty;
            if (!string.Equals(settings.SpeakerAudioOutputDeviceId ?? string.Empty, id,
                               StringComparison.OrdinalIgnoreCase))
            {
                settings.SpeakerAudioOutputDeviceId = id;
                settings.Save();
            }
            UpdateAudioRoutingStatus();
        }

        private void OnMicrophoneDeviceChanged(object sender, SelectionChangedEventArgs e)
        {
            if (settings == null || updatingAudioSettings) return;
            var selected = CmbMicrophoneDevice != null
                ? CmbMicrophoneDevice.SelectedItem as AudioDeviceOption : null;
            if (selected == null) return;
            var id = selected.Id ?? string.Empty;
            if (!string.Equals(settings.MicrophoneAudioDeviceId ?? string.Empty, id,
                               StringComparison.OrdinalIgnoreCase))
            {
                settings.MicrophoneAudioDeviceId = id;
                settings.Save();
            }
            UpdateAudioRoutingStatus();
        }

        private void OnAudioGainChanged(object sender, RoutedPropertyChangedEventArgs<double> e)
        {
            if (updatingAudioSettings || settings == null || SliderAudioGain == null) return;
            settings.SpeakerAudioGainPercent =
                Math.Max(0, Math.Min(200, (int)Math.Round(SliderAudioGain.Value)));
            settings.Save();
            UpdateAudioGainLabel();
        }

        private async void OnRefreshAudioDevicesClick(object sender, RoutedEventArgs e)
        {
            await RefreshAudioDevicesAsync();
        }

        private void UpdateLanguageDisplay()
        {
            if (TxtCurrentLanguage != null)
            {
                TxtCurrentLanguage.Text = LanguageCatalog.GetNativeName(LocalizationManager.CurrentLanguage);
            }
        }

        private void OnLanguagePickerClick(object sender, MouseButtonEventArgs e)
        {
            OpenLanguagePicker();
        }

        private void OpenLanguagePicker()
        {
            gamepadNav?.Stop();
            try
            {
                var picker = new LanguagePickerWindow(LocalizationManager.CurrentLanguage) { Owner = this };
                if (picker.ShowDialog() == true && !string.IsNullOrWhiteSpace(picker.SelectedLanguage))
                    SwitchLanguage(picker.SelectedLanguage);
            }
            finally { gamepadNav?.Start(); }
        }

        private void OnLearnedItemClicked(object sender, MouseButtonEventArgs e)
        {
            var element = sender as FrameworkElement;
            var item = element != null ? element.DataContext as LearnedItemViewModel : null;
            if (item != null)
            {
                int index = filteredLearned.IndexOf(item);
                if (index >= 0) SetLearnedNav(index);
                item.IsSelected = !item.IsSelected;
                UpdateLearnedButtons();
            }
        }

        private void UpdateSettingToggle(Border badge, Ellipse dot, bool isChecked)
        {
            if (badge == null || dot == null) return;
            badge.Background = isChecked ? (Brush)FindResource("PlayStationBlue") : (Brush)FindResource("ControlBackground");
            dot.HorizontalAlignment = isChecked ? HorizontalAlignment.Right : HorizontalAlignment.Left;
            dot.Margin = isChecked ? new Thickness(0, 0, 4, 0) : new Thickness(4, 0, 0, 0);
            dot.Fill = isChecked ? Brushes.White : (Brush)FindResource("TextMuted");
        }

        private void OnSettingAutoDetectToggled(object sender, MouseButtonEventArgs e)
        {
            if (settings == null) return;
            settings.AutoDetectGames = !settings.AutoDetectGames;
            settings.Save();
            UpdateSettingsView();
            if (settings.AutoDetectGames)
            {
                monitorService?.ForceCheck();
            }
            else if (sessionManager != null && sessionManager.IsSessionActive && settings.ForcedProfile == "none")
            {
                sessionManager.StopSession("Auto-detect disabled");
            }
            UpdateDashboardStatus();
        }

        private void OnSettingAdaptiveToggled(object sender, MouseButtonEventArgs e)
        {
            if (settings == null || !settings.AutoDetectGames) return;
            settings.TriggerOnAdaptiveTriggers = !settings.TriggerOnAdaptiveTriggers;
            settings.Save();
            UpdateSettingsView();
            monitorService?.ForceCheck();
        }

        private void OnSettingHapticToggled(object sender, MouseButtonEventArgs e)
        {
            if (settings == null || !settings.AutoDetectGames) return;
            settings.TriggerOnHapticFeedback = !settings.TriggerOnHapticFeedback;
            settings.Save();
            UpdateSettingsView();
            monitorService?.ForceCheck();
        }

        private void OnSettingNotificationsToggled(object sender, MouseButtonEventArgs e)
        {
            if (settings == null) return;
            settings.EnableNotifications = !settings.EnableNotifications;
            settings.Save();
            UpdateSettingsView();
        }

        private void OnSettingRecentGamesToggled(object sender, MouseButtonEventArgs e)
        {
            if (settings == null) return;
            settings.HideRecentGames = !settings.HideRecentGames;
            settings.Save();
            RebuildDashboardShelf(allGameViewModels.Min(game => game.AddedAt));
            if (settings.HideRecentGames) CoverCacheService.ClearMemoryCache();
            UpdateSettingsView();
        }

        private void OnSettingAutostartToggled(object sender, MouseButtonEventArgs e)
        {
            bool wanted = !StartupRegistrationService.IsEnabled();
            string error;
            if (!StartupRegistrationService.TrySetEnabled(wanted, out error))
            {
                MessageBox.Show(this,
                    LocalizationManager.Format("Loc_AutostartError", error ?? string.Empty),
                    LocalizationManager.Get("Loc_AutostartTitle"),
                    MessageBoxButton.OK, MessageBoxImage.Warning);
                return;
            }
            UpdateSettingsView();
        }

        private void OnSettingStartBridgeToggled(object sender, MouseButtonEventArgs e)
        {
            if (settings == null) return;
            settings.StartBridgeAtStartup = !settings.StartBridgeAtStartup;
            settings.Save();
            UpdateSettingsView();
        }

        private void OnSettingWaitControllerToggled(object sender, MouseButtonEventArgs e)
        {
            if (settings == null) return;
            var app = Application.Current as App;
            bool waiting = app != null && app.IsBridgePending;
            settings.ManualBridgeWaitForever = !settings.ManualBridgeWaitForever;
            settings.Save();
            if (waiting && !settings.ManualBridgeWaitForever && settings.ForcedProfile == "standard") ToggleManualBridge();
            UpdateSettingsView();
        }

        private static bool IsWaitingForController()
        {
            var app = Application.Current as App;
            return app != null && app.IsWaitingForController;
        }

        private bool AcceptsPreReleases()
        {
            return settings.AcceptsPreReleases(updateChecker != null ? updateChecker.GetCurrentVersion() : null);
        }

        private async void OnSettingPreReleasesToggled(object sender, MouseButtonEventArgs e)
        {
            if (settings == null) return;
            settings.ReceivePreReleases = !AcceptsPreReleases();
            settings.Save();
            UpdateSettingsView();
            if (settings.ReceivePreReleases == true && updateChecker != null) await updateChecker.CheckForUpdatesAsync(true);
        }

        private void OnSettingVersionStatsToggled(object sender, MouseButtonEventArgs e)
        {
            if (settings == null) return;
            settings.SetSendVersionStats(!settings.SendVersionStats);
            settings.Save();
            UpdateSettingsView();
        }

        private void OnSettingDualBridgeToggled(object sender, MouseButtonEventArgs e)
        {
            if (settings == null) return;
            settings.DualBridgeEnabled = !settings.DualBridgeEnabled;
            settings.Save();
            UpdateSettingsView();
        }

        private void OnSettingDualRumbleMirrorToggled(object sender, MouseButtonEventArgs e)
        {
            if (settings == null) return;
            settings.DualRumbleMirrorEnabled = !settings.DualRumbleMirrorEnabled;
            settings.Save();
            UpdateSettingsView();
        }

        private void OnSettingSyncLightbarToggled(object sender, MouseButtonEventArgs e)
        {
            if (settings == null || (lastControllerStatus != "apex5" && lastControllerStatus != "apex6")) return;
            lock (settings)
            {
                var calibration = settings.GetControllerCalibration(lastControllerStatus);
                calibration.SyncLightbar = !calibration.SyncLightbar;
            }
            settings.Save();
            UpdateSettingsView();
        }

        private void OnSettingZoneEmulationToggled(object sender, MouseButtonEventArgs e)
        {
            if (settings == null || lastControllerStatus != "apex5") return;
            lock (settings)
            {
                settings.ZoneEmulation = !settings.ZoneEmulation;
            }
            settings.Save();
            UpdateSettingsView();
        }

        #region Xbox button icons (experimental)

        // The row whose keys are chosen at the moment: the next combination on the keyboard is taken.
        private FrameworkElement choosingKeysFor;

        private void UpdateXboxIconsView()
        {
            CardExperimental.Visibility = XboxIconFinder.IsAvailable ? Visibility.Visible : Visibility.Collapsed;
            PnlXboxIconsKeys.Visibility = settings.XboxIcons ? Visibility.Visible : Visibility.Collapsed;
            UpdateSettingToggle(BadgeSettingXboxIcons, DotSettingXboxIcons, settings.XboxIcons);
            ShowKeys(TxtXboxIconsSearchKeys, settings.XboxIconsSearchKeys.ToString(), choosingKeysFor == TileXboxIconsSearchKeys);
            ShowKeys(TxtXboxIconsOriginalKeys, settings.XboxIconsOriginalKeys.ToString(), choosingKeysFor == TileXboxIconsOriginalKeys);
        }

        private void ShowKeys(TextBlock label, string keys, bool choosing)
        {
            label.Text = choosing ? LocalizationManager.Get("Loc_XboxIconsKeysPress") : keys;
            label.Opacity = choosing ? 0.65 : 1.0;
        }

        private void OnSettingXboxIconsToggled(object sender, MouseButtonEventArgs e)
        {
            if (settings == null) return;
            lock (settings)
            {
                settings.XboxIcons = !settings.XboxIcons;
            }
            settings.Save();
            XboxIconFinder.SaveSettings(settings, LocalizationManager.CurrentLanguage);
            UpdateXboxIconsView();
        }

        private void OnXboxIconsKeysClick(object sender, MouseButtonEventArgs e)
        {
            if (settings == null) return;
            choosingKeysFor = sender as FrameworkElement;
            UpdateXboxIconsView();
        }

        private bool StopChoosingKeys()
        {
            if (choosingKeysFor == null) return false;
            choosingKeysFor = null;
            UpdateXboxIconsView();
            return true;
        }

        private void ChooseKeys(Key key)
        {
            if (key == Key.Escape)
            {
                StopChoosingKeys();
                return;
            }
            bool forSearch = choosingKeysFor == TileXboxIconsSearchKeys;
            var label = forSearch ? TxtXboxIconsSearchKeys : TxtXboxIconsOriginalKeys;
            var modifiers = Keyboard.Modifiers;
            var chosen = new KeyCombination
            {
                Key = KeyInterop.VirtualKeyFromKey(key),
                Ctrl = (modifiers & ModifierKeys.Control) != 0,
                Shift = (modifiers & ModifierKeys.Shift) != 0,
                Alt = (modifiers & ModifierKeys.Alt) != 0
            };
            if (key == Key.LeftCtrl || key == Key.RightCtrl || key == Key.LeftShift || key == Key.RightShift ||
                key == Key.LeftAlt || key == Key.RightAlt)
            {
                label.Text = chosen.ToString();
                return;
            }
            if (!chosen.IsUsable)
            {
                label.Text = LocalizationManager.Get("Loc_XboxIconsKeysNeed");
                return;
            }
            if (chosen.SameAs(forSearch ? settings.XboxIconsOriginalKeys : settings.XboxIconsSearchKeys))
            {
                label.Text = LocalizationManager.Get("Loc_XboxIconsKeysTaken");
                return;
            }
            lock (settings)
            {
                if (forSearch) settings.XboxIconsSearchKeys = chosen;
                else settings.XboxIconsOriginalKeys = chosen;
            }
            settings.Save();
            XboxIconFinder.SaveSettings(settings, LocalizationManager.CurrentLanguage);
            StopChoosingKeys();
        }

        #endregion

        private void OnSettingApex6Rate2kHzToggled(object sender, MouseButtonEventArgs e)
        {
            if (settings == null || lastControllerStatus != "apex6") return;
            lock (settings)
            {
                settings.Apex6Rate2kHz = !settings.Apex6Rate2kHz;
            }
            settings.Save();
            UpdateSettingsView();
        }

        private void OnSettingLanguageEnChecked(object sender, RoutedEventArgs e)
        {
            SwitchLanguage(LocalizationManager.LangEnglish);
        }

        private void OnSettingLanguageFrChecked(object sender, RoutedEventArgs e)
        {
            SwitchLanguage(LocalizationManager.LangFrench);
        }

        private void OnSettingLanguageEsChecked(object sender, RoutedEventArgs e)
        {
            SwitchLanguage(LocalizationManager.LangSpanish);
        }

        private void OnSettingLanguageZhChecked(object sender, RoutedEventArgs e)
        {
            SwitchLanguage(LocalizationManager.LangChinese);
        }

        private void SwitchLanguage(string lang)
        {
            if (settings != null)
            {
                settings.Language = lang;
                settings.Save();
            }
            LocalizationManager.SetLanguage(lang);
            UpdateLanguageDisplay();
            UpdateControllerStatus(lastControllerStatus);
        }

        private void OnOpenControllerTestClick(object sender, RoutedEventArgs e)
        {
            var win = new ControllerTestWindow(settings);
            win.Owner = this;
            win.ShowDialog();
        }

        #region First-run support callout

        private System.Windows.Threading.DispatcherTimer supportHintTimer;

        private void ScheduleSupportHint()
        {
            if (settings == null || settings.SupportHintShown || SupportHintLayer == null) return;
            supportHintTimer = new System.Windows.Threading.DispatcherTimer { Interval = TimeSpan.FromSeconds(1.2) };
            supportHintTimer.Tick += (s, e) =>
            {
                supportHintTimer.Stop();
                ShowSupportHint();
            };
            supportHintTimer.Start();
        }

        private void ShowSupportHint()
        {
            if (!IsLoaded || SupportHintLayer == null || BtnSupportKofi == null) return;
            var host = SupportHintLayer.Parent as FrameworkElement;
            if (host == null) return;

            // Anchor under the support pill: right edges aligned, arrow under the pill centre.
            Point origin = BtnSupportKofi.TranslatePoint(new Point(0, 0), host);
            double right = host.ActualWidth - (origin.X + BtnSupportKofi.ActualWidth);
            SupportHintLayer.Margin = new Thickness(0, origin.Y + BtnSupportKofi.ActualHeight + 4, Math.Max(0, right), 0);
            SupportHintArrow.Margin = new Thickness(0, 0, Math.Max(12, BtnSupportKofi.ActualWidth / 2 - 10), 0);

            SupportHintLayer.Visibility = Visibility.Visible;
            var ease = new System.Windows.Media.Animation.CubicEase { EasingMode = System.Windows.Media.Animation.EasingMode.EaseOut };
            SupportHintLayer.BeginAnimation(OpacityProperty, new System.Windows.Media.Animation.DoubleAnimation(0, 1, TimeSpan.FromMilliseconds(260)) { EasingFunction = ease });
            SupportHintSlide.BeginAnimation(TranslateTransform.YProperty, new System.Windows.Media.Animation.DoubleAnimation(-10, 0, TimeSpan.FromMilliseconds(260)) { EasingFunction = ease });

            // Recorded as soon as it is shown: the callout never comes back, even after a crash.
            settings.SupportHintShown = true;
            settings.Save();

            supportHintTimer = new System.Windows.Threading.DispatcherTimer { Interval = TimeSpan.FromSeconds(20) };
            supportHintTimer.Tick += (s, e) =>
            {
                supportHintTimer.Stop();
                HideSupportHint();
            };
            supportHintTimer.Start();
        }

        /// <summary>Hides the callout if it is open. Returns true when something was dismissed.</summary>
        private bool HideSupportHint()
        {
            if (SupportHintLayer == null || SupportHintLayer.Visibility != Visibility.Visible) return false;
            if (supportHintTimer != null) supportHintTimer.Stop();
            var fade = new System.Windows.Media.Animation.DoubleAnimation(1, 0, TimeSpan.FromMilliseconds(180));
            fade.Completed += (s, e) =>
            {
                SupportHintLayer.Visibility = Visibility.Collapsed;
                SupportHintLayer.BeginAnimation(OpacityProperty, null);
            };
            SupportHintLayer.BeginAnimation(OpacityProperty, fade);
            return true;
        }

        private void OnSupportHintLaterClick(object sender, RoutedEventArgs e)
        {
            HideSupportHint();
        }

        private void OnSupportHintSupportClick(object sender, RoutedEventArgs e)
        {
            OnSupportKofiClick(sender, e); // also dismisses the callout
        }

        #endregion

        private void OnSupportKofiClick(object sender, RoutedEventArgs e)
        {
            HideSupportHint();
            try
            {
                Process.Start(new ProcessStartInfo("https://ko-fi.com/reynarts97")
                {
                    UseShellExecute = true
                });
            }
            catch
            {
                MessageBox.Show(
                    this,
                    LocalizationManager.Get("Loc_ExternalLinkOpenFailed"),
                    LocalizationManager.Get("Loc_AppName"),
                    MessageBoxButton.OK,
                    MessageBoxImage.Warning);
            }
        }

        private void OnReportBugClick(object sender, RoutedEventArgs e)
        {
            gamepadNav?.Stop();
            try
            {
                var chooser = new ReportChooserWindow { Owner = this };
                if (chooser.ShowDialog() != true) return;

                if (chooser.SelectedChoice == ReportChoice.Logs)
                {
                    ExportLogs();
                    return;
                }

                var win = new BugReportWindow(settings, sessionManager, lastControllerStatus, chooser.SelectedChoice)
                {
                    Owner = this
                };
                win.ShowDialog();
            }
            finally
            {
                gamepadNav?.Start();
            }
        }

        private void ExportLogs()
        {
            string reportId = DiagnosticReportService.NewReportId();
            var dialog = new Microsoft.Win32.SaveFileDialog
            {
                Title = LocalizationManager.Get("Loc_BtnExportLogs"),
                Filter = "ZIP (*.zip)|*.zip",
                DefaultExt = ".zip",
                FileName = DiagnosticReportService.SuggestedBundleName(reportId)
            };
            try
            {
                if (dialog.ShowDialog(this) != true) return;
                string report = DiagnosticReportService.BuildMarkdown(
                    settings, sessionManager, lastControllerStatus, reportId);
                DiagnosticReportService.CreateSupportBundle(dialog.FileName, report, null, true);
                BugReportWindow.ShowInExplorer(dialog.FileName);
            }
            catch (Exception ex)
            {
                AppLog.WriteLine("tray_bug_report.log", "Unable to export the logs: " + ex.Message);
                MessageBox.Show(this, LocalizationManager.Format("Loc_ReportExportFailed", ex.Message),
                    LocalizationManager.Get("Loc_BtnExportLogs"), MessageBoxButton.OK, MessageBoxImage.Warning);
            }
        }

        private async void OnCheckUpdatesClick(object sender, RoutedEventArgs e)
        {
            if (updateChecker == null) return;
            if (BtnCheckUpdates != null) BtnCheckUpdates.IsEnabled = false;
            if (TxtUpdateStatus != null) TxtUpdateStatus.Text = LocalizationManager.Get("Loc_SoftwareUpdate") + "…";

            Action<string> onUpdateStatus = text =>
            {
                Action apply = () =>
                {
                    if (TxtUpdateStatus != null) TxtUpdateStatus.Text = text;
                };
                if (Dispatcher.CheckAccess()) apply(); else Dispatcher.BeginInvoke(apply);
            };
            updateChecker.UpdateStatusChanged += onUpdateStatus;
            bool restarting = false;

            try
            {
                var info = await updateChecker.CheckForUpdatesAsync(false);
                restarting = info != null && info.RestartRequested;
                if (restarting) return;
                if (info != null && info.HasUpdate)
                {
                    if (TxtUpdateStatus != null)
                    {
                        TxtUpdateStatus.Text = LocalizationManager.Format("Loc_UpdateAvailableBadge", info.LatestVersion);
                        TxtUpdateStatus.Foreground = (Brush)FindResource("BadgeActiveFg");
                    }
                }
                else
                {
                    if (TxtUpdateStatus != null)
                    {
                        TxtUpdateStatus.Text = info != null && !string.IsNullOrEmpty(info.LatestVersion)
                            ? LocalizationManager.Format("Loc_UpdateUpToDate", info.CurrentVersion)
                            : LocalizationManager.Get("Loc_UpdateCheckUnavailable");
                    }
                }
            }
            catch
            {
                if (TxtUpdateStatus != null)
                {
                    TxtUpdateStatus.Text = LocalizationManager.Get("Loc_UpdateCheckUnavailable");
                }
            }
            finally
            {
                updateChecker.UpdateStatusChanged -= onUpdateStatus;
                if (BtnCheckUpdates != null) BtnCheckUpdates.IsEnabled = !restarting;
            }
        }

        #endregion

        #region Window Controls

        private void UpdateTabTitles()
        {
            int listedGames = allGameViewModels.Count(g => !g.IsUncatalogued);
            if (TxtNavCertifiedCount != null) TxtNavCertifiedCount.Text = listedGames.ToString();
            if (TxtNavLearnedCount != null) TxtNavLearnedCount.Text = allLearnedViewModels.Count.ToString();
            UpdateShelfTitle();
        }

        private void OnMaximizeClick(object sender, RoutedEventArgs e)
        {
            WindowState = WindowState == WindowState.Maximized ? WindowState.Normal : WindowState.Maximized;
        }

        private void UpdateStatusTimer()
        {
            if (IsVisible && WindowState != WindowState.Minimized)
            {
                if (statusTimer.IsEnabled) return;
                UpdateDashboardStatus();
                statusTimer.Start();
            }
            else
            {
                statusTimer.Stop();
                StopAudioHapticsTest();
            }
        }

        private void OnMinimizeClick(object sender, RoutedEventArgs e)
        {
            WindowState = WindowState.Minimized;
        }

        private void OnCloseClick(object sender, RoutedEventArgs e)
        {
            Close();
        }

        protected override void OnClosed(EventArgs e)
        {
            windowClosed = true;
            statusTimer.Stop();
            StopAudioHapticsTest();
            CompositionTarget.Rendering -= OnShelfScrollFrame;
            shelfScrollTarget = null;
            ClearAllNavHighlights();
            if (supportHintTimer != null)
            {
                supportHintTimer.Stop();
                supportHintTimer = null;
            }
            if (learningService != null)
            {
                learningService.StateChanged -= OnLearningStateChanged;
            }
            if (sessionManager != null)
            {
                sessionManager.SessionStarted -= OnSessionStarted;
                sessionManager.SessionStopped -= OnSessionStopped;
                sessionManager.SessionError -= OnSessionError;
            }
            if (gameListService != null)
            {
                gameListService.GamesUpdated -= OnGamesUpdated;
            }
            if (controllerDetection != null)
            {
                controllerDetection.ControllersChanged -= OnDetectionControllersChanged;
                controllerDetection.StatusChanged -= OnDetectionStatusChanged;
                controllerDetection.BatteryChanged -= OnDetectionBatteryChanged;
                controllerDetection.Dispose();
            }
            LocalizationManager.LanguageChanged -= OnLanguageChanged;
            if (detailCoverViewModel != null)
            {
                detailCoverViewModel.PropertyChanged -= OnDetailCoverPropertyChanged;
                detailCoverViewModel = null;
            }
            if (ImgDetailCover != null) ImgDetailCover.Source = null;
            if (BrushDashboardActiveCover != null) BrushDashboardActiveCover.ImageSource = null;
            foreach (var item in allGameViewModels)
            {
                item.ReleaseCover();
            }
            allGameViewModels.Clear();
            filteredGames.Clear();
            dashboardFeaturedGames.Clear();
            CoverCacheService.ClearMemoryCache();
            gamepadNav?.Dispose();
            base.OnClosed(e);
        }

        #endregion
    }

    public sealed class LearnedItemViewModel : INotifyPropertyChanged
    {
        public LearnedExecutableBinding Binding { get; private set; }
        public string GameTitle => !string.IsNullOrWhiteSpace(Binding.GameTitle) ? Binding.GameTitle : Binding.GameNormalized;
        public string Executable => Binding.Executable;
        public string Path => Binding.Path;
        public string DetectionMethod => !string.IsNullOrWhiteSpace(Binding.DetectionMethod) ? Binding.DetectionMethod : LocalizationManager.Get("Loc_DetectionMethodAuto");
        public string SessionsDisplay => LocalizationManager.Format(Binding.SuccessfulSessions > 1 ? "Loc_SessionCountPlural" : "Loc_SessionCountSingular", Binding.SuccessfulSessions);
        public string LastSeenDisplay { get; private set; }

        private bool isSelected;
        public bool IsSelected
        {
            get => isSelected;
            set
            {
                if (isSelected != value)
                {
                    isSelected = value;
                    OnPropertyChanged("IsSelected");
                }
            }
        }

        private bool isGamepadFocused;
        public bool IsGamepadFocused
        {
            get => isGamepadFocused;
            set
            {
                if (isGamepadFocused != value)
                {
                    isGamepadFocused = value;
                    OnPropertyChanged("IsGamepadFocused");
                }
            }
        }

        public LearnedItemViewModel(LearnedExecutableBinding binding)
        {
            Binding = binding;

            DateTime lastSeen;
            LastSeenDisplay = DateTime.TryParse(
                binding.LastSeenUtc,
                CultureInfo.InvariantCulture,
                DateTimeStyles.AssumeUniversal | DateTimeStyles.AdjustToUniversal,
                out lastSeen)
                ? lastSeen.ToLocalTime().ToString("g", CultureInfo.CurrentCulture)
                : binding.LastSeenUtc;
        }

        public event PropertyChangedEventHandler PropertyChanged;
        private void OnPropertyChanged(string prop) => PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(prop));
    }

    public class GameItemViewModel : INotifyPropertyChanged
    {
        private SupportedGame game;
        private bool coverRequested;

        public SupportedGame Game
        {
            get => game;
            set
            {
                game = value;
                coverRequested = false;
                CoverImage = null;
            }
        }

        public string Title => Game != null ? Game.Title : string.Empty;
        public string Normalized => Game != null ? Game.Normalized : string.Empty;
        public bool AdaptiveTriggers => Game != null && Game.AdaptiveTriggers;
        public bool HapticFeedback => Game != null && Game.HapticFeedback;
        public bool RequiresManualFix => Game != null && Game.RequiresManualFix;
        public bool IsCustom => Game != null && Game.IsCustom;
        public bool IsUncatalogued => Game != null && Game.IsUncatalogued;
        internal GameLaunch Launch { get; set; }
        public bool IsInstalled => Launch != null;
        public bool HasReadyFeature => Game != null &&
            ((Game.AdaptiveTriggers && !Game.AdaptiveTriggersManualFix) ||
             (Game.HapticFeedback && !Game.HapticFeedbackManualFix));
        public string Profile => Game != null ? Game.Profile : "standard";
        public string IconUrl => Game != null ? Game.IconUrl : string.Empty;
        public DateTime? AddedAt => Game != null ? Game.AddedAt : null;

        private bool isRecentlyAdded;
        /// <summary>Added to the catalogue after its initial import and recently enough to be flagged.</summary>
        public bool IsRecentlyAdded
        {
            get => isRecentlyAdded;
            set
            {
                if (isRecentlyAdded == value) return;
                isRecentlyAdded = value;
                OnPropertyChanged("IsRecentlyAdded");
                OnPropertyChanged("NewBadgeVisibility");
            }
        }
        public Visibility NewBadgeVisibility => IsRecentlyAdded ? Visibility.Visible : Visibility.Collapsed;
        public string AddedTooltip => AddedAt.HasValue
            ? LocalizationManager.Format("Loc_AddedOn", AddedAt.Value.ToString("d", CultureInfo.CurrentCulture))
            : null;

        private ImageSource coverImage;
        public ImageSource CoverImage
        {
            get => coverImage;
            private set
            {
                if (coverImage != value)
                {
                    coverImage = value;
                    OnPropertyChanged("CoverImage");
                    OnPropertyChanged("HasCoverImage");
                    OnPropertyChanged("IconVisibility");
                    OnPropertyChanged("PlaceholderVisibility");
                }
            }
        }

        public bool HasCoverImage => CoverImage != null;
        public Visibility IconVisibility => HasCoverImage ? Visibility.Visible : Visibility.Collapsed;
        public Visibility PlaceholderVisibility => HasCoverImage ? Visibility.Collapsed : Visibility.Visible;

        public string Initials
        {
            get
            {
                if (string.IsNullOrWhiteSpace(Title)) return "?";
                var parts = Title.Split(new[] { ' ', ':', '-', '\'', '’' }, StringSplitOptions.RemoveEmptyEntries);
                if (parts.Length >= 2)
                    return (parts[0].Substring(0, 1) + parts[1].Substring(0, 1)).ToUpperInvariant();
                return Title.Length >= 2 ? Title.Substring(0, 2).ToUpperInvariant() : Title.ToUpperInvariant();
            }
        }

        public Brush MonogramBackground
        {
            get
            {
                int hash = Math.Abs((Title ?? "game").GetHashCode());
                var palette = new[]
                {
                    new SolidColorBrush(Color.FromRgb(26, 47, 85)),
                    new SolidColorBrush(Color.FromRgb(20, 60, 50)),
                    new SolidColorBrush(Color.FromRgb(60, 25, 65)),
                    new SolidColorBrush(Color.FromRgb(70, 30, 30)),
                    new SolidColorBrush(Color.FromRgb(24, 52, 70)),
                    new SolidColorBrush(Color.FromRgb(40, 40, 55))
                };
                var brush = palette[hash % palette.Length];
                brush.Freeze();
                return brush;
            }
        }

        public void EnsureCoverLoaded()
        {
            if (coverRequested || CoverImage != null) return;
            if (string.IsNullOrWhiteSpace(IconUrl)) return;
            coverRequested = true;
            string requestedUrl = IconUrl;
            CoverImage = CoverCacheService.GetImage(requestedUrl, image => CoverImage = image,
                () => coverRequested && string.Equals(IconUrl, requestedUrl, StringComparison.OrdinalIgnoreCase));
        }

        public void ReleaseCover()
        {
            coverRequested = false;
            CoverImage = null;
        }

        public bool HasCustomRemapping
        {
            get
            {
                if (Game == null || string.IsNullOrWhiteSpace(Game.Profile)) return false;
                string p = Game.Profile.ToLowerInvariant();
                return p != "standard" && p != "none" && p != "default";
            }
        }

        public Visibility AdaptiveVisibility => AdaptiveTriggers ? Visibility.Visible : Visibility.Collapsed;
        public Visibility CustomVisibility => IsCustom ? Visibility.Visible : Visibility.Collapsed;
        public Visibility HapticVisibility => HapticFeedback ? Visibility.Visible : Visibility.Collapsed;
        public Visibility ManualFixVisibility => RequiresManualFix ? Visibility.Visible : Visibility.Collapsed;
        public Visibility RemappingVisibility => HasCustomRemapping ? Visibility.Visible : Visibility.Collapsed;

        public string SelectedApexProfileDisplay
        {
            get
            {
                if (SelectedApexProfileSlot == 0) return LocalizationManager.Get("Loc_ApexProfileKeep");
                return LocalizationManager.Format("Loc_ApexProfileNumber", SelectedApexProfileSlot);
            }
        }

        private int selectedApexProfileSlot;
        public int SelectedApexProfileSlot
        {
            get => selectedApexProfileSlot;
            set
            {
                int normalized = value >= 1 && value <= 4 ? value : 0;
                if (selectedApexProfileSlot != normalized)
                {
                    selectedApexProfileSlot = normalized;
                    OnPropertyChanged("SelectedApexProfileSlot");
                    OnPropertyChanged("SelectedApexProfileDisplay");
                }
            }
        }

        public void CycleApexProfile(int delta)
        {
            int next = SelectedApexProfileSlot + delta;
            if (next < 0) next = 4;
            else if (next > 4) next = 0;
            SelectedApexProfileSlot = next;
        }

        public void RefreshLocalization()
        {
            OnPropertyChanged("SelectedApexProfileSlot");
            OnPropertyChanged("SelectedApexProfileDisplay");
        }

        private bool isSelected;
        public bool IsSelected
        {
            get => isSelected;
            set
            {
                if (isSelected != value)
                {
                    isSelected = value;
                    OnPropertyChanged("IsSelected");
                }
            }
        }

        private bool isManualFixAllowed;
        public bool IsManualFixAllowed
        {
            get => isManualFixAllowed;
            set
            {
                if (isManualFixAllowed != value)
                {
                    isManualFixAllowed = value;
                    OnPropertyChanged("IsManualFixAllowed");
                    OnPropertyChanged("ManualFixPendingVisibility");
                    OnPropertyChanged("ManualFixAppliedVisibility");
                }
            }
        }
        public Visibility ManualFixPendingVisibility =>
            RequiresManualFix && !IsManualFixAllowed ? Visibility.Visible : Visibility.Collapsed;
        public Visibility ManualFixAppliedVisibility =>
            RequiresManualFix && IsManualFixAllowed ? Visibility.Visible : Visibility.Collapsed;

        private bool isExcluded;
        public bool IsExcluded
        {
            get => isExcluded;
            set
            {
                if (isExcluded != value)
                {
                    isExcluded = value;
                    OnPropertyChanged("IsExcluded");
                    OnPropertyChanged("CardOpacity");
                    OnPropertyChanged("ExcludedBadgeVisibility");
                }
            }
        }

        public Visibility ExcludedBadgeVisibility => IsExcluded ? Visibility.Visible : Visibility.Collapsed;
        public double CardOpacity => IsExcluded ? 0.55 : 1.0;

        public event PropertyChangedEventHandler PropertyChanged;
        protected void OnPropertyChanged(string name) => PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(name));
    }
}
