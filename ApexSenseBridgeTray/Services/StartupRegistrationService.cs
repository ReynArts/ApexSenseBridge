using Microsoft.Win32;
using System;
using System.IO;
using System.Reflection;

namespace ApexSenseBridgeTray.Services
{
    internal static class StartupRegistrationService
    {
        internal const string ValueName = "ApexSenseBridgeTray";
        private const string RunKeyPath = @"Software\Microsoft\Windows\CurrentVersion\Run";
        private const string ApprovedKeyPath = @"Software\Microsoft\Windows\CurrentVersion\Explorer\StartupApproved\Run";

        public static bool IsEnabled()
        {
            return IsEnabled(RunKeyPath, ApprovedKeyPath);
        }

        public static bool TrySetEnabled(bool enabled, out string error)
        {
            return TrySetEnabled(enabled, CurrentTrayExecutable(), RunKeyPath, ApprovedKeyPath, out error);
        }

        public static void RepairMovedExecutable()
        {
            RepairMovedExecutable(CurrentTrayExecutable(), RunKeyPath);
        }

        internal static bool IsEnabled(string runKeyPath, string approvedKeyPath)
        {
            try
            {
                using (var run = Registry.CurrentUser.OpenSubKey(runKeyPath, false))
                {
                    if (run == null || string.IsNullOrWhiteSpace(run.GetValue(ValueName) as string)) return false;
                }
                using (var approved = Registry.CurrentUser.OpenSubKey(approvedKeyPath, false))
                {
                    var state = approved == null ? null : approved.GetValue(ValueName) as byte[];
                    return state == null || state.Length == 0 || (state[0] & 1) == 0;
                }
            }
            catch
            {
                return false;
            }
        }

        internal static bool TrySetEnabled(bool enabled, string executable, string runKeyPath,
            string approvedKeyPath, out string error)
        {
            error = null;
            try
            {
                if (enabled && string.IsNullOrWhiteSpace(executable))
                    throw new FileNotFoundException("ApexSenseBridgeTray.exe");
                using (var run = Registry.CurrentUser.CreateSubKey(runKeyPath))
                {
                    if (enabled) run.SetValue(ValueName, "\"" + executable + "\"", RegistryValueKind.String);
                    else run.DeleteValue(ValueName, false);
                }
                using (var approved = Registry.CurrentUser.OpenSubKey(approvedKeyPath, true))
                {
                    if (approved != null) approved.DeleteValue(ValueName, false);
                }
                return true;
            }
            catch (Exception ex)
            {
                error = ex.Message;
                return false;
            }
        }

        internal static void RepairMovedExecutable(string executable, string runKeyPath)
        {
            try
            {
                if (string.IsNullOrWhiteSpace(executable)) return;
                using (var run = Registry.CurrentUser.OpenSubKey(runKeyPath, true))
                {
                    var command = run == null ? null : run.GetValue(ValueName) as string;
                    if (string.IsNullOrWhiteSpace(command) || File.Exists(command.Trim().Trim('"'))) return;
                    run.SetValue(ValueName, "\"" + executable + "\"", RegistryValueKind.String);
                }
            }
            catch
            {
            }
        }

        private static string CurrentTrayExecutable()
        {
            try
            {
                return Path.GetFullPath(Assembly.GetExecutingAssembly().Location);
            }
            catch
            {
                return string.Empty;
            }
        }
    }
}
