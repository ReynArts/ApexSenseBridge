using ApexSenseBridgeTray.Common;
using ApexSenseBridgeTray.Models;
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Net.Http;
using System.Reflection;
using System.Security.Cryptography;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using System.Web.Script.Serialization;

namespace ApexSenseBridgeTray.Services
{
    public sealed class PortableUpdateRequest
    {
        public string ZipUrl { get; set; }
        public string ChecksumUrl { get; set; }
        public string ExpectedVersion { get; set; }
        public string InstallDirectory { get; set; }
        public int ParentProcessId { get; set; }
        public bool Relaunch { get; set; }
        public string ReleaseUrl { get; set; }
    }

    /// <summary>
    /// Checksum-verified automatic update from the project's portable ZIP.
    /// The download and replacement run in a helper copy of the Tray (outside
    /// the install directory), so the running Tray executable is not locked and
    /// the progress window can stay open while files are replaced.
    /// </summary>
    internal static class PortableUpdateService
    {
        public const string HelperArgument = "--apply-portable-update";
        public const string PortableAssetName = "ApexSenseBridge-Portable.zip";
        public const string ChecksumAssetName = "SHA256SUMS.txt";
        private const string ReleaseDownloadPrefix = "/ReynArts/ApexSenseBridge/releases/download/";

        public static bool IsHelperInvocation(string[] args)
        {
            return args != null && args.Length == 2 &&
                   string.Equals(args[0], HelperArgument, StringComparison.OrdinalIgnoreCase);
        }

        public static bool IsExpectedAssetUrl(string url, string expectedName)
        {
            Uri uri;
            if (string.IsNullOrWhiteSpace(url) || !Uri.TryCreate(url, UriKind.Absolute, out uri)) return false;
            if (!string.Equals(uri.Scheme, Uri.UriSchemeHttps, StringComparison.OrdinalIgnoreCase) ||
                !string.Equals(uri.Host, "github.com", StringComparison.OrdinalIgnoreCase)) return false;
            if (!uri.AbsolutePath.StartsWith(ReleaseDownloadPrefix, StringComparison.OrdinalIgnoreCase)) return false;
            string fileName = Uri.UnescapeDataString(uri.Segments[uri.Segments.Length - 1].Trim('/'));
            return string.Equals(fileName, expectedName, StringComparison.OrdinalIgnoreCase);
        }

        public static string GetInstallDirectory()
        {
            try
            {
                string location = Assembly.GetExecutingAssembly().Location;
                return string.IsNullOrWhiteSpace(location) ? null : Path.GetDirectoryName(Path.GetFullPath(location));
            }
            catch
            {
                return null;
            }
        }

