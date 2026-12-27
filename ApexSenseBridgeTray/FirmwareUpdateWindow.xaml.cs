using ApexSenseBridgeTray.Common;
using ApexSenseBridgeTray.Services;
using System;
using System.Threading;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;

namespace ApexSenseBridgeTray
{
    public enum FirmwareUpdateLaunch
    {
        None,
        SpaceStation,
        Browser
    }

    /// <summary>
    /// Checks Flydigi's firmware service for an APEX 6 Pro update and, when one
    /// is available, offers to fully close ApexSenseBridge and open either the
    /// installed Space Station app or its web version in the default browser.
    /// The firmware upgrade itself is performed by Flydigi's utility; this
    /// dialog only reads the current/latest versions and gets ASB out of HID's
    /// way before the user starts the flash.
    /// </summary>
    public partial class FirmwareUpdateWindow : Window
    {
        private readonly FirmwareUpdateService service;
        private readonly string currentVersionOverride;
        private bool closed;
        private bool checking;

        public FirmwareUpdateLaunch Choice { get; private set; }

        public FirmwareUpdateWindow(FirmwareUpdateService service, string currentVersionOverride = null)
        {
            InitializeComponent();
            WindowCorners.ApplyRounded(this);
            this.service = service ?? new FirmwareUpdateService();
            this.currentVersionOverride = currentVersionOverride;
            TxtTitle.Text = LocalizationManager.Get("Loc_FirmwareUpdateTitle");
            TxtSubtitle.Text = LocalizationManager.Get("Loc_FirmwareUpdateSubtitle");
            Title = TxtTitle.Text;
            Loaded += OnLoaded;
        }

        public FirmwareUpdateService Service { get { return service; } }

        private void OnLoaded(object sender, RoutedEventArgs e)
        {
            try { Activate(); } catch { }
            StartCheck();
        }

        private void StartCheck()
        {
            if (checking || closed) return;
            checking = true;
            Choice = FirmwareUpdateLaunch.None;
            ShowLoading();
            var dispatcher = Dispatcher;
            ThreadPool.QueueUserWorkItem(_ =>
            {
                FirmwareUpdateResult result;
                try
                {
                    result = service.Check(currentVersionOverride);
                }
                catch (Exception ex)
                {
                    result = new FirmwareUpdateResult
                    {
                        Status = FirmwareCheckStatus.Error,
                        ErrorDetail = ex.Message,
                        SpaceStationPath = service.SpaceStationPath
                    };
                }
                try
                {
                    try { AppLog.WriteLine("tray_detection.log", "[FirmwareUpdate] Check finished: " + (result != null ? result.Status.ToString() : "null")); } catch { }
                    dispatcher.BeginInvoke(new Action(() =>
                    {
                        checking = false;
                        if (closed || result == null) return;
                        try
                        {
                            ApplyResult(result);
                            try { AppLog.WriteLine("tray_detection.log", "[FirmwareUpdate] Dialog rendered: " + result.Status); } catch { }
                        }
                        catch (Exception ex)
                        {
                            try { AppLog.WriteLine("tray_crash.log", "[FirmwareUpdate] ApplyResult failed: " + ex); } catch { }
                        }
                    }));
                }
                catch (Exception ex)
                {
                    try { AppLog.WriteLine("tray_crash.log", "[FirmwareUpdate] Dispatcher callback queue failed: " + ex); } catch { }
                }
            });
        }

        private void ShowLoading()
        {
            TxtStatus.Text = LocalizationManager.Get("Loc_FirmwareUpdateChecking");
            TxtVersions.Visibility = Visibility.Collapsed;
            TxtVersions.Text = string.Empty;
            TxtMessage.Text = LocalizationManager.Get("Loc_FirmwareUpdateCheckingHint");
            NotesSection.Visibility = Visibility.Collapsed;
            TxtNotes.Text = string.Empty;
            BtnRetry.Visibility = Visibility.Collapsed;
            BtnBrowser.Visibility = Visibility.Collapsed;
            BtnSpaceStation.Visibility = Visibility.Collapsed;
            BtnClose.Content = LocalizationManager.Get("Loc_FirmwareUpdateClose");
            BtnClose.IsEnabled = true;
        }

