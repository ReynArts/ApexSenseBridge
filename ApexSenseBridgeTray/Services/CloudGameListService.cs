using ApexSenseBridgeTray.Models;
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Net.Http;
using System.Reflection;
using System.Text;
using System.Threading.Tasks;
using System.Web.Script.Serialization;

namespace ApexSenseBridgeTray.Services
{
    public class CloudGameListService
    {
        private readonly object syncRoot = new object();
        private readonly Dictionary<string, SupportedGame> gamesByNormalizedName =
            new Dictionary<string, SupportedGame>(StringComparer.OrdinalIgnoreCase);
        private readonly Dictionary<int, SupportedGame> gamesBySteamAppId =
            new Dictionary<int, SupportedGame>();
        private readonly HashSet<int> ambiguousSteamAppIds = new HashSet<int>();
        private readonly List<SupportedGame> allGames = new List<SupportedGame>();
        // Certified catalogue as loaded from the embedded data or the cloud/cache.
        // The merged lookup below is rebuilt from this plus the custom-game overlay
        // whenever either one changes, so custom entries survive catalogue reloads.
        private readonly Dictionary<string, SupportedGame> certifiedGamesByNormalizedName =
            new Dictionary<string, SupportedGame>(StringComparer.OrdinalIgnoreCase);
        private readonly List<SupportedGame> certifiedGames = new List<SupportedGame>();
        private List<CustomGame> customGameOverlay = new List<CustomGame>();
        private static readonly Lazy<Dictionary<string, string>> EmbeddedProfiles =
            new Lazy<Dictionary<string, string>>(LoadEmbeddedProfiles);
        private sealed class EmbeddedManualFix
        {
            public ManualFixDetail AdaptiveTriggers;
            public ManualFixDetail HapticFeedback;
        }

        private static readonly Lazy<Dictionary<string, EmbeddedManualFix>> EmbeddedManualFixes =
            new Lazy<Dictionary<string, EmbeddedManualFix>>(LoadEmbeddedManualFixes);
        private volatile Dictionary<string, SupportedGame> gamesByExecutableName =
            new Dictionary<string, SupportedGame>(StringComparer.OrdinalIgnoreCase);

        public event Action GamesUpdated;
        public DateTime? LastUpdated { get; private set; }
        public int TotalGamesLoaded
        {
            get
            {
                lock (syncRoot)
                {
                    return allGames.Count;
                }
            }
        }

        private static string LocalCachePath
        {
            get
            {
                return Path.Combine(
                    Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
                    "ApexSenseBridge", "cache", "supported_games.json");
            }
        }

        public void Initialize()
        {
            try
            {
                var cachePath = LocalCachePath;
                if (File.Exists(cachePath))
                {
                    var json = File.ReadAllText(cachePath, Encoding.UTF8);
                    if (ParseAndLoadJson(json))
                    {
                        LastUpdated = File.GetLastWriteTimeUtc(cachePath);
                        return;
                    }
                }
            }
            catch
            {
            }

            LoadEmbeddedDatabase();
        }

        public async Task<bool> FetchLatestFromCloudAsync()
        {
            var endpoints = new[]
            {
                "https://raw.githubusercontent.com/ReynArts/ApexSenseBridge/stable/data/supported_games.json",
                "https://cdn.jsdelivr.net/gh/ReynArts/ApexSenseBridge@stable/data/supported_games.json"
            };

            foreach (var url in endpoints)
            {
                try
                {
                    using (var client = new HttpClient())
                    {
                        client.Timeout = TimeSpan.FromSeconds(10);
                        client.DefaultRequestHeaders.Add("User-Agent", "ApexSenseBridgeTray/1.0");

                        var response = await client.GetAsync(url);
                        if (!response.IsSuccessStatusCode) continue;

                        var json = await response.Content.ReadAsStringAsync();
                        if (ParseAndLoadJson(json))
                        {
                            LastUpdated = DateTime.UtcNow;
                            try
                            {
                                var cachePath = LocalCachePath;
                                var dir = Path.GetDirectoryName(cachePath);
                                if (!Directory.Exists(dir)) Directory.CreateDirectory(dir);
                                File.WriteAllText(cachePath, json, Encoding.UTF8);
                            }
                            catch
                            {
                            }

                            var handler = GamesUpdated;
                            if (handler != null)
                            {
                                handler();
                            }
                            return true;
                        }
                    }
                }
                catch
                {
                }
            }
            return false;
        }

