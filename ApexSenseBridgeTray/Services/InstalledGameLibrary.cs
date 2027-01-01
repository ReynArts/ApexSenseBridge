using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Web.Script.Serialization;
using System.Xml;
using ApexSenseBridgeTray.Models;
using Microsoft.Win32;

namespace ApexSenseBridgeTray.Services
{
    internal sealed class GameLaunch
    {
        public string FileName { get; private set; }
        public string Arguments { get; private set; }
        public string WorkingDirectory { get; private set; }
        public string[] ProcessFolders { get; private set; }

        public bool IsDirect
        {
            get { return ProcessFolders.Length == 0; }
        }

        public static GameLaunch Direct(string executable)
        {
            return new GameLaunch
            {
                FileName = executable,
                Arguments = string.Empty,
                WorkingDirectory = Path.GetDirectoryName(executable),
                ProcessFolders = new string[0]
            };
        }

        public static GameLaunch FromStore(string fileName, string arguments, string workingDirectory, params string[] processFolders)
        {
            return new GameLaunch
            {
                FileName = fileName,
                Arguments = arguments ?? string.Empty,
                WorkingDirectory = workingDirectory ?? string.Empty,
                ProcessFolders = processFolders
            };
        }
    }

    internal sealed class InstalledGame
    {
        public string Title { get; set; }
        public string Folder { get; set; }
        public int SteamAppId { get; set; }
        public GameLaunch Launch { get; set; }
        public HashSet<string> Executables { get; set; }

        public InstalledGame()
        {
            Executables = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        }

        public bool Contains(string path)
        {
            return !string.IsNullOrWhiteSpace(path) && Launch.ProcessFolders.Any(
                folder => path.StartsWith(folder, StringComparison.OrdinalIgnoreCase));
        }
    }

    internal sealed class InstalledGameLibrary
    {
        private const int SteamFullyInstalled = 4;

        private readonly IReadOnlyList<InstalledGame> games;
        private readonly Func<string, bool> fileExists;

        public InstalledGameLibrary(IReadOnlyList<InstalledGame> games, Func<string, bool> fileExists = null)
        {
            this.games = games ?? new InstalledGame[0];
            this.fileExists = fileExists ?? File.Exists;
        }

        public IReadOnlyList<InstalledGame> Games
        {
            get { return games; }
        }

        public static InstalledGameLibrary Scan()
        {
            var found = new List<InstalledGame>();
            Collect(found, () => ReadSteam(ReadRegistry(Registry.CurrentUser, @"Software\Valve\Steam", "SteamPath")));
            Collect(found, () => ReadEpic(Path.Combine(
                Environment.GetFolderPath(Environment.SpecialFolder.CommonApplicationData),
                @"Epic\EpicGamesLauncher\Data\Manifests")));
            Collect(found, ReadGog);
            Collect(found, ReadUbisoft);
            Collect(found, () => DriveInfo.GetDrives()
                .Where(drive => drive.DriveType == DriveType.Fixed && drive.IsReady)
                .SelectMany(drive => XboxFolders(drive.RootDirectory.FullName))
                .SelectMany(ReadXbox));
            foreach (var game in found) AddExecutables(game);
            return new InstalledGameLibrary(found);
        }

        public GameLaunch Find(SupportedGame game, string configuredExecutable, IEnumerable<string> learnedExecutables)
        {
            if (game == null) return null;
            var configured = ForExecutable(configuredExecutable);
            if (configured != null) return configured;

            InstalledGame match = null;
            if (game.SteamAppIdVerified && game.SteamAppId > 0)
                match = games.FirstOrDefault(item => item.SteamAppId == game.SteamAppId);
            if (match == null)
            {
                var title = CloudGameListService.Normalize(game.Title);
                match = games.FirstOrDefault(item =>
                {
                    var name = CloudGameListService.Normalize(item.Title);
                    return name.Length > 0 && (name == title || name == game.Normalized);
                });
            }
            if (match != null) return match.Launch;

            foreach (var path in learnedExecutables ?? new string[0])
            {
                var learned = ForExecutable(path);
                if (learned != null) return learned;
            }

            match = games.FirstOrDefault(item => (game.Executables ?? new string[0]).Any(item.Executables.Contains));
            return match != null ? match.Launch : null;
        }