        /// <summary>
        /// Copies the Tray into a temporary helper directory, writes the request
        /// and launches it. The caller must let the Tray exit afterwards.
        /// </summary>
        public static bool TryStartAutomaticUpdate(UpdateInfo info, string installDirectory,
                                                   int parentProcessId, out string error,
                                                   bool relaunch = true)
        {
            error = null;
            try
            {
                if (info == null || string.IsNullOrWhiteSpace(info.PortableZipUrl) ||
                    string.IsNullOrWhiteSpace(info.ChecksumUrl) ||
                    string.IsNullOrWhiteSpace(info.LatestVersion))
                {
                    error = "The release does not provide a portable update archive.";
                    return false;
                }
                if (!IsExpectedAssetUrl(info.PortableZipUrl, PortableAssetName) ||
                    !IsExpectedAssetUrl(info.ChecksumUrl, ChecksumAssetName))
                {
                    error = "The update asset URL is not the official GitHub release path.";
                    return false;
                }
                if (string.IsNullOrWhiteSpace(installDirectory) || !Directory.Exists(installDirectory) ||
                    !File.Exists(Path.Combine(installDirectory, "ApexSenseBridgeTray.exe")) ||
                    !File.Exists(Path.Combine(installDirectory, "ApexSenseBridge.exe")))
                {
                    error = "The portable installation folder could not be identified.";
                    return false;
                }

                string tray = Assembly.GetExecutingAssembly().Location;
                if (string.IsNullOrWhiteSpace(tray) || !File.Exists(tray))
                {
                    error = "The Tray executable could not be located.";
                    return false;
                }

                string helperDirectory = Path.Combine(Path.GetTempPath(),
                    "ApexSenseBridge-PortableUpdate-" + Guid.NewGuid().ToString("N"));
                Directory.CreateDirectory(helperDirectory);
                string helperTray = Path.Combine(helperDirectory, "ApexSenseBridgeTray.exe");
                File.Copy(tray, helperTray, true);
                string config = tray + ".config";
                if (File.Exists(config)) File.Copy(config, helperTray + ".config", true);

                var request = new PortableUpdateRequest
                {
                    ZipUrl = info.PortableZipUrl,
                    ChecksumUrl = info.ChecksumUrl,
                    ExpectedVersion = info.LatestVersion.Trim(),
                    InstallDirectory = Path.GetFullPath(installDirectory),
                    ParentProcessId = parentProcessId,
                    Relaunch = relaunch,
                    ReleaseUrl = info.ReleaseUrl
                };
                string requestPath = Path.Combine(helperDirectory, "request.json");
                var serializer = new JavaScriptSerializer();
                File.WriteAllText(requestPath, serializer.Serialize(request),
                    new UTF8Encoding(false));

                var start = new ProcessStartInfo(helperTray,
                    HelperArgument + " \"" + requestPath.Replace("\"", "\\\"") + "\"")
                {
                    WorkingDirectory = helperDirectory,
                    UseShellExecute = false
                };
                Process helper = Process.Start(start);
                if (helper == null)
                {
                    error = "The update helper could not be started.";
                    return false;
                }
                using (helper) { }
                return true;
            }
            catch (Exception ex)
            {
                error = ex.Message;
                return false;
            }
        }

        public static PortableUpdateRequest TryReadRequest(string requestPath)
        {
            var serializer = new JavaScriptSerializer { MaxJsonLength = int.MaxValue };
            return serializer.Deserialize<PortableUpdateRequest>(
                File.ReadAllText(requestPath, Encoding.UTF8));
        }

        public static void ValidateRequest(PortableUpdateRequest request)
        {
            if (request == null) throw new InvalidOperationException("The update request is missing.");
            if (!IsExpectedAssetUrl(request.ZipUrl, PortableAssetName)) throw new InvalidOperationException("Invalid archive URL.");
            if (!IsExpectedAssetUrl(request.ChecksumUrl, ChecksumAssetName)) throw new InvalidOperationException("Invalid checksum URL.");
            if (string.IsNullOrWhiteSpace(request.ExpectedVersion)) throw new InvalidOperationException("The expected version is missing.");
            if (string.IsNullOrWhiteSpace(request.InstallDirectory) || !Directory.Exists(request.InstallDirectory) ||
                !File.Exists(Path.Combine(request.InstallDirectory, "ApexSenseBridgeTray.exe")) ||
                !File.Exists(Path.Combine(request.InstallDirectory, "ApexSenseBridge.exe")))
            {
                throw new InvalidOperationException("The installation folder could not be identified.");
            }
        }