        public bool TryFindGame(string candidateName, out SupportedGame game)
        {
            game = null;
            if (string.IsNullOrWhiteSpace(candidateName)) return false;

            var normalized = Normalize(candidateName);
            if (string.IsNullOrEmpty(normalized)) return false;

            lock (syncRoot)
            {
                if (gamesByNormalizedName.TryGetValue(normalized, out game))
                {
                    return true;
                }

                SupportedGame bestMatch = null;
                int bestScore = 0;
                bool isAmbiguous = false;

                foreach (var kvp in gamesByNormalizedName)
                {
                    var key = kvp.Key;
                    int score = GetMatchScore(normalized, key);

                    if (score > bestScore)
                    {
                        bestScore = score;
                        bestMatch = kvp.Value;
                        isAmbiguous = false;
                    }
                    else if (score > 0 && score == bestScore && !ReferenceEquals(bestMatch, kvp.Value))
                    {
                        isAmbiguous = true;
                    }
                }

                if (bestMatch != null && !isAmbiguous)
                {
                    game = bestMatch;
                    return true;
                }
            }
            return false;
        }

        /// <summary>
        /// Replaces the user-defined game overlay. Custom entries behave like
        /// certified games for exact lookup, fuzzy lookup and the game list, but
        /// are never indexed by bare executable name and never win over a
        /// certified game with the same normalized identity.
        /// </summary>
        public void SetCustomGames(IEnumerable<CustomGame> customGames)
        {
            bool changed;
            lock (syncRoot)
            {
                var next = new List<CustomGame>();
                var seenNormalized = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
                var seenExecutables = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
                if (customGames != null)
                {
                    foreach (var source in customGames)
                    {
                        var custom = SanitizeCustomGame(source);
                        if (custom == null) continue;
                        if (!seenNormalized.Add(custom.Normalized)) continue;
                        var executableKey = NormalizeCustomExecutableKey(custom.Executable);
                        if (executableKey.Length > 0 && !seenExecutables.Add(executableKey)) continue;
                        next.Add(custom);
                    }
                }

                changed = !CustomOverlayEqualsLocked(customGameOverlay, next);
                if (changed)
                {
                    customGameOverlay = next;
                    RebuildMergedLookupLocked();
                }
            }

            if (changed)
            {
                var handler = GamesUpdated;
                if (handler != null) handler();
            }
        }

        private static CustomGame SanitizeCustomGame(CustomGame source)
        {
            if (source == null) return null;
            var title = (source.Title ?? string.Empty).Trim();
            var providedNormalized = (source.Normalized ?? string.Empty).Trim();
            var executable = (source.Executable ?? string.Empty).Trim();
            if (title.Length == 0 || providedNormalized.Length == 0 || executable.Length == 0) return null;
            var normalized = Normalize(title);
            if (normalized.Length == 0) return null;
            return new CustomGame
            {
                Title = title,
                Normalized = normalized,
                Executable = executable,
                CreatedUtc = (source.CreatedUtc ?? string.Empty).Trim()
            };
        }

        private static string NormalizeCustomExecutableKey(string executable)
        {
            if (string.IsNullOrWhiteSpace(executable)) return string.Empty;
            try
            {
                return Path.GetFullPath(executable.Trim());
            }
            catch
            {
                return executable.Trim();
            }
        }

        private bool CustomOverlayEqualsLocked(List<CustomGame> left, List<CustomGame> right)
        {
            var leftByNormalized = new Dictionary<string, CustomGame>(StringComparer.OrdinalIgnoreCase);
            if (left != null)
            {
                foreach (var custom in left)
                {
                    if (custom == null) continue;
                    leftByNormalized[custom.Normalized] = custom;
                }
            }

            int rightCount = 0;
            if (right != null)
            {
                foreach (var custom in right)
                {
                    if (custom == null) continue;
                    rightCount++;
                    CustomGame existing;
                    if (!leftByNormalized.TryGetValue(custom.Normalized, out existing)) return false;
                    if (!string.Equals(existing.Title, custom.Title, StringComparison.Ordinal) ||
                        !string.Equals(existing.Executable, custom.Executable, StringComparison.OrdinalIgnoreCase) ||
                        !string.Equals(existing.CreatedUtc ?? string.Empty,
                            custom.CreatedUtc ?? string.Empty, StringComparison.Ordinal))
                    {
                        return false;
                    }
                }
            }
            return leftByNormalized.Count == rightCount;
        }