        public List<SupportedGame> FindUncatalogued(IEnumerable<SupportedGame> listed, IEnumerable<GameLaunch> launches)
        {
            var titles = new HashSet<string>(listed.Select(game => CloudGameListService.Normalize(game.Title)));
            var used = new HashSet<GameLaunch>(launches.Where(launch => launch != null));
            var found = new List<SupportedGame>();
            foreach (var item in games)
            {
                var title = (item.Title ?? string.Empty).Replace("\u00ae", string.Empty).Replace("\u2122", string.Empty).Trim();
                var normalized = CloudGameListService.Normalize(title);
                if (normalized.Length == 0 || used.Contains(item.Launch) || !titles.Add(normalized)) continue;
                found.Add(new SupportedGame
                {
                    Title = title,
                    Normalized = normalized,
                    SteamAppId = item.SteamAppId,
                    SteamAppIdVerified = item.SteamAppId > 0,
                    IconUrl = item.SteamAppId > 0
                        ? "https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/" + item.SteamAppId + "/library_600x900_2x.jpg"
                        : string.Empty,
                    IsUncatalogued = true
                });
            }
            return found;
        }

        private GameLaunch ForExecutable(string path)
        {
            if (string.IsNullOrWhiteSpace(path) || !fileExists(path)) return null;
            var owner = games.FirstOrDefault(item => item.Contains(path));
            if (owner != null) return owner.Launch;
            return path.IndexOf(@"\WindowsApps\", StringComparison.OrdinalIgnoreCase) < 0 ? GameLaunch.Direct(path) : null;
        }

        internal static IEnumerable<InstalledGame> ReadSteam(string steamPath)
        {
            if (string.IsNullOrWhiteSpace(steamPath)) yield break;
            var libraries = new HashSet<string>(StringComparer.OrdinalIgnoreCase) { Path.GetFullPath(steamPath) };
            var index = Path.Combine(steamPath, "steamapps", "libraryfolders.vdf");
            if (File.Exists(index))
                foreach (Match entry in Regex.Matches(File.ReadAllText(index), "\"path\"\\s+\"((?:[^\"\\\\]|\\\\.)*)\""))
                    libraries.Add(Path.GetFullPath(Unescape(entry.Groups[1].Value)));

            foreach (var library in libraries)
            {
                var apps = Path.Combine(library, "steamapps");
                if (!Directory.Exists(apps)) continue;
                foreach (var manifest in Directory.GetFiles(apps, "appmanifest_*.acf"))
                {
                    var game = TryRead(() => ReadSteamManifest(apps, File.ReadAllText(manifest)));
                    if (game != null) yield return game;
                }
            }
        }

        private static InstalledGame ReadSteamManifest(string apps, string manifest)
        {
            int appId;
            int state;
            var installFolder = SteamValue(manifest, "installdir");
            if (!int.TryParse(SteamValue(manifest, "appid"), out appId) || appId <= 0 ||
                !int.TryParse(SteamValue(manifest, "StateFlags"), out state) || (state & SteamFullyInstalled) == 0 ||
                string.IsNullOrWhiteSpace(installFolder) ||
                InstalledGameDetector.OtherFolders.Contains(installFolder)) return null;
            var folder = Path.Combine(apps, "common", installFolder);
            if (!Directory.Exists(folder)) return null;
            return new InstalledGame
            {
                Title = SteamValue(manifest, "name"),
                Folder = folder,
                SteamAppId = appId,
                Launch = GameLaunch.FromStore("steam://rungameid/" + appId, null, null, AsPrefix(folder))
            };
        }

        internal static IEnumerable<InstalledGame> ReadEpic(string manifests)
        {
            if (!Directory.Exists(manifests)) yield break;
            foreach (var file in Directory.GetFiles(manifests, "*.item"))
            {
                var game = TryRead(() => ReadEpicManifest(File.ReadAllText(file)));
                if (game != null) yield return game;
            }
        }

        private static InstalledGame ReadEpicManifest(string json)
        {
            var item = new JavaScriptSerializer { MaxJsonLength = int.MaxValue }.DeserializeObject(json) as Dictionary<string, object>;
            if (item == null) return null;
            Func<string, string> text = key =>
            {
                object value;
                return item.TryGetValue(key, out value) ? value as string ?? string.Empty : string.Empty;
            };
            object incomplete;
            var app = text("AppName");
            var owner = text("MainGameAppName");
            var folder = text("InstallLocation");
            if (app.Length == 0 || (owner.Length > 0 && owner != app) || text("LaunchExecutable").Length == 0 ||
                (item.TryGetValue("bIsIncompleteInstall", out incomplete) && true.Equals(incomplete)) ||
                !Directory.Exists(folder)) return null;
            folder = Path.GetFullPath(folder);
            var id = string.Join("%3A", new[] { text("CatalogNamespace"), text("CatalogItemId"), app }
                .Where(part => part.Length > 0).Select(Uri.EscapeDataString));
            var game = new InstalledGame
            {
                Title = text("DisplayName"),
                Folder = folder,
                Launch = GameLaunch.FromStore("com.epicgames.launcher://apps/" + id + "?action=launch&silent=true",
                    null, null, AsPrefix(folder))
            };
            game.Executables.Add(Path.GetFileName(text("LaunchExecutable")));
            return game;
        }

        private static IEnumerable<InstalledGame> ReadGog()
        {
            var clientFolder = ReadRegistry(Registry.LocalMachine, @"SOFTWARE\WOW6432Node\GOG.com\GalaxyClient\paths", "client");
            var clientFile = ReadRegistry(Registry.LocalMachine, @"SOFTWARE\WOW6432Node\GOG.com\GalaxyClient", "clientExecutable");
            var client = clientFolder.Length > 0 && clientFile.Length > 0 ? Path.Combine(clientFolder, clientFile) : string.Empty;
            const string root = @"SOFTWARE\WOW6432Node\GOG.com\Games";
            foreach (var id in SubKeys(root))
            {
                var key = root + "\\" + id;
                var game = TryRead(() => CreateGog(id,
                    ReadRegistry(Registry.LocalMachine, key, "gameName"),
                    ReadRegistry(Registry.LocalMachine, key, "path"),
                    ReadRegistry(Registry.LocalMachine, key, "exe"),
                    ReadRegistry(Registry.LocalMachine, key, "launchParam"),
                    ReadRegistry(Registry.LocalMachine, key, "workingDir"),
                    File.Exists(client) ? client : string.Empty));
                if (game != null) yield return game;
            }
        }

        internal static InstalledGame CreateGog(string id, string title, string folder, string executable,
            string parameters, string workingDirectory, string client)
        {
            if (string.IsNullOrWhiteSpace(executable) || !File.Exists(executable) || !Directory.Exists(folder)) return null;
            folder = Path.GetFullPath(folder).TrimEnd(Path.DirectorySeparatorChar);
            return new InstalledGame
            {
                Title = title,
                Folder = folder,
                Launch = string.IsNullOrEmpty(client)
                    ? GameLaunch.FromStore(executable, parameters,
                        string.IsNullOrWhiteSpace(workingDirectory) ? Path.GetDirectoryName(executable) : workingDirectory, AsPrefix(folder))
                    : GameLaunch.FromStore(client, "/command=runGame /gameId=" + id + " /path=\"" + folder + "\"",
                        Path.GetDirectoryName(client), AsPrefix(folder))
            };
        }

        private static IEnumerable<InstalledGame> ReadUbisoft()
        {
            const string root = @"SOFTWARE\WOW6432Node\Ubisoft\Launcher\Installs";
            foreach (var id in SubKeys(root))
            {
                var game = TryRead(() => CreateUbisoft(id, ReadRegistry(Registry.LocalMachine, root + "\\" + id, "InstallDir")));
                if (game != null) yield return game;
            }
        }

        internal static InstalledGame CreateUbisoft(string id, string folder)
        {
            if (string.IsNullOrWhiteSpace(folder) || !Directory.Exists(folder)) return null;
            folder = Path.GetFullPath(folder).TrimEnd(Path.DirectorySeparatorChar);
            return new InstalledGame
            {
                Title = Path.GetFileName(folder),
                Folder = folder,
                Launch = GameLaunch.FromStore("uplay://launch/" + id + "/0", null, null, AsPrefix(folder))
            };
        }

        internal static IEnumerable<string> XboxFolders(string drive)
        {
            var folders = new HashSet<string>(StringComparer.OrdinalIgnoreCase) { Path.Combine(drive, "XboxGames") };
            var marker = Path.Combine(drive, ".GamingRoot");
            if (File.Exists(marker))
            {
                var data = TryRead(() => File.ReadAllBytes(marker));
                if (data != null && data.Length > 8 && Encoding.ASCII.GetString(data, 0, 4) == "RGBX")
                    foreach (var name in Encoding.Unicode.GetString(data, 8, data.Length - 8).Split('\0'))
                        if (name.Trim().Length > 0 && name.IndexOfAny(Path.GetInvalidPathChars()) < 0)
                            folders.Add(Path.Combine(drive, name.Trim().TrimStart('\\')));
            }
            return folders;
        }

        internal static IEnumerable<InstalledGame> ReadXbox(string library)
        {
            if (!Directory.Exists(library)) yield break;
            foreach (var folder in Directory.GetDirectories(library))
            {
                var game = TryRead(() => ReadXboxGame(folder));
                if (game != null) yield return game;
            }
        }

        private static InstalledGame ReadXboxGame(string folder)
        {
            var content = Path.Combine(folder, "Content");
            var configuration = Path.Combine(content, "MicrosoftGame.config");
            if (!File.Exists(configuration)) return null;
            var config = LoadXml(configuration);
            var identity = config.SelectSingleNode("//*[local-name()='Identity']") as XmlElement;
            var executable = config.SelectNodes("//*[local-name()='ExecutableList']/*[local-name()='Executable']")
                .OfType<XmlElement>().FirstOrDefault(item =>
                    !string.Equals(item.GetAttribute("IsDevOnly"), "true", StringComparison.OrdinalIgnoreCase) &&
                    (!item.HasAttribute("TargetDeviceFamily") || item.GetAttribute("TargetDeviceFamily") == "PC"));
            if (identity == null || executable == null) return null;

            var visuals = config.SelectSingleNode("//*[local-name()='ShellVisuals']") as XmlElement;
            var title = visuals != null ? visuals.GetAttribute("DefaultDisplayName") : string.Empty;
            if (title.Length == 0 || title.StartsWith("ms-resource", StringComparison.OrdinalIgnoreCase)) title = Path.GetFileName(folder);

            var application = executable.GetAttribute("Id");
            var manifest = Path.Combine(content, "appxmanifest.xml");
            if (File.Exists(manifest))
            {
                var declared = TryRead(() => LoadXml(manifest).SelectSingleNode("//*[local-name()='Application']") as XmlElement);
                if (declared != null && declared.GetAttribute("Id").Length > 0) application = declared.GetAttribute("Id");
            }
            if (application.Length == 0) application = Path.GetFileNameWithoutExtension(executable.GetAttribute("Name"));

            var name = identity.GetAttribute("Name");
            var game = new InstalledGame
            {
                Title = title,
                Folder = content,
                Launch = GameLaunch.FromStore(
                    @"shell:AppsFolder\" + name + "_" + PublisherId(identity.GetAttribute("Publisher")) + "!" + application, null, null,
                    AsPrefix(folder),
                    Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles), "WindowsApps", name + "_"))
            };
            game.Executables.Add(executable.GetAttribute("Name"));
            return game;
        }

