using ApexSenseBridge.Common;
using ApexSenseBridgeTray.Common;
using ApexSenseBridgeTray.Models;
using ApexSenseBridgeTray.Services;
using System;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Globalization;
using System.IO;
using System.Threading;
using System.Windows;
using System.Windows.Forms;
using System.Windows.Interop;
using Application = System.Windows.Application;
using MessageBox = System.Windows.MessageBox;

namespace ApexSenseBridgeTray
{
    public partial class App : Application
    {
        private const string AppMutexName = @"Global\ApexSenseBridgeTrayMutex";
        private Mutex singleInstanceMutex;
        private NotifyIcon notifyIcon;
        private ContextMenuStrip contextMenu;
        private ToolStripMenuItem statusMenuItem;
        private ToolStripMenuItem autoDetectMenuItem;

        private TraySettings settings;
        private CloudGameListService gameListService;
        private EngineSessionManager sessionManager;
        private StartupBridgeActivator startupBridge;
        private BridgeControllerWaiter controllerWaiter;
        private FirmwareUpdateGuard firmwareGuard;
        private BridgeRequest firmwarePausedBridge;
        private WidgetControlServer widgetServer;
        private ExecutableLearningService learningService;
        private ProcessMonitorService monitorService;
        private int manualBridgeGeneration;
        private Window focusPulseWindow;
        private UpdateCheckerService updateChecker;
        private EventWaitHandle showDashboardEvent;
        private RegisteredWaitHandle showDashboardWait;

