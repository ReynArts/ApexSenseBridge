using ApexSenseBridgeTray.Common;
using ApexSenseBridgeTray.Models;
using ApexSenseBridge.Security;
using System;
using System.Collections;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Net;
using System.Net.Http;
using System.Reflection;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;
using System.Web.Script.Serialization;
using System.Windows;

namespace ApexSenseBridgeTray.Services
{
    public class UpdateInfo
    {
        public bool HasUpdate { get; set; }
        public string CurrentVersion { get; set; }
        public string LatestVersion { get; set; }
        public string ReleaseNotes { get; set; }
        // Short NEW!/FIX! bullets from the beginning of the GitHub release:
        // "## Главное в обновлении". Shown in the update prompt.
        public List<ReleaseHighlight> ReleaseHighlights { get; set; } = new List<ReleaseHighlight>();
        public string ReleaseUrl { get; set; }
        public string InstallerUrl { get; set; }
        public string UpdatePackageUrl { get; set; }
        // Portable ZIP + SHA256SUMS.txt from the same GitHub release; used by
        // the checksum-verified automatic portable update.
        public string PortableZipUrl { get; set; }
        public string ChecksumUrl { get; set; }
        public bool RestartRequested { get; set; }
    }

    public sealed class ReleaseHighlight
    {
        public string Kind { get; set; }    // "NEW" or "FIX"
        public string Label { get; set; }   // "NEW!" / "FIX!"
        public string Text { get; set; }
    }

    // Reads the short "Главное в обновлении" block that release notes start
    // with. Each bullet starts with NEW! (shown blue) or FIX! (shown yellow).
    // The API path parses the Markdown release body; the no-API fallback reads
    // the same block from the public GitHub release page HTML.
    public static class ReleaseHighlightsParser
    {
        private const int MaximumHighlights = 12;
        private const string NewHeadingPattern = @"^(?:\u041d\u043e\u0432\u043e\u0435|New)$";
        private const string FixHeadingPattern = @"^(?:\u0418\u0441\u043f\u0440\u0430\u0432\u043b\u0435\u043d\u0438\u044f|\u0418\u0441\u043f\u0440\u0430\u0432\u043b\u0435\u043d\u043e|Fixes?|Fixed)$";
        private const string PrefixHeadingPattern = @"^(?:\u0413\u043b\u0430\u0432\u043d\u043e\u0435\s+\u0432\s+\u043e\u0431\u043d\u043e\u0432\u043b\u0435\u043d\u0438\u0438|What['\u2019]s\s+new|Release\s+highlights)$";
        private const string BulletPrefixPattern = @"^\s*[-\u2022*]\s+";
        private const string PrefixItemPattern = @"^(NEW|FIX)\s*!\s*[:\-\u2013\u2014]?\s*(.+)$";

        // New GitHub template:
        //   \u041d\u043e\u0432\u043e\u0435:
        //   - item
        //   \u0418\u0441\u043f\u0440\u0430\u0432\u043b\u0435\u043d\u0438\u044f:
        //   - item
        // Legacy template (still supported): "## \u0413\u043b\u0430\u0432\u043d\u043e\u0435 \u0432 \u043e\u0431\u043d\u043e\u0432\u043b\u0435\u043d\u0438\u0438"
        // followed by "- NEW! ..." / "- FIX! ...".
        public static List<ReleaseHighlight> ParseMarkdown(string markdown)
        {
            var result = new List<ReleaseHighlight>();
            if (string.IsNullOrWhiteSpace(markdown)) return result;
            var lines = markdown.Replace("\r\n", "\n").Replace('\r', '\n').Split('\n');
            var mode = 0; // 0 none, 1 new bullets, 2 fix bullets, 3 NEW!/FIX! prefixed bullets
            foreach (var rawLine in lines)
            {
                var raw = rawLine.Trim();
                if (raw.Length == 0) continue;
                var isBullet = Regex.IsMatch(raw, BulletPrefixPattern);
                if (!isBullet)
                {
                    var name = CleanSectionName(raw);
                    if (Regex.IsMatch(name, NewHeadingPattern, RegexOptions.IgnoreCase | RegexOptions.CultureInvariant))
                    { mode = 1; continue; }
                    if (Regex.IsMatch(name, FixHeadingPattern, RegexOptions.IgnoreCase | RegexOptions.CultureInvariant))
                    { mode = 2; continue; }
                    if (Regex.IsMatch(name, PrefixHeadingPattern, RegexOptions.IgnoreCase | RegexOptions.CultureInvariant))
                    { mode = 3; continue; }
                    if (Regex.IsMatch(raw, @"^#{1,6}\s+")) mode = 0;
                    else if (raw.EndsWith(":") && raw.Length < 80) mode = 0;
                    continue;
                }
                if (mode == 1 || mode == 2)
                    TryAddSectionBullet(raw, mode == 2 ? "FIX" : "NEW", result);
                else if (mode == 3)
                    TryAddPrefixedBullet(raw, result);
                if (result.Count >= MaximumHighlights) break;
            }
            if (result.Count == 0)
            {
                // Tolerate freestanding NEW!/FIX! bullets without a recognised heading.
                foreach (var rawLine in lines)
                {
                    if (!Regex.IsMatch(rawLine, BulletPrefixPattern)) continue;
                    TryAddPrefixedBullet(rawLine, result);
                    if (result.Count >= MaximumHighlights) break;
                }
            }
            return result;
        }