        /// <summary>
        /// Downloads and verifies the new portable ZIP, then replaces only the
        /// files shipped in it. Existing files are backed up and restored if a
        /// copy fails. Returns the path to the installed Tray executable.
        /// </summary>
        public static async Task<string> ExecuteAsync(PortableUpdateRequest request,
                                                       Action<string, string, double> report)
        {
            ValidateRequest(request);
            report(LocalizationManager.Get("Loc_PortableUpdateWaiting"), string.Empty, 0);
            WaitForParent(request.ParentProcessId);

            string helperDirectory = Path.GetDirectoryName(Assembly.GetExecutingAssembly().Location);
            string zipPath = Path.Combine(helperDirectory, "ApexSenseBridge-Portable.zip");
            string payloadDirectory = Path.Combine(helperDirectory, "payload");
            string backupDirectory = Path.Combine(helperDirectory, "backup");
            if (File.Exists(zipPath)) File.Delete(zipPath);
            if (Directory.Exists(payloadDirectory)) Directory.Delete(payloadDirectory, true);
            if (Directory.Exists(backupDirectory)) Directory.Delete(backupDirectory, true);

            string downloadStatus = string.Format(LocalizationManager.Get("Loc_PortableUpdateDownloading"),
                request.ExpectedVersion);
            report(downloadStatus, string.Empty, 0);
            string checksumText = await DownloadTextAsync(request.ChecksumUrl);
            string expectedHash = ParseChecksum(checksumText, PortableAssetName);
            if (string.IsNullOrEmpty(expectedHash))
            {
                throw new InvalidOperationException(LocalizationManager.Get("Loc_PortableUpdateInvalidPackage"));
            }

            await DownloadZipAsync(request.ZipUrl, zipPath, downloadStatus, report);

            report(LocalizationManager.Get("Loc_PortableUpdateVerifying"), string.Empty, 100);
            string actualHash = ComputeSha256(zipPath);
            if (!string.Equals(actualHash, expectedHash, StringComparison.OrdinalIgnoreCase))
            {
                throw new InvalidOperationException(LocalizationManager.Get("Loc_PortableUpdateChecksumMismatch"));
            }

            report(LocalizationManager.Get("Loc_PortableUpdateExtracting"), string.Empty, 0);
            ExtractZipSafe(zipPath, payloadDirectory, report);
            string sourceRoot = Directory.Exists(Path.Combine(payloadDirectory, "ApexSenseBridge-Portable"))
                ? Path.Combine(payloadDirectory, "ApexSenseBridge-Portable")
                : payloadDirectory;
            ValidatePayloadVersions(sourceRoot, request.ExpectedVersion);

            report(LocalizationManager.Get("Loc_PortableUpdateApplying"), string.Empty, 0);
            ApplyPayload(sourceRoot, request.InstallDirectory, backupDirectory, report);

            string trayPath = Path.Combine(request.InstallDirectory, "ApexSenseBridgeTray.exe");
            report(LocalizationManager.Get("Loc_PortableUpdateDone"), string.Empty, 100);

            try
            {
                if (request.Relaunch)
                {
                    Process.Start(new ProcessStartInfo(trayPath)
                    {
                        UseShellExecute = true,
                        WorkingDirectory = request.InstallDirectory
                    });
                }
            }
            catch
            {
            }
            try { Directory.Delete(payloadDirectory, true); } catch { }
            try { Directory.Delete(backupDirectory, true); } catch { }
            return trayPath;
        }

        private static void WaitForParent(int parentProcessId)
        {
            if (parentProcessId <= 0) return;
            var deadline = DateTime.UtcNow.AddSeconds(60);
            while (DateTime.UtcNow < deadline)
            {
                try
                {
                    using (Process process = Process.GetProcessById(parentProcessId))
                    {
                        if (process.HasExited) return;
                    }
                }
                catch (ArgumentException)
                {
                    return;
                }
                catch
                {
                }
                Thread.Sleep(100);
            }
            throw new TimeoutException(LocalizationManager.Get("Loc_PortableUpdateTimeout"));
        }

        private static async Task<string> DownloadTextAsync(string url)
        {
            using (var client = new HttpClient { Timeout = TimeSpan.FromSeconds(30) })
            {
                client.DefaultRequestHeaders.Add("User-Agent", "ApexSenseBridgeTray/1.0");
                using (HttpResponseMessage response = await client.GetAsync(url))
                {
                    response.EnsureSuccessStatusCode();
                    return await response.Content.ReadAsStringAsync();
                }
            }
        }