        protected override void OnStartup(StartupEventArgs e)
        {
            base.OnStartup(e);

            AppDomain.CurrentDomain.UnhandledException += (s, args) =>
            {
                try
                {
                    var ex = args.ExceptionObject as Exception;
                    var msg = ex != null ? ex.ToString() : (args.ExceptionObject != null ? args.ExceptionObject.ToString() : "Unknown error");
                    AppLog.WriteLine("tray_crash.log", "[UNHANDLED] " + msg);
                }
                catch { }
            };

            DispatcherUnhandledException += (s, args) =>
            {
                try
                {
                    AppLog.WriteLine(
                        "tray_crash.log", "[DISPATCHER] " + args.Exception.ToString());
                }
                catch { }
                args.Handled = true;
            };

            int restartWaitPid;
            if (TryGetRestartWaitPid(e.Args, out restartWaitPid))
            {
                WaitForPreviousTrayExit(restartWaitPid);
            }

            try
            {
                StartupDiagnostics.Mark("settings");
                settings = TraySettings.Load();
                if (settings.ApplyInstallerStatisticsChoice(InstallerChoices.ReadStatisticsOptOut()))
                {
                    settings.Save();
                }
                StartupDiagnostics.Mark("localization");
                LocalizationManager.Initialize(settings.Language);
                StartupDiagnostics.Mark("theme");
                ThemeManager.Initialize();

                StartupDiagnostics.Mark("single-instance");
                bool isNewInstance;
                singleInstanceMutex = new Mutex(true, AppMutexName, out isNewInstance);
                if (!isNewInstance)
                {
                    try
                    {
                        using (var show = EventWaitHandle.OpenExisting("Local\\ApexSenseBridge.Tray.ShowDashboard.v1")) show.Set();
                    }
                    catch
                    {
                        MessageBox.Show(LocalizationManager.Get("Loc_AlreadyRunning"),
                                        LocalizationManager.Get("Loc_AppName"), MessageBoxButton.OK, MessageBoxImage.Information);
                    }
                    Shutdown();
                    return;
                }

                StartupDiagnostics.Mark("game-list");
                StartupRegistrationService.RepairMovedExecutable();
                var startupOptions = TrayStartupOptions.Parse(e.Args);
                startupOptions.ApplyTo(settings);

                gameListService = new CloudGameListService();
                gameListService.Initialize();
                gameListService.SetCustomGames(settings.GetCustomGameTitles());
                settings.IsSupportedGame = gameListService.IsSupportedGame;
                settings.IsCertifiedGame = gameListService.IsCertifiedGame;

                StartupDiagnostics.Mark("session-manager");
                sessionManager = new EngineSessionManager();
                widgetServer = new WidgetControlServer(
                    new WidgetControlService(
                        new LiveWidgetBackend(),
                        new TrayWidgetTuningStore(settings, CloudGameListService.Normalize, settings.Save),
                        BuildWidgetRemapEntries,
                        action => { if (Dispatcher.CheckAccess()) action(); else Dispatcher.Invoke(action); },
                        () => LocalizationManager.CurrentLanguage),
                    WidgetControlServer.DefaultPipeName, WidgetControlServer.KnownPackageFamilies, WidgetPackageLocator.FindFamilies);
                widgetServer.Start();
                learningService = new ExecutableLearningService();
                StartupDiagnostics.Mark("process-monitor");
                monitorService = new ProcessMonitorService(
                    gameListService, sessionManager, learningService, settings);
                gameListService.GamesUpdated += monitorService.ForceCheck;
                monitorService.ManualModeGameChanged += title => sessionManager.SetManualModeGame(title, settings);
                controllerWaiter = CreateControllerWaiter();
                updateChecker = new UpdateCheckerService(settings);
                bool updateAttemptPending = !string.IsNullOrEmpty(settings.UpdateAttemptVersion);
                string failedUpdateVersion = settings.ResolveUpdateAttempt(updateChecker.GetCurrentVersion());
                if (updateAttemptPending) settings.Save();

                StartupDiagnostics.Mark("learning");
                learningService.InitializeAsync();

                StartupDiagnostics.Mark("tray-icon");
                InitializeNotifyIcon();
                StartupDiagnostics.Mark("events");
                showDashboardEvent = new EventWaitHandle(false, EventResetMode.AutoReset, "Local\\ApexSenseBridge.Tray.ShowDashboard.v1");
                showDashboardWait = ThreadPool.RegisterWaitForSingleObject(showDashboardEvent,
                    (state, timedOut) => Dispatcher.BeginInvoke(new Action(ShowMainWindow)), null, Timeout.Infinite, false);

                LocalizationManager.LanguageChanged += () =>
                {
                    Dispatcher.BeginInvoke(new Action(() =>
                    {
                        try
                        {
                            BuildContextMenu();
                            UpdateTrayStatus();
                        }
                        catch { }
                    }));
                };

                monitorService.GameDetected += (game, path) =>
                {
                    Dispatcher.BeginInvoke(new Action(() =>
                    {
                        try
                        {
                            if (settings.EnableNotifications && notifyIcon != null)
                            {
                                string gameTitle = game != null ? game.Title : LocalizationManager.Get("Loc_NotificationGame");
                                string profileName = game != null ? game.Profile : LocalizationManager.Get("Loc_NotificationProfileStandard");
                                notifyIcon.ShowBalloonTip(
                                    3000,
                                    LocalizationManager.Get("Loc_NotificationActivated"),
                                    LocalizationManager.Format("Loc_NotificationGameProfile", gameTitle, profileName),
                                    ToolTipIcon.Info);
                            }
                            UpdateTrayStatus();
                        }
                        catch { }
                    }));
                };

                monitorService.GameExited += (path) =>
                {
                    Dispatcher.BeginInvoke(new Action(() =>
                    {
                        try { UpdateTrayStatus(); } catch { }
                    }));
                };

                monitorService.ManualFixRequired += (game) =>
                {
                    Dispatcher.BeginInvoke(new Action(() =>
                    {
                        try
                        {
                            if (settings.EnableNotifications && notifyIcon != null && game != null)
                            {
                                string message = LocalizationManager.Format(
                                    "Loc_NotificationManualFixBody", game.Title);
                                if (!string.IsNullOrWhiteSpace(game.ManualFixUrl))
                                {
                                    message += Environment.NewLine + game.ManualFixUrl;
                                }
                                notifyIcon.ShowBalloonTip(
                                    6000,
                                    LocalizationManager.Get("Loc_NotificationManualFixTitle"),
                                    message,
                                    ToolTipIcon.Warning);
                            }
                        }
                        catch { }
                    }));
                };

                monitorService.AutomaticStartPaused += (gameTitle, reason) =>
                {
                    Dispatcher.BeginInvoke(new Action(() =>
                    {
                        try
                        {
                            UpdateTrayStatus();
                            if (settings.EnableNotifications && notifyIcon != null)
                            {
                                notifyIcon.ShowBalloonTip(
                                    8000,
                                    LocalizationManager.Get("Loc_NotificationStartPausedTitle"),
                                    BuildStartPausedMessage(gameTitle, reason),
                                    ToolTipIcon.Warning);
                            }
                        }
                        catch { }
                    }));
                };

                sessionManager.SessionStarted += (game, profile) =>
                {
                    int generation = Interlocked.Increment(ref manualBridgeGeneration);
                    ThreadPool.QueueUserWorkItem(_ => RefreshGameHapticsWhenForeground(generation));
                    Dispatcher.BeginInvoke(new Action(() =>
                    {
                        try { UpdateTrayStatus(); } catch { }
                    }));
                };

                sessionManager.SessionStopped += (reason) =>
                {
                    Interlocked.Increment(ref manualBridgeGeneration);
                    bool waiting = WaitAfterControllerLoss();
                    Dispatcher.BeginInvoke(new Action(() =>
                    {
                        try
                        {
                            UpdateTrayStatus();
                            if ((waiting || sessionManager.Recovery.Pending) && settings.EnableNotifications && notifyIcon != null)
                                notifyIcon.ShowBalloonTip(4000, "ApexSenseBridge", LocalizationManager.Get(
                                    waiting ? "Loc_ManualBridgeWaitingInfo" : "Loc_RecoveryNotification"), ToolTipIcon.Warning);
                        }
                        catch { }
                    }));
                };

                sessionManager.SessionError += (err) =>
                {
                    Dispatcher.BeginInvoke(new Action(() =>
                    {
                        try { UpdateTrayStatus(); } catch { }
                    }));
                };

                sessionManager.SessionErrorNotification += (err) =>
                {
                    Dispatcher.BeginInvoke(new Action(() =>
                    {
                        try
                        {
                            if (settings.EnableNotifications && notifyIcon != null && !string.IsNullOrWhiteSpace(err))
                            {
                                notifyIcon.ShowBalloonTip(
                                    4000,
                                    LocalizationManager.Get("Loc_NotificationWarning"),
                                    SessionErrorMessage.Localize(err),
                                    ToolTipIcon.Warning);
                            }
                        }
                        catch { }
                    }));
                };

                sessionManager.SteamAlreadyRunning += () =>
                {
                    Dispatcher.BeginInvoke(new Action(() =>
                    {
                        try
                        {
                            if (settings.EnableNotifications && notifyIcon != null)
                            {
                                notifyIcon.ShowBalloonTip(
                                    5000,
                                    LocalizationManager.Get("Loc_SteamAlreadyRunningTitle"),
                                    LocalizationManager.Get("Loc_SteamAlreadyRunningBody"),
                                    ToolTipIcon.Warning);
                            }
                        }
                        catch { }
                    }));
                };

                sessionManager.LogMessage += (msg) =>
                {
                    try
                    {
                        AppLog.WriteLine("tray_bridge.log", msg);
                    }
                    catch { }
                };

                firmwareGuard = new FirmwareUpdateGuard(OnFirmwareUpdateStarted, OnFirmwareUpdateEnded);

                updateChecker.UpdateAvailable += (info) =>
                {
                    Dispatcher.BeginInvoke(new Action(() =>
                    {
                        try
                        {
                            if (settings.EnableNotifications && notifyIcon != null && info != null && info.HasUpdate)
                            {
                                notifyIcon.ShowBalloonTip(
                                    5000,
                                    LocalizationManager.Get("Loc_UpdateAvailableNotification"),
                                    LocalizationManager.Format("Loc_UpdateAvailableBody", info.LatestVersion),
                                    ToolTipIcon.Info);
                            }
                        }
                        catch { }
                    }));
                };

                updateChecker.UpdateStatusChanged += (text) =>
                {
                    Action show = () =>
                    {
                        try
                        {
                            if (notifyIcon != null)
                            {
                                notifyIcon.ShowBalloonTip(
                                    5000,
                                    LocalizationManager.Get("Loc_UpdateDialogTitle"),
                                    text,
                                    ToolTipIcon.Info);
                            }
                        }
                        catch { }
                    };
                    if (Dispatcher.CheckAccess()) show(); else Dispatcher.BeginInvoke(show);
                };

                updateChecker.RestartRequested += () => Dispatcher.BeginInvoke(new Action(ExitApplication));

                if (!string.IsNullOrEmpty(failedUpdateVersion) && notifyIcon != null)
                {
                    try
                    {
                        notifyIcon.ShowBalloonTip(
                            8000,
                            LocalizationManager.Get("Loc_UpdateAttemptFailedTitle"),
                            LocalizationManager.Format("Loc_UpdateAttemptFailedBody", failedUpdateVersion),
                            ToolTipIcon.Warning);
                    }
                    catch { }
                }

                ThreadPool.QueueUserWorkItem(async _ =>
                {
                    try { await gameListService.FetchLatestFromCloudAsync(); } catch { }
                });

                ThreadPool.QueueUserWorkItem(async _ =>
                {
                    try { await updateChecker.CheckForUpdatesAsync(true); } catch { }
                });
                if (startupOptions.ShowDashboard) ShowMainWindow();
                StartupDiagnostics.Complete();
                if (startupOptions.ForceAlwaysOn) StartForcedAlwaysOnSession();
                else if (settings.StartBridgeAtStartup) WaitForControllerThenStartBridge();
            }
            catch (Exception ex)
            {
                try
                {
                    AppLog.WriteLine("tray_startup_error.log", ex.ToString());
                }
                catch { }
                try
                {
                    AppLog.WriteLine("tray_startup_error.log", StartupDiagnostics.Describe());
                }
                catch { }
                MessageBox.Show(LocalizationManager.Get("Loc_StartupError") + ex.Message, "ApexSenseBridge Tray", MessageBoxButton.OK, MessageBoxImage.Error);
                Shutdown();
            }
        }

