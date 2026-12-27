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
        private ToolStripMenuItem firmwarePauseMenuItem;
        private const string FirmwareUpdateStopReason = "Firmware update mode";
        private readonly object firmwareModeGate = new object();
        private int firmwareModeGeneration;
        private bool firmwareUpdateDialogOpen;
        private bool firmwareExitInProgress;
        private string firmwareExitLaunchTarget;
        private bool firmwareExitLaunchDesktop;

        private TraySettings settings;
        private CloudGameListService gameListService;
        private EngineSessionManager sessionManager;
        private WidgetControlServer widgetServer;
        private ExecutableLearningService learningService;
        private ProcessMonitorService monitorService;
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
                var startupOptions = TrayStartupOptions.Parse(e.Args);
                startupOptions.ApplyTo(settings);

                gameListService = new CloudGameListService();
                gameListService.Initialize();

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
                updateChecker = new UpdateCheckerService(settings);
                bool updateAttemptPending = !string.IsNullOrEmpty(settings.UpdateAttemptVersion);
                string failedUpdateVersion = settings.ResolveUpdateAttempt(updateChecker.GetCurrentVersion());
                if (updateAttemptPending) settings.Save();

                StartupDiagnostics.Mark("learning");
                learningService.InitializeAsync();

                StartupDiagnostics.Mark("tray-icon");
                InitializeNotifyIcon();
                FirmwareUpdateGuard.StateChanged += OnFirmwareUpdateModeChanged;
                FirmwareUpdateGuard.Start();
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
                    Dispatcher.BeginInvoke(new Action(() =>
                    {
                        try { UpdateTrayStatus(); } catch { }
                    }));
                };

                sessionManager.SessionStopped += (reason) =>
                {
                    Dispatcher.BeginInvoke(new Action(() =>
                    {
                        try
                        {
                            UpdateTrayStatus();
                            if (sessionManager.Recovery.Pending && settings.EnableNotifications && notifyIcon != null)
                                notifyIcon.ShowBalloonTip(4000, "ApexSenseBridge", LocalizationManager.Get("Loc_RecoveryNotification"), ToolTipIcon.Warning);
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
                    if (!sessionManager.StartSession(sessionTitle, "standard", settings, out error))
                    {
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

            string statusText = FirmwareUpdateGuard.IsActive
                ? LocalizationManager.Get("Loc_TrayStatusFirmwarePause")
                : ((sessionManager != null && sessionManager.IsSessionActive)
                    ? LocalizationManager.Format("Loc_TrayStatusActive", sessionManager.ActiveGameTitle)
                    : LocalizationManager.Get("Loc_TrayStatusStandby"));

            statusMenuItem = new ToolStripMenuItem(statusText);
            statusMenuItem.Enabled = false;
            statusMenuItem.Tag = "statusHeader";
            statusMenuItem.ForeColor = FirmwareUpdateGuard.IsActive
                ? Color.FromArgb(251, 191, 36)
                : ((sessionManager != null && sessionManager.IsSessionActive)
                    ? Color.FromArgb(52, 211, 153)
                    : Color.FromArgb(160, 165, 175));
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

            var firmwareUpdateItem = new ToolStripMenuItem(LocalizationManager.Get("Loc_TrayFirmwareUpdate"), null, (s, e) => ShowFirmwareUpdateDialog());
            firmwareUpdateItem.Padding = new System.Windows.Forms.Padding(8, 7, 8, 7);
            firmwareUpdateItem.ToolTipText = LocalizationManager.Get("Loc_FirmwareUpdateHint");
            contextMenu.Items.Add(firmwareUpdateItem);

            firmwarePauseMenuItem = new ToolStripMenuItem(LocalizationManager.Get("Loc_TrayFirmwarePause"), null, (s, e) =>
            {
                // Manual fallback for an updater we cannot recognise. Automatic
                // pause on Space Station / FirmwareConsole needs no click.
                FirmwareUpdateGuard.SetManualPause(!FirmwareUpdateGuard.ManualHold);
                var item = s as ToolStripMenuItem;
                if (item != null) item.Checked = FirmwareUpdateGuard.ManualHold;
                UpdateTrayStatus();
            });
            firmwarePauseMenuItem.Checked = FirmwareUpdateGuard.ManualHold;
            firmwarePauseMenuItem.ToolTipText = LocalizationManager.Get("Loc_TrayFirmwarePauseHint");
            firmwarePauseMenuItem.Padding = new System.Windows.Forms.Padding(8, 7, 8, 7);
            contextMenu.Items.Add(firmwarePauseMenuItem);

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

        internal void ShowFirmwareUpdateDialog()
        {
            try
            {
                if (Dispatcher.CheckAccess()) ShowFirmwareUpdateDialogCore();
                else Dispatcher.BeginInvoke(new Action(ShowFirmwareUpdateDialogCore));
            }
            catch (Exception ex)
            {
                try { AppLog.WriteLine("tray_crash.log", "[FirmwareUpdate] Open failed: " + ex); } catch { }
            }
        }

        private void ShowFirmwareUpdateDialogCore()
        {
            if (firmwareUpdateDialogOpen || firmwareExitInProgress) return;
            firmwareUpdateDialogOpen = true;
            try
            {
                var service = new FirmwareUpdateService(() =>
                    BridgeSession.ReadActiveSession() != null ||
                    (sessionManager != null && (sessionManager.IsSessionActive || sessionManager.IsBusy)));
                var dialog = new FirmwareUpdateWindow(service);
                Window owner = null;
                if (Application.Current != null)
                {
                    foreach (Window candidate in Application.Current.Windows)
                    {
                        if (candidate.IsVisible && candidate.IsActive && !ReferenceEquals(candidate, dialog))
                        {
                            owner = candidate;
                            break;
                        }
                    }
                }
                if (owner == null && dashboardWindow != null && dashboardWindow.IsVisible) owner = dashboardWindow;
                if (owner != null)
                {
                    dialog.Owner = owner;
                    dialog.WindowStartupLocation = WindowStartupLocation.CenterOwner;
                }
                try { AppLog.WriteLine("tray_detection.log", "[FirmwareUpdate] Firmware update check dialog opened."); } catch { }
                dialog.ShowDialog();
                if (dialog.Choice == FirmwareUpdateLaunch.None) return;

                bool openDesktop = dialog.Choice == FirmwareUpdateLaunch.SpaceStation;
                string spaceStationPath = service.SpaceStationPath;
                if (openDesktop && !string.IsNullOrWhiteSpace(spaceStationPath) && File.Exists(spaceStationPath))
                {
                    firmwareExitLaunchTarget = spaceStationPath;
                    firmwareExitLaunchDesktop = true;
                }
                else
                {
                    firmwareExitLaunchTarget = service.SpaceStationWebUrl;
                    firmwareExitLaunchDesktop = false;
                }
                try
                {
                    AppLog.WriteLine("tray_detection.log",
                        "[FirmwareUpdate] User chose " + (firmwareExitLaunchDesktop ? "Space Station app" : "browser") +
                        ". Fully closing ApexSenseBridge before launch: " + firmwareExitLaunchTarget);
                }
                catch { }
                Dispatcher.BeginInvoke(new Action(ExitApplication));
            }
            catch (Exception ex)
            {
                try { AppLog.WriteLine("tray_crash.log", "[FirmwareUpdate] Dialog failed: " + ex); } catch { }
                try { MessageBox.Show(ex.Message, LocalizationManager.Get("Loc_FirmwareUpdateErrorTitle"), MessageBoxButton.OK, MessageBoxImage.Error); } catch { }
            }
            finally
            {
                firmwareUpdateDialogOpen = false;
            }
        }

        private static void WaitForEngineProcessesExit(int timeoutMilliseconds)
        {
            var stopwatch = System.Diagnostics.Stopwatch.StartNew();
            while (stopwatch.ElapsedMilliseconds < timeoutMilliseconds)
            {
                Process[] remaining = null;
                try { remaining = Process.GetProcessesByName("ApexSenseBridge"); } catch { }
                if (remaining == null || remaining.Length == 0) return;
                for (int i = 0; i < remaining.Length; i++) { try { remaining[i].Dispose(); } catch { } }
                Thread.Sleep(200);
            }
            try
            {
                foreach (Process leftover in Process.GetProcessesByName("ApexSenseBridge"))
                {
                    try { leftover.Kill(); } catch { }
                    try { leftover.Dispose(); } catch { }
                }
            }
            catch { }
            Thread.Sleep(150);
        }

        private void LaunchFirmwareTargetAfterExit()
        {
            string target = firmwareExitLaunchTarget;
            if (string.IsNullOrWhiteSpace(target)) return;
            var startInfo = new ProcessStartInfo(target) { UseShellExecute = true };
            if (firmwareExitLaunchDesktop)
            {
                try { startInfo.WorkingDirectory = Path.GetDirectoryName(target); } catch { }
            }
            Process.Start(startInfo);
            try
            {
                AppLog.WriteLine("tray_detection.log",
                    "[FirmwareUpdate] ApexSenseBridge fully closed; launched " +
                    (firmwareExitLaunchDesktop ? "Space Station app" : "browser") + ": " + target);
            }
            catch { }
        }

        private void OnFirmwareUpdateModeChanged(bool active)
        {
            // May be called from the guard timer thread (automatic detection) or
            // from the UI thread (manual tray toggle). Queue the heavy work so a
            // tap on the menu never blocks while helper processes are stopping.
            try
            {
                int generation = Interlocked.Increment(ref firmwareModeGeneration);
                bool autoAtPause = FirmwareUpdateGuard.AutoDetected;
                string source = FirmwareUpdateGuard.DetectedSource;
                ThreadPool.QueueUserWorkItem(_ => ApplyFirmwareUpdateMode(active, autoAtPause, source, generation));
            }
            catch (Exception ex)
            {
                try { AppLog.WriteLine("tray_crash.log", "[FirmwareMode] Queue failed: " + ex); } catch { }
            }
        }

        private void ApplyFirmwareUpdateMode(bool active, bool autoAtPause, string source, int generation)
        {
            lock (firmwareModeGate)
            {
                if (generation != Volatile.Read(ref firmwareModeGeneration)) return;
                try
                {
                    if (active)
                    {
                        AppLog.WriteLine("tray_detection.log",
                            "[FirmwareMode] Paused for gamepad firmware/utility: auto=" + autoAtPause +
                            " source='" + (source ?? string.Empty) + "'. Stopping bridge and background helpers.");
                        // Stop the background HID consumers first; the bridge may
                        // still be running and will be stopped right after. Their
                        // own holds keep them down until both the bridge and the
                        // firmware mode have ended.
                        try
                        {
                            if (sessionManager != null && (sessionManager.IsSessionActive || sessionManager.IsBusy))
                                sessionManager.StopSession(FirmwareUpdateStopReason);
                        }
                        catch { }
                        Dispatcher.BeginInvoke(new Action(() =>
                        {
                            try
                            {
                                UpdateTrayStatus();
                                if (settings != null && settings.EnableNotifications && notifyIcon != null)
                                {
                                    string bodyKey = autoAtPause
                                        ? "Loc_NotificationFirmwarePauseBody"
                                        : "Loc_NotificationFirmwarePauseManualBody";
                                    notifyIcon.ShowBalloonTip(
                                        7000,
                                        LocalizationManager.Get("Loc_NotificationFirmwarePauseTitle"),
                                        LocalizationManager.Get(bodyKey),
                                        ToolTipIcon.Info);
                                }
                            }
                            catch { }
                        }));
                    }
                    else
                    {
                        AppLog.WriteLine("tray_detection.log",
                            "[FirmwareMode] Firmware/utility closed. Restoring background helpers and detection.");
                        try { if (monitorService != null) monitorService.ForceCheck(); } catch { }
                        Dispatcher.BeginInvoke(new Action(() =>
                        {
                            try
                            {
                                UpdateTrayStatus();
                                if (settings != null && settings.EnableNotifications && notifyIcon != null)
                                {
                                    notifyIcon.ShowBalloonTip(
                                        5000,
                                        LocalizationManager.Get("Loc_NotificationFirmwareResumeTitle"),
                                        LocalizationManager.Get("Loc_NotificationFirmwareResumeBody"),
                                        ToolTipIcon.Info);
                                }
                            }
                            catch { }
                        }));
                    }
                }
                catch (Exception ex)
                {
                    try { AppLog.WriteLine("tray_crash.log", "[FirmwareMode] Apply failed: " + ex); } catch { }
                }
            }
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
                if (firmwarePauseMenuItem != null)
                    firmwarePauseMenuItem.Checked = FirmwareUpdateGuard.ManualHold;
                if (FirmwareUpdateGuard.IsActive)
                {
                    if (statusMenuItem != null)
                    {
                        statusMenuItem.Text = LocalizationManager.Get("Loc_TrayStatusFirmwarePause");
                        statusMenuItem.ForeColor = Color.FromArgb(251, 191, 36);
                    }
                    if (notifyIcon != null)
                        notifyIcon.Text = LocalizationManager.Get("Loc_TrayTooltipFirmwarePause");
                    return;
                }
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
            try
            {
                lock (windowLock)
                {
                    if (isOpeningDashboard) return;

                    if (dashboardWindow != null)
                    {
                        if (dashboardWindow.WindowState == WindowState.Minimized)
                        {
                            dashboardWindow.WindowState = WindowState.Normal;
                        }
                        dashboardWindow.Show();
                        dashboardWindow.Activate();
                        dashboardWindow.Focus();
                        return;
                    }

                    isOpeningDashboard = true;
                }

                Dispatcher.Invoke(() =>
                {
                    lock (windowLock)
                    {
                        if (dashboardWindow == null)
                        {
                            dashboardWindow = new GameListWindow(
                                gameListService, settings, learningService,
                                sessionManager, monitorService, updateChecker,
                                initialTab: "dashboard");

                            dashboardWindow.Closed += (s, e) =>
                            {
                                lock (windowLock)
                                {
                                    dashboardWindow = null;
                                }
                            };
                        }

                        if (dashboardWindow.WindowState == WindowState.Minimized)
                        {
                            dashboardWindow.WindowState = WindowState.Normal;
                        }
                        dashboardWindow.Show();
                        dashboardWindow.Activate();
                        dashboardWindow.Focus();
                    }
                });
            }
            catch (Exception ex)
            {
                try { AppLog.WriteLine("tray_crash.log", "[ShowMainWindow] " + ex); } catch { }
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
            bool launchingFirmwareTool = !string.IsNullOrWhiteSpace(firmwareExitLaunchTarget);
            if (launchingFirmwareTool)
            {
                if (firmwareExitInProgress) return;
                firmwareExitInProgress = true;
                // Treated like a session ending: no physical reconnect and no
                // helper restart while the controller is handed over to Flydigi.
            }
            try { FirmwareUpdateGuard.StateChanged -= OnFirmwareUpdateModeChanged; } catch { }
            try { FirmwareUpdateGuard.Stop(); } catch { }
            try { if (dashboardWindow != null && dashboardWindow.IsVisible) dashboardWindow.Close(); } catch { }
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
            if (launchingFirmwareTool)
            {
                // "Close ASB completely": no bridge, helper, Tray or hidden
                // engine child may stay alive while Space Station opens the
                // controller for flashing.
                try { WaitForEngineProcessesExit(4000); } catch { }
                try { LaunchFirmwareTargetAfterExit(); } catch (Exception ex)
                {
                    try { AppLog.WriteLine("tray_crash.log", "[FirmwareUpdate] Launch after exit failed: " + ex); } catch { }
                }
            }
            Shutdown();
        }

        protected override void OnExit(ExitEventArgs e)
        {
            try { FirmwareUpdateGuard.StateChanged -= OnFirmwareUpdateModeChanged; } catch { }
            try { FirmwareUpdateGuard.Stop(); } catch { }
            if (showDashboardWait != null) showDashboardWait.Unregister(null);
            if (showDashboardEvent != null) showDashboardEvent.Dispose();
            if (widgetServer != null) widgetServer.Dispose();
            if (monitorService != null) monitorService.Dispose();
            if (learningService != null) learningService.Dispose();
            if (sessionManager != null) sessionManager.StopSession("Tray app closing");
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