        private static async Task DownloadZipAsync(string url, string destination, string status,
                                                  Action<string, string, double> report)
        {
            using (var client = new HttpClient { Timeout = Timeout.InfiniteTimeSpan })
            {
                client.DefaultRequestHeaders.Add("User-Agent", "ApexSenseBridgeTray/1.0");
                using (HttpResponseMessage response = await client.GetAsync(url, HttpCompletionOption.ResponseHeadersRead))
                {
                    response.EnsureSuccessStatusCode();
                    long total = response.Content.Headers.ContentLength ?? -1;
                    using (Stream source = await response.Content.ReadAsStreamAsync())
                    using (var target = new FileStream(destination, FileMode.Create, FileAccess.Write, FileShare.None))
                    {
                        byte[] buffer = new byte[81920];
                        long received = 0;
                        var watch = Stopwatch.StartNew();
                        int read;
                        while ((read = await source.ReadAsync(buffer, 0, buffer.Length)) > 0)
                        {
                            await target.WriteAsync(buffer, 0, read);
                            received += read;
                            if (watch.ElapsedMilliseconds >= 100 || (total > 0 && received >= total))
                            {
                                watch.Restart();
                                double percent = total > 0 ? Math.Min(100.0, received * 100.0 / total) : 0;
                                string detail = total > 0
                                    ? string.Format(CultureInfo.CurrentCulture,
                                        LocalizationManager.Get("Loc_PortableUpdateProgress"),
                                        (received / 1048576.0).ToString("0.0", CultureInfo.CurrentCulture),
                                        (total / 1048576.0).ToString("0.0", CultureInfo.CurrentCulture))
                                    : string.Empty;
                                report(status, detail, percent);
                            }
                        }
                    }
                }
            }
        }

        private static string ParseChecksum(string text, string fileName)
        {
            if (string.IsNullOrEmpty(text)) return null;
            foreach (string rawLine in text.Split(new[] { '\r', '\n' }, StringSplitOptions.RemoveEmptyEntries))
            {
                string line = rawLine.Trim();
                int split = line.IndexOf(' ');
                if (split != 64) continue;
                string hash = line.Substring(0, 64);
                if (hash.Any(c => !Uri.IsHexDigit(c))) continue;
                string name = line.Substring(64).Trim();
                if (name.StartsWith("*", StringComparison.Ordinal)) name = name.Substring(1);
                if (string.Equals(name, fileName, StringComparison.OrdinalIgnoreCase)) return hash;
            }
            return null;
        }

        private static string ComputeSha256(string filePath)
        {
            using (var sha = SHA256.Create())
            using (var stream = File.OpenRead(filePath))
            {
                return string.Concat(sha.ComputeHash(stream).Select(value => value.ToString("x2")));
            }
        }

        private static string SafeCombine(string root, string relativePath)
        {
            string normalized = relativePath.Replace('/', Path.DirectorySeparatorChar).Replace('\\', Path.DirectorySeparatorChar);
            if (string.IsNullOrWhiteSpace(normalized) || Path.IsPathRooted(normalized) || normalized.Contains(":"))
                throw new InvalidOperationException(LocalizationManager.Get("Loc_PortableUpdateInvalidPackage"));
            string rootFull = Path.GetFullPath(root).TrimEnd(Path.DirectorySeparatorChar) + Path.DirectorySeparatorChar;
            string full = Path.GetFullPath(Path.Combine(root, normalized));
            if (!full.StartsWith(rootFull, StringComparison.OrdinalIgnoreCase))
                throw new InvalidOperationException(LocalizationManager.Get("Loc_PortableUpdateInvalidPackage"));
            return full;
        }

