using Microsoft.Win32;
using System;
using System.IO;
using System.Reflection;

namespace ApexSenseBridgeTray.Services
{
    /// <summary>
    /// Per-user Windows startup registration. The Tray is launched without
    /// arguments: it starts in the notification area and does not open the
    /// dashboard unless the user clicks it.
    /// </summary>
    internal static class StartupRegistrationService
    {
        private const string RunKeyPath = @"Software\Microsoft\Windows\CurrentVersion\Run";
        internal const string ValueName = "ApexSenseBridge Extended";

        public static string CurrentTrayExecutable()
        {
            try
            {
                string location = Assembly.GetExecutingAssembly().Location;
                return string.IsNullOrWhiteSpace(location) ? string.Empty : Path.GetFullPath(location);
            }
            catch
            {
                return string.Empty;
            }
        }

        internal static string QuotePath(string path)
        {
            return "\"" + path + "\"";
        }

        public static bool TrySetEnabled(bool enabled, out string error)
        {
            error = null;
            try
            {
                string executable = CurrentTrayExecutable();
                if (enabled && string.IsNullOrWhiteSpace(executable))
                {
                    error = "The Tray executable path is unavailable.";
                    return false;
                }
                using (RegistryKey key = Registry.CurrentUser.CreateSubKey(RunKeyPath))
                {
                    if (key == null)
                    {
                        error = "The current-user Run key is unavailable.";
                        return false;
                    }
                    if (enabled)
                    {
                        key.SetValue(ValueName, QuotePath(executable), RegistryValueKind.String);
                    }
                    else if (key.GetValue(ValueName) != null)
                    {
                        key.DeleteValue(ValueName, false);
                    }
                }
                return true;
            }
            catch (Exception ex)
            {
                error = ex.Message;
                return false;
            }
        }

        public static bool IsEnabled()
        {
            try
            {
                using (RegistryKey key = Registry.CurrentUser.OpenSubKey(RunKeyPath, false))
                {
                    return key != null && key.GetValue(ValueName) != null;
                }
            }
            catch
            {
                return false;
            }
        }

        /// <summary>
        /// Keep the registry entry in sync with the saved preference. Called on
        /// startup so moving the portable folder updates the path; a disabled
        /// preference removes a stale entry. Failures are ignored: settings and
        /// registry are best-effort here and the toggle reports write errors.
        /// </summary>
        public static void Reconcile(bool enabled)
        {
            try
            {
                string ignored;
                TrySetEnabled(enabled, out ignored);
            }
            catch
            {
            }
        }
    }
}