        private void ApplyResult(FirmwareUpdateResult result)
        {
            BtnRetry.Visibility = Visibility.Collapsed;
            BtnBrowser.Visibility = Visibility.Collapsed;
            BtnSpaceStation.Visibility = Visibility.Collapsed;
            NotesSection.Visibility = Visibility.Collapsed;
            TxtNotes.Text = string.Empty;
            TxtVersions.Visibility = Visibility.Collapsed;
            TxtVersions.Text = string.Empty;
            BtnClose.Content = LocalizationManager.Get("Loc_FirmwareUpdateClose");
            BtnClose.IsEnabled = true;

            switch (result.Status)
            {
                case FirmwareCheckStatus.UpdateAvailable:
                    TxtStatus.Text = LocalizationManager.Get("Loc_FirmwareUpdateAvailableTitle");
                    TxtVersions.Text = result.IsScreenUpdate
                        ? string.Format("{0}  →  {1}", LocalizationManager.Get("Loc_FirmwareUpdateScreenPart"), result.LatestVersion)
                        : string.Format("{0}  →  {1}", result.CurrentVersion, result.LatestVersion);
                    TxtVersions.Visibility = Visibility.Visible;
                    TxtMessage.Text = LocalizationManager.Get("Loc_FirmwareUpdateAvailableBody");
                    if (!string.IsNullOrWhiteSpace(result.ReleaseNotes))
                    {
                        TxtNotesTitle.Text = LocalizationManager.Format("Loc_FirmwareUpdateNotesTitle", result.LatestVersion);
                        TxtNotes.Text = result.ReleaseNotes;
                        NotesSection.Visibility = Visibility.Visible;
                    }
                    bool hasSpaceStation = result.HasSpaceStation;
                    BtnSpaceStation.Content = LocalizationManager.Get("Loc_FirmwareUpdateOpenSpaceStation");
                    BtnBrowser.Content = LocalizationManager.Get("Loc_FirmwareUpdateOpenBrowser");
                    BtnClose.Content = LocalizationManager.Get("Loc_FirmwareUpdateCancel");
                    BtnSpaceStation.Visibility = hasSpaceStation ? Visibility.Visible : Visibility.Collapsed;
                    BtnBrowser.Visibility = Visibility.Visible;
                    if (hasSpaceStation)
                    {
                        BtnSpaceStation.Style = (Style)FindResource("DialogButton");
                        BtnBrowser.Style = (Style)FindResource("DialogSecondaryButton");
                    }
                    else
                    {
                        BtnBrowser.Style = (Style)FindResource("DialogButton");
                    }
                    break;

                case FirmwareCheckStatus.UpToDate:
                    TxtStatus.Text = LocalizationManager.Get("Loc_FirmwareUpdateUpToDateTitle");
                    TxtVersions.Text = result.CurrentVersion ?? string.Empty;
                    TxtVersions.Visibility = Visibility.Visible;
                    TxtMessage.Text = LocalizationManager.Format("Loc_FirmwareUpdateUpToDateBody",
                        result.CurrentVersion ?? "—");
                    BtnRetry.Content = LocalizationManager.Get("Loc_FirmwareUpdateRetry");
                    BtnRetry.Style = (Style)FindResource("DialogButton");
                    BtnRetry.Visibility = Visibility.Visible;
                    break;

                case FirmwareCheckStatus.BridgeActive:
                    TxtStatus.Text = LocalizationManager.Get("Loc_FirmwareUpdateBridgeActiveTitle");
                    TxtMessage.Text = LocalizationManager.Get("Loc_FirmwareUpdateBridgeActiveBody");
                    BtnRetry.Content = LocalizationManager.Get("Loc_FirmwareUpdateRetry");
                    BtnRetry.Style = (Style)FindResource("DialogButton");
                    BtnRetry.Visibility = Visibility.Visible;
                    break;

                case FirmwareCheckStatus.NoController:
                    TxtStatus.Text = LocalizationManager.Get("Loc_FirmwareUpdateNoControllerTitle");
                    TxtMessage.Text = LocalizationManager.Get("Loc_FirmwareUpdateNoControllerBody");
                    BtnRetry.Content = LocalizationManager.Get("Loc_FirmwareUpdateRetry");
                    BtnRetry.Style = (Style)FindResource("DialogButton");
                    BtnRetry.Visibility = Visibility.Visible;
                    break;

                case FirmwareCheckStatus.Unsupported:
                    TxtStatus.Text = LocalizationManager.Get("Loc_FirmwareUpdateUnsupportedTitle");
                    TxtMessage.Text = LocalizationManager.Get("Loc_FirmwareUpdateUnsupportedBody");
                    break;

                default:
                    TxtStatus.Text = LocalizationManager.Get("Loc_FirmwareUpdateErrorTitle");
                    string detail = string.IsNullOrWhiteSpace(result.ErrorDetail) ? string.Empty : result.ErrorDetail.Trim();
                    TxtMessage.Text = LocalizationManager.Get("Loc_FirmwareUpdateErrorBody") +
                        (detail.Length > 0 ? Environment.NewLine + Environment.NewLine + detail : string.Empty);
                    BtnRetry.Content = LocalizationManager.Get("Loc_FirmwareUpdateRetry");
                    BtnRetry.Style = (Style)FindResource("DialogButton");
                    BtnRetry.Visibility = Visibility.Visible;
                    break;
            }
        }

        private void OnRetryClick(object sender, RoutedEventArgs e)
        {
            StartCheck();
        }

        private void OnSpaceStationClick(object sender, RoutedEventArgs e)
        {
            if (checking) return;
            Choice = FirmwareUpdateLaunch.SpaceStation;
            Close();
        }

        private void OnBrowserClick(object sender, RoutedEventArgs e)
        {
            if (checking) return;
            Choice = FirmwareUpdateLaunch.Browser;
            Close();
        }

        private void OnCloseClick(object sender, RoutedEventArgs e)
        {
            Close();
        }

        private void OnPreviewKeyDown(object sender, KeyEventArgs e)
        {
            if (e.Key == Key.Escape)
            {
                e.Handled = true;
                Close();
                return;
            }
            if (e.Key == Key.Enter && !checking)
            {
                if (BtnSpaceStation.Visibility == Visibility.Visible)
                {
                    e.Handled = true;
                    OnSpaceStationClick(BtnSpaceStation, null);
                }
                else if (BtnBrowser.Visibility == Visibility.Visible)
                {
                    e.Handled = true;
                    OnBrowserClick(BtnBrowser, null);
                }
                else if (BtnRetry.Visibility == Visibility.Visible)
                {
                    e.Handled = true;
                    OnRetryClick(BtnRetry, null);
                }
            }
        }

        protected override void OnClosed(EventArgs e)
        {
            closed = true;
            base.OnClosed(e);
        }

        private void OnHeaderMouseLeftButtonDown(object sender, MouseButtonEventArgs e)
        {
            if (e.LeftButton == MouseButtonState.Pressed)
            {
                try { DragMove(); } catch { }
            }
        }

        private void OnNotesMouseWheel(object sender, MouseWheelEventArgs e)
        {
            try
            {
                NotesScroll.ScrollToVerticalOffset(NotesScroll.VerticalOffset - e.Delta / 3.0);
                e.Handled = true;
            }
            catch { }
        }
    }
}