        private void RefreshGameHapticsWhenForeground(int generation)
        {
            try
            {
                // Let the virtual DualSense audio endpoint settle before looking
                // for the game window.
                Thread.Sleep(1500);
                IntPtr windowHandle = IntPtr.Zero;
                string runningGame = null;
                var findDeadline = DateTime.UtcNow.AddSeconds(15);
                while (Volatile.Read(ref manualBridgeGeneration) == generation &&
                       sessionManager.IsSessionActive &&
                       DateTime.UtcNow < findDeadline)
                {
                    if (monitorService != null &&
                        monitorService.TryGetRunningGameWindow(out windowHandle, out runningGame) &&
                        windowHandle != IntPtr.Zero)
                    {
                        break;
                    }
                    windowHandle = IntPtr.Zero;
                    Thread.Sleep(500);
                }
                if (windowHandle == IntPtr.Zero) return;

                // Wait until the user switches to the game. The window-size pair
                // primes haptic rebinding; PulseGameFocus then adds the short
                // focus transition some long-lived game processes require,
                // without minimizing or visibly switching windows.
                while (Volatile.Read(ref manualBridgeGeneration) == generation &&
                       sessionManager.IsSessionActive &&
                       NativeMethods.IsWindow(windowHandle))
                {
                    if (NativeMethods.GetForegroundWindow() == windowHandle)
                    {
                        // Let the game finish processing its focus transition
                        // before replaying the size pair. A trigger fired in the
                        // same instant as the alt-tab is often ignored.
                        Thread.Sleep(1200);
                        if (NativeMethods.GetForegroundWindow() == windowHandle)
                        {
                            AppLog.WriteLine(
                                "tray_detection.log",
                                "[ManualBridge] Refreshing game haptic binding without minimizing: " +
                                runningGame);
                            NativeMethods.RefreshGameWindowHaptics(windowHandle);
                            AppLog.WriteLine(
                                "tray_detection.log",
                                "[ManualBridge] Running invisible game-focus pulse to complete haptic binding.");
                            if (!PulseGameFocus(windowHandle))
                            {
                                AppLog.WriteLine(
                                    "tray_detection.log",
                                    "[ManualBridge] Game focus pulse did not restore the game foreground.");
                            }
                            break;
                        }
                    }
                    Thread.Sleep(250);
                }
            }
            catch (Exception ex)
            {
                try
                {
                    AppLog.WriteLine(
                        "tray_detection.log",
                        "[ManualBridge] Game haptic refresh failed: " + ex.Message);
                }
                catch { }
            }
        }

        private Window EnsureFocusPulseWindow()
        {
            if (focusPulseWindow == null)
            {
                focusPulseWindow = new Window
                {
                    WindowStyle = WindowStyle.None,
                    AllowsTransparency = true,
                    Background = System.Windows.Media.Brushes.Transparent,
                    ShowInTaskbar = false,
                    ResizeMode = ResizeMode.NoResize,
                    Width = 1,
                    Height = 1,
                    Left = -32000,
                    Top = -32000,
                    WindowStartupLocation = WindowStartupLocation.Manual,
                    ShowActivated = true,
                    Topmost = false,
                    Focusable = false
                };
                focusPulseWindow.Show();
                focusPulseWindow.Hide();
            }
            return focusPulseWindow;
        }