        private void RebuildMergedLookupLocked()
        {
            gamesByNormalizedName.Clear();
            foreach (var entry in certifiedGamesByNormalizedName)
                gamesByNormalizedName.Add(entry.Key, entry.Value);

            allGames.Clear();
            allGames.AddRange(certifiedGames);
            foreach (var custom in customGameOverlay)
            {
                if (custom == null) continue;
                if (certifiedGamesByNormalizedName.ContainsKey(custom.Normalized)) continue;
                if (gamesByNormalizedName.ContainsKey(custom.Normalized)) continue;
                var game = custom.ToSupportedGame();
                if (game == null || string.IsNullOrWhiteSpace(game.Normalized)) continue;
                gamesByNormalizedName[game.Normalized] = game;
                allGames.Add(game);
            }

            allGames.Sort((left, right) =>
            {
                int byTitle = string.Compare(left.Title, right.Title, StringComparison.OrdinalIgnoreCase);
                return byTitle != 0
                    ? byTitle
                    : string.Compare(left.Normalized, right.Normalized, StringComparison.OrdinalIgnoreCase);
            });
        }

        public bool TryFindExactGame(string candidateName, out SupportedGame game)
        {
            game = null;
            var normalized = Normalize(candidateName);
            if (string.IsNullOrEmpty(normalized)) return false;

            lock (syncRoot)
            {
                return gamesByNormalizedName.TryGetValue(normalized, out game);
            }
        }

        public bool TryFindBySteamAppId(int steamAppId, out SupportedGame game)
        {
            game = null;
            if (steamAppId <= 0) return false;

            lock (syncRoot)
            {
                return gamesBySteamAppId.TryGetValue(steamAppId, out game);
            }
        }

        public bool TryFindByExecutable(string executablePathOrName, out SupportedGame game)
        {
            game = null;
            var executableName = GetExecutableName(executablePathOrName);
            if (string.IsNullOrEmpty(executableName)) return false;

            // The dictionary is fully built before publication and never mutated afterwards.
            // Reading the volatile snapshot therefore requires no lock or I/O in detection.
            var snapshot = gamesByExecutableName;
            return snapshot.TryGetValue(executableName, out game);
        }

        private static int GetMatchScore(string candidate, string gameName)
        {
            // Short catalogue names such as "Control", "Stray" and "Haste"
            // are ordinary fragments of process/product names (Controlify,
            // controller services, haste helpers, etc.). They remain
            // available through exact title, Steam AppID and executable
            // matching, but are too weak to activate a system-wide bridge
            // from fuzzy metadata alone.
            const int minimumFragmentLength = 8;

            if (gameName.Length >= minimumFragmentLength && candidate.Contains(gameName))
            {
                return 1000 + gameName.Length;
            }

            if (candidate.Length >= 8 &&
                candidate.Length * 2 >= gameName.Length &&
                gameName.Contains(candidate))
            {
                return 500 + candidate.Length;
            }

            return 0;
        }

        public IReadOnlyList<SupportedGame> GetAllGames()
        {
            lock (syncRoot)
            {
                return allGames.ToArray();
            }
        }