        private static void ExtractZipSafe(string zipPath, string destination, Action<string, string, double> report)
        {
            Directory.CreateDirectory(destination);
            using (ZipArchive archive = ZipFile.OpenRead(zipPath))
            {
                int total = Math.Max(1, archive.Entries.Count);
                int index = 0;
                foreach (ZipArchiveEntry entry in archive.Entries)
                {
                    index++;
                    string name = entry.FullName.Replace('\\', '/');
                    if (string.IsNullOrWhiteSpace(name)) continue;
                    string full = SafeCombine(destination, name);
                    if (name.EndsWith("/", StringComparison.Ordinal))
                    {
                        Directory.CreateDirectory(full);
                    }
                    else
                    {
                        Directory.CreateDirectory(Path.GetDirectoryName(full));
                        entry.ExtractToFile(full, true);
                    }
                    if (index % 4 == 0 || index == total)
                    {
                        report(LocalizationManager.Get("Loc_PortableUpdateExtracting"), name, index * 100.0 / total);
                    }
                }
            }
        }

        private static string ReadProductVersion(string executablePath)
        {
            if (!File.Exists(executablePath)) return null;
            string product = FileVersionInfo.GetVersionInfo(executablePath).ProductVersion;
            return (product ?? string.Empty).Trim('\0', ' ', '\t', '\r', '\n');
        }

        private static bool SameVersion(string actual, string expected)
        {
            Version left, right;
            if (Version.TryParse((actual ?? string.Empty).TrimStart('v', 'V').Trim(), out left) &&
                Version.TryParse((expected ?? string.Empty).TrimStart('v', 'V').Trim(), out right))
            {
                return left.Major == right.Major && left.Minor == right.Minor && left.Build == right.Build;
            }
            return string.Equals(actual, expected, StringComparison.OrdinalIgnoreCase);
        }

        private static void ValidatePayloadVersions(string sourceRoot, string expectedVersion)
        {
            string trayVersion = ReadProductVersion(Path.Combine(sourceRoot, "ApexSenseBridgeTray.exe"));
            string engineVersion = ReadProductVersion(Path.Combine(sourceRoot, "ApexSenseBridge.exe"));
            if (!SameVersion(trayVersion, expectedVersion) || !SameVersion(engineVersion, expectedVersion))
            {
                throw new InvalidOperationException(LocalizationManager.Get("Loc_PortableUpdateVersionMismatch") +
                    " (" + trayVersion + " / " + engineVersion + " != " + expectedVersion + ")");
            }
        }

        private static void ApplyPayload(string sourceRoot, string installDirectory, string backupDirectory,
                                     Action<string, string, double> report)
        {
            string sourceFull = Path.GetFullPath(sourceRoot).TrimEnd(Path.DirectorySeparatorChar) + Path.DirectorySeparatorChar;
            string[] files = Directory.GetFiles(sourceRoot, "*", SearchOption.AllDirectories);
            if (files.Length == 0) throw new InvalidOperationException(LocalizationManager.Get("Loc_PortableUpdateInvalidPackage"));
            var backedUp = new List<string>();
            var added = new List<string>();
            try
            {
                for (int index = 0; index < files.Length; index++)
                {
                    string source = files[index];
                    string relative = source.Substring(sourceFull.Length);
                    string destination = SafeCombine(installDirectory, relative);
                    string backup = SafeCombine(backupDirectory, relative);
                    Directory.CreateDirectory(Path.GetDirectoryName(destination));
                    if (File.Exists(destination))
                    {
                        Directory.CreateDirectory(Path.GetDirectoryName(backup));
                        File.Copy(destination, backup, true);
                        backedUp.Add(relative);
                    }
                    else
                    {
                        added.Add(relative);
                    }
                    File.Copy(source, destination, true);
                    if (index % 4 == 0 || index == files.Length - 1)
                    {
                        report(LocalizationManager.Get("Loc_PortableUpdateApplying"), relative,
                            (index + 1) * 100.0 / files.Length);
                    }
                }
            }
            catch
            {
                for (int i = backedUp.Count - 1; i >= 0; i--)
                {
                    try
                    {
                        File.Copy(SafeCombine(backupDirectory, backedUp[i]),
                            SafeCombine(installDirectory, backedUp[i]), true);
                    }
                    catch { }
                }
                for (int i = added.Count - 1; i >= 0; i--)
                {
                    try { File.Delete(SafeCombine(installDirectory, added[i])); } catch { }
                }
                throw;
            }
        }
    }
}