        // The game's haptic audio binding can require a real focus loss/gain,
        // not only a window-size transition. Focus an off-screen transparent
        // helper window for a moment, then return focus to the game. Nothing is
        // minimized, moved, or visibly switched.
        private bool PulseGameFocus(IntPtr gameWindow)
        {
            bool gameWasTopmost = NativeMethods.IsWindowTopmost(gameWindow);
            try
            {
                // A fullscreen or borderless game reveals the windows behind it
                // while focus is briefly away. Keep the game above them for the
                // duration of the pulse so no other window unfolds on screen.
                if (!gameWasTopmost)
                {
                    NativeMethods.SetWindowTopmost(gameWindow, true);
                }

                IntPtr helperHandle = IntPtr.Zero;
                Dispatcher.Invoke(new Action(() =>
                {
                    Window helper = EnsureFocusPulseWindow();
                    helper.Show();
                    helperHandle = new WindowInteropHelper(helper).Handle;
                    NativeMethods.SetWindowPos(
                        helperHandle, IntPtr.Zero, -32000, -32000, 1, 1,
                        NativeMethods.SWP_NOZORDER | NativeMethods.SWP_NOACTIVATE);
                }));
                if (helperHandle == IntPtr.Zero)
                {
                    if (!gameWasTopmost) NativeMethods.SetWindowTopmost(gameWindow, false);
                    return false;
                }

                bool helperActive = NativeMethods.ForceForegroundWindow(helperHandle);
                Thread.Sleep(450);
                // Hide the helper before restoring the game. This lets Windows
                // transfer foreground back cleanly instead of leaving another
                // window (or the hidden helper) as the active window.
                Dispatcher.Invoke(new Action(() =>
                {
                    try
                    {
                        if (focusPulseWindow != null) focusPulseWindow.Hide();
                        NativeMethods.ShowWindow(helperHandle, 0);
                    }
                    catch { }
                }));
                bool restored = false;
                for (int attempt = 0; attempt < 5 && !restored; attempt++)
                {
                    if (attempt > 0) Thread.Sleep(120);
                    restored = NativeMethods.ForceForegroundWindow(gameWindow);
                }
                if (!gameWasTopmost)
                {
                    // Let the game paint one frame above the other windows before
                    // returning it to the normal z-order.
                    Thread.Sleep(250);
                    NativeMethods.SetWindowTopmost(gameWindow, false);
                }

                AppLog.WriteLine(
                    "tray_detection.log",
                    "[ManualBridge] Focus pulse result: helperActive=" + helperActive +
                    ", gameRestored=" + restored +
                    ", gameTopmost=" + gameWasTopmost);
                return restored;
            }
            catch (Exception ex)
            {
                if (!gameWasTopmost)
                {
                    try { NativeMethods.SetWindowTopmost(gameWindow, false); } catch { }
                }
                try
                {
                    AppLog.WriteLine(
                        "tray_detection.log",
                        "[ManualBridge] Invisible game-focus pulse failed: " + ex.Message);
                }
                catch { }
                return false;
            }
        }

        private void WaitForControllerThenStartBridge()
        {
            var title = LocalizationManager.Get("Loc_ManualBridgeGameTitle");
            string error = null;
            int exitCode = 0;
            startupBridge = new StartupBridgeActivator(settings,
                () => sessionManager.IsSessionActive || sessionManager.IsBusy ||
                      sessionManager.AutomaticActivationBlocked || sessionManager.HasExternalSession,
                CreateControllerProbe(),
                () => sessionManager.StartSession(title, "standard", settings, 0, IsWaitingAnnouncement, out error, out exitCode),
                () =>
                {
                    if (WaitForController(new BridgeRequest { Title = title, Profile = "standard" }, exitCode)) return;
                    AppLog.WriteLine("tray_detection.log",
                        "The bridge could not start at launch (" + error + "). Automatic detection resumes.");
                    monitorService.ForceCheck();
                });
            startupBridge.Start();
        }

        internal bool IsWaitingForController
        {
            get { return controllerWaiter != null && controllerWaiter.IsWaiting; }
        }

        internal bool WaitForController(BridgeRequest request, int exitCode)
        {
            if (controllerWaiter == null || !settings.ManualBridgeWaitForever ||
                exitCode != StartRetryPolicy.IdentityCheckFailedExitCode) return false;
            settings.ForcedProfile = "standard";
            return controllerWaiter.TryArm(request);
        }

        internal void CancelStartupBridge()
        {
            if (startupBridge != null) startupBridge.Dispose();
            if (controllerWaiter != null) controllerWaiter.Cancel();
        }

        private bool IsWaitingAnnouncement(int exitCode, string error)
        {
            return settings.ManualBridgeWaitForever && exitCode == StartRetryPolicy.IdentityCheckFailedExitCode;
        }

        private bool WaitAfterControllerLoss()
        {
            if (settings.ForcedProfile != "standard") return false;
            var request = sessionManager.TakeModelChange() ??
                (settings.ManualBridgeWaitForever ? sessionManager.TakeControllerLoss() : null);
            return request != null && controllerWaiter.TryArm(request) && !request.ModelChanged;
        }

        private void OnFirmwareUpdateStarted()
        {
            AppLog.WriteLine("tray_detection.log", "A Flydigi firmware update started. The bridge is paused.");
            firmwarePausedBridge = sessionManager.PauseForFirmwareUpdate();
            if (firmwarePausedBridge == null) return;
            Dispatcher.BeginInvoke(new Action(() =>
            {
                if (settings.EnableNotifications && notifyIcon != null)
                    notifyIcon.ShowBalloonTip(4000, "ApexSenseBridge",
                        LocalizationManager.Get(EngineSessionManager.FirmwareUpdateReason), ToolTipIcon.Info);
            }));
        }

        private void OnFirmwareUpdateEnded()
        {
            AppLog.WriteLine("tray_detection.log", "The Flydigi firmware update ended. The bridge is available again.");
            var request = firmwarePausedBridge;
            firmwarePausedBridge = null;
            sessionManager.ResumeAfterFirmwareUpdate();
            if (request != null) controllerWaiter.TryArm(request);
            monitorService.ForceCheck();
        }

        private void NotifyControllerNotFound()
        {
            Dispatcher.BeginInvoke(new Action(() =>
            {
                if (settings.EnableNotifications && notifyIcon != null)
                    notifyIcon.ShowBalloonTip(4000, LocalizationManager.Get("Loc_NotificationWarning"),
                        LocalizationManager.Get("Loc_ErrNoApexHid"), ToolTipIcon.Warning);
            }));
        }

        private Func<bool> CreateControllerProbe()
        {
            var detection = ControllerDetectionService.CreateOnDemand();
            detection.Paused = () => sessionManager.FirmwareUpdateRunning;
            string status = null;
            detection.StatusChanged += value => status = value;
            return () =>
            {
                detection.Select(settings.SelectedControllerKey);
                detection.Scan(null);
                return ControllerDetectionService.IsApexModel(status);
            };
        }