        internal static string PublisherId(string publisher)
        {
            const string alphabet = "0123456789abcdefghjkmnpqrstvwxyz";
            byte[] hash;
            using (var sha = SHA256.Create()) hash = sha.ComputeHash(Encoding.Unicode.GetBytes(publisher ?? string.Empty));
            var bits = new StringBuilder();
            for (int i = 0; i < 8; i++) bits.Append(Convert.ToString(hash[i], 2).PadLeft(8, '0'));
            bits.Append('0');
            var result = new StringBuilder();
            for (int i = 0; i < 65; i += 5) result.Append(alphabet[Convert.ToInt32(bits.ToString(i, 5), 2)]);
            return result.ToString();
        }

        private static XmlDocument LoadXml(string path)
        {
            var document = new XmlDocument { XmlResolver = null };
            document.Load(path);
            return document;
        }

        private static void AddExecutables(InstalledGame game)
        {
            TryRead(() =>
            {
                AddExecutables(game, game.Folder);
                foreach (var folder in Directory.GetDirectories(game.Folder))
                    TryRead(() => { AddExecutables(game, folder); return folder; });
                return game;
            });
        }

        private static void AddExecutables(InstalledGame game, string folder)
        {
            foreach (var file in Directory.GetFiles(folder, "*.exe")) game.Executables.Add(Path.GetFileName(file));
        }

