using Microsoft.Win32;
using System;
using System.Collections.Generic;

namespace ApexSenseBridge.Common
{
    internal static class InstallerChoices
    {
        private const string RegistryPath = @"SOFTWARE\ApexSenseBridge";
        private const string StatisticsOptOutValueName = "StatisticsOptOut";

        public static string ReadStatisticsOptOut()
        {
            foreach (var view in RegistryViews())
            {
                try
                {
                    using (var baseKey = RegistryKey.OpenBaseKey(RegistryHive.LocalMachine, view))
                    using (var key = baseKey.OpenSubKey(RegistryPath, false))
                    {
                        var token = key == null ? null : key.GetValue(StatisticsOptOutValueName) as string;
                        if (!string.IsNullOrWhiteSpace(token))
                        {
                            return token.Trim();
                        }
                    }
                }
                catch
                {
                }
            }
            return null;
        }

        public static bool ShouldApplyStatisticsOptOut(string installerToken, string appliedToken)
        {
            return !string.IsNullOrWhiteSpace(installerToken) &&
                   !string.Equals(installerToken.Trim(), appliedToken, StringComparison.Ordinal);
        }

        private static IEnumerable<RegistryView> RegistryViews()
        {
            if (Environment.Is64BitOperatingSystem)
            {
                yield return RegistryView.Registry64;
                yield return RegistryView.Registry32;
            }
            else
            {
                yield return RegistryView.Default;
            }
        }
    }
}
