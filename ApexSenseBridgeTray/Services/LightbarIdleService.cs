using ApexSenseBridge.Common;
using ApexSenseBridgeTray.Common;
using ApexSenseBridgeTray.Models;
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Text;
using System.Threading;

namespace ApexSenseBridgeTray.Services
{
    // Supervises the hidden ApexSenseBridgeRGB helper that
    // applies the APEX 5 / APEX 6 Pro default or per-game RGB color while no
    // bridge session owns the controller. The helper reads the state file on
    // every poll and pauses itself while a bridge engine is running.
    internal sealed class LightbarIdleService : IDisposable
    {
        internal static string StateFilePath
        {
            get
            {
                return Path.Combine(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "ApexSenseBridge"),
                                    "lightbar_idle_state.txt");
            }
        }

        internal static string StopFilePath
        {
            get
            {
                return Path.Combine(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "ApexSenseBridge"),
                                    "lightbar_idle.stop");
            }
        }

        // The bridge engine polls this sibling file of the live state file.
        // Controller tests write a fresh token here after their temporary RGB
        // feedback so the engine restores the active fallback or the original
        // Space Station lighting instead of leaving the test's PS blue on.
        internal static string RestoreRequestFilePath
        {
            get
            {
                return Path.Combine(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "ApexSenseBridge"),
                                    "lightbar_restore.request");
            }
        }

        internal static void RequestBridgeLightbarRestore()
        {
            try
            {
                Directory.CreateDirectory(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "ApexSenseBridge"));
                File.WriteAllText(RestoreRequestFilePath,
                                  Guid.NewGuid().ToString("N"));
            }
            catch { }
        }

        // Exact command line contract with src/cli/LightbarIdle.cpp.
        internal static string BuildHelperArguments(int ownerPid, string stopFile, string stateFile)
        {
            return "lightbar-idle --owner-pid " +
                   ownerPid.ToString(CultureInfo.InvariantCulture) +
                   " --stop-file \"" + (stopFile ?? string.Empty) + "\" --state-file \"" +
                   (stateFile ?? string.Empty) + "\" --poll-ms 500";
        }

        private readonly object sync = new object();
        private static readonly object activeInstanceLock = new object();
        private static LightbarIdleService activeInstance;
        private int controllerTestLeases;
        private bool controllerTestSuspended;
        private bool bridgeSuspended;
        private bool firmwareSuspended;
        private readonly TraySettings settings;
        private readonly CloudGameListService gameListService;
        private readonly ExecutableLearningService learningService;
        private readonly Func<string> runningGameTitleProvider;
        private readonly string stateFile = StateFilePath;
        private readonly string stopFile = StopFilePath;
        private readonly Timer stateTimer;
        private readonly Timer restartTimer;
        private Process process;
        private bool started;
        private bool supervising;
        private bool stopping;
        private bool loggedStartFailure;
        private bool disposed;
        private string lastStateText;

        public LightbarIdleService(TraySettings settings,
                                   CloudGameListService gameListService,
                                   ExecutableLearningService learningService,
                                   Func<string> runningGameTitleProvider = null)
        {
            this.settings = settings;
            this.gameListService = gameListService;
            this.learningService = learningService;
            this.runningGameTitleProvider = runningGameTitleProvider;
            stateTimer = new Timer(_ => Refresh(), null,
                                   Timeout.Infinite, Timeout.Infinite);
            restartTimer = new Timer(_ => EnsureRunning(), null,
                                     Timeout.Infinite, Timeout.Infinite);
            lock (activeInstanceLock)
            {
                activeInstance = this;
            }
        }

        // Controller Test switches the controller to direct CLI commands
        // (test-trigger / test-rumble / test-rgb) when no bridge session owns
        // it. The idle RGB helper also holds the same controller and writes
        // its lighting RAM; its pause-on-other-process reaction restores the
        // original lighting mid-test, which made RGB flicker and left direct
        // trigger/vibration commands racing with the helper's HID traffic.
        // Stop the helper cleanly while the test window is open, then let it
        // reapply the idle/game colour when the window closes.
        internal static void SuspendForControllerTest()
        {
            LightbarIdleService service;
            lock (activeInstanceLock)
            {
                service = activeInstance;
            }
            if (service != null) service.SuspendForControllerTestCore();
        }

        internal static void ResumeAfterControllerTest()
        {
            LightbarIdleService service;
            lock (activeInstanceLock)
            {
                service = activeInstance;
            }
            if (service != null) service.ResumeAfterControllerTestCore();
        }

        private void SuspendForControllerTestCore()
        {
            lock (sync)
            {
                if (disposed) return;
                ++controllerTestLeases;
                if (controllerTestSuspended) return;
                controllerTestSuspended = true;
                if (!started) return;
                try
                {
                    StopHelperLocked();
                    AppLog.WriteLine("tray_detection.log",
                        "[LightbarIdle] Helper stopped for controller test (direct HID tests get exclusive access).");
                }
                catch (Exception ex)
                {
                    try
                    {
                        AppLog.WriteLine("tray_detection.log",
                            "[LightbarIdle] Controller-test suspend failed: " + ex.Message);
                    }
                    catch { }
                }
            }
        }

        private void ResumeAfterControllerTestCore()
        {
            bool resume = false;
            lock (sync)
            {
                if (controllerTestLeases > 0) --controllerTestLeases;
                if (controllerTestLeases == 0 && controllerTestSuspended)
                {
                    controllerTestSuspended = false;
                    resume = true;
                }
            }
            if (!resume) return;
            try
            {
                Refresh();
                AppLog.WriteLine("tray_detection.log",
                    "[LightbarIdle] Resumed after controller test.");
            }
            catch (Exception ex)
            {
                try
                {
                    AppLog.WriteLine("tray_detection.log",
                        "[LightbarIdle] Controller-test resume failed: " + ex.Message);
                }
                catch { }
            }
        }

        // While a bridge engine owns the controller, both Tray background
        // helpers only sit paused on the same HID device. Stop the idle-RGB
        // helper process for the duration of the bridge so Task Manager shows
        // Tray + bridge + HID watchdog instead of five ApexSenseBridge
        // processes; the bridge restores game/idle lighting itself. A stopped
        // process also cannot race the bridge's HID open during startup.
        internal static void SuspendForBridge()
        {
            LightbarIdleService service;
            lock (activeInstanceLock) { service = activeInstance; }
            if (service != null) service.SuspendForBridgeCore();
        }

        internal static void ResumeAfterBridge()
        {
            LightbarIdleService service;
            lock (activeInstanceLock) { service = activeInstance; }
            if (service != null) service.ResumeAfterBridgeCore();
        }

        internal static void SuspendForFirmwareUpdate()
        {
            LightbarIdleService service;
            lock (activeInstanceLock) { service = activeInstance; }
            if (service != null) service.SuspendForFirmwareUpdateCore();
        }

        internal static void ResumeAfterFirmwareUpdate()
        {
            LightbarIdleService service;
            lock (activeInstanceLock) { service = activeInstance; }
            if (service != null) service.ResumeAfterFirmwareUpdateCore();
        }

        private void SuspendForFirmwareUpdateCore()
        {
            lock (sync)
            {
                if (disposed || firmwareSuspended) return;
                firmwareSuspended = true;
                try
                {
                    StopHelperLocked();
                    AppLog.WriteLine("tray_detection.log",
                        "[FirmwareMode] Lightbar idle helper stopped.");
                }
                catch (Exception ex)
                {
                    try { AppLog.WriteLine("tray_detection.log", "[FirmwareMode] Lightbar suspend failed: " + ex.Message); } catch { }
                }
            }
        }

        private void ResumeAfterFirmwareUpdateCore()
        {
            lock (sync)
            {
                if (!firmwareSuspended) return;
                firmwareSuspended = false;
            }
            try
            {
                Refresh();
                AppLog.WriteLine("tray_detection.log",
                    "[FirmwareMode] Lightbar idle helper resumed.");
            }
            catch (Exception ex)
            {
                try { AppLog.WriteLine("tray_detection.log", "[FirmwareMode] Lightbar resume failed: " + ex.Message); } catch { }
            }
        }

        private void SuspendForBridgeCore()
        {
            lock (sync)
            {
                if (disposed || bridgeSuspended) return;
                bridgeSuspended = true;
                if (!started) return;
                try
                {
                    StopHelperLocked();
                    AppLog.WriteLine("tray_detection.log",
                        "[LightbarIdle] Helper stopped while bridge is active.");
                }
                catch (Exception ex)
                {
                    try
                    {
                        AppLog.WriteLine("tray_detection.log",
                            "[LightbarIdle] Bridge suspend failed: " + ex.Message);
                    }
                    catch { }
                }
            }
        }

        private void ResumeAfterBridgeCore()
        {
            lock (sync)
            {
                if (!bridgeSuspended) return;
                bridgeSuspended = false;
            }
            try
            {
                Refresh();
                AppLog.WriteLine("tray_detection.log",
                    "[LightbarIdle] Resumed after bridge.");
            }
            catch (Exception ex)
            {
                try
                {
                    AppLog.WriteLine("tray_detection.log",
                        "[LightbarIdle] Bridge resume failed: " + ex.Message);
                }
                catch { }
            }
        }

        public void Start()
        {
            lock (sync)
            {
                if (disposed || started) return;
                started = true;
                stateTimer.Change(1000, 1000);
            }
            Refresh();
        }

        private void Refresh()
        {
            lock (sync)
            {
                if (disposed || !started) return;
                try
                {
                    RefreshLocked();
                }
                catch (Exception ex)
                {
                    try
                    {
                        AppLog.WriteLine("tray_detection.log",
                            "[LightbarIdle] Could not refresh the idle state: " + ex.Message);
                    }
                    catch { }
                }
            }
        }

        private void RefreshLocked()
        {
            string state = BuildStateText();
            if (string.IsNullOrEmpty(state))
            {
                supervising = false;
                restartTimer.Change(Timeout.Infinite, Timeout.Infinite);
                StopHelperLocked();
                DeleteStateFileLocked();
                return;
            }

            WriteStateIfChangedLocked(state);
            if (!supervising)
            {
                supervising = true;
                restartTimer.Change(3000, 5000);
            }
            EnsureRunningLocked();
        }

        private void EnsureRunning()
        {
            lock (sync)
            {
                if (disposed || !started || !supervising || stopping) return;
                EnsureRunningLocked();
            }
        }

        private void EnsureRunningLocked()
        {
            if (disposed || stopping || controllerTestSuspended || bridgeSuspended || firmwareSuspended) return;
            if (process != null && !process.HasExited) return;
            DisposeProcessLocked();
            StartHelperLocked();
        }

        private void StartHelperLocked()
        {
            if (process != null && !process.HasExited) return;
            DisposeProcessLocked();
            try
            {
                var engine = InstallLocator.ResolveHelper("ApexSenseBridgeRGB.exe");
                if (string.IsNullOrWhiteSpace(engine) || !File.Exists(engine))
                {
                    LogStartFailure("the engine executable was not found");
                    return;
                }
                Directory.CreateDirectory(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "ApexSenseBridge"));
                try { if (File.Exists(stopFile)) File.Delete(stopFile); } catch { }
                var arguments = BuildHelperArguments(
                    Process.GetCurrentProcess().Id, stopFile, stateFile);
                var startInfo = new ProcessStartInfo(engine, arguments)
                {
                    UseShellExecute = false,
                    CreateNoWindow = true,
                    WindowStyle = ProcessWindowStyle.Hidden,
                    WorkingDirectory = Path.GetDirectoryName(engine)
                };
                process = Process.Start(startInfo);
                if (process != null)
                {
                    loggedStartFailure = false;
                    AppLog.WriteLine("tray_detection.log",
                        "[LightbarIdle] Helper started.");
                }
                else
                {
                    LogStartFailure("the helper process could not be started");
                }
            }
            catch (Exception ex)
            {
                LogStartFailure(ex.Message);
            }
        }

        private void LogStartFailure(string detail)
        {
            if (loggedStartFailure) return;
            loggedStartFailure = true;
            try
            {
                AppLog.WriteLine("tray_detection.log",
                    "[LightbarIdle] Could not start the lightbar idle helper: " + detail);
            }
            catch { }
        }

        private void StopHelperLocked()
        {
            if (stopping) return;
            stopping = true;
            try
            {
                bool running = false;
                try { running = process != null && !process.HasExited; } catch { }
                if (running)
                {
                    try
                    {
                        Directory.CreateDirectory(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "ApexSenseBridge"));
                        File.WriteAllText(stopFile, "stop");
                    }
                    catch { }
                    try
                    {
                        if (!process.WaitForExit(2000))
                        {
                            try { process.Kill(); } catch { }
                            try { process.WaitForExit(1000); } catch { }
                        }
                    }
                    catch { }
                }
                DisposeProcessLocked();
                try { if (File.Exists(stopFile)) File.Delete(stopFile); } catch { }
                if (running)
                {
                    try
                    {
                        AppLog.WriteLine("tray_detection.log",
                            "[LightbarIdle] Helper stopped.");
                    }
                    catch { }
                }
            }
            finally
            {
                stopping = false;
            }
        }

        private void DisposeProcessLocked()
        {
            if (process == null) return;
            try { process.Dispose(); } catch { }
            process = null;
        }

        private void DeleteStateFileLocked()
        {
            lastStateText = null;
            try { if (File.Exists(stateFile)) File.Delete(stateFile); } catch { }
            try
            {
                var temp = stateFile + ".tmp";
                if (File.Exists(temp)) File.Delete(temp);
            }
            catch { }
        }

        private void WriteStateIfChangedLocked(string state)
        {
            if (string.Equals(state, lastStateText, StringComparison.Ordinal) &&
                File.Exists(stateFile))
            {
                return;
            }
            if (lastStateText == null && File.Exists(stateFile))
            {
                try
                {
                    if (string.Equals(File.ReadAllText(stateFile, Encoding.UTF8), state,
                                      StringComparison.Ordinal))
                    {
                        lastStateText = state;
                        return;
                    }
                }
                catch { }
            }

            Directory.CreateDirectory(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "ApexSenseBridge"));
            var temp = stateFile + ".tmp";
            File.WriteAllText(temp, state, new UTF8Encoding(false));
            if (File.Exists(stateFile))
            {
                try { File.Replace(temp, stateFile, null); }
                catch
                {
                    File.Copy(temp, stateFile, true);
                    try { File.Delete(temp); } catch { }
                }
            }
            else
            {
                File.Move(temp, stateFile);
            }
            lastStateText = state;
        }

        public void Dispose()
        {
            lock (sync)
            {
                if (disposed) return;
                disposed = true;
                bool wasStarted = started;
                started = false;
                supervising = false;
                try { stateTimer.Change(Timeout.Infinite, Timeout.Infinite); } catch { }
                try { restartTimer.Change(Timeout.Infinite, Timeout.Infinite); } catch { }
                if (wasStarted)
                {
                    try { StopHelperLocked(); } catch { }
                    DeleteStateFileLocked();
                }
                try { stateTimer.Dispose(); } catch { }
                try { restartTimer.Dispose(); } catch { }
            }
            lock (activeInstanceLock)
            {
                if (ReferenceEquals(activeInstance, this)) activeInstance = null;
            }
        }

        // Builds the exact state file consumed by the lightbar-idle helper and
        // read live by a bridge via --lightbar-state-file. The gameRunning /
        // activeGameColor lines let a manual bridge follow the actually
        // running game instead of its generic manual-bridge session title.
        // Returns an empty string when neither the default nor any game rule
        // would take effect, so the helper is not started at all.
        internal string BuildStateText()
        {
            var current = settings;
            if (current == null) return string.Empty;

            string defaultColor = TraySettings.NormalizeRgbHex(current.DefaultRgbColor);
            bool defaultEnabled = current.DefaultRgbEnabled && defaultColor.Length == 7;
            var gameLines = BuildGameLines(current);
            if (!defaultEnabled && gameLines.Count == 0) return string.Empty;
            string runningGame = ReadRunningGameTitle();

            var builder = new StringBuilder();
            builder.Append("version=1\n");
            builder.Append("defaultEnabled=").Append(defaultEnabled ? '1' : '0').Append('\n');
            if (defaultColor.Length == 7)
            {
                builder.Append("default=").Append(defaultColor.Substring(1)).Append('\n');
            }
            builder.Append("apex5Brightness=")
                .Append(BrightnessFor(current, "apex5").ToString(CultureInfo.InvariantCulture))
                .Append('\n');
            builder.Append("apex6Brightness=")
                .Append(BrightnessFor(current, "apex6").ToString(CultureInfo.InvariantCulture))
                .Append('\n');
            bool gameRunning = runningGame.Length > 0;
            builder.Append("gameRunning=").Append(gameRunning ? '1' : '0').Append('\n');
            if (gameRunning)
            {
                string activeGameColor = current.GetGameRgbColor(runningGame);
                if (activeGameColor.Length == 7)
                {
                    builder.Append("activeGameColor=")
                        .Append(activeGameColor.Substring(1))
                        .Append('\n');
                }
            }
            foreach (var line in gameLines)
            {
                builder.Append("game=").Append(line).Append('\n');
            }
            return builder.ToString();
        }

        private static int BrightnessFor(TraySettings current, string model)
        {
            var calibration = current.GetControllerCalibration(model);
            int brightness = calibration != null
                ? calibration.LightbarBrightnessPercent
                : 100;
            return Math.Max(0, Math.Min(100, brightness));
        }

        // The running-game provider is called on every state refresh (~1 s):
        // the engine applies the active game's color live during a manual
        // bridge, whose session title is not the game title. Never let a
        // failing process/window probe break the state file.
        private string ReadRunningGameTitle()
        {
            if (runningGameTitleProvider == null) return string.Empty;
            try
            {
                string title = runningGameTitleProvider();
                return string.IsNullOrWhiteSpace(title) ? string.Empty : title.Trim();
            }
            catch
            {
                return string.Empty;
            }
        }

        private List<string> BuildGameLines(TraySettings current)
        {
            var raw = new List<KeyValuePair<string, string>>();
            lock (current)
            {
                if (current.GameRgbColors != null)
                {
                    foreach (var item in current.GameRgbColors) raw.Add(item);
                }
            }
            if (raw.Count == 0) return new List<string>();

            var groups = new Dictionary<string, List<RgbGameEntry>>(
                StringComparer.OrdinalIgnoreCase);
            foreach (var item in raw)
            {
                string alias = (item.Key ?? string.Empty).Trim();
                if (alias.Length == 0) continue;
                string color = TraySettings.NormalizeRgbHex(item.Value);
                if (color.Length != 7) continue;
                var resolved = ResolveRgbGame(alias);
                string groupKey = resolved.Normalized.Length > 0
                    ? resolved.Normalized
                    : alias;
                List<RgbGameEntry> entries;
                if (!groups.TryGetValue(groupKey, out entries))
                {
                    entries = new List<RgbGameEntry>();
                    groups.Add(groupKey, entries);
                }
                entries.Add(new RgbGameEntry
                {
                    Alias = alias,
                    Color = color,
                    Game = resolved
                });
            }
            if (groups.Count == 0) return new List<string>();

            IReadOnlyList<LearnedExecutableBinding> bindings =
                learningService != null ? learningService.GetBindings() : null;
            var lines = new List<KeyValuePair<string, string>>();

            foreach (var group in groups)
            {
                string canonical = group.Key;
                var entries = group.Value;
                entries.Sort((left, right) =>
                    string.Compare(left.Alias, right.Alias, StringComparison.OrdinalIgnoreCase));

                RgbGameEntry primary = null;
                foreach (var entry in entries)
                {
                    if (string.Equals(entry.Alias, canonical, StringComparison.OrdinalIgnoreCase))
                    {
                        primary = entry;
                        break;
                    }
                }
                if (primary == null)
                {
                    foreach (var entry in entries)
                    {
                        if (entry.Game.Title.Length > 0 &&
                            string.Equals(entry.Alias, entry.Game.Title, StringComparison.OrdinalIgnoreCase))
                        {
                            primary = entry;
                            break;
                        }
                    }
                }
                if (primary == null) primary = entries[0];

                string title = primary.Game.Title.Length > 0
                    ? primary.Game.Title
                    : canonical;
                var aliases = new List<string>();
                foreach (var entry in entries) AddDistinctAlias(aliases, entry.Alias);
                AddDistinctAlias(aliases, canonical);
                AddDistinctAlias(aliases, title);

                var rule = new RgbGameRule(primary.Color);

                // 1. Explicit per-game executable configured in Tray settings.
                foreach (var alias in aliases)
                    rule.Add(current.GetGameExecutable(alias));

                var catalogGames = FindCatalogGames(canonical, aliases);

                // 3. Learned executable bindings for the game's normalized identity.
                if (bindings != null)
                {
                    foreach (var binding in bindings)
                    {
                        if (binding == null ||
                            !MatchesLearnedBinding(binding, canonical, aliases)) continue;
                        rule.Add(binding.Path);
                    }
                }

                // 4. Certified catalogue executable filenames.
                foreach (var game in catalogGames)
                {
                    if (game == null || game.Executables == null) continue;
                    foreach (var executable in game.Executables) rule.Add(executable);
                }

                if (rule.Patterns.Count == 0) continue;
                string line = rule.Color.TrimStart('#') + "|" + string.Join("|", rule.Patterns);
                lines.Add(new KeyValuePair<string, string>(canonical, line));
            }

            lines.Sort((left, right) =>
            {
                int byGame = string.Compare(left.Key, right.Key, StringComparison.OrdinalIgnoreCase);
                return byGame != 0
                    ? byGame
                    : string.Compare(left.Value, right.Value, StringComparison.Ordinal);
            });
            var result = new List<string>(lines.Count);
            foreach (var item in lines) result.Add(item.Value);
            return result;
        }

        private ResolvedRgbGame ResolveRgbGame(string alias)
        {
            var resolved = new ResolvedRgbGame
            {
                Normalized = CloudGameListService.Normalize(alias),
                Title = alias
            };

            SupportedGame catalog = null;
            if (gameListService != null) gameListService.TryFindExactGame(alias, out catalog);
            resolved.CatalogGame = catalog;
            if (catalog != null)
            {
                if (!string.IsNullOrWhiteSpace(catalog.Normalized))
                    resolved.Normalized = catalog.Normalized.Trim();
                if (!string.IsNullOrWhiteSpace(catalog.Title))
                    resolved.Title = catalog.Title.Trim();
            }


            if (resolved.Normalized.Length == 0)
                resolved.Normalized = CloudGameListService.Normalize(resolved.Title);

            if (resolved.CatalogGame == null && gameListService != null)
            {
                SupportedGame found;
                if (resolved.Normalized.Length > 0 &&
                    gameListService.TryFindExactGame(resolved.Normalized, out found) &&
                    found != null)
                {
                    resolved.CatalogGame = found;
                }
                else if (resolved.Title.Length > 0 &&
                         gameListService.TryFindExactGame(resolved.Title, out found) &&
                         found != null)
                {
                    resolved.CatalogGame = found;
                }
            }
            return resolved;
        }

        private List<SupportedGame> FindCatalogGames(string canonical, List<string> aliases)
        {
            var result = new List<SupportedGame>();
            if (gameListService == null) return result;
            var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            foreach (var alias in aliases)
            {
                SupportedGame game;
                if (!gameListService.TryFindExactGame(alias, out game) || game == null) continue;
                if (!CatalogMatchesGame(game, canonical)) continue;
                string key = (game.Normalized ?? string.Empty) + "\n" + (game.Title ?? string.Empty);
                if (seen.Add(key)) result.Add(game);
            }
            return result;
        }

        private static bool CatalogMatchesGame(SupportedGame game, string canonical)
        {
            if (game == null) return false;
            if (string.Equals((game.Normalized ?? string.Empty).Trim(), canonical,
                              StringComparison.OrdinalIgnoreCase)) return true;
            string normalizedTitle = CloudGameListService.Normalize(game.Title);
            return normalizedTitle.Length > 0 &&
                   string.Equals(normalizedTitle, canonical, StringComparison.OrdinalIgnoreCase);
        }

        private static bool MatchesLearnedBinding(LearnedExecutableBinding binding,
                                                  string canonical, List<string> aliases)
        {
            if (binding == null) return false;
            string value = (binding.GameNormalized ?? string.Empty).Trim();
            if (value.Length == 0) return false;
            if (string.Equals(value, canonical, StringComparison.OrdinalIgnoreCase)) return true;
            string normalized = CloudGameListService.Normalize(value);
            if (normalized.Length > 0 &&
                string.Equals(normalized, canonical, StringComparison.OrdinalIgnoreCase))
            {
                return true;
            }
            foreach (var alias in aliases)
            {
                if (string.Equals(value, alias, StringComparison.OrdinalIgnoreCase)) return true;
            }
            return false;
        }

        private static void AddDistinctAlias(List<string> aliases, string value)
        {
            if (string.IsNullOrWhiteSpace(value)) return;
            string trimmed = value.Trim();
            foreach (var alias in aliases)
            {
                if (string.Equals(alias, trimmed, StringComparison.OrdinalIgnoreCase)) return;
            }
            aliases.Add(trimmed);
        }

        private sealed class ResolvedRgbGame
        {
            public string Normalized = string.Empty;
            public string Title = string.Empty;
            public SupportedGame CatalogGame;
        }

        private sealed class RgbGameEntry
        {
            public string Alias;
            public string Color;
            public ResolvedRgbGame Game;
        }

        private sealed class RgbGameRule
        {
            private readonly HashSet<string> seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);

            public RgbGameRule(string color)
            {
                Color = color;
                Patterns = new List<string>();
            }

            public string Color { get; private set; }
            public List<string> Patterns { get; private set; }

            public bool Add(string value)
            {
                string pattern = (value ?? string.Empty).Trim();
                if (pattern.Length == 0) return false;
                if (pattern.IndexOf('|') >= 0 ||
                    pattern.IndexOf('\r') >= 0 ||
                    pattern.IndexOf('\n') >= 0 ||
                    pattern.IndexOf('\0') >= 0)
                {
                    return false;
                }
                if (!seen.Add(pattern)) return false;
                Patterns.Add(pattern);
                return true;
            }
        }
    }
}