        private BridgeControllerWaiter CreateControllerWaiter()
        {
            string error = null;
            return new BridgeControllerWaiter(settings,
                () => sessionManager.IsSessionActive,
                () => sessionManager.IsBusy || sessionManager.AutomaticActivationBlocked || sessionManager.HasExternalSession,
                CreateControllerProbe(),
                (BridgeRequest request, out int exitCode) => sessionManager.StartSession(
                    request.Title, request.Profile, settings, request.ApexSlot,
                    (code, reason) => code == StartRetryPolicy.IdentityCheckFailedExitCode, out error, out exitCode),
                sessionManager.RefreshState,
                () =>
                {
                    AppLog.WriteLine("tray_detection.log",
                        "The bridge could not start after the controller came back (" + error + "). Automatic detection resumes.");
                    if (!settings.ManualBridgeWaitForever) NotifyControllerNotFound();
                    monitorService.ForceCheck();
                });
        }

        private void StartForcedAlwaysOnSession()
        {
            var sessionTitle = LocalizationManager.Get("Loc_ManualBridgeGameTitle");
            ThreadPool.QueueUserWorkItem(_ =>
            {
                try
                {
                    if (sessionManager.AutomaticActivationBlocked)
                        sessionManager.StopSession("Fresh manual activation requested");
                    string error;
                    int exitCode;
                    if (!sessionManager.StartSession(sessionTitle, "standard", settings, 0, IsWaitingAnnouncement, out error, out exitCode))
                    {
                        if (WaitForController(new BridgeRequest { Title = sessionTitle, Profile = "standard" }, exitCode)) return;
                        settings.ForcedProfile = "none";
                        AppLog.WriteLine("tray_detection.log",
                            "--force-always-on could not start the bridge (" + error +
                            "). Automatic detection resumes.");
                        monitorService.ForceCheck();
                    }
                }
                catch (Exception ex)
                {
                    settings.ForcedProfile = "none";
                    AppLog.WriteLine("tray_crash.log", "[ForceAlwaysOn] " + ex);
                }
            });
        }

        private void InitializeNotifyIcon()
        {
            contextMenu = new ContextMenuStrip();
            contextMenu.Renderer = new DarkTrayMenuRenderer();
            contextMenu.Font = new Font("Segoe UI Variable Text", 9.5f, System.Drawing.FontStyle.Regular);
            if (contextMenu.Font.Name != "Segoe UI Variable Text")
            {
                contextMenu.Font = new Font("Segoe UI", 9.5f, System.Drawing.FontStyle.Regular);
            }
            contextMenu.ShowImageMargin = false;
            contextMenu.ShowCheckMargin = false;
            contextMenu.BackColor = Color.FromArgb(36, 36, 36);
            contextMenu.ForeColor = Color.FromArgb(245, 245, 245);
            contextMenu.Padding = new System.Windows.Forms.Padding(4, 6, 4, 6);
            contextMenu.Opened += (s, e) => ModernizeMenuWindow(contextMenu);
            StartupDiagnostics.Mark("context-menu");
            BuildContextMenu();

            Icon appIcon = SystemIcons.Application;
            try
            {
                var iconPath = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "Resources", "app.ico");
                if (!File.Exists(iconPath))
                {
                    iconPath = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "app.ico");
                }
                if (File.Exists(iconPath))
                {
                    appIcon = new Icon(iconPath);
                }
                else
                {
                    var resourceUri = new Uri("pack://application:,,,/ApexSenseBridgeTray;component/Resources/app.ico");
                    var info = System.Windows.Application.GetResourceStream(resourceUri);
                    if (info != null && info.Stream != null)
                    {
                        appIcon = new Icon(info.Stream);
                    }
                }
            }
            catch
            {
            }

            notifyIcon = new NotifyIcon();
            notifyIcon.Icon = appIcon;
            notifyIcon.ContextMenuStrip = contextMenu;
            notifyIcon.Text = LocalizationManager.Get("Loc_TrayTooltipStandby");
            notifyIcon.Visible = true;

