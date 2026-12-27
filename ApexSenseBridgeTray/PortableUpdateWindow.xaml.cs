using ApexSenseBridgeTray.Common;
using ApexSenseBridgeTray.Models;
using ApexSenseBridgeTray.Services;
using System;
using System.Diagnostics;
using System.IO;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Input;
using System.Windows.Media;

namespace ApexSenseBridgeTray
{
    /// <summary>
    /// Themed progress window shown by the temporary helper copy of the Tray
    /// while it downloads, verifies, extracts and applies the portable ZIP.
    /// </summary>
    public partial class PortableUpdateWindow : Window
    {
        private readonly PortableUpdateRequest request;
        private bool closeAllowed;
        private bool finished;

        public bool Succeeded { get; private set; }
        public string ErrorMessage { get; private set; }

        public PortableUpdateWindow(PortableUpdateRequest request)
        {
            InitializeComponent();
            WindowCorners.ApplyRounded(this);
            this.request = request;
            TxtStatus.Text = LocalizationManager.Get("Loc_PortableUpdateWaiting");
        }

        private async void OnWindowLoaded(object sender, RoutedEventArgs e)
        {
            try
            {
                await PortableUpdateService.ExecuteAsync(request, Report);
                Succeeded = true;
                finished = true;
                closeAllowed = true;
                await Task.Delay(900);
                Close();
            }
            catch (Exception ex)
            {
                ErrorMessage = ex.Message;
                finished = true;
                closeAllowed = true;
                try { Progress.Foreground = Freeze("#FCA5A5"); } catch { }
                Report(LocalizationManager.Get("Loc_PortableUpdateErrorTitle"),
                    string.Format(LocalizationManager.Get("Loc_PortableUpdateFailed"), ex.Message), 0);
                TxtPercent.Text = string.Empty;
                BtnClose.Visibility = Visibility.Visible;
                try { AppLog.WriteLine("portable_update.log", "Portable update failed: " + ex); } catch { }
            }
        }

        private static Brush Freeze(string hex)
        {
            var brush = new SolidColorBrush((Color)ColorConverter.ConvertFromString(hex));
            brush.Freeze();
            return brush;
        }

        private void Report(string status, string detail, double percent)
        {
            if (!Dispatcher.CheckAccess())
            {
                Dispatcher.BeginInvoke(new Action(delegate { Report(status, detail, percent); }));
                return;
            }
            TxtStatus.Text = status ?? string.Empty;
            TxtDetail.Text = detail ?? string.Empty;
            Progress.Value = Math.Max(0, Math.Min(100, percent));
            TxtPercent.Text = Math.Max(0, Math.Min(100, (int)Math.Round(percent))) + " %";
            TxtStep.Text = string.Empty;
        }

        private void OnHeaderMouseLeftButtonDown(object sender, MouseButtonEventArgs e)
        {
            if (e.ButtonState != MouseButtonState.Pressed) return;
            try { DragMove(); } catch { }
        }

        private void OnPreviewKeyDown(object sender, KeyEventArgs e)
        {
            if (e.Key == Key.Escape && closeAllowed)
            {
                e.Handled = true;
                Close();
            }
        }

        private void OnWindowClosing(object sender, System.ComponentModel.CancelEventArgs e)
        {
            if (!closeAllowed) e.Cancel = true;
        }

        private void OnCloseClick(object sender, RoutedEventArgs e)
        {
            closeAllowed = true;
            Close();
        }
    }

    internal static class PortableUpdateHelper
    {
        public static int Run(string requestPath)
        {
            PortableUpdateRequest request = null;
            try
            {
                TraySettings settings = TraySettings.Load();
                LocalizationManager.Initialize(settings.Language);
                ThemeManager.Initialize();
                request = PortableUpdateService.TryReadRequest(requestPath);
                PortableUpdateService.ValidateRequest(request);
                var window = new PortableUpdateWindow(request);
                window.ShowDialog();
                if (window.Succeeded) return 0;
                Relaunch(request);
                return 1;
            }
            catch (Exception ex)
            {
                try
                {
                    UpdateDialog.ShowError(LocalizationManager.Get("Loc_PortableUpdateErrorTitle"),
                        LocalizationManager.Format("Loc_PortableUpdateFailed", ex.Message),
                        LocalizationManager.Get("Loc_PortableUpdateSubtitle"));
                }
                catch
                {
                }
                try { if (request != null) Relaunch(request); } catch { }
                return 1;
            }
            finally
            {
                try { if (!string.IsNullOrWhiteSpace(requestPath) && File.Exists(requestPath)) File.Delete(requestPath); }
                catch { }
            }
        }

        private static void Relaunch(PortableUpdateRequest request)
        {
            try
            {
                if (request == null || !request.Relaunch || string.IsNullOrWhiteSpace(request.InstallDirectory)) return;
                string tray = Path.Combine(request.InstallDirectory, "ApexSenseBridgeTray.exe");
                if (!File.Exists(tray)) return;
                Process.Start(new ProcessStartInfo(tray)
                {
                    UseShellExecute = true,
                    WorkingDirectory = request.InstallDirectory
                });
            }
            catch
            {
            }
        }
    }
}