        private bool ParseAndLoadJson(string json)
        {
            if (string.IsNullOrWhiteSpace(json)) return false;

            try
            {
                var serializer = new JavaScriptSerializer();
                serializer.MaxJsonLength = int.MaxValue;
                var dict = serializer.Deserialize<Dictionary<string, object>>(json);
                if (dict == null || !dict.ContainsKey("games")) return false;

                var gamesArray = dict["games"] as System.Collections.ArrayList;
                if (gamesArray == null) return false;

                var parsedGames = new List<SupportedGame>();
                var parsedByNormalizedName =
                    new Dictionary<string, SupportedGame>(StringComparer.OrdinalIgnoreCase);
                var parsedBySteamAppId = new Dictionary<int, SupportedGame>();
                var parsedAmbiguousSteamAppIds = new HashSet<int>();
                var parsedByExecutableName =
                    new Dictionary<string, SupportedGame>(StringComparer.OrdinalIgnoreCase);
                var ambiguousExecutableNames =
                    new HashSet<string>(StringComparer.OrdinalIgnoreCase);

                foreach (Dictionary<string, object> item in gamesArray)
                {
                    var g = new SupportedGame();
                    g.Title = item.ContainsKey("title") && item["title"] != null ? item["title"].ToString() : string.Empty;
                    var providedNormalized = item.ContainsKey("normalized") && item["normalized"] != null
                        ? Normalize(item["normalized"].ToString())
                        : string.Empty;
                    g.AdaptiveTriggers = item.ContainsKey("adaptiveTriggers") && Convert.ToBoolean(item["adaptiveTriggers"]);
                    g.HapticFeedback = item.ContainsKey("hapticFeedback") && Convert.ToBoolean(item["hapticFeedback"]);
                    bool legacyManualFix = item.ContainsKey("requiresManualFix") &&
                        item["requiresManualFix"] != null &&
                        Convert.ToBoolean(item["requiresManualFix"]);
                    g.AdaptiveTriggersManualFix = item.ContainsKey("adaptiveTriggersManualFix")
                        ? Convert.ToBoolean(item["adaptiveTriggersManualFix"])
                        : legacyManualFix && g.AdaptiveTriggers;
                    g.HapticFeedbackManualFix = item.ContainsKey("hapticFeedbackManualFix")
                        ? Convert.ToBoolean(item["hapticFeedbackManualFix"])
                        : legacyManualFix && g.HapticFeedback;
                    g.ManualFixUrl = item.ContainsKey("manualFixUrl") && item["manualFixUrl"] != null
                        ? item["manualFixUrl"].ToString()
                        : string.Empty;
                    g.AdaptiveTriggersFix = ParseManualFixDetail(item, "adaptiveTriggers");
                    g.HapticFeedbackFix = ParseManualFixDetail(item, "hapticFeedback");
                    g.Profile = item.ContainsKey("profile") && item["profile"] != null ? item["profile"].ToString() : "standard";
                    g.IconUrl = item.ContainsKey("iconUrl") && item["iconUrl"] != null ? item["iconUrl"].ToString() : string.Empty;
                    if (item.ContainsKey("steamAppId") && item["steamAppId"] != null)
                    {
                        int sid;
                        if (int.TryParse(item["steamAppId"].ToString(), out sid)) g.SteamAppId = sid;
                    }
                    g.SteamAppIdVerified = item.ContainsKey("steamAppIdVerified") &&
                        item["steamAppIdVerified"] != null &&
                        Convert.ToBoolean(item["steamAppIdVerified"]);
                    g.Executables = g.SteamAppIdVerified
                        ? ParseExecutables(item)
                        : new string[0];
                    g.AddedAt = ParseAddedAt(item);

                    var titleNormalized = Normalize(g.Title);
                    g.Normalized = string.Equals(providedNormalized, titleNormalized, StringComparison.Ordinal)
                        ? providedNormalized
                        : titleNormalized;
                    string embeddedProfile;
                    if (string.Equals(g.Profile, "standard", StringComparison.OrdinalIgnoreCase) &&
                        EmbeddedProfiles.Value.TryGetValue(g.Normalized, out embeddedProfile))
                        g.Profile = embeddedProfile;

                    EmbeddedManualFix embeddedFix;
                    if (g.RequiresManualFix &&
                        EmbeddedManualFixes.Value.TryGetValue(g.Normalized, out embeddedFix))
                    {
                        if (g.AdaptiveTriggersManualFix && g.AdaptiveTriggersFix == null)
                            g.AdaptiveTriggersFix = embeddedFix.AdaptiveTriggers;
                        if (g.HapticFeedbackManualFix && g.HapticFeedbackFix == null)
                            g.HapticFeedbackFix = embeddedFix.HapticFeedback;
                    }

                    if (!string.IsNullOrWhiteSpace(g.Normalized))
                    {
                        parsedByNormalizedName[g.Normalized] = g;
                        if (g.SteamAppIdVerified && g.SteamAppId > 0 &&
                            !parsedAmbiguousSteamAppIds.Contains(g.SteamAppId))
                        {
                            if (parsedBySteamAppId.ContainsKey(g.SteamAppId))
                            {
                                parsedBySteamAppId.Remove(g.SteamAppId);
                                parsedAmbiguousSteamAppIds.Add(g.SteamAppId);
                            }
                            else
                            {
                                parsedBySteamAppId[g.SteamAppId] = g;
                            }
                        }
                        IndexExecutables(
                            g, parsedByExecutableName, ambiguousExecutableNames);
                        parsedGames.Add(g);
                    }
                }

                parsedGames.Sort((a, b) => string.Compare(a.Title, b.Title, StringComparison.OrdinalIgnoreCase));

                lock (syncRoot)
                {
                    certifiedGamesByNormalizedName.Clear();
                    foreach (var entry in parsedByNormalizedName)
                        certifiedGamesByNormalizedName.Add(entry.Key, entry.Value);

                    certifiedGames.Clear();
                    certifiedGames.AddRange(parsedGames);

                    gamesBySteamAppId.Clear();
                    foreach (var entry in parsedBySteamAppId)
                        gamesBySteamAppId.Add(entry.Key, entry.Value);

                    ambiguousSteamAppIds.Clear();
                    foreach (var appId in parsedAmbiguousSteamAppIds)
                        ambiguousSteamAppIds.Add(appId);

                    // Publish only after every entry and collision has been validated.
                    gamesByExecutableName = parsedByExecutableName;

                    // Re-apply the custom-game overlay on top of the freshly loaded
                    // certified catalogue.
                    RebuildMergedLookupLocked();
                }
                return true;
            }
            catch
            {
                return false;
            }
        }