        private static string AsPrefix(string folder)
        {
            return Path.GetFullPath(folder).TrimEnd(Path.DirectorySeparatorChar) + Path.DirectorySeparatorChar;
        }

        private static string SteamValue(string manifest, string key)
        {
            var match = Regex.Match(manifest, "\"" + key + "\"\\s+\"((?:[^\"\\\\]|\\\\.)*)\"", RegexOptions.IgnoreCase);
            return match.Success ? Unescape(match.Groups[1].Value) : string.Empty;
        }

        private static string Unescape(string value)
        {
            return Regex.Replace(value, @"\\(.)", "$1");
        }

        private static string ReadRegistry(RegistryKey hive, string path, string name)
        {
            using (var key = hive.OpenSubKey(path))
                return key == null ? string.Empty : key.GetValue(name) as string ?? string.Empty;
        }

        private static string[] SubKeys(string path)
        {
            using (var key = Registry.LocalMachine.OpenSubKey(path))
                return key == null ? new string[0] : key.GetSubKeyNames();
        }

        private static void Collect(List<InstalledGame> found, Func<IEnumerable<InstalledGame>> source)
        {
            try
            {
                found.AddRange(source());
            }
            catch (Exception)
            {
            }
        }

        private static T TryRead<T>(Func<T> read) where T : class
        {
            try
            {
                return read();
            }
            catch (Exception)
            {
                return null;
            }
        }
    }
}
