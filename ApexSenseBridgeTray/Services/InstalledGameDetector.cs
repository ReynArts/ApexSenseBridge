using System;
using System.Collections.Generic;
using System.IO;
using Microsoft.Win32;

namespace ApexSenseBridgeTray.Services
{
    internal sealed class InstalledGameDetector
    {
        private const string WindowsGamesKey = @"System\GameConfigStore\Children";
        private static readonly TimeSpan RetryDelay = TimeSpan.FromSeconds(10);

        private static readonly string[] GameFolders =
        {
            @"\steamapps\common\", @"\XboxGames\", @"\Epic Games\", @"\GOG Galaxy\Games\", @"\GOG Games\",
            @"\EA Games\", @"\Origin Games\", @"\Ubisoft Game Launcher\games\", @"\Rockstar Games\"
        };

        private static readonly HashSet<string> OtherFolders = new HashSet<string>(StringComparer.OrdinalIgnoreCase)
        {
            "Launcher", "Social Club", "DirectXRedist", "SteamVR", "wallpaper_engine", "Steamworks Shared"
        };

        private readonly Func<string, bool> knownByWindows;
        private readonly Func<DateTime> clock;
        private readonly Dictionary<string, DateTime> rejected = new Dictionary<string, DateTime>(StringComparer.OrdinalIgnoreCase);

        public InstalledGameDetector(Func<string, bool> knownByWindows = null, Func<DateTime> clock = null)
        {
            this.knownByWindows = knownByWindows ?? IsKnownByWindows;
            this.clock = clock ?? (() => DateTime.UtcNow);
        }

        public bool TryGetTitle(string exePath, out string title)
        {
            title = null;
            if (string.IsNullOrWhiteSpace(exePath) || !Path.IsPathRooted(exePath)) return false;
            lock (rejected)
            {
                DateTime retryAt;
                if (rejected.TryGetValue(exePath, out retryAt) && clock() < retryAt) return false;
                bool otherFolder;
                title = InstallFolder(exePath, out otherFolder);
                if (title == null && !otherFolder && knownByWindows(exePath)) title = Path.GetFileNameWithoutExtension(exePath);
                if (title != null) rejected.Remove(exePath);
                else rejected[exePath] = clock() + RetryDelay;
            }
            return title != null;
        }

        private static string InstallFolder(string exePath, out bool otherFolder)
        {
            otherFolder = false;
            foreach (var marker in GameFolders)
            {
                int start = exePath.IndexOf(marker, StringComparison.OrdinalIgnoreCase);
                if (start < 0) continue;
                start += marker.Length;
                int end = exePath.IndexOf('\\', start);
                if (end <= start) continue;
                var folder = exePath.Substring(start, end - start);
                if (!OtherFolders.Contains(folder)) return folder;
                otherFolder = true;
                return null;
            }
            return null;
        }

        private static bool IsKnownByWindows(string exePath)
        {
            try
            {
                using (var games = Registry.CurrentUser.OpenSubKey(WindowsGamesKey))
                {
                    if (games == null) return false;
                    foreach (var name in games.GetSubKeyNames())
                    {
                        using (var game = games.OpenSubKey(name))
                        {
                            var known = game == null ? null : game.GetValue("MatchedExeFullPath") as string;
                            if (string.Equals(known, exePath, StringComparison.OrdinalIgnoreCase)) return true;
                        }
                    }
                }
            }
            catch
            {
            }
            return false;
        }
    }
}