        // "addedAt" is an optional ISO calendar date (YYYY-MM-DD); anything else is ignored.
        internal static DateTime? ParseAddedAt(Dictionary<string, object> item)
        {
            if (item == null || !item.ContainsKey("addedAt") || item["addedAt"] == null) return null;
            DateTime date;
            return DateTime.TryParseExact(item["addedAt"].ToString(), "yyyy-MM-dd", CultureInfo.InvariantCulture,
                DateTimeStyles.AssumeUniversal | DateTimeStyles.AdjustToUniversal, out date)
                ? date.Date
                : (DateTime?)null;
        }

        internal static ManualFixDetail ParseManualFixDetail(Dictionary<string, object> item, string feature)
        {
            var details = item != null && item.ContainsKey("manualFixDetails")
                ? item["manualFixDetails"] as Dictionary<string, object>
                : null;
            var entry = details != null && details.ContainsKey(feature)
                ? details[feature] as Dictionary<string, object>
                : null;
            if (entry == null) return null;

            var detail = new ManualFixDetail();
            detail.Note = entry.ContainsKey("note") && entry["note"] != null
                ? entry["note"].ToString().Trim()
                : string.Empty;

            var links = new List<ManualFixLink>();
            var linkValues = entry.ContainsKey("links") ? entry["links"] as System.Collections.IEnumerable : null;
            if (linkValues != null && !(entry["links"] is string))
            {
                foreach (var value in linkValues)
                {
                    var linkItem = value as Dictionary<string, object>;
                    if (linkItem == null || !linkItem.ContainsKey("url") || linkItem["url"] == null) continue;
                    var url = linkItem["url"].ToString().Trim();
                    var label = linkItem.ContainsKey("label") && linkItem["label"] != null
                        ? linkItem["label"].ToString().Trim()
                        : string.Empty;
                    if (url.Length == 0) continue;
                    links.Add(new ManualFixLink
                    {
                        Label = label.Length > 0 ? label : url,
                        Url = url,
                        Translations = ParseTranslations(linkItem)
                    });
                }
            }
            detail.Links = links.ToArray();

            var tools = new List<string>();
            var toolValues = entry.ContainsKey("tools") ? entry["tools"] as System.Collections.IEnumerable : null;
            if (toolValues != null && !(entry["tools"] is string))
            {
                foreach (var value in toolValues)
                {
                    var tool = value as string;
                    if (!string.IsNullOrWhiteSpace(tool)) tools.Add(tool.Trim());
                }
            }
            detail.Tools = tools.ToArray();
            detail.Translations = ParseTranslations(entry);

            return detail.Note.Length > 0 || detail.Links.Length > 0 ? detail : null;
        }

        private static Dictionary<string, string> ParseTranslations(Dictionary<string, object> item)
        {
            var result = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            var values = item.ContainsKey("translations") ? item["translations"] as Dictionary<string, object> : null;
            if (values == null) return result;

            foreach (var pair in values)
            {
                var text = pair.Value as string;
                if (!string.IsNullOrWhiteSpace(pair.Key) && !string.IsNullOrWhiteSpace(text))
                    result[pair.Key.Trim()] = text.Trim();
            }
            return result;
        }

        private static string[] ParseExecutables(Dictionary<string, object> item)
        {
            if (!item.ContainsKey("executables") || item["executables"] == null)
                return new string[0];

            var values = item["executables"] as System.Collections.IEnumerable;
            if (values == null || item["executables"] is string)
                return new string[0];

            var result = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            foreach (var value in values)
            {
                var executableName = GetExecutableName(value as string);
                if (!string.IsNullOrEmpty(executableName)) result.Add(executableName);
            }
            return result.OrderBy(value => value, StringComparer.OrdinalIgnoreCase).ToArray();
        }