            notifyIcon.Click += (s, e) =>
            {
                var me = e as MouseEventArgs;
                if (me == null || me.Button == MouseButtons.Left)
                {
                    ShowMainWindow();
                }
            };
            notifyIcon.BalloonTipClicked += (s, e) => ShowMainWindow();
            notifyIcon.DoubleClick += (s, e) =>
            {
                var me = e as MouseEventArgs;
                if (me == null || me.Button == MouseButtons.Left)
                {
                    ShowMainWindow();
                }
            };
        }

        private void BuildContextMenu()
        {
            if (contextMenu == null) return;
            contextMenu.Items.Clear();

            string statusText = (sessionManager != null && sessionManager.IsSessionActive)
                ? LocalizationManager.Format("Loc_TrayStatusActive", sessionManager.ActiveGameTitle)
                : LocalizationManager.Get("Loc_TrayStatusStandby");

            statusMenuItem = new ToolStripMenuItem(statusText);
            statusMenuItem.Enabled = false;
            statusMenuItem.Tag = "statusHeader";
            statusMenuItem.ForeColor = (sessionManager != null && sessionManager.IsSessionActive)
                ? Color.FromArgb(52, 211, 153)
                : Color.FromArgb(160, 165, 175);
            statusMenuItem.Font = new Font("Segoe UI Variable Text", 9f, System.Drawing.FontStyle.Regular);
            if (statusMenuItem.Font.Name != "Segoe UI Variable Text")
            {
                statusMenuItem.Font = new Font("Segoe UI", 9f, System.Drawing.FontStyle.Regular);
            }
            statusMenuItem.Padding = new System.Windows.Forms.Padding(12, 6, 12, 6);
            contextMenu.Items.Add(statusMenuItem);
            contextMenu.Items.Add(new ToolStripSeparator());

            var openItem = new ToolStripMenuItem(LocalizationManager.Get("Loc_TrayOpen"), null, (s, e) => ShowMainWindow());
            openItem.Padding = new System.Windows.Forms.Padding(8, 7, 8, 7);
            contextMenu.Items.Add(openItem);

            var testControllerItem = new ToolStripMenuItem(LocalizationManager.Get("Loc_TrayTestController"), null, (s, e) => ShowControllerTestWindow());
            testControllerItem.Padding = new System.Windows.Forms.Padding(8, 7, 8, 7);
            contextMenu.Items.Add(testControllerItem);

            autoDetectMenuItem = new ToolStripMenuItem(LocalizationManager.Get("Loc_TrayAutoDetect"), null, (s, e) =>
            {
                settings.AutoDetectGames = !settings.AutoDetectGames;
                autoDetectMenuItem.Checked = settings.AutoDetectGames;
                settings.Save();
                if (settings.AutoDetectGames)
                {
                    monitorService.ForceCheck();
                }
                else if (sessionManager.IsSessionActive && settings.ForcedProfile == "none")
                {
                    sessionManager.StopSession("Auto-detect disabled from tray");
                }
            });
            autoDetectMenuItem.Checked = settings != null && settings.AutoDetectGames;
            autoDetectMenuItem.Padding = new System.Windows.Forms.Padding(8, 7, 8, 7);
            contextMenu.Items.Add(autoDetectMenuItem);

            var checkUpdatesItem = new ToolStripMenuItem(LocalizationManager.Get("Loc_TrayCheckUpdates"), null, async (s, e) =>
            {
                if (updateChecker != null)
                {
                    await updateChecker.CheckForUpdatesAsync(false);
                }
            });
            checkUpdatesItem.Padding = new System.Windows.Forms.Padding(8, 7, 8, 7);
            contextMenu.Items.Add(checkUpdatesItem);

            var controlPanelItem = new ToolStripMenuItem(LocalizationManager.Get("Loc_TrayControlPanel"), null, (s, e) =>
            {
                var controlPath = InstallLocator.ResolveControlPanel();
                if (!string.IsNullOrWhiteSpace(controlPath) && File.Exists(controlPath))
                {
                    try { Process.Start(new ProcessStartInfo(controlPath) { UseShellExecute = true }); } catch { }
                }
            });
            controlPanelItem.Padding = new System.Windows.Forms.Padding(8, 7, 8, 7);
            contextMenu.Items.Add(controlPanelItem);

            var langMenu = new ToolStripMenuItem(LocalizationManager.Get("Loc_TrayLanguage"));
            langMenu.Padding = new System.Windows.Forms.Padding(8, 7, 8, 7);
            langMenu.DropDown.Renderer = new DarkTrayMenuRenderer();
            var dropDownMenu = langMenu.DropDown as ToolStripDropDownMenu;
            if (dropDownMenu != null)
            {
                dropDownMenu.ShowImageMargin = false;
                dropDownMenu.ShowCheckMargin = false;
            }
            langMenu.DropDown.BackColor = Color.FromArgb(36, 36, 36);
            langMenu.DropDown.ForeColor = Color.FromArgb(245, 245, 245);
            langMenu.DropDown.Padding = new System.Windows.Forms.Padding(4, 6, 4, 6);
            langMenu.DropDown.Opened += (s, e) => ModernizeMenuWindow(langMenu.DropDown);
            StartupDiagnostics.Mark("language-menu");
            // Every embedded dictionary is offered (same list as the in-app language picker).
            foreach (var language in LanguageCatalog.Available)
            {
                string code = language.Code;
                var item = new ToolStripMenuItem(language.NativeName, null, (s, e) => SwitchLanguage(code));
                item.Padding = new System.Windows.Forms.Padding(8, 6, 8, 6);
                item.Checked = string.Equals(LocalizationManager.CurrentLanguage, code, StringComparison.OrdinalIgnoreCase);
                langMenu.DropDownItems.Add(item);
            }
            contextMenu.Items.Add(langMenu);

            contextMenu.Items.Add(new ToolStripSeparator());

            var restartItem = new ToolStripMenuItem(LocalizationManager.Get("Loc_TrayRestart"), null, (s, e) => RestartApplication());
            restartItem.Padding = new System.Windows.Forms.Padding(8, 7, 8, 7);
            contextMenu.Items.Add(restartItem);

            var exitItem = new ToolStripMenuItem(LocalizationManager.Get("Loc_TrayExit"), null, (s, e) => ExitApplication());
            exitItem.Padding = new System.Windows.Forms.Padding(8, 7, 8, 7);
            contextMenu.Items.Add(exitItem);
        }

        private void SwitchLanguage(string lang)
        {
            if (settings != null)
            {
                settings.Language = lang;
                settings.Save();
            }
            LocalizationManager.SetLanguage(lang);
        }

        private static bool TryGetRestartWaitPid(string[] args, out int pid)
        {
            pid = 0;
            if (args == null) return false;
            for (var index = 0; index + 1 < args.Length; ++index)
            {
                if (!string.Equals(args[index], "--restart-wait", StringComparison.OrdinalIgnoreCase))
                    continue;
                return int.TryParse(args[index + 1], NumberStyles.Integer,
                    CultureInfo.InvariantCulture, out pid) && pid > 0;
            }
            return false;
        }

        private static void WaitForPreviousTrayExit(int pid)
        {
            try
            {
                using (var previous = Process.GetProcessById(pid))
                {
                    if (!previous.HasExited) previous.WaitForExit(15000);
                }
            }
            catch
            {
            }
            Thread.Sleep(250);
        }

        private void RestartApplication()
        {
            try
            {
                if (settings != null)
                {
                    try { settings.Save(); } catch { }
                }
                string exe = null;
                try { exe = Process.GetCurrentProcess().MainModule.FileName; } catch { }
                if (string.IsNullOrWhiteSpace(exe)) exe = GetType().Assembly.Location;
                if (string.IsNullOrWhiteSpace(exe) || !File.Exists(exe))
                    throw new FileNotFoundException("Tray executable was not found.", exe ?? string.Empty);

                var currentPid = Process.GetCurrentProcess().Id;
                var arguments = "--restart-wait " + currentPid.ToString(CultureInfo.InvariantCulture);
                bool dashboardWasOpen = false;
                try { dashboardWasOpen = dashboardWindow != null && dashboardWindow.IsVisible; } catch { }
                if (dashboardWasOpen) arguments += " --show";
                if (sessionManager != null && sessionManager.IsSessionActive && settings.ForcedProfile == "standard") arguments += " --force-always-on";

                Process.Start(new ProcessStartInfo(exe, arguments)
                {
                    UseShellExecute = false,
                    WorkingDirectory = Path.GetDirectoryName(exe) ?? string.Empty
                });
                try
                {
                    AppLog.WriteLine("tray_detection.log",
                        "[Tray] Restart requested (pid " + currentPid.ToString(CultureInfo.InvariantCulture) +
                        " -> " + arguments + ").");
                }
                catch { }
                Dispatcher.BeginInvoke(new Action(ExitApplication));
            }
            catch (Exception ex)
            {
                try { AppLog.WriteLine("tray_crash.log", "[Tray] Restart failed: " + ex); } catch { }
                try
                {
                    MessageBox.Show(LocalizationManager.Get("Loc_TrayRestartFailed") + " " + ex.Message,
                        LocalizationManager.Get("Loc_TrayRestart"), MessageBoxButton.OK, MessageBoxImage.Warning);
                }
                catch { }
            }
        }

        private void UpdateTrayStatus()
        {
            try
            {
                if (sessionManager != null && sessionManager.IsSessionActive)
                {
                    var text = LocalizationManager.Format("Loc_TrayStatusActive", sessionManager.ActiveGameTitle);
                    if (statusMenuItem != null)
                    {
                        statusMenuItem.Text = text;
                        statusMenuItem.ForeColor = Color.FromArgb(52, 211, 153);
                    }
                    if (notifyIcon != null) notifyIcon.Text = text.Length > 63 ? text.Substring(0, 60) + "..." : text;
                }
                else
                {
                    if (statusMenuItem != null)
                    {
                        statusMenuItem.Text = LocalizationManager.Get("Loc_TrayStatusStandby");
                        statusMenuItem.ForeColor = Color.FromArgb(56, 189, 248);
                    }
                    if (notifyIcon != null) notifyIcon.Text = LocalizationManager.Get("Loc_TrayTooltipStandby");
                }
            }
            catch { }
        }

        private GameListWindow dashboardWindow;
        private readonly object windowLock = new object();
        private bool isOpeningDashboard;

        internal static string BuildStartPausedMessage(string gameTitle, string reason)
        {
            var message = LocalizationManager.Format("Loc_NotificationStartPausedBody", gameTitle);
            if (!string.IsNullOrWhiteSpace(reason))
            {
                var readable = reason.StartsWith("Loc_", StringComparison.Ordinal)
                    ? LocalizationManager.Get(reason)
                    : HidHideBusyMessage.TryLocalize(reason) ?? reason;
                message = readable.Trim() + Environment.NewLine + message;
            }
            return message.Length > 255 ? message.Substring(0, 252) + "..." : message;
        }

        private void ShowMainWindow()
        {
            lock (windowLock)
            {
                if (isOpeningDashboard) return;
                isOpeningDashboard = true;
            }
            try
            {
                Dispatcher.Invoke(() =>
                {
                    if (dashboardWindow == null)
                    {
                        var window = new GameListWindow(
                            gameListService, settings, learningService,
                            sessionManager, monitorService, updateChecker,
                            initialTab: "dashboard");
                        window.Closed += (s, e) =>
                        {
                            lock (windowLock)
                            {
                                if (ReferenceEquals(dashboardWindow, window)) dashboardWindow = null;
                            }
                        };
                        lock (windowLock) { dashboardWindow = window; }
                    }

                    var dashboard = dashboardWindow;
                    if (dashboard.WindowState == WindowState.Minimized) dashboard.WindowState = WindowState.Normal;
                    dashboard.Show();
                    dashboard.Activate();
                    dashboard.Focus();
                });
            }
            catch (Exception ex)
            {
                try { AppLog.WriteLine("tray_crash.log", "[ShowMainWindow] " + ex); } catch { }
                GameListWindow failed;
                lock (windowLock)
                {
                    failed = dashboardWindow;
                    dashboardWindow = null;
                }
                try { if (failed != null) failed.Close(); } catch { }
            }
            finally
            {
                lock (windowLock)
                {
                    isOpeningDashboard = false;
                }
            }
        }

        private ControllerTestWindow controllerTestWindow;

        private void ShowControllerTestWindow()
        {
            try
            {
                Dispatcher.Invoke(() =>
                {
                    lock (windowLock)
                    {
                        if (controllerTestWindow != null)
                        {
                            if (controllerTestWindow.WindowState == WindowState.Minimized)
                            {
                                controllerTestWindow.WindowState = WindowState.Normal;
                            }
                            controllerTestWindow.Show();
                            controllerTestWindow.Activate();
                            controllerTestWindow.Focus();
                            return;
                        }

                        controllerTestWindow = new ControllerTestWindow(settings);
                        controllerTestWindow.Closed += (s, e) =>
                        {
                            lock (windowLock)
                            {
                                controllerTestWindow = null;
                            }
                        };

                        controllerTestWindow.Show();
                        controllerTestWindow.Activate();
                        controllerTestWindow.Focus();
                    }
                });
            }
            catch (Exception ex)
            {
                try { AppLog.WriteLine("tray_crash.log", "[ShowControllerTestWindow] " + ex); } catch { }
            }
        }

        private static object[] BuildWidgetRemapEntries(string profile)
        {
            var entries = new System.Collections.Generic.List<object>();
            foreach (var entry in TouchpadRemapGuide.BuildEntries(profile))
            {
                var use = entry.UseKey != null ? LocalizationManager.Get(entry.UseKey) : entry.UseText;
                entries.Add(new System.Collections.Generic.Dictionary<string, object>
                {
                    { "buttons", entry.Buttons },
                    { "hold", entry.Hold },
                    { "holdLabel", LocalizationManager.Get("Loc_TouchpadHoldShort") },
                    { "output", entry.Output.ToString() },
                    { "outputLabel", LocalizationManager.Get(entry.DualSenseKey) },
                    { "use", use ?? string.Empty }
                });
            }
            return entries.ToArray();
        }

        private void ExitApplication()
        {
            if (firmwareGuard != null) firmwareGuard.Dispose();
            CancelStartupBridge();
            if (widgetServer != null) widgetServer.Dispose();
            if (monitorService != null) monitorService.Dispose();
            if (learningService != null) learningService.Dispose();
            if (sessionManager != null) sessionManager.StopSession("Tray exiting");

            if (notifyIcon != null)
            {
                notifyIcon.Visible = false;
                notifyIcon.Dispose();
            }
            if (singleInstanceMutex != null)
            {
                try { singleInstanceMutex.ReleaseMutex(); } catch { }
                singleInstanceMutex.Dispose();
            }
            Shutdown();
        }

        protected override void OnExit(ExitEventArgs e)
        {
            if (firmwareGuard != null) firmwareGuard.Dispose();
            CancelStartupBridge();
            if (showDashboardWait != null) showDashboardWait.Unregister(null);
            if (showDashboardEvent != null) showDashboardEvent.Dispose();
            if (widgetServer != null) widgetServer.Dispose();
            if (monitorService != null) monitorService.Dispose();
            if (learningService != null) learningService.Dispose();
            if (sessionManager != null) sessionManager.StopSession("Tray app closing");
            if (controllerWaiter != null) controllerWaiter.Dispose();
            if (sessionManager != null) sessionManager.Dispose();

            if (notifyIcon != null) notifyIcon.Dispose();
            if (singleInstanceMutex != null) singleInstanceMutex.Dispose();
            base.OnExit(e);
        }
        private static void ModernizeMenuWindow(ToolStripDropDown menu)
        {
            if (menu == null || !menu.IsHandleCreated) return;
            try
            {
                int cornerPreference = NativeMethods.DWMWCP_ROUND;
                NativeMethods.DwmSetWindowAttribute(menu.Handle, NativeMethods.DWMWA_WINDOW_CORNER_PREFERENCE, ref cornerPreference, sizeof(int));
            }
            catch { }
        }
    }

    internal sealed class DarkTrayColorTable : ProfessionalColorTable
    {
        public override Color ToolStripDropDownBackground => Color.FromArgb(36, 36, 36);
        public override Color MenuBorder => Color.FromArgb(36, 36, 36);
        public override Color MenuItemBorder => Color.Transparent;
        public override Color MenuItemSelected => Color.FromArgb(255, 255, 255);
        public override Color MenuItemSelectedGradientBegin => Color.Transparent;
        public override Color MenuItemSelectedGradientEnd => Color.Transparent;
        public override Color MenuItemPressedGradientBegin => Color.Transparent;
        public override Color MenuItemPressedGradientEnd => Color.Transparent;
        public override Color ImageMarginGradientBegin => Color.FromArgb(36, 36, 36);
        public override Color ImageMarginGradientMiddle => Color.FromArgb(36, 36, 36);
        public override Color ImageMarginGradientEnd => Color.FromArgb(36, 36, 36);
        public override Color SeparatorDark => Color.FromArgb(56, 56, 56);
        public override Color SeparatorLight => Color.Transparent;
        public override Color CheckBackground => Color.Transparent;
        public override Color CheckSelectedBackground => Color.Transparent;
        public override Color CheckPressedBackground => Color.Transparent;
    }

    internal sealed class DarkTrayMenuRenderer : ToolStripProfessionalRenderer
    {
        public DarkTrayMenuRenderer() : base(new DarkTrayColorTable())
        {
            RoundedEdges = true;
        }

        protected override void OnRenderToolStripBorder(ToolStripRenderEventArgs e)
        {
        }

        protected override void OnRenderSeparator(ToolStripSeparatorRenderEventArgs e)
        {
            int y = e.Item.Height / 2;
            int startX = 14;
            int endX = e.Item.Width - 14;
            using (var pen = new Pen(Color.FromArgb(56, 56, 56), 1f))
            {
                e.Graphics.DrawLine(pen, startX, y, endX, y);
            }
        }

        protected override void OnRenderItemText(ToolStripItemTextRenderEventArgs e)
        {
            if (e.Item.Tag as string == "statusHeader")
            {
                e.TextColor = e.Item.ForeColor.IsEmpty || e.Item.ForeColor == System.Drawing.SystemColors.ControlText
                    ? Color.FromArgb(160, 165, 175)
                    : e.Item.ForeColor;
            }
            else if (!e.Item.Enabled)
            {
                e.TextColor = Color.FromArgb(130, 130, 130);
            }
            else
            {
                e.TextColor = Color.FromArgb(250, 250, 250);
            }
            base.OnRenderItemText(e);
        }

        protected override void OnRenderMenuItemBackground(ToolStripItemRenderEventArgs e)
        {
            if (e.Item.Selected && e.Item.Enabled)
            {
                e.Graphics.SmoothingMode = SmoothingMode.AntiAlias;
                var rect = new Rectangle(4, 1, e.Item.Width - 8, e.Item.Height - 2);
                using (var path = CreateRoundedPath(rect, 4))
                using (var brush = new SolidBrush(Color.FromArgb(20, 255, 255, 255)))
                {
                    e.Graphics.FillPath(brush, path);
                }
            }
            else
            {
                base.OnRenderMenuItemBackground(e);
            }
        }

        private static GraphicsPath CreateRoundedPath(Rectangle rect, int radius)
        {
            var path = new GraphicsPath();
            int diameter = radius * 2;
            var arc = new Rectangle(rect.Location, new System.Drawing.Size(diameter, diameter));

            path.AddArc(arc, 180, 90);
            arc.X = rect.Right - diameter;
            path.AddArc(arc, 270, 90);
            arc.Y = rect.Bottom - diameter;
            path.AddArc(arc, 0, 90);
            arc.X = rect.Left;
            path.AddArc(arc, 90, 90);
            path.CloseFigure();
            return path;
        }
    }
}
