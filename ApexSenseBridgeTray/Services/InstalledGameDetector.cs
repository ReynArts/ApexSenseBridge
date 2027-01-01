using System;
using System.Collections.Generic;
using System.IO;
using ApexSenseBridgeTray.Common;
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

        internal static readonly HashSet<string> OtherFolders = new HashSet<string>(StringComparer.OrdinalIgnoreCase)
        {
            "Launcher", "Social Club", "DirectXRedist", "SteamVR", "wallpaper_engine", "Steamworks Shared"
        };

        private static readonly string[] GameFiles =
        {
            "SDL2.dll", "SDL3.dll", "UnityPlayer.dll", "GameAssembly.dll", "steam_api64.dll", "steam_api.dll",
            "xinput1_3.dll", "xinput9_1_0.dll", "nvngx_dlss.dll", "openxr_loader.dll", @"D3D12\D3D12Core.dll"
        };

        private static readonly HashSet<string> FullScreenPrograms = new HashSet<string>(StringComparer.OrdinalIgnoreCase)
        {
            "vlc", "mpv", "mpvnet", "mpc-hc", "mpc-hc64", "mpc-be", "mpc-be64", "PotPlayer", "PotPlayerMini", "PotPlayerMini64",
            "wmplayer", "Microsoft.Media.Player", "Video.UI", "kodi", "Plex", "Plex HTPC", "stremio", "smplayer", "iexplore",
            "obs64", "POWERPNT", "mstsc", "vmware", "VirtualBoxVM", "Photos", "ScreenClippingHost", "SnippingTool"
        };

        private readonly Func<string, bool> knownByWindows;
        private readonly Func<string, bool> fileExists;
        private readonly Func<uint, bool> fullScreen;
        private readonly Func<DateTime> clock;
        private readonly Dictionary<string, DateTime> rejected = new Dictionary<string, DateTime>(StringComparer.OrdinalIgnoreCase);

        public InstalledGameDetector(Func<string, bool> knownByWindows = null, Func<DateTime> clock = null,
            Func<string, bool> fileExists = null, Func<uint, bool> fullScreen = null)
        {
            this.knownByWindows = knownByWindows ?? IsKnownByWindows;
            this.fileExists = fileExists ?? File.Exists;
            this.fullScreen = fullScreen ?? NativeMethods.IsFullScreenGameWindow;
            this.clock = clock ?? (() => DateTime.UtcNow);
        }

        public bool TryGetTitle(string exePath, uint processId, out string title)
        {
            title = null;
            if (string.IsNullOrWhiteSpace(exePath) || !Path.IsPathRooted(exePath)) return false;
            lock (rejected)
            {
                DateTime retryAt;
                if (rejected.TryGetValue(exePath, out retryAt) && clock() < retryAt) return false;
                bool otherFolder;
                title = InstallFolder(exePath, out otherFolder);
                if (title == null && !otherFolder && LooksLikeGame(exePath, processId))
                    title = Path.GetFileNameWithoutExtension(exePath);
                if (title != null) rejected.Remove(exePath);
                else rejected[exePath] = clock() + RetryDelay;
            }
            return title != null;
        }

        private bool LooksLikeGame(string exePath, uint processId)
        {
            if (FullScreenPrograms.Contains(Path.GetFileNameWithoutExtension(exePath))) return false;
            if (knownByWindows(exePath)) return true;
            var folder = Path.GetDirectoryName(exePath);
            foreach (var file in GameFiles)
                if (fileExists(Path.Combine(folder, file))) return true;
            return fullScreen(processId);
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