        private static void IndexExecutables(
            SupportedGame game,
            IDictionary<string, SupportedGame> index,
            ISet<string> ambiguousNames)
        {
            foreach (var executableName in game.Executables)
            {
                if (ambiguousNames.Contains(executableName)) continue;

                SupportedGame existing;
                if (index.TryGetValue(executableName, out existing) &&
                    !ReferenceEquals(existing, game))
                {
                    index.Remove(executableName);
                    ambiguousNames.Add(executableName);
                }
                else
                {
                    index[executableName] = game;
                }
            }
        }

        private static string GetExecutableName(string executablePathOrName)
        {
            if (string.IsNullOrWhiteSpace(executablePathOrName)) return string.Empty;

            try
            {
                var normalizedPath = executablePathOrName.Trim().Replace('/', '\\');
                var executableName = Path.GetFileName(normalizedPath);
                if (string.IsNullOrWhiteSpace(executableName) ||
                    !executableName.EndsWith(".exe", StringComparison.OrdinalIgnoreCase) ||
                    executableName.IndexOfAny(Path.GetInvalidFileNameChars()) >= 0)
                {
                    return string.Empty;
                }
                return executableName;
            }
            catch
            {
                return string.Empty;
            }
        }

        private static Dictionary<string, string> LoadEmbeddedProfiles()
        {
            var profiles = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            using (var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream(
                "ApexSenseBridgeTray.supported_games.json"))
            {
                if (stream == null) return profiles;
                using (var reader = new StreamReader(stream, Encoding.UTF8))
                {
                    var serializer = new JavaScriptSerializer { MaxJsonLength = int.MaxValue };
                    var root = serializer.Deserialize<Dictionary<string, object>>(reader.ReadToEnd());
                    var games = root["games"] as System.Collections.IEnumerable;
                    if (games == null) return profiles;
                    foreach (Dictionary<string, object> item in games)
                    {
                        var profile = item.ContainsKey("profile") ? item["profile"] as string : null;
                        if (!string.IsNullOrEmpty(profile) && profile != "standard" && profile != "none")
                            profiles[Normalize(item["title"] as string)] = profile;
                    }
                }
            }
            return profiles;
        }

        private static Dictionary<string, EmbeddedManualFix> LoadEmbeddedManualFixes()
        {
            var fixes = new Dictionary<string, EmbeddedManualFix>(StringComparer.OrdinalIgnoreCase);
            try
            {
                using (var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream(
                    "ApexSenseBridgeTray.supported_games.json"))
                {
                    if (stream == null) return fixes;
                    using (var reader = new StreamReader(stream, Encoding.UTF8))
                    {
                        var serializer = new JavaScriptSerializer { MaxJsonLength = int.MaxValue };
                        var root = serializer.Deserialize<Dictionary<string, object>>(reader.ReadToEnd());
                        var games = root["games"] as System.Collections.IEnumerable;
                        if (games == null) return fixes;
                        foreach (Dictionary<string, object> item in games)
                        {
                            var adaptive = ParseManualFixDetail(item, "adaptiveTriggers");
                            var haptic = ParseManualFixDetail(item, "hapticFeedback");
                            if (adaptive == null && haptic == null) continue;
                            fixes[Normalize(item["title"] as string)] =
                                new EmbeddedManualFix { AdaptiveTriggers = adaptive, HapticFeedback = haptic };
                        }
                    }
                }
            }
            catch
            {
            }
            return fixes;
        }

        private void LoadEmbeddedDatabase()
        {
            try
            {
                var assembly = Assembly.GetExecutingAssembly();
                var resourceName = "ApexSenseBridgeTray.supported_games.json";

                using (var stream = assembly.GetManifestResourceStream(resourceName))
                {
                    if (stream != null)
                    {
                        using (var reader = new StreamReader(stream, Encoding.UTF8))
                        {
                            var json = reader.ReadToEnd();
                            ParseAndLoadJson(json);
                        }
                    }
                }
            }
            catch
            {
            }
        }

        public static string Normalize(string input)
        {
            if (string.IsNullOrWhiteSpace(input)) return string.Empty;

            var sb = new StringBuilder();
            foreach (var ch in input)
            {
                if (char.IsLetterOrDigit(ch))
                {
                    sb.Append(char.ToLowerInvariant(ch));
                }
            }
            return sb.ToString();
        }
    }
}