        public static List<ReleaseHighlight> ParseReleasePageHtml(string html)
        {
            var result = new List<ReleaseHighlight>();
            if (string.IsNullOrWhiteSpace(html)) return result;
            var bodyMarker = html.IndexOf("data-test-selector=\"body-content\"",
                StringComparison.OrdinalIgnoreCase);
            var scopeStart = bodyMarker >= 0 ? bodyMarker : 0;
            var scopeLength = Math.Min(html.Length - scopeStart, 200000);
            var scope = html.Substring(scopeStart, scopeLength);

            var mode = 0; // 0 none, 1 new bullets, 2 fix bullets, 3 NEW!/FIX! prefixed bullets
            var blocks = new Regex(@"<(h[1-6]|p|li)\b[^>]*>(.*?)</\1>",
                RegexOptions.IgnoreCase | RegexOptions.Singleline);
            foreach (Match block in blocks.Matches(scope))
            {
                var tag = block.Groups[1].Value.ToLowerInvariant();
                var pieces = Regex.Split(block.Groups[2].Value, @"<br\s*/?>",
                    RegexOptions.IgnoreCase);
                foreach (var piece in pieces)
                {
                    var text = CleanText(piece).Trim();
                    if (text.Length == 0) continue;
                    if (tag == "li")
                    {
                        if (mode == 1 || mode == 2)
                            TryAddSectionBullet("- " + text, mode == 2 ? "FIX" : "NEW", result);
                        else if (mode == 3)
                            TryAddPrefixedBullet("- " + text, result);
                        continue;
                    }
                    var name = CleanSectionName(text);
                    if (Regex.IsMatch(name, NewHeadingPattern, RegexOptions.IgnoreCase | RegexOptions.CultureInvariant))
                    { mode = 1; continue; }
                    if (Regex.IsMatch(name, FixHeadingPattern, RegexOptions.IgnoreCase | RegexOptions.CultureInvariant))
                    { mode = 2; continue; }
                    if (Regex.IsMatch(name, PrefixHeadingPattern, RegexOptions.IgnoreCase | RegexOptions.CultureInvariant))
                    { mode = 3; continue; }
                    if (tag.StartsWith("h", StringComparison.Ordinal) ||
                        (text.EndsWith(":") && text.Length < 80))
                        mode = 0;
                    if (mode != 0 && Regex.IsMatch(text, BulletPrefixPattern))
                    {
                        if (mode == 1 || mode == 2)
                            TryAddSectionBullet(text, mode == 2 ? "FIX" : "NEW", result);
                        else
                            TryAddPrefixedBullet(text, result);
                    }
                }
                if (result.Count >= MaximumHighlights) break;
            }
            if (result.Count == 0)
            {
                foreach (Match item in Regex.Matches(scope, @"<li[^>]*>(.*?)</li>",
                    RegexOptions.IgnoreCase | RegexOptions.Singleline))
                {
                    TryAddPrefixedBullet("- " + CleanText(item.Groups[1].Value), result);
                    if (result.Count >= MaximumHighlights) break;
                }
            }
            return result;
        }

        private static void TryAddSectionBullet(string rawLine, string defaultKind,
                                                List<ReleaseHighlight> result)
        {
            var line = Regex.Replace(rawLine.Trim(), BulletPrefixPattern, string.Empty).Trim();
            var prefix = Regex.Match(line, PrefixItemPattern,
                RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
            string kind;
            string text;
            if (prefix.Success)
            {
                kind = prefix.Groups[1].Value.ToUpperInvariant();
                text = CleanText(prefix.Groups[2].Value);
            }
            else
            {
                kind = defaultKind;
                text = CleanText(line);
            }
            AddHighlight(kind, text, result);
        }

        private static void TryAddPrefixedBullet(string rawLine, List<ReleaseHighlight> result)
        {
            var line = Regex.Replace(rawLine.Trim(), BulletPrefixPattern, string.Empty).Trim();
            line = line.Replace("**", string.Empty).Replace("__", string.Empty)
                .Replace("`", string.Empty).Trim();
            var prefix = Regex.Match(line, PrefixItemPattern,
                RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
            if (!prefix.Success) return;
            var kind = prefix.Groups[1].Value.ToUpperInvariant();
            AddHighlight(kind, CleanText(prefix.Groups[2].Value), result);
        }

        private static void AddHighlight(string kind, string text, List<ReleaseHighlight> result)
        {
            if (result.Count >= MaximumHighlights || string.IsNullOrWhiteSpace(text)) return;
            result.Add(new ReleaseHighlight
            {
                Kind = kind,
                Label = kind + "!",
                Text = text.Trim()
            });
        }

        private static string CleanSectionName(string rawLine)
        {
            var text = rawLine.Trim();
            text = Regex.Replace(text, @"^#{1,6}\s*", string.Empty);
            text = text.Trim('*', '_', '`', ' ');
            return text.TrimEnd(':').Trim();
        }

        private static string CleanText(string value)
        {
            if (string.IsNullOrEmpty(value)) return string.Empty;
            var text = Regex.Replace(value, @"<br\s*/?>", " ", RegexOptions.IgnoreCase);
            text = Regex.Replace(text, @"</(?:p|li|div|h[1-6])>", " ", RegexOptions.IgnoreCase);
            text = Regex.Replace(text, @"<[^>]+>", string.Empty);
            text = WebUtility.HtmlDecode(text);
            text = Regex.Replace(text, @"\[([^\]]+)\]\([^)]+\)", "$1");
            text = text.Replace("**", string.Empty).Replace("__", string.Empty)
                .Replace("`", string.Empty);
            return Regex.Replace(text, @"\s+", " ").Trim();
        }
    }

    public class UpdateCheckerService
    {
        private const string GitHubApiLatestRelease = "https://api.github.com/repos/ReynArts/ApexSenseBridge/releases/latest";
        private const string GitHubReleasesPage = "https://github.com/ReynArts/ApexSenseBridge/releases";
        private const string GitHubLatestReleasePage = "https://github.com/ReynArts/ApexSenseBridge/releases/latest";
        private const string GitHubExpandedAssetsPage = "https://github.com/ReynArts/ApexSenseBridge/releases/expanded_assets/";

        private readonly TraySettings settings;

        private const int UacCancelledErrorCode = 1223;

        private int updateBusy;

        public event Action<UpdateInfo> UpdateAvailable;
        public event Action<string> UpdateStatusChanged;
        public event Action RestartRequested;

        public UpdateCheckerService(TraySettings settings = null)
        {
            this.settings = settings;
        }

        private async Task<HttpResponseMessage> RequestLatestAsync(HttpClient client)
        {
            // Only the project's GitHub releases are authoritative for updates.
            return await client.GetAsync(GitHubApiLatestRelease);
        }

        public string GetCurrentVersion()
        {
            try
            {
                Version ver = Assembly.GetExecutingAssembly().GetName().Version;
                if (ver != null)
                {
                    return string.Format("{0}.{1}.{2}", ver.Major, ver.Minor, ver.Build);
                }
            }
            catch
            {
            }
            return "1.2.0";
        }

        public async Task<UpdateInfo> CheckForUpdatesAsync(bool silent)
        {
            UpdateInfo info = new UpdateInfo();
            info.CurrentVersion = GetCurrentVersion();
            info.HasUpdate = false;
            info.ReleaseUrl = GitHubReleasesPage;

            bool checkSucceeded = false;
            try
            {
                using (HttpClient client = new HttpClient())
                {
                    client.Timeout = TimeSpan.FromSeconds(10);
                    client.DefaultRequestHeaders.Add("User-Agent", "ApexSenseBridgeTray/1.0");

                    // The unauthenticated GitHub API allows only 60 requests per
                    // hour per network (shared by every user behind the same IP).
                    // When it fails or is rate-limited, read GitHub's public
                    // release pages instead; they have no such quota.
                    checkSucceeded = await TryFetchLatestFromApiAsync(client, info);
                    if (!checkSucceeded)
                    {
                        checkSucceeded = await TryFetchLatestFromGitHubWebAsync(client, info);
                    }
                }
            }
            catch (Exception ex)
            {
                if (!silent)
                {
                    UpdateDialog.ShowWarning(LocalizationManager.Get("Loc_UpdateDialogTitle"),
                        LocalizationManager.Get("Loc_UpdateError") + ex.Message);
                }
                return info;
            }

            if (!checkSucceeded)
            {
                if (!silent)
                {
                    UpdateDialog.ShowWarning(LocalizationManager.Get("Loc_UpdateDialogTitle"),
                        LocalizationManager.Get("Loc_UpdateCheckUnavailable"));
                }
                return info;
            }

            info.HasUpdate = IsNewerVersion(info.LatestVersion, info.CurrentVersion);
            if (info.HasUpdate)
            {
                Action<UpdateInfo> handler = UpdateAvailable;
                if (handler != null)
                {
                    handler(info);
                }

                if (!silent)
                {
                    await PromptForUpdateAsync(info);
                }
            }
            else if (!silent)
            {
                UpdateDialog.ShowSuccess(LocalizationManager.Get("Loc_UpdateDialogTitle"),
                    LocalizationManager.Format("Loc_UpdateUpToDate", info.CurrentVersion));
            }

            return info;
        }

        /// <summary>
        /// Shows the themed update prompt for an already fetched update and
        /// starts the update flow when the user accepts. Shared by the manual
        /// check and the startup check (the latter checks silently first).
        /// </summary>
        public async Task<bool> PromptForUpdateAsync(UpdateInfo info)
        {
            if (info == null || !info.HasUpdate) return false;
            string msg = LocalizationManager.Format("Loc_UpdatePrompt", info.CurrentVersion, info.LatestVersion);
            if (!UpdateDialog.ShowUpdatePrompt(
                LocalizationManager.Get("Loc_UpdateDialogAvailableTitle"), msg,
                info.ReleaseHighlights))
            {
                return false;
            }
            await DownloadOrOpenReleaseAsync(info);
            return true;
        }

        private async Task<bool> TryFetchLatestFromApiAsync(HttpClient client, UpdateInfo info)
        {
            try
            {
                using (HttpResponseMessage response = await RequestLatestAsync(client))
                {
                    if (!response.IsSuccessStatusCode) return false;
                    string json = await response.Content.ReadAsStringAsync();
                    return ApplyLatestReleaseJson(json, info);
                }
            }
            catch
            {
                return false;
            }
        }

        private static bool ApplyLatestReleaseJson(string json, UpdateInfo info)
        {
            try
            {
                JavaScriptSerializer serializer = new JavaScriptSerializer();
                serializer.MaxJsonLength = int.MaxValue;
                Dictionary<string, object> dict = serializer.Deserialize<Dictionary<string, object>>(json);
                if (dict == null) return false;

                string tagName = dict.ContainsKey("tag_name") && dict["tag_name"] != null
                    ? dict["tag_name"].ToString().TrimStart('v', 'V')
                    : string.Empty;
                if (string.IsNullOrWhiteSpace(tagName)) return false;
                info.LatestVersion = tagName;

                if (dict.ContainsKey("html_url") && dict["html_url"] != null)
                {
                    info.ReleaseUrl = dict["html_url"].ToString();
                }

                if (dict.ContainsKey("body") && dict["body"] != null)
                {
                    info.ReleaseNotes = dict["body"].ToString();
                    info.ReleaseHighlights =
                        ReleaseHighlightsParser.ParseMarkdown(info.ReleaseNotes);
                }

                if (dict.ContainsKey("assets") && dict["assets"] is ArrayList)
                {
                    ArrayList assets = dict["assets"] as ArrayList;
                    if (assets != null)
                    {
                        foreach (object rawAsset in assets)
                        {
                            Dictionary<string, object> asset = rawAsset as Dictionary<string, object>;
                            if (asset != null && asset.ContainsKey("name") && asset["name"] != null)
                            {
                                string name = asset["name"].ToString();
                                string downloadUrl = asset.ContainsKey("browser_download_url") &&
                                    asset["browser_download_url"] != null
                                    ? asset["browser_download_url"].ToString()
                                    : string.Empty;
                                if (string.IsNullOrEmpty(info.InstallerUrl) &&
                                    ReleaseSecurity.IsExpectedSetupAsset(name, downloadUrl))
                                {
                                    info.InstallerUrl = downloadUrl;
                                }
                                else if (string.IsNullOrEmpty(info.UpdatePackageUrl) &&
                                    UpdatePackage.IsExpectedUpdateAsset(name, downloadUrl))
                                {
                                    info.UpdatePackageUrl = downloadUrl;
                                }
                                if (string.IsNullOrEmpty(info.PortableZipUrl) &&
                                    IsExpectedReleaseAsset(name, downloadUrl, "ApexSenseBridge-Portable.zip"))
                                {
                                    info.PortableZipUrl = downloadUrl;
                                }
                                if (string.IsNullOrEmpty(info.ChecksumUrl) &&
                                    IsExpectedReleaseAsset(name, downloadUrl, "SHA256SUMS.txt"))
                                {
                                    info.ChecksumUrl = downloadUrl;
                                }
                            }
                        }
                    }
                }

                return true;
            }
            catch
            {
                return false;
            }
        }

        private async Task<bool> TryFetchLatestFromGitHubWebAsync(HttpClient client, UpdateInfo info)
        {
            try
            {
                using (HttpResponseMessage response = await client.GetAsync(GitHubLatestReleasePage))
                {
                    if (!response.IsSuccessStatusCode || response.RequestMessage == null) return false;
                    string html = await response.Content.ReadAsStringAsync();
                    Uri finalUri = response.RequestMessage.RequestUri;
                    string tagName = ExtractTagFromReleaseUri(finalUri);
                    if (string.IsNullOrWhiteSpace(tagName)) return false;
                    info.LatestVersion = tagName;
                    info.ReleaseUrl = finalUri.GetLeftPart(UriPartial.Path).TrimEnd('/');
                    info.ReleaseHighlights =
                        ReleaseHighlightsParser.ParseReleasePageHtml(html);
                }
                await ApplyAssetsFromReleasePageAsync(client, info);
                return true;
            }
            catch
            {
                return false;
            }
        }

        private static string ExtractTagFromReleaseUri(Uri uri)
        {
            if (uri == null) return null;
            string path = uri.AbsolutePath ?? string.Empty;
            const string marker = "/releases/tag/";
            int start = path.IndexOf(marker, StringComparison.OrdinalIgnoreCase);
            if (start < 0) return null;
            string tag = Uri.UnescapeDataString(path.Substring(start + marker.Length).Trim('/'));
            if (tag.Length == 0 || tag.IndexOf('/') >= 0) return null;
            tag = tag.TrimStart('v', 'V');
            return tag.Length > 0 && char.IsDigit(tag[0]) ? tag : null;
        }

        private static bool IsExpectedReleaseAsset(string name, string downloadUrl, string expectedName)
        {
            if (!string.Equals(name, expectedName, StringComparison.OrdinalIgnoreCase)) return false;
            Uri uri;
            return Uri.TryCreate(downloadUrl, UriKind.Absolute, out uri) &&
                   string.Equals(uri.Scheme, Uri.UriSchemeHttps, StringComparison.OrdinalIgnoreCase) &&
                   string.Equals(uri.Host, "github.com", StringComparison.OrdinalIgnoreCase) &&
                   uri.AbsolutePath.StartsWith("/ReynArts/ApexSenseBridge/releases/download/",
                       StringComparison.OrdinalIgnoreCase);
        }

        private async Task ApplyAssetsFromReleasePageAsync(HttpClient client, UpdateInfo info)
        {
            if (string.IsNullOrWhiteSpace(info.LatestVersion)) return;
            try
            {
                string pageUrl = GitHubExpandedAssetsPage + Uri.EscapeDataString(info.LatestVersion);
                using (HttpResponseMessage response = await client.GetAsync(pageUrl))
                {
                    if (!response.IsSuccessStatusCode) return;
                    string html = await response.Content.ReadAsStringAsync();
                    foreach (Match match in Regex.Matches(html,
                        "href\\s*=\\s*[\"']([^\"']*/releases/download/[^\"']+)[\"']",
                        RegexOptions.IgnoreCase))
                    {
                        string href = WebUtility.HtmlDecode(match.Groups[1].Value);
                        if (href.StartsWith("/")) href = "https://github.com" + href;
                        Uri assetUri;
                        if (!Uri.TryCreate(href, UriKind.Absolute, out assetUri)) continue;
                        string downloadUrl = assetUri.GetLeftPart(UriPartial.Path);
                        string name = Uri.UnescapeDataString(
                            assetUri.Segments[assetUri.Segments.Length - 1].Trim('/'));
                        if (string.IsNullOrEmpty(info.InstallerUrl) &&
                            ReleaseSecurity.IsExpectedSetupAsset(name, downloadUrl))
                        {
                            info.InstallerUrl = downloadUrl;
                        }
                        else if (string.IsNullOrEmpty(info.UpdatePackageUrl) &&
                                 UpdatePackage.IsExpectedUpdateAsset(name, downloadUrl))
                        {
                            info.UpdatePackageUrl = downloadUrl;
                        }
                        if (string.IsNullOrEmpty(info.PortableZipUrl) &&
                            IsExpectedReleaseAsset(name, downloadUrl, "ApexSenseBridge-Portable.zip"))
                        {
                            info.PortableZipUrl = downloadUrl;
                        }
                        if (string.IsNullOrEmpty(info.ChecksumUrl) &&
                            IsExpectedReleaseAsset(name, downloadUrl, "SHA256SUMS.txt"))
                        {
                            info.ChecksumUrl = downloadUrl;
                        }
                    }
                }
            }
            catch
            {
            }
        }

        public void DownloadOrOpenRelease(UpdateInfo info)
        {
            Task ignored = DownloadOrOpenReleaseAsync(info);
        }

        public async Task DownloadOrOpenReleaseAsync(UpdateInfo info)
        {
            if (Interlocked.CompareExchange(ref updateBusy, 1, 0) != 0)
            {
                return;
            }

            try
            {
                if (await TryApplyUpdatePackageAsync(info))
                {
                    return;
                }
                if (await TryRunSetupAsync(info))
                {
                    return;
                }
                if (await TryApplyPortableUpdateAsync(info))
                {
                    return;
                }
                OpenReleasePage(info);
            }
            finally
            {
                Interlocked.Exchange(ref updateBusy, 0);
            }
        }

        private void RaiseStatus(string text)
        {
            Action<string> handler = UpdateStatusChanged;
            if (handler != null)
            {
                handler(text);
            }
        }

        private async Task<bool> TryApplyUpdatePackageAsync(UpdateInfo info)
        {
            if (info == null)
            {
                return false;
            }

            string installDirectory = Path.GetDirectoryName(Assembly.GetExecutingAssembly().Location);
            if (string.IsNullOrEmpty(installDirectory))
            {
                return false;
            }
            string updaterPath = Path.Combine(installDirectory, UpdateLaunchPolicy.UpdaterFileName);
            string enginePath = Path.Combine(installDirectory, "ApexSenseBridge.exe");
            string failedVersion = settings != null ? settings.UpdatePackageFailedVersion : null;
            if (!UpdateLaunchPolicy.ShouldTryPackage(
                info.UpdatePackageUrl, info.LatestVersion, failedVersion,
                File.Exists(updaterPath), File.Exists(enginePath)))
            {
                return false;
            }

            if (ControllerTestService.IsBridgeSessionActive())
            {
                UpdateDialog.ShowInfo(LocalizationManager.Get("Loc_UpdateDialogTitle"),
                    LocalizationManager.Get("Loc_UpdateSessionActive"));
                return true;
            }

            DeleteStaleUpdateFiles();
            string packagePath = Path.Combine(
                Path.GetTempPath(),
                "ApexSenseBridge-Update-" + Guid.NewGuid().ToString("N") + ".zip");
            bool launched = false;
            try
            {
                RaiseStatus(LocalizationManager.Format("Loc_UpdateDownloadingPackage", info.LatestVersion));
                if (!await DownloadPackageAsync(info.UpdatePackageUrl, packagePath))
                {
                    return false;
                }

                UpdatePackageManifest manifest;
                string error;
                if (!UpdatePackage.ReadManifest(packagePath, out manifest, out error) || manifest == null)
                {
                    return false;
                }
                string manifestVersion = UpdateLaunchPolicy.NormalizeVersion(manifest.Version);
                if (manifestVersion == null ||
                    manifestVersion != UpdateLaunchPolicy.NormalizeVersion(info.LatestVersion) ||
                    !IsNewerVersion(manifestVersion, info.CurrentVersion))
                {
                    return false;
                }
                string driversReason;
                if (!UpdatePackage.DriversMatchInstalled(manifest, out driversReason))
                {
                    return false;
                }

                string arguments = UpdateLaunchPolicy.BuildUpdaterArguments(
                    packagePath, installDirectory, info.LatestVersion, Process.GetCurrentProcess().Id);
                if (arguments == null)
                {
                    return false;
                }

                ProcessStartInfo psi = new ProcessStartInfo(updaterPath, arguments);
                psi.WorkingDirectory = installDirectory;
                psi.UseShellExecute = true;
                psi.Verb = "runas";

                if (settings != null)
                {
                    settings.BeginUpdateAttempt(info.LatestVersion);
                    settings.Save();
                }
                try
                {
                    Process.Start(psi);
                    launched = true;
                }
                catch (Win32Exception ex)
                {
                    if (settings != null)
                    {
                        settings.AbandonUpdateAttempt();
                        settings.Save();
                    }
                    if (ex.NativeErrorCode == UacCancelledErrorCode)
                    {
                        UpdateDialog.ShowInfo(LocalizationManager.Get("Loc_UpdateDialogTitle"),
                            LocalizationManager.Get("Loc_UpdateCancelled"));
                        return true;
                    }
                    return false;
                }
                catch (Exception)
                {
                    if (settings != null)
                    {
                        settings.AbandonUpdateAttempt();
                        settings.Save();
                    }
                    return false;
                }
            }
            catch (Exception)
            {
                return false;
            }
            finally
            {
                if (!launched)
                {
                    try { File.Delete(packagePath); } catch { }
                }
            }

            info.RestartRequested = true;
            RaiseStatus(LocalizationManager.Format("Loc_UpdateRestarting", info.LatestVersion));
            Action restart = RestartRequested;
            if (restart != null)
            {
                restart();
            }
            return true;
        }

        private static async Task<bool> DownloadPackageAsync(string url, string destination)
        {
            using (HttpClient client = new HttpClient())
            using (CancellationTokenSource timeout = new CancellationTokenSource(TimeSpan.FromMinutes(5)))
            {
                client.Timeout = Timeout.InfiniteTimeSpan;
            client.DefaultRequestHeaders.Add("User-Agent", "ApexSenseBridgeTray/1.0");
                using (HttpResponseMessage response = await client.GetAsync(
                    url, HttpCompletionOption.ResponseHeadersRead, timeout.Token))
                {
                    if (!response.IsSuccessStatusCode)
                    {
                        return false;
                    }
                    long? length = response.Content.Headers.ContentLength;
                    if (length.HasValue && length.Value > UpdateLaunchPolicy.MaxPackageBytes)
                    {
                        return false;
                    }

                    using (Stream source = await response.Content.ReadAsStreamAsync())
                    using (FileStream target = new FileStream(
                        destination, FileMode.CreateNew, FileAccess.Write, FileShare.None))
                    {
                        byte[] buffer = new byte[81920];
                        long total = 0;
                        int read;
                        while ((read = await source.ReadAsync(buffer, 0, buffer.Length, timeout.Token)) > 0)
                        {
                            total += read;
                            if (total > UpdateLaunchPolicy.MaxPackageBytes)
                            {
                                return false;
                            }
                            await target.WriteAsync(buffer, 0, read, timeout.Token);
                        }
                        return total > 0;
                    }
                }
            }
        }

        private static void DeleteStaleUpdateFiles()
        {
            try
            {
                foreach (string file in Directory.GetFiles(Path.GetTempPath(), "ApexSenseBridge-Update-*.zip"))
                {
                    try
                    {
                        if (File.GetLastWriteTimeUtc(file) < DateTime.UtcNow.AddDays(-1))
                        {
                            File.Delete(file);
                        }
                    }
                    catch
                    {
                    }
                }
            }
            catch
            {
            }
        }

        /// <summary>
        /// Fully automatic portable update: downloads the release's
        /// ApexSenseBridge-Portable.zip in a helper copy of the Tray, verifies
        /// its SHA-256 against the release's SHA256SUMS.txt, replaces the files
        /// with progress and relaunches the Tray. Signed Update.zip / setup
        /// assets still take priority above (Authenticode verification).
        /// </summary>
        private async Task<bool> TryApplyPortableUpdateAsync(UpdateInfo info)
        {
            if (info == null || string.IsNullOrWhiteSpace(info.PortableZipUrl) ||
                string.IsNullOrWhiteSpace(info.ChecksumUrl) ||
                string.IsNullOrWhiteSpace(info.LatestVersion) ||
                !PortableUpdateService.IsExpectedAssetUrl(info.PortableZipUrl, PortableUpdateService.PortableAssetName) ||
                !PortableUpdateService.IsExpectedAssetUrl(info.ChecksumUrl, PortableUpdateService.ChecksumAssetName))
            {
                return false;
            }
            string installDirectory = PortableUpdateService.GetInstallDirectory();
            if (string.IsNullOrWhiteSpace(installDirectory) || !Directory.Exists(installDirectory))
            {
                return false;
            }
            if (ControllerTestService.IsBridgeSessionActive())
            {
                UpdateDialog.ShowInfo(LocalizationManager.Get("Loc_UpdateDialogTitle"),
                    LocalizationManager.Get("Loc_UpdateSessionActive"));
                return true;
            }

            string error;
            bool started = PortableUpdateService.TryStartAutomaticUpdate(
                info, installDirectory, Process.GetCurrentProcess().Id, out error);
            if (!started)
            {
                try { AppLog.WriteLine("portable_update.log", "Could not start portable update helper: " + error); } catch { }
                return false;
            }

            info.RestartRequested = true;
            RaiseStatus(LocalizationManager.Format("Loc_UpdateRestarting", info.LatestVersion));
            Action restart = RestartRequested;
            if (restart != null) restart();
            return true;
        }

        private async Task<bool> TryRunSetupAsync(UpdateInfo info)
        {
            if (info != null && !string.IsNullOrEmpty(info.InstallerUrl))
            {
                try
                {
                    string tempPath = Path.Combine(
                        Path.GetTempPath(),
                        "ApexSenseBridge-Setup-" + Guid.NewGuid().ToString("N") + ".exe");
                    RaiseStatus(LocalizationManager.Format("Loc_UpdateDownloadingSetup", info.LatestVersion));
                    using (WebClient wc = new WebClient())
                    {
                        await wc.DownloadFileTaskAsync(info.InstallerUrl, tempPath);
                    }

                    string verificationError;
                    if (ReleaseSecurity.VerifyInstaller(
                        tempPath,
                        info.LatestVersion,
                        Assembly.GetExecutingAssembly().Location,
                        out verificationError))
                    {
                        ProcessStartInfo psi = new ProcessStartInfo(tempPath);
                        psi.UseShellExecute = true;
                        Process.Start(psi);
                        return true;
                    }
                    try { File.Delete(tempPath); } catch { }
                    UpdateDialog.ShowError(LocalizationManager.Get("Loc_UpdateDialogTitle"),
                        "The downloaded installer was not launched because its identity could not be verified.\n\n" +
                        verificationError);
                }
                catch (Exception ex)
                {
                    UpdateDialog.ShowWarning(LocalizationManager.Get("Loc_UpdateDialogTitle"),
                        LocalizationManager.Get("Loc_UpdateError") + ex.Message);
                }
            }
            return false;
        }

        private static void OpenReleasePage(UpdateInfo info)
        {
            string targetUrl = (info != null && !string.IsNullOrEmpty(info.ReleaseUrl)) ? info.ReleaseUrl : GitHubReleasesPage;
            try
            {
                ProcessStartInfo psi = new ProcessStartInfo(targetUrl);
                psi.UseShellExecute = true;
                Process.Start(psi);
            }
            catch
            {
            }
        }

        private bool IsNewerVersion(string latestStr, string currentStr)
        {
            try
            {
                Version latest;
                Version current;

                if (Version.TryParse(latestStr, out latest) && Version.TryParse(currentStr, out current))
                {
                    return latest > current;
                }

                string[] lParts = latestStr.Split('.');
                string[] cParts = currentStr.Split('.');
                int maxLen = Math.Max(lParts.Length, cParts.Length);

                for (int i = 0; i < maxLen; i++)
                {
                    int lNum = 0;
                    int cNum = 0;
                    if (i < lParts.Length) int.TryParse(lParts[i], out lNum);
                    if (i < cParts.Length) int.TryParse(cParts[i], out cNum);

                    if (lNum > cNum) return true;
                    if (lNum < cNum) return false;
                }
            }
            catch
            {
            }
            return false;
        }
    }
}
