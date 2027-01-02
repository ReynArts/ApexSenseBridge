using ApexSenseBridgeTray.Common;
using ApexSenseBridgeTray.Models;
using ApexSenseBridgeTray.Services;
using ApexSenseBridge.Common;
using ApexSenseBridge.Security;
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Text;
using System.Threading;

internal static class TrayLearningTests
{
    private static int assertions;

    public static int Main(string[] args)
    {
        if (args.Length == 1 && args[0] == "--gyro-hardware") return TestGyroHardwareLifecycle();
        if (args.Length > 0 && (args[0] == "--fake-session" || args.Contains("--session-token"))) return RunFakeSession(args);
        if (args.Length > 0 && args[0].StartsWith("audio-test-", StringComparison.Ordinal))
        {
            Thread.Sleep(args[0] == "audio-test-tone" ? 60000 : 0);
            Console.WriteLine("{\"type\": \"summary\", \"ok\": true, \"device\": \"Mic\", \"frames\": 10, \"peak\": 0.5, \"rms\": 0.1}");
            return 0;
        }
        if (args.Length == 1 && args[0] == "--show")
        {
            using (var shown = EventWaitHandle.OpenExisting(Environment.GetEnvironmentVariable("ASB_TEST_SHOW_EVENT"))) shown.Set();
            return 0;
        }
        var testRoot = Path.Combine(
            Path.GetTempPath(),
            "ApexSenseBridge-LearningTests-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(testRoot);

        try
        {
            TestReleaseAssetPolicy();
            TestUpdateLaunchPolicy();
            TestPreReleaseUpdates();
            TestUpdateAttemptMarker();
            TestUpdateFlowContractAndLocalization();
            TestLatencyStatisticsAndTelemetry();
            TestGyroStreamParsing();
            TestVirtualDualSenseBridgeProtocol();
            TestAudioTestProtocol();
            TestAudioTestTarget();
            TestAudioTestTimeout();
            TestControllerTestRefusedDuringBridgeSession();
            TestColocatedEngineTakesPriority();
            TestStableLearningResolutionExportAndDeletion(testRoot);
            TestCancelledAndUnstableSessionsAreNotLearned(testRoot);
            TestConcurrentObservationsAreIndependent(testRoot);
            TestRepeatedObservationDoesNotRestartStabilityWindow(testRoot);
            TestImmediateShutdownFlushesValidatedBinding(testRoot);
            TestLimitedInformationProcessPathLookup();
            TestCorruptAndOversizedCaches(testRoot);
            TestAmbiguousSteamAppIdFallsBackToNormalizedIdentity(testRoot);
            TestDatabaseExecutableResolutionAndCollisions();
            TestShortGameNamesCannotFuzzyMatchUnrelatedProcesses();
            TestDatabaseExecutableMissPerformance();
            TestGeneratedDatabaseExecutableCoverage();
            TestCatalogAddedDates();
            TestCoverMemoryBudget();
            TestActivationPolicyStillAppliesAfterLearning();
            TestManualFixGamesPreservePhysicalInput();
            TestManualFixGuideEntries();
            TestPerGameApexProfileSettings();
            TestOnboardProfileSelectorLock();
            TestManualBridgeModeIsNotPersisted();
            TestTrayStartupOptions();
            TestStartupRegistration();
            TestStartupBridgeActivator();
            TestBridgeControllerWaiter();
            TestBridgeRestartAfterFailure();
            TestInterruptedSessionExpires();
            TestGameVibrationWhileOff();
            TestLightbarColorSettings();
            TestLightbarColorWindow();
            TestFirmwareUpdateGuard();
            TestFirmwareUpdatePause();
            TestSharedBridgeArguments();
            TestControllerCalibrations();
            TestLiveTuningResolution();
            TestExtendedVibrationGate();
            TestExtendedTriggerGate();
            TestInstallerStatisticsChoice();
            TestExtendedVibrationLocalization();
            TestSessionTuningClientProtocol();
            TestControllerBatteryReadings();
            TestControllerBatteryDetection();
            TestAudioRoutingSettings();
            TestStickTouchpadSettings();
            TestDualBridgeSettings();
            TestAudioHapticsSettings();
            TestGamePadSettings();
            TestGamePadSwitch();
            TestAudioHapticsTuning();
            TestAudioHapticsTest();
            TestAudioHapticsTexts();
            TestGameAudioProcess();
            TestInstalledGameDetector();
            TestWidgetControlService();
            TestWidgetControlServer();
            TestWidgetPackageLocator();
            TestWidgetBrokerLease();
            TestWidgetBrokerYield();
            TestReportRelayClient();
            TestControllerCalibrationDetection();
            TestMultipleControllerDetection();
            TestControllerSelection();
            TestBridgeControllerSwitch();
            TestGameExecutableSettings();
            TestCustomGameSettings();
            TestCustomGameCatalogue();
            TestCustomGameDetection(testRoot);
            TestCustomGameValidation(testRoot);
            TestCustomGameLocalization();
            TestApex6Rate2kHzSetting();
            TestApex6Rate2kHzLocalization();
            TestSessionStatusDiscovery();
            TestRecoveryPolicy();
            TestHidHideBusyDetection();
            TestInterruptedSessionRecovery();
            TestExternalRecoveryOwnership();
            TestControllerLostStatusMapping();
            TestControllerLostLocalization();
            TestControllerLostIsNotAFailure();
            TestControllerLostOnExternalSession();
            TestModelChangeRestart();
            TestRecoveryCancelledDuringStartup();
            TestRecoveryGameLifetimeTracking();
            TestStartRetryPolicy();
            TestXboxIconFinderSettings();
            TestAutomaticStartPause();
            TestIdentityFailureQuickRetry();
            TestIdentityFailureNotifiesOncePerGame();
            TestPidChurningFailureLoopPauses();
            TestUnexpectedEngineExitBacksOff();
            TestLauncherHandoffGraceAndInstallFolder();
            TestForegroundSwitchesNeverRestartSession();
            TestManualModeGameTuning();
            TestPreparedLaunchLifecycle();
            TestStoreLaunchLifecycle();
            TestInstalledGameStores(testRoot);
            TestInstalledGameSelection(testRoot);
            TestProcessLivenessClassification();
            TestProtectedGameProcessStaysAttached(testRoot);
            TestEngineMainEntry(testRoot);
            TestGameProcessSessionPidHandoff();
            TestPlatformClientsNeverCountAsGameProcesses();
            TestPidTrackingFastPathPerformance();
            TestMissPerformance(testRoot);
            TestSteamAlreadyRunningDetection();
            TestInstallerIdentityIgnoresVersionResourcePadding(testRoot);
            TestStartupDiagnosticsReport();
            assertions += UpdatePackageTests.Run(testRoot);
            Console.WriteLine("Tray executable learning tests passed ({0} assertions).", assertions);
            return 0;
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine(ex.ToString());
            return 1;
        }
        finally
        {
            try { Directory.Delete(testRoot, true); } catch { }
        }
    }

    private static void TestReleaseAssetPolicy()
    {
        const string officialUrl =
            "https://github.com/ReynArts/ApexSenseBridge/releases/download/v0.6.3/ApexSenseBridge-Setup.exe";
        Assert(ReleaseSecurity.IsExpectedSetupAsset(
            "ApexSenseBridge-Setup.exe", officialUrl),
            "the exact official setup asset should be accepted");
        Assert(!ReleaseSecurity.IsExpectedSetupAsset(
            "ApexSenseBridgeTray.exe", officialUrl),
            "a different release executable must be rejected");
        Assert(!ReleaseSecurity.IsExpectedSetupAsset(
            "ApexSenseBridge-Setup.exe",
            "https://github.com/SomeoneElse/ApexSenseBridge/releases/download/v0.6.3/ApexSenseBridge-Setup.exe"),
            "a setup asset from another repository must be rejected");
        Assert(!ReleaseSecurity.IsExpectedSetupAsset(
            "ApexSenseBridge-Setup.exe",
            "http://github.com/ReynArts/ApexSenseBridge/releases/download/v0.6.3/ApexSenseBridge-Setup.exe"),
            "an insecure download URL must be rejected");
        Assert(!ReleaseSecurity.IsExpectedSetupAsset(
            "ApexSenseBridge-Setup.exe",
            "https://github.com.evil.example/ReynArts/ApexSenseBridge/releases/download/v0.6.3/ApexSenseBridge-Setup.exe"),
            "a lookalike GitHub host must be rejected");
    }

    private static void TestUpdateLaunchPolicy()
    {
        Assert(UpdateLaunchPolicy.NormalizeVersion("v1.2.3") == "1.2.3" &&
               UpdateLaunchPolicy.NormalizeVersion("1.2.3.4") == "1.2.3" &&
               UpdateLaunchPolicy.NormalizeVersion("1.2") == "1.2.0" &&
               UpdateLaunchPolicy.NormalizeVersion(" V2.0.1 ") == "2.0.1",
            "release versions must normalize to Major.Minor.Build");
        Assert(UpdateLaunchPolicy.NormalizeVersion(null) == null &&
               UpdateLaunchPolicy.NormalizeVersion("") == null &&
               UpdateLaunchPolicy.NormalizeVersion("latest") == null &&
               UpdateLaunchPolicy.NormalizeVersion("1.2.3-") == null &&
               UpdateLaunchPolicy.NormalizeVersion("1.2.3-beta..1") == null &&
               UpdateLaunchPolicy.NormalizeVersion("1.2.3-beta 1") == null,
            "unparsable versions must not normalize");
        Assert(UpdateLaunchPolicy.IsSameOrNewer("1.2.0.0", "1.2.0") &&
               UpdateLaunchPolicy.IsSameOrNewer("1.3.0", "1.2.9") &&
               !UpdateLaunchPolicy.IsSameOrNewer("1.1.9", "1.2.0") &&
               !UpdateLaunchPolicy.IsSameOrNewer("garbage", "1.2.0"),
            "version ordering for the update marker is wrong");

        const string url = "https://github.com/ReynArts/ApexSenseBridge/releases/download/v1.2.0/ApexSenseBridge-Update.zip";
        Assert(UpdateLaunchPolicy.ShouldTryPackage(url, "1.2.0", null, true, true),
            "a usable package with the updater and engine present must be tried");
        Assert(!UpdateLaunchPolicy.ShouldTryPackage(null, "1.2.0", null, true, true) &&
               !UpdateLaunchPolicy.ShouldTryPackage("", "1.2.0", null, true, true),
            "a release without a package asset must use the full setup");
        Assert(!UpdateLaunchPolicy.ShouldTryPackage(url, "1.2.0", null, false, true),
            "a portable copy without the updater must use the full setup");
        Assert(!UpdateLaunchPolicy.ShouldTryPackage(url, "1.2.0", null, true, false),
            "an install without a co-located engine must use the full setup");
        Assert(!UpdateLaunchPolicy.ShouldTryPackage(url, "not-a-version", null, true, true),
            "an unparsable release version must use the full setup");
        Assert(!UpdateLaunchPolicy.ShouldTryPackage(url, "v1.2.0", "1.2.0", true, true),
            "a version whose package updater failed must use the full setup");
        Assert(UpdateLaunchPolicy.ShouldTryPackage(url, "1.3.0", "1.2.0", true, true),
            "a failure on one version must not block the next release");

        Assert(UpdateLaunchPolicy.BuildUpdaterArguments(
                   @"C:\Temp\ApexSenseBridge-Update-abc.zip", @"C:\Program Files\ApexSenseBridge", "v1.2.0", 4321) ==
               "--package \"C:\\Temp\\ApexSenseBridge-Update-abc.zip\" --install-dir \"C:\\Program Files\\ApexSenseBridge\" " +
               "--expected-version 1.2.0 --wait-pid 4321 --relaunch-tray",
            "the updater command line does not match the shared contract");
        var trailing = UpdateLaunchPolicy.BuildUpdaterArguments(
            @"C:\Temp\u.zip", @"C:\Program Files\ApexSenseBridge\", "1.2.0", 7);
        Assert(trailing != null && trailing.Contains("--install-dir \"C:\\Program Files\\ApexSenseBridge\" "),
            "a trailing backslash would escape the closing quote of the install directory");
        Assert(!UpdateLaunchPolicy.BuildUpdaterArguments(@"C:\Temp\u.zip", @"C:\Program Files\ApexSenseBridge", "1.2.0", 7)
                   .Contains("--force") &&
               !UpdateLaunchPolicy.BuildUpdaterArguments(@"C:\Temp\u.zip", @"C:\Program Files\ApexSenseBridge", "1.2.0", 7)
                   .Contains("--silent"),
            "the Tray must never force the updater past an active session");
        Assert(UpdateLaunchPolicy.BuildUpdaterArguments(@"C:\Temp\u"".zip", @"C:\App", "1.2.0", 7) == null &&
               UpdateLaunchPolicy.BuildUpdaterArguments(@"C:\Temp\u.zip", @"C:\App""x", "1.2.0", 7) == null &&
               UpdateLaunchPolicy.BuildUpdaterArguments(@"u.zip", @"C:\App", "1.2.0", 7) == null &&
               UpdateLaunchPolicy.BuildUpdaterArguments(@"C:\Temp\u.zip", @"C:\", "1.2.0", 7) == null &&
               UpdateLaunchPolicy.BuildUpdaterArguments(@"C:\Temp\u.zip", @"C:\App", "bogus", 7) == null &&
               UpdateLaunchPolicy.BuildUpdaterArguments(@"C:\Temp\u.zip", @"C:\App", "1.2.0", 0) == null &&
               UpdateLaunchPolicy.BuildUpdaterArguments("C:\\Temp\\u\r\n.zip", @"C:\App", "1.2.0", 7) == null,
            "unsafe or incomplete updater arguments must be refused");
    }

    private static void TestPreReleaseUpdates()
    {
        var order = new[] { "1.2.9", "1.3.0-alpha.1", "1.3.0-beta", "1.3.0-beta.1", "1.3.0-beta.2",
            "1.3.0-beta.10", "1.3.0-rc.1", "1.3.0", "1.3.1-beta.1" };
        for (int i = 0; i < order.Length; i++)
        {
            for (int j = 0; j < order.Length; j++)
            {
                Assert(ReleaseVersion.IsNewer("v" + order[i], order[j]) == (i > j),
                    "wrong order between " + order[i] + " and " + order[j]);
            }
        }
        Assert(ReleaseVersion.Normalize(" V1.3.0-Beta.2+abc ") == "1.3.0-beta.2" &&
               ReleaseVersion.Core("v1.3.0-beta.2") == "1.3.0" &&
               ReleaseVersion.IsPreRelease("1.3.0-beta.2") && !ReleaseVersion.IsPreRelease("1.3.0") &&
               !ReleaseVersion.IsNewer("latest", "1.3.0") && !ReleaseVersion.IsNewer("1.3.0", null),
            "pre-release labels are not read correctly");

        var settings = new TraySettings();
        Assert(settings.AcceptsPreReleases("1.3.0-beta.2") && !settings.AcceptsPreReleases("1.3.0"),
            "test versions must be offered by default to testers only");
        settings.ReceivePreReleases = false;
        Assert(!settings.AcceptsPreReleases("1.3.0-beta.2"), "a tester must be able to refuse test versions");
        settings.ReceivePreReleases = true;
        Assert(settings.AcceptsPreReleases("1.3.0"), "a stable user must be able to ask for test versions");
        var serializer = new System.Web.Script.Serialization.JavaScriptSerializer();
        Assert(serializer.Deserialize<TraySettings>(serializer.Serialize(settings)).ReceivePreReleases == true &&
               serializer.Deserialize<TraySettings>("{}").ReceivePreReleases == null,
            "the test version choice must survive a settings round trip and stay unset in older files");

        settings.BeginUpdateAttempt("v1.3.0-beta.2");
        Assert(settings.ResolveUpdateAttempt("1.3.0-beta.1") == "1.3.0-beta.2" &&
               settings.IsUpdatePackageBlocked("1.3.0-beta.2") && !settings.IsUpdatePackageBlocked("1.3.0-beta.3") &&
               !settings.IsUpdatePackageBlocked("1.3.0"),
            "a failed beta update must only block that beta");
        settings.BeginUpdateAttempt("1.3.0");
        Assert(settings.ResolveUpdateAttempt("1.3.0-beta.2") == "1.3.0",
            "still running a beta after an update to the final release is a failure");
        Assert(UpdateLaunchPolicy.BuildUpdaterArguments(@"C:\Temp\u.zip", @"C:\App", "v1.3.0-beta.2", 7)
                   .Contains("--expected-version 1.3.0-beta.2 "),
            "the updater must be told which beta it installs");

        Func<string, bool, bool, string> release = (tag, draft, setup) =>
            "{\"tag_name\":\"" + tag + "\",\"draft\":" + (draft ? "true" : "false") + ",\"assets\":[" +
            (setup ? "{\"name\":\"ApexSenseBridge-Setup.exe\",\"browser_download_url\":" +
                     "\"https://github.com/ReynArts/ApexSenseBridge/releases/download/" + tag + "/ApexSenseBridge-Setup.exe\"}"
                   : "") + "]}";
        Func<string, string, string> pick = (latest, recent) =>
        {
            string json = ReleaseFeed.PickNewest(latest, recent);
            return json == null ? null : (string)serializer.Deserialize<Dictionary<string, object>>(json)["tag_name"];
        };
        string stable = release("v1.2.2", false, true);
        string list = "[" + string.Join(",", release("v1.2.3", false, true), release("v1.3.0-beta.9", false, true),
            release("v1.3.0-beta.10", false, true), release("v1.4.0-beta.1", true, true),
            release("v1.3.0-beta.11", false, false), release("nightly", false, true)) + "]";
        Assert(pick(stable, null) == "v1.2.2", "without test versions the latest stable release must be kept");
        Assert(pick(stable, list) == "v1.3.0-beta.10",
            "the newest published test version with a setup must win over drafts and incomplete releases");
        Assert(pick(release("v1.3.0", false, true), list) == "v1.3.0", "the final release must win over its betas");
        Assert(pick(null, list) == "v1.3.0-beta.10" && pick("{\"message\":\"error\"}", list) == "v1.3.0-beta.10",
            "test versions must be found when the stable answer is missing");
        Assert(pick(stable, "{\"message\":\"rate limit\"}") == "v1.2.2" && pick(stable, "not json") == "v1.2.2" &&
               pick(null, null) == null && pick("<html>", null) == null,
            "an unusable answer must not break the update check");
    }

    private static void TestUpdateAttemptMarker()
    {
        var settings = new TraySettings();
        Assert(string.IsNullOrEmpty(settings.UpdateAttemptVersion) &&
               string.IsNullOrEmpty(settings.UpdatePackageFailedVersion) &&
               !settings.IsUpdatePackageBlocked("1.2.0") &&
               settings.ResolveUpdateAttempt("1.1.0") == null,
            "a fresh profile must have no update marker");

        settings.BeginUpdateAttempt("v1.2.0");
        Assert(settings.UpdateAttemptVersion == "1.2.0", "the attempted version was not recorded normalized");
        Assert(settings.ResolveUpdateAttempt("1.2.0.0") == null &&
               string.IsNullOrEmpty(settings.UpdateAttemptVersion) &&
               !settings.IsUpdatePackageBlocked("1.2.0"),
            "a start on the attempted version is a success and must clear the marker");

        settings.BeginUpdateAttempt("1.2.0");
        Assert(settings.ResolveUpdateAttempt("1.1.0") == "1.2.0",
            "a start on the old version after an attempt is a failed update");
        Assert(string.IsNullOrEmpty(settings.UpdateAttemptVersion) &&
               settings.IsUpdatePackageBlocked("1.2.0") && settings.IsUpdatePackageBlocked("v1.2.0.0") &&
               !settings.IsUpdatePackageBlocked("1.3.0"),
            "a failed attempt must block the package for that version only");
        Assert(settings.ResolveUpdateAttempt("1.1.0") == null && settings.IsUpdatePackageBlocked("1.2.0"),
            "the failure marker must survive later starts without a new attempt");

        settings.BeginUpdateAttempt("1.2.0");
        settings.AbandonUpdateAttempt();
        Assert(string.IsNullOrEmpty(settings.UpdateAttemptVersion) && settings.ResolveUpdateAttempt("1.1.0") == null,
            "an abandoned attempt (UAC cancelled, launch failure) must not count as a failure");

        settings.BeginUpdateAttempt("1.2.0");
        Assert(settings.ResolveUpdateAttempt("1.2.0") == null && !settings.IsUpdatePackageBlocked("1.2.0"),
            "a later successful update to the blocked version must lift the block");

        settings.BeginUpdateAttempt("1.4.0");
        Assert(settings.ResolveUpdateAttempt("1.3.0") == "1.4.0" && settings.IsUpdatePackageBlocked("1.4.0"),
            "a failed attempt on a newer version must be recorded");

        var serializer = new System.Web.Script.Serialization.JavaScriptSerializer();
        var restored = serializer.Deserialize<TraySettings>(serializer.Serialize(settings));
        Assert(restored.UpdatePackageFailedVersion == "1.4.0" && restored.IsUpdatePackageBlocked("1.4.0"),
            "the failure marker must survive a settings round trip");
    }

    private static void TestUpdateFlowContractAndLocalization()
    {
        var root = Path.GetFullPath(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "..", "..", ".."));
        var service = File.ReadAllText(Path.Combine(root, "ApexSenseBridgeTray", "Services", "UpdateCheckerService.cs"), Encoding.UTF8);
        Assert(service.Contains("UpdatePackage.IsExpectedUpdateAsset(") &&
               service.Contains("psi.Verb = \"runas\";") &&
               service.Contains("UacCancelledErrorCode = 1223") &&
               service.Contains("UpdatePackage.ReadManifest(") &&
               service.Contains("UpdatePackage.DriversMatchInstalled(") &&
               service.Contains("ReleaseSecurity.VerifyInstaller("),
            "the Tray update flow lost one of its required steps");
        Assert(!service.Contains("--force") && !service.Contains("Process.GetProcessesByName"),
            "the Tray must not force the updater or kill processes itself");

        var directory = Path.Combine(root, "ApexSenseBridgeTray", "Resources", "Languages");
        var serializer = new System.Web.Script.Serialization.JavaScriptSerializer { MaxJsonLength = int.MaxValue };
        var english = serializer.Deserialize<Dictionary<string, object>>(File.ReadAllText(Path.Combine(directory, "en.json"), Encoding.UTF8));
        var keys = new[]
        {
            "Loc_UpdateDownloadingPackage", "Loc_UpdateDownloadingSetup", "Loc_UpdateRestarting",
            "Loc_UpdateCancelled", "Loc_UpdateSessionActive", "Loc_UpdateAttemptFailedTitle", "Loc_UpdateAttemptFailedBody",
            "Loc_PreReleases", "Loc_PreReleasesHint"
        };
        foreach (var language in new[] { "en", "es", "fr", "ja", "ko", "pt", "ru", "vi", "zh" })
        {
            var entries = serializer.Deserialize<Dictionary<string, object>>(
                File.ReadAllText(Path.Combine(directory, language + ".json"), Encoding.UTF8));
            foreach (var key in keys)
            {
                object value;
                Assert(entries.TryGetValue(key, out value) && !string.IsNullOrWhiteSpace(value as string),
                    language + " has no " + key + ".");
                Assert(language == "en" || (string)value != (string)english[key],
                    language + " reuses the English " + key + ".");
            }
            foreach (var key in new[] { "Loc_UpdateDownloadingPackage", "Loc_UpdateDownloadingSetup", "Loc_UpdateRestarting", "Loc_UpdateAttemptFailedBody" })
                Assert(((string)entries[key]).Contains("{0}"), language + " dropped the version placeholder of " + key + ".");
            Assert(((string)entries["Loc_UpdateRestarting"]).Contains("ApexSenseBridge"),
                language + " translated the product name in the restart text.");
        }
    }

    private static int TestGyroHardwareLifecycle()
    {
        try
        {
            using (var sensors = new ManualResetEventSlim())
            using (var service = new ControllerTestService())
            {
                Action<GyroMotionState> sample = state => {
                    if (!string.IsNullOrWhiteSpace(state.Error)) Console.Error.WriteLine(state.Error);
                    if (state.Connected &&
                        Math.Abs(state.AccelX) + Math.Abs(state.AccelY) + Math.Abs(state.AccelZ) > 5000)
                        sensors.Set();
                };
                service.StartGyroStream(sample);
                Assert(sensors.Wait(8000), "No physical IMU sample reached the Tray service.");
                var result = service.TestGyroAsync(1).GetAwaiter().GetResult();
                Assert(result.Connected && string.IsNullOrWhiteSpace(result.Error) && result.SamplesCount > 0,
                    "One-shot test overlapped the stream or failed: " + result.Error);
                sensors.Reset();
                service.StartGyroStream(sample);
                service.StopGyroStream();
                service.StartGyroStream(sample);
                Assert(sensors.Wait(8000), "The stream failed after rapid tab changes.");
                service.StopGyroStream();
                // Wait for the asynchronous worker's cooperative cleanup, then
                // ensure the next diagnostic can acquire the engine mutex.
                Thread.Sleep(1000);
                result = service.TestGyroAsync(1).GetAwaiter().GetResult();
                Assert(result.Connected && string.IsNullOrWhiteSpace(result.Error),
                    "The cooperative stop left an orphan engine: " + result.Error);
            }
            Console.WriteLine("APEX 5 hardware stream, one-shot transition, rapid restart and cooperative stop passed.");
            return 0;
        }
        catch (Exception ex) { Console.Error.WriteLine(ex); return 1; }
    }

    private static void TestControllerTestRefusedDuringBridgeSession()
    {
        Assert(ControllerTestService.UnavailableInputMessageKey(true) == "Loc_ControllerTestInputSessionActive" &&
               ControllerTestService.UnavailableInputMessageKey(false) == "Loc_ControllerTestInputXInputOnly",
            "the controller test must explain why an XInput-only preview shows no controller");
        var parked = new DualSenseVisualState { LeftTrigger = 255, L2Btn = true, RightTrigger = 90, R2Btn = true };
        ControllerTestService.HideParkedTrigger(ref parked, "rt");
        Assert(parked.LeftTrigger == 0 && !parked.L2Btn && parked.RightTrigger == 90 && parked.R2Btn,
            "a one-trigger test must not show the held trigger as pressed");
        parked.LeftTrigger = 255;
        ControllerTestService.HideParkedTrigger(ref parked, "both");
        ControllerTestService.HideParkedTrigger(ref parked, null);
        Assert(parked.LeftTrigger == 255, "only a one-trigger test may hide a trigger reading");
        bool createdNew;
        using (var owner = new Mutex(false, @"Local\ApexSenseBridge.ActiveSession.Owner.v1", out createdNew))
        {
            if (!createdNew)
            {
                Console.WriteLine("Controller test session guard skipped: a bridge session owner already exists.");
                return;
            }
            Assert(!ControllerTestService.IsBridgeSessionActive(),
                "an unowned session mutex must not block the controller test");
            using (var held = new ManualResetEventSlim())
            using (var release = new ManualResetEventSlim())
            {
                var holder = new Thread(() =>
                {
                    owner.WaitOne();
                    held.Set();
                    release.Wait();
                    owner.ReleaseMutex();
                });
                holder.Start();
                Assert(held.Wait(5000), "the simulated bridge session did not start");
                try
                {
                    Assert(ControllerTestService.IsBridgeSessionActive(),
                        "an owned session mutex must be reported as an active bridge session");
                    using (var service = new ControllerTestService())
                    {
                        bool ok = service.TestRumbleAsync(10, 10, 1).GetAwaiter().GetResult();
                        Assert(!ok && !service.LastFailureWasActiveSession,
                            "bridge-mode testing must try the virtual DualSense, not open the physical controller");
                        ok = service.ResetAllEffectsAsync().GetAwaiter().GetResult();
                        Assert(!ok && !service.LastFailureWasActiveSession,
                            "bridge-mode reset must use the virtual DualSense rather than resetting the physical controller");
                    }
                }
                finally
                {
                    release.Set();
                    holder.Join();
                }
            }
            Assert(!ControllerTestService.IsBridgeSessionActive(),
                "the controller test must be available again after the bridge session ends");
        }
    }

    private static void TestGyroStreamParsing()
    {
        var sample = ControllerTestService.ParseGyroStreamLine(
            "GYRO:-120,45,0 ACCEL:500,-2500,9600 PITCH:14 ROLL:-3");
        Assert(sample.Connected && sample.MotionDetected && sample.GyroX == -120 &&
            sample.GyroY == 45 && sample.AccelY == -2500 && sample.Pitch == 14 && sample.Roll == -3,
            "Gyro stream lost sensor values or signed orientation.");
        Assert(!ControllerTestService.ParseGyroStreamLine("Motion diagnostic ready").Connected,
            "Diagnostic status text was treated as a sensor sample.");
    }

    private static void WriteInt16(byte[] buffer, int offset, short value)
    {
        buffer[offset] = (byte)(value & 0xFF);
        buffer[offset + 1] = (byte)((value >> 8) & 0xFF);
    }

    private static int[] DecodeTriggerZoneStrengths(byte[] effect)
    {
        var strengths = new int[10];
        int mask = effect[1] | (effect[2] << 8);
        uint packed = (uint)(effect[3] | (effect[4] << 8) | (effect[5] << 16) | (effect[6] << 24));
        for (int zone = 0; zone < 10; zone++)
        {
            if ((mask & (1 << zone)) != 0)
                strengths[zone] = (int)((packed >> (zone * 3)) & 7) + 1;
        }
        return strengths;
    }

    private static byte[] SliceTriggerEffect(byte[] report, int offset)
    {
        var effect = new byte[11];
        Array.Copy(report, offset, effect, 0, 11);
        return effect;
    }

    private static void TestVirtualDualSenseBridgeProtocol()
    {
        var report = new byte[64];
        report[0] = 0x01;
        report[1] = 0x80;
        report[2] = 0x80;
        report[3] = 0xC0;
        report[4] = 0x40;
        report[5] = 200;
        report[6] = 20;
        report[8] = 0x33;
        report[9] = 0xB3;
        report[10] = 0x03;
        WriteInt16(report, 16, -300);
        WriteInt16(report, 18, 150);
        WriteInt16(report, 20, -25);
        WriteInt16(report, 22, 4096);
        WriteInt16(report, 24, 8192);
        WriteInt16(report, 26, 0);

        VirtualDualSenseSnapshot snapshot;
        Assert(VirtualDualSenseProtocol.TryParseInput(report, report.Length, out snapshot),
            "a valid virtual DualSense input report must be decoded");
        var visual = VirtualDualSenseProtocol.ToVisualState(snapshot);
        Assert(visual.Connected && visual.LeftTrigger == 200 && visual.RightTrigger == 20 &&
               visual.L2Btn && !visual.R2Btn,
            "virtual DualSense triggers were parsed incorrectly");
        Assert(visual.ThumbLX == 0 && visual.ThumbLY == 0 &&
               visual.ThumbRX == 16384 && visual.ThumbRY == 16384,
            "virtual DualSense sticks lost their axis signs or range");
        Assert(visual.DpadDown && visual.DpadRight && !visual.DpadUp && !visual.DpadLeft,
            "virtual DualSense d-pad hat was mapped incorrectly");
        Assert(visual.Square && visual.Cross && !visual.Circle && !visual.Triangle,
            "virtual DualSense face buttons were mapped incorrectly");
        Assert(visual.L1 && visual.R1 && !visual.L3 && visual.R3 &&
               visual.Create && visual.Options && visual.PsButton && visual.TouchpadClick,
            "virtual DualSense shoulder/system buttons were mapped incorrectly");
        var systemButtons = report[10];
        report[10] = 0x00;
        VirtualDualSenseSnapshot createOnly;
        Assert(VirtualDualSenseProtocol.TryParseInput(report, report.Length, out createOnly) &&
               VirtualDualSenseProtocol.ToVisualState(createOnly).Create &&
               !VirtualDualSenseProtocol.ToVisualState(createOnly).TouchpadClick,
            "Create alone must not light the touchpad");
        report[10] = systemButtons;

        var gyro = VirtualDualSenseProtocol.ToGyroState(snapshot);
        Assert(gyro.Connected && gyro.GyroX == -300 && gyro.GyroY == 150 && gyro.GyroZ == -25 &&
               gyro.AccelX == 4096 && gyro.AccelY == 8192 && gyro.AccelZ == 0,
            "virtual DualSense motion values were not parsed");
        Assert(Math.Abs(gyro.Pitch) < 0.01 && Math.Abs(gyro.Roll - 26.565) < 0.05,
            "virtual DualSense tilt must follow motionTilt, got roll " + gyro.Roll);

        report[0] = 0x02;
        Assert(!VirtualDualSenseProtocol.TryParseInput(report, report.Length, out snapshot),
            "output reports must not be treated as input reports");
        Assert(!VirtualDualSenseProtocol.TryParseInput(report, 20, out snapshot),
            "a short report must be rejected");

        string used;
        byte[] rightWeapon = VirtualDualSenseProtocol.BuildTriggerFeedback("rt", "weapon", 2, out used);
        Assert(used == "weapon" && rightWeapon.Length == 48 && rightWeapon[0] == 0x02,
            "trigger feedback must be a 48-byte DualSense output report");
        Assert((rightWeapon[1] & 0x04) != 0 && (rightWeapon[1] & 0x08) == 0,
            "right trigger feedback must enable only the right trigger");
        Assert(rightWeapon[11] == 0x25 && rightWeapon[12] == 0x44 && rightWeapon[13] == 0 &&
               rightWeapon[14] == 3 && rightWeapon[15] == 0,
            "right weapon trigger bytes do not match the standard test effect");
        Assert(rightWeapon[22] == 0 && rightWeapon[32] == 0,
            "right trigger feedback must leave the left effect empty");

        byte[] leftResistance = VirtualDualSenseProtocol.BuildTriggerFeedback("lt", "resistance", 2, out used);
        Assert(used == "resistance" && (leftResistance[1] & 0x08) != 0 &&
               (leftResistance[1] & 0x04) == 0,
            "left trigger feedback must enable only the left trigger");
        Assert(leftResistance[22] == 0x21 && leftResistance[23] == 0xFE && leftResistance[24] == 0x03,
            "left resistance zone mask was encoded incorrectly");
        var strengths = DecodeTriggerZoneStrengths(SliceTriggerEffect(leftResistance, 22));
        Assert(strengths[0] == 0 && strengths[1] == 1 && strengths[3] == 2 &&
               strengths[5] == 3 && strengths[9] == 4,
            "progressive resistance strengths were packed incorrectly");

        byte[] vibration = VirtualDualSenseProtocol.BuildTriggerFeedback("both", "vibration", 2, out used);
        Assert((vibration[1] & 0x0C) == 0x0C && vibration[11] == 0x26 &&
               vibration[22] == 0x26 && vibration[20] == 130 && vibration[31] == 130,
            "vibration effect was encoded incorrectly on both triggers");
        var vibrationStrength = DecodeTriggerZoneStrengths(SliceTriggerEffect(vibration, 22));
        for (int zone = 1; zone < 10; zone++)
            Assert(vibrationStrength[zone] == 4, "vibration strength must cover zones 1..9");

        byte[] bow = VirtualDualSenseProtocol.BuildTriggerFeedback("rt", "bow", 2, out used);
        Assert(used == "bow" && bow[11] == 0x22 && bow[12] == 0x82 && bow[13] == 0 &&
               bow[14] == 51 && bow[15] == 0,
            "bow trigger bytes were encoded incorrectly");

        Assert(VirtualDualSenseProtocol.NormalizeTriggerMode("machinegun") == "vibration" &&
               VirtualDualSenseProtocol.NormalizeTriggerMode("pistol") == "weapon" &&
               VirtualDualSenseProtocol.NormalizeTriggerMode("sniperrifle") == "weapon" &&
               VirtualDualSenseProtocol.NormalizeTriggerMode("bow") == "bow" &&
               VirtualDualSenseProtocol.NormalizeTriggerMode("unknown") == "resistance",
            "bridge-mode weapon presets must fall back to their base DualSense translation");
        Assert(VirtualDualSenseProtocol.IsTriggerPreset("machinegun") &&
               VirtualDualSenseProtocol.IsTriggerPreset("club") &&
               !VirtualDualSenseProtocol.IsTriggerPreset("weapon"),
            "weapon preset detection is inconsistent");

        byte[] rumble = VirtualDualSenseProtocol.BuildRumbleFeedback(300, 42);
        Assert((rumble[1] & 0x01) != 0 && rumble[3] == 42 && rumble[4] == 255,
            "rumble feedback must clamp motors and map left/right correctly");
        byte[] rumbleOff = VirtualDualSenseProtocol.BuildRumbleOffFeedback();
        Assert((rumbleOff[1] & 0x01) != 0 && rumbleOff[3] == 0 && rumbleOff[4] == 0,
            "rumble off feedback must still enable the rumble update");

        byte[] rgb = VirtualDualSenseProtocol.BuildRgbFeedback(12, 34, 56);
        Assert((rgb[2] & 0x04) != 0 && rgb[45] == 12 && rgb[46] == 34 && rgb[47] == 56,
            "RGB feedback must set the lightbar enable flag and channel bytes");
        byte[] reset = VirtualDualSenseProtocol.BuildResetFeedback();
        Assert((reset[1] & 0x0D) == 0x0D && (reset[2] & 0x04) != 0 &&
               reset[11] == 0x05 && reset[22] == 0x05 && reset[3] == 0 && reset[4] == 0 &&
               reset[45] == 0 && reset[46] == 55 && reset[47] == 145,
            "reset feedback must release triggers and rumble and restore PlayStation blue");
    }

    private static void TestAudioTestProtocol()
    {
        var level = AudioTestProtocol.ParseLine(
            "{\"type\": \"level\", \"rms\": 0.123, \"peak\": 0.5, \"elapsed_ms\": 200}");
        Assert(level != null && level.Kind == AudioTestLineKind.Level &&
               Math.Abs(level.Rms - 0.123) < 0.00001 && Math.Abs(level.Peak - 0.5) < 0.00001 &&
               level.ElapsedMilliseconds == 200,
            "microphone level JSON lines must be parsed");
        var summary = AudioTestProtocol.ParseLine(
            "{\"type\": \"summary\", \"ok\": true, \"device\": \"DualSense \\\"Mic\\\"\", " +
            "\"frames\": 12345, \"peak\": 0.25, \"rms\": 0.1}");
        Assert(summary != null && summary.Kind == AudioTestLineKind.Summary && summary.Ok &&
               summary.Device == "DualSense \"Mic\"" && summary.Frames == 12345 &&
               Math.Abs(summary.Peak - 0.25) < 0.00001 && Math.Abs(summary.Rms - 0.1) < 0.00001,
            "microphone summary JSON must be parsed including escaped device names");
        var error = AudioTestProtocol.ParseLine(
            "{\"type\": \"error\", \"ok\": false, \"error\": \"The microphone is offline.\"}");
        Assert(error != null && error.Kind == AudioTestLineKind.Error && !error.Ok &&
               error.Error == "The microphone is offline.",
            "microphone error JSON must be parsed");
        var tone = AudioTestProtocol.ParseLine(
            "{\"ok\": true, \"device\": \"Speakers\", \"frames\": 48000}");
        Assert(tone != null && tone.Kind == AudioTestLineKind.ToneResult && tone.Ok &&
               tone.Device == "Speakers" && tone.Frames == 48000,
            "tone result JSON must be parsed");
        Assert(AudioTestProtocol.ParseLine("not json") == null,
            "non-JSON diagnostics output must be ignored");

        string virtualTone = AudioTestProtocol.BuildArguments(false, true, null, 99);
        Assert(virtualTone.StartsWith("audio-test-tone --virtual ") &&
               virtualTone.Contains("--seconds 10 --json") && !virtualTone.Contains("--device"),
            "virtual tone arguments must select the virtual endpoint and clamp duration: " + virtualTone);
        string directMic = AudioTestProtocol.BuildArguments(true, false,
            "{0.0.1.00000000}.{8779ED62-3466-4DBB-A38E-17845E473279}", 4);
        Assert(directMic.StartsWith("audio-test-mic --device ") &&
               directMic.Contains("--seconds 4 --json") && !directMic.Contains("--virtual"),
            "direct microphone arguments must pass the selected endpoint: " + directMic);
        Assert(AudioTestProtocol.QuoteArgument("SimpleId") == "SimpleId" &&
               AudioTestProtocol.QuoteArgument("Mic \"Pro\"") == "\"Mic \\\"Pro\\\"\"",
            "engine audio-test argument quoting is incorrect");
    }

    private static void TestAudioTestTarget()
    {
        var arguments = BridgeArguments.Build("none", false, 12, false, 0,
            speakerAudioRouting: true, speakerAudioOutputDeviceId: "{speaker}", speakerAudioGainPercent: 150,
            microphoneAudioRouting: true, microphoneAudioDeviceId: "{mic}");
        var session = new BridgeSession.SessionInfo { AudioRoute = BridgeSession.AudioRoute.FromArguments(arguments) };
        var speaker = AudioTestTarget.Resolve(false, true, session, "{other}");
        Assert(speaker.Routed && speaker.DeviceId == "{speaker}" && speaker.GainPercent == 150,
            "the speaker test must use the route of the running session");
        var microphone = AudioTestTarget.Resolve(true, true, session, "{other}");
        Assert(microphone.Routed && microphone.DeviceId == "{mic}",
            "the microphone test must use the route of the running session");

        var plain = new BridgeSession.SessionInfo
        {
            AudioRoute = BridgeSession.AudioRoute.FromArguments(BridgeArguments.Build("none", false, 12, false, 0))
        };
        foreach (var info in new[] { plain, new BridgeSession.SessionInfo(), null })
        {
            foreach (var isMicrophone in new[] { false, true })
            {
                var target = AudioTestTarget.Resolve(isMicrophone, true, info, "{other}");
                Assert(target.BridgeActive && !target.Routed && target.DeviceId == "{other}",
                    "routing that the running session did not start with must not be reported as active");
            }
        }
        var stopped = AudioTestTarget.Resolve(false, false, session, null);
        Assert(!stopped.BridgeActive && !stopped.Routed && stopped.DeviceId == string.Empty,
            "without a bridge the test must stay direct");
    }

    private static void TestAudioTestTimeout()
    {
        var executable = Assembly.GetExecutingAssembly().Location;
        using (var service = new ControllerAudioTestService(() => executable, 1000))
        {
            var watch = Stopwatch.StartNew();
            var hung = service.PlayToneAsync(false, null, 1).GetAwaiter().GetResult();
            Assert(!hung.Success && watch.Elapsed < TimeSpan.FromSeconds(20),
                "a hung audio test must be stopped by its timeout");
        }
        using (var service = new ControllerAudioTestService(() => executable, 10000))
        {
            var finished = service.TestMicrophoneAsync(false, null, 1, null).GetAwaiter().GetResult();
            Assert(finished.Success && finished.Device == "Mic", "a finished audio test must be reported: " + finished.Error);
        }
    }

    private static void TestLatencyStatisticsAndTelemetry()
    {
        var samples = new List<double> { 0.1, 0.2, 0.3, 0.4, 2.0 };
        Assert(Math.Abs(ControllerTestService.Percentile(samples, 50) - 0.3) < 0.0001,
            "latency P50 should use the nearest-rank percentile");
        Assert(Math.Abs(ControllerTestService.Percentile(samples, 95) - 2.0) < 0.0001,
            "latency P95 should include the tail sample");

        const string telemetry = "{" +
            "\"forward_latency_us_p50\":671," +
            "\"forward_latency_us_p95\":1210," +
            "\"forward_latency_us_p99\":1545," +
            "\"forward_latency_samples\":4321," +
            "\"virtual_report_rate_hz\":812.5}";
        var result = ControllerTestService.ParseBridgeTelemetry(telemetry);
        Assert(result.Success && result.IsBridge && result.Samples == 4321,
            "valid bridge latency telemetry should produce a successful result");
        Assert(Math.Abs(result.P50Milliseconds - 0.671) < 0.0001 &&
               Math.Abs(result.P99Milliseconds - 1.545) < 0.0001,
            "bridge telemetry should convert microseconds to milliseconds");
        Assert(Math.Abs(result.UpdateRateHz - 812.5) < 0.0001,
            "bridge telemetry should preserve the virtual report rate");

        var empty = ControllerTestService.ParseBridgeTelemetry(
            "{\"forward_latency_samples\":0}");
        Assert(!empty.Success && !string.IsNullOrWhiteSpace(empty.Error),
            "zero-sample bridge telemetry should be rejected");
    }

    private static void TestColocatedEngineTakesPriority()
    {
        var colocatedEngine = Path.Combine(
            AppDomain.CurrentDomain.BaseDirectory, "ApexSenseBridge.exe");
        var existed = File.Exists(colocatedEngine);
        byte[] original = null;
        if (existed) original = File.ReadAllBytes(colocatedEngine);

        try
        {
            File.WriteAllBytes(colocatedEngine, new byte[] { 0x41, 0x53, 0x42 });
            Assert(string.Equals(
                       InstallLocator.ResolveEngine(),
                       Path.GetFullPath(colocatedEngine),
                       StringComparison.OrdinalIgnoreCase),
                "A portable Tray must prefer its colocated engine over an installed or registered copy.");
        }
        finally
        {
            if (existed)
                File.WriteAllBytes(colocatedEngine, original);
            else
                File.Delete(colocatedEngine);
        }
    }

    private static void TestStableLearningResolutionExportAndDeletion(string root)
    {
        var cachePath = Path.Combine(root, "stable.json");
        var exportOne = Path.Combine(root, "export-one.json");
        var exportTwo = Path.Combine(root, "export-two.json");
        var gameList = CreateGameList();
        var game = FindGame(gameList, "Alpha Game");
        var executablePath = @"C:\Users\PrivateName\Games\Alpha\AlphaGame.exe";

        using (var service = new ExecutableLearningService(cachePath, TimeSpan.FromMilliseconds(35)))
        {
            SupportedGame resolved;
            Assert(!service.TryResolve(executablePath, gameList, out resolved),
                "An empty cache must miss and leave the existing resolver available.");

            service.BeginObservation(
                42, executablePath, game, "fuzzy title 'Alpha Game'",
                (pid, path) => pid == 42 && path == executablePath);

            WaitUntil(() => service.Count == 1, TimeSpan.FromSeconds(2),
                "A stable observation was not validated.");
            WaitUntil(() => File.Exists(cachePath), TimeSpan.FromSeconds(2),
                "The validated cache was not persisted.");

            Assert(service.TryResolve(executablePath, gameList, out resolved),
                "The learned exact path did not resolve.");
            Assert(service.TryResolve(
                    @"C:\Users\PrivateName\Games\Alpha\..\Alpha\AlphaGame.exe",
                    gameList, out resolved),
                "A semantically identical path was not normalized for learned resolution.");
            Assert(resolved != null && resolved.SteamAppId == 123456,
                "Steam AppID resolution did not select the expected game.");

            service.BeginObservation(
                42, executablePath, game, "learned exact path",
                (pid, path) => true);
            WaitUntil(
                () => service.GetBindings().Single().SuccessfulSessions == 2,
                TimeSpan.FromSeconds(2),
                "A second stable session did not increment the counter.");
            Assert(service.GetBindings().Single().DetectionMethod == "fuzzy title 'Alpha Game'",
                "A learned lookup replaced the original discovery method.");

            string error;
            var selected = service.GetBindings();
            Assert(service.ExportBindings(selected, exportOne, out error),
                "The first sanitized export failed: " + error);
            Assert(service.ExportBindings(selected, exportTwo, out error),
                "The second sanitized export failed: " + error);

            var firstExport = File.ReadAllText(exportOne);
            var secondExport = File.ReadAllText(exportTwo);
            Assert(firstExport == secondExport, "Exports must be deterministic.");
            Assert(!firstExport.Contains("PrivateName") && !firstExport.Contains(@"C:\Users"),
                "The export leaked an absolute local path.");
            Assert(firstExport.Contains("AlphaGame.exe") && firstExport.Contains("123456"),
                "The export omitted the executable or Steam AppID.");

            Assert(service.DeleteBindings(new[] { executablePath }) == 1,
                "Deleting one learned association failed.");
            Assert(service.Count == 0, "The deleted association remained in memory.");
            WaitUntil(
                () => FileExistsWithoutText(cachePath, "AlphaGame.exe"),
                TimeSpan.FromSeconds(2),
                "The deletion was not persisted.");
            Assert(!File.Exists(cachePath + ".tmp"), "Atomic persistence left a temporary file behind.");
        }
    }

    private static void TestCancelledAndUnstableSessionsAreNotLearned(string root)
    {
        var gameList = CreateGameList();
        var game = FindGame(gameList, "Alpha Game");
        var cachePath = Path.Combine(root, "cancelled.json");

        using (var service = new ExecutableLearningService(cachePath, TimeSpan.FromMilliseconds(40)))
        {
            service.BeginObservation(
                50, @"D:\Games\Alpha\Cancelled.exe", game, "exact title",
                (pid, path) => true);
            service.CancelObservation(50);
            Thread.Sleep(100);
            Assert(service.Count == 0, "A cancelled session was learned.");

            service.BeginObservation(
                51, @"D:\Games\Alpha\ChangedPid.exe", game, "exact title",
                (pid, path) => pid == 999);
            Thread.Sleep(100);
            Assert(service.Count == 0, "A session with a changed PID was learned.");

            service.BeginObservation(
                52, @"D:\Games\Alpha\CancelledOne.exe", game, "exact title",
                (pid, path) => true);
            service.BeginObservation(
                53, @"D:\Games\Alpha\CancelledTwo.exe", game, "exact title",
                (pid, path) => true);
            Assert(service.PendingCount == 2,
                "The cancel-all setup did not retain both pending observations.");
            service.CancelObservation(0);
            Assert(service.PendingCount == 0,
                "Cancelling all observations left a pending executable.");
            Thread.Sleep(100);
            Assert(service.Count == 0, "A cancel-all observation was learned.");
            Assert(!File.Exists(cachePath), "An unstable session wrote a cache file.");
        }
    }

    private static void TestConcurrentObservationsAreIndependent(string root)
    {
        var gameList = CreateGameList();
        var game = FindGame(gameList, "Alpha Game");
        var cachePath = Path.Combine(root, "concurrent.json");

        using (var service = new ExecutableLearningService(
            cachePath, TimeSpan.FromMilliseconds(60)))
        {
            int stateChanges = 0;
            int bindingChanges = 0;
            service.StateChanged += () => Interlocked.Increment(ref stateChanges);
            service.BindingsChanged += () => Interlocked.Increment(ref bindingChanges);

            service.BeginObservation(
                60, @"D:\Games\Alpha\AlphaMain.exe", game, "database executable",
                (pid, path) => true);
            service.BeginObservation(
                61, @"D:\Games\Alpha\AlphaWorker.exe", game, "product name",
                (pid, path) => true);
            service.BeginObservation(
                62, @"D:\Games\Alpha\AlphaRender.exe", game, "file description",
                (pid, path) => true);

            Assert(service.PendingCount == 3,
                "Concurrent game processes did not retain independent learning observations.");

            service.CancelObservation(61);
            Assert(service.PendingCount == 2,
                "Cancelling one process also cancelled another process observation.");

            WaitUntil(() => service.Count == 2, TimeSpan.FromSeconds(2),
                "Independent stable observations were not both learned.");
            WaitUntil(() => Volatile.Read(ref stateChanges) >= 6,
                TimeSpan.FromSeconds(2),
                "Pending/validated state changes were not published to the UI.");
            Assert(Volatile.Read(ref bindingChanges) == 2,
                "Validated bindings did not each publish a binding change.");
            var learned = service.GetBindings();
            Assert(learned.Any(x => x.Executable == "AlphaMain.exe") &&
                   learned.Any(x => x.Executable == "AlphaRender.exe"),
                "The wrong concurrent executable observations were retained.");
            Assert(!learned.Any(x => x.Executable == "AlphaWorker.exe"),
                "A specifically cancelled executable observation was learned.");
        }
    }

    private static void TestRepeatedObservationDoesNotRestartStabilityWindow(string root)
    {
        var gameList = CreateGameList();
        var game = FindGame(gameList, "Alpha Game");
        var cachePath = Path.Combine(root, "repeated.json");
        var path = @"D:\Games\Alpha\AlphaRepeated.exe";

        using (var service = new ExecutableLearningService(
            cachePath, TimeSpan.FromMilliseconds(300)))
        {
            var started = Stopwatch.StartNew();
            service.BeginObservation(70, path, game, "database executable", (pid, exe) => true);
            Thread.Sleep(220);
            service.BeginObservation(70, path, game, "database executable", (pid, exe) => true);

            WaitUntil(() => service.Count == 1, TimeSpan.FromSeconds(2),
                "A repeated sighting never reached the stable state.");
            Assert(started.Elapsed < TimeSpan.FromMilliseconds(470),
                "A repeated sighting restarted the executable stability window.");
            Assert(service.PendingCount == 0,
                "A validated executable remained in the pending observation set.");
        }
    }

    private static void TestImmediateShutdownFlushesValidatedBinding(string root)
    {
        var gameList = CreateGameList();
        var game = FindGame(gameList, "Alpha Game");
        var cachePath = Path.Combine(root, "shutdown-flush.json");
        var service = new ExecutableLearningService(cachePath, TimeSpan.Zero);

        service.BeginObservation(
            71, @"D:\Games\Alpha\ShutdownFlush.exe", game, "database executable",
            (pid, path) => true);
        WaitUntil(() => service.Count == 1, TimeSpan.FromSeconds(2),
            "The shutdown-flush observation was not validated.");
        service.Dispose();

        Assert(File.Exists(cachePath),
            "Disposing immediately after validation lost the learned cache.");
        using (var reloaded = new ExecutableLearningService(cachePath, TimeSpan.Zero))
        {
            reloaded.InitializeAsync();
            WaitUntil(() => reloaded.Count == 1, TimeSpan.FromSeconds(2),
                "The synchronously flushed learned binding could not be reloaded.");
        }
    }

    private static void TestLimitedInformationProcessPathLookup()
    {
        using (var process = Process.GetCurrentProcess())
        {
            var path = NativeMethods.GetProcessPath((uint)process.Id);
            Assert(!string.IsNullOrWhiteSpace(path) && Path.IsPathRooted(path),
                "PROCESS_QUERY_LIMITED_INFORMATION did not return an absolute executable path.");
            Assert(string.Equals(
                    Path.GetFileName(path),
                    "ApexSenseBridgeTray.LearningTests.exe",
                    StringComparison.OrdinalIgnoreCase),
                "The limited-information process lookup returned the wrong executable.");
        }
    }

    private static void TestCorruptAndOversizedCaches(string root)
    {
        var corruptPath = Path.Combine(root, "corrupt.json");
        File.WriteAllText(corruptPath, "{ definitely not json");
        using (var corrupt = new ExecutableLearningService(corruptPath, TimeSpan.Zero))
        {
            corrupt.InitializeAsync();
            Thread.Sleep(100);
            Assert(corrupt.Count == 0, "A corrupt cache must be ignored.");
        }

        var oversizedPath = Path.Combine(root, "oversized.json");
        var now = DateTime.UtcNow.ToString("o", CultureInfo.InvariantCulture);
        var sb = new StringBuilder();
        sb.Append("{\"version\":1,\"bindings\":[");
        for (int i = 0; i < 2100; i++)
        {
            if (i > 0) sb.Append(',');
            sb.Append("{\"path\":\"C:\\\\Games\\\\Game")
                .Append(i.ToString(CultureInfo.InvariantCulture))
                .Append(".exe\",\"gameTitle\":\"Alpha Game\",\"gameNormalized\":\"alphagame\",")
                .Append("\"steamAppId\":123456,\"detectionMethod\":\"test\",")
                .Append("\"firstSeenUtc\":\"").Append(now).Append("\",")
                .Append("\"lastSeenUtc\":\"").Append(now).Append("\",")
                .Append("\"successfulSessions\":1}");
        }
        sb.Append("]}");
        File.WriteAllText(oversizedPath, sb.ToString());

        using (var oversized = new ExecutableLearningService(oversizedPath, TimeSpan.Zero))
        {
            oversized.InitializeAsync();
            WaitUntil(() => oversized.Count > 0, TimeSpan.FromSeconds(2),
                "The oversized cache did not load.");
            Assert(oversized.Count == 2048, "The learned cache capacity was not enforced.");
        }
    }

    private static void TestMissPerformance(string root)
    {
        var service = new ExecutableLearningService(
            Path.Combine(root, "performance.json"), TimeSpan.Zero);
        var gameList = CreateGameList();
        SupportedGame ignored;
        const string missingPath = @"E:\Games\Missing\Missing.exe";

        for (int i = 0; i < 5000; i++) service.TryResolve(missingPath, gameList, out ignored);

        var samples = new long[20000];
        for (int i = 0; i < samples.Length; i++)
        {
            long started = Stopwatch.GetTimestamp();
            service.TryResolve(missingPath, gameList, out ignored);
            samples[i] = Stopwatch.GetTimestamp() - started;
        }
        Array.Sort(samples);
        double p99Milliseconds = samples[(samples.Length * 99) / 100] * 1000.0 / Stopwatch.Frequency;
        Console.WriteLine("Learned-cache miss p99: {0:F6} ms", p99Milliseconds);
        Assert(p99Milliseconds <= 0.05,
            "The learned-cache miss exceeded the 0.05 ms p99 budget.");
        service.Dispose();
    }

    private static void TestAmbiguousSteamAppIdFallsBackToNormalizedIdentity(string root)
    {
        const string json = "{\"games\":[" +
            "{\"title\":\"Alpha Game\",\"normalized\":\"alphagame\"," +
            "\"adaptiveTriggers\":true,\"hapticFeedback\":true,\"profile\":\"standard\",\"steamAppId\":777,\"steamAppIdVerified\":true}," +
            "{\"title\":\"Beta Game\",\"normalized\":\"betagame\"," +
            "\"adaptiveTriggers\":true,\"hapticFeedback\":true,\"profile\":\"standard\",\"steamAppId\":777,\"steamAppIdVerified\":true}]}";
        var gameList = CreateGameList(json);
        var alpha = FindGame(gameList, "Alpha Game");
        var path = @"F:\Games\Alpha\Alpha.exe";

        using (var service = new ExecutableLearningService(
            Path.Combine(root, "ambiguous.json"), TimeSpan.FromMilliseconds(25)))
        {
            service.BeginObservation(88, path, alpha, "exact title", (pid, executable) => true);
            WaitUntil(() => service.Count == 1, TimeSpan.FromSeconds(2),
                "The ambiguous-AppID test binding was not learned.");

            SupportedGame resolved;
            Assert(service.TryResolve(path, gameList, out resolved),
                "An ambiguous Steam AppID did not fall back to the normalized identity.");
            Assert(resolved != null && resolved.Title == "Alpha Game",
                "An ambiguous Steam AppID resolved to the wrong database entry.");
        }
    }

    private static void TestActivationPolicyStillAppliesAfterLearning()
    {
        var gameList = CreateGameList();
        var game = FindGame(gameList, "Alpha Game");
        var settings = new TraySettings();

        Assert(GameActivationPolicy.ShouldActivate(
                game, settings, "AlphaGame", "Alpha", "AlphaGame.exe"),
            "An eligible learned game was rejected by the shared activation policy.");

        settings.SetGameExcludedAliases(game.Normalized, game.Title, true);
        Assert(!GameActivationPolicy.ShouldActivate(
                game, settings, "AlphaGame", "Alpha", "AlphaGame.exe"),
            "A learned association bypassed the game exclusion policy.");
        Assert(settings.IsGameExcluded(game.Title),
            "The display-title exclusion alias was not recorded.");

        settings.SetGameExcludedAliases(game.Normalized, game.Title, false);
        Assert(!settings.IsGameExcluded(game.Normalized) &&
               !settings.IsGameExcluded(game.Title),
            "Re-adding a game left one of its exclusion aliases behind.");
        settings.TriggerOnAdaptiveTriggers = false;
        settings.TriggerOnHapticFeedback = false;
        Assert(!GameActivationPolicy.ShouldActivate(
                game, settings, "AlphaGame", "Alpha", "AlphaGame.exe"),
            "A learned association bypassed the disabled feature criteria.");

        settings.TriggerOnHapticFeedback = true;
        Assert(GameActivationPolicy.ShouldActivate(
                game, settings, "AlphaGame", "Alpha", "AlphaGame.exe"),
            "The haptic feature criterion did not activate the learned game.");
    }

    private static void TestManualFixGamesPreservePhysicalInput()
    {
        const string json = "{\"games\":[{" +
            "\"title\":\"Dying Light\",\"normalized\":\"dyinglight\"," +
            "\"adaptiveTriggers\":true,\"adaptiveTriggersManualFix\":true," +
            "\"hapticFeedback\":true,\"hapticFeedbackManualFix\":true," +
            "\"requiresManualFix\":true," +
            "\"manualFixUrl\":\"https://www.pcgamingwiki.com/wiki/Dying_Light\"," +
            "\"profile\":\"standard\",\"steamAppId\":239140," +
            "\"steamAppIdVerified\":true}]}";
        var game = FindGame(CreateGameList(json), "Dying Light");
        var settings = new TraySettings();

        Assert(game.RequiresManualFix &&
               game.AdaptiveTriggersManualFix &&
               game.HapticFeedbackManualFix,
            "The PCGamingWiki manual-fix flags were not loaded.");
        Assert(game.ManualFixUrl.EndsWith("/Dying_Light", StringComparison.Ordinal),
            "The PCGamingWiki help URL was not loaded.");
        Assert(!GameActivationPolicy.ShouldActivate(
                game, settings, "DyingLightGame", "Dying Light", "DyingLightGame.exe"),
            "A manual-fix-only game would still hide the working physical controller.");
        Assert(GameActivationPolicy.IsBlockedByManualFix(
                game, settings, "DyingLightGame", "Dying Light", "DyingLightGame.exe"),
            "The manual-fix block reason was not exposed to the notification path.");

        Assert(GameActivationPolicy.CanToggleManualFix(game, false) &&
               !GameActivationPolicy.CanToggleManualFix(game, true) &&
               !GameActivationPolicy.CanToggleManualFix(null, false),
            "The manual-fix allowance could be toggled on an excluded or missing game.");
        settings.SetManualFixAllowed(game.Normalized, true);
        Assert(GameActivationPolicy.ShouldActivate(
                game, settings, "DyingLightGame", "Dying Light", "DyingLightGame.exe") &&
               !GameActivationPolicy.IsBlockedByManualFix(
                game, settings, "DyingLightGame", "Dying Light", "DyingLightGame.exe"),
            "A manual-fix game the user allowed did not activate automatically.");
        settings.SetGameExcludedAliases(game.Normalized, game.Title, true);
        Assert(!GameActivationPolicy.ShouldActivate(
                game, settings, "DyingLightGame", "Dying Light", "DyingLightGame.exe"),
            "Allowing a manual-fix game bypassed its exclusion.");
        settings.SetGameExcludedAliases(game.Normalized, game.Title, false);
        settings.SetManualFixAllowed(game.Normalized, false);
        Assert(!GameActivationPolicy.ShouldActivate(
                game, settings, "DyingLightGame", "Dying Light", "DyingLightGame.exe"),
            "Revoking the manual-fix allowance left the game activating.");

        game.AdaptiveTriggersManualFix = false;
        Assert(GameActivationPolicy.ShouldActivate(
                game, settings, "DyingLightGame", "Dying Light", "DyingLightGame.exe"),
            "A native feature was incorrectly blocked by another feature's manual-fix state.");
        Assert(!GameActivationPolicy.IsBlockedByManualFix(
                game, settings, "DyingLightGame", "Dying Light", "DyingLightGame.exe"),
            "A game with a ready selected feature was incorrectly reported as fully blocked.");
    }

    private static void TestManualFixGuideEntries()
    {
        const string json = "{\"games\":[" +
            "{\"title\":\"Forza Horizon 5\",\"normalized\":\"forzahorizon5\"," +
            "\"adaptiveTriggers\":true,\"adaptiveTriggersManualFix\":true,\"requiresManualFix\":true," +
            "\"manualFixUrl\":\"https://www.pcgamingwiki.com/wiki/Forza_Horizon_5\"," +
            "\"manualFixDetails\":{\"adaptiveTriggers\":{\"note\":\"Requires DSX and RacingDSX.\"," +
            "\"links\":[{\"label\":\"RacingDSX\",\"url\":\"https://github.com/cosmii02/RacingDSX\"}," +
            "{\"label\":\"Local\",\"url\":\"file:///C:/Windows/System32/calc.exe\"}," +
            "{\"label\":\"Plain\",\"url\":\"http://example.com/fix\"}," +
            "{\"label\":\"Broken\"},\"text\"]," +
            "\"tools\":[\"DSX\",\"RacingDSX\"]}}}," +
            "{\"title\":\"Onimusha\",\"normalized\":\"onimusha\"," +
            "\"adaptiveTriggers\":true,\"adaptiveTriggersManualFix\":true," +
            "\"hapticFeedback\":true,\"hapticFeedbackManualFix\":true,\"requiresManualFix\":true," +
            "\"manualFixUrl\":\"https://www.pcgamingwiki.com/wiki/Onimusha\"," +
            "\"manualFixDetails\":{" +
            "\"adaptiveTriggers\":{\"note\":\"Use the mod.\",\"links\":[],\"tools\":[]}," +
            "\"hapticFeedback\":{\"note\":\"Use the mod.\",\"links\":[],\"tools\":[]}}}," +
            "{\"title\":\"Dying Light\",\"normalized\":\"dyinglight\"," +
            "\"hapticFeedback\":true,\"hapticFeedbackManualFix\":true,\"requiresManualFix\":true," +
            "\"manualFixUrl\":\"javascript:alert(1)\"," +
            "\"manualFixDetails\":{\"adaptiveTriggers\":{\"note\":\"Stale entry.\",\"links\":[],\"tools\":[]}}}," +
            "{\"title\":\"Native\",\"normalized\":\"native\",\"adaptiveTriggers\":true,\"manualFixDetails\":\"oops\"}" +
            "]}";
        var list = CreateGameList(json);

        var forza = FindGame(list, "Forza Horizon 5");
        Assert(forza.AdaptiveTriggersFix != null && forza.HapticFeedbackFix == null &&
               forza.AdaptiveTriggersFix.Links.Length == 3 &&
               forza.AdaptiveTriggersFix.Tools.SequenceEqual(new[] { "DSX", "RacingDSX" }),
            "The manual-fix notes of the catalogue were not loaded.");
        var forzaEntries = ManualFixGuide.BuildEntries(forza);
        Assert(forzaEntries.Count == 1 &&
               forzaEntries[0].Note == "Requires DSX and RacingDSX." &&
               forzaEntries[0].Links.Length == 1 &&
               forzaEntries[0].Links[0].Url == "https://github.com/cosmii02/RacingDSX" &&
               forzaEntries[0].FeatureKeys.SequenceEqual(new[] { "Loc_PillTriggers" }),
            "The guide kept a link that is not a plain HTTPS address.");
        Assert(ManualFixGuide.PageUrl(forza) == "https://www.pcgamingwiki.com/wiki/Forza_Horizon_5",
            "The PCGamingWiki page address was not exposed to the guide.");

        var onimusha = ManualFixGuide.BuildEntries(FindGame(list, "Onimusha"));
        Assert(onimusha.Count == 1 &&
               onimusha[0].FeatureKeys.SequenceEqual(new[] { "Loc_PillTriggers", "Loc_PillHaptics" }),
            "Identical notes for both features were not merged into one guide entry.");

        var dyingLight = FindGame(list, "Dying Light");
        Assert(ManualFixGuide.BuildEntries(dyingLight).All(entry =>
                   entry.Note != "Stale entry." && !entry.FeatureKeys.Contains("Loc_PillTriggers")),
            "A note of a feature that needs no manual fix reached the guide.");
        Assert(ManualFixGuide.PageUrl(dyingLight).Length == 0,
            "A non-HTTPS page address was exposed to the guide.");

        var staleCloud = CreateGameList("{\"games\":[" +
            "{\"title\":\"Forza Horizon 5\",\"normalized\":\"forzahorizon5\"," +
            "\"adaptiveTriggers\":true,\"adaptiveTriggersManualFix\":true,\"requiresManualFix\":true," +
            "\"manualFixUrl\":\"https://www.pcgamingwiki.com/wiki/Forza_Horizon_5\"}," +
            "{\"title\":\"Forza Motorsport 7\",\"normalized\":\"forzamotorsport7\"," +
            "\"adaptiveTriggers\":true,\"adaptiveTriggersManualFix\":true,\"requiresManualFix\":true," +
            "\"manualFixDetails\":{\"adaptiveTriggers\":{\"note\":\"Cloud note.\",\"links\":[],\"tools\":[]}}}," +
            "{\"title\":\"Forza Horizon 4\",\"normalized\":\"forzahorizon4\",\"adaptiveTriggers\":true}" +
            "]}");
        var filledFromEmbedded = ManualFixGuide.BuildEntries(FindGame(staleCloud, "Forza Horizon 5"));
        Assert(filledFromEmbedded.Count == 1 && filledFromEmbedded[0].Note.Length > 0,
            "A catalogue without manual-fix notes did not fall back to the notes embedded in the Tray.");
        var cloudWins = ManualFixGuide.BuildEntries(FindGame(staleCloud, "Forza Motorsport 7"));
        Assert(cloudWins.Count == 1 && cloudWins[0].Note == "Cloud note.",
            "The embedded notes replaced the notes of the up-to-date catalogue.");
        Assert(ManualFixGuide.BuildEntries(FindGame(staleCloud, "Forza Horizon 4")).Count == 0,
            "A game that needs no manual fix received the embedded notes.");

        var translated = CreateGameList("{\"games\":[" +
            "{\"title\":\"Forza Horizon 5\",\"normalized\":\"forzahorizon5\"," +
            "\"adaptiveTriggers\":true,\"adaptiveTriggersManualFix\":true,\"requiresManualFix\":true," +
            "\"manualFixDetails\":{\"adaptiveTriggers\":{\"note\":\"Requires DSX.\"," +
            "\"links\":[{\"label\":\"Custom config\",\"url\":\"https://example.com/a\"," +
            "\"translations\":{\"fr\":\"Configuration personnalisée\"}}]," +
            "\"tools\":[\"DSX\"],\"translations\":{\"fr\":\"Nécessite DSX.\",\"ja\":\"\",\"es\":5}}}}" +
            "]}");
        var translatedGame = FindGame(translated, "Forza Horizon 5");
        var french = ManualFixGuide.BuildEntries(translatedGame, "fr")[0];
        Assert(french.Note == "Nécessite DSX." && french.Links[0].Label == "Configuration personnalisée",
            "The note and link label were not shown in the selected language.");
        foreach (var language in new[] { "en", "ja", "es", "xx", "", null })
        {
            var fallback = ManualFixGuide.BuildEntries(translatedGame, language)[0];
            Assert(fallback.Note == "Requires DSX." && fallback.Links[0].Label == "Custom config",
                "A missing or empty translation did not fall back to the English text: " + language);
        }
        Assert(translatedGame.AdaptiveTriggersFix.Links[0].Translations["FR"] == "Configuration personnalisée",
            "Translation languages are not matched case-insensitively.");
        Assert(translatedGame.AdaptiveTriggersFix.Translations.Count == 1,
            "Empty or non-text translations were kept.");

        Assert(ManualFixGuide.BuildEntries(FindGame(staleCloud, "Forza Horizon 5"), "fr")[0].Note
                   .StartsWith("Nécessite DSX et RacingDSX", StringComparison.Ordinal),
            "The embedded fallback lost the translations of the notes.");

        var native = FindGame(list, "Native");
        Assert(native.AdaptiveTriggersFix == null && ManualFixGuide.BuildEntries(native).Count == 0,
            "A malformed manualFixDetails value produced guide entries.");
        Assert(ManualFixGuide.BuildEntries(null).Count == 0, "A missing game produced guide entries.");

        foreach (var url in new[] { "", "   ", "ftp://example.com/a", "http://example.com/a", "file:///C:/a.exe",
                     "javascript:alert(1)", "https://user:secret@example.com/a", "https://", "not a url" })
            Assert(!ManualFixGuide.IsOpenableUrl(url), "An unsafe address was accepted: " + url);
        Assert(ManualFixGuide.IsOpenableUrl("https://github.com/cosmii02/RacingDSX"),
            "A plain HTTPS address was rejected.");
    }

    private static void TestPerGameApexProfileSettings()
    {
        var settings = new TraySettings();
        Assert(settings.GetApexProfileSlot("spiderman2") == 0,
            "A game without an override did not keep the current Apex profile.");

        settings.SetApexProfileSlot("SpiderMan2", 3);
        Assert(settings.GetApexProfileSlot("spiderman2") == 3,
            "The per-game Apex profile was not resolved case-insensitively.");

        settings.SetApexProfileSlot("SPIDERMAN2", 4);
        Assert(settings.GetApexProfileSlot("spiderman2") == 4 &&
               settings.ApexProfileSlots.Count == 1,
            "Updating a per-game Apex profile created a duplicate key.");

        settings.SetApexProfileSlot("spiderman2", 0);
        Assert(settings.GetApexProfileSlot("spiderman2") == 0 &&
               settings.ApexProfileSlots.Count == 0,
            "Keeping the current profile did not remove the per-game override.");

        bool rejected = false;
        try { settings.SetApexProfileSlot("spiderman2", 5); }
        catch (ArgumentOutOfRangeException) { rejected = true; }
        Assert(rejected, "An invalid Apex profile slot was accepted.");
    }

    private static void TestOnboardProfileSelectorLock()
    {
        foreach (var model in new[] { "apex4", "unsupported" })
            Assert(ControllerDetectionService.LocksOnboardProfile(model),
                "The onboard profile selector stayed editable for " + model + ".");
        foreach (var status in new[] { "apex5", "Apex5", "apex6", "APEX6", "disconnected", "unavailable", ControllerDetectionService.Ambiguous, "", null })
            Assert(!ControllerDetectionService.LocksOnboardProfile(status),
                "The onboard profile selector was locked for " + (status ?? "null") + ".");
        Assert(ControllerDetectionService.LocksOnboardProfile(
                ControllerDetectionService.ParseVerifiedModel("Verified: Apex 4 (k2)")) &&
            !ControllerDetectionService.LocksOnboardProfile(
                ControllerDetectionService.ParseVerifiedModel("Verified: Apex 5 (k5)")),
            "The identified model did not drive the onboard profile lock.");
    }

    private static void TestManualBridgeModeIsNotPersisted()
    {
        var serializer = new System.Web.Script.Serialization.JavaScriptSerializer();
        var settings = new TraySettings { ForcedProfile = "standard" };
        var json = serializer.Serialize(settings);

        Assert(!json.Contains("ForcedProfile"),
            "The transient manual bridge mode was persisted as a durable setting.");

        var migrated = serializer.Deserialize<TraySettings>(
            "{\"ForcedProfile\":\"standard\",\"AutoDetectGames\":true}");
        migrated.ResetTransientState();
        Assert(migrated != null && migrated.ForcedProfile == "none",
            "A legacy persisted manual bridge mode still disables detection after restart.");
    }

    private static void TestTrayStartupOptions()
    {
        var empty = TrayStartupOptions.Parse(new string[0]);
        Assert(!empty.ShowDashboard && !empty.ForceAlwaysOn && !TrayStartupOptions.Parse(null).ForceAlwaysOn,
            "Launching the Tray without arguments requested a startup option.");

        var forced = TrayStartupOptions.Parse(new[] { "--FORCE-ALWAYS-ON", "--unknown" });
        Assert(forced.ForceAlwaysOn && !forced.ShowDashboard,
            "--force-always-on was not recognized, or it also requested the dashboard.");
        var both = TrayStartupOptions.Parse(new[] { "--show", "--force-always-on" });
        Assert(both.ForceAlwaysOn && both.ShowDashboard,
            "--show and --force-always-on did not combine.");
        Assert(TrayStartupOptions.Parse(new[] { "--show" }).ShowDashboard &&
               !TrayStartupOptions.Parse(new[] { "--show" }).ForceAlwaysOn,
            "--show alone requested continuous activation.");
        foreach (var near in new[] { "force-always-on", "--force-always-on=1", "--force-always-on-now", "-force-always-on", "" })
            Assert(!TrayStartupOptions.Parse(new[] { near }).ForceAlwaysOn,
                "A near-miss argument enabled continuous activation: '" + near + "'.");

        var settings = new TraySettings();
        Assert(settings.ForcedProfile == "none", "A new settings object started in manual bridge mode.");
        empty.ApplyTo(settings);
        Assert(settings.ForcedProfile == "none", "Starting without the option changed the manual bridge mode.");
        forced.ApplyTo(null);
        forced.ApplyTo(settings);
        Assert(settings.ForcedProfile == "standard", "--force-always-on did not enable the manual bridge mode.");

        var serializer = new System.Web.Script.Serialization.JavaScriptSerializer();
        var json = serializer.Serialize(settings);
        Assert(!json.Contains("ForcedProfile") && !json.Contains("standard"),
            "--force-always-on was written to the settings file.");
        var restarted = serializer.Deserialize<TraySettings>(json);
        restarted.ResetTransientState();
        Assert(restarted.ForcedProfile == "none",
            "--force-always-on survived a restart without the argument.");
    }

    private static void TestStartupRegistration()
    {
        string root = @"Software\ApexSenseBridge.Tests." + Guid.NewGuid().ToString("N");
        string run = root + @"\Run";
        string approved = root + @"\Approved";
        string name = StartupRegistrationService.ValueName;
        string existing = System.Reflection.Assembly.GetExecutingAssembly().Location;
        string error;
        Assert(name == "ApexSenseBridgeTray", "The startup entry no longer matches the one written by the installer.");
        try
        {
            Assert(!StartupRegistrationService.IsEnabled(run, approved), "A missing startup entry was reported as enabled.");
            StartupRegistrationService.RepairMovedExecutable(existing, run);
            Assert(!StartupRegistrationService.IsEnabled(run, approved), "The repair created a startup entry the user never asked for.");
            Assert(StartupRegistrationService.TrySetEnabled(true, existing, run, approved, out error) && error == null &&
                   StartupRegistrationService.IsEnabled(run, approved), "The startup entry was not created.");

            using (var key = Microsoft.Win32.Registry.CurrentUser.CreateSubKey(approved))
                key.SetValue(name, new byte[] { 3, 0, 0, 0 }, Microsoft.Win32.RegistryValueKind.Binary);
            Assert(!StartupRegistrationService.IsEnabled(run, approved), "An entry disabled in Task Manager was reported as enabled.");
            Assert(StartupRegistrationService.TrySetEnabled(true, existing, run, approved, out error) &&
                   StartupRegistrationService.IsEnabled(run, approved), "Turning the option on did not clear the Task Manager block.");

            using (var key = Microsoft.Win32.Registry.CurrentUser.CreateSubKey(run))
            {
                StartupRegistrationService.RepairMovedExecutable(@"C:\other\ApexSenseBridgeTray.exe", run);
                Assert((string)key.GetValue(name) == "\"" + existing + "\"", "The repair replaced a valid startup entry.");
                key.SetValue(name, "\"" + existing + ".missing.exe\"");
                StartupRegistrationService.RepairMovedExecutable(existing, run);
                Assert((string)key.GetValue(name) == "\"" + existing + "\"", "A moved Tray kept a dead startup entry.");
            }
            Assert(StartupRegistrationService.TrySetEnabled(false, existing, run, approved, out error) &&
                   !StartupRegistrationService.IsEnabled(run, approved), "The startup entry was not removed.");
            Assert(StartupRegistrationService.TrySetEnabled(false, existing, run, approved, out error),
                "Removing an absent startup entry failed.");
            Assert(!StartupRegistrationService.TrySetEnabled(true, string.Empty, run, approved, out error) &&
                   !string.IsNullOrEmpty(error), "A startup entry without an executable was accepted.");
        }
        finally
        {
            Microsoft.Win32.Registry.CurrentUser.DeleteSubKeyTree(root, false);
        }
    }

    private static void TestStartupBridgeActivator()
    {
        bool occupied = false, ready = false, accepts = true;
        int scans = 0, starts = 0, failures = 0;
        string profileDuringStart = null;
        var settings = new TraySettings { StartBridgeAtStartup = true };
        Func<StartupBridgeActivator> create = () => new StartupBridgeActivator(settings, () => occupied,
            () => { scans++; return ready; },
            () => { starts++; profileDuringStart = settings.ForcedProfile; return accepts; }, () => failures++);

        Assert(!new TraySettings().StartBridgeAtStartup, "The bridge starts at launch by default.");
        var activator = create();
        Assert(activator.Step() == StartupBridgeActivator.StepResult.Waiting && starts == 0 && settings.ForcedProfile == "none",
            "Waiting for a controller suspended automatic game detection.");
        occupied = true;
        ready = true;
        int scansBefore = scans;
        Assert(activator.Step() == StartupBridgeActivator.StepResult.Waiting && scans == scansBefore && starts == 0,
            "The controller was queried during another session.");
        occupied = false;
        Assert(activator.Step() == StartupBridgeActivator.StepResult.Started && starts == 1 &&
               profileDuringStart == "standard" && settings.ForcedProfile == "standard",
            "The bridge did not start in manual mode once the controller was ready.");
        settings.ForcedProfile = "none";
        Assert(activator.Step() == StartupBridgeActivator.StepResult.Cancelled && starts == 1,
            "The bridge was started again after the user stopped it.");

        accepts = false;
        activator = create();
        Assert(activator.Step() == StartupBridgeActivator.StepResult.Failed && failures == 1 && settings.ForcedProfile == "none",
            "A failed start did not give automatic detection back.");
        Assert(activator.Step() == StartupBridgeActivator.StepResult.Cancelled && starts == 2, "A failed start was repeated.");

        activator = new StartupBridgeActivator(settings, () => occupied, () => true,
            () => { occupied = true; return false; }, () => failures++);
        Assert(activator.Step() == StartupBridgeActivator.StepResult.Waiting && failures == 1 && settings.ForcedProfile == "none",
            "A game session that started first was reported as a failure.");
        occupied = false;

        settings.ForcedProfile = "standard";
        Assert(create().Step() == StartupBridgeActivator.StepResult.Cancelled, "The wait continued after the user took over.");
        settings.ForcedProfile = "none";
        settings.StartBridgeAtStartup = false;
        Assert(create().Step() == StartupBridgeActivator.StepResult.Cancelled, "Turning the option off did not end the wait.");
        settings.StartBridgeAtStartup = true;
        activator = create();
        activator.Dispose();
        Assert(activator.Step() == StartupBridgeActivator.StepResult.Cancelled && starts == 2, "A cancelled wait started the bridge.");
        Assert(StartupBridgeActivator.DelayAfter(1) == 2000 && StartupBridgeActivator.DelayAfter(6) == 5000 &&
               StartupBridgeActivator.DelayAfter(18) == 15000, "The wait does not slow down.");
    }

    private static void TestBridgeControllerWaiter()
    {
        bool active = false, occupied = false, ready = false, accepts = false;
        int code = 3, probes = 0, starts = 0, changes = 0, failures = 0;
        BridgeRequest started = null;
        var settings = new TraySettings { ForcedProfile = "standard" };
        Assert(!settings.ManualBridgeWaitForever, "The bridge waits for the controller by default.");
        var request = new BridgeRequest { Title = "Manual bridge", Profile = "standard", ApexSlot = 2 };
        using (var waiter = new BridgeControllerWaiter(settings, () => active, () => occupied,
            () => { probes++; return ready; },
            (BridgeRequest value, out int exitCode) => { starts++; started = value; exitCode = accepts ? 0 : code; return accepts; },
            () => changes++, () => failures++))
        {
            Assert(!waiter.TryArm(request, 3) && !waiter.IsWaiting, "The wait began while the option is off.");
            settings.ManualBridgeWaitForever = true;
            Assert(!waiter.TryArm(request, 7) && !waiter.IsWaiting, "The wait began for a failure unrelated to the controller.");
            Assert(waiter.TryArm(request, 3) && waiter.IsWaiting && changes == 1, "The wait did not begin when the controller is off.");
            Assert(waiter.Step() == BridgeControllerWaiter.StepResult.Waiting && starts == 0, "The bridge started without a controller.");
            ready = true;
            occupied = true;
            int before = probes;
            Assert(waiter.Step() == BridgeControllerWaiter.StepResult.Waiting && probes == before && starts == 0,
                "The controller was queried during another session.");
            occupied = false;
            Assert(waiter.Step() == BridgeControllerWaiter.StepResult.Waiting && starts == 1 && waiter.IsWaiting && failures == 0,
                "A controller that is not ready yet ended the wait.");
            accepts = true;
            Assert(waiter.Step() == BridgeControllerWaiter.StepResult.Started && ReferenceEquals(started, request) &&
                   !waiter.IsWaiting && changes == 2 && settings.ForcedProfile == "standard",
                "The bridge did not start again when the controller came back.");
            Assert(waiter.Step() == BridgeControllerWaiter.StepResult.Idle && starts == 2, "The bridge was started twice.");

            accepts = false;
            code = 1;
            waiter.TryArm(request);
            Assert(waiter.Step() == BridgeControllerWaiter.StepResult.Waiting && failures == 0 && waiter.IsWaiting &&
                   !waiter.IsWaitingForController, "A first failure after the controller came back ended the bridge.");
            Assert(waiter.Step() == BridgeControllerWaiter.StepResult.Waiting &&
                   waiter.Step() == BridgeControllerWaiter.StepResult.Failed && failures == 1 && !waiter.IsWaiting &&
                   settings.ForcedProfile == "none", "Another failure was retried forever.");
            Assert(!waiter.TryArm(request), "The wait began outside continuous activation.");
            starts = 3;

            settings.ForcedProfile = "standard";
            waiter.TryArm(request);
            settings.ForcedProfile = "none";
            Assert(waiter.Step() == BridgeControllerWaiter.StepResult.Cancelled && !waiter.IsWaiting && starts == 3,
                "Turning continuous activation off did not end the wait.");
            settings.ForcedProfile = "standard";
            waiter.TryArm(request);
            active = true;
            Assert(waiter.Step() == BridgeControllerWaiter.StepResult.Cancelled && starts == 3, "The wait continued during a session.");
            active = false;
            waiter.TryArm(request);
            waiter.Cancel();
            Assert(!waiter.IsWaiting && waiter.Step() == BridgeControllerWaiter.StepResult.Idle && starts == 3,
                "A cancelled wait started the bridge.");
        }
        Assert(BridgeControllerWaiter.DelayAfter(1) == 2000 && BridgeControllerWaiter.DelayAfter(500) == 5000,
            "The wait does not slow down, or slows down too much.");

        var manager = new EngineSessionManager(() => null, "Local\\ASB.WaiterTest." + Guid.NewGuid().ToString("N"), () => false);
        try
        {
            var recovery = (SessionRecoveryState)typeof(EngineSessionManager)
                .GetField("recovery", BindingFlags.Instance | BindingFlags.NonPublic).GetValue(manager);
            recovery.Offer("Alpha", "standard", 1, 2, 15);
            Assert(manager.TakeControllerLoss() == null && manager.Recovery.Pending, "Another interruption was treated as a lost controller.");
            recovery.Offer("Alpha", "standard", 1, 1, 15, "Playnite");
            Assert(manager.TakeControllerLoss() == null, "A session owned by Playnite was taken over.");
            recovery.Offer("Alpha", "standard", 1, 1, 15);
            var lost = manager.TakeControllerLoss();
            Assert(lost != null && lost.Title == "Alpha" && lost.Profile == "standard" && lost.ApexSlot == 1 &&
                   !manager.AutomaticActivationBlocked, "The lost session could not be started again.");
        }
        finally { manager.Dispose(); }
    }

    private static void TestBridgeRestartAfterFailure()
    {
        bool ready = true, accepts = true;
        int code = 7, starts = 0, failures = 0, taken = 0;
        var now = new DateTime(2026, 12, 31, 12, 0, 0, DateTimeKind.Utc);
        var settings = new TraySettings { ForcedProfile = "standard" };
        var request = new BridgeRequest { Title = "Alpha", Profile = "warframe", ApexSlot = 3 };
        Func<BridgeRequest> take = () => { taken++; return request; };
        BridgeRequest started = null;
        using (var waiter = new BridgeControllerWaiter(settings, () => false, () => false, () => ready,
            (BridgeRequest value, out int exitCode) => { starts++; started = value; exitCode = accepts ? 0 : code; return accepts; },
            null, () => failures++))
        {
            waiter.clock = () => now;
            Assert(!waiter.TryRestart(take) && taken == 0 && !waiter.IsWaiting && !waiter.WillRetry(code),
                "A stopped bridge started again while the option is off.");
            settings.ManualBridgeWaitForever = true;
            Assert(waiter.WillRetry(code) && waiter.TryRestart(take) && waiter.IsWaiting && !waiter.IsWaitingForController &&
                   waiter.NextDelay() == 2000, "A stopped bridge did not start again after 2 s, or was shown as waiting for the controller.");
            Assert(waiter.Step() == BridgeControllerWaiter.StepResult.Started && ReferenceEquals(started, request),
                "The restarted bridge lost its game, its profile or its slot.");
            now = now.AddSeconds(30);
            Assert(waiter.TryRestart(take) && waiter.NextDelay() == 10000 && !waiter.WillRetry(code),
                "The second stop in a row did not wait 10 s.");
            waiter.Step();
            now = now.AddSeconds(30);
            Assert(!waiter.TryRestart(take) && taken == 2 && !waiter.IsWaiting, "The third stop in a row started the bridge again.");
            now = now.Add(StartRetryPolicy.IdenticalFailureWindow).AddSeconds(1);
            Assert(waiter.TryRestart(take) && waiter.NextDelay() == 2000, "Stops far apart counted as a loop.");
            waiter.Cancel();
            Assert(waiter.TryRestart(take) && waiter.NextDelay() == 2000, "A new manual start kept the previous failures.");

            ready = false;
            Assert(waiter.Step() == BridgeControllerWaiter.StepResult.Waiting && waiter.IsWaitingForController,
                "A controller that is off after the stop is not shown as awaited.");
            ready = true;
            accepts = false;
            code = StartRetryPolicy.IdentityCheckFailedExitCode;
            for (int step = 0; step < 6; step++)
                Assert(waiter.Step() == BridgeControllerWaiter.StepResult.Waiting && waiter.IsWaitingForController,
                    "A controller that is not ready counted as a failure.");
            Assert(waiter.WillRetry(code) && failures == 0, "A controller that is not ready was announced.");
        }

        var manager = new EngineSessionManager(() => null, "Local\\ASB.RestartTest." + Guid.NewGuid().ToString("N"), () => false);
        try
        {
            var flags = BindingFlags.Instance | BindingFlags.NonPublic;
            Action<string, object> set = (name, value) => typeof(EngineSessionManager).GetField(name, flags).SetValue(manager, value);
            Assert(!manager.StoppedUnexpectedly && manager.TakeUnexpectedStop() == null, "A bridge that never ran was started again.");
            set("activeGameTitle", "Alpha");
            set("activeProfileName", "warframe");
            set("activeApexSlot", 2);
            set("unexpectedExit", true);
            ((SessionRecoveryState)typeof(EngineSessionManager).GetField("recovery", flags).GetValue(manager)).Offer("Alpha", "warframe", 2, 2, 15);
            Assert(manager.StoppedUnexpectedly && manager.AutomaticActivationBlocked, "The interrupted session was not seen.");
            var stopped = manager.TakeUnexpectedStop();
            Assert(stopped != null && stopped.Title == "Alpha" && stopped.Profile == "warframe" && stopped.ApexSlot == 2 &&
                   !manager.StoppedUnexpectedly && !manager.AutomaticActivationBlocked && manager.TakeUnexpectedStop() == null,
                "The stopped session could not be started again once.");
            set("unexpectedExit", true);
            manager.StopSession("Stopped by the user");
            Assert(!manager.StoppedUnexpectedly, "A session stopped by the user was started again.");
        }
        finally { manager.Dispose(); }
    }

    private static void TestInterruptedSessionExpires()
    {
        var catalog = CreateGameList("{\"games\":[{\"title\":\"Alpha Game\",\"normalized\":\"alphagame\",\"profile\":\"standard\",\"adaptiveTriggers\":true}]}");
        var settings = new TraySettings();
        const string path = @"C:\Fake\Alpha.exe";
        settings.SetGameExecutable("alphagame", path);
        var manager = new EngineSessionManager(() => null, "Local\\ASB.ExpiryTest." + Guid.NewGuid().ToString("N"), () => false);
        using (var monitor = new ProcessMonitorService(catalog, manager, null, settings, false))
        {
            try
            {
                var now = new DateTime(2026, 12, 31, 12, 0, 0, DateTimeKind.Utc);
                bool running = true, listed = true;
                monitor.retryClock = () => now;
                monitor.processIdSource = () => listed ? new uint[] { 0, 4, 1001 } : new uint[0];
                monitor.processPathSource = id => id == 1001 && running ? path : id == 4 ? null : @"C:\Fake\Other Program\other.exe";
                var recovery = (SessionRecoveryState)typeof(EngineSessionManager)
                    .GetField("recovery", BindingFlags.Instance | BindingFlags.NonPublic).GetValue(manager);
                Action<int> wait = seconds =>
                {
                    for (int elapsed = 0; elapsed < seconds; elapsed++) { now = now.AddSeconds(1); monitor.ExpireOrphanedRecovery(); }
                };

                recovery.Offer("Alpha Game", "standard", 0, 1, 15);
                wait(120);
                Assert(manager.Recovery.Pending, "The interrupted session was cleared while its game is running.");
                running = false;
                wait(24);
                Assert(manager.Recovery.Pending, "The interrupted session was cleared during a short restart of the game.");
                listed = false;
                wait(60);
                Assert(manager.Recovery.Pending, "A failed process list cleared the interrupted session.");
                listed = true;
                wait(40);
                Assert(!manager.Recovery.Pending && !manager.AutomaticActivationBlocked && manager.StateName == "Stopped",
                    "The interrupted session stayed after its game was closed.");

                recovery.Offer("Alpha Game", "standard", 0, 1, 15);
                manager.DismissRecovery();
                wait(40);
                Assert(!manager.AutomaticActivationBlocked, "A dismissed session kept automatic detection blocked after its game was closed.");

                recovery.Offer("Alpha Game", "standard", 0, 1, 15, "Playnite");
                wait(60);
                Assert(manager.Recovery.Pending, "A session owned by Playnite was cleared.");
                recovery.Offer("Manual bridge", "standard", 0, 1, 15);
                settings.ForcedProfile = "standard";
                wait(60);
                Assert(manager.Recovery.Pending, "Continuous activation lost its resume offer.");
            }
            finally { manager.Dispose(); }
        }
    }

    private static void TestGameVibrationWhileOff()
    {
        var settings = new TraySettings();
        settings.GetControllerCalibration("apex5").EnableRumble = false;
        settings.GetControllerCalibration("apex6").EnableRumble = false;
        settings.SetGameTuning("alpha", "Alpha", new GameTuning { VibrationStrengthPercent = 65 });
        Assert(settings.GetGameTuning("Alpha").EffectiveVibration(false) == 0 &&
            settings.BuildControllerCalibrationArguments(settings.GetGameTuning("Alpha")).Contains("apex5:100:65:12:0:") &&
            settings.BuildLiveTuning("Alpha", "apex5").VibrationStrengthPercent == 0u,
            "Settings saved before the option turned vibration back on.");

        var tuning = settings.GetGameTuning("Alpha");
        tuning.SetVibration(40, false);
        settings.SetGameTuning("alpha", "Alpha", tuning);
        var restored = new System.Web.Script.Serialization.JavaScriptSerializer();
        settings = restored.Deserialize<TraySettings>(restored.Serialize(settings));
        var arguments = settings.BuildControllerCalibrationArguments(settings.GetGameTuning("Alpha"));
        Assert(arguments.Contains("apex5:100:40:12:1:") && arguments.Contains("apex6:100:40:0:1:") &&
            settings.BuildLiveTuning("Alpha", "apex5").VibrationStrengthPercent == 40u,
            "The vibration chosen for one game did not reach the engine.");
        arguments = settings.BuildControllerCalibrationArguments(settings.GetGameTuning("Beta"));
        Assert(arguments.Contains("apex5:100:100:12:0:") && arguments.Contains("apex6:100:100:0:0:") &&
            settings.BuildLiveTuning("Beta", "apex5").VibrationStrengthPercent == 0u,
            "Another game vibrates while the global switch is off.");

        settings.ForcedProfile = "standard";
        Assert(settings.BuildControllerCalibrationArguments().Contains("apex5:100:0:12:1:"),
            "Continuous activation cannot give the running game its own vibration, or vibrates in every game.");
        settings.ForcedProfile = "none";

        tuning = settings.GetGameTuning("Alpha");
        tuning.SetVibration(0, false);
        settings.SetGameTuning("alpha", "Alpha", tuning);
        Assert(settings.BuildControllerCalibrationArguments(settings.GetGameTuning("Alpha")).Contains("apex5:100:0:12:0:"),
            "A game set to 0 kept the vibration channel open.");
        tuning.SetVibration(80, true);
        Assert(!tuning.VibrationAlways && tuning.EffectiveVibration(true) == 80 && tuning.EffectiveVibration(false) == 0,
            "A strength chosen while vibration is on ignores the global switch later.");

        int saves = 0;
        var store = new TrayWidgetTuningStore(settings, title => title.ToLowerInvariant(), () => saves++);
        settings.SetGameTuning("gamma", "Gamma", new GameTuning { VibrationStrengthPercent = 70 });
        var applied = new SessionTuningState { TriggerStrengthPercent = 100, VibrationStrengthPercent = 0 };
        Assert(store.SaveGameTuning("Gamma", 5, 30u, null, applied) && settings.GetGameTuning("Gamma").VibrationStrengthPercent == 70 &&
            settings.GetGameTuning("Gamma").TriggerStrengthPercent == 30, "The widget erased the vibration strength of a silent game.");
        Assert(store.SaveGameTuning("Gamma", 5, null, 45u, applied) && settings.GetGameTuning("Gamma").EffectiveVibration(false) == 45 && saves == 2,
            "The vibration chosen in the widget was lost.");
    }

    private static void TestLightbarColorSettings()
    {
        Assert(TraySettings.NormalizeLightbarColor(" #0a64ff ") == "0A64FF" && TraySettings.NormalizeLightbarColor("0A64FF") == "0A64FF",
            "A valid color was refused.");
        foreach (var invalid in new[] { null, "", "#12345", "1234567", "GGGGGG", "+12345", "0x1234" })
            Assert(TraySettings.NormalizeLightbarColor(invalid) == null, "An invalid color was accepted: " + invalid);

        var settings = new TraySettings();
        Assert(settings.BuildLightbarColorArguments(null) == string.Empty &&
            settings.BuildLiveTuning("Alpha", "apex5").LightbarColor == 0x02000000u, "A color is sent by default.");
        settings.LightbarColor = "0A64FF";
        settings.SetGameTuning("alpha", "Alpha", new GameTuning { LightbarColor = "#ff0000" });
        Assert(settings.BuildLightbarColorArguments(settings.GetGameTuning("Alpha")) == " --lightbar-color FF0000" &&
            settings.BuildLightbarColorArguments(settings.GetGameTuning("Beta")) == " --lightbar-color 0A64FF",
            "The game's color does not replace the default color.");
        Assert(settings.BuildLiveTuning("Alpha", "apex6").LightbarColor == 0x01FF0000u &&
            settings.BuildLiveTuning("Beta", "apex5").LightbarColor == 0x010A64FFu &&
            settings.BuildLiveTuning("Alpha", "apex4").LightbarColor == null, "The live color is wrong, or reached an APEX 4.");

        settings.LightbarColor = null;
        Assert(settings.BuildLightbarColorArguments(null) == string.Empty, "An automatic session opens the lighting for another game.");
        settings.ForcedProfile = "standard";
        Assert(settings.BuildLightbarColorArguments(null) == " --lightbar-color none", "Continuous activation cannot show the running game's color.");
        settings.SetGameTuning("alpha", "Alpha", null);
        Assert(settings.BuildLightbarColorArguments(null) == string.Empty, "A removed color is still used.");

        var token = Guid.NewGuid().ToString("N");
        using (var mapping = System.IO.MemoryMappedFiles.MemoryMappedFile.CreateNew(SessionTuningClient.MappingName(token), 128))
        using (var view = mapping.CreateViewAccessor(0, 128))
        {
            view.Write(0, 0x54425341u);
            view.Write(4, 1u);
            using (var client = SessionTuningClient.Open(token))
            {
                Assert(client.Submit(new SessionTuningChange { TriggerStrengthPercent = 10 }) && view.ReadUInt32(116) == 0u,
                    "Another change touched the color.");
                Assert(client.Submit(new SessionTuningChange { LightbarColor = SessionTuningChange.EncodeColor("0A64FF") }) &&
                    view.ReadUInt32(116) == 0x010A64FFu && view.ReadUInt32(88) == 0u && view.ReadUInt32(120) == 0u,
                    "The color did not match the engine layout.");
            }
        }
    }

    private static void TestLightbarColorWindow()
    {
        var root = Path.GetFullPath(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "..", "..", ".."));
        var languages = Directory.GetFiles(Path.Combine(root, "ApexSenseBridgeTray", "Resources", "Languages"), "*.json");
        var serializer = new System.Web.Script.Serialization.JavaScriptSerializer();
        Assert(languages.Length == 9, "A language is missing.");
        foreach (var file in languages)
        {
            var texts = serializer.Deserialize<Dictionary<string, string>>(File.ReadAllText(file, Encoding.UTF8));
            foreach (var key in new[] { "Loc_LightbarColor", "Loc_LightbarColorHint", "Loc_LightbarColorOriginal" })
                Assert(texts.ContainsKey(key) && !string.IsNullOrWhiteSpace(texts[key]), key + " is missing in " + Path.GetFileName(file));
        }
        var window = File.ReadAllText(Path.Combine(root, "ApexSenseBridgeTray", "LightbarColorWindow.xaml"), Encoding.UTF8);
        Assert(!window.Contains("BorderBrush") && !window.Contains("Stroke"), "The color window has outlines.");
        var project = File.ReadAllText(Path.Combine(root, "ApexSenseBridgeTray", "ApexSenseBridgeTray.csproj"), Encoding.UTF8);
        Assert(project.Contains("LightbarColorWindow.xaml\"") && project.Contains("LightbarColorWindow.xaml.cs\""),
            "The color window is not in the project.");
    }

    private static void TestFirmwareUpdateGuard()
    {
        Assert(FirmwareUpdateGuard.IsFirmwareTool("firmwareconsole") && FirmwareUpdateGuard.IsFirmwareTool("BurnTool") &&
               FirmwareUpdateGuard.IsFirmwareTool("hid_boot_command"), "A Flydigi firmware tool was not recognized.");
        Assert(!FirmwareUpdateGuard.IsFirmwareTool("SpaceStationService") && !FirmwareUpdateGuard.IsFirmwareTool("Flydigi Space Station") &&
               !FirmwareUpdateGuard.IsFirmwareTool("FirmwareConsoleViewer") && !FirmwareUpdateGuard.IsFirmwareTool(null),
            "Another program was taken for a firmware update.");

        var now = TimeSpan.Zero;
        int starts = 0, ends = 0, reads = 0;
        uint[] ids = { 0, 4, 10 };
        var names = new Dictionary<uint, string> { { 4, "System" }, { 10, "SpaceStationService" } };
        using (var guard = new FirmwareUpdateGuard(() => ids,
            id => { reads++; string name; return names.TryGetValue(id, out name) ? name : null; },
            () => now, () => starts++, () => ends++))
        {
            guard.Check();
            guard.Check();
            Assert(starts == 0 && ends == 0 && reads == 2, "Space Station alone paused the bridge, or known processes were read again.");
            names[20] = "FirmwareConsole";
            ids = new uint[] { 4, 10, 20 };
            guard.Check();
            now = TimeSpan.FromMinutes(5);
            guard.Check();
            Assert(starts == 1 && ends == 0 && reads == 3, "The firmware update did not pause the bridge once.");
            ids = new uint[] { 4, 10 };
            now += TimeSpan.FromSeconds(29);
            guard.Check();
            names[20] = "FirmwareConsole";
            ids = new uint[] { 4, 10, 20 };
            now += TimeSpan.FromSeconds(5);
            guard.Check();
            Assert(starts == 1 && ends == 0 && reads == 4, "The bridge came back between two parts of one update.");
            ids = new uint[0];
            now += TimeSpan.FromMinutes(1);
            guard.Check();
            Assert(ends == 0, "A failed process list ended the pause.");
            ids = new uint[] { 4, 10, 20 };
            guard.Check();
            names[20] = "notepad";
            ids = new uint[] { 4, 10 };
            now += TimeSpan.FromSeconds(29);
            guard.Check();
            Assert(ends == 0, "The pause ended too early.");
            ids = new uint[] { 4, 10, 20 };
            now += TimeSpan.FromSeconds(1);
            guard.Check();
            guard.Check();
            Assert(starts == 1 && ends == 1, "The pause did not end once after the update.");
        }
    }

    private static void TestFirmwareUpdatePause()
    {
        var executable = Assembly.GetExecutingAssembly().Location;
        var discovery = "Local\\ASB.FirmwareTest." + Guid.NewGuid().ToString("N");
        var manager = new EngineSessionManager(() => executable, discovery, () => false);
        var settings = new TraySettings { ForcedProfile = "standard" };
        string error;
        int scans = 0;
        var detector = new ControllerDetectionService((out string candidate) => { scans++; candidate = null; return "disconnected"; },
            () => "unavailable", () => null, () => false, false);
        detector.Paused = () => manager.FirmwareUpdateRunning;
        try
        {
            Assert(manager.PauseForFirmwareUpdate() == null && manager.AutomaticActivationBlocked, "An update without a bridge did not block starts.");
            manager.ResumeAfterFirmwareUpdate();
            Assert(!manager.AutomaticActivationBlocked, "Starts stayed blocked after the update.");

            Assert(manager.StartSession("Alpha", "standard", settings, 2, out error), "The bridge did not start: " + error);
            var paused = manager.PauseForFirmwareUpdate();
            Assert(!manager.IsSessionActive && !manager.IsBusy && manager.AutomaticActivationBlocked &&
                   manager.LastReason == EngineSessionManager.FirmwareUpdateReason, "The bridge was not paused, or the home page does not say why.");
            Assert(paused != null && paused.Title == "Alpha" && paused.Profile == "standard" && paused.ApexSlot == 2 && paused.ModelChanged,
                "The paused bridge cannot be started again.");
            Assert(!manager.StartSession("Beta", "standard", settings, out error) && error == EngineSessionManager.FirmwareUpdateReason,
                "A bridge started during the update, or the refusal is not explained.");
            detector.Scan(null);
            Assert(scans == 0, "The controller was read during the update.");

            manager.ResumeAfterFirmwareUpdate();
            detector.Scan(null);
            Assert(scans > 0 && manager.LastReason == null && !manager.AutomaticActivationBlocked, "The pause left something blocked.");
            using (var waiter = new BridgeControllerWaiter(settings, () => manager.IsSessionActive, () => manager.IsBusy || manager.AutomaticActivationBlocked,
                () => true, (BridgeRequest value, out int exitCode) => manager.StartSession(value.Title, value.Profile, settings, value.ApexSlot, out error, out exitCode),
                null, null))
            {
                Assert(waiter.TryArm(paused) && waiter.Step() == BridgeControllerWaiter.StepResult.Started &&
                       manager.ActiveGameTitle == "Alpha" && manager.ActiveProfile == "standard / APEX 2", "The bridge did not come back after the update.");
            }
        }
        finally
        {
            manager.StopSession("Firmware test stopped");
            detector.Dispose();
            manager.Dispose();
        }
    }

    private static void TestSharedBridgeArguments()
    {
        var cachedGames = CreateGameList("{\"games\":[{\"title\":\"Death Stranding 2: On the Beach\",\"profile\":\"standard\"}]}");
        Assert(FindGame(cachedGames, "Death Stranding 2: On the Beach").Profile == "death-stranding-2",
            "An older cached catalogue lost the embedded Death Stranding 2 remapping.");
        foreach (var explicitProfile in new[] { "none", "warframe" })
        {
            var explicitGames = CreateGameList("{\"games\":[{\"title\":\"Death Stranding 2: On the Beach\",\"profile\":\"" + explicitProfile + "\"}]}");
            Assert(FindGame(explicitGames, "Death Stranding 2: On the Beach").Profile == explicitProfile,
                "An explicit cloud profile was overwritten by the embedded fallback.");
        }
        var cachedAlanWake = CreateGameList("{\"games\":[{\"title\":\"Alan Wake II\",\"profile\":\"standard\"}]}");
        Assert(FindGame(cachedAlanWake, "Alan Wake II").Profile == "alan-wake-2",
            "An older cached catalogue lost the embedded Alan Wake 2 remapping.");
        Assert(BridgeArguments.Build("alan-wake-2", false, 12, false, 0).Contains(
            "--touchpad-profile alan-wake-2"),
            "The shared launcher dropped the Alan Wake 2 touchpad profile.");
        foreach (var profile in new[] { "spider-man-2", "miles-morales", "ghost-of-tsushima", "warframe", "death-stranding-2", "alan-wake-2" })
        {
            var entries = TouchpadRemapGuide.BuildEntries(profile);
            Assert(entries.Count > 0 && entries.All(entry =>
                    !string.IsNullOrEmpty(entry.ApexKey) && entry.ApexArguments.Length > 0 &&
                    !string.IsNullOrEmpty(entry.DualSenseKey)),
                "The touchpad remapping guide is incomplete for " + profile + ".");
        }
        Assert(TouchpadRemapGuide.BuildEntries("standard").Count == 0 && TouchpadRemapGuide.BuildEntries(null).Count == 0,
            "The touchpad remapping guide invented entries for a standard game.");
        var originalDeathStranding = CreateGameList("{\"games\":[{\"title\":\"Death Stranding Director's Cut\",\"profile\":\"standard\"}]}");
        Assert(FindGame(originalDeathStranding, "Death Stranding Director's Cut").Profile == "standard",
            "The Death Stranding 2 profile leaked into the original game.");
        Assert(BridgeArguments.Build("death-stranding-2", false, 12, false, 0).Contains(
            "--touchpad-profile death-stranding-2"),
            "The shared launcher dropped the Death Stranding 2 touchpad profile.");
        Assert(BridgeArguments.Build("Spider-Man-2", true, 12, true, 3) ==
               "bridge-triggers --touchpad-profile spider-man-2 --trigger-strength 100 --vibration-strength 100 " +
               "--apex4-gyro-strength 100 --apex4-gyro-yaw-strength 100 --rumble " +
               "--haptic-threshold 12 --sync-lightbar --apex-profile 3",
            "The shared bridge argument contract changed for a complete profile.");
        Assert(BridgeArguments.Build("unknown", true, 999, false, 9) ==
               "bridge-triggers --touchpad-profile none --trigger-strength 100 --vibration-strength 100 " +
               "--apex4-gyro-strength 100 --apex4-gyro-yaw-strength 100 --rumble --haptic-threshold 95",
            "The shared bridge argument contract did not normalize invalid settings.");
        Assert(BridgeArguments.Build(null, false, -1, false, 0) ==
               "bridge-triggers --touchpad-profile none --trigger-strength 100 --vibration-strength 100 " +
               "--apex4-gyro-strength 100 --apex4-gyro-yaw-strength 100",
            "The shared bridge argument contract did not preserve minimal defaults.");
    }

    private static void TestGameExecutableSettings()
    {
        var settings = new TraySettings();
        string game;
        Assert(settings.TriggerStrengthPercent == 100 && settings.VibrationStrengthPercent == 100 &&
               settings.Apex4GyroStrengthPercent == 100 && settings.Apex4GyroYawStrengthPercent == 100,
            "Default strengths changed.");
        settings.SetGameExecutable("alpha", @"D:\Games\Alpha\game.EXE");
        Assert(settings.TryGetGameForExecutable(@"d:\games\alpha\GAME.exe", out game) && game == "alpha", "Configured absolute path did not resolve.");
        Assert(!settings.TryGetGameForExecutable(@"D:\Other\game.exe", out game), "Configured path matched by basename.");
        settings.SetGameExecutable("beta", @"D:\Games\Alpha\game.EXE");
        Assert(!settings.TryGetGameForExecutable(@"D:\Games\Alpha\game.exe", out game), "Ambiguous configured path resolved.");
        settings.SetGameExecutable("beta", null);
        Assert(settings.TryGetGameForExecutable(@"D:\Games\Alpha\game.exe", out game) && game == "alpha", "Clearing optional association failed.");
        var serializer = new System.Web.Script.Serialization.JavaScriptSerializer();
        var restored = serializer.Deserialize<TraySettings>(serializer.Serialize(settings));
        Assert(restored.GetGameExecutable("ALPHA") == @"D:\Games\Alpha\game.EXE", "Executable did not survive serialization.");
        var legacy = serializer.Deserialize<TraySettings>("{\"AutoDetectGames\":true}");
        Assert(legacy.TriggerStrengthPercent == 100 && legacy.VibrationStrengthPercent == 100 &&
               legacy.Apex4GyroStrengthPercent == 100 && legacy.Apex4GyroYawStrengthPercent == 100,
            "Legacy settings lost default strengths.");
        Assert(BridgeArguments.Build("none", true, 20, false, 0, 35, 60, 175, 225).Contains(
            "--trigger-strength 35 --vibration-strength 60 --apex4-gyro-strength 175 --apex4-gyro-yaw-strength 225"),
            "Strength values did not reach engine arguments.");
        Assert(BridgeArguments.Build("none", true, 12, false, 0, 100, 150).Contains("--vibration-strength 150"),
            "Vibration amplification was clamped before reaching the engine.");
        Assert(BridgeArguments.Build("none", true, 12, false, 0, 100, 999).Contains("--vibration-strength 200"),
            "Vibration amplification was not bounded.");
        Assert(settings.ZoneEmulation && restored.ZoneEmulation && legacy.ZoneEmulation,
            "Trigger emulation is not enabled by default or in legacy settings.");
        Assert(!BridgeArguments.Build("none", true, 12, false, 0).Contains("--no-zone-emulation"),
            "Default arguments disabled the trigger emulation.");
        Assert(BridgeArguments.Build("none", true, 12, false, 0, zoneEmulation: false).Contains("--no-zone-emulation"),
            "Disabling the trigger emulation did not reach the engine.");
        Assert(BridgeArguments.Build("none", false, 12, true, 0, lightbarBrightnessPercent: 40).Contains("--sync-lightbar --lightbar-brightness 40"),
            "The lightbar brightness limit did not reach the engine.");
        Assert(!BridgeArguments.Build("none", false, 12, true, 0, lightbarBrightnessPercent: 100).Contains("--lightbar-brightness"),
            "The default lightbar brightness limit changed the launch arguments.");
        Assert(!BridgeArguments.Build("none", false, 12, false, 0, lightbarBrightnessPercent: 40).Contains("--lightbar-brightness"),
            "The lightbar brightness limit was passed without the lightbar sync.");
        Assert(BridgeArguments.Build("none", false, 12, true, 0, lightbarBrightnessPercent: -5).Contains("--lightbar-brightness 0") &&
            !BridgeArguments.Build("none", false, 12, true, 0, lightbarBrightnessPercent: 999).Contains("--lightbar-brightness"),
            "The lightbar brightness limit was not bounded.");
        settings.ZoneEmulation = false;
        var disabledEmulation = serializer.Deserialize<TraySettings>(serializer.Serialize(settings));
        Assert(!disabledEmulation.ZoneEmulation, "Disabled trigger emulation did not survive serialization.");
    }

    private static void TestCustomGameSettings()
    {
        var serializer = new System.Web.Script.Serialization.JavaScriptSerializer();
        var settings = new TraySettings();
        string game;
        Assert(settings.GetCustomGameTitles().Count == 0, "A new installation already has custom games.");
        Assert(!settings.SaveCustomGame(null, "  ", @"C:\Fake\My Game\MyGame.exe") &&
               !settings.SaveCustomGame(null, "!!!", @"C:\Fake\My Game\MyGame.exe") &&
               !settings.SaveCustomGame(null, "My Game", null) &&
               !settings.SaveCustomGame(null, "My Game", "MyGame.exe") &&
               !settings.SaveCustomGame(null, "My Game", @"C:\Fake\My Game\MyGame.txt") &&
               settings.GetCustomGameTitles().Count == 0 && settings.GameExecutables.Count == 0,
            "An incomplete custom game was saved.");
        Assert(settings.SaveCustomGame(null, " My Game ", @"C:\Fake\My Game\MyGame.exe") &&
               settings.GetCustomGameTitles().SequenceEqual(new[] { "My Game" }) &&
               settings.TryGetGameForExecutable(@"c:\fake\my game\MYGAME.EXE", out game) && game == "mygame",
            "The custom game was not saved with its executable.");
        Assert(!settings.SaveCustomGame(null, "my-game", @"C:\Fake\Other\Other.exe") &&
               !settings.SaveCustomGame(null, "Other", @"c:\FAKE\My Game\mygame.exe") &&
               !settings.SaveCustomGame("Unknown", "Other", @"C:\Fake\Other\Other.exe") &&
               settings.GetCustomGameTitles().Count == 1 && settings.GameExecutables.Count == 1,
            "A duplicate title, a duplicate executable or an unknown edit was saved.");

        settings.SetGameTuning("mygame", "My Game", new GameTuning { VibrationStrengthPercent = 60 });
        settings.SetApexProfileSlot("mygame", 3);
        settings.SetGameExcludedAliases("mygame", "My Game", true);
        Assert(settings.SaveCustomGame("My Game", "My Game", @"C:\Fake\My Game\Moved.exe") &&
               settings.GetGameTuning("mygame").VibrationStrengthPercent == 60 && settings.GetApexProfileSlot("mygame") == 3 &&
               settings.IsGameExcluded("mygame") && !settings.TryGetGameForExecutable(@"C:\Fake\My Game\MyGame.exe", out game) &&
               settings.TryGetGameForExecutable(@"C:\Fake\My Game\Moved.exe", out game),
            "Changing the executable lost the settings or kept the old executable.");
        Assert(settings.SaveCustomGame("My Game", "Renamed", @"C:\Fake\My Game\Moved.exe") &&
               settings.GetCustomGameTitles().SequenceEqual(new[] { "Renamed" }) &&
               settings.GetGameTuning("renamed").VibrationStrengthPercent == 60 && settings.GetApexProfileSlot("renamed") == 3 &&
               settings.IsGameExcluded("renamed") && settings.GetGameTuning("mygame") == null &&
               settings.GetGameTuning("My Game") == null && settings.GetApexProfileSlot("mygame") == 0 &&
               !settings.IsGameExcluded("mygame") && !settings.IsGameExcluded("My Game") &&
               settings.GetGameExecutable("mygame").Length == 0 &&
               settings.TryGetGameForExecutable(@"C:\Fake\My Game\Moved.exe", out game) && game == "renamed",
            "Renaming a custom game did not carry its settings to the new title.");

        settings.SetGameExecutable("alphagame", @"C:\Fake\Alpha\Alpha.exe");
        settings.SetGameTuning("alphagame", "Alpha Game", new GameTuning { VibrationStrengthPercent = 80 });
        var restored = serializer.Deserialize<TraySettings>(serializer.Serialize(settings));
        Assert(restored.GetCustomGameTitles().SequenceEqual(new[] { "Renamed" }) &&
               restored.GetGameExecutable("renamed") == @"C:\Fake\My Game\Moved.exe" &&
               restored.GetGameTuning("renamed").VibrationStrengthPercent == 60,
            "The custom game did not survive serialization.");
        Assert(!restored.RemoveCustomGame("Alpha Game") && !restored.RemoveCustomGame(null) && restored.RemoveCustomGame("RENAMED") &&
               restored.GetCustomGameTitles().Count == 0 && restored.GetGameExecutable("renamed").Length == 0 &&
               restored.GetGameTuning("renamed") == null && restored.GetGameTuning("Renamed") == null &&
               restored.GetApexProfileSlot("renamed") == 0 && !restored.IsGameExcluded("renamed") && !restored.IsGameExcluded("Renamed"),
            "Removing a custom game left its settings behind.");
        Assert(restored.GetGameExecutable("alphagame") == @"C:\Fake\Alpha\Alpha.exe" &&
               restored.GetGameTuning("alphagame").VibrationStrengthPercent == 80,
            "Removing a custom game changed another game.");

        var damaged = serializer.Deserialize<TraySettings>(
            "{\"CustomGameTitles\":[null,\"\",\"  \",\"***\",\"My Game\",\"my game\",\" Second \"]," +
            "\"GameExecutables\":{\"mygame\":\"not a path\"}}");
        Assert(damaged.GetCustomGameTitles().SequenceEqual(new[] { "My Game", "Second" }) &&
               !damaged.TryGetGameForExecutable(@"C:\Fake\My Game\MyGame.exe", out game) &&
               damaged.SaveCustomGame("My Game", "My Game", @"C:\Fake\My Game\MyGame.exe") && damaged.RemoveCustomGame("Second") &&
               damaged.CustomGameTitles.SequenceEqual(new[] { "My Game" }),
            "Damaged custom game entries were not ignored.");
        var missing = serializer.Deserialize<TraySettings>("{\"CustomGameTitles\":null,\"GameExecutables\":null}");
        Assert(missing.GetCustomGameTitles().Count == 0 && !missing.RemoveCustomGame("My Game") &&
               missing.SaveCustomGame(null, "My Game", @"C:\Fake\My Game\MyGame.exe"),
            "Missing custom game lists were not tolerated.");
        Assert(serializer.Deserialize<TraySettings>("{\"AutoDetectGames\":true}").GetCustomGameTitles().Count == 0,
            "Legacy settings do not load an empty custom game list.");
        var pullRequestBuild = serializer.Deserialize<TraySettings>("{\"CustomGames\":[{\"Title\":\"My Game\"}],\"VibrationStrengthPercent\":70}");
        Assert(pullRequestBuild.VibrationStrengthPercent == 70 && pullRequestBuild.GetCustomGameTitles().Count == 0,
            "Settings of a test build with another custom game format were lost.");
    }

    private static void TestCustomGameCatalogue()
    {
        const string alpha = "{\"title\":\"Alpha Game\",\"normalized\":\"alphagame\",\"profile\":\"standard\",\"adaptiveTriggers\":true}";
        var catalog = CreateGameList("{\"games\":[" + alpha + "]}");
        SupportedGame game;
        catalog.SetCustomGames(new[] { "Alpha Game Remastered", "My Game" });
        Assert(catalog.GetAllGames().Count(g => g.IsCustom) == 2 && catalog.GetAllGames().Count == 3 &&
               catalog.TryFindConfiguredGame("mygame", out game) && game.IsCustom && game.Title == "My Game" &&
               catalog.TryFindConfiguredGame("alphagame", out game) && !game.IsCustom,
            "Custom games are not listed next to the catalogue.");
        Assert(!catalog.TryFindExactGame("My Game", out game) && !catalog.TryFindGame("My Game", out game) &&
               !catalog.TryFindByExecutable(@"C:\Fake\My Game\My Game.exe", out game) &&
               catalog.TryFindGame("Alpha Game", out game) && game.Title == "Alpha Game",
            "A custom game can be matched by its title or changes a catalogue match.");

        ReloadGameList(catalog, "{\"games\":[" + alpha + ",{\"title\":\"Beta\",\"normalized\":\"beta\",\"profile\":\"standard\"}]}");
        Assert(catalog.GetAllGames().Count == 4 && catalog.TryFindConfiguredGame("My Game", out game) && game.IsCustom,
            "A catalogue refresh lost the custom games.");
        ReloadGameList(catalog, "{\"games\":[" + alpha + ",{\"title\":\"My Game\",\"normalized\":\"mygame\",\"profile\":\"standard\",\"hapticFeedback\":true}]}");
        Assert(catalog.GetAllGames().Count(g => g.Normalized == "mygame") == 1 &&
               catalog.TryFindConfiguredGame("mygame", out game) && !game.IsCustom && game.HapticFeedback,
            "A game added to the catalogue is hidden by the custom game of the same title.");
        catalog.SetCustomGames(new string[0]);
        Assert(catalog.GetAllGames().Count == 2 && !catalog.TryFindConfiguredGame("Alpha Game Remastered", out game) &&
               catalog.TryFindConfiguredGame("Alpha Game", out game),
            "Removing the custom games changed the catalogue.");
    }

    private static void TestCustomGameDetection(string testRoot)
    {
        const string gamePath = @"C:\Fake\My Game\MyGame.exe";
        var executable = Assembly.GetExecutingAssembly().Location;
        var catalog = CreateGameList();
        var settings = new TraySettings { TriggerOnAdaptiveTriggers = false, TriggerOnHapticFeedback = false };
        settings.SaveCustomGame(null, "My Game", gamePath);
        catalog.SetCustomGames(settings.GetCustomGameTitles());
        int launchAttempts = 0;
        var manager = new EngineSessionManager(() => { launchAttempts++; return executable; }, "Local\\ASB.CustomGameTest." + Guid.NewGuid().ToString("N"), () => false);
        var check = typeof(ProcessMonitorService).GetMethod("CheckCandidateProcess", BindingFlags.Instance | BindingFlags.NonPublic);
        try
        {
            using (var learning = new ExecutableLearningService(Path.Combine(testRoot, "custom-learning.json"), TimeSpan.FromHours(1)))
            using (var monitor = new ProcessMonitorService(catalog, manager, learning, settings, false))
            {
                uint pid = 8600;
                Action<string> start = path => check.Invoke(monitor, new object[] { ++pid, Path.GetFileName(path), path, 0L, null, "test", false });
                foreach (var path in new[]
                {
                    @"C:\Fake\My Game 2\MyGame.exe", @"D:\Fake\My Game\MyGame.exe", @"C:\Fake\My Game\MyGame2.exe",
                    @"C:\Fake\My Game\My Game.exe", @"C:\Fake\My Game\bin\MyGame.exe", @"C:\Fake\MyGame.exe"
                })
                {
                    start(path);
                    Assert(launchAttempts == 0 && !manager.IsSessionActive, "A similar executable started the custom game: " + path);
                }
                settings.SetGameExcludedAliases("mygame", "My Game", true);
                start(gamePath);
                Assert(launchAttempts == 0 && !manager.IsSessionActive, "An excluded custom game started the bridge.");
                settings.SetGameExcludedAliases("mygame", "My Game", false);
                start(gamePath.ToUpperInvariant());
                Assert(launchAttempts == 1 && manager.IsSessionActive && manager.ActiveGameTitle == "My Game",
                    "The exact executable did not start the custom game.");
                Assert(learning.PendingCount == 0 && learning.Count == 0, "The executable of a custom game was learned.");
                manager.StopSession("Test stop");
            }
        }
        finally { manager.Dispose(); }
    }

    private static void TestCustomGameValidation(string testRoot)
    {
        var folder = Path.Combine(testRoot, "custom-games");
        Directory.CreateDirectory(folder);
        Func<string, string> create = name =>
        {
            var path = Path.Combine(folder, name);
            File.WriteAllBytes(path, new byte[0]);
            return path;
        };
        var first = create("First.exe");
        var second = create("Second.exe");
        var known = create("KnownAlpha.exe");
        var launcher = create("steam.exe");
        var catalog = CreateGameList("{\"games\":[{\"title\":\"Alpha Game\",\"normalized\":\"alphagame\",\"profile\":\"standard\",\"steamAppId\":10,\"steamAppIdVerified\":true,\"executables\":[\"KnownAlpha.exe\"]}]}");
        var settings = new TraySettings();
        settings.SaveCustomGame(null, "My Game", first);
        catalog.SetCustomGames(settings.GetCustomGameTitles());
        Func<string, string, string, string> find = (previous, title, path) =>
            CustomGameValidator.FindError(previous, title, path, settings, catalog, null);

        Assert(find(null, " ", second) == "Loc_CustomGameTitleRequired", "An empty title was accepted.");
        Assert(find(null, "alpha game", second) == "Loc_CustomGameDuplicateName" && find(null, "MY GAME", second) == "Loc_CustomGameDuplicateName" &&
               find("My Game", "Alpha Game", first) == "Loc_CustomGameDuplicateName",
            "A title already in the list was accepted.");
        Assert(find(null, "Other", null) == "Loc_CustomGameExecutableRequired" &&
               find(null, "Other", Path.Combine(folder, "Absent.exe")) == "Loc_CustomGameExecutableRequired",
            "A missing executable was accepted.");
        Assert(find(null, "Other", first.ToUpperInvariant()) == "Loc_CustomGameDuplicateExecutable" &&
               find(null, "Other", known) == "Loc_CustomGameDuplicateExecutable",
            "The executable of another game was accepted.");
        Assert(find(null, "Other", launcher) == "Loc_CustomGameExecutableRefused", "A launcher was accepted as a game.");
        Assert(find(null, "Other", second) == null && find("My Game", "My Game", second) == null && find("My Game", "Renamed", first) == null,
            "A valid custom game was refused.");
        File.Delete(first);
        Assert(find("My Game", "Renamed", first) == null, "A custom game on a disconnected drive cannot be renamed.");
    }

    private static void TestCustomGameLocalization()
    {
        var keys = new[]
        {
            "Loc_AddCustomGame", "Loc_CustomGameEdit", "Loc_CustomGameHint", "Loc_CustomGameTitleLabel",
            "Loc_CustomGameExecutableLabel", "Loc_CustomGameNoExecutable", "Loc_CustomGameSave", "Loc_CustomGameDeleteConfirm",
            "Loc_CustomGameTitleRequired", "Loc_CustomGameExecutableRequired", "Loc_CustomGameExecutableRefused",
            "Loc_CustomGameDuplicateName", "Loc_CustomGameDuplicateExecutable", "Loc_BadgeCustomGame", "Loc_TabMyGames"
        };
        var serializer = new System.Web.Script.Serialization.JavaScriptSerializer { MaxJsonLength = int.MaxValue };
        Func<string, Dictionary<string, object>> read = language => serializer.Deserialize<Dictionary<string, object>>(
            File.ReadAllText(FindRepositoryFile(@"ApexSenseBridgeTray\Resources\Languages\" + language + ".json"), Encoding.UTF8));
        var english = read("en");
        foreach (var language in new[] { "en", "es", "fr", "ja", "ko", "pt", "ru", "vi", "zh" })
        {
            var entries = read(language);
            foreach (var key in keys)
            {
                object value;
                Assert(entries.TryGetValue(key, out value) && !string.IsNullOrWhiteSpace(value as string), language + " has no " + key + ".");
                Assert(language == "en" || (string)value != (string)english[key], language + " reuses the English text of " + key + ".");
            }
        }
    }

    private static void TestApex6Rate2kHzSetting()
    {
        const string prefix = "bridge-triggers --touchpad-profile none --trigger-strength 100 --vibration-strength 100 " +
                              "--apex4-gyro-strength 100 --apex4-gyro-yaw-strength 100";
        Assert(BridgeArguments.Build("none", true, 12, false, 0) == prefix + " --rumble --haptic-threshold 12",
            "The existing rumble arguments changed.");
        Assert(BridgeArguments.Build("none", true, 12, false, 0, apex6Rate2k: true) ==
               BridgeArguments.Build("none", true, 12, false, 0),
            "The 2 kHz rate is not the default of the launch arguments.");
        Assert(BridgeArguments.Build("none", true, 12, false, 0, apex6Rate2k: false) ==
               prefix + " --rumble --haptic-threshold 12 --apex6-rate 1000",
            "The 1 kHz rate did not follow the rumble arguments.");
        Assert(BridgeArguments.Build("none", false, 12, false, 0, apex6Rate2k: false) ==
               prefix + " --apex6-rate 1000",
            "The 1 kHz rate depended on the rumble switch.");
        Assert(BridgeArguments.Build("Spider-Man-2", true, 12, true, 3, 100, 100, 100, 100, false, 40, false) ==
               "bridge-triggers --touchpad-profile spider-man-2 --trigger-strength 100 --vibration-strength 100 " +
               "--apex4-gyro-strength 100 --apex4-gyro-yaw-strength 100 --rumble --haptic-threshold 12 " +
               "--apex6-rate 1000 --sync-lightbar --lightbar-brightness 40 --no-zone-emulation --apex-profile 3",
            "The 1 kHz rate moved relative to the other optional arguments.");
        Assert(BridgeArguments.Build("Spider-Man-2", true, 12, true, 3, 100, 100, 100, 100, false, 40, true) ==
               "bridge-triggers --touchpad-profile spider-man-2 --trigger-strength 100 --vibration-strength 100 " +
               "--apex4-gyro-strength 100 --apex4-gyro-yaw-strength 100 --rumble --haptic-threshold 12 " +
               "--sync-lightbar --lightbar-brightness 40 --no-zone-emulation --apex-profile 3",
            "Existing optional arguments changed when the 2 kHz rate is on.");

        var serializer = new System.Web.Script.Serialization.JavaScriptSerializer();
        var settings = new TraySettings { AudioHapticsEnabled = false };
        Assert(settings.Apex6Rate2kHz, "The 2 kHz rate is not enabled by default.");
        Assert(serializer.Deserialize<TraySettings>("{\"AutoDetectGames\":true}").Apex6Rate2kHz &&
               serializer.Deserialize<TraySettings>("{\"ZoneEmulation\":false}").Apex6Rate2kHz &&
               serializer.Deserialize<TraySettings>("{}").Apex6Rate2kHz,
            "A legacy settings file disabled the 2 kHz rate.");
        Assert(serializer.Serialize(settings).Contains("\"Apex6Rate2kHz\":true"),
            "The 2 kHz rate is not part of the persisted settings.");
        settings.Apex6Rate2kHz = false;
        var restored = serializer.Deserialize<TraySettings>(serializer.Serialize(settings));
        Assert(!restored.Apex6Rate2kHz, "The disabled 2 kHz rate did not survive serialization.");
        Assert(restored.ZoneEmulation && restored.EnableRumble && restored.AutoDetectGames,
            "Disabling the 2 kHz rate disturbed other settings.");
        Assert(new TraySettings().Apex6Rate2kHz, "Default settings disabled the 2 kHz rate.");
        Assert(!serializer.Deserialize<TraySettings>("{\"Apex6Rate2kHz\":false}").Apex6Rate2kHz,
            "A persisted disabled 2 kHz rate was ignored.");

        var builder = typeof(EngineSessionManager).GetMethod("BuildArguments", BindingFlags.Static | BindingFlags.NonPublic);
        var disabled = (string)builder.Invoke(null, new object[] { "standard", settings, 2, "Alpha" });
        Assert(disabled.Contains(" --rumble") == false && disabled.Contains(" --apex6-rate 1000 --apex-profile 2") &&
               disabled.IndexOf("--apex6-rate 1000", StringComparison.Ordinal) <
               disabled.IndexOf("--controller-calibration", StringComparison.Ordinal),
            "The session launch did not pass the disabled 2 kHz rate.");
        settings.Apex6Rate2kHz = true;
        var enabled = (string)builder.Invoke(null, new object[] { "standard", settings, 2, "Alpha" });
        Assert(!enabled.Contains("--apex6-rate"), "The session launch passed an explicit rate for the default 2 kHz.");
        var withoutSettings = (string)builder.Invoke(null, new object[] { "standard", null, 2, "Alpha" });
        Assert(!withoutSettings.Contains("--apex6-rate"), "A session without settings passed a rate.");
        Assert(disabled.Replace(" --apex6-rate 1000", string.Empty) == enabled,
            "Only the rate may differ between enabled and disabled session launches.");
    }

    private static void TestGamePadSettings()
    {
        var serializer = new System.Web.Script.Serialization.JavaScriptSerializer();
        var settings = serializer.Deserialize<TraySettings>("{\"AutoDetectGames\":true}");
        Assert(!settings.UsesXboxPad("Alpha") && !settings.UsesXboxPad(null), "A game used the Xbox controller by default.");
        var alphaKey = CloudGameListService.Normalize("Alpha Game");
        settings.SetGameXboxPad(alphaKey, "Alpha Game", true);
        Assert(!settings.UsesXboxPad("Alpha Game"), "A game that the user did not add used the Xbox controller.");
        Assert(settings.SaveCustomGame(null, "Alpha Game", @"C:\Games\Alpha\alpha.exe"), "The game was not added.");
        settings.SetGameXboxPad(alphaKey, "Alpha Game", true);
        Assert(settings.UsesXboxPad(alphaKey) && settings.UsesXboxPad(" ALPHA game ") && !settings.UsesXboxPad("Beta") &&
            settings.XboxPadGames.Count == 2, "The Xbox choice did not apply to its game only.");
        var restored = serializer.Deserialize<TraySettings>(serializer.Serialize(settings));
        Assert(restored.UsesXboxPad("Alpha Game"), "The Xbox choice was not saved.");
        restored.IsCertifiedGame = name => true;
        Assert(!restored.UsesXboxPad("Alpha Game"), "An added game that became certified kept the Xbox controller.");
        restored.IsCertifiedGame = name => false;
        Assert(restored.UsesXboxPad("Alpha Game"), "The Xbox choice was lost for an added game.");
        restored.SetGameXboxPad(alphaKey, "Alpha Game", false);
        Assert(!restored.UsesXboxPad("Alpha Game") && restored.XboxPadGames.Count == 0, "The Xbox choice could not be removed.");

        var custom = new TraySettings();
        const string path = @"C:\Games\Mine\mine.exe";
        Assert(custom.SaveCustomGame(null, "Mine", path), "The custom game was not saved.");
        var key = CloudGameListService.Normalize("Mine");
        custom.SetGameXboxPad(key, "Mine", true);
        custom.SetGameAudioHaptics(key, "Mine", false);
        Assert(custom.SaveCustomGame("Mine", "Mine Two", path), "The custom game was not renamed.");
        Assert(custom.UsesXboxPad("Mine Two") && !custom.UsesXboxPad("Mine") &&
            custom.GetGameAudioHaptics("Mine Two") == false && !custom.GetGameAudioHaptics("Mine").HasValue,
            "Renaming a game lost its controller or sound choice.");
        Assert(custom.RemoveCustomGame("Mine Two") && custom.XboxPadGames.Count == 0 && custom.AudioHapticsGames.Count == 0,
            "Removing a game kept its choices.");
    }

    private static void TestGamePadSwitch()
    {
        const string target = @"\\?\hid#vid_37d7&pid_2401&mi_02#8&cccc&0&0002#{4d1e55b2}";
        var executable = Assembly.GetExecutingAssembly().Location;
        var manager = new EngineSessionManager(() => executable, "Local\\ASB.PadTest." + Guid.NewGuid().ToString("N"), () => false);
        var settings = new TraySettings();
        var starts = new List<string>();
        manager.LogMessage += message =>
        {
            if (message.StartsWith("Starting bridge", StringComparison.Ordinal)) lock (starts) starts.Add(message);
        };
        Func<bool> lastIsXbox = () => { lock (starts) return starts[starts.Count - 1].Contains(" --virtual-pad xbox"); };
        string error;
        Assert(settings.SaveCustomGame(null, "Alpha", @"C:\Games\Alpha\alpha.exe"), "The game was not added.");
        settings.SetGameXboxPad("alpha", "Alpha", true);
        try
        {
            Assert(!manager.FollowGamePad("Alpha", settings), "The controller changed without a running bridge.");
            Assert(manager.StartSession("Alpha", "standard", settings, 2, out error) && lastIsXbox() && manager.UsesXboxPad,
                "A game set to Xbox did not start with that controller: " + error);
            manager.StopSession("Next");

            Assert(manager.StartSession("Manual", "standard", settings, 2, out error) && !lastIsXbox() && !manager.UsesXboxPad,
                "The default session did not use the DualSense: " + error);
            Assert(!manager.FollowGamePad("Alpha", settings), "The bridge restarted without a known controller.");
            Assert(manager.SwitchController(target, settings, out error) && !lastIsXbox(), "The bridge did not move: " + error);
            Assert(!manager.FollowGamePad("Beta", settings) && !manager.FollowGamePad(null, settings) && starts.Count == 3,
                "The bridge restarted for a game that keeps the DualSense.");
            Assert(manager.FollowGamePad("Alpha", settings) && lastIsXbox() && manager.UsesXboxPad && starts.Count == 4 &&
                   manager.ActiveControllerKey == target && manager.ActiveGameTitle == "Manual" &&
                   manager.ActiveProfile == "standard / APEX 2" && !manager.AutomaticActivationBlocked,
                "The running game did not get its Xbox controller, or the session was lost.");
            Assert(!manager.FollowGamePad("Alpha", settings) && starts.Count == 4, "The bridge restarted twice for one game.");
            Assert(manager.SwitchController(target, settings, out error) && lastIsXbox(),
                "Changing the physical controller lost the Xbox choice: " + error);
            settings.SetGameXboxPad("alpha", "Alpha", false);
            Assert(manager.FollowGamePad("Alpha", settings) && !lastIsXbox(), "The choice changed in the game was not applied.");
            settings.SetGameXboxPad("alpha", "Alpha", true);
            Assert(manager.FollowGamePad("Alpha", settings) && lastIsXbox(), "The Xbox controller did not come back.");
            Assert(manager.FollowGamePad(null, settings) && !lastIsXbox() && !manager.UsesXboxPad,
                "The DualSense did not come back after the game.");
        }
        finally
        {
            manager.StopSession("Pad test finished");
            manager.Dispose();
        }
    }

    private static void TestDualBridgeSettings()
    {
        var serializer = new System.Web.Script.Serialization.JavaScriptSerializer();
        var settings = serializer.Deserialize<TraySettings>("{\"AutoDetectGames\":true}");
        Assert(settings.DualBridgeEnabled && settings.DualRumbleMirrorEnabled,
            "Older settings did not get the dual bridge defaults.");
        var builder = typeof(EngineSessionManager).GetMethod("BuildArguments", BindingFlags.Static | BindingFlags.NonPublic);
        Func<TraySettings, string> build = value => (string)builder.Invoke(null, new object[] { "standard", value, 2, "Alpha" });
        var dual = build(settings);
        Assert(dual.StartsWith("bridge-dual --touchpad-profile ", StringComparison.Ordinal) && !dual.Contains("--no-rumble-mirror"),
            "The dual bridge is not used by default.");
        settings.DualRumbleMirrorEnabled = false;
        Assert(build(settings).Contains(" --no-rumble-mirror"), "The disabled shared vibration was not passed.");
        settings.DualBridgeEnabled = false;
        var single = build(settings);
        Assert(single.StartsWith("bridge-triggers ", StringComparison.Ordinal) && !single.Contains("--no-rumble-mirror") &&
               "bridge-dual" + single.Substring("bridge-triggers".Length) == dual,
            "The dual bridge changed more than the engine command.");
        Assert(!serializer.Deserialize<TraySettings>(serializer.Serialize(settings)).DualBridgeEnabled,
            "The disabled dual bridge did not survive serialization.");
        Assert(build(null).StartsWith("bridge-triggers ", StringComparison.Ordinal), "A session without settings used the dual bridge.");
    }

    private static void TestAudioHapticsSettings()
    {
        var serializer = new System.Web.Script.Serialization.JavaScriptSerializer();
        var settings = serializer.Deserialize<TraySettings>("{\"AutoDetectGames\":true}");
        Assert(settings.AudioHapticsEnabled && settings.AudioHapticsStrengthPercent == 100 &&
            settings.AudioHapticsDelayMs == 104 && settings.AudioHapticsHoovesPercent == 80 &&
            settings.AudioHapticsKeepGameVibration, "Older settings did not get the sound haptics defaults.");
        var catalog = CreateGameList("{\"games\":[{\"title\":\"Listed Adventure\",\"normalized\":\"listedadventure\",\"profile\":\"standard\"}]}");
        catalog.SetCustomGames(new[] { "Listed Adventure Mod" });
        settings.IsSupportedGame = catalog.IsSupportedGame;
        Assert(!settings.IsAudioHapticsEnabled("listedadventure") && !settings.IsAudioHapticsEnabled("Listed Adventure") &&
            settings.IsAudioHapticsEnabled("Unlisted Game") && settings.IsAudioHapticsEnabled("Listed Adventure Mod") &&
            settings.IsAudioHapticsEnabled(null), "Sound haptics are not on by default for unsupported games only.");
        settings.SetGameAudioHaptics("listedadventure", "Listed Adventure", true);
        Assert(settings.IsAudioHapticsEnabled("Listed Adventure") && !settings.IsAudioHapticsDefault("Listed Adventure"),
            "A supported game could not be turned on by hand.");
        Assert(!serializer.Serialize(settings).Contains("IsSupportedGame"), "The game list lookup was saved with the settings.");
        settings.AudioHapticsEnabled = false;
        Assert(settings.IsAudioHapticsEnabled("Listed Adventure") && !settings.IsAudioHapticsEnabled("Unlisted Game"),
            "The main switch did not turn unsupported games off, or removed a choice made for a game.");
        settings.SetGameAudioHaptics("listedadventure", "Listed Adventure", null);
        var builder = typeof(EngineSessionManager).GetMethod("BuildArguments", BindingFlags.Static | BindingFlags.NonPublic);
        Func<TraySettings, string, string> launch = (value, game) =>
            (string)builder.Invoke(null, new object[] { "standard", value, 0, game });
        Assert(!launch(settings, "Alpha").Contains("--audio-haptics") && !launch(null, "Alpha").Contains("--audio-haptics"),
            "A session asked for sound haptics while they are off.");

        settings.SetGameAudioHaptics("alpha", "Alpha", true);
        Assert(settings.IsAudioHapticsEnabled("ALPHA") && settings.IsAudioHapticsEnabled("Alpha") &&
            !settings.IsAudioHapticsEnabled("Beta") && !settings.IsAudioHapticsEnabled(null),
            "The per-game choice did not apply to its game only.");
        Assert(launch(settings, "Alpha").Contains(
                " --audio-haptics --audio-haptics-strength 100 --audio-haptics-delay 104 --audio-haptics-hooves 80") &&
            !launch(settings, "Alpha").Contains("--audio-haptics-replace-vibration") &&
            !launch(settings, "Beta").Contains("--audio-haptics"),
            "The session launch did not follow the per-game choice.");
        settings.AudioHapticsEnabled = true;
        settings.AudioHapticsKeepGameVibration = false;
        settings.SetGameAudioHaptics("alpha", "Alpha", false);
        Assert(!launch(settings, "Alpha").Contains("--audio-haptics") &&
            launch(settings, "Beta").Contains("--audio-haptics-replace-vibration"),
            "A game could not be excluded from sound haptics.");
        var restored = serializer.Deserialize<TraySettings>(serializer.Serialize(settings));
        Assert(restored.AudioHapticsEnabled && !restored.AudioHapticsKeepGameVibration &&
            restored.GetGameAudioHaptics("alpha") == false, "The sound haptics settings did not survive serialization.");
        restored.SetGameAudioHaptics("alpha", "Alpha", null);
        Assert(restored.GetGameAudioHaptics("alpha") == null && restored.AudioHapticsGames.Count == 0 &&
            restored.IsAudioHapticsEnabled("alpha"), "Clearing the per-game choice did not restore the default.");
        restored.AudioHapticsStrengthPercent = 900;
        restored.AudioHapticsDelayMs = -5;
        restored.AudioHapticsHoovesPercent = 101;
        restored.NormalizeAudioHaptics();
        Assert(restored.AudioHapticsStrengthPercent == 200 && restored.AudioHapticsDelayMs == 40 &&
            restored.AudioHapticsHoovesPercent == 100, "Out-of-range sound haptics settings were kept.");
    }

    private static void TestAudioHapticsTuning()
    {
        var settings = new TraySettings { AudioHapticsEnabled = true, AudioHapticsDelayMs = 200 };
        settings.SetGameAudioHaptics("alpha", "Alpha", false);
        var change = settings.BuildLiveTuning("Beta", "apex6");
        Assert(change.AudioHaptics == true && change.AudioHapticsDelayMs == 200u && change.AudioHapticsStrengthPercent == 100u &&
            change.AudioHapticsHoovesPercent == 80u && change.AudioHapticsKeepGameVibration == true &&
            change.AudioHapticsProcessId == null, "Live tuning dropped the sound haptics settings.");
        Assert(settings.BuildLiveTuning("Alpha", "apex6").AudioHaptics == false &&
            settings.BuildLiveTuning("Beta", "apex5").AudioHaptics == null,
            "Live tuning ignored the per-game choice, or reached a controller without sound haptics.");

        var token = Guid.NewGuid().ToString("N");
        using (var mapping = System.IO.MemoryMappedFiles.MemoryMappedFile.CreateNew(SessionTuningClient.MappingName(token), 128))
        using (var view = mapping.CreateViewAccessor(0, 128))
        {
            view.Write(0, 0x54425341u);
            view.Write(4, 1u);
            view.Write(88, 0x33Cu);
            for (var offset = 92; offset < 116; offset += 4) view.Write(offset, 0xFFFFFFFFu);
            using (var client = SessionTuningClient.Open(token))
            {
                Assert(client.Submit(new SessionTuningChange { AudioHaptics = true, AudioHapticsProcessId = 4321 }) &&
                    view.ReadUInt32(92) == 1u && view.ReadUInt32(96) == 4321u && view.ReadUInt32(100) == 0xFFFFFFFFu,
                    "The game process did not reach the engine layout.");
                Assert(client.Submit(change) && view.ReadUInt32(96) == 4321u && view.ReadUInt32(100) == 100u &&
                    view.ReadUInt32(104) == 200u && view.ReadUInt32(108) == 80u && view.ReadUInt32(112) == 1u,
                    "A later settings change lost the game process.");
                Assert(client.ReadBatteryState() == 0x33Cu, "The sound haptics settings overwrote the battery level.");
                view.Write(76, 6u);
                view.Write(80, 0x102u);
                view.Write(84, 4321u);
                view.Write(40, 2u);
                var applied = client.ReadApplied();
                Assert(applied.AudioHapticsSupported && applied.AudioHaptics == AudioHapticsState.Listening &&
                    applied.AudioHapticsProcessId == 4321u, "The sound haptics state was not read back.");
                view.Write(80, 0u);
                Assert(!client.ReadApplied().AudioHapticsSupported, "An older engine was reported as supporting sound haptics.");
            }
        }
        var manager = new EngineSessionManager();
        try
        {
            Assert(!manager.SetGameProcess(4321, "Alpha", settings) && manager.ReadLiveState() == null &&
                manager.AudioHapticsGameTitle == null, "Sound haptics were tuned without a session.");
        }
        finally { manager.Dispose(); }
    }

    private static void TestAudioHapticsTest()
    {
        var sound = AudioHapticsTest.BuildSound();
        int frames = AudioHapticsTest.SampleRate * AudioHapticsTest.BeatMilliseconds / 1000;
        int start = AudioHapticsTest.SampleRate * AudioHapticsTest.BeatOffsetMilliseconds / 1000;
        Assert(sound.Length == 44 + frames * 4 && BitConverter.ToInt32(sound, 40) == frames * 4 &&
            BitConverter.ToInt32(sound, 24) == AudioHapticsTest.SampleRate, "The test sound header does not match its content.");
        int peak = 0;
        for (int frame = 0; frame < frames; frame++)
        {
            int sample = Math.Abs((int)BitConverter.ToInt16(sound, 44 + frame * 4));
            if (frame < start || frame > frames - 480) Assert(sample < 40, "The test sound is not silent between two hits.");
            if (frame >= start && frame < start + 480) peak = Math.Max(peak, sample);
        }
        Assert(peak > 16000, "The test hit has no clear attack.");

        var settings = new TraySettings { AudioHapticsDelayMs = 200, AudioHapticsStrengthPercent = 150, Apex6Rate2kHz = false };
        Assert(AudioHapticsTest.BuildValues(settings) == "200 150" &&
            AudioHapticsTest.BuildArguments(settings, 4321, " 1") ==
            "test-audio-haptics 1 --pid 4321 --delay 200 --strength 150 --vibration-strength 100 --apex6-rate 1000",
            "The sound test did not receive the current settings.");
        using (var test = new AudioHapticsTest(null))
        {
            test.Update(settings);
            Assert(!test.Running && test.Poll(settings) == null, "A stopped sound test reported something.");
        }
        var manager = new EngineSessionManager();
        try
        {
            Assert(!manager.BeginAudioHapticsTest(4321, settings), "A sound test started through a missing session.");
            manager.EndAudioHapticsTest(settings);
        }
        finally { manager.Dispose(); }
    }

    private static void TestAudioHapticsTexts()
    {
        var root = Path.GetFullPath(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "..", "..", ".."));
        var directory = Path.Combine(root, "ApexSenseBridgeTray", "Resources", "Languages");
        var serializer = new System.Web.Script.Serialization.JavaScriptSerializer { MaxJsonLength = int.MaxValue };
        var keys = new HashSet<string>();
        Assert(AudioHapticsText.StatusKey(false, true, null) == null, "A disabled feature showed a status.");
        keys.Add(AudioHapticsText.StatusKey(true, false, null));
        keys.Add(AudioHapticsText.StatusKey(true, true, null));
        keys.Add(AudioHapticsText.StatusKey(true, true, new SessionTuningState()));
        foreach (AudioHapticsState state in Enum.GetValues(typeof(AudioHapticsState)))
            keys.Add(AudioHapticsText.StatusKey(true, true, new SessionTuningState { AudioHapticsSupported = true, AudioHaptics = state }));
        Assert(keys.Count == 8, "Two sound haptics states share a message.");
        bool? choice = null;
        for (var step = 0; step < 3; step++)
        {
            keys.Add(AudioHapticsText.GameChoiceKey(choice, step == 0));
            choice = AudioHapticsText.NextGameChoice(choice);
        }
        keys.Add(AudioHapticsText.GameChoiceKey(null, false));
        Assert(choice == null && keys.Count == 12, "The per-game choice does not cycle through its three values.");
        var windowText = File.ReadAllText(Path.Combine(root, "ApexSenseBridgeTray", "GameListWindow.xaml"), Encoding.UTF8) +
            File.ReadAllText(Path.Combine(root, "ApexSenseBridgeTray", "GameListWindow.xaml.cs"), Encoding.UTF8);
        foreach (System.Text.RegularExpressions.Match match in
            System.Text.RegularExpressions.Regex.Matches(windowText, "Loc_AudioHaptics[A-Za-z]+")) keys.Add(match.Value);
        Dictionary<string, object> english = null;
        foreach (var language in new[] { "en", "es", "fr", "ja", "ko", "pt", "ru", "vi", "zh" })
        {
            var entries = serializer.Deserialize<Dictionary<string, object>>(
                File.ReadAllText(Path.Combine(directory, language + ".json"), Encoding.UTF8));
            if (english == null) english = entries;
            foreach (var key in keys)
            {
                object text;
                Assert(entries.TryGetValue(key, out text) && !string.IsNullOrWhiteSpace(text as string), language + " has no " + key + ".");
            }
            Assert(((string)entries["Loc_AudioHapticsIntro"]).Contains("APEX 6 Pro") &&
                ((string)entries["Loc_AudioHapticsMilliseconds"]).Contains("{0}"), language + " lost a product name or a value.");
            Assert(language == "en" || (string)entries["Loc_AudioHapticsIntro"] != (string)english["Loc_AudioHapticsIntro"],
                language + " reuses the English sound haptics text.");
        }
    }

    private static void TestGameAudioProcess()
    {
        var memory = new Dictionary<uint, long> { { 10, 300 }, { 20, 100 } };
        Func<uint, long> read = id => { long value; return memory.TryGetValue(id, out value) ? value : 0; };
        var audio = new GameAudioProcess();
        Assert(audio.Select(new uint[0], read) == 0 && audio.Select(new uint[] { 0, 99 }, read) == 0,
            "A missing process was selected.");
        Assert(audio.Select(new uint[] { 10, 20 }, read) == 10, "The launcher was preferred to the game.");
        memory[20] = 500;
        Assert(audio.Select(new uint[] { 10, 20 }, read) == 10, "The selection flickers between similar processes.");
        memory[20] = 4000;
        Assert(audio.Select(new uint[] { 10, 20 }, read) == 20, "The game was not preferred once it grew.");
        memory.Remove(20);
        Assert(audio.Select(new uint[] { 10, 20 }, read) == 10, "The selection stayed on a closed process.");

        string game;
        audio.ObserveForcedBridgeGame(10, "Alpha");
        audio.ObserveForcedBridgeGame(0, "Beta");
        Assert(audio.SelectForcedBridgeGame(read, out game) == 10 && game == "Alpha", "A game was not followed with a forced bridge.");
        memory.Clear();
        Assert(audio.SelectForcedBridgeGame(read, out game) == 0 && game == null, "A closed game was still followed.");

        var catalog = CreateGameList("{\"games\":[{\"title\":\"Alpha Game\",\"normalized\":\"alphagame\",\"profile\":\"standard\",\"adaptiveTriggers\":true}]}");
        var settings = new TraySettings { ForcedProfile = "standard" };
        settings.SetGameExecutable("alphagame", @"C:\Fake\Alpha.exe");
        var manager = new EngineSessionManager(() => null, "Local\\ASB.AudioTest." + Guid.NewGuid().ToString("N"), () => false);
        using (var monitor = new ProcessMonitorService(catalog, manager, null, settings, false))
        {
            try
            {
                monitor.processMemorySource = id => id == 1001u || id == 1002u ? 1000 : 0;
                var flags = BindingFlags.Instance | BindingFlags.NonPublic;
                var check = typeof(ProcessMonitorService).GetMethod("CheckCandidateProcess", flags);
                Assert(monitor.SelectGameAudioProcess(out game) == 0 && game == null, "A game was followed before it started.");
                check.Invoke(monitor, new object[] { 1001u, "Alpha.exe", @"C:\Fake\Alpha.exe", 0L, null, "test", true });
                Assert(monitor.SelectGameAudioProcess(out game) == 1001u && game == "Alpha Game",
                    "A detected game was not followed while the bridge is forced on.");
                monitor.processMemorySource = id => id == 2001u ? 1000 : 0;
                monitor.installedGames = new InstalledGameDetector(path => path == @"C:\Fake\Emulator.exe", null, path => false, id => false);
                check.Invoke(monitor, new object[] { 2001u, "Browser.exe", @"C:\Fake\Browser.exe", 0L, null, "foreground", true });
                check.Invoke(monitor, new object[] { 2001u, "Emulator.exe", @"C:\Fake\Emulator.exe", 0L, null, "poll", true });
                check.Invoke(monitor, new object[] { 2001u, "Emulator.exe", @"C:\Fake\Emulator.exe", 0L, null, "foreground", false });
                Assert(monitor.SelectGameAudioProcess(out game) == 0 && game == null,
                    "Another program, a background game or a game without a forced bridge was followed.");
                check.Invoke(monitor, new object[] { 2001u, "Emulator.exe", @"C:\Fake\Emulator.exe", 0L, null, "foreground", true });
                Assert(monitor.SelectGameAudioProcess(out game) == 2001u && game == "Emulator" && settings.IsAudioHapticsEnabled(game),
                    "An unlisted game in front was not followed.");
                monitor.processMemorySource = id => id == 1001u || id == 1002u ? 1000 : 0;
                settings.ForcedProfile = "none";
                Assert(monitor.SelectGameAudioProcess(out game) == 0 && game == null, "A game stayed followed after leaving the forced bridge.");
                var tracker = (GameProcessSessionTracker)typeof(ProcessMonitorService).GetField("processSession", flags).GetValue(monitor);
                tracker.Start(new SupportedGame { Title = "Alpha Game", Normalized = "alphagame" }, 1002, @"C:\Fake\Alpha.exe");
                Assert(monitor.SelectGameAudioProcess(out game) == 1002u && game == "Alpha Game", "The detected game was not followed.");
            }
            finally { manager.Dispose(); }
        }
    }

    private static void TestInstalledGameDetector()
    {
        var now = new DateTime(2026, 1, 1, 0, 0, 0, DateTimeKind.Utc);
        int lookups = 0;
        bool known = false;
        string file = null;
        uint screen = 0;
        int screens = 0;
        var detector = new InstalledGameDetector(path => { lookups++; return known; }, () => now, path => path == file, id => { screens++; return screen == id; });
        string title;
        Assert(detector.TryGetTitle(@"D:\Lib\steamapps\common\Some Game\bin\x64\game.exe", 7, out title) && title == "Some Game" &&
            detector.TryGetTitle(@"C:\XboxGames\Other Game\Content\game.exe", 7, out title) && title == "Other Game" && lookups == 0,
            "A game in a store folder was not recognized.");
        Assert(!detector.TryGetTitle(@"C:\Program Files (x86)\Epic Games\Launcher\Portal\tool.exe", 7, out title) &&
            !detector.TryGetTitle(@"C:\steamapps\common\wallpaper_engine\ui.exe", 7, out title) && lookups == 0,
            "A store tool was taken for a game.");
        Assert(!detector.TryGetTitle(null, 7, out title) && !detector.TryGetTitle("game.exe", 7, out title) && lookups == 0,
            "A program without a path was taken for a game.");
        Assert(!detector.TryGetTitle(@"C:\Tools\emulator.exe", 7, out title) && lookups == 1, "An ordinary program was taken for a game.");
        known = true;
        Assert(!detector.TryGetTitle(@"C:\Tools\emulator.exe", 7, out title) && lookups == 1, "A rejected program was looked up again at once.");
        now = now.AddSeconds(11);
        Assert(detector.TryGetTitle(@"C:\Tools\emulator.exe", 7, out title) && title == "emulator" && lookups == 2,
            "A game registered by Windows after its start was not recognized.");
        known = false;
        file = @"C:\Portable\SDL3.dll";
        Assert(detector.TryGetTitle(@"C:\Portable\port.exe", 7, out title) && title == "port", "A game next to its game libraries was not recognized.");
        screen = 8;
        Assert(!detector.TryGetTitle(@"C:\Tools\first.exe", 7, out title) && detector.TryGetTitle(@"C:\Tools\second.exe", 8, out title),
            "Only the full screen program should have been recognized.");
        screens = 0;
        Assert(!detector.TryGetTitle(@"C:\Tools\VLC.exe", 8, out title) && screens == 0, "A video player was taken for a game.");
        var monitor = new NativeMethods.WindowBounds { Right = 1920, Bottom = 1080 };
        Assert(NativeMethods.Covers(new NativeMethods.WindowBounds { Right = 1920, Bottom = 1080 }, monitor) &&
            !NativeMethods.Covers(new NativeMethods.WindowBounds { Right = 1920, Bottom = 1040 }, monitor),
            "A window above the taskbar was taken for a full screen one.");
        Assert(NativeMethods.IsBrowserWindow("Chrome_WidgetWin_1") && NativeMethods.IsBrowserWindow("MozillaWindowClass") &&
            !NativeMethods.IsBrowserWindow("Longshot"), "A browser was not told apart from a game.");
    }

    private static void TestStickTouchpadSettings()
    {
        var serializer = new System.Web.Script.Serialization.JavaScriptSerializer();
        var settings = serializer.Deserialize<TraySettings>("{}");
        Assert(settings.StickTouchpadMode == "off" && settings.StickTouchpadButton == "FN",
            "The stick touchpad is not off with the FN button by default.");
        Assert(TraySettings.NormalizeChoice("RIGHT", TraySettings.StickTouchpadModes) == "right" &&
               TraySettings.NormalizeChoice("junk --stop", TraySettings.StickTouchpadModes) == "off" &&
               TraySettings.NormalizeChoice(null, TraySettings.StickTouchpadButtons) == "FN",
            "Stick touchpad choices are not normalized correctly.");
        Assert(TraySettings.NormalizeChoice("TURBO", TraySettings.StickTouchpadButtonsFor("apex5")) == "FN" &&
               TraySettings.NormalizeChoice("TURBO", TraySettings.StickTouchpadButtonsFor("apex6")) == "TURBO",
            "The APEX 5 offers TURBO, which it cannot hold.");
        Assert(!BridgeArguments.Build("none", true, 12, false, 0, stickTouchpadMode: "off", stickTouchpadButton: "FN")
                   .Contains("--touchpad-stick"), "A disabled stick touchpad still reached the engine.");
        Assert(BridgeArguments.Build("none", true, 12, false, 0, stickTouchpadMode: "right", stickTouchpadButton: "LM")
                   .Contains("--touchpad-stick-mode right --touchpad-stick-buttons LM"),
            "The stick touchpad settings did not reach the engine.");
    }

    private static void TestAudioRoutingSettings()
    {
        const string outputId = "{0.0.0.00000000}.{aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee}";
        const string microphoneId = "{0.0.1.00000000}.{11111111-2222-3333-4444-555555555555}";
        var serializer = new System.Web.Script.Serialization.JavaScriptSerializer();
        var settings = new TraySettings();
        Assert(!settings.SpeakerAudioRoutingEnabled && settings.SpeakerAudioOutputDeviceId == string.Empty &&
               settings.SpeakerAudioGainPercent == 100 && !settings.MicrophoneAudioRoutingEnabled &&
               settings.MicrophoneAudioDeviceId == string.Empty,
            "The audio routing defaults changed.");
        Assert(!BridgeArguments.Build("none", true, 12, false, 0).Contains("--audio-routing") &&
               !BridgeArguments.Build("none", true, 12, false, 0).Contains("--microphone-routing"),
            "Default arguments enabled audio routing.");

        var arguments = BridgeArguments.Build(
            "none", true, 12, false, 0, speakerAudioRouting: true,
            speakerAudioOutputDeviceId: outputId, speakerAudioGainPercent: 175,
            microphoneAudioRouting: true, microphoneAudioDeviceId: microphoneId);
        Assert(arguments.Contains("--audio-routing --audio-output " + outputId + " --audio-gain 175") &&
               arguments.Contains("--microphone-routing --microphone-device " + microphoneId),
            "Audio routing settings did not reach the engine arguments.");
        var defaultOutput = BridgeArguments.Build(
            "none", true, 12, false, 0, speakerAudioRouting: true, speakerAudioGainPercent: 50);
        Assert(defaultOutput.Contains("--audio-routing --audio-gain 50") &&
               !defaultOutput.Contains("--audio-output"),
            "Following the Windows default output added a concrete endpoint.");
        var defaultMicrophone = BridgeArguments.Build(
            "none", true, 12, false, 0, microphoneAudioRouting: true);
        Assert(defaultMicrophone.Contains("--microphone-routing") &&
               !defaultMicrophone.Contains("--microphone-device"),
            "Following the Windows default microphone added a concrete endpoint.");
        Assert(BridgeArguments.Build(
                   "none", true, 12, false, 0, speakerAudioRouting: true,
                   speakerAudioGainPercent: 999).Contains("--audio-gain 200"),
            "Audio gain was not bounded.");
        Assert(!BridgeArguments.Build(
                    "none", true, 12, false, 0, speakerAudioRouting: true,
                    speakerAudioOutputDeviceId: "bad endpoint id").Contains("--audio-output") &&
               !BridgeArguments.Build(
                    "none", true, 12, false, 0, microphoneAudioRouting: true,
                    microphoneAudioDeviceId: "bad\"endpoint").Contains("--microphone-device"),
            "An unsafe endpoint id reached the engine arguments.");

        settings.SpeakerAudioRoutingEnabled = true;
        settings.SpeakerAudioOutputDeviceId = outputId;
        settings.SpeakerAudioGainPercent = 175;
        settings.MicrophoneAudioRoutingEnabled = true;
        settings.MicrophoneAudioDeviceId = microphoneId;
        var restored = serializer.Deserialize<TraySettings>(serializer.Serialize(settings));
        Assert(restored.SpeakerAudioRoutingEnabled && restored.SpeakerAudioOutputDeviceId == outputId &&
               restored.SpeakerAudioGainPercent == 175 && restored.MicrophoneAudioRoutingEnabled &&
               restored.MicrophoneAudioDeviceId == microphoneId,
            "Audio routing settings did not survive serialization.");
        var legacy = serializer.Deserialize<TraySettings>("{\"AutoDetectGames\":true}");
        Assert(!legacy.SpeakerAudioRoutingEnabled && !legacy.MicrophoneAudioRoutingEnabled &&
               legacy.SpeakerAudioGainPercent == 100 &&
               legacy.SpeakerAudioOutputDeviceId == string.Empty &&
               legacy.MicrophoneAudioDeviceId == string.Empty,
            "Legacy settings changed the audio routing defaults.");

        var builder = typeof(EngineSessionManager).GetMethod("BuildArguments", BindingFlags.Static | BindingFlags.NonPublic);
        var launch = (string)builder.Invoke(null, new object[] { "standard", settings, 2, "Alpha" });
        Assert(launch.Contains("--audio-routing --audio-output " + outputId + " --audio-gain 175") &&
               launch.Contains("--microphone-routing --microphone-device " + microphoneId),
            "The Tray session launch dropped the audio routing settings.");

        var snapshot = AudioDeviceService.Parse(
            "{\"playback\":[{\"id\":\"p1\",\"name\":\"Speakers\",\"is_default\":true}," +
            "{\"id\":\"p2\",\"name\":\"Headset\",\"is_default\":false}]," +
            "\"recording\":[{\"id\":\"m1\",\"name\":\"Microphone\",\"is_default\":true}]}");
        Assert(snapshot.Error == null && snapshot.Playback.Count == 2 && snapshot.Recording.Count == 1 &&
               snapshot.Playback[0].IsDefault && snapshot.Playback[1].Name == "Headset" &&
               snapshot.Recording[0].Id == "m1",
            "The audio device listing was not parsed.");
        var malformed = AudioDeviceService.Parse("not json");
        Assert(!string.IsNullOrEmpty(malformed.Error),
            "Malformed audio device JSON was accepted.");
    }

    private static void TestApex6Rate2kHzLocalization()
    {
        var root = Path.GetFullPath(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "..", "..", ".."));
        var directory = Path.Combine(root, "ApexSenseBridgeTray", "Resources", "Languages");
        var serializer = new System.Web.Script.Serialization.JavaScriptSerializer { MaxJsonLength = int.MaxValue };
        var english = serializer.Deserialize<Dictionary<string, object>>(File.ReadAllText(Path.Combine(directory, "en.json"), Encoding.UTF8));
        Assert((string)english["Loc_Apex6Rate2kHz"] == "2 kHz grip haptics (experimental)",
            "The English 2 kHz title changed.");
        Assert(((string)english["Loc_Apex6Rate2kHzHint"]).StartsWith("Sends APEX 6 Pro grip haptics at 2000 samples per second instead of 1000.", StringComparison.Ordinal),
            "The English 2 kHz description changed.");
        foreach (var language in new[] { "en", "es", "fr", "ja", "ko", "pt", "ru", "vi", "zh" })
        {
            var entries = serializer.Deserialize<Dictionary<string, object>>(
                File.ReadAllText(Path.Combine(directory, language + ".json"), Encoding.UTF8));
            object titleValue, hintValue;
            Assert(entries.TryGetValue("Loc_Apex6Rate2kHz", out titleValue) && !string.IsNullOrWhiteSpace(titleValue as string),
                language + " has no 2 kHz title.");
            Assert(entries.TryGetValue("Loc_Apex6Rate2kHzHint", out hintValue) && !string.IsNullOrWhiteSpace(hintValue as string),
                language + " has no 2 kHz description.");
            var title = (string)titleValue;
            var hint = (string)hintValue;
            Assert(title.Contains("2 kHz"), language + " translated the 2 kHz unit in the title.");
            Assert(hint.Contains("APEX 6 Pro") && hint.Contains("libVIIPER"),
                language + " translated a product name in the 2 kHz description.");
            Assert(language == "en" || (title != (string)english["Loc_Apex6Rate2kHz"] && hint != (string)english["Loc_Apex6Rate2kHzHint"]),
                language + " reuses the English 2 kHz text.");
            Assert(!hint.Contains("\n") && !hint.Contains("\r"), language + " has a multi-line 2 kHz description.");
        }
        var window = File.ReadAllText(Path.Combine(root, "ApexSenseBridgeTray", "GameListWindow.xaml"), Encoding.UTF8);
        Assert(window.Contains("{DynamicResource Loc_Apex6Rate2kHz}") && window.Contains("{DynamicResource Loc_Apex6Rate2kHzHint}"),
            "The settings window does not use the 2 kHz texts.");
    }

    private static void TestReportRelayClient()
    {
        var probe = new System.Net.Sockets.TcpListener(System.Net.IPAddress.Loopback, 0);
        probe.Start();
        int port = ((System.Net.IPEndPoint)probe.LocalEndpoint).Port;
        probe.Stop();
        string endpoint = "http://localhost:" + port + "/v1/report";

        string bigImage = Path.Combine(Path.GetTempPath(), "asb-relay-big-" + Guid.NewGuid().ToString("N") + ".png");
        string smallImage = Path.Combine(Path.GetTempPath(), "asb-relay-shot-" + Guid.NewGuid().ToString("N") + ".png");
        File.WriteAllBytes(bigImage, new byte[9 * 1024 * 1024]);
        File.WriteAllBytes(smallImage, new byte[] { 0x89, 0x50, 0x4e, 0x47, 1, 2, 3, 4 });

        var listener = new System.Net.HttpListener();
        listener.Prefixes.Add("http://localhost:" + port + "/");
        listener.Start();
        string clientHeader = null;
        string firstBody = null;
        var server = System.Threading.Tasks.Task.Run(() =>
        {
            for (int i = 0; i < 2; i++)
            {
                var context = listener.GetContext();
                string body;
                using (var reader = new StreamReader(context.Request.InputStream, Encoding.UTF8))
                    body = reader.ReadToEnd();
                if (i == 0) { clientHeader = context.Request.Headers["X-ASB-Client"]; firstBody = body; }
                byte[] payload = Encoding.UTF8.GetBytes(i == 0
                    ? "{\"ok\":true,\"number\":7,\"url\":\"https://github.com/ReynArts/ApexSenseBridge/issues/7\"}"
                    : "{\"ok\":false,\"error\":\"rate_limited\"}");
                context.Response.StatusCode = i == 0 ? 200 : 429;
                context.Response.ContentType = "application/json";
                context.Response.OutputStream.Write(payload, 0, payload.Length);
                context.Response.Close();
            }
        });

        try
        {
            var sent = ReportRelayClient.Send(endpoint, "feature", "Per-game profiles", "A profile per game.",
                null, null, "ASB-TEST", null, new[] { smallImage, bigImage });
            Assert(sent.Success && sent.Url == "https://github.com/ReynArts/ApexSenseBridge/issues/7",
                "The relay answer was not turned into an issue address: " + sent.Error);
            Assert(sent.SkippedAttachments, "An image over the relay limit was not reported as skipped.");
            Assert(clientHeader != null && clientHeader.StartsWith("tray/", StringComparison.Ordinal),
                "The relay request did not identify the Tray.");
            Assert(firstBody.Contains("name=category") && firstBody.Contains("feature") &&
                   firstBody.Contains("Per-game profiles") && firstBody.Contains("name=screenshots"),
                "The relay request lost its report fields.");
            Assert(!firstBody.Contains(Path.GetFileName(bigImage)), "An image over the relay limit was uploaded.");

            var refused = ReportRelayClient.Send(endpoint, "bug", "Title", "Text", null, null, "ASB-TEST", null, null);
            Assert(!refused.Success && refused.Error == "rate_limited", "A refused report was reported as sent.");
            server.Wait(5000);
        }
        finally
        {
            listener.Close();
            File.Delete(bigImage);
            File.Delete(smallImage);
        }

        var unreachable = ReportRelayClient.Send(endpoint, "bug", "Title", "Text", null, null, "ASB-TEST", null, null);
        Assert(!unreachable.Success && !string.IsNullOrEmpty(unreachable.Error),
            "An unreachable relay was reported as sent.");
    }

    private static void TestControllerCalibrations()
    {
        var serializer = new System.Web.Script.Serialization.JavaScriptSerializer();
        var settings = serializer.Deserialize<TraySettings>(
            "{\"TriggerStrengthPercent\":35,\"VibrationStrengthPercent\":60,\"HapticThresholdPercent\":24," +
            "\"EnableRumble\":false,\"SyncLightbar\":true,\"Apex4GyroStrengthPercent\":175,\"Apex4GyroYawStrengthPercent\":225}");
        foreach (var status in new[] { null, "", "disconnected", "unavailable", "unsupported", "APEX5" })
            Assert(settings.GetControllerCalibration(status) == null, "An unverified model unlocked calibration.");
        var a4 = settings.GetControllerCalibration("apex4");
        var a5 = settings.GetControllerCalibration("apex5");
        var a6 = settings.GetControllerCalibration("apex6");
        Assert(a4.TriggerStrengthPercent == 35 && a5.VibrationStrengthPercent == 60 && !a6.EnableRumble,
            "Migration lost existing common preferences.");
        Assert(a4.HapticThresholdPercent == 24 && a5.HapticThresholdPercent == 24 && a6.HapticThresholdPercent == 0,
            "Threshold migration crossed the APEX 6 hardware boundary.");
        Assert(!a4.SyncLightbar && a5.SyncLightbar && !a6.SyncLightbar,
            "RGB leaked to an unsupported controller.");
        Assert(a4.GyroStrengthPercent == 175 && a4.GyroYawStrengthPercent == 225 &&
            a5.GyroStrengthPercent == 100 && a6.GyroYawStrengthPercent == 100, "Gyro tuning crossed model boundary.");
        a6.TriggerStrengthPercent = 80;
        a6.VibrationStrengthPercent = 90;
        a6.EnableRumble = true;
        Assert(a4.TriggerStrengthPercent == 35 && a5.VibrationStrengthPercent == 60 &&
            settings.TriggerStrengthPercent == 35, "Editing APEX 6 changed another profile or migration source.");
        var restored = serializer.Deserialize<TraySettings>(serializer.Serialize(settings));
        Assert(restored.GetControllerCalibration("apex6").TriggerStrengthPercent == 80 &&
            restored.GetControllerCalibration("apex5").TriggerStrengthPercent == 35, "Per-model tuning did not survive serialization.");
        a4.TriggerStrengthPercent = -10;
        a4.GyroStrengthPercent = 900;
        a5.VibrationStrengthPercent = 999;
        a6.HapticThresholdPercent = 95;
        Assert(a4.LightbarBrightnessPercent == 100 && a5.LightbarBrightnessPercent == 100 && a6.LightbarBrightnessPercent == 100,
            "The lightbar brightness limit did not default to 100.");
        a4.LightbarBrightnessPercent = 40;
        a5.LightbarBrightnessPercent = 40;
        a6.LightbarBrightnessPercent = 999;
        var arguments = settings.BuildControllerCalibrationArguments();
        Assert(arguments.Contains("--controller-calibration apex4:0:60:24:0:0:400:225:100") &&
            arguments.Contains("--controller-calibration apex5:35:200:24:0:1:100:100:40") &&
            arguments.Contains("--controller-calibration apex6:80:90:0:1:0:100:100:100"),
            "Controller profiles were not bounded/serialized to the native protocol.");
        a6.SyncLightbar = true;
        a6.LightbarBrightnessPercent = 40;
        a4.SyncLightbar = true;
        var rgbArguments = settings.BuildControllerCalibrationArguments();
        Assert(rgbArguments.Contains("--controller-calibration apex6:80:90:0:1:1:100:100:40") &&
            rgbArguments.Contains("--controller-calibration apex4:0:60:24:0:0:400:225:100"),
            "RGB sync was not enabled for the APEX 6 Pro only, or it leaked to the APEX 4.");
        a6.SyncLightbar = false;
        a6.LightbarBrightnessPercent = 100;
        a4.SyncLightbar = false;
        Assert(a4.LightbarBrightnessPercent == 100 && a5.LightbarBrightnessPercent == 40 && a6.LightbarBrightnessPercent == 100,
            "The lightbar brightness limit crossed the APEX 5 boundary.");
        a5.LightbarBrightnessPercent = -5;
        settings.BuildControllerCalibrationArguments();
        Assert(a5.LightbarBrightnessPercent == 0, "The lightbar brightness limit was not bounded.");
        a5.LightbarBrightnessPercent = 40;
        Assert(serializer.Deserialize<TraySettings>(serializer.Serialize(settings))
                .GetControllerCalibration("apex5").LightbarBrightnessPercent == 40,
            "The lightbar brightness limit did not survive serialization.");
        Assert(serializer.Deserialize<TraySettings>(
                "{\"ControllerCalibrations\":{\"apex5\":{\"SyncLightbar\":true}}}")
                .GetControllerCalibration("apex5").LightbarBrightnessPercent == 100,
            "A settings file without the brightness limit did not keep the full brightness.");
        a4.VibrationStrengthPercent = 150;
        a5.VibrationStrengthPercent = 175;
        a6.VibrationStrengthPercent = 200;
        settings.BuildControllerCalibrationArguments();
        Assert(a4.VibrationStrengthPercent == 150 && a5.VibrationStrengthPercent == 175 &&
            a6.VibrationStrengthPercent == 100, "Conventional-motor amplification crossed the APEX 6 boundary.");
        restored = serializer.Deserialize<TraySettings>(serializer.Serialize(settings));
        Assert(restored.GetControllerCalibration("apex4").VibrationStrengthPercent == 150 &&
            restored.GetControllerCalibration("apex5").VibrationStrengthPercent == 175,
            "Model-specific amplification did not survive persistence.");
        arguments = settings.BuildControllerCalibrationArguments();
        var builder = typeof(EngineSessionManager).GetMethod("BuildArguments", BindingFlags.Static | BindingFlags.NonPublic);
        var sessionArguments = (string)builder.Invoke(null, new object[] { "standard", settings, 3, "Alpha" });
        Assert(sessionArguments.EndsWith(arguments, StringComparison.Ordinal) &&
            !sessionArguments.Contains("--sync-lightbar") && !sessionArguments.Contains("--haptic-threshold"),
            "Session launch used legacy global tuning instead of verified-model selection.");
        Assert(settings.GetGameTuning("alpha") == null, "A game had tuning it was never given.");
        settings.SetGameTuning("alpha", "Alpha", new GameTuning
        {
            TriggerStrengthPercent = 55, VibrationStrengthPercent = 160, HapticThresholdPercent = 40
        });
        var stored = settings.GetGameTuning("ALPHA");
        Assert(stored != null && stored.TriggerStrengthPercent == 55 && stored.VibrationStrengthPercent == 160 &&
            stored.HapticThresholdPercent == 40 && settings.GetGameTuning("Alpha") != null,
            "The per-game tuning was not stored under both the normalized name and the title.");
        sessionArguments = (string)builder.Invoke(null, new object[] { "standard", settings, 3, "Alpha" });
        Assert(sessionArguments.Contains("--controller-calibration apex4:55:160:40:0:0:400:225") &&
            sessionArguments.Contains("--controller-calibration apex5:55:160:40:0:1:100:100") &&
            sessionArguments.Contains("--controller-calibration apex6:55:100:0:1:0:100:100"),
            "The per-game tuning did not replace the three settings within each model's limits.");
        sessionArguments = (string)builder.Invoke(null, new object[] { "standard", settings, 3, "Beta" });
        Assert(sessionArguments.EndsWith(arguments, StringComparison.Ordinal),
            "A per-game tuning leaked to another game.");
        restored = serializer.Deserialize<TraySettings>(serializer.Serialize(settings));
        Assert(restored.GetGameTuning("alpha") != null && restored.GetGameTuning("alpha").HapticThresholdPercent == 40,
            "The per-game tuning did not survive serialization.");
        settings.SetGameTuning("alpha", "Alpha", new GameTuning
        {
            TriggerStrengthPercent = 500, VibrationStrengthPercent = 500, HapticThresholdPercent = 500
        });
        stored = settings.GetGameTuning("alpha");
        Assert(stored.TriggerStrengthPercent == 200 && stored.VibrationStrengthPercent == 200 && stored.HapticThresholdPercent == 95,
            "The per-game tuning was not bounded.");
        settings.SetGameTuning("alpha", "Alpha", null);
        Assert(settings.GetGameTuning("alpha") == null && settings.GetGameTuning("Alpha") == null &&
            settings.GameTunings.Count == 0, "Clearing the per-game tuning left an override behind.");
        Assert(ControllerDetectionService.ParseVerifiedModel("Verified: Apex 4 (k4)") == "apex4" &&
            ControllerDetectionService.ParseVerifiedModel("Verified: Apex 5 (k5)") == "apex5" &&
            ControllerDetectionService.ParseVerifiedModel("Verified: Apex 6 Pro (k6)") == "apex6",
            "Verified controller identities did not map to their profiles.");
        Assert(ControllerDetectionService.ParseVerifiedModel("Product: Apex 6 Pro") == "unsupported",
            "An unverified marketing name unlocked calibration.");
        string candidate;
        Assert(ControllerDetectionService.ParseCandidate("Found 2 candidate(s):\n[0] Apex 5\n[1] Apex 6", out candidate) == "unavailable" && candidate == "",
            "Multiple controller interfaces were accepted for calibration.");
        Assert(ControllerDetectionService.ParseCandidate("Found 1 candidate(s):\n[0] Apex 5\nPath A", out candidate) == null,
            "A unique candidate was rejected.");
        var first = candidate;
        ControllerDetectionService.ParseCandidate("Found 1 candidate(s):\n[0] Apex 5\nPath B", out candidate);
        Assert(candidate != first, "Hot swap of the vendor path left a stale identity fingerprint.");
        const string apex4Block = "    VID:PID      04B4:2412\r\n    Usage page   FFA0  usage 0001\r\n" +
            "    Reports      input=33 output=33 bytes\r\n    Path         \\\\?\\hid#vid_04b4&pid_2412&mi_02#7&1a2b&0&0000\r\n";
        Assert(ControllerDetectionService.ParseCandidate("Found 1 candidate(s):\r\n\r\n[0] Flydigi APEX 4\r\n" + apex4Block, out first) == null &&
            ControllerDetectionService.ParseCandidate("Found 1 candidate(s):\r\n\r\n[0] Flydigi controller\r\n" + apex4Block.Replace("      ", " "), out candidate) == null &&
            candidate == first && first.Contains("pid_2412&mi_02"),
            "A transient HID product string or spacing change altered the controller fingerprint.");
        ControllerDetectionService.ParseCandidate("Found 1 candidate(s):\r\n\r\n[0] Flydigi APEX 4\r\n" + apex4Block.Replace("output=33", "output=64"), out candidate);
        Assert(candidate != first, "A changed vendor report layout kept the old fingerprint.");
        Assert(ControllerDetectionService.ParseCandidate("Found 2 candidate(s):\r\n\r\n[0] Flydigi APEX 4\r\n" + apex4Block +
            "[1] Flydigi APEX 4\r\n" + apex4Block.Replace("&0&0000", "&0&0001"), out candidate) == ControllerDetectionService.Ambiguous &&
            candidate.StartsWith(first + "\n\n", StringComparison.Ordinal),
            "Two vendor interfaces were not reported as ambiguous with their fingerprints.");
        Assert(ControllerDetectionService.ParseCandidate("Found 2 candidate(s):\r\n\r\n[0] Flydigi APEX 4\r\n" + apex4Block, out candidate) == "unavailable" &&
            candidate == "", "A truncated candidate list was accepted.");
        Assert(ControllerDetectionService.ParseActiveModel(new BridgeSession.SessionInfo
            { Phase = SessionPhase.Ready, Controller = "Apex 6 Pro (k6)" }) == "apex6",
            "The active engine's verified model was not reused without a competing HID reader.");
        foreach (var phase in new[] { SessionPhase.Starting, SessionPhase.Failed, SessionPhase.Stopped })
            Assert(ControllerDetectionService.ParseActiveModel(new BridgeSession.SessionInfo
                { Phase = phase, Controller = "Apex 5 (k5)" }) == "unavailable",
                "A stale controller identity survived an inactive session phase.");
    }

    private static string FabricatedCandidate(int index, string product, string vidPid, int output, string path)
    {
        return "[" + index + "] " + product + "\r\n" +
               "    VID:PID      " + vidPid + "\r\n" +
               "    Usage page   0xFFA0  usage 0x0001\r\n" +
               "    Reports      input=33 output=" + output + " bytes\r\n" +
               "    Path         " + path + "\r\n";
    }

    private static void TestMultipleControllerDetection()
    {
        string dongleA = FabricatedCandidate(0, "Flydigi APEX 5", "0x37D7:0x2401", 33, @"\\?\hid#vid_37d7&pid_2401&mi_02&col03#8&1111&0&0002#{4d1e55b2}");
        string dongleB = FabricatedCandidate(1, "Flydigi APEX 5", "0x37D7:0x2401", 33, @"\\?\hid#vid_37d7&pid_2401&mi_02&col03#8&2222&0&0002#{4d1e55b2}");
        string wired = FabricatedCandidate(1, "Flydigi controller", "0x37D7:0x2402", 33, @"\\?\hid#vid_37d7&pid_2402&mi_02&col03#8&0aaa&0&0002#{4d1e55b2}");
        string apex4 = FabricatedCandidate(0, "Flydigi APEX 4", "0x04B4:0x2412", 64, @"\\?\hid#vid_04b4&pid_2412&mi_02#7&1a2b&0&0000#{4d1e55b2}");
        string third = FabricatedCandidate(2, "Flydigi APEX 5", "0x37D7:0x2401", 33, @"\\?\hid#vid_37d7&pid_2401&mi_02&col03#8&3333&0&0002#{4d1e55b2}");
        string candidate;
        Assert(ControllerDetectionService.ParseCandidate("No APEX 4/5/6 vendor HID interface found.\r\n", out candidate) == "unavailable" && candidate == "",
            "An empty controller list was not rejected.");
        Assert(ControllerDetectionService.ParseCandidate("Found 1 candidate(s):\r\n\r\n" + dongleA, out candidate) == null && candidate.Contains("&1111&"),
            "A single APEX 5 was not accepted.");
        var fabricated = new[]
        {
            new { Output = "Found 2 candidate(s):\r\n\r\n" + dongleA + dongleB, Count = 2, Name = "two APEX 5 on two dongles", Models = new[] { "apex5", "apex5" } },
            new { Output = "Found 2 candidate(s):\r\n\r\n" + dongleA + wired, Count = 2, Name = "APEX 5 on dongle plus APEX 5 wired", Models = new[] { "apex5", "apex5" } },
            new { Output = "Found 2 candidate(s):\r\n\r\n" + apex4 + dongleA.Replace("[0]", "[1]"), Count = 2, Name = "APEX 4 plus APEX 5", Models = new[] { "apex4", "apex5" } },
            new { Output = "Found 3 candidate(s):\r\n\r\n" + dongleA + dongleB + third, Count = 3, Name = "three APEX 5", Models = new[] { "apex5", "apex5", "apex5" } },
            new { Output = "Found 2 candidate(s):\r\n\r\n" + dongleA + dongleA.Replace("[0]", "[1]"), Count = 2, Name = "duplicate device path", Models = new[] { "apex5", "apex5" } }
        };
        foreach (var sample in fabricated)
        {
            Assert(ControllerDetectionService.ParseCandidate(sample.Output, out candidate) == ControllerDetectionService.Ambiguous &&
                candidate.Split(new[] { "\n\n" }, StringSplitOptions.None).Length == sample.Count,
                "Multiple controllers were not reported as ambiguous: " + sample.Name + ".");

            string fingerprints = candidate, published = null;
            int identityReads = 0, changes = 0;
            BridgeSession.SessionInfo active = null;
            var detector = new ControllerDetectionService(
                delegate(out string fingerprint) { fingerprint = fingerprints; return ControllerDetectionService.Ambiguous; },
                (int? index) => { identityReads++; return sample.Models[index.Value]; },
                () => active, () => false, () => 0, false);
            detector.StatusChanged += status => published = status;
            detector.ControllersChanged += () => changes++;
            try
            {
                var keys = ControllerDetectionService.SplitCandidates(candidate).Select(ControllerDetectionService.KeyOf).ToArray();
                detector.Scan(null);
                Assert(published == sample.Models[0] && detector.CandidateCount == sample.Count && identityReads == keys.Distinct().Count(),
                    "Several controllers were not identified one by one: " + sample.Name + ".");
                Assert(detector.Controllers.Count == sample.Count && detector.SelectedController.Key == keys[0] && changes > 0,
                    "The detected controllers were not exposed with the first one selected: " + sample.Name + ".");
                int reads = identityReads;
                detector.Scan(null);
                Assert(identityReads == reads, "A verified set of controllers was identified again on every scan: " + sample.Name + ".");

                int pick = Array.IndexOf(keys, keys[sample.Count - 1]);
                detector.Select(keys[sample.Count - 1]);
                Assert(published == sample.Models[pick] && detector.SelectedController.Key == keys[pick] && identityReads == reads,
                    "Choosing a controller did not publish its model without new identity reads: " + sample.Name + ".");

                active = new BridgeSession.SessionInfo { Phase = SessionPhase.Ready, Controller = "Apex 5 (k5, DeviceType 5)" };
                detector.Scan(null);
                Assert(published == "apex5" && identityReads == reads,
                    "An active bridge with several controllers did not report the controller the engine verified: " + sample.Name + ".");
                active = null;
                detector.Scan(null);
                Assert(published == sample.Models[pick] && identityReads == reads,
                    "Stopping the bridge did not restore the chosen controller: " + sample.Name + ".");
            }
            finally { detector.Dispose(); }
        }

        int count;
        Assert(ControllerDetectionService.TryParseSeveralControllers(
            "APEX identity check failed: Several APEX controllers are connected (2 vendor interfaces). ApexSenseBridge drives one controller at a time.", out count) && count == 2,
            "The engine's several-controllers failure was not recognised.");
        Assert(ControllerDetectionService.TryParseSeveralControllers(
            "Identity check failed: Several APEX controllers are connected (3 vendor interfaces).", out count) && count == 3,
            "The diagnostic several-controllers failure did not expose its count.");
        Assert(!ControllerDetectionService.TryParseSeveralControllers("No APEX 4/5/6 vendor HID interface found.", out count) &&
            !ControllerDetectionService.TryParseSeveralControllers(null, out count),
            "An unrelated engine failure was reported as several controllers.");
    }

    private static void TestControllerSelection()
    {
        string pathA = @"\\?\hid#vid_37d7&pid_2403&mi_02&col03#8&aaaa&0&0002#{4d1e55b2}";
        string pathB = @"\\?\hid#vid_37d7&pid_2401&mi_02&col03#8&bbbb&0&0002#{4d1e55b2}";
        string a0 = FabricatedCandidate(0, "Flydigi APEX 6 Pro", "0x37D7:0x2403", 64, pathA);
        string b1 = FabricatedCandidate(1, "Flydigi APEX 5", "0x37D7:0x2401", 33, pathB);
        string b0 = FabricatedCandidate(0, "Flydigi APEX 5", "0x37D7:0x2401", 33, pathB);
        string a1 = FabricatedCandidate(1, "Flydigi APEX 6 Pro", "0x37D7:0x2403", 64, pathA);
        string single, both, swapped;
        string singleState = ControllerDetectionService.ParseCandidate("Found 1 candidate(s):\r\n\r\n" + a0, out single);
        string bothState = ControllerDetectionService.ParseCandidate("Found 2 candidate(s):\r\n\r\n" + a0 + b1, out both);
        string swappedState = ControllerDetectionService.ParseCandidate("Found 2 candidate(s):\r\n\r\n" + b0 + a1, out swapped);
        Assert(singleState == null && bothState == ControllerDetectionService.Ambiguous && swappedState == ControllerDetectionService.Ambiguous,
            "The fabricated controller lists were not parsed.");
        var keys = ControllerDetectionService.SplitCandidates(both).Select(ControllerDetectionService.KeyOf).ToArray();
        Assert(keys.Length == 2 && keys[0] == pathA && keys[1] == pathB,
            "The controller identity was not the HID path.");

        Func<string, string, ControllerDetectionService.CandidateReader> reader = (listing, status) =>
            delegate(out string fingerprint) { fingerprint = listing; return status; };
        var ambiguous = ControllerDetectionService.Ambiguous;
        Assert(ControllerSelection.DevicePathArgument(keys[0], reader(both, ambiguous)) == " --device-path \"" + pathA + "\"" &&
               ControllerSelection.DevicePathArgument(keys[1], reader(both, ambiguous)) == " --device-path \"" + pathB + "\"" &&
               ControllerSelection.DevicePathArgument(keys[1], reader(swapped, ambiguous)) == " --device-path \"" + pathB + "\"",
            "The chosen controller was not passed by its HID path.");
        Assert(ControllerSelection.DeviceIndexArgument(keys[0], reader(both, ambiguous)) == " 0" &&
               ControllerSelection.DeviceIndexArgument(keys[1], reader(both, ambiguous)) == " 1" &&
               ControllerSelection.DeviceIndexArgument(keys[1], reader(swapped, ambiguous)) == " 0" &&
               ControllerSelection.DeviceIndexArgument("missing", reader(both, ambiguous)) == "",
            "The chosen controller did not map to its current list position.");
        Assert(ControllerSelection.DevicePathArgument(null, reader(both, ambiguous)) == "" &&
               ControllerSelection.DevicePathArgument("", reader(both, ambiguous)) == "" &&
               ControllerSelection.DevicePathArgument("missing", reader(both, ambiguous)) == "" &&
               ControllerSelection.DevicePathArgument(keys[1], reader(single, null)) == "" &&
               ControllerSelection.DevicePathArgument(keys[1], reader("", "disconnected")) == "" &&
               ControllerSelection.DevicePathArgument(keys[1], reader("", "unavailable")) == "",
            "A missing, empty or single-controller selection produced a device path.");

        string listingNow = single, state = null, published = null;
        int reads = 0, changes = 0;
        long now = 0;
        bool swapOnce = false;
        var answers = new Dictionary<string, string> { { pathA, "apex6" }, { pathB, "apex5" } };
        var detector = new ControllerDetectionService(
            delegate(out string fingerprint) { fingerprint = listingNow; return state; },
            (int? index) =>
            {
                reads++;
                string key = ControllerDetectionService.KeyOf(
                    ControllerDetectionService.SplitCandidates(listingNow)[index.HasValue ? index.Value : 0]);
                string model = answers[key];
                if (swapOnce) { swapOnce = false; listingNow = swapped; }
                return model;
            },
            () => null, () => false, () => now, false);
        detector.StatusChanged += status => published = status;
        detector.ControllersChanged += () => changes++;
        Action<int> scan = n => { for (int i = 0; i < n; i++) detector.Scan(null); };
        try
        {
            scan(1);
            Assert(published == "apex6" && reads == 1 && detector.Controllers.Count == 1 && detector.Controllers[0].Model == "apex6",
                "A single controller was not identified and listed.");

            listingNow = both; state = ambiguous;
            changes = 0;
            scan(1);
            Assert(published == "apex6" && reads == 2 && detector.CandidateCount == 2 && changes > 0 &&
                   detector.Controllers.Count == 2 && detector.Controllers[0].Model == "apex6" && detector.Controllers[1].Model == "apex5" &&
                   detector.SelectedController.Key == pathA,
                "A second controller re-identified the first or hid the already selected one.");

            changes = 0;
            detector.Select(pathB);
            Assert(published == "apex5" && reads == 2 && changes > 0 && detector.SelectedController.Key == pathB,
                "Choosing the second controller did not publish its model.");
            scan(2);
            Assert(published == "apex5" && reads == 2 && detector.SelectedController.Key == pathB,
                "The chosen controller was not kept across scans.");

            now += ControllerDetectionService.ReverifyMilliseconds;
            scan(1);
            Assert(published == "apex5" && reads == 4, "Both controllers were not verified again after the cache expired.");

            now += ControllerDetectionService.ReverifyMilliseconds;
            answers[pathB] = "unavailable";
            scan(ControllerDetectionService.FailureScans - 1);
            Assert(published == "apex5" && detector.Controllers[1].Model == "apex5",
                "A chosen controller was downgraded before the failure threshold.");
            scan(1);
            Assert(published == "unavailable" && detector.Controllers[1].Model == "unavailable" &&
                   detector.Controllers[0].Model == "apex6" && detector.SelectedController.Key == pathB,
                "An unresponsive chosen controller did not lock its settings while the other stayed verified.");
            answers[pathB] = "apex5";
            scan(1);
            Assert(published == "apex5" && detector.Controllers[1].Model == "apex5", "A woken controller was not verified again.");

            detector.Select("missing");
            Assert(published == "apex6" && detector.SelectedController.Key == pathA,
                "A missing choice did not fall back to the first verified controller.");
            detector.Select(pathB);
            Assert(published == "apex5", "The choice could not be restored.");

            now += ControllerDetectionService.ReverifyMilliseconds;
            swapOnce = true;
            int before = reads;
            scan(1);
            Assert(published == "apex5" && reads == before + 2 && detector.SelectedController.Key == pathB,
                "A list that changed during identification altered the published state.");
            listingNow = swapped;
            scan(1);
            Assert(reads == before + 4 && published == "apex5" && detector.SelectedController.Key == pathB &&
                   detector.Controllers[0].Key == pathB && detector.Controllers[1].Key == pathA,
                "Results gathered against a changed list were cached.");

            listingNow = single; state = null;
            scan(1);
            Assert(published == "apex6" && detector.Controllers.Count == 1,
                "A single remaining controller did not become the active one.");
            Assert(detector.CandidateCount == 1, "The candidate count did not follow the list.");

            listingNow = both; state = ambiguous;
            detector.Select(pathB);
            scan(1);
            Assert(published == "apex5", "The remembered choice was lost after a controller left and returned.");
            state = "disconnected"; listingNow = string.Empty;
            scan(ControllerDetectionService.DisconnectScans - 1);
            Assert(published == "apex5", "A transient list failure flapped the chosen controller.");
            scan(1);
            Assert(published == "disconnected" && detector.Controllers.Count == 0, "Unplugging every controller was not reported.");
        }
        finally { detector.Dispose(); }
    }

    private static void TestBridgeControllerSwitch()
    {
        Assert(BridgeSession.ReadyController("ASB_READY|Apex 6 Pro|path") == "Apex 6 Pro" &&
               BridgeSession.ReadyControllerKey("ASB_READY|Apex 6 Pro|path") == "path" &&
               BridgeSession.ReadyController("ASB_READY|Apex 6 Pro") == "Apex 6 Pro" &&
               BridgeSession.ReadyControllerKey("ASB_READY|Apex 6 Pro") == null &&
               BridgeSession.ReadyController("Bridge cleanup in progress.") == null &&
               BridgeSession.ReadyControllerKey(null) == null,
            "The ready message was not split into the controller and its path.");

        const string target = @"\\?\hid#vid_37d7&pid_2401&mi_02#8&bbbb&0&0002#{4d1e55b2}";
        var executable = Assembly.GetExecutingAssembly().Location;
        var discovery = "Local\\ASB.SwitchTest." + Guid.NewGuid().ToString("N");
        var manager = new EngineSessionManager(() => executable, discovery, () => false);
        var settings = new TraySettings();
        string error;
        try
        {
            Assert(!manager.SwitchController(target, settings, out error) && !manager.IsBusy,
                "A controller switch started without a running bridge.");
            Assert(manager.StartSession("Alpha", "standard", settings, 2, out error), "The first bridge did not start: " + error);
            Assert(manager.ActiveControllerKey == null, "A bridge without a path reported one.");

            bool blockedWhileStopped = false;
            manager.SessionStopped += reason => blockedWhileStopped = manager.AutomaticActivationBlocked && manager.IsBusy &&
                manager.LastReason == null;
            Assert(manager.SwitchController(target, settings, out error), "The bridge did not move to the other controller: " + error);
            Assert(blockedWhileStopped, "Automatic starts were possible during the switch, or it was shown as a failure.");
            Assert(manager.IsSessionActive && !manager.IsBusy && !manager.AutomaticActivationBlocked &&
                   manager.ActiveControllerKey == target && manager.ActiveController == "APEX test USB" &&
                   manager.ActiveGameTitle == "Alpha" && manager.ActiveProfile == "standard / APEX 2",
                "The switch lost the game, its profile or the chosen controller.");

            Action<string> stopDuringSwitch = reason =>
            {
                if (reason == EngineSessionManager.ControllerSwitchReason) manager.StopSession("Game closed during the switch");
            };
            manager.SessionStopped += stopDuringSwitch;
            Assert(!manager.SwitchController(target, settings, out error) && error == "Loc_ErrStartCancelled" &&
                   !manager.IsSessionActive && !manager.IsBusy && !manager.AutomaticActivationBlocked,
                "A bridge restarted although it was stopped during the switch.");
            manager.SessionStopped -= stopDuringSwitch;

            Assert(manager.StartSession("Alpha", "standard", settings, out error), "The bridge could not start after a cancelled switch: " + error);
            Environment.SetEnvironmentVariable("ASB_TEST_FAKE_FAILURE", "3|APEX identity check failed: Selected APEX controller is no longer connected.");
            Assert(!manager.SwitchController(target, settings, out error) && !manager.IsSessionActive &&
                   manager.StateName == "Failed" && !manager.AutomaticActivationBlocked,
                "A failed switch was reported as a success or blocked the next start.");
        }
        finally
        {
            Environment.SetEnvironmentVariable("ASB_TEST_FAKE_FAILURE", null);
            manager.StopSession("Switch test finished");
            manager.Dispose();
        }
    }

    private static void TestControllerCalibrationDetection()
    {
        string candidate = "path-a", candidateState = null, model = "apex5", lastPublished = null, publishedAtIdentify = null;
        int identityReads = 0;
        long now = 0;
        bool owner = false, changeDuringIdentification = false;
        BridgeSession.SessionInfo active = null;
        var published = new List<string>();
        var detector = new ControllerDetectionService(
            delegate(out string fingerprint) { fingerprint = candidate; return candidateState; },
            () =>
            {
                identityReads++;
                publishedAtIdentify = lastPublished;
                if (changeDuringIdentification) candidate = "path-c";
                return model;
            },
            () => active, () => owner, () => now, false);
        detector.StatusChanged += status => { lastPublished = status; published.Add(status); };
        Action<int> scan = count => { for (int i = 0; i < count; i++) detector.Scan(null); };
        try
        {
            detector.Scan(null);
            Assert(lastPublished == "apex5" && identityReads == 1, "First connection was not verified.");
            now += 2000; scan(10);
            Assert(identityReads == 1 && lastPublished == "apex5", "An unchanged verified controller was re-identified every scan.");
            published.Clear();
            now += ControllerDetectionService.ReverifyMilliseconds; model = "unavailable";
            detector.Scan(null);
            model = "apex5";
            detector.Scan(null);
            Assert(identityReads == 3 && published.Count == 0, "One missed identity reply made the controller flap.");
            scan(3);
            Assert(identityReads == 3, "A recovered controller was not cached again.");
            now += ControllerDetectionService.ReverifyMilliseconds;
            model = "unavailable"; // Sleeping controller; receiver stays enumerated.
            scan(ControllerDetectionService.FailureScans - 1);
            Assert(lastPublished == "apex5", "A verified controller was downgraded before the failure threshold.");
            detector.Scan(null);
            Assert(lastPublished == "unavailable" && identityReads == 3 + ControllerDetectionService.FailureScans,
                "Unchanged dongle kept a stale connected controller.");
            model = "apex5";
            detector.Scan(null);
            Assert(lastPublished == "apex5", "A woken controller was not verified again.");
            published.Clear();
            var reads = identityReads;
            foreach (var glitch in new[] { "unavailable", "disconnected" })
            {
                candidateState = glitch;
                detector.Scan(null);
                candidateState = null;
                detector.Scan(null);
            }
            Assert(published.Count == 0 && identityReads == reads + 2, "A transient enumeration glitch flapped the controller.");
            candidateState = "disconnected";
            scan(ControllerDetectionService.DisconnectScans);
            Assert(lastPublished == "disconnected" && identityReads == reads + 2, "A real unplug was not reported.");
            candidateState = null;
            detector.Scan(null);
            Assert(lastPublished == "apex5" && identityReads == reads + 3, "Reconnecting did not verify the controller.");
            candidate = "path-b"; model = "apex6";
            detector.Scan(null);
            Assert(publishedAtIdentify == "unavailable" && lastPublished == "apex6",
                "A changed HID interface was not locked before identification.");
            published.Clear();
            candidateState = ControllerDetectionService.Ambiguous; candidate = "path-x\n\npath-b";
            scan(ControllerDetectionService.FailureScans - 1);
            Assert(published.Count == 0, "A transient second interface locked the verified controller.");
            detector.Scan(null);
            Assert(lastPublished == "apex6" && detector.CandidateCount == 2, "A second listed controller changed the verified controller's model.");
            candidateState = null; candidate = "path-b";
            detector.Scan(null);
            Assert(lastPublished == "apex6", "The remaining controller was not verified again.");
            candidateState = ControllerDetectionService.Ambiguous; candidate = "path-x\n\npath-y";
            detector.Scan(null);
            Assert(lastPublished == "apex6" && detector.Controllers.Count == 2, "Several controllers without the verified one were not identified.");
            candidateState = null; candidate = "path-b";
            detector.Scan(null);
            active = new BridgeSession.SessionInfo { Phase = SessionPhase.Ready, Controller = "Apex 6 Pro (k6)" };
            reads = identityReads;
            detector.Scan(null);
            Assert(identityReads == reads && lastPublished == "apex6", "An active session gained a competing HID identity reader.");
            active.Phase = SessionPhase.Failed;
            detector.Scan(null);
            Assert(lastPublished == "unavailable" && identityReads == reads, "A failed session unlocked a stale model.");
            active = null; owner = true;
            detector.Scan(null);
            Assert(lastPublished == "unavailable" && identityReads == reads, "An uninspectable owned engine triggered hardware identification.");
            owner = false;
            detector.Scan(null);
            Assert(lastPublished == "apex6" && identityReads == reads + 1, "Stopping a session did not reverify the hardware.");
            candidateState = null; changeDuringIdentification = true;
            now += ControllerDetectionService.ReverifyMilliseconds;
            detector.Scan(null);
            Assert(lastPublished == "unavailable", "A mid-identification hot swap published the wrong model.");
            candidateState = "disconnected";
            detector.Scan(null);
            Assert(lastPublished == "disconnected", "Disconnect failed to lock calibration.");
            detector.Dispose();
            candidateState = null;
            reads = identityReads;
            detector.Scan(null);
            Assert(identityReads == reads && lastPublished == "disconnected", "A disposed detector published stale identity.");
        }
        finally { detector.Dispose(); }
    }

    private static int RunFakeSession(string[] args)
    {
        var tokenIndex = Array.IndexOf(args, "--session-token");
        var prefix = "Local\\ApexSenseBridge.Session." + args[tokenIndex + 1];
        using (var mapping = System.IO.MemoryMappedFiles.MemoryMappedFile.OpenExisting(prefix + ".Status"))
        using (var view = mapping.CreateViewAccessor())
        using (var progressMap = System.IO.MemoryMappedFiles.MemoryMappedFile.OpenExisting(prefix + ".Progress"))
        using (var progress = progressMap.CreateViewAccessor())
        using (var ready = EventWaitHandle.OpenExisting(prefix + ".Ready"))
        using (var stop = EventWaitHandle.OpenExisting(prefix + ".Stop"))
        {
            if (Array.IndexOf(args, "--ignore-stop") >= 0)
            {
                Thread.Sleep(30000);
                return 0;
            }
            var injectedFailure = Environment.GetEnvironmentVariable("ASB_TEST_FAKE_FAILURE");
            bool fail = Array.IndexOf(args, "--fail") >= 0 || !string.IsNullOrEmpty(injectedFailure);
            int failureCode = 11;
            string failureMessage = "Isolation impossible (test).";
            if (!string.IsNullOrEmpty(injectedFailure))
            {
                var parts = injectedFailure.Split(new[] { '|' }, 2);
                failureCode = int.Parse(parts[0], CultureInfo.InvariantCulture);
                failureMessage = parts[1];
            }
            progress.Write(0, 0x50534241u);
            progress.Write(4, 1u);
            foreach (uint stages in new uint[] { 1, 3, 7 })
            {
                progress.Write(8, stages);
                Thread.Sleep(150);
            }
            progress.Write(8, fail ? 7u : 15u);
            int pathIndex = Array.IndexOf(args, "--device-path");
            var bytes = Encoding.UTF8.GetBytes(fail ? failureMessage :
                "ASB_READY|APEX test USB" + (pathIndex >= 0 ? "|" + args[pathIndex + 1] : ""));
            view.Write(0, 0x53425341u);
            view.Write(4, (ushort)1);
            view.Write(6, (ushort)(fail ? 5 : 2));
            view.Write(8, fail ? failureCode : 0);
            view.Write(12, (uint)bytes.Length);
            view.WriteArray(16, bytes, 0, bytes.Length);
            ready.Set();
            if (fail) return failureCode;
            var runtimeFailure = Environment.GetEnvironmentVariable("ASB_TEST_FAKE_RUNTIME_FAILURE");
            if (!string.IsNullOrEmpty(runtimeFailure) && !stop.WaitOne(300))
            {
                var parts = runtimeFailure.Split(new[] { '|' }, 2);
                int runtimeCode = int.Parse(parts[0], CultureInfo.InvariantCulture);
                var runtimeMessage = Encoding.UTF8.GetBytes(parts[1]);
                view.Write(6, (ushort)5);
                view.Write(8, runtimeCode);
                view.Write(12, (uint)runtimeMessage.Length);
                view.WriteArray(16, runtimeMessage, 0, runtimeMessage.Length);
                return runtimeCode;
            }
            var modelChange = Environment.GetEnvironmentVariable("ASB_TEST_FAKE_MODEL_CHANGE");
            if (!string.IsNullOrEmpty(modelChange) && !stop.WaitOne(900))
            {
                progress.Write(8, 31u);
                progress.Write(12, 5u);
                var message = Encoding.UTF8.GetBytes(modelChange);
                view.Write(6, (ushort)4);
                view.Write(8, 0);
                view.Write(12, (uint)message.Length);
                view.WriteArray(16, message, 0, message.Length);
                return 0;
            }
            if (Array.IndexOf(args, "--disconnect") >= 0 && !stop.WaitOne(900))
            {
                progress.Write(12, 1u);
                var failure = Encoding.UTF8.GetBytes("Controller disconnected; cleanup requires reconnect (test).");
                view.Write(6, (ushort)5);
                view.Write(8, 11); // Cleanup can fail after a real disconnect.
                view.Write(12, (uint)failure.Length);
                view.WriteArray(16, failure, 0, failure.Length);
                return 11;
            }
            var lossEvent = Environment.GetEnvironmentVariable("ASB_TEST_LOSS_EVENT");
            if (!string.IsNullOrEmpty(lossEvent))
            {
                using (var loss = EventWaitHandle.OpenExisting(lossEvent))
                {
                    var guard = Stopwatch.StartNew();
                    while (guard.Elapsed < TimeSpan.FromSeconds(30) && !stop.WaitOne(25))
                        progress.Write(8, loss.WaitOne(0) ? 31u : 15u);
                }
                view.Write(6, (ushort)4);
                return 0;
            }
            if (Array.IndexOf(args, "--disconnect") < 0) stop.WaitOne(10000);
            view.Write(6, (ushort)4);
            return 0;
        }
    }

    private static void TestEngineMainEntry(string testRoot)
    {
        var root = Path.GetFullPath(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "..", "..", ".."));
        var engine = Path.Combine(root, "build-win", "Release", "ApexSenseBridge.exe");
        if (!File.Exists(engine)) return; // Standalone C# test runs may precede the native build.
        var fixture = Path.Combine(testRoot, "main-entry");
        Directory.CreateDirectory(fixture);
        File.Copy(engine, Path.Combine(fixture, "ApexSenseBridge.exe"));
        File.Copy(Assembly.GetExecutingAssembly().Location, Path.Combine(fixture, "ApexSenseBridgeTray.exe"));
        var eventName = "Local\\ASB.EntryTest." + Guid.NewGuid().ToString("N");
        using (var shown = new EventWaitHandle(false, EventResetMode.ManualReset, eventName))
        {
            var start = new ProcessStartInfo { FileName = Path.Combine(fixture, "ApexSenseBridge.exe"), UseShellExecute = false, CreateNoWindow = true };
            Environment.SetEnvironmentVariable("ASB_TEST_SHOW_EVENT", eventName);
            using (var process = Process.Start(start))
            {
                Assert(shown.WaitOne(3000), "Opening the engine without arguments did not forward to the main Tray.");
                Assert(process.WaitForExit(3000) && process.ExitCode == 0, "Main-entry forwarding did not exit successfully.");
            }
            Environment.SetEnvironmentVariable("ASB_TEST_SHOW_EVENT", null);
        }
    }

    private static void TestLiveTuningResolution()
    {
        var settings = new TraySettings();
        var a5 = settings.GetControllerCalibration("apex5");
        var a6 = settings.GetControllerCalibration("apex6");
        a6.TriggerStrengthPercent = 70;
        a6.VibrationStrengthPercent = 55;
        a5.TriggerStrengthPercent = 80;
        a5.VibrationStrengthPercent = 150;
        var change = settings.BuildLiveTuning("Alpha", "apex6");
        Assert(change != null && change.TriggerStrengthPercent == 70u && change.VibrationStrengthPercent == 55u,
            "Live tuning ignored the APEX 6 calibration.");
        Assert(change.GripMute == null && change.TriggerEffectsOff == null && change.TouchpadProfile == null &&
            change.ApexProfileSlot == null, "Live tuning changed fields the settings do not own.");
        change = settings.BuildLiveTuning("Alpha", "apex5");
        Assert(change.TriggerStrengthPercent == 80u && change.VibrationStrengthPercent == 150u,
            "Live tuning ignored the APEX 5 calibration.");
        Assert(settings.BuildLiveTuning("Alpha", "apex9") == null && settings.BuildLiveTuning("Alpha", null) == null &&
            settings.BuildLiveTuning("Alpha", "unavailable") == null, "An unverified model received live tuning.");
        settings.SetGameTuning("alpha", "Alpha", new GameTuning
        {
            TriggerStrengthPercent = 20, VibrationStrengthPercent = 180, HapticThresholdPercent = 5
        });
        change = settings.BuildLiveTuning("Alpha", "apex6");
        Assert(change.TriggerStrengthPercent == 20u && change.VibrationStrengthPercent == 100u,
            "A per-game override did not apply, or exceeded the APEX 6 vibration limit.");
        change = settings.BuildLiveTuning("Alpha", "apex4");
        Assert(change.TriggerStrengthPercent == 20u && change.VibrationStrengthPercent == 180u,
            "A per-game override was clamped below the APEX 4/5 vibration limit.");
        change = settings.BuildLiveTuning("Beta", "apex6");
        Assert(change.TriggerStrengthPercent == 70u && change.VibrationStrengthPercent == 55u,
            "A per-game override leaked to another game.");
        var manager = new EngineSessionManager();
        try
        {
            Assert(!manager.ApplyLiveTuning(settings) && !manager.ApplyLiveTuning(null),
                "Live tuning claimed success without an active Tray session.");
        }
        finally { manager.Dispose(); }
    }

    private static void TestInstallerStatisticsChoice()
    {
        var settings = new TraySettings();
        string firstId = Guid.NewGuid().ToString("N");
        settings.InstallId = firstId;
        Assert(settings.SendVersionStats,
            "A fresh profile did not start with statistics on.");

        Assert(!settings.ApplyInstallerStatisticsChoice(null) &&
            !settings.ApplyInstallerStatisticsChoice("") && !settings.ApplyInstallerStatisticsChoice("  "),
            "An absent installer choice changed the statistics setting.");
        Assert(settings.SendVersionStats && settings.InstallId == firstId,
            "An absent installer choice cleared the installation ID.");

        Assert(settings.ApplyInstallerStatisticsChoice("2026-12-19 10:30:00"),
            "The installer opt-out was not applied.");
        Assert(!settings.SendVersionStats && settings.InstallId == null &&
            settings.StatisticsOptOutApplied == "2026-12-19 10:30:00",
            "The installer opt-out did not turn statistics off and delete the installation ID.");

        settings.SetSendVersionStats(true);
        Assert(!settings.ApplyInstallerStatisticsChoice("2026-12-19 10:30:00") && settings.SendVersionStats,
            "The same installer choice was applied twice and overrode the user's later choice.");

        Assert(settings.ApplyInstallerStatisticsChoice("2027-01-02 08:00:00") && !settings.SendVersionStats,
            "A new installer opt-out was ignored.");

        var serializer = new System.Web.Script.Serialization.JavaScriptSerializer();
        var reloaded = serializer.Deserialize<TraySettings>(serializer.Serialize(settings));
        Assert(reloaded.StatisticsOptOutApplied == "2027-01-02 08:00:00" &&
            !reloaded.ApplyInstallerStatisticsChoice("2027-01-02 08:00:00"),
            "The applied installer choice was not persisted.");
    }

    private static void TestExtendedTriggerGate()
    {
        var serializer = new System.Web.Script.Serialization.JavaScriptSerializer();
        var settings = serializer.Deserialize<TraySettings>(
            "{\"ControllerCalibrations\":{\"apex6\":{\"TriggerStrengthPercent\":180},\"apex5\":{\"TriggerStrengthPercent\":180}}}");
        Assert(settings.MaxTriggerPercent("apex6") == 100 && settings.GetControllerCalibration("apex6").TriggerStrengthPercent == 100,
            "The extended trigger range was open before the warning was accepted.");
        settings.ExtendedVibrationAcknowledged = true;
        Assert(settings.MaxTriggerPercent("apex6") == 200 && settings.MaxTriggerPercent("apex5") == 100 &&
            settings.MaxTriggerPercent("apex4") == 100, "The extended trigger range is not limited to the APEX 6 Pro.");
        settings.SetGameTuning("alpha", "Alpha", new GameTuning
        {
            TriggerStrengthPercent = 170, VibrationStrengthPercent = 100, HapticThresholdPercent = 12
        });
        var arguments = settings.BuildControllerCalibrationArguments(settings.GetGameTuning("alpha"));
        Assert(arguments.Contains("apex6:170:100:") && arguments.Contains("apex5:100:100:") && arguments.Contains("apex4:100:100:"),
            "A per-game trigger strength was not limited per model.");
        Assert(settings.BuildLiveTuning("Alpha", "apex6").TriggerStrengthPercent == 170u &&
            settings.BuildLiveTuning("Alpha", "apex5").TriggerStrengthPercent == 100u,
            "The live trigger strength was not limited per model.");
        settings.GetControllerCalibration("apex6").TriggerStrengthPercent = 500;
        Assert(settings.GetControllerCalibration("apex6").TriggerStrengthPercent == 200, "The trigger strength exceeded 200%.");
    }

    private static void TestExtendedVibrationGate()
    {
        var serializer = new System.Web.Script.Serialization.JavaScriptSerializer();
        var settings = serializer.Deserialize<TraySettings>("{\"VibrationStrengthPercent\":150}");
        Assert(!settings.ExtendedVibrationAcknowledged && settings.MaxVibrationPercent("apex6") == 100 &&
            settings.MaxVibrationPercent("apex5") == 200 && settings.MaxVibrationPercent("apex4") == 200,
            "The extended vibration range was open before the warning was accepted.");
        Assert(settings.GetControllerCalibration("apex5").VibrationStrengthPercent == 150 &&
            settings.GetControllerCalibration("apex6").VibrationStrengthPercent == 100,
            "A legacy amplification reached the APEX 6 Pro before the warning was accepted.");
        settings.SetGameTuning("alpha", "Alpha", new GameTuning
        {
            TriggerStrengthPercent = 50, VibrationStrengthPercent = 160, HapticThresholdPercent = 0
        });
        Assert(settings.BuildLiveTuning("Alpha", "apex6").VibrationStrengthPercent == 100u &&
            settings.BuildControllerCalibrationArguments(settings.GetGameTuning("alpha")).Contains("apex6:50:100:"),
            "A per-game amplification reached the APEX 6 Pro before the warning was accepted.");

        settings.ExtendedVibrationAcknowledged = true;
        Assert(settings.MaxVibrationPercent("apex6") == 200, "Accepting the warning did not open the range.");
        Assert(settings.BuildLiveTuning("Alpha", "apex6").VibrationStrengthPercent == 160u &&
            settings.BuildControllerCalibrationArguments(settings.GetGameTuning("alpha")).Contains("apex6:50:160:"),
            "A per-game amplification was not applied to the APEX 6 Pro after the warning.");
        var a6 = settings.GetControllerCalibration("apex6");
        a6.VibrationStrengthPercent = 150;
        Assert(settings.BuildLiveTuning("Beta", "apex6").VibrationStrengthPercent == 150u &&
            settings.BuildControllerCalibrationArguments().Contains("apex6:100:150:"),
            "The extended APEX 6 Pro vibration did not reach the engine.");
        a6.VibrationStrengthPercent = 500;
        Assert(settings.GetControllerCalibration("apex6").VibrationStrengthPercent == 200,
            "The extended APEX 6 Pro vibration exceeded 200%.");

        var restored = serializer.Deserialize<TraySettings>(serializer.Serialize(settings));
        Assert(restored.ExtendedVibrationAcknowledged &&
            restored.GetControllerCalibration("apex6").VibrationStrengthPercent == 200,
            "The accepted warning did not survive persistence.");
        var edited = serializer.Deserialize<TraySettings>(
            "{\"ControllerCalibrations\":{\"apex6\":{\"VibrationStrengthPercent\":150}}}");
        Assert(!edited.ExtendedVibrationAcknowledged &&
            edited.GetControllerCalibration("apex6").VibrationStrengthPercent == 100,
            "A stored extended value applied although the warning was never accepted.");
        edited = serializer.Deserialize<TraySettings>(
            "{\"ExtendedVibrationAcknowledged\":true,\"ControllerCalibrations\":{\"apex6\":{\"VibrationStrengthPercent\":150}}}");
        Assert(edited.GetControllerCalibration("apex6").VibrationStrengthPercent == 150,
            "A stored extended value was dropped although the warning was accepted.");

        Assert(TraySettings.CrossesExtendedVibration("apex6", 100, 105) &&
            TraySettings.CrossesExtendedVibration("apex6", 30, 200) &&
            TraySettings.CrossesExtendedVibration("apex6", 80, 120) &&
            !TraySettings.CrossesExtendedVibration("apex6", 105, 110) &&
            !TraySettings.CrossesExtendedVibration("apex6", 150, 100) &&
            !TraySettings.CrossesExtendedVibration("apex6", 90, 100) &&
            !TraySettings.CrossesExtendedVibration("apex6", 150, 150) &&
            !TraySettings.CrossesExtendedVibration("apex5", 100, 150) &&
            !TraySettings.CrossesExtendedVibration("apex4", 100, 200) &&
            !TraySettings.CrossesExtendedVibration(null, 100, 150),
            "The confirmation did not appear exactly when the APEX 6 Pro slider goes above 100%.");
    }

    private static void TestExtendedVibrationLocalization()
    {
        var root = Path.GetFullPath(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "..", "..", ".."));
        var directory = Path.Combine(root, "ApexSenseBridgeTray", "Resources", "Languages");
        var serializer = new System.Web.Script.Serialization.JavaScriptSerializer { MaxJsonLength = int.MaxValue };
        var english = serializer.Deserialize<Dictionary<string, object>>(File.ReadAllText(Path.Combine(directory, "en.json"), Encoding.UTF8));
        var keys = new[] { "Loc_VibrationExtendedWarning", "Loc_VibrationExtendedConfirm", "Loc_Continue", "Loc_VibrationStrengthHint" };
        foreach (var language in new[] { "en", "es", "fr", "ja", "ko", "pt", "ru", "vi", "zh" })
        {
            var entries = serializer.Deserialize<Dictionary<string, object>>(
                File.ReadAllText(Path.Combine(directory, language + ".json"), Encoding.UTF8));
            foreach (var key in keys)
            {
                object value;
                Assert(entries.TryGetValue(key, out value) && !string.IsNullOrWhiteSpace(value as string),
                    language + " has no " + key + ".");
                Assert(!((string)value).Contains("\n") && !((string)value).Contains("\r"),
                    language + " has a multi-line " + key + ".");
                Assert(language == "en" || (string)value != (string)english[key],
                    language + " reuses the English " + key + ".");
            }
            Assert(((string)entries["Loc_VibrationStrengthHint"]).Contains("200"),
                language + " does not describe the extended range.");
            Assert(((string)entries["Loc_VibrationExtendedConfirm"]).Contains("100"),
                language + " does not name the 100% threshold in the confirmation.");
        }
        var window = File.ReadAllText(Path.Combine(root, "ApexSenseBridgeTray", "GameListWindow.xaml"), Encoding.UTF8);
        Assert(window.Contains("{DynamicResource Loc_VibrationExtendedWarning}") &&
            window.Contains("x:Name=\"TxtVibrationExtendedWarning\"") && window.Contains("x:Name=\"TxtGameVibrationWarning\""),
            "The settings window does not show the extended vibration warning.");
        var dialog = File.ReadAllText(Path.Combine(root, "ApexSenseBridgeTray", "ExtendedVibrationWindow.xaml"), Encoding.UTF8);
        Assert(dialog.Contains("{DynamicResource Loc_VibrationExtendedConfirm}") &&
            dialog.Contains("{DynamicResource Loc_Continue}") && dialog.Contains("{DynamicResource Loc_Cancel}"),
            "The confirmation window does not use the Continue and Cancel texts.");
        var project = File.ReadAllText(Path.Combine(root, "ApexSenseBridgeTray", "ApexSenseBridgeTray.csproj"), Encoding.UTF8);
        Assert(project.Contains("ExtendedVibrationWindow.xaml\"") && project.Contains("ExtendedVibrationWindow.xaml.cs\""),
            "The confirmation window is not part of the Tray project.");
    }

    private static string DescribeBattery(ControllerBattery battery)
    {
        return battery == null ? "none" : battery.Percent + (battery.Charging ? "+" : "");
    }

    private static void TestControllerBatteryReadings()
    {
        Func<string, string> identity = text => DescribeBattery(ControllerBattery.FromIdentity(text));
        const string dongle = "Verified: Apex 6 Pro (k6)\r\nConnection: dongle (raw 1)\r\n";
        const string wired = "Verified: Apex 5 (k5)\r\nConnection: wired (raw 1)\r\n";
        Assert(identity(dongle + "Battery level: 8 (80%)\r\nAdaptive triggers: yes\r\n") == "80" &&
               identity(dongle + "Battery level: 2 (20%) (charging)\r\n") == "20+" &&
               identity(wired + "Battery level: 3 (60%)\r\n") == "60+" &&
               identity(wired + "Battery level: 5 (100%) (charging)\r\n") == "100",
            "The battery line of the identity check was not read.");
        Assert(identity(dongle + "Battery level: not reported by the controller\r\n") == "none" &&
               identity(dongle + "Battery level: 9 (140%)\r\n") == "none" &&
               identity(dongle) == "none" && identity("") == "none" && identity(null) == "none",
            "A controller that reports no battery level was given one.");
        Assert(DescribeBattery(ControllerBattery.FromSessionState(0)) == "none" &&
               DescribeBattery(ControllerBattery.FromSessionState(0x150)) == "none" &&
               DescribeBattery(ControllerBattery.FromSessionState(0x2FF)) == "none" &&
               DescribeBattery(ControllerBattery.FromSessionState(0x250)) == "80" &&
               DescribeBattery(ControllerBattery.FromSessionState(0x314)) == "20+",
            "The battery state of the engine was not decoded.");

        var token = Guid.NewGuid().ToString("N");
        var session = new BridgeSession.SessionInfo { Token = token, Phase = SessionPhase.Ready };
        Assert(ControllerBattery.ReadSession(null) == null && ControllerBattery.ReadSession(session) == null &&
               ControllerBattery.ReadSession(new BridgeSession.SessionInfo { Phase = SessionPhase.Ready }) == null,
            "A session without a live channel reported a battery level.");
        using (var mapping = System.IO.MemoryMappedFiles.MemoryMappedFile.CreateNew(
            SessionTuningClient.MappingName(token), 128))
        using (var view = mapping.CreateViewAccessor(0, 128))
        {
            view.Write(0, 0x54425341u);
            view.Write(4, 1u);
            Assert(ControllerBattery.ReadSession(session) == null, "An engine without battery support reported a level.");
            view.Write(88, 0x33Cu);
            Assert(DescribeBattery(ControllerBattery.ReadSession(session)) == "60+", "The live battery level was not read.");
            session.Stages = BridgeSession.PhysicalLostStage;
            Assert(ControllerBattery.ReadSession(session) == null, "A lost controller kept its battery level.");
            session.Stages = 0;
            session.Phase = SessionPhase.Starting;
            Assert(ControllerBattery.ReadSession(session) == null, "A starting session reported a battery level.");
        }

        var directory = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "..", "..", "..", "ApexSenseBridgeTray", "Resources", "Languages");
        foreach (var file in Directory.GetFiles(directory, "*.json"))
        {
            var words = new System.Web.Script.Serialization.JavaScriptSerializer()
                .Deserialize<Dictionary<string, string>>(File.ReadAllText(file, Encoding.UTF8));
            Assert(words["Loc_HeaderBattery"].Contains("{0}") && words["Loc_HeaderBatteryCharging"].Contains("{0}") &&
                   words["Loc_HeaderBattery"] != words["Loc_HeaderBatteryCharging"],
                "The battery text is incomplete in " + Path.GetFileName(file) + ".");
        }
    }

    private static void TestControllerBatteryDetection()
    {
        Func<int, bool, ControllerBattery> level = (percent, charging) =>
            ControllerBattery.FromSessionState(0x200u | (charging ? 0x100u : 0u) | (uint)percent);
        string listing = "path-a", state = null;
        long now = 0;
        int reads = 0, changes = 0;
        bool owner = false;
        BridgeSession.SessionInfo active = null;
        ControllerBattery live = null;
        var answers = new Dictionary<string, ControllerIdentity>
        {
            { "path-a", new ControllerIdentity { Model = "apex6", Battery = level(80, false) } },
            { "path-b", new ControllerIdentity { Model = "apex5", Battery = level(40, true) } }
        };
        var detector = new ControllerDetectionService(
            delegate(out string fingerprint) { fingerprint = listing; return state; },
            index =>
            {
                reads++;
                return answers[ControllerDetectionService.SplitCandidates(listing)[index ?? 0]];
            },
            () => active, () => owner, session => session == null ? null : live, () => now, false);
        detector.BatteryChanged += () => changes++;
        Action<int> scan = count => { for (int i = 0; i < count; i++) detector.Scan(null); };
        Func<string> shown = () => DescribeBattery(detector.Battery);
        try
        {
            Assert(shown() == "none", "A battery level existed before any reading.");
            scan(10);
            Assert(shown() == "80" && reads == 1 && changes == 1, "The level did not come from the existing identity check.");
            answers["path-a"].Battery = level(70, true);
            now += ControllerDetectionService.ReverifyMilliseconds;
            scan(1);
            Assert(shown() == "70+" && reads == 2 && changes == 2, "The periodic identity check did not update the level.");

            state = "disconnected";
            scan(1);
            Assert(shown() == "70+", "One missed listing hid the level.");
            scan(ControllerDetectionService.DisconnectScans);
            Assert(shown() == "none" && detector.Controllers.Count == 0, "A disconnected controller kept its level.");

            state = null;
            answers["path-a"].Battery = null;
            scan(1);
            Assert(shown() == "none", "A controller that reports no level showed one.");
            answers["path-a"].Battery = level(70, false);
            now += ControllerDetectionService.ReverifyMilliseconds;
            scan(1);

            listing = "path-a\n\npath-b";
            state = ControllerDetectionService.Ambiguous;
            scan(1);
            Assert(shown() == "70", "A second controller changed the level of the selected one.");
            detector.Select("path-b");
            Assert(shown() == "40+", "Choosing the other controller kept the previous level.");

            int before = reads;
            now += ControllerDetectionService.ReverifyMilliseconds;
            active = new BridgeSession.SessionInfo { Phase = SessionPhase.Ready, Controller = "Apex 5 (k5)" };
            scan(1);
            Assert(shown() == "none" && reads == before, "A session without a level showed a stale one or queried the controller.");
            live = level(60, false);
            scan(5);
            Assert(shown() == "60" && reads == before, "The level of the running engine was not used alone.");
            detector.Select("path-a");
            Assert(shown() == "60", "The level of the bridged controller changed with the selection.");
            detector.Select("path-b");
            active = null;
            owner = true;
            scan(1);
            Assert(shown() == "none" && reads == before, "A session that cannot be read showed a level or queried the controller.");
            owner = false;
            answers["path-b"].Battery = level(50, false);
            scan(1);
            Assert(shown() == "50" && reads == before + 2, "The level was not read again after the session.");

            answers["path-b"].Model = "unavailable";
            now += ControllerDetectionService.ReverifyMilliseconds;
            scan(ControllerDetectionService.FailureScans);
            Assert(shown() == "none", "A controller that stopped answering kept its level.");

            int raised = changes;
            detector.Dispose();
            detector.Select("path-a");
            Assert(changes == raised, "A closed window still received battery changes.");
        }
        finally { detector.Dispose(); }
    }

    private static void TestSessionTuningClientProtocol()
    {
        var token = Guid.NewGuid().ToString("N");
        Assert(SessionTuningClient.Open(token) == null && SessionTuningClient.Open("short") == null &&
            SessionTuningClient.Open(null) == null, "A missing tuning mapping was opened.");
        using (var mapping = System.IO.MemoryMappedFiles.MemoryMappedFile.CreateNew(
            SessionTuningClient.MappingName(token), 128))
        using (var view = mapping.CreateViewAccessor(0, 128))
        {
            Assert(SessionTuningClient.Open(token) == null, "A mapping without the engine magic was accepted.");
            view.Write(0, 0x54425341u);
            view.Write(4, 1u);
            using (var client = SessionTuningClient.Open(token))
            {
                Assert(client != null, "A valid tuning mapping was refused.");
                Assert(client.ReadApplied() == null, "Applied state appeared before the engine published it.");
                Assert(client.Submit(new SessionTuningChange { VibrationStrengthPercent = 42, GripMute = true }),
                    "The first tuning request was not written.");
                Assert(view.ReadUInt32(8) == 2u && view.ReadUInt32(12) == 0xFFFFFFFFu &&
                    view.ReadUInt32(16) == 42u && view.ReadUInt32(20) == 1u && view.ReadUInt32(24) == 0xFFFFFFFFu &&
                    view.ReadUInt32(28) == 0xFFFFFFFFu && view.ReadUInt32(32) == 0xFFFFFFFFu,
                    "The first request did not match the engine layout.");
                Assert(client.Submit(new SessionTuningChange
                {
                    TriggerStrengthPercent = 10, TriggerEffectsOff = false, TouchpadProfile = 3, ApexProfileSlot = 2
                }), "The second tuning request was not written.");
                Assert(view.ReadUInt32(8) == 4u && view.ReadUInt32(12) == 10u && view.ReadUInt32(16) == 0xFFFFFFFFu &&
                    view.ReadUInt32(20) == 0xFFFFFFFFu && view.ReadUInt32(24) == 0u &&
                    view.ReadUInt32(28) == 3u && view.ReadUInt32(32) == 2u,
                    "Unspecified fields were not left unchanged, or the sequence did not advance by two.");
                view.Write(40, 1u);
                Assert(client.ReadApplied() == null, "A half-written applied state was returned.");
                view.Write(44, 4u);
                view.Write(48, 10u);
                view.Write(52, 42u);
                view.Write(56, 1u);
                view.Write(60, 0u);
                view.Write(64, 3u);
                view.Write(68, 2u);
                view.Write(72, 2000u);
                view.Write(76, 6u);
                view.Write(40, 2u);
                var applied = client.ReadApplied();
                Assert(applied != null && applied.RequestSequence == 4u && applied.TriggerStrengthPercent == 10u &&
                    applied.VibrationStrengthPercent == 42u && applied.GripMute && !applied.TriggerEffectsOff &&
                    applied.TouchpadProfile == 3u && applied.ApexProfileSlot == 2u && applied.SampleRateHz == 2000u &&
                    applied.ControllerModel == 6u, "The applied state was not read back correctly.");
                view.Write(68, 0xFFu);
                Assert(client.ReadApplied().ApexProfileSlot == null, "An unset APEX slot was reported as a slot.");
            }
        }
    }

    private sealed class FakeWidgetBackend : IWidgetBackend
    {
        public BridgeSession.SessionInfo Session;
        public SessionTuningState Applied;
        public bool Acknowledge = true;
        public readonly List<SessionTuningChange> Submitted = new List<SessionTuningChange>();

        public BridgeSession.SessionInfo ReadSession() { return Session; }

        public SessionTuningState ReadApplied(string token)
        {
            if (Applied == null) return null;
            return new SessionTuningState
            {
                RequestSequence = Applied.RequestSequence, TriggerStrengthPercent = Applied.TriggerStrengthPercent,
                VibrationStrengthPercent = Applied.VibrationStrengthPercent, GripMute = Applied.GripMute,
                TriggerEffectsOff = Applied.TriggerEffectsOff, TouchpadProfile = Applied.TouchpadProfile,
                ApexProfileSlot = Applied.ApexProfileSlot, SampleRateHz = Applied.SampleRateHz,
                ControllerModel = Applied.ControllerModel
            };
        }

        public bool Submit(string token, SessionTuningChange change)
        {
            Submitted.Add(change);
            if (Acknowledge)
            {
                if (change.TriggerStrengthPercent.HasValue) Applied.TriggerStrengthPercent = change.TriggerStrengthPercent.Value;
                if (change.VibrationStrengthPercent.HasValue) Applied.VibrationStrengthPercent = change.VibrationStrengthPercent.Value;
                if (change.GripMute.HasValue) Applied.GripMute = change.GripMute.Value;
                if (change.TriggerEffectsOff.HasValue) Applied.TriggerEffectsOff = change.TriggerEffectsOff.Value;
                if (change.TouchpadProfile.HasValue) Applied.TouchpadProfile = change.TouchpadProfile.Value;
                Applied.RequestSequence += 2;
            }
            return true;
        }
    }

    private static Dictionary<string, object> WidgetReply(WidgetControlService service, string request)
    {
        return (Dictionary<string, object>)new System.Web.Script.Serialization.JavaScriptSerializer()
            .DeserializeObject(service.Handle(request));
    }

    private static FakeWidgetBackend NewWidgetBackend(string owner, uint model)
    {
        return new FakeWidgetBackend
        {
            Session = new BridgeSession.SessionInfo
            {
                Token = new string('a', 32), Owner = owner, Game = "Alpha", Profile = "standard / APEX 2",
                Controller = "Apex 6 Pro", Phase = SessionPhase.Ready
            },
            Applied = new SessionTuningState
            {
                RequestSequence = 2, TriggerStrengthPercent = 100, VibrationStrengthPercent = 100,
                ApexProfileSlot = null, SampleRateHz = 2000, ControllerModel = model
            }
        };
    }

    private static int widgetPersistCalls;

    private static void TestWidgetControlService()
    {
        widgetPersistCalls = 0;
        var settings = new TraySettings();
        var backend = new FakeWidgetBackend();
        var service = new WidgetControlService(backend, new TrayWidgetTuningStore(settings, title => "norm:" + title, () => widgetPersistCalls++),
            profile => profile == "spider-man-2" ? new object[] { new Dictionary<string, object> { { "buttons", new[] { "View" } }, { "hold", true }, { "output", "SwipeLeft" } } } : new object[0], null, () => "fr");

        var reply = WidgetReply(service, "{\"cmd\":\"status\"}");
        Assert((bool)reply["ok"] && !(bool)reply["active"] && (string)reply["phase"] == "Stopped",
            "A status without a session was not reported as stopped.");
        Assert(!(bool)WidgetReply(service, "not json")["ok"] && (string)WidgetReply(service, "not json")["error"] == "bad_request",
            "Garbage was accepted as a request.");
        Assert((string)WidgetReply(service, "{\"cmd\":\"explode\"}")["error"] == "unknown_command", "An unknown command was accepted.");
        Assert((string)WidgetReply(service, "{\"cmd\":\"set\",\"trigger\":10}")["error"] == "no_session",
            "A change without a session was accepted.");

        backend = NewWidgetBackend("Tray", 6);
        backend.Applied.TouchpadProfile = 2;
        service = new WidgetControlService(backend, new TrayWidgetTuningStore(settings, title => "norm:" + title, () => widgetPersistCalls++),
            profile => profile == "spider-man-2" ? new object[] { new Dictionary<string, object> { { "buttons", new[] { "View" } }, { "hold", true }, { "output", "SwipeLeft" } } } : new object[0], null, () => "fr");
        reply = WidgetReply(service, "{\"cmd\":\"status\"}");
        var tuning = (Dictionary<string, object>)reply["tuning"];
        Assert((string)reply["language"] == "fr", "The Tray language was not sent to the widget.");
        Assert((bool)reply["active"] && (string)reply["phase"] == "Ready" && (string)reply["owner"] == "Tray" &&
            (string)reply["game"] == "Alpha" && (bool)reply["canSave"], "The active session status was incomplete.");
        Assert((int)tuning["trigger"] == 100 && (int)tuning["maxVibration"] == 100 && (int)tuning["model"] == 6 &&
            (string)tuning["touchpadProfileName"] == "spider-man-2" && tuning["slot"] == null, "The tuning state was wrong.");
        var remap = (Dictionary<string, object>)((object[])reply["remaps"])[0];
        Assert(((object[])reply["remaps"]).Length == 1 && (bool)remap["hold"] && (string)remap["output"] == "SwipeLeft" && ((object[])remap["buttons"])[0].ToString() == "View" && ((object[])reply["profiles"]).Length == 8,
            "The profile and remap lists were wrong.");

        reply = WidgetReply(service, "{\"cmd\":\"set\",\"trigger\":60,\"vibration\":50,\"gripMute\":true,\"touchpadProfile\":3}");
        Assert((bool)reply["ok"] && (bool)reply["acknowledged"] && !(bool)reply["saved"], "A valid change failed.");
        var change = backend.Submitted[backend.Submitted.Count - 1];
        Assert(change.TriggerStrengthPercent == 60u && change.VibrationStrengthPercent == 50u && change.GripMute == true &&
            change.TouchpadProfile == 3u && change.TriggerEffectsOff == null, "The submitted change did not match the request.");
        tuning = (Dictionary<string, object>)reply["tuning"];
        Assert((int)tuning["trigger"] == 60 && (bool)tuning["gripMute"] && (int)tuning["touchpadProfile"] == 3,
            "The reply did not carry the applied state.");

        var submittedBefore = backend.Submitted.Count;
        Assert((string)WidgetReply(service, "{\"cmd\":\"set\",\"trigger\":150,\"vibration\":101,\"touchpadProfile\":99,\"gripMute\":\"yes\"}")["error"] == "nothing_to_set" &&
            backend.Submitted.Count == submittedBefore, "Out-of-range or mistyped values were submitted.");
        Assert(WidgetReply(service, "{\"cmd\":\"set\",\"vibration\":150,\"triggerEffectsOff\":true}").ContainsKey("acknowledged") &&
            backend.Submitted[backend.Submitted.Count - 1].VibrationStrengthPercent == null &&
            backend.Submitted[backend.Submitted.Count - 1].TriggerEffectsOff == true, "An APEX 6 vibration above 100 was accepted.");

        var calibration = settings.GetControllerCalibration("apex6");
        calibration.HapticThresholdPercent = 0;
        reply = WidgetReply(service, "{\"cmd\":\"set\",\"trigger\":40,\"vibration\":70,\"save\":true}");
        var saved = settings.GetGameTuning("norm:Alpha");
        Assert((bool)reply["saved"] && saved != null && saved.TriggerStrengthPercent == 40 && saved.VibrationStrengthPercent == 70 &&
            saved.HapticThresholdPercent == 0 && settings.GetGameTuning("Alpha") != null,
            "A saved change did not become the per-game tuning.");
        Assert(widgetPersistCalls == 1, "A saved change did not persist exactly once through the injected hook.");

        backend.Acknowledge = false;
        reply = WidgetReply(service, "{\"cmd\":\"set\",\"trigger\":30}");
        Assert((bool)reply["ok"] && !(bool)reply["acknowledged"], "A missing acknowledgement was reported as applied.");

        var other = NewWidgetBackend("Playnite", 5);
        var otherSettings = new TraySettings();
        var otherService = new WidgetControlService(other, new TrayWidgetTuningStore(otherSettings, title => title, () => widgetPersistCalls++), null, null, () => "fr");
        reply = WidgetReply(otherService, "{\"cmd\":\"status\"}");
        Assert(!(bool)reply["canSave"] && ((object[])reply["remaps"]).Length == 0, "A Playnite session was offered persistence.");
        reply = WidgetReply(otherService, "{\"cmd\":\"set\",\"vibration\":180,\"save\":true}");
        Assert((bool)reply["ok"] && !(bool)reply["saved"] && otherSettings.GetGameTuning("Alpha") == null &&
            other.Submitted[0].VibrationStrengthPercent == 180u && widgetPersistCalls == 1,
            "A Playnite session wrote Tray settings, or the APEX 5 limit was wrong.");
    }

    private static void TestWidgetControlServer()
    {
        var sid = WidgetControlServer.DeriveAppContainerSid("ReynArts.ApexSenseBridgeWidget_tcqvdfrmphh62");
        Assert(sid != null && sid.Value.StartsWith("S-1-15-2-"), "The widget package SID could not be derived.");
        Assert(WidgetControlServer.DeriveAppContainerSid(string.Empty) == null, "An empty package name produced a SID.");

        var backend = NewWidgetBackend("Tray", 6);
        var service = new WidgetControlService(backend, null, null, null, null);
        var pipeName = "ASB.Test." + Guid.NewGuid().ToString("N");
        using (var server = new WidgetControlServer(service, pipeName, WidgetControlServer.KnownPackageFamilies))
        {
            var rules = server.BuildSecurity().GetAccessRules(true, false, typeof(System.Security.Principal.SecurityIdentifier));
            Assert(rules.Count == 3, "The pipe access list should hold the user, the widget package and a network deny.");
            server.Start();
            for (var attempt = 0; attempt < 2; attempt++)
            {
                using (var client = new System.IO.Pipes.NamedPipeClientStream(".", pipeName, System.IO.Pipes.PipeDirection.InOut))
                {
                    client.Connect(3000);
                    var bytes = Encoding.UTF8.GetBytes("{\"cmd\":\"status\"}\n");
                    client.Write(bytes, 0, bytes.Length);
                    client.Flush();
                    var line = new System.IO.StreamReader(client, Encoding.UTF8).ReadLine();
                    var reply = (Dictionary<string, object>)new System.Web.Script.Serialization.JavaScriptSerializer().DeserializeObject(line);
                    Assert((bool)reply["ok"] && (bool)reply["active"] && (string)reply["game"] == "Alpha",
                        "The pipe server did not answer a status request.");
                }
            }
        }
    }

    private static void TestWidgetPackageLocator()
    {
        const string family = "ReynArts.ApexSenseBridgeWidget_tcqvdfrmphh62";
        Assert(WidgetPackageLocator.FamilyFromFullName("ReynArts.ApexSenseBridgeWidget_1.0.3.0_x64__tcqvdfrmphh62") == family,
            "A widget package full name did not give its family name.");
        Assert(WidgetPackageLocator.FamilyFromFullName("reynarts.apexsensebridgewidget_2.0.0.0_x64__abcdefghjkmnp") == "reynarts.apexsensebridgewidget_abcdefghjkmnp",
            "A package from another publisher was not recognized by its name.");
        foreach (var rejected in new[]
        {
            null, string.Empty, "garbage",
            "ReynArts.ApexSenseBridgeWidgetEvil_1.0.0.0_x64__tcqvdfrmphh62",
            "Other.App_1.0.0.0_x64__tcqvdfrmphh62",
            "ReynArts.ApexSenseBridgeWidget_1.0.0.0_x64_tcqvdfrmphh62",
            "ReynArts.ApexSenseBridgeWidget_1.0.0.0_x64__TCQVDFRMPHH62",
            "ReynArts.ApexSenseBridgeWidget_1.0.0.0_x64__short",
            "ReynArts.ApexSenseBridgeWidget_1.0.0.0_x64__tcqvdfrmphh62x"
        })
        {
            Assert(WidgetPackageLocator.FamilyFromFullName(rejected) == null, "A package full name was wrongly accepted: " + rejected);
        }
        var families = WidgetPackageLocator.FamiliesFromFullNames(new[]
        {
            "ReynArts.ApexSenseBridgeWidget_1.0.3.0_x64__tcqvdfrmphh62",
            "ReynArts.ApexSenseBridgeWidget_1.0.4.0_x64__tcqvdfrmphh62",
            "ReynArts.ApexSenseBridgeWidget_1.0.0.0_x64__abcdefghjkmnp",
            "Microsoft.Something_1.0.0.0_x64__8wekyb3d8bbwe"
        });
        Assert(families.Length == 2 && families[0] == family && families[1] == "ReynArts.ApexSenseBridgeWidget_abcdefghjkmnp",
            "Duplicate versions were not folded into one family each.");
        Assert(WidgetPackageLocator.FindFamilies() != null, "Reading the installed packages failed outright.");

        var service = new WidgetControlService(NewWidgetBackend("Tray", 6), null, null, null, null);
        using (var withKnownOnly = new WidgetControlServer(service, "ASB.Test." + Guid.NewGuid().ToString("N"), WidgetControlServer.KnownPackageFamilies))
        using (var withDiscovered = new WidgetControlServer(service, "ASB.Test." + Guid.NewGuid().ToString("N"),
            WidgetControlServer.KnownPackageFamilies, () => new[] { family, "ReynArts.ApexSenseBridgeWidget_abcdefghjkmnp" }))
        {
            var sidType = typeof(System.Security.Principal.SecurityIdentifier);
            Assert(withKnownOnly.BuildSecurity().GetAccessRules(true, false, sidType).Count == 3, "The fixed access list changed.");
            Assert(withDiscovered.BuildSecurity().GetAccessRules(true, false, sidType).Count == 4,
                "A discovered package family was not added once to the access list.");
        }
    }
    private static Dictionary<string, object> AskWidgetPipe(string pipeName, string request)
    {
        using (var client = new System.IO.Pipes.NamedPipeClientStream(".", pipeName, System.IO.Pipes.PipeDirection.InOut))
        {
            client.Connect(3000);
            var bytes = Encoding.UTF8.GetBytes(request + "\n");
            client.Write(bytes, 0, bytes.Length);
            client.Flush();
            var line = new System.IO.StreamReader(client, Encoding.UTF8).ReadLine();
            return (Dictionary<string, object>)new System.Web.Script.Serialization.JavaScriptSerializer().DeserializeObject(line);
        }
    }

    private static void TestWidgetBrokerLease()
    {
        var pipeName = "ASB.Test.Lease." + Guid.NewGuid().ToString("N");
        var first = new WidgetControlService(NewWidgetBackend("Playnite", 6), null, null, null, () => "first");
        var second = new WidgetControlService(NewWidgetBackend("Tray", 6), null, null, null, () => "second");
        using (var firstServer = new WidgetControlServer(first, pipeName, new string[0]))
        using (var secondServer = new WidgetControlServer(second, pipeName, new string[0]))
        {
            firstServer.Start();
            Assert((string)AskWidgetPipe(pipeName, "{\"cmd\":\"status\"}")["language"] == "first", "The first broker did not serve.");
            secondServer.Start();
            Thread.Sleep(1300);
            for (var attempt = 0; attempt < 3; attempt++)
            {
                Assert((string)AskWidgetPipe(pipeName, "{\"cmd\":\"status\"}")["language"] == "first",
                    "A second broker served while the first still held the lease.");
            }
            firstServer.Dispose();
            var tookOver = false;
            var deadline = DateTime.UtcNow.AddSeconds(6);
            while (DateTime.UtcNow < deadline && !tookOver)
            {
                try { tookOver = (string)AskWidgetPipe(pipeName, "{\"cmd\":\"status\"}")["language"] == "second"; }
                catch (Exception) { Thread.Sleep(200); }
            }
            Assert(tookOver, "The waiting broker did not take over after the first one stopped.");
        }

        var noStore = new WidgetControlService(NewWidgetBackend("Tray", 6), null, null, null, null);
        var reply = WidgetReply(noStore, "{\"cmd\":\"status\"}");
        Assert(!(bool)reply["canSave"], "A broker without a settings store offered persistence.");
        reply = WidgetReply(noStore, "{\"cmd\":\"set\",\"trigger\":20,\"save\":true}");
        Assert((bool)reply["ok"] && !(bool)reply["saved"], "A broker without a settings store reported a save.");
    }
    private static void TestWidgetBrokerYield()
    {
        var pipeName = "ASB.Test.Yield." + Guid.NewGuid().ToString("N");
        var guest = new WidgetControlService(NewWidgetBackend("Playnite", 6), null, null, null, () => "guest");
        var owner = new WidgetControlService(NewWidgetBackend("Tray", 6), null, null, null, () => "owner");
        using (var guestMayServe = new ManualResetEventSlim(true))
        using (var guestServer = new WidgetControlServer(guest, pipeName, new string[0], null, () => guestMayServe.IsSet))
        using (var ownerServer = new WidgetControlServer(owner, pipeName, new string[0]))
        {
            guestServer.Start();
            Assert((string)AskWidgetPipe(pipeName, "{\"cmd\":\"status\"}")["language"] == "guest", "The guest broker did not serve.");
            ownerServer.Start();
            Thread.Sleep(1300);
            Assert((string)AskWidgetPipe(pipeName, "{\"cmd\":\"status\"}")["language"] == "guest",
                "The owner served while the guest was still allowed to.");
            guestMayServe.Reset();
            var tookOver = false;
            var deadline = DateTime.UtcNow.AddSeconds(10);
            while (DateTime.UtcNow < deadline && !tookOver)
            {
                try { tookOver = (string)AskWidgetPipe(pipeName, "{\"cmd\":\"status\"}")["language"] == "owner"; }
                catch (Exception) { Thread.Sleep(200); }
            }
            Assert(tookOver, "The guest broker did not hand the pipe over when it was told to stop serving.");
            guestMayServe.Set();
            Thread.Sleep(1500);
            Assert((string)AskWidgetPipe(pipeName, "{\"cmd\":\"status\"}")["language"] == "owner",
                "The guest broker took the pipe back from a running owner.");
        }
    }
    private static void TestSessionStatusDiscovery()
    {
        // Real IPC with a child test process, never a controller/driver session.
        string error;
        var executable = Assembly.GetExecutingAssembly().Location;
        var discovery = "Local\\ASB.SessionTest." + Guid.NewGuid().ToString("N");
        var stages = new HashSet<uint>();
        using (var session = BridgeSession.TryStart(executable, "--fake-session --audio-routing --audio-output {speaker} --audio-gain 80", TimeSpan.FromSeconds(3), null, null, out error, "Alpha", "standard / APEX 2", discovery, status => stages.Add(status.Stages)))
        {
            Assert(session != null, "Fake IPC session failed: " + error);
            var info = BridgeSession.ReadActiveSession(discovery);
            Assert(info != null && info.Game == "Alpha" && info.Controller == "APEX test USB", "Active session discovery lost game/controller.");
            Assert(info.Phase == SessionPhase.Ready && info.Profile == "standard / APEX 2", "Active session phase/profile was wrong.");
            Assert(info.AudioRoute != null && info.AudioRoute.Speaker && !info.AudioRoute.Microphone &&
                   info.AudioRoute.SpeakerDeviceId == "{speaker}" && info.AudioRoute.SpeakerGainPercent == 80,
                "Active session discovery lost the audio route.");
            Assert(info.Stages == 15 && info.Interruption == 0, "External progress was not read from the token-scoped mapping.");
            Assert(stages.Contains(1) && stages.Contains(3) && stages.Contains(7) && stages.Contains(15), "Startup verification stages were lost.");
            Assert(session.StopAndWait(TimeSpan.FromSeconds(3)), "Graceful fake session shutdown failed.");
            Assert(session.ReadStatus().Phase == SessionPhase.Stopped, "Final session phase was lost.");
        }
        Assert(BridgeSession.ReadActiveSession(discovery) == null, "Disposed IPC session remained visible.");
        using (var failedSession = BridgeSession.TryStart(executable, "--fake-session --fail", TimeSpan.FromSeconds(3), null, null, out error))
            Assert(failedSession == null && error == "Isolation impossible (test).", "Initialization failure reason was lost.");
        var forcedCleanupLogged = false;
        using (var hungSession = BridgeSession.TryStart(
            executable, "--fake-session --ignore-stop", TimeSpan.FromMilliseconds(200),
            null, message => forcedCleanupLogged |= message.Contains("stale session"), out error))
        {
            Assert(hungSession == null, "A hung startup unexpectedly returned a session.");
        }
        Assert(forcedCleanupLogged,
            "A hung startup was not forcibly reaped after its cooperative stop timeout.");
    }

    private static void TestHidHideBusyDetection()
    {
        string[] executables;
        Assert(EngineSessionManager.TryParseHidHideBusy(
            "Temporary APEX isolation failed: HidHide is busy: DSX (DSX.exe), HidHide Configuration Client (HidHideClient.exe) are holding the HidHide control device. Close them or disable their HidHide integration, then retry.",
            out executables) && executables.Length == 2 && executables[0] == "DSX.exe" && executables[1] == "HidHideClient.exe",
            "The engine's HidHide busy error was not recognized.");
        Assert(EngineSessionManager.TryParseHidHideBusy("Temporary APEX isolation failed: HidHide is busy: another application is holding the HidHide control device (DSX, DS4Windows...).", out executables) && executables.Length == 0,
            "An unnamed HidHide busy error reported executables.");
        Assert(!EngineSessionManager.TryParseHidHideBusy("Temporary APEX isolation failed: HidHide is not installed.", out executables) && !EngineSessionManager.TryParseHidHideBusy(null, out executables),
            "An unrelated isolation failure was classified as HidHide busy.");

        const string filterMissing = "Temporary APEX isolation failed: HidHide filter missing: HidHide is not registered as an upper filter of the XnaComposite device class, so it cannot hide the APEX from games. Repair or reinstall HidHide, then restart Windows.";
        const string spaceStation = "Temporary APEX isolation failed: Space Station virtual gamepad unverified: driver service none, expected hidvirtualdriver, on ROOT\\GENITECH_VIRTUAL_GAMEPAD_DEVICE\\0001. Refusing temporary hiding: reinstall Flydigi Space Station, or remove that device in Device Manager, then retry.";
        Assert(EngineSessionManager.IsolationFailureKey(filterMissing) == "Loc_HidHideFilterMissing" &&
               !EngineSessionManager.TryParseHidHideBusy(filterMissing, out executables),
            "A missing HidHide class filter was not given its own message.");
        Assert(EngineSessionManager.IsolationFailureKey("Temporary APEX isolation failed: HidHide is in inverse mode, set by you or another application. " +
            "Turn inverse mode off in HidHide, then start the bridge again.") == "Loc_HidHideInverse", "HidHide's inverse mode was not explained.");
        Assert(EngineSessionManager.IsolationFailureKey(spaceStation) == "Loc_SpaceStationProxyUnverified" &&
               !EngineSessionManager.TryParseHidHideBusy(spaceStation, out executables),
            "An unverified Space Station virtual gamepad was presented as a HidHide failure.");
        Assert(EngineSessionManager.IsolationFailureKey("Temporary APEX isolation failed: HidHide is busy: DSX (DSX.exe) is holding the HidHide control device.") == null &&
               EngineSessionManager.IsolationFailureKey("Temporary APEX isolation failed: HidHide is not installed.") == null &&
               EngineSessionManager.IsolationFailureKey(null) == null &&
               EngineSessionManager.IsolationFailureKey(string.Empty) == null,
            "An unrelated isolation failure received a specific isolation message.");
    }

    private static void TestRecoveryPolicy()
    {
        var recovery = new SessionRecoveryState();
        Assert(!recovery.Offer("Alpha", "standard", 2, 0, 15), "A deliberate stop/generic failure offered recovery.");
        Assert(!recovery.Offer("Alpha", "standard", 2, 1, 7), "A startup failure offered runtime recovery.");
        Assert(!recovery.Offer("Alpha", "standard", 2, 99, 15), "An unknown interruption offered recovery.");
        Assert(recovery.Offer("Alpha", "standard", 2, 1, 15), "A confirmed physical disconnect did not offer recovery.");
        Assert(recovery.Pending && recovery.BlocksAutomaticActivation && !recovery.Resuming, "Recovery restarted without consent.");
        Assert(recovery.Game == "Alpha" && recovery.Profile == "standard" && recovery.ApexSlot == 2, "Recovery lost its original session context.");
        recovery.ControllerDetected(true);
        Assert(recovery.ControllerAvailable && recovery.Stages == 0, "Presence was incorrectly presented as verified isolation/readiness.");
        Assert(recovery.Begin() && !recovery.Begin(), "Duplicate recovery was accepted.");
        recovery.Observe(1); recovery.Observe(2);
        Assert(recovery.Stages == 3, "Observed recovery stages are not cumulative.");
        recovery.Dismiss();
        Assert(recovery.Pending && recovery.Resuming, "A running recovery was dismissed.");
        recovery.Complete(false);
        Assert(recovery.Pending && recovery.BlocksAutomaticActivation && !recovery.Recovered, "A failed recovery resumed automation or claimed success.");
        Assert(recovery.Begin() && recovery.Stages == 0, "A retry reused verification results from the failed attempt.");
        recovery.Observe(15); recovery.Complete(true);
        Assert(recovery.Recovered && !recovery.Pending && !recovery.BlocksAutomaticActivation, "Successful recovery stayed blocked.");
        var snapshot = recovery.Snapshot(); recovery.Clear();
        Assert(snapshot.Recovered && !recovery.Recovered, "Recovery snapshots mutate with the service state.");
        Assert(recovery.Offer("Alpha", "standard", 0, 2, 15, "Playnite"), "Virtual disconnection was not recognized.");
        Assert(!recovery.Begin() && recovery.Pending, "Tray took ownership of a Playnite recovery.");
        recovery.Dismiss();
        Assert(!recovery.Pending && recovery.BlocksAutomaticActivation, "Dismissing the notice silently restarted the bridge.");
        recovery.Clear();
        Assert(!recovery.BlocksAutomaticActivation && recovery.Game == null, "Closing the game left a pending recovery.");
        Assert(recovery.Offer("Alpha", "standard", 0, 3, 15), "Loss of input while the dongle remains attached did not offer recovery.");
        recovery.Clear();
        Assert(recovery.Offer("Alpha", "standard", 0, 4, 15) && recovery.BlocksAutomaticActivation,
            "A runtime APEX feedback-writer loss restarted the bridge automatically instead of offering recovery.");
        recovery.Clear();
        Assert(!recovery.Offer("Alpha", "standard", 0, 5, 15), "An unknown interruption offered recovery.");
        Assert(!recovery.Offer("Alpha", "standard", 0, 4, 7), "A startup failure offered runtime recovery.");
    }

    private static void TestInterruptedSessionRecovery()
    {
        string error;
        var executable = Assembly.GetExecutingAssembly().Location;
        var discovery = "Local\\ASB.RecoveryTest." + Guid.NewGuid().ToString("N");
        using (var session = BridgeSession.TryStart(executable, "--fake-session --disconnect", TimeSpan.FromSeconds(3), null, null, out error, "Alpha", "standard", discovery))
        {
            Assert(session != null, "Fake interrupted session did not start: " + error);
            var manager = new EngineSessionManager(() => executable, discovery, () => false);
            try
            {
                var flags = BindingFlags.Instance | BindingFlags.NonPublic;
                typeof(EngineSessionManager).GetField("activeSession", flags).SetValue(manager, session);
                typeof(EngineSessionManager).GetField("activeGameTitle", flags).SetValue(manager, "Alpha");
                typeof(EngineSessionManager).GetField("activeProfileName", flags).SetValue(manager, "standard");
                typeof(EngineSessionManager).GetField("activeApexSlot", flags).SetValue(manager, 3);
                WaitUntil(() => manager.Recovery.Pending, TimeSpan.FromSeconds(3), "Interrupted engine did not offer recovery.");
                Assert(!manager.IsSessionActive && manager.AutomaticActivationBlocked, "A dead session was retained or automatically retried.");
                Assert(manager.Recovery.ApexSlot == 3 && manager.LastReason.Contains("cleanup"), "Recovery lost the slot or masked a cleanup failure.");
                Assert(!manager.StartSession("Alpha", "standard", new TraySettings(), out error), "Automatic startup bypassed recovery consent.");
                Assert(manager.ResumeSession(new TraySettings(), out error), "Controlled recovery failed: " + error);
                Assert(manager.IsSessionActive && manager.Recovery.Recovered && !manager.AutomaticActivationBlocked, "Recovered session was not ready or remained blocked.");
                Assert(manager.Recovery.Stages == 15 && manager.ActiveProfile == "standard / APEX 3", "Resume lost verified stages or the original APEX slot.");
                manager.StopSession("Recovery test stopped");
                var state = (SessionRecoveryState)typeof(EngineSessionManager).GetField("recovery", flags).GetValue(manager);
                state.Offer("Alpha", "standard", 3, 1, 15);
                manager.DismissRecovery();
                Assert(manager.AutomaticActivationBlocked, "Dismissing the recovery restarted automation.");
                manager.StopSession("Game closed");
                Assert(!manager.AutomaticActivationBlocked, "Game shutdown did not clear the recovery gate.");
            }
            finally { manager.Dispose(); }
        }
        Assert(BridgeSession.ReadSessionStatus("invalid") == null, "Invalid status token was accepted.");
    }

    private static void TestExternalRecoveryOwnership()
    {
        string error;
        var executable = Assembly.GetExecutingAssembly().Location;
        var discovery = "Local\\ASB.ExternalRecoveryTest." + Guid.NewGuid().ToString("N");
        using (var session = BridgeSession.TryStart(executable, "--fake-session --disconnect", TimeSpan.FromSeconds(3), null, null, out error, "Alpha", "standard", discovery))
        {
            Assert(session != null, "Fake external session did not start: " + error);
            var info = BridgeSession.ReadActiveSession(discovery);
            info.Owner = "Playnite";
            using (var mapping = System.IO.MemoryMappedFiles.MemoryMappedFile.OpenExisting(discovery))
            using (var view = mapping.CreateViewAccessor())
            {
                var bytes = Encoding.UTF8.GetBytes(new System.Web.Script.Serialization.JavaScriptSerializer().Serialize(info));
                view.Write(0, 0); view.WriteArray(4, bytes, 0, bytes.Length); view.Write(0, bytes.Length);
            }
            var manager = new EngineSessionManager(() => executable, discovery, () => false);
            try
            {
                WaitUntil(() => manager.Recovery.Pending, TimeSpan.FromSeconds(3), "External interruption was not observed.");
                Assert(manager.Recovery.Owner == "Playnite" && manager.Recovery.Game == "Alpha", "External recovery lost its owner/game.");
                Assert(!manager.ResumeSession(new TraySettings(), out error) && !manager.IsSessionActive, "Tray took over a Playnite session.");
                Assert(manager.AutomaticActivationBlocked, "Automatic Tray activation took over an interrupted external session.");
            }
            finally { manager.Dispose(); }
        }
    }

    private static void TestControllerLostStatusMapping()
    {
        var lost = new BridgeSession.SessionInfo { Phase = SessionPhase.Ready, Stages = 31 };
        var steady = new BridgeSession.SessionInfo { Phase = SessionPhase.Ready, Stages = 15 };
        Assert(lost.ControllerLost && !steady.ControllerLost && !new BridgeSession.SessionInfo().ControllerLost,
            "The physical-lost progress bit was not exposed as ControllerLost.");
        var serializer = new System.Web.Script.Serialization.JavaScriptSerializer();
        var json = serializer.Serialize(lost);
        Assert(!json.Contains("ControllerLost") && serializer.Deserialize<BridgeSession.SessionInfo>(json).ControllerLost,
            "ControllerLost leaked into the discovery JSON or the stages no longer round-trip.");
        Assert(EngineSessionManager.SessionStatusKey("Ready", true, false) == "Loc_SessionControllerLost",
            "A ready session with a lost controller did not map to the waiting status.");
        Assert(EngineSessionManager.SessionStatusKey("Ready", false, false) == "Loc_SessionReady",
            "A ready session with its controller did not return to the normal status.");
        Assert(EngineSessionManager.SessionStatusKey("Stopping", true, false) == "Loc_SessionStopping" &&
               EngineSessionManager.SessionStatusKey("Failed", true, false) == "Loc_SessionFailed",
            "A stale lost bit overrode a session that is no longer ready.");
        Assert(EngineSessionManager.SessionStatusKey("Ready", true, true) == "Loc_SessionInterrupted",
            "A pending recovery was hidden by the waiting status.");
        Assert(EngineSessionManager.IsWaitingForController("Ready", true) && !EngineSessionManager.IsWaitingForController("Starting", true) &&
               !EngineSessionManager.IsWaitingForController("Ready", false),
            "The waiting-for-controller predicate is wrong.");

        var recovery = new SessionRecoveryState();
        Assert(recovery.Offer("Alpha", "standard", 2, 1, 31), "The lost bit changed which interruptions offer recovery.");
        Assert(recovery.Begin(), "Recovery could not begin.");
        recovery.Observe(16);
        Assert(recovery.Stages == 0, "Recovery observed the physical-lost bit as a verification stage.");
        recovery.Observe(31);
        Assert(recovery.Stages == 15, "Recovery stages no longer mask the physical-lost bit.");
        recovery.Clear();
        Assert(!recovery.Offer("Alpha", "standard", 2, 1, 23), "The lost bit stood in for the runtime-ready stage.");
    }

    private static void TestControllerLostLocalization()
    {
        var root = Path.GetFullPath(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "..", "..", ".."));
        var directory = Path.Combine(root, "ApexSenseBridgeTray", "Resources", "Languages");
        Assert(Directory.Exists(directory), "The language resources were not found.");
        var serializer = new System.Web.Script.Serialization.JavaScriptSerializer { MaxJsonLength = int.MaxValue };
        var english = serializer.Deserialize<Dictionary<string, object>>(File.ReadAllText(Path.Combine(directory, "en.json"), Encoding.UTF8));
        var languages = new[] { "en", "es", "fr", "ja", "ko", "pt", "ru", "vi", "zh" };
        foreach (var language in languages)
        {
            var path = Path.Combine(directory, language + ".json");
            Assert(File.Exists(path), language + ".json is missing.");
            var entries = serializer.Deserialize<Dictionary<string, object>>(File.ReadAllText(path, Encoding.UTF8));
            Assert(entries.Count == english.Count && english.Keys.All(entries.ContainsKey),
                language + ".json does not define exactly the English key set.");
            foreach (var key in new[] { "Loc_SessionControllerLost", "Loc_SessionControllerLostHint" })
            {
                var text = entries[key] as string;
                Assert(!string.IsNullOrWhiteSpace(text), language + " has an empty " + key + ".");
                Assert(language == "en" || text != (string)english[key], language + " reuses the English text for " + key + ".");
            }
        }
    }

    private static void TestControllerLostIsNotAFailure()
    {
        var executable = Assembly.GetExecutingAssembly().Location;
        var discovery = "Local\\ASB.ControllerLostTest." + Guid.NewGuid().ToString("N");
        var signalName = "Local\\ASB.ControllerLostSignal." + Guid.NewGuid().ToString("N");
        using (var signal = new EventWaitHandle(false, EventResetMode.ManualReset, signalName))
        {
            Environment.SetEnvironmentVariable("ASB_TEST_LOSS_EVENT", signalName);
            var manager = new EngineSessionManager(() => executable, discovery, () => false);
            try
            {
                int changes = 0, stops = 0, errors = 0;
                manager.StateChanged += () => Interlocked.Increment(ref changes);
                manager.SessionStopped += reason => Interlocked.Increment(ref stops);
                manager.SessionError += error => Interlocked.Increment(ref errors);
                string startError;
                Assert(manager.StartSession("Alpha", "standard", new TraySettings(), out startError), "Fake bridge session did not start: " + startError);
                Thread.Sleep(1200);
                Assert(manager.IsSessionActive && !manager.ControllerLost &&
                       EngineSessionManager.SessionStatusKey(manager.StateName, manager.ControllerLost, false) == "Loc_SessionReady",
                    "A healthy Tray-owned session was reported as waiting for its controller.");
                int baseline = Volatile.Read(ref changes);

                signal.Set();
                WaitUntil(() => manager.ControllerLost, TimeSpan.FromSeconds(3), "The Tray-owned session never reported the lost controller.");
                Thread.Sleep(1200);
                Assert(manager.IsSessionActive && manager.IsSessionHealthy && manager.StateName == "Ready",
                    "Losing the controller ended or degraded the still-running session.");
                Assert(EngineSessionManager.SessionStatusKey(manager.StateName, manager.ControllerLost, manager.Recovery.Pending && !manager.Recovery.Resuming) == "Loc_SessionControllerLost",
                    "The dashboard status for a lost controller is not the waiting status.");
                int unexpectedCode;
                string unexpectedReason;
                Assert(!manager.Recovery.Pending && !manager.AutomaticActivationBlocked && !manager.TryTakeUnexpectedExit(out unexpectedCode, out unexpectedReason),
                    "A lost controller was handled as a failure or offered recovery.");
                Assert(stops == 0 && errors == 0, "A lost controller raised a stop or error notification.");
                Assert(Volatile.Read(ref changes) == baseline + 1, "StateChanged did not fire exactly once when the flag was set.");

                signal.Reset();
                WaitUntil(() => !manager.ControllerLost, TimeSpan.FromSeconds(3), "The Tray-owned session never recovered from the lost controller.");
                Thread.Sleep(1200);
                Assert(EngineSessionManager.SessionStatusKey(manager.StateName, manager.ControllerLost, false) == "Loc_SessionReady" &&
                       manager.IsSessionActive && !manager.Recovery.Pending,
                    "The dashboard status did not return to normal when the controller came back.");
                Assert(Volatile.Read(ref changes) == baseline + 2, "StateChanged did not fire exactly once when the flag cleared.");
                Assert(stops == 0 && errors == 0, "Recovering the controller raised a stop or error notification.");

                signal.Set();
                WaitUntil(() => manager.ControllerLost, TimeSpan.FromSeconds(3), "A second loss was not reported.");
                manager.StopSession("Controller loss test stopped");
                Assert(!manager.ControllerLost && !manager.IsSessionActive, "Stopping a waiting session left the flag set.");
            }
            finally
            {
                manager.Dispose();
                Environment.SetEnvironmentVariable("ASB_TEST_LOSS_EVENT", null);
            }
        }
    }

    private static void TestControllerLostOnExternalSession()
    {
        string error;
        var executable = Assembly.GetExecutingAssembly().Location;
        var discovery = "Local\\ASB.ExternalControllerLostTest." + Guid.NewGuid().ToString("N");
        var signalName = "Local\\ASB.ExternalControllerLostSignal." + Guid.NewGuid().ToString("N");
        using (var signal = new EventWaitHandle(false, EventResetMode.ManualReset, signalName))
        {
            Environment.SetEnvironmentVariable("ASB_TEST_LOSS_EVENT", signalName);
            try
            {
                using (var session = BridgeSession.TryStart(executable, "--fake-session", TimeSpan.FromSeconds(3), null, null, out error, "Alpha", "standard", discovery))
                {
                    Assert(session != null, "Fake external session did not start: " + error);
                    var info = BridgeSession.ReadActiveSession(discovery);
                    info.Owner = "Playnite";
                    using (var mapping = System.IO.MemoryMappedFiles.MemoryMappedFile.OpenExisting(discovery))
                    using (var view = mapping.CreateViewAccessor())
                    {
                        var bytes = Encoding.UTF8.GetBytes(new System.Web.Script.Serialization.JavaScriptSerializer().Serialize(info));
                        view.Write(0, 0); view.WriteArray(4, bytes, 0, bytes.Length); view.Write(0, bytes.Length);
                    }
                    var manager = new EngineSessionManager(() => executable, discovery, () => false);
                    try
                    {
                        int changes = 0, stops = 0, errors = 0;
                        manager.StateChanged += () => Interlocked.Increment(ref changes);
                        manager.SessionStopped += reason => Interlocked.Increment(ref stops);
                        manager.SessionError += err => Interlocked.Increment(ref errors);
                        Thread.Sleep(1200);
                        Assert(!manager.ControllerLost && BridgeSession.ReadActiveSession(discovery).ControllerLost == false,
                            "A healthy external session was reported as waiting for its controller.");
                        int baseline = Volatile.Read(ref changes);

                        signal.Set();
                        WaitUntil(() => manager.ControllerLost, TimeSpan.FromSeconds(3), "The external session never reported the lost controller.");
                        var read = BridgeSession.ReadActiveSession(discovery);
                        Assert(read != null && read.Phase == SessionPhase.Ready && read.ControllerLost && read.Interruption == 0,
                            "The external lost-controller state was not read from the shared progress block.");
                        Thread.Sleep(1200);
                        Assert(!manager.Recovery.Pending && !manager.AutomaticActivationBlocked && !manager.IsSessionActive && stops == 0 && errors == 0,
                            "A lost controller on an external session was handled as a failure or offered recovery.");
                        Assert(Volatile.Read(ref changes) == baseline + 1, "StateChanged did not fire exactly once for the external flag.");

                        signal.Reset();
                        WaitUntil(() => !manager.ControllerLost, TimeSpan.FromSeconds(3), "The external session never recovered from the lost controller.");
                        Thread.Sleep(1200);
                        Assert(Volatile.Read(ref changes) == baseline + 2 && !manager.Recovery.Pending && stops == 0 && errors == 0,
                            "The external flag clearing was not reported exactly once or raised a failure.");

                        signal.Set();
                        WaitUntil(() => manager.ControllerLost, TimeSpan.FromSeconds(3), "A second external loss was not reported.");
                        Assert(session.StopAndWait(TimeSpan.FromSeconds(3)), "The fake external session did not stop.");
                        WaitUntil(() => !manager.ControllerLost, TimeSpan.FromSeconds(3), "A finished external session kept the waiting flag.");
                        Assert(!manager.Recovery.Pending && stops == 0, "A cleanly stopped external session offered recovery.");
                    }
                    finally { manager.Dispose(); }
                }
            }
            finally { Environment.SetEnvironmentVariable("ASB_TEST_LOSS_EVENT", null); }
        }
    }

    private static void TestModelChangeRestart()
    {
        var executable = Assembly.GetExecutingAssembly().Location;
        const string reason = "Physical APEX model changed (test).";
        Environment.SetEnvironmentVariable("ASB_TEST_FAKE_MODEL_CHANGE", reason);
        var manager = new EngineSessionManager(() => executable, "Local\\ASB.ModelChangeTest." + Guid.NewGuid().ToString("N"), () => false);
        try
        {
            string stoppedReason = null, error;
            int errors = 0, exitCode;
            manager.SessionError += value => Interlocked.Increment(ref errors);
            manager.SessionStopped += value => Volatile.Write(ref stoppedReason, value);
            Assert(manager.StartSession("Manual bridge", "standard", new TraySettings(), 2, out error),
                "The fake model-change session did not start: " + error);
            WaitUntil(() => Volatile.Read(ref stoppedReason) != null, TimeSpan.FromSeconds(5), "The model-change stop was not observed.");
            Assert(stoppedReason == reason && manager.StateName == "Stopped" && manager.LastReason == null && errors == 0,
                "A model change was reported as a failure.");
            Assert(!manager.Recovery.Pending && !manager.AutomaticActivationBlocked && manager.TakeControllerLoss() == null,
                "A model change offered crash recovery or blocked automatic activation.");
            string unexpected;
            Assert(!manager.TryTakeUnexpectedExit(out exitCode, out unexpected), "A model change counted as a failed game session.");
            var request = manager.TakeModelChange();
            Assert(request != null && request.ModelChanged && request.Title == "Manual bridge" &&
                   request.Profile == "standard" && request.ApexSlot == 2, "The session could not start again with the new model.");
            Assert(manager.TakeModelChange() == null, "The model change was handled twice.");

            var settings = new TraySettings { ForcedProfile = "standard" };
            bool ready = false;
            int starts = 0, failures = 0;
            using (var waiter = new BridgeControllerWaiter(settings, () => false, () => false, () => ready,
                (BridgeRequest value, out int code) => { starts++; code = 0; return true; }, null, () => failures++))
            {
                Assert(waiter.TryArm(request), "The new controller needs the wait option to be used.");
                Assert(waiter.Step() == BridgeControllerWaiter.StepResult.Waiting, "The bridge did not wait for the new controller.");
                ready = true;
                Assert(waiter.Step() == BridgeControllerWaiter.StepResult.Started && starts == 1, "The bridge did not start with the new controller.");
                ready = false;
                waiter.TryArm(request);
                for (int step = 1; step < BridgeControllerWaiter.ModelChangeSteps; step++) waiter.Step();
                Assert(waiter.IsWaiting && waiter.Step() == BridgeControllerWaiter.StepResult.Failed && failures == 1 &&
                       settings.ForcedProfile == "none", "The wait for the new controller never ends.");
            }
        }
        finally
        {
            Environment.SetEnvironmentVariable("ASB_TEST_FAKE_MODEL_CHANGE", null);
            manager.Dispose();
        }
    }

    private static void TestRecoveryCancelledDuringStartup()
    {
        var executable = Assembly.GetExecutingAssembly().Location;
        var discovery = "Local\\ASB.CancelRecoveryTest." + Guid.NewGuid().ToString("N");
        var manager = new EngineSessionManager(() => executable, discovery, () => false);
        try
        {
            var state = (SessionRecoveryState)typeof(EngineSessionManager).GetField("recovery", BindingFlags.Instance | BindingFlags.NonPublic).GetValue(manager);
            state.Offer("Alpha", "standard", 2, 1, 15);
            string error = null;
            var resume = System.Threading.Tasks.Task.Run(() => manager.ResumeSession(new TraySettings(), out error));
            WaitUntil(() => manager.StateName == "Starting", TimeSpan.FromSeconds(2), "Recovery never entered startup.");
            manager.StopSession("Game exited during recovery");
            Assert(resume.Wait(TimeSpan.FromSeconds(4)) && !resume.Result, "Recovery ignored cancellation during startup.");
            Assert(!manager.IsSessionActive && !manager.Recovery.Pending && !manager.AutomaticActivationBlocked, "Cancelled recovery left an active engine or a stale gate.");
        }
        finally { manager.Dispose(); }
    }

    private static void TestRecoveryGameLifetimeTracking()
    {
        var catalog = CreateGameList("{\"games\":[{\"title\":\"Alpha Game\",\"normalized\":\"alphagame\",\"profile\":\"standard\",\"adaptiveTriggers\":true}]}");
        var settings = new TraySettings();
        settings.SetGameExecutable("alphagame", @"C:\Fake\Alpha.exe");
        int launchAttempts = 0;
        var manager = new EngineSessionManager(() => { launchAttempts++; return null; }, "Local\\ASB.LifetimeTest." + Guid.NewGuid().ToString("N"), () => false);
        using (var monitor = new ProcessMonitorService(catalog, manager, null, settings, false))
        {
            try
            {
                var flags = BindingFlags.Instance | BindingFlags.NonPublic;
                var recovery = (SessionRecoveryState)typeof(EngineSessionManager).GetField("recovery", flags).GetValue(manager);
                recovery.Offer("Alpha Game", "standard", 0, 1, 15, "Playnite");
                var check = typeof(ProcessMonitorService).GetMethod("CheckCandidateProcess", flags);
                check.Invoke(monitor, new object[] { 1001u, "Alpha.exe", @"C:\Fake\Alpha.exe", 0L, null, "test", false });
                var tracker = (GameProcessSessionTracker)typeof(ProcessMonitorService).GetField("processSession", flags).GetValue(monitor);
                Assert(tracker.Contains(1001) && launchAttempts == 0, "Interrupted external game was not tracked without taking ownership.");
                tracker.Remove(1001, DateTime.UtcNow, TimeSpan.FromSeconds(2));
                check.Invoke(monitor, new object[] { 1002u, "Alpha.exe", @"C:\Fake\Alpha.exe", 0L, null, "test", false });
                Assert(tracker.Contains(1002) && !tracker.IsAwaitingReplacement && launchAttempts == 0, "PID handoff during recovery restarted or lost the session.");
                manager.DismissRecovery();
                tracker.Remove(1002, DateTime.UtcNow.AddSeconds(-3), TimeSpan.FromSeconds(2));
                bool stopped = (bool)typeof(ProcessMonitorService).GetMethod("TryStopExpiredSession", flags).Invoke(monitor, null);
                Assert(stopped && !manager.AutomaticActivationBlocked && !manager.Recovery.Pending && launchAttempts == 0, "Closing the interrupted game failed to clear recovery without launching an engine.");
            }
            finally { manager.Dispose(); }
        }
    }

    private static void TestXboxIconFinderSettings()
    {
        var settings = new TraySettings();
        Assert(!settings.XboxIcons && settings.XboxIconsSearchKeys.ToString() == "Ctrl + Shift + F9" &&
            settings.XboxIconsOriginalKeys.ToString() == "Ctrl + Shift + F10", "The icon finder has other defaults.");

        // key, Ctrl, Shift, Alt, usable
        foreach (var item in new[]
        {
            new object[] { 0x57, false, false, false, false }, new object[] { 0x57, false, true, false, false },
            new object[] { 0x57, true, false, false, true }, new object[] { 0x78, false, false, false, true },
            new object[] { 0x73, false, false, true, false }, new object[] { 0x5B, true, false, false, false },
            new object[] { 0x60, false, false, true, true }, new object[] { 0, true, true, false, false }
        })
        {
            var keys = new KeyCombination { Key = (int)item[0], Ctrl = (bool)item[1], Shift = (bool)item[2], Alt = (bool)item[3] };
            Assert(keys.IsUsable == (bool)item[4], keys + " is wrongly accepted or refused.");
        }

        settings.XboxIcons = true;
        settings.XboxIconsSearchKeys = new KeyCombination { Key = 0x4A, Ctrl = true, Alt = true };
        var serializer = new System.Web.Script.Serialization.JavaScriptSerializer();
        var restored = serializer.Deserialize<TraySettings>(serializer.Serialize(settings));
        Assert(restored.XboxIcons && restored.XboxIconsSearchKeys.ToString() == "Ctrl + Alt + J", "The chosen keys did not survive serialization.");
        Assert(XboxIconFinder.BuildSettings(restored, "ru") ==
            "{\"language\":\"ru\",\"search\":{\"key\":74,\"ctrl\":true,\"shift\":false,\"alt\":true,\"name\":\"Ctrl + Alt + J\"}," +
            "\"original\":{\"key\":121,\"ctrl\":true,\"shift\":true,\"alt\":false,\"name\":\"Ctrl + Shift + F10\"}}",
            "The engine would not understand the settings of the icon finder.");

        settings.XboxIconsSearchKeys = KeyCombination.CtrlShift(0x79);
        settings.XboxIconsOriginalKeys = KeyCombination.CtrlShift(0x79);
        settings.NormalizeXboxIconsKeys();
        Assert(!settings.XboxIconsOriginalKeys.SameAs(settings.XboxIconsSearchKeys), "One combination does two things.");
        settings.XboxIconsSearchKeys = null;
        settings.XboxIconsOriginalKeys = new KeyCombination();
        settings.NormalizeXboxIconsKeys();
        Assert(settings.XboxIconsSearchKeys.Key == 0x78 && settings.XboxIconsOriginalKeys.Key == 0x79, "Damaged keys were not replaced.");

        var builder = typeof(EngineSessionManager).GetMethod("BuildArguments", BindingFlags.Static | BindingFlags.NonPublic);
        var arguments = new Func<string, string>(game => (string)builder.Invoke(null, new object[] { "standard", settings, 0, game }));
        var list = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "xbox_icon_games.json");
        Assert(!File.Exists(list) && !arguments("Alpha").Contains("--xbox-icons"), "An engine without the icon finder was asked for it.");
        File.WriteAllText(list, "[]");
        try
        {
            Assert(arguments("Alpha").Contains(" --xbox-icons"), "The icon finder is not started.");
            settings.XboxIcons = false;
            Assert(!arguments("Beta").Contains("--xbox-icons"), "The icon finder is started although it is switched off.");
        }
        finally { File.Delete(list); }
    }

    private static void TestStartRetryPolicy()
    {
        var t0 = new DateTime(2026, 10, 19, 12, 0, 0, DateTimeKind.Utc);
        var policy = new StartRetryPolicy();
        Assert(policy.RecordFailure("alpha", 11, "Isolation failed", t0, 100) == StartRetryPolicy.RetryDelay && !policy.IsPaused("alpha"),
            "A first failure did not keep the normal retry delay.");
        Assert(policy.RecordFailure("alpha", 11, "Isolation failed", t0.AddSeconds(12), 101) == null &&
               policy.IsPaused("alpha") && policy.HasPausedGame,
            "Two identical failures of one game in two different processes did not stop automatic retries.");
        Assert(!policy.IsPaused("beta") && policy.RecordFailure("beta", 11, "Isolation failed", t0, 200) == StartRetryPolicy.RetryDelay,
            "A pause leaked to another game.");

        Assert(policy.RecordFailure("gamma", 11, "Isolation failed", t0, 300) == StartRetryPolicy.RetryDelay &&
               policy.RecordFailure("gamma", 11, "Isolation failed", t0.Add(StartRetryPolicy.IdenticalFailureWindow).AddSeconds(1), 301) ==
                   StartRetryPolicy.RetryDelay && !policy.IsPaused("gamma"),
            "Identical failures far apart counted as a restart loop.");

        Assert(policy.RecordFailure("delta", 11, "A", t0, 400) == StartRetryPolicy.RetryDelay &&
               policy.RecordFailure("delta", 11, "B", t0, 400) == StartRetryPolicy.RetryDelay &&
               policy.RecordFailure("delta", 12, "B", t0, 400) == StartRetryPolicy.RetryDelay && !policy.IsPaused("delta"),
            "Failures with a different message or exit code counted as identical.");
        Assert(policy.RecordFailure("delta", 12, "B", t0, 400) == null, "The latest identical failure pair did not pause.");

        Assert(policy.RecordFailure("eps", 3, "APEX identity check failed: asleep", t0, 500) == StartRetryPolicy.IdentityRetryDelay,
            "An identity check failure was not retried quickly.");
        Assert(policy.RecordFailure("eps", 3, "APEX identity check failed: busy", t0, 501) == StartRetryPolicy.RetryDelay,
            "An identity check failure got more than one quick retry.");
        Assert(policy.RecordFailure("eps", 3, "APEX identity check failed: busy", t0, 502) == StartRetryPolicy.RetryDelay && !policy.IsPaused("eps"),
            "Repeated identity check failures paused automatic starts.");
        Assert(policy.RecordFailure("zeta", 3, "APEX identity check failed: asleep", t0, 600) == StartRetryPolicy.IdentityRetryDelay,
            "An identity check failure was not retried quickly.");
        for (int i = 0; i < 10; i++)
            Assert(policy.RecordFailure("zeta", 3, "APEX identity check failed: asleep", t0, (uint)(601 + i)) == StartRetryPolicy.RetryDelay &&
                   !policy.IsPaused("zeta"),
                "Identical identity check failures paused automatic starts or repeated the quick retry.");
        Assert(policy.RecordFailure("zeta", 11, "Isolation failed", t0, 620) == StartRetryPolicy.RetryDelay &&
               policy.RecordFailure("zeta", 11, "Isolation failed", t0, 621) == null && policy.IsPaused("zeta"),
            "Other failures after an identity check failure did not pause.");
        Assert(policy.RecordFailure("zeta", 3, "APEX identity check failed: asleep", t0, 622) == StartRetryPolicy.RetryDelay && !policy.IsPaused("zeta"),
            "An identity check failure kept a previous pause.");
        Assert(StartRetryPolicy.IdentityRetryDelay == TimeSpan.FromSeconds(2), "The quick identity retry is not about 2 s.");

        DateTime retryAt;
        policy.RecordFailure("eta", 11, "A", t0, 700);
        Assert(policy.IsDeferred("eta", t0.AddSeconds(5), out retryAt) && retryAt == t0.Add(StartRetryPolicy.RetryDelay) &&
               !policy.IsDeferred("eta", t0.Add(StartRetryPolicy.RetryDelay), out retryAt),
            "Another process of a failed game was not held until the retry time.");
        Assert(policy.IsDeferred("alpha", t0.AddHours(1), out retryAt) && retryAt == DateTime.MaxValue,
            "A paused game was not held until Retry.");

        policy.Reset();
        Assert(!policy.HasPausedGame && !policy.HasEntries &&
               policy.RecordFailure("eps", 3, "APEX identity check failed: busy", t0, 500) == StartRetryPolicy.IdentityRetryDelay,
            "A manual retry did not clear the pause and quick-retry state.");

        Assert(!policy.ObserveController("unavailable", false) && !policy.ObserveController("apex5", false),
            "The first controller report counted as a change.");
        Assert(!policy.ObserveController("unavailable", true) && !policy.ObserveController("ambiguous", false) &&
               !policy.ObserveController("apex5", false),
            "A bridge start or an ambiguous scan counted as a controller change.");
        Assert(!policy.ObserveController("unavailable", false) && policy.ObserveController("apex5", false),
            "A controller that went unavailable and came back was not treated as a change.");
        Assert(policy.ObserveController("apex6", false) && policy.ObserveController("disconnected", false) &&
               !policy.ObserveController("disconnected", false),
            "A controller swap or disconnection was not detected.");

        var retained = new StartRetryPolicy();
        retained.RecordFailure("alpha", 11, "Isolation failed", t0, 800);
        retained.RecordFailure("alpha", 11, "Isolation failed", t0, 801);
        retained.Forget(800, t0);
        retained.Forget(801, t0.AddSeconds(1));
        retained.Retain(new HashSet<uint> { 4 }, t0.AddSeconds(29));
        Assert(retained.IsPaused("alpha"), "A launcher-to-game PID handoff released the pause of the game.");
        retained.Observe("alpha", 802);
        retained.Retain(new HashSet<uint> { 4, 802 }, t0.AddMinutes(2));
        Assert(retained.IsPaused("alpha"), "A paused game that is still running was forgotten.");
        retained.Retain(new HashSet<uint> { 4 }, t0.AddMinutes(3));
        retained.Retain(new HashSet<uint> { 4 }, t0.AddMinutes(3).Add(StartRetryPolicy.GameClosedDelay));
        Assert(!retained.IsPaused("alpha") && !retained.HasEntries &&
               retained.RecordFailure("alpha", 11, "Isolation failed", t0.AddMinutes(4), 803) == StartRetryPolicy.RetryDelay,
            "A game closed for longer than the closed delay kept its failure history.");
    }

    private static void TestAutomaticStartPause()
    {
        var catalog = CreateGameList("{\"games\":[{\"title\":\"Alpha Game\",\"normalized\":\"alphagame\",\"profile\":\"standard\",\"adaptiveTriggers\":true}]}");
        var settings = new TraySettings();
        settings.SetGameExecutable("alphagame", @"C:\Fake\Alpha.exe");
        int launchAttempts = 0;
        var manager = new EngineSessionManager(() => { launchAttempts++; return null; }, "Local\\ASB.RetryPauseTest." + Guid.NewGuid().ToString("N"), () => false);
        using (var monitor = new ProcessMonitorService(catalog, manager, null, settings, false))
        {
            try
            {
                var now = DateTime.UtcNow;
                monitor.retryClock = () => now;
                Action advance = () => now = now.Add(StartRetryPolicy.RetryDelay).AddSeconds(1);
                var flags = BindingFlags.Instance | BindingFlags.NonPublic;
                var check = typeof(ProcessMonitorService).GetMethod("CheckCandidateProcess", flags);
                var cooldowns = (Dictionary<uint, DateTime>)typeof(ProcessMonitorService).GetField("retryCooldowns", flags).GetValue(monitor);
                var paused = new List<string>();
                var reasons = new List<string>();
                monitor.AutomaticStartPaused += (title, reason) => { paused.Add(title); reasons.Add(reason); };
                Action<uint> attempt = pid => check.Invoke(monitor, new object[] { pid, "Alpha.exe", @"C:\Fake\Alpha.exe", 0L, null, "test", false });

                attempt(3001);
                Assert(launchAttempts == 1 && paused.Count == 0 && !monitor.HasPausedAutomaticStart, "A first start failure paused automatic starts.");
                Assert(cooldowns[3001] > now.AddSeconds(8), "A generic start failure lost the normal retry delay.");
                attempt(3001);
                Assert(launchAttempts == 1, "A failed start was retried during its cooldown.");
                attempt(3002);
                Assert(launchAttempts == 1 && cooldowns[3002] <= now.Add(StartRetryPolicy.RetryDelay),
                    "Another process of the same game bypassed the retry delay.");
                advance();
                attempt(3001);
                Assert(launchAttempts == 2 && paused.Count == 1 && paused[0] == "Alpha Game" && monitor.HasPausedAutomaticStart,
                    "Two identical start failures did not pause automatic starts with a notification.");
                Assert(!string.IsNullOrWhiteSpace(reasons[0]) && reasons[0] == manager.LastReason,
                    "The pause notification did not carry the engine error text.");
                attempt(3001);
                Assert(launchAttempts == 2 && paused.Count == 1 && cooldowns[3001] == DateTime.MaxValue,
                    "A paused game process was retried automatically.");
                attempt(3002);
                Assert(launchAttempts == 2 && paused.Count == 1 && cooldowns[3002] == DateTime.MaxValue,
                    "A new process of a paused game restarted the bridge.");

                monitor.RetryPausedStarts();
                Assert(!monitor.HasPausedAutomaticStart && !cooldowns.ContainsKey(3001), "A manual retry did not resume automatic starts.");
                attempt(3001);
                Assert(launchAttempts == 3 && !monitor.HasPausedAutomaticStart, "A manual retry kept the previous failure count.");
                advance();
                attempt(3001);
                Assert(launchAttempts == 4 && paused.Count == 2 && monitor.HasPausedAutomaticStart, "Automatic starts did not pause again.");

                monitor.ReportControllerStatus("apex5");
                Assert(monitor.HasPausedAutomaticStart, "The first controller report resumed automatic starts.");
                monitor.ReportControllerStatus("apex6");
                Assert(!monitor.HasPausedAutomaticStart && !cooldowns.ContainsKey(3001), "A controller change did not resume automatic starts.");

                attempt(3001);
                advance();
                attempt(3001);
                Assert(launchAttempts == 6 && monitor.HasPausedAutomaticStart, "The pause was not re-armed after a controller change.");
                monitor.ReportControllerStatus("unavailable");
                Assert(monitor.HasPausedAutomaticStart, "An unavailable controller alone resumed automatic starts.");
                monitor.ReportControllerStatus("apex6");
                Assert(!monitor.HasPausedAutomaticStart, "A controller that came back after being unavailable did not resume automatic starts.");

                attempt(3001);
                advance();
                attempt(3001);
                Assert(launchAttempts == 8 && monitor.HasPausedAutomaticStart, "The pause was not re-armed after a reconnection.");
                var isStarting = typeof(EngineSessionManager).GetField("isStarting", flags);
                isStarting.SetValue(manager, true);
                try
                {
                    monitor.ReportControllerStatus("unavailable");
                    monitor.ReportControllerStatus("apex6");
                    Assert(monitor.HasPausedAutomaticStart, "A bridge start counted as a controller change.");
                    monitor.RetryPausedStarts();
                    for (int i = 0; i < 3; i++)
                    {
                        advance();
                        attempt(3009);
                    }
                    Assert(launchAttempts == 8 && !monitor.HasPausedAutomaticStart && cooldowns[3009] < DateTime.MaxValue,
                        "Refusals while the Tray session was starting paused automatic starts.");
                }
                finally { isStarting.SetValue(manager, false); }

                lock (cooldowns) cooldowns.Clear();
                attempt(3001);
                advance();
                attempt(3001);
                Assert(launchAttempts == 10 && monitor.HasPausedAutomaticStart, "The pause was not re-armed after a busy session.");
                typeof(ProcessMonitorService).GetMethod("ForgetStartFailures", flags).Invoke(monitor, new object[] { 3001u });
                Assert(monitor.HasPausedAutomaticStart && !cooldowns.ContainsKey(3001),
                    "The exit of one game process released the pause of the whole game.");

                var prune = typeof(ProcessMonitorService).GetMethod("PruneStartRetries", flags, null, new[] { typeof(ICollection<uint>) }, null);
                prune.Invoke(monitor, new object[] { new HashSet<uint> { 4 } });
                now = now.Add(StartRetryPolicy.GameClosedDelay);
                prune.Invoke(monitor, new object[] { new HashSet<uint> { 4 } });
                Assert(!monitor.HasPausedAutomaticStart && !cooldowns.ContainsKey(3002) && !cooldowns.ContainsKey(3009),
                    "A closed game kept its pause or the cooldown of exited processes.");
                attempt(3005);
                Assert(launchAttempts == 11 && !monitor.HasPausedAutomaticStart, "A restarted game stayed paused.");
            }
            finally { manager.Dispose(); }
        }

        var external = new EngineSessionManager(() => null, "Local\\ASB.RetryExternalTest." + Guid.NewGuid().ToString("N"), () => true);
        using (var monitor = new ProcessMonitorService(catalog, external, null, settings, false))
        {
            try
            {
                var flags = BindingFlags.Instance | BindingFlags.NonPublic;
                var check = typeof(ProcessMonitorService).GetMethod("CheckCandidateProcess", flags);
                var cooldowns = (Dictionary<uint, DateTime>)typeof(ProcessMonitorService).GetField("retryCooldowns", flags).GetValue(monitor);
                for (int i = 0; i < 3; i++)
                {
                    lock (cooldowns) cooldowns.Remove(5001);
                    check.Invoke(monitor, new object[] { 5001u, "Alpha.exe", @"C:\Fake\Alpha.exe", 0L, null, "test", false });
                }
                Assert(!monitor.HasPausedAutomaticStart && cooldowns[5001] < DateTime.MaxValue,
                    "A session owned by Playnite or another app paused automatic starts.");
            }
            finally { external.Dispose(); }
        }
    }

    private static void TestPidChurningFailureLoopPauses()
    {
        var executable = Assembly.GetExecutingAssembly().Location;
        var catalog = CreateGameList("{\"games\":[{\"title\":\"Silent Game\",\"normalized\":\"silentgame\",\"profile\":\"standard\",\"adaptiveTriggers\":true}]}");
        var settings = new TraySettings();
        settings.SetGameExecutable("silentgame", @"C:\Fake\Silent\Silent.exe");
        int launchAttempts = 0;
        const string readiness = "Virtual DualSense HID readiness verification failed after 2 attempts: The newly-created virtual DualSense firmware interface was not found.";
        var manager = new EngineSessionManager(() => { launchAttempts++; return executable; }, "Local\\ASB.ChurnTest." + Guid.NewGuid().ToString("N"), () => false);
        Environment.SetEnvironmentVariable("ASB_TEST_FAKE_FAILURE", "9|" + readiness);
        try
        {
            using (var monitor = new ProcessMonitorService(catalog, manager, null, settings, false))
            {
                var now = DateTime.UtcNow;
                monitor.retryClock = () => now;
                var flags = BindingFlags.Instance | BindingFlags.NonPublic;
                var check = typeof(ProcessMonitorService).GetMethod("CheckCandidateProcess", flags);
                var forget = typeof(ProcessMonitorService).GetMethod("ForgetStartFailures", flags);
                var paused = new List<string>();
                monitor.AutomaticStartPaused += (title, reason) => paused.Add(title + "|" + reason);
                uint pid = 8100;
                for (int cycle = 0; cycle < 6; cycle++)
                {
                    check.Invoke(monitor, new object[] { pid, "Silent.exe", @"C:\Fake\Silent\Silent.exe", 0L, null, "test", false });
                    forget.Invoke(monitor, new object[] { pid });
                    pid++;
                    now = now.Add(StartRetryPolicy.RetryDelay).AddSeconds(1);
                }
                Assert(launchAttempts == 2, "A failure loop with a new game PID each time kept restarting the engine (" + launchAttempts + " starts).");
                Assert(paused.Count == 1 && paused[0] == "Silent Game|" + readiness && monitor.HasPausedAutomaticStart,
                    "The PID-churning failure loop did not pause once with the readiness error text.");
                Assert(manager.StateName == "Failed" && manager.LastReason == readiness && !manager.IsSessionActive && !manager.IsBusy,
                    "The failed start did not leave an idle, failed state with its reason.");
                monitor.RetryPausedStarts();
                check.Invoke(monitor, new object[] { pid, "Silent.exe", @"C:\Fake\Silent\Silent.exe", 0L, null, "test", false });
                Assert(launchAttempts == 3 && !monitor.HasPausedAutomaticStart, "Retry did not allow a new start of the paused game.");
            }
        }
        finally
        {
            Environment.SetEnvironmentVariable("ASB_TEST_FAKE_FAILURE", null);
            manager.Dispose();
        }
    }

    private static void TestUnexpectedEngineExitBacksOff()
    {
        var executable = Assembly.GetExecutingAssembly().Location;
        var catalog = CreateGameList("{\"games\":[{\"title\":\"Hell Game\",\"normalized\":\"hellgame\",\"profile\":\"standard\",\"adaptiveTriggers\":true}]}");
        var settings = new TraySettings();
        settings.SetGameExecutable("hellgame", @"C:\Fake\Hell\Hell.exe");
        int launchAttempts = 0;
        var manager = new EngineSessionManager(() => { launchAttempts++; return executable; }, "Local\\ASB.RuntimeExitTest." + Guid.NewGuid().ToString("N"), () => false);
        Environment.SetEnvironmentVariable("ASB_TEST_FAKE_RUNTIME_FAILURE", "11|Controller input stopped (test).");
        try
        {
            using (var monitor = new ProcessMonitorService(catalog, manager, null, settings, false))
            {
                var now = DateTime.UtcNow;
                monitor.retryClock = () => now;
                var flags = BindingFlags.Instance | BindingFlags.NonPublic;
                var check = typeof(ProcessMonitorService).GetMethod("CheckCandidateProcess", flags);
                var release = typeof(ProcessMonitorService).GetMethod("ReleaseEndedSession", flags);
                var cooldowns = (Dictionary<uint, DateTime>)typeof(ProcessMonitorService).GetField("retryCooldowns", flags).GetValue(monitor);
                var tracker = (GameProcessSessionTracker)typeof(ProcessMonitorService).GetField("processSession", flags).GetValue(monitor);
                var paused = new List<string>();
                monitor.AutomaticStartPaused += (title, reason) => paused.Add(reason);
                Action<uint> attempt = pid => check.Invoke(monitor, new object[] { pid, "Hell.exe", @"C:\Fake\Hell\Hell.exe", 0L, null, "test", false });

                attempt(8201);
                Assert(launchAttempts == 1 && tracker.Contains(8201), "The first session did not start.");
                WaitUntil(() => !manager.IsSessionActive, TimeSpan.FromSeconds(5), "The engine exit was not observed.");
                release.Invoke(monitor, null);
                Assert(!tracker.HasSession && cooldowns[8201] > now.AddSeconds(8) && cooldowns[8201] < DateTime.MaxValue && paused.Count == 0,
                    "An engine that died after Ready was restarted immediately instead of after the retry delay.");
                attempt(8201);
                attempt(8202);
                Assert(launchAttempts == 1, "The game was restarted during the delay after an unexpected engine exit.");

                now = now.Add(StartRetryPolicy.RetryDelay).AddSeconds(1);
                attempt(8202);
                Assert(launchAttempts == 2, "The game was not retried after the delay.");
                WaitUntil(() => !manager.IsSessionActive, TimeSpan.FromSeconds(5), "The second engine exit was not observed.");
                release.Invoke(monitor, null);
                Assert(paused.Count == 1 && paused[0] == "Controller input stopped (test)." && monitor.HasPausedAutomaticStart,
                    "Two identical engine exits after Ready did not pause automatic starts.");
                now = now.AddMinutes(1);
                attempt(8203);
                Assert(launchAttempts == 2, "A paused activation loop restarted the engine.");

                manager.StopSession("Test stop");
                int ignoredCode;
                string ignoredReason;
                Assert(!manager.TryTakeUnexpectedExit(out ignoredCode, out ignoredReason),
                    "A stop requested by the Tray counted as an unexpected engine exit.");
            }
        }
        finally
        {
            Environment.SetEnvironmentVariable("ASB_TEST_FAKE_RUNTIME_FAILURE", null);
            manager.Dispose();
        }
    }

    private static void TestLauncherHandoffGraceAndInstallFolder()
    {
        var game = new SupportedGame { Title = "Alpha Game", Normalized = "alphagame" };
        var t0 = new DateTime(2026, 10, 19, 12, 0, 0, DateTimeKind.Utc);
        var tracker = new GameProcessSessionTracker();
        tracker.Start(game, 100, @"D:\Games\Alpha Game\Alpha.exe", t0);
        Assert(tracker.Remove(100, t0.AddSeconds(5)) && tracker.IsAwaitingReplacement,
            "The launcher exit did not start the replacement grace period.");
        Assert(!tracker.ShouldStop(t0.AddSeconds(5).Add(GameProcessSessionTracker.LaunchExitGracePeriod).AddMilliseconds(-1)) &&
               GameProcessSessionTracker.LaunchExitGracePeriod >= TimeSpan.FromSeconds(10),
            "A launcher-to-game handoff during startup was cut after the short exit grace period.");
        Assert(tracker.ShouldStop(t0.AddSeconds(5).Add(GameProcessSessionTracker.LaunchExitGracePeriod)),
            "The startup grace period never expired.");
        tracker.Start(game, 101, @"D:\Games\Alpha Game\Alpha.exe", t0);
        var late = t0.Add(GameProcessSessionTracker.LaunchPhase).AddMinutes(10);
        Assert(tracker.Remove(101, late) && tracker.ShouldStop(late.Add(GameProcessSessionTracker.ExitGracePeriod)),
            "Closing a game after a long session kept the bridge for the startup grace period.");

        Assert(GameProcessSessionTracker.GetInstallFolder(@"D:\Games\Alpha Game\Alpha.exe") == @"D:\Games\Alpha Game\" &&
               GameProcessSessionTracker.GetInstallFolder(@"D:\Games\Alpha.exe") == null &&
               GameProcessSessionTracker.GetInstallFolder(@"C:\Alpha.exe") == null &&
               GameProcessSessionTracker.GetInstallFolder("Alpha.exe") == null,
            "A shallow or relative folder was accepted as a game install folder.");
        tracker.Start(game, 102, @"D:\Games\Alpha Game\Alpha.exe", t0);
        Assert(tracker.IsInInstallFolder(@"D:\Games\Alpha Game\Alpha\Binaries\Win64\Alpha-Win64-Shipping.exe") &&
               !tracker.IsInInstallFolder(@"D:\Games\Alpha Game 2\Other.exe") &&
               !tracker.IsInInstallFolder(@"D:\Games\Other\Other.exe"),
            "The install-folder match accepted another game or missed the shipping executable.");

        var executable = Assembly.GetExecutingAssembly().Location;
        var catalog = CreateGameList("{\"games\":[{\"title\":\"Alpha Game\",\"normalized\":\"alphagame\",\"profile\":\"standard\",\"adaptiveTriggers\":true}]}");
        var settings = new TraySettings();
        settings.SetGameExecutable("alphagame", @"C:\Fake\Alpha Game\Alpha.exe");
        int launchAttempts = 0;
        var manager = new EngineSessionManager(() => { launchAttempts++; return executable; }, "Local\\ASB.HandoffTest." + Guid.NewGuid().ToString("N"), () => false);
        try
        {
            using (var monitor = new ProcessMonitorService(catalog, manager, null, settings, false))
            {
                var flags = BindingFlags.Instance | BindingFlags.NonPublic;
                var check = typeof(ProcessMonitorService).GetMethod("CheckCandidateProcess", flags);
                var stopped = typeof(ProcessMonitorService).GetMethod("HandleProcessStopped", flags);
                var expire = typeof(ProcessMonitorService).GetMethod("TryStopExpiredSession", flags);
                var session = (GameProcessSessionTracker)typeof(ProcessMonitorService).GetField("processSession", flags).GetValue(monitor);
                check.Invoke(monitor, new object[] { 8301u, "Alpha.exe", @"C:\Fake\Alpha Game\Alpha.exe", 0L, null, "test", false });
                Assert(manager.IsSessionActive && session.Contains(8301), "The launcher did not start the session.");
                check.Invoke(monitor, new object[] { 8302u, "Unreal-Win64-Shipping.exe", @"C:\Fake\Alpha Game\Unreal\Binaries\Win64\Unreal-Win64-Shipping.exe", 0L, null, "test", false });
                check.Invoke(monitor, new object[] { 8303u, "Helper.exe", @"C:\Fake\Other Tool\Helper.exe", 0L, null, "test", false });
                Assert(session.Contains(8302) && !session.Contains(8303) && launchAttempts == 1,
                    "The unmatched shipping executable in the game folder was not attached, or an unrelated process was.");
                stopped.Invoke(monitor, new object[] { 8301u, "test exit" });
                Assert(!session.IsAwaitingReplacement && !(bool)expire.Invoke(monitor, null) && manager.IsSessionActive,
                    "The launcher exit stopped the bridge although the game executable was still running.");
                stopped.Invoke(monitor, new object[] { 8302u, "test exit" });
                Assert(session.IsAwaitingReplacement && !(bool)expire.Invoke(monitor, null) && manager.IsSessionActive,
                    "The bridge stopped before the replacement grace period.");
                check.Invoke(monitor, new object[] { 8304u, "Unreal-Win64-Shipping.exe", @"C:\Fake\Alpha Game\Unreal\Binaries\Win64\Unreal-Win64-Shipping.exe", 0L, null, "test", false });
                Assert(session.Contains(8304) && !session.IsAwaitingReplacement && launchAttempts == 1 && manager.IsSessionActive,
                    "A game process restarted during loading restarted the bridge instead of reattaching.");
                manager.StopSession("Test stop");
            }
        }
        finally { manager.Dispose(); }
    }

    private static void TestForegroundSwitchesNeverRestartSession()
    {
        var executable = Assembly.GetExecutingAssembly().Location;
        var catalog = CreateGameList("{\"games\":[" +
            "{\"title\":\"Alpha Game\",\"normalized\":\"alphagame\",\"profile\":\"standard\",\"adaptiveTriggers\":true}," +
            "{\"title\":\"Beta Game\",\"normalized\":\"betagame\",\"profile\":\"standard\",\"adaptiveTriggers\":true}]}");
        var settings = new TraySettings();
        const string alphaPath = @"C:\Fake\Alpha Game\Alpha.exe";
        settings.SetGameExecutable("alphagame", alphaPath);
        settings.SetGameExecutable("betagame", @"C:\Fake\Beta Game\Beta.exe");
        int launchAttempts = 0;
        var manager = new EngineSessionManager(() => { launchAttempts++; return executable; },
            "Local\\ASB.AltTabTest." + Guid.NewGuid().ToString("N"), () => false);
        try
        {
            using (var monitor = new ProcessMonitorService(catalog, manager, null, settings, false))
            {
                var flags = BindingFlags.Instance | BindingFlags.NonPublic;
                var check = typeof(ProcessMonitorService).GetMethod("CheckCandidateProcess", flags);
                var prune = typeof(ProcessMonitorService).GetMethod("PruneExitedTrackedProcesses", flags);
                var release = typeof(ProcessMonitorService).GetMethod("ReleaseEndedSession", flags);
                var expire = typeof(ProcessMonitorService).GetMethod("TryStopExpiredSession", flags);
                var session = (GameProcessSessionTracker)typeof(ProcessMonitorService).GetField("processSession", flags).GetValue(monitor);
                int detections = 0;
                monitor.GameDetected += (game, path) => detections++;
                var creation = new Dictionary<uint, long> { { 8501, 1000 }, { 8502, 2000 } };
                monitor.livenessSource = (uint id, long expected, out long ticks) =>
                {
                    ticks = 0;
                    if (!creation.TryGetValue(id, out ticks)) return ProcessLivenessState.Exited;
                    return expected > 0 && expected != ticks ? ProcessLivenessState.Replaced : ProcessLivenessState.Alive;
                };

                check.Invoke(monitor, new object[] { 8501u, "Alpha.exe", alphaPath, 0L, null, "poll", false });
                Assert(manager.IsSessionActive && session.Contains(8501) && launchAttempts == 1 && detections == 1,
                    "The game did not start one session.");

                for (int altTab = 0; altTab < 25; altTab++)
                {
                    check.Invoke(monitor, new object[] { 8601u, "Browser.exe", @"C:\Fake\Browser\Browser.exe", 0L, null, "foreground", false });
                    check.Invoke(monitor, new object[] { 8602u, "Beta.exe", @"C:\Fake\Beta Game\Beta.exe", 0L, null, "foreground", false });
                    prune.Invoke(monitor, null);
                    release.Invoke(monitor, null);
                    Assert(!(bool)expire.Invoke(monitor, null), "A foreground switch expired the session.");
                }
                Assert(manager.IsSessionActive && session.Contains(8501) && !session.Contains(8601) && !session.Contains(8602) &&
                       !session.IsAwaitingReplacement && launchAttempts == 1 && detections == 1 &&
                       manager.ActiveGameTitle == "Alpha Game",
                    "Alt+Tab to another application or game restarted, detached or replaced the session.");

                check.Invoke(monitor, new object[] { 8502u, "Alpha.exe", alphaPath, 0L, null, "foreground", false });
                check.Invoke(monitor, new object[] { 8502u, "Alpha.exe", alphaPath, 0L, null, "foreground", false });
                prune.Invoke(monitor, null);
                Assert(session.Contains(8501) && session.Contains(8502) && launchAttempts == 1 && detections == 1,
                    "The game window regaining focus as a second process restarted the session instead of attaching.");

                monitor.livenessSource = ProcessLiveness.Check;
                manager.StopSession("Test stop");
            }
        }
        finally { manager.Dispose(); }
    }

    private static void TestManualModeGameTuning()
    {
        var catalog = CreateGameList("{\"games\":[" +
            "{\"title\":\"Alpha Game\",\"normalized\":\"alphagame\",\"profile\":\"standard\",\"adaptiveTriggers\":true}," +
            "{\"title\":\"Beta Game\",\"normalized\":\"betagame\",\"profile\":\"standard\",\"adaptiveTriggers\":true}]}");
        var settings = new TraySettings { ForcedProfile = "standard", EnableRumble = false };
        const string alphaPath = @"C:\Fake\Alpha Game\Alpha.exe";
        const string betaPath = @"C:\Fake\Beta Game\Beta.exe";
        settings.SetGameExecutable("alphagame", alphaPath);
        settings.SetGameExecutable("betagame", betaPath);
        settings.SetGameTuning("alphagame", "Alpha Game", new GameTuning { TriggerStrengthPercent = 55, VibrationStrengthPercent = 65, HapticThresholdPercent = 40 });
        settings.SetGameExcluded("alphagame", true);

        Assert(EngineSessionManager.TuningTitle("Manual bridge", "Alpha Game", settings) == "Alpha Game" &&
               EngineSessionManager.TuningTitle("Manual bridge", "Beta Game", settings) == "Manual bridge" &&
               EngineSessionManager.TuningTitle("Manual bridge", null, settings) == "Manual bridge",
            "Continuous activation did not use the settings of the running game only when it has some.");
        settings.ForcedProfile = "none";
        Assert(EngineSessionManager.TuningTitle("Beta Game", "Alpha Game", settings) == "Beta Game",
            "An automatic session took another game's settings.");
        settings.ForcedProfile = "standard";

        var executable = Assembly.GetExecutingAssembly().Location;
        var manager = new EngineSessionManager(() => executable, "Local\\ASB.ManualTuningTest." + Guid.NewGuid().ToString("N"), () => false);
        string arguments = null, error;
        manager.LogMessage += line => { if (line.StartsWith("Starting bridge:")) arguments = line; };
        try
        {
            using (var monitor = new ProcessMonitorService(catalog, manager, null, settings, false))
            {
                var flags = BindingFlags.Instance | BindingFlags.NonPublic;
                var check = typeof(ProcessMonitorService).GetMethod("CheckCandidateProcess", flags);
                var prune = typeof(ProcessMonitorService).GetMethod("PruneManualModeGames", flags);
                var titles = new List<string>();
                monitor.ManualModeGameChanged += title => { titles.Add(title); manager.SetManualModeGame(title, settings); };
                var creation = new Dictionary<uint, long> { { 8701, 1000 }, { 8702, 2000 } };
                monitor.livenessSource = (uint id, long expected, out long ticks) =>
                {
                    ticks = 0;
                    if (!creation.TryGetValue(id, out ticks)) return ProcessLivenessState.Exited;
                    return expected > 0 && expected != ticks ? ProcessLivenessState.Replaced : ProcessLivenessState.Alive;
                };

                check.Invoke(monitor, new object[] { 8701u, "Alpha.exe", alphaPath, 0L, null, "poll", true });
                check.Invoke(monitor, new object[] { 8702u, "Beta.exe", betaPath, 0L, null, "poll", true });
                Assert(titles.SequenceEqual(new[] { "Alpha Game" }), "A background game replaced the running game.");
                Assert(manager.StartSession("Manual bridge", "standard", settings, out error), "The manual bridge did not start: " + error);
                Assert(arguments.Contains("--controller-calibration apex5:55:65:40:0:"),
                    "The manual bridge ignored the running game's settings, or turned vibration back on.");
                Assert(manager.ActiveGameTitle == "Manual bridge", "The running game renamed the manual session.");
                manager.StopSession("Test stop");

                check.Invoke(monitor, new object[] { 8702u, "Beta.exe", betaPath, 0L, null, "foreground", true });
                Assert(titles.Last() == "Beta Game" && manager.StartSession("Manual bridge", "standard", settings, out error) &&
                       arguments.Contains("--controller-calibration apex5:100:100:12:0:"),
                    "The game in front kept another game's settings.");
                manager.StopSession("Test stop");

                creation.Remove(8702);
                prune.Invoke(monitor, null);
                Assert(titles.Last() == "Alpha Game", "Closing the game in front did not return to the other running game.");
                creation[8701] = 9999;
                prune.Invoke(monitor, null);
                Assert(titles.Last() == null, "A reused process ID kept the closed game's settings.");

                creation[8701] = 1000;
                check.Invoke(monitor, new object[] { 8701u, "Alpha.exe", alphaPath, 0L, null, "poll", true });
                settings.ForcedProfile = "none";
                prune.Invoke(monitor, null);
                Assert(titles.Last() == null, "Leaving continuous activation kept the running game.");
                monitor.livenessSource = ProcessLiveness.Check;
            }
        }
        finally { manager.StopSession("Manual tuning test finished"); manager.Dispose(); }
    }

    private const uint MissingProcessId = 0x7FFFFFF0;

    private static Process FindProtectedProcess()
    {
        foreach (var name in new[] { "csrss", "smss", "wininit", "services", "lsass" })
        {
            var candidates = Process.GetProcessesByName(name);
            foreach (var candidate in candidates)
            {
                bool denied;
                try { GC.KeepAlive(candidate.HasExited); denied = false; }
                catch (Exception) { denied = true; }
                if (denied)
                {
                    foreach (var other in candidates) if (!ReferenceEquals(other, candidate)) other.Dispose();
                    return candidate;
                }
                candidate.Dispose();
            }
        }
        return null;
    }

    private static void TestProcessLivenessClassification()
    {
        using (var current = Process.GetCurrentProcess())
        {
            long ticks;
            Assert(ProcessLiveness.Check((uint)current.Id, 0, out ticks) == ProcessLivenessState.Alive &&
                   ticks == current.StartTime.ToUniversalTime().Ticks,
                "The current process was not alive or its creation time differed from Process.StartTime.");
            Assert(ProcessLiveness.Check((uint)current.Id, ticks) == ProcessLivenessState.Alive &&
                   ProcessLiveness.Check((uint)current.Id, ticks + TimeSpan.TicksPerSecond) == ProcessLivenessState.Replaced,
                "A reused PID with another creation time was not reported as a different process.");
        }

        Assert(ProcessLiveness.Check(0, 0) == ProcessLivenessState.Exited &&
               ProcessLiveness.Check(MissingProcessId, 0) == ProcessLivenessState.Exited &&
               !ProcessLiveness.IsRunning(MissingProcessId, 0) &&
               ProcessLiveness.TryGetCreationTimeUtcTicks(MissingProcessId) == 0,
            "A missing PID was not reported as exited.");

        var start = new ProcessStartInfo(Path.Combine(Environment.SystemDirectory, "cmd.exe"), "/c exit 3")
        {
            UseShellExecute = false,
            CreateNoWindow = true
        };
        uint exitedId;
        using (var child = Process.Start(start))
        {
            exitedId = (uint)child.Id;
            Assert(child.WaitForExit(10000), "The short-lived child process did not exit.");
            Assert(ProcessLiveness.Check(exitedId, 0) == ProcessLivenessState.Exited,
                "An exited process whose handle is still open was not reported as exited.");
        }
        var afterClose = ProcessLiveness.Check(exitedId, 0);
        Assert(afterClose == ProcessLivenessState.Exited || afterClose == ProcessLivenessState.Alive,
            "A closed exited process was classified as unknown.");
        if (afterClose == ProcessLivenessState.Alive)
            Console.WriteLine("NOTE: PID {0} was reused immediately after the child exited.", exitedId);

        var protectedProcess = FindProtectedProcess();
        if (protectedProcess == null)
        {
            Console.WriteLine("NOTE: no access-denied system process found; protected liveness check skipped.");
            return;
        }
        using (protectedProcess)
        {
            var pid = (uint)protectedProcess.Id;
            bool oldLogicSaysExited;
            try { oldLogicSaysExited = protectedProcess.HasExited; }
            catch (Exception) { oldLogicSaysExited = true; }
            Assert(oldLogicSaysExited, "Process.HasExited unexpectedly succeeded on " + protectedProcess.ProcessName + ".");

            long ticks;
            Assert(ProcessLiveness.Check(pid, 0, out ticks) == ProcessLivenessState.Alive && ticks > 0,
                "The protected process " + protectedProcess.ProcessName + " was not seen alive with a creation time.");
            Assert(ProcessLiveness.IsRunning(pid, ticks) &&
                   ProcessLiveness.TryGetCreationTimeUtcTicks(pid) == ticks &&
                   ProcessLiveness.Check(pid, ticks - TimeSpan.TicksPerSecond) == ProcessLivenessState.Replaced,
                "The protected process identity check did not detect a different creation time.");
        }
    }

    private static void TestProtectedGameProcessStaysAttached(string testRoot)
    {
        var protectedProcess = FindProtectedProcess();
        var executable = Assembly.GetExecutingAssembly().Location;
        var catalog = CreateGameList("{\"games\":[{\"title\":\"Alpha Game\",\"normalized\":\"alphagame\",\"profile\":\"standard\",\"adaptiveTriggers\":true}]}");
        var settings = new TraySettings();
        const string gamePath = @"C:\Fake\Alpha Game\Alpha.exe";
        settings.SetGameExecutable("alphagame", gamePath);
        int launchAttempts = 0;
        var manager = new EngineSessionManager(() => { launchAttempts++; return executable; }, "Local\\ASB.ProtectedTest." + Guid.NewGuid().ToString("N"), () => false);
        var flags = BindingFlags.Instance | BindingFlags.NonPublic;
        var check = typeof(ProcessMonitorService).GetMethod("CheckCandidateProcess", flags);
        var prune = typeof(ProcessMonitorService).GetMethod("PruneExitedTrackedProcesses", flags);
        var release = typeof(ProcessMonitorService).GetMethod("ReleaseEndedSession", flags);
        var expire = typeof(ProcessMonitorService).GetMethod("TryStopExpiredSession", flags);
        var observing = typeof(ProcessMonitorService).GetMethod("IsExecutableObservationActive", flags);
        try
        {
            using (var learning = new ExecutableLearningService(Path.Combine(testRoot, "protected-learning.json"), TimeSpan.FromHours(1)))
            using (var monitor = new ProcessMonitorService(catalog, manager, learning, settings, false))
            {
                var session = (GameProcessSessionTracker)typeof(ProcessMonitorService).GetField("processSession", flags).GetValue(monitor);
                if (protectedProcess == null)
                {
                    Console.WriteLine("NOTE: no access-denied system process found; protected session simulation skipped.");
                }
                else
                {
                    using (protectedProcess)
                    {
                        var pid = (uint)protectedProcess.Id;
                        check.Invoke(monitor, new object[] { pid, "Alpha.exe", gamePath, 0L, null, "test", false });
                        Assert(manager.IsSessionActive && session.Contains(pid) && launchAttempts == 1 && learning.PendingCount == 1,
                            "The protected game process did not start a session with a pending observation.");
                        for (int tick = 0; tick < 40; tick++)
                        {
                            prune.Invoke(monitor, null);
                            release.Invoke(monitor, null);
                            Assert(!(bool)expire.Invoke(monitor, null), "The protected game session expired.");
                        }
                        Assert(session.Contains(pid) && !session.IsAwaitingReplacement && manager.IsSessionActive &&
                               launchAttempts == 1 && learning.PendingCount == 1,
                            "A living protected game process was detached, restarted or had its learning cancelled.");
                        var game = catalog.GetAllGames().First(g => g.Normalized == "alphagame");
                        var systemPath = Path.Combine(Environment.SystemDirectory, protectedProcess.ProcessName + ".exe");
                        Assert((bool)observing.Invoke(monitor, new object[] { pid, systemPath, ProcessLiveness.TryGetCreationTimeUtcTicks(pid), game }) &&
                               !(bool)observing.Invoke(monitor, new object[] { pid, systemPath, ProcessLiveness.TryGetCreationTimeUtcTicks(pid) - TimeSpan.TicksPerSecond, game }),
                            "Learning did not keep observing a protected process, or ignored a reused PID.");
                    }
                    manager.StopSession("Test stop");
                    release.Invoke(monitor, null);
                }

                launchAttempts = 0;
                var creation = new Dictionary<uint, long> { { 8401, 1000 }, { 8402, 2000 } };
                bool unknown = false;
                monitor.livenessSource = (uint id, long expected, out long ticks) =>
                {
                    ticks = 0;
                    if (unknown) return ProcessLivenessState.Unknown;
                    if (!creation.TryGetValue(id, out ticks)) return ProcessLivenessState.Exited;
                    return expected > 0 && expected != ticks ? ProcessLivenessState.Replaced : ProcessLivenessState.Alive;
                };
                check.Invoke(monitor, new object[] { 8401u, "Alpha.exe", gamePath, 0L, null, "test", false });
                check.Invoke(monitor, new object[] { 8402u, "Alpha.exe", gamePath, 0L, null, "test", false });
                Assert(manager.IsSessionActive && session.Contains(8401) && session.Contains(8402) && launchAttempts == 1,
                    "The simulated game processes were not attached to one session.");
                unknown = true;
                for (int tick = 0; tick < 10; tick++) prune.Invoke(monitor, null);
                Assert(session.Contains(8401) && session.Contains(8402), "An unclassified liveness result detached a game process.");
                unknown = false;
                prune.Invoke(monitor, null);
                creation[8401] = 5000;
                prune.Invoke(monitor, null);
                Assert(!session.Contains(8401) && session.Contains(8402) && manager.IsSessionActive,
                    "A PID reused by another process stayed attached to the game session.");
                creation.Remove(8402);
                prune.Invoke(monitor, null);
                Assert(!session.Contains(8402) && session.IsAwaitingReplacement,
                    "An exited game process was not detached.");
                monitor.livenessSource = ProcessLiveness.Check;
                manager.StopSession("Test stop");
            }
        }
        finally { manager.Dispose(); }
    }

    private static void TestStoreLaunchLifecycle()
    {
        var t0 = new DateTime(2027, 1, 1, 12, 0, 0, DateTimeKind.Utc);
        var launch = GameLaunch.FromStore("steam://rungameid/42", null, null, @"D:\Steam\steamapps\common\Some Game\");
        var running = new Dictionary<uint, string> { { 4, null }, { 10, @"C:\Program Files (x86)\Steam\steam.exe" } };
        Func<uint, string> path = pid => { string value; return running.TryGetValue(pid, out value) ? value : null; };

        var tracker = new PreparedLaunchTracker();
        tracker.BeginStore(launch, "Some Game", t0);
        tracker.Update(running.Keys.ToArray(), path, t0.AddSeconds(1));
        Assert(tracker.IsActive && !tracker.ShouldEnd(t0.AddSeconds(179)) && tracker.ProcessCount == 0,
            "A store that takes time to open the game lost the bridge, or the store itself was taken for the game.");
        Assert(tracker.ShouldEnd(t0.AddMinutes(3)), "A game the store never opened kept the bridge on.");

        running[20] = @"D:\Steam\steamapps\common\Some Game 2\other.exe";
        tracker.Update(running.Keys.ToArray(), path, t0.AddSeconds(50));
        Assert(tracker.ProcessCount == 0, "A game in a folder with a similar name was followed.");
        running[21] = @"d:\steam\steamapps\common\some game\bin\game.exe";
        tracker.Update(running.Keys.ToArray(), path, t0.AddSeconds(60));
        Assert(tracker.GetProcessIds().SequenceEqual(new uint[] { 21 }) && !tracker.ShouldEnd(t0.AddHours(3)),
            "The game opened by the store was not followed.");
        running.Remove(21);
        tracker.Update(running.Keys.ToArray(), path, t0.AddSeconds(100));
        Assert(!tracker.ShouldEnd(t0.AddSeconds(114)) && tracker.ShouldEnd(t0.AddSeconds(115)),
            "Closing a game opened by a store did not use the normal exit delay.");

        tracker.Begin(@"C:\Games\Solo\solo.exe", "Solo", 0, t0);
        Assert(tracker.GracePeriod == PreparedLaunchTracker.ExitGracePeriod && !tracker.Matches(@"D:\Steam\steamapps\common\Some Game\bin\game.exe"),
            "A direct launch kept the folders of the previous store launch.");
    }

    private static void TestInstalledGameStores(string testRoot)
    {
        var root = Path.Combine(testRoot, "stores");
        Func<string, string, string> write = (relative, content) =>
        {
            var file = Path.Combine(root, relative);
            Directory.CreateDirectory(Path.GetDirectoryName(file));
            File.WriteAllText(file, content, Encoding.UTF8);
            return file;
        };
        Func<int, string, int, string, string> app = (id, name, state, folder) =>
            "\"AppState\"\n{\n\t\"appid\"\t\t\"" + id + "\"\n\t\"name\"\t\t\"" + name + "\"\n\t\"StateFlags\"\t\t\"" + state +
            "\"\n\t\"installdir\"\t\t\"" + folder + "\"\n}";

        var second = Path.Combine(root, "Second Library");
        write(@"Steam\steamapps\libraryfolders.vdf", "\"libraryfolders\"\n{\n\t\"0\"\n\t{\n\t\t\"path\"\t\t\"" +
            Path.Combine(root, "Steam").Replace("\\", "\\\\") + "\"\n\t}\n\t\"1\"\n\t{\n\t\t\"path\"\t\t\"" + second.Replace("\\", "\\\\") + "\"\n\t}\n}");
        write(@"Steam\steamapps\appmanifest_10.acf", app(10, "First", 4, "First Folder"));
        write(@"Steam\steamapps\common\First Folder\first.exe", "");
        write(@"Steam\steamapps\appmanifest_11.acf", app(11, "Downloading", 1026, "Downloading"));
        write(@"Steam\steamapps\common\Downloading\game.exe", "");
        write(@"Steam\steamapps\appmanifest_12.acf", app(12, "Removed", 4, "Removed"));
        write(@"Second Library\steamapps\appmanifest_20.acf", app(20, "The \\\"Quoted\\\" Game", 6, "Quoted"));
        write(@"Second Library\steamapps\common\Quoted\quoted.exe", "");
        var steam = InstalledGameLibrary.ReadSteam(Path.Combine(root, "Steam").Replace('\\', '/')).OrderBy(g => g.SteamAppId).ToArray();
        Assert(steam.Select(g => g.SteamAppId).SequenceEqual(new[] { 10, 20 }),
            "Steam games were missed, or a missing or unfinished one was listed: " + string.Join(", ", steam.Select(g => g.Title)));
        Assert(steam[1].Title == "The \"Quoted\" Game" && steam[1].Launch.FileName == "steam://rungameid/20" && !steam[1].Launch.IsDirect &&
               steam[1].Contains(Path.Combine(second, @"steamapps\common\quoted\bin\quoted.exe")), "A Steam game is launched or followed incorrectly.");
        write(@"Steam\steamapps\appmanifest_228980.acf", app(228980, "Steamworks Common Redistributables", 4, "Steamworks Shared"));
        write(@"Steam\steamapps\common\Steamworks Shared\setup.exe", "");
        Assert(InstalledGameLibrary.ReadSteam(Path.Combine(root, "Steam")).Count() == 2, "Steam components were listed as a game.");
        Assert(!InstalledGameLibrary.ReadSteam("").Any() && !InstalledGameLibrary.ReadSteam(Path.Combine(root, "absent")).Any(),
            "A missing Steam folder was not ignored.");

        var epicGame = Path.GetDirectoryName(write(@"Epic Games\Hero\Hero.exe", ""));
        Func<string, string, string, string> epic = (name, appName, extra) => "{\"DisplayName\":\"" + name + "\",\"InstallLocation\":\"" +
            epicGame.Replace("\\", "\\\\") + "\",\"LaunchExecutable\":\"Binaries/Hero.exe\",\"CatalogNamespace\":\"ns\",\"CatalogItemId\":\"item\",\"AppName\":\"" +
            appName + "\"" + extra + "}";
        write(@"Manifests\a.item", epic("Hero", "HeroApp", ",\"MainGameAppName\":\"HeroApp\",\"bIsIncompleteInstall\":false"));
        write(@"Manifests\b.item", epic("Hero DLC", "HeroDlc", ",\"MainGameAppName\":\"HeroApp\""));
        write(@"Manifests\c.item", epic("Partial", "PartialApp", ",\"bIsIncompleteInstall\":true"));
        write(@"Manifests\d.item", "{ broken");
        var epicFound = InstalledGameLibrary.ReadEpic(Path.Combine(root, "Manifests")).ToArray();
        Assert(epicFound.Length == 1 && epicFound[0].Title == "Hero" && epicFound[0].Executables.Contains("hero.exe") &&
               epicFound[0].Launch.FileName == "com.epicgames.launcher://apps/ns%3Aitem%3AHeroApp?action=launch&silent=true",
            "Epic games were read incorrectly.");

        var gogGame = write(@"GOG\Tale\tale.exe", "");
        var gogFolder = Path.GetDirectoryName(gogGame);
        var galaxy = InstalledGameLibrary.CreateGog("7", "Tale", gogFolder + "\\", gogGame, "", "", @"C:\GOG\GalaxyClient.exe");
        var alone = InstalledGameLibrary.CreateGog("7", "Tale", gogFolder, gogGame, "-x", "", "");
        Assert(galaxy.Launch.Arguments == "/command=runGame /gameId=7 /path=\"" + gogFolder + "\"" && galaxy.Contains(gogGame) &&
               alone.Launch.FileName == gogGame && alone.Launch.Arguments == "-x" && alone.Launch.WorkingDirectory == gogFolder &&
               InstalledGameLibrary.CreateGog("8", "Tale DLC", gogFolder, "", "", "", "") == null, "GOG games were read incorrectly.");
        Assert(InstalledGameLibrary.CreateUbisoft("5", gogFolder + "/").Title == "Tale" &&
               InstalledGameLibrary.CreateUbisoft("5", gogFolder).Launch.FileName == "uplay://launch/5/0" &&
               InstalledGameLibrary.CreateUbisoft("6", Path.Combine(root, "absent")) == null, "Ubisoft games were read incorrectly.");

        Assert(InstalledGameLibrary.PublisherId("CN=07A9AC0F-5502-4D92-BA69-01D5D39D1E92") == "5bkah9njm3e9g" &&
               InstalledGameLibrary.PublisherId("CN=Microsoft Corporation, O=Microsoft Corporation, L=Redmond, S=Washington, C=US") == "8wekyb3d8bbwe",
            "The Xbox publisher identifier is wrong.");
        const string identity = "<Identity Name=\"Maker.Game\" Publisher=\"CN=07A9AC0F-5502-4D92-BA69-01D5D39D1E92\"/>";
        write(@"XboxGames\Shooter\Content\MicrosoftGame.config", "<Game>" + identity +
            "<ExecutableList><Executable Name=\"dev.exe\" Id=\"Dev\" IsDevOnly=\"true\"/><Executable Name=\"boot.exe\" Id=\"Ship\" TargetDeviceFamily=\"PC\"/></ExecutableList>" +
            "<ShellVisuals DefaultDisplayName=\"Shooter\u00ae\"/></Game>");
        write(@"XboxGames\Named\Content\MicrosoftGame.config", "<Game>" + identity +
            "<ExecutableList><Executable Name=\"Named.exe\"/></ExecutableList><ShellVisuals DefaultDisplayName=\"ms-resource:title\"/></Game>");
        write(@"XboxGames\Named\Content\appxmanifest.xml",
            "<Package xmlns=\"http://schemas.microsoft.com/appx/manifest/foundation/windows10\"><Applications><Application Id=\"App.Real\"/></Applications></Package>");
        write(@"XboxGames\Extra\Content\MicrosoftGame.config", "<Game>" + identity + "</Game>");
        Directory.CreateDirectory(Path.Combine(root, @"XboxGames\GameSave"));
        var xbox = InstalledGameLibrary.ReadXbox(Path.Combine(root, "XboxGames")).OrderBy(g => g.Title).ToArray();
        Assert(xbox.Length == 2 && xbox[0].Title == "Named" && xbox[0].Launch.FileName == @"shell:AppsFolder\Maker.Game_5bkah9njm3e9g!App.Real" &&
               xbox[1].Title == "Shooter\u00ae" && xbox[1].Launch.FileName == @"shell:AppsFolder\Maker.Game_5bkah9njm3e9g!Ship" &&
               xbox[1].Contains(Path.Combine(root, @"XboxGames\Shooter\Content\boot.exe")) &&
               xbox[1].Contains(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles), @"WindowsApps\Maker.Game_1.0_x64__5bkah9njm3e9g\boot.exe")),
            "Xbox games were read incorrectly, or an add-on was listed.");
        File.WriteAllBytes(Path.Combine(root, ".GamingRoot"),
            Encoding.ASCII.GetBytes("RGBX").Concat(new byte[] { 1, 0, 0, 0 }).Concat(Encoding.Unicode.GetBytes("My Games\0")).ToArray());
        Assert(InstalledGameLibrary.XboxFolders(root).SequenceEqual(new[] { Path.Combine(root, "XboxGames"), Path.Combine(root, "My Games") }),
            "The Xbox folder chosen by the user was not read.");
    }

    private static void TestInstalledGameSelection(string testRoot)
    {
        Func<string, int, string, string, InstalledGame> installed = (title, steamId, folder, executable) =>
        {
            var game = new InstalledGame { Title = title, SteamAppId = steamId, Folder = folder, Launch = GameLaunch.FromStore("store://" + title, null, null, folder + "\\") };
            game.Executables.Add(executable);
            return game;
        };
        var library = new InstalledGameLibrary(new[]
        {
            installed("Renamed On Steam", 42, @"D:\Lib\A", "a.exe"),
            installed("Shooter\u00ae", 0, @"D:\Lib\B", "sp26-shooter.exe"),
            installed("Shooter: Add-on", 0, @"D:\Lib\C", "c.exe")
        }, path => !path.Contains("missing"));
        Func<SupportedGame, string, string[], string> find = (game, configured, learned) =>
        {
            var launch = library.Find(game, configured, learned);
            return launch == null ? null : launch.FileName;
        };
        var byId = new SupportedGame { Title = "Official Name", Normalized = "officialname", SteamAppId = 42, SteamAppIdVerified = true };
        var shooter = new SupportedGame { Title = "Shooter", Normalized = "shooter" };
        var sequel = new SupportedGame { Title = "Shooter: New War", Normalized = "shooternewwar", Executables = new[] { "SP26-Shooter.exe" } };
        var other = new SupportedGame { Title = "Shoot", Normalized = "shoot" };

        Assert(find(byId, null, null) == "store://Renamed On Steam", "A Steam game was not found by its identifier.");
        byId.SteamAppIdVerified = false;
        Assert(find(byId, null, null) == null, "An unverified Steam identifier was trusted.");
        Assert(find(shooter, null, null) == "store://Shooter\u00ae" && find(sequel, null, null) == "store://Shooter\u00ae" && find(other, null, null) == null,
            "Installed games were matched incorrectly by title or executable.");
        Assert(find(other, @"D:\Lib\A\bin\a.exe", null) == "store://Renamed On Steam" && find(shooter, @"E:\Solo\solo.exe", null) == @"E:\Solo\solo.exe" &&
               find(other, @"E:\missing\solo.exe", null) == null, "The executable chosen by the user was not respected.");
        Assert(find(other, null, new[] { @"E:\missing\x.exe", @"E:\Solo\solo.exe" }) == @"E:\Solo\solo.exe" &&
               find(other, null, new[] { @"C:\Program Files\WindowsApps\X\x.exe" }) == null, "A recognized executable was used incorrectly.");
        var listed = new[] { shooter, other };
        var outside = library.FindUncatalogued(listed, listed.Select(g => library.Find(g, null, null)));
        Assert(outside.Select(g => g.Title).SequenceEqual(new[] { "Renamed On Steam", "Shooter: Add-on" }) &&
               outside.All(g => g.IsUncatalogued && library.Find(g, null, null).FileName == "store://" + g.Title) &&
               outside[0].SteamAppId == 42 && outside[0].IconUrl.Contains("/42/") && outside[1].IconUrl.Length == 0,
            "Installed games missing from the list were found incorrectly.");
        var settings = new TraySettings { AudioHapticsEnabled = false };
        Assert(!GameActivationPolicy.ShouldActivate(outside[0], settings, null, null, null), "An unlisted game starts the bridge without Resonance.");
        settings.AudioHapticsEnabled = true;
        Assert(GameActivationPolicy.ShouldActivate(outside[0], settings, null, null, null), "An unlisted game does not start the bridge with Resonance.");
        settings.SetGameAudioHaptics(outside[0].Normalized, outside[0].Title, false);
        Assert(!GameActivationPolicy.ShouldActivate(outside[0], settings, null, null, null), "Turning Resonance off for an unlisted game is ignored.");
        settings.SetGameAudioHaptics(outside[0].Normalized, outside[0].Title, null);
        settings.SetGameExcluded(outside[0].Normalized, true);
        Assert(!GameActivationPolicy.ShouldActivate(outside[0], settings, null, null, null), "An excluded unlisted game starts the bridge.");

        Assert(library.Find(shooter, @"E:\Solo\solo.exe", null).IsDirect && !library.Find(shooter, null, null).IsDirect &&
               library.Find(null, null, null) == null && new InstalledGameLibrary(null).Find(shooter, null, null) == null, "Launch kinds are wrong.");
    }

    private static void TestPreparedLaunchLifecycle()
    {
        var executable = Assembly.GetExecutingAssembly().Location;
        var catalog = CreateGameList("{\"games\":[{\"title\":\"Silent Game\",\"normalized\":\"silentgame\",\"profile\":\"standard\",\"adaptiveTriggers\":true}]}");
        var settings = new TraySettings();
        var manager = new EngineSessionManager(() => executable, "Local\\ASB.PreparedTest." + Guid.NewGuid().ToString("N"), () => false);
        const string launcher = @"C:\Fake\Silent Game\Silent.exe";
        const string shipping = @"C:\Fake\Silent Game\Silent\Binaries\Win64\Silent-Win64-Shipping.exe";
        var running = new Dictionary<uint, string> { { 4, null } };
        try
        {
            using (var monitor = new ProcessMonitorService(catalog, manager, null, settings, false))
            {
                monitor.processIdSource = () => running.Keys.ToArray();
                monitor.processPathSource = pid => { string path; return running.TryGetValue(pid, out path) ? path : null; };
                var exited = new List<string>();
                monitor.GameExited += path => exited.Add(path);
                var t0 = DateTime.UtcNow;
                string error;

                settings.ForcedProfile = "standard";
                Assert(manager.StartSession("Silent Game", "standard", settings, out error), "The prepared session did not start: " + error);
                running[9001] = launcher;
                monitor.TrackPreparedLaunch(launcher, "Silent Game", 9001);
                Assert(monitor.HasPreparedLaunch && !monitor.TryEndPreparedLaunch(t0.AddSeconds(1)), "A running prepared game ended its session.");
                running.Remove(9001);
                running[9002] = shipping;
                Assert(!monitor.TryEndPreparedLaunch(t0.AddSeconds(2)) && !monitor.TryEndPreparedLaunch(t0.AddSeconds(30)),
                    "The launcher-to-game handoff of a prepared launch stopped the bridge.");
                running.Remove(9002);
                var gone = t0.AddSeconds(31);
                Assert(!monitor.TryEndPreparedLaunch(gone) &&
                       !monitor.TryEndPreparedLaunch(gone.Add(PreparedLaunchTracker.ExitGracePeriod).AddSeconds(-1)) && manager.IsSessionActive,
                    "The prepared session stopped before its exit grace period.");
                Assert(monitor.TryEndPreparedLaunch(gone.Add(PreparedLaunchTracker.ExitGracePeriod)),
                    "Closing the prepared game did not end its session.");
                Assert(!manager.IsSessionActive && !manager.IsBusy && manager.StateName == "Stopped" && manager.ActiveGameTitle == "Aucun" &&
                       settings.ForcedProfile == "none" && !monitor.HasPreparedLaunch && exited.Count == 1 && exited[0] == launcher,
                    "The prepared game exit left a stale session, forced mode or dashboard game.");
                Assert(manager.StartSession("Other Game", "standard", settings, out error), "A new start was refused after the prepared game closed: " + error);
                manager.StopSession("Test stop");

                settings.ForcedProfile = "standard";
                Assert(manager.StartSession("Forced manual bridge", "standard", settings, out error), "The forced session did not start: " + error);
                monitor.TrackPreparedLaunch(launcher, "Silent Game", 0);
                Assert(!monitor.TryEndPreparedLaunch(DateTime.UtcNow.AddMinutes(5)) && manager.IsSessionActive &&
                       settings.ForcedProfile == "standard" && !monitor.HasPreparedLaunch,
                    "A stale prepared launch stopped another forced session.");
                monitor.TrackPreparedLaunch(launcher, "Forced manual bridge", 0);
                monitor.CancelPreparedLaunch();
                Assert(!monitor.HasPreparedLaunch && !monitor.TryEndPreparedLaunch(DateTime.UtcNow.AddMinutes(5)) && manager.IsSessionActive,
                    "Turning forced activation off or on did not cancel the prepared launch.");
                manager.StopSession("Test stop");
            }
        }
        finally
        {
            settings.ForcedProfile = "none";
            manager.Dispose();
        }
    }

    private static void TestIdentityFailureQuickRetry()
    {
        var executable = Assembly.GetExecutingAssembly().Location;
        var catalog = CreateGameList("{\"games\":[{\"title\":\"Alpha Game\",\"normalized\":\"alphagame\",\"profile\":\"standard\",\"adaptiveTriggers\":true}]}");
        var settings = new TraySettings();
        settings.SetGameExecutable("alphagame", @"C:\Fake\Alpha.exe");
        var manager = new EngineSessionManager(() => executable, "Local\\ASB.QuickRetryTest." + Guid.NewGuid().ToString("N"), () => false);
        Environment.SetEnvironmentVariable("ASB_TEST_FAKE_FAILURE", "3|APEX identity check failed: receiver asleep (test).");
        try
        {
            string error;
            int exitCode;
            Assert(!manager.StartSession("Alpha Game", "standard", settings, 0, out error, out exitCode) &&
                   exitCode == 3 && error == "APEX identity check failed: receiver asleep (test).",
                "The engine failure exit code was not reported: " + exitCode + " " + error);
            using (var monitor = new ProcessMonitorService(catalog, manager, null, settings, false))
            {
                var flags = BindingFlags.Instance | BindingFlags.NonPublic;
                var check = typeof(ProcessMonitorService).GetMethod("CheckCandidateProcess", flags);
                var cooldowns = (Dictionary<uint, DateTime>)typeof(ProcessMonitorService).GetField("retryCooldowns", flags).GetValue(monitor);
                var paused = new List<string>();
                monitor.AutomaticStartPaused += (title, reason) => paused.Add(title);
                Action<uint> attemptProcess = pid => check.Invoke(monitor, new object[] { pid, "Alpha.exe", @"C:\Fake\Alpha.exe", 0L, null, "test", false });
                var timers = (System.Collections.IDictionary)typeof(ProcessMonitorService).GetField("quickRetryTimers", flags).GetValue(monitor);

                attemptProcess(4009);
                lock (cooldowns) cooldowns[4009] = DateTime.MaxValue;
                attemptProcess(4001);
                DateTime retryAt;
                lock (cooldowns) retryAt = cooldowns[4001];
                Assert(retryAt <= DateTime.UtcNow.AddSeconds(2.5) && paused.Count == 0,
                    "An identity check failure waited for the normal detection cycle.");
                WaitUntil(() => { lock (cooldowns) return timers.Count == 0; }, TimeSpan.FromSeconds(5),
                    "Quick retry timers were not released.");
                lock (cooldowns) retryAt = cooldowns[4009];
                Assert(retryAt == DateTime.MaxValue, "A quick retry released a cooldown it did not schedule.");

                var now = DateTime.UtcNow;
                monitor.retryClock = () => now;
                for (int i = 0; i < 3; i++)
                {
                    lock (cooldowns) cooldowns.Remove(4001);
                    attemptProcess(4001);
                    lock (cooldowns) retryAt = cooldowns[4001];
                    Assert(paused.Count == 0 && !monitor.HasPausedAutomaticStart &&
                           retryAt > now.AddSeconds(8) && retryAt < DateTime.MaxValue,
                        "Repeated identity check failures stopped the normal automatic retries.");
                    now = now.Add(StartRetryPolicy.RetryDelay).AddSeconds(1);
                }
            }
        }
        finally
        {
            Environment.SetEnvironmentVariable("ASB_TEST_FAKE_FAILURE", null);
            manager.Dispose();
        }
    }

    private static void TestIdentityFailureNotifiesOncePerGame()
    {
        const string asleep = "3|APEX identity check failed: receiver asleep (test).";
        var executable = Assembly.GetExecutingAssembly().Location;
        var catalog = CreateGameList("{\"games\":[" +
            "{\"title\":\"Alpha Game\",\"normalized\":\"alphagame\",\"profile\":\"standard\",\"adaptiveTriggers\":true}," +
            "{\"title\":\"Beta Game\",\"normalized\":\"betagame\",\"profile\":\"standard\",\"adaptiveTriggers\":true}]}");
        var settings = new TraySettings();
        settings.SetGameExecutable("alphagame", @"C:\Fake\Alpha.exe");
        settings.SetGameExecutable("betagame", @"C:\Fake\Beta.exe");
        var manager = new EngineSessionManager(() => executable, "Local\\ASB.NotifyOnceTest." + Guid.NewGuid().ToString("N"), () => false);
        Environment.SetEnvironmentVariable("ASB_TEST_FAKE_FAILURE", asleep);
        try
        {
            using (var monitor = new ProcessMonitorService(catalog, manager, null, settings, false))
            {
                var flags = BindingFlags.Instance | BindingFlags.NonPublic;
                var check = typeof(ProcessMonitorService).GetMethod("CheckCandidateProcess", flags);
                var prune = typeof(ProcessMonitorService).GetMethod("PruneStartRetries", flags, null, new[] { typeof(ICollection<uint>) }, null);
                var cooldowns = (Dictionary<uint, DateTime>)typeof(ProcessMonitorService).GetField("retryCooldowns", flags).GetValue(monitor);
                var now = DateTime.UtcNow;
                monitor.retryClock = () => now;
                int errors = 0, notifications = 0;
                manager.SessionError += message => errors++;
                manager.SessionErrorNotification += message => notifications++;
                Action<uint, string> attempt = (pid, name) =>
                {
                    now = now.Add(StartRetryPolicy.RetryDelay).AddSeconds(1);
                    lock (cooldowns) cooldowns.Remove(pid);
                    check.Invoke(monitor, new object[] { pid, name, @"C:\Fake\" + name, 0L, null, "test", false });
                };

                for (int i = 0; i < 3; i++) attempt(4101, "Alpha.exe");
                Assert(errors == 3 && notifications == 1,
                    "Repeated identity failures did not keep retrying with a single notification: " + errors + "/" + notifications);
                attempt(4201, "Beta.exe");
                Assert(errors == 4 && notifications == 2, "Another game did not get its own identity notification.");

                monitor.ReportControllerStatus("apex6");
                monitor.ReportControllerStatus("disconnected");
                attempt(4101, "Alpha.exe");
                Assert(errors == 5 && notifications == 2, "A controller status change repeated the identity notification.");

                Environment.SetEnvironmentVariable("ASB_TEST_FAKE_FAILURE", "3|APEX identity check failed: several controllers (test).");
                attempt(4101, "Alpha.exe");
                Assert(errors == 6 && notifications == 3, "A different identity failure was hidden.");
                Environment.SetEnvironmentVariable("ASB_TEST_FAKE_FAILURE", asleep);
                attempt(4101, "Alpha.exe");
                Assert(errors == 7 && notifications == 3, "Alternating identity failures repeated a notification.");

                string error;
                Assert(!manager.StartSession("Alpha Game", "standard", settings, out error) && notifications == 4,
                    "A manual start did not report its identity failure.");

                prune.Invoke(monitor, new object[] { new HashSet<uint> { 4 } });
                now = now.Add(StartRetryPolicy.GameClosedDelay);
                prune.Invoke(monitor, new object[] { new HashSet<uint> { 4 } });
                attempt(4102, "Alpha.exe");
                Assert(notifications == 5, "A closed and restarted game did not notify again.");

                Environment.SetEnvironmentVariable("ASB_TEST_FAKE_FAILURE", null);
                Assert(manager.StartSession("Alpha Game", "standard", settings, out error), "The fake session did not start: " + error);
                manager.StopSession("Notification test stopped");
                Environment.SetEnvironmentVariable("ASB_TEST_FAKE_FAILURE", asleep);
                attempt(4102, "Alpha.exe");
                Assert(notifications == 6, "A started session did not re-arm the identity notification.");

                monitor.RetryPausedStarts();
                attempt(4102, "Alpha.exe");
                Assert(notifications == 7, "A manual retry did not re-arm the identity notification.");
            }
        }
        finally
        {
            Environment.SetEnvironmentVariable("ASB_TEST_FAKE_FAILURE", null);
            manager.Dispose();
        }
    }

    private static void TestDatabaseExecutableResolutionAndCollisions()
    {
        const string json = "{\"games\":[" +
            "{\"title\":\"Alpha Game\",\"normalized\":\"alphagame\"," +
            "\"adaptiveTriggers\":true,\"hapticFeedback\":true,\"profile\":\"standard\"," +
            "\"steamAppId\":10,\"steamAppIdVerified\":true,\"executables\":[\"Bin/AlphaGame.exe\",\"Shared.exe\",\"not-a-program\"]}," +
            "{\"title\":\"Beta Game\",\"normalized\":\"betagame\"," +
            "\"adaptiveTriggers\":true,\"hapticFeedback\":true,\"profile\":\"standard\"," +
            "\"steamAppId\":20,\"steamAppIdVerified\":true,\"executables\":[\"BetaGame.exe\",\"shared.EXE\"]}]}";
        var gameList = CreateGameList(json);

        SupportedGame game;
        Assert(gameList.TryFindByExecutable(@"D:\Games\Alpha\ALPHAGAME.EXE", out game),
            "A database executable did not resolve case-insensitively by basename.");
        Assert(game != null && game.Title == "Alpha Game",
            "A database executable resolved to the wrong game.");
        Assert(!gameList.TryFindByExecutable(@"D:\Games\Shared.exe", out game),
            "An executable shared by two games was not rejected as ambiguous.");
        Assert(!gameList.TryFindByExecutable("not-a-program", out game),
            "A non-executable database value was indexed.");

        const string unverifiedJson = "{\"games\":[{" +
            "\"title\":\"Unverified Game\",\"normalized\":\"unverifiedgame\"," +
            "\"adaptiveTriggers\":true,\"hapticFeedback\":true," +
            "\"profile\":\"standard\",\"steamAppId\":999," +
            "\"steamAppIdVerified\":false,\"executables\":[\"Unsafe.exe\"]}]}";
        var unverifiedList = CreateGameList(unverifiedJson);
        Assert(!unverifiedList.TryFindByExecutable("Unsafe.exe", out game),
            "An executable tied to an unverified Steam AppID entered the runtime index.");
        Assert(!unverifiedList.TryFindBySteamAppId(999, out game),
            "An unverified Steam AppID entered the runtime identity index.");

        const string replacementJson = "{\"games\":[{" +
            "\"title\":\"Gamma Game\",\"normalized\":\"gammagame\"," +
            "\"adaptiveTriggers\":true,\"hapticFeedback\":true," +
            "\"profile\":\"standard\",\"steamAppId\":30,\"steamAppIdVerified\":true," +
            "\"executables\":[\"GammaGame.exe\"]}]}";
        ReloadGameList(gameList, replacementJson);
        Assert(!gameList.TryFindByExecutable("AlphaGame.exe", out game),
            "Reloading the cloud database retained a stale executable mapping.");
        Assert(gameList.TryFindByExecutable("GammaGame.exe", out game) &&
               game != null && game.Title == "Gamma Game",
            "Reloading the cloud database did not publish the new executable snapshot.");
    }

    private static void TestDatabaseExecutableMissPerformance()
    {
        var gameList = CreateGameList();
        SupportedGame ignored;
        const string missingPath = @"E:\Games\Missing\Missing.exe";

        for (int i = 0; i < 5000; i++) gameList.TryFindByExecutable(missingPath, out ignored);

        var samples = new long[20000];
        for (int i = 0; i < samples.Length; i++)
        {
            long started = Stopwatch.GetTimestamp();
            gameList.TryFindByExecutable(missingPath, out ignored);
            samples[i] = Stopwatch.GetTimestamp() - started;
        }
        Array.Sort(samples);
        double p99Milliseconds = samples[(samples.Length * 99) / 100] * 1000.0 / Stopwatch.Frequency;
        Console.WriteLine("Database-executable miss p99: {0:F6} ms", p99Milliseconds);
        Assert(p99Milliseconds <= 0.05,
            "The database-executable miss exceeded the 0.05 ms p99 budget.");
    }

    private static void TestGameProcessSessionPidHandoff()
    {
        var gameList = CreateGameList();
        var game = FindGame(gameList, "Alpha Game");
        var tracker = new GameProcessSessionTracker();
        var startedAt = new DateTime(2026, 9, 3, 12, 0, 0, DateTimeKind.Utc);
        var grace = TimeSpan.FromSeconds(2);

        tracker.Start(game, 100, @"D:\Games\Alpha\Launcher.exe");
        Assert(tracker.HasSession && tracker.ProcessCount == 1,
            "Starting a detected game did not register its first PID.");

        Assert(tracker.TryAttach(game, 101, @"D:\Games\Alpha\AlphaGame.exe"),
            "A second PID for the same game was not attached.");
        Assert(tracker.ProcessCount == 2,
            "Attaching the game executable replaced the launcher PID instead of tracking both.");

        Assert(tracker.Remove(100, startedAt, grace),
            "The launcher PID was not removed.");
        Assert(tracker.ProcessCount == 1 && !tracker.IsAwaitingReplacement,
            "Closing one PID incorrectly put a multi-PID session into its exit grace period.");

        Assert(tracker.Remove(101, startedAt, grace),
            "The final game PID was not removed.");
        Assert(tracker.IsAwaitingReplacement,
            "Closing the final game PID did not start the replacement grace period.");
        Assert(!tracker.ShouldStop(startedAt.AddMilliseconds(1999)),
            "The game session expired before the full PID replacement grace period.");

        Assert(tracker.TryAttach(game, 102, @"D:\Games\Alpha\AlphaGame-Win64.exe"),
            "A replacement PID for the same game was not accepted during the grace period.");
        Assert(!tracker.IsAwaitingReplacement && !tracker.ShouldStop(startedAt.AddSeconds(3)),
            "Attaching a replacement PID did not cancel the pending teardown.");

        var otherGame = new SupportedGame
        {
            Title = "Beta Game",
            Normalized = "betagame",
            SteamAppId = 654321,
            SteamAppIdVerified = true
        };
        Assert(!tracker.TryAttach(otherGame, 200, @"D:\Games\Beta\BetaGame.exe"),
            "A PID belonging to another game was attached to the active session.");

        Assert(tracker.Remove(102, startedAt, grace),
            "The replacement game PID was not removed.");
        Assert(tracker.ShouldStop(startedAt.AddSeconds(2)),
            "The session did not expire after the replacement grace period elapsed.");
    }

    private static void TestPlatformClientsNeverCountAsGameProcesses()
    {
        var excluded = new[]
        {
            "steam.exe",
            @"C:\Program Files (x86)\Steam\steamwebhelper.exe",
            "Battle.net.exe",
            "Agent.exe",
            "EpicGamesLauncher.exe",
            "EADesktop.exe",
            "UbisoftConnect.exe",
            "GalaxyClient.exe",
            "RockstarGamesLauncher.exe",
            "XboxPcApp.exe",
            "RiotClientServices.exe",
            "Playnite.FullscreenApp.exe"
        };

        foreach (var executable in excluded)
        {
            Assert(PlatformClientProcessFilter.IsExcluded(executable),
                "A generic game-platform client was allowed to count as a game PID: " + executable);
        }

        Assert(!PlatformClientProcessFilter.IsExcluded("GenshinImpact.exe"),
            "A real game executable was rejected as a generic platform client.");
        Assert(!PlatformClientProcessFilter.IsExcluded("launcher.exe"),
            "A game-specific launcher name was rejected without evidence that it is a platform client.");
    }

    private static void TestShortGameNamesCannotFuzzyMatchUnrelatedProcesses()
    {
        const string json = "{\"games\":[" +
            "{\"title\":\"Control\",\"normalized\":\"control\"," +
            "\"adaptiveTriggers\":true,\"hapticFeedback\":false," +
            "\"profile\":\"standard\",\"steamAppId\":0,\"steamAppIdVerified\":false}," +
            "{\"title\":\"Alpha Game\",\"normalized\":\"alphagame\"," +
            "\"adaptiveTriggers\":true,\"hapticFeedback\":true," +
            "\"profile\":\"standard\",\"steamAppId\":123456,\"steamAppIdVerified\":true}]}";
        var gameList = CreateGameList(json);

        SupportedGame resolved;
        Assert(gameList.TryFindExactGame("Control", out resolved) &&
               resolved != null && resolved.Title == "Control",
            "The real Control title no longer resolved exactly.");
        Assert(!gameList.TryFindGame("Controlify", out resolved),
            "Controlify incorrectly activated the game Control.");
        Assert(!gameList.TryFindGame("Game Controller Support", out resolved),
            "A generic controller process incorrectly activated the game Control.");
        Assert(!gameList.TryFindGame("Flydigi Control Center", out resolved),
            "A controller utility incorrectly activated the game Control.");
        Assert(gameList.TryFindGame("Alpha Game Deluxe Edition", out resolved) &&
               resolved != null && resolved.Title == "Alpha Game",
            "A sufficiently specific catalogue title lost safe fuzzy matching.");
    }

    private static void TestPidTrackingFastPathPerformance()
    {
        var tracker = new GameProcessSessionTracker();
        var game = new SupportedGame
        {
            Title = "Alpha Game",
            Normalized = "alphagame",
            SteamAppId = 123456,
            SteamAppIdVerified = true
        };
        tracker.Start(game, 100, @"D:\Games\Alpha\AlphaGame.exe");

        var sync = new object();
        for (int i = 0; i < 5000; i++)
        {
            lock (sync) tracker.Contains(999);
            PlatformClientProcessFilter.IsExcluded("AlphaGame.exe");
        }

        var samples = new long[20000];
        for (int i = 0; i < samples.Length; i++)
        {
            long started = Stopwatch.GetTimestamp();
            lock (sync) tracker.Contains(999);
            PlatformClientProcessFilter.IsExcluded("AlphaGame.exe");
            samples[i] = Stopwatch.GetTimestamp() - started;
        }

        Array.Sort(samples);
        double p99Milliseconds = samples[(samples.Length * 99) / 100] * 1000.0 / Stopwatch.Frequency;
        Console.WriteLine("PID/filter fast-path p99: {0:F6} ms", p99Milliseconds);
        Assert(p99Milliseconds <= 0.05,
            "The PID and platform-client checks exceeded the 0.05 ms p99 budget.");
    }

    private static void TestGeneratedDatabaseExecutableCoverage()
    {
        var databasePath = Path.GetFullPath(Path.Combine(
            AppDomain.CurrentDomain.BaseDirectory,
            "..", "..", "..", "data", "supported_games.json"));
        Assert(File.Exists(databasePath), "The generated supported-games database is missing.");

        var gameList = CreateGameList(File.ReadAllText(databasePath, Encoding.UTF8));
        var executableGames = gameList.GetAllGames().Count(game => game.Executables.Length > 0);
        Assert(executableGames >= 100,
            "The generated database contains suspiciously few Discord executable mappings.");
        var manualFixGames = gameList.GetAllGames().Where(game => game.RequiresManualFix).ToList();
        Assert(manualFixGames.Count >= 20,
            "The generated database lost the PCGamingWiki RequireManualFix metadata.");
        Assert(manualFixGames.All(game => !string.IsNullOrWhiteSpace(game.ManualFixUrl)),
            "A manual-fix game has no PCGamingWiki guidance URL.");
        Assert(manualFixGames.Count(game => ManualFixGuide.BuildEntries(game).Count > 0) >= 20,
            "The generated database lost the PCGamingWiki manual-fix notes.");
        var translatableGames = manualFixGames.Where(game => ManualFixGuide.BuildEntries(game, "fr")
            .Any(entry => entry.Note.Length > 3 && !ManualFixGuide.BuildEntries(game, "en")
                .Any(english => english.Note == entry.Note))).Count();
        Assert(translatableGames >= 25,
            "The generated database lost the translations of the manual-fix notes.");

        SupportedGame resolved;
        Assert(gameList.TryFindByExecutable(@"C:\Games\Apex\r5apex.exe", out resolved) &&
               resolved != null && resolved.Title == "Apex Legends",
            "The generated Discord executable index did not resolve a known supported game.");
        Assert(gameList.TryFindByExecutable(
                   @"C:\Program Files (x86)\Steam\steamapps\common\Call of Duty HQ\cod.exe",
                   out resolved) &&
               resolved != null && resolved.Title == "Call of Duty",
            "The shared Call of Duty HQ executable was not detected.");
    }

    // Issue #29: "addedAt" drives the "Recently added" home shelf.
    private static void TestCatalogAddedDates()
    {
        var gameList = CreateGameList("{\"games\":[" +
            "{\"title\":\"Dated\",\"normalized\":\"dated\",\"adaptiveTriggers\":true,\"addedAt\":\"2026-09-29\"}," +
            "{\"title\":\"Undated\",\"normalized\":\"undated\",\"hapticFeedback\":true}," +
            "{\"title\":\"Bad Date\",\"normalized\":\"baddate\",\"hapticFeedback\":true,\"addedAt\":\"2026-02-30\"}," +
            "{\"title\":\"Timestamp\",\"normalized\":\"timestamp\",\"hapticFeedback\":true,\"addedAt\":\"2026-09-29T10:00:00Z\"}]}");
        var games = gameList.GetAllGames().ToDictionary(game => game.Normalized);
        Assert(games["dated"].AddedAt == new DateTime(2026, 9, 29), "A valid catalogue addedAt date was not parsed.");
        Assert(games["dated"].AddedAt.Value.Kind == DateTimeKind.Utc, "addedAt must be a UTC calendar date.");
        Assert(games["undated"].AddedAt == null, "A game without addedAt must stay undated.");
        Assert(games["baddate"].AddedAt == null, "An impossible addedAt date was accepted.");
        Assert(games["timestamp"].AddedAt == null, "Only plain YYYY-MM-DD addedAt values are accepted.");

        var databasePath = Path.GetFullPath(Path.Combine(
            AppDomain.CurrentDomain.BaseDirectory, "..", "..", "..", "data", "supported_games.json"));
        var generated = CreateGameList(File.ReadAllText(databasePath, Encoding.UTF8)).GetAllGames();
        Assert(generated.All(game => game.AddedAt.HasValue), "Every generated catalogue entry should carry addedAt.");
        Assert(generated.Any(game => game.AddedAt.Value > generated.Min(other => other.AddedAt.Value)),
            "The generated catalogue lost its post-import additions.");
    }

    private static CloudGameListService CreateGameList()
    {
        const string json = "{\"games\":[{" +
            "\"title\":\"Alpha Game\",\"normalized\":\"alphagame\"," +
            "\"adaptiveTriggers\":true,\"hapticFeedback\":true," +
            "\"profile\":\"standard\",\"steamAppId\":123456,\"steamAppIdVerified\":true}]}";
        return CreateGameList(json);
    }

    private static CloudGameListService CreateGameList(string json)
    {
        var service = new CloudGameListService();
        ReloadGameList(service, json);
        return service;
    }

    private static void ReloadGameList(CloudGameListService service, string json)
    {
        var method = typeof(CloudGameListService).GetMethod(
            "ParseAndLoadJson", BindingFlags.Instance | BindingFlags.NonPublic);
        Assert(method != null && (bool)method.Invoke(service, new object[] { json }),
            "The test game database could not be loaded.");
    }

    private static SupportedGame FindGame(CloudGameListService service, string title)
    {
        SupportedGame game;
        Assert(service.TryFindExactGame(title, out game), "The expected test game was not found.");
        return game;
    }

    private static void WaitUntil(Func<bool> condition, TimeSpan timeout, string message)
    {
        var started = Stopwatch.StartNew();
        while (started.Elapsed < timeout)
        {
            if (condition()) return;
            Thread.Sleep(10);
        }
        throw new InvalidOperationException(message);
    }

    private static bool FileExistsWithoutText(string path, string unwantedText)
    {
        try
        {
            return File.Exists(path) && !File.ReadAllText(path).Contains(unwantedText);
        }
        catch (IOException)
        {
            // Atomic persistence can hold the destination for a few
            // milliseconds. WaitUntil will retry until the writer releases it.
            return false;
        }
        catch (UnauthorizedAccessException)
        {
            return false;
        }
    }

    private static void TestSteamAlreadyRunningDetection()
    {
        var session = new DateTime(2026, 10, 9, 12, 0, 0, DateTimeKind.Utc);
        var before = session.AddMinutes(-30);
        var restarted = session.AddMinutes(-5);
        DateTime? steamStart;

        Assert(!SteamProcessChecker.Decide(new DateTime?[0], session, null, out steamStart),
            "No Steam process must not warn");
        Assert(!SteamProcessChecker.Decide(new DateTime?[] { session.AddSeconds(5) }, session, null, out steamStart),
            "Steam started after isolation must not warn");
        Assert(SteamProcessChecker.Decide(new DateTime?[] { before }, session, null, out steamStart) && steamStart == before,
            "Steam already running when isolation started must warn");
        Assert(!SteamProcessChecker.Decide(new DateTime?[] { before }, session, before, out steamStart),
            "The same Steam instance must be warned only once");
        Assert(SteamProcessChecker.Decide(new DateTime?[] { restarted }, session, before, out steamStart) && steamStart == restarted,
            "A restarted Steam instance that predates the session must warn again");
        Assert(SteamProcessChecker.Decide(new DateTime?[] { null }, session, null, out steamStart),
            "An unreadable Steam start time is treated as already running");
        Assert(!SteamProcessChecker.Decide(new DateTime?[] { null }, session, DateTime.MinValue, out steamStart),
            "An unreadable Steam start time is warned only once");
    }

    private static void TestInstallerIdentityIgnoresVersionResourcePadding(string root)
    {
        string padding = new string(' ', 45);

        Assert(ReleaseSecurity.NormalizeVersionField(null) == string.Empty,
            "a missing version field should normalize to an empty string");
        Assert(ReleaseSecurity.NormalizeVersionField(new string(' ', 20)) == string.Empty,
            "an all-padding field such as the blank Inno FileVersion should normalize to empty");
        Assert(ReleaseSecurity.NormalizeVersionField("ApexSenseBridge" + padding) == "ApexSenseBridge",
            "trailing spaces added by Inno Setup should be removed");
        Assert(ReleaseSecurity.NormalizeVersionField("\0 \t1.0.2 \0\r\n \0") == "1.0.2",
            "mixed leading and trailing whitespace and NUL padding should be removed");
        Assert(ReleaseSecurity.NormalizeVersionField("Apex SenseBridge") == "Apex SenseBridge",
            "interior spaces are part of the value and must be preserved");
        Assert(ReleaseSecurity.NormalizeVersionField("Apex\0SenseBridge") == "Apex\0SenseBridge",
            "interior NUL characters are part of the value and must be preserved");

        string[] acceptedProducts =
        {
            "ApexSenseBridge",
            "ApexSenseBridge" + padding,
            "ApexSenseBridge\0\0",
            "  apexsensebridge \0 "
        };
        foreach (string product in acceptedProducts)
        {
            Assert(ReleaseSecurity.IsExpectedProductName(product),
                "a padded ApexSenseBridge product name should be accepted: [" + product + "]");
        }

        string[] rejectedProducts =
        {
            null,
            string.Empty,
            padding,
            "ApexSenseBridgeTray",
            "ApexSenseBridge Setup" + padding,
            "Apex SenseBridge",
            "ApexSenseBridge\0Tray",
            "USBip" + padding
        };
        foreach (string product in rejectedProducts)
        {
            Assert(!ReleaseSecurity.IsExpectedProductName(product),
                "a different product name must be rejected: [" + product + "]");
        }

        Assert(ReleaseSecurity.MatchesReleaseVersion("1.0.2" + padding, "v1.0.2"),
            "a space-padded product version should match the release tag");
        Assert(ReleaseSecurity.MatchesReleaseVersion("1.0.2\0" + padding, "1.0.2"),
            "a NUL-then-space padded product version should match the release tag");
        Assert(ReleaseSecurity.MatchesReleaseVersion(" 1.0.2.0 ", " V1.0.2 "),
            "padding on the release tag side should be ignored too");
        Assert(ReleaseSecurity.MatchesReleaseVersion("1.0.2", "1.0.2" + padding),
            "a padded expected version should match an exact product version");
        Assert(ReleaseSecurity.MatchesReleaseVersion("1.3.0-beta.1" + padding, "v1.3.0-beta.1"),
            "A pre-release setup was refused for its own release.");
        Assert(ReleaseSecurity.MatchesReleaseVersion("1.3.0", "v1.3.0-beta.1"),
            "A numeric package version was refused for its pre-release.");
        Assert(!ReleaseSecurity.MatchesReleaseVersion("1.3.0-beta.1", "1.3.0"),
            "A pre-release setup was accepted as the final release.");
        Assert(!ReleaseSecurity.MatchesReleaseVersion("1.3.0-beta.1", "1.3.0-beta.2"),
            "A pre-release setup was accepted for another pre-release.");
        Assert(!ReleaseSecurity.MatchesReleaseVersion("1.2.1-beta.1", "1.3.0-beta.1"),
            "Another version was accepted because its label matched.");
        Assert(!ReleaseSecurity.MatchesReleaseVersion("1.3.0-", "1.3.0-") &&
               !ReleaseSecurity.MatchesReleaseVersion("-beta.1", "-beta.1"),
            "A malformed pre-release version was accepted.");
        Assert(!ReleaseSecurity.MatchesReleaseVersion("1.0.3" + padding, "1.0.2"),
            "a different patch version must be rejected");
        Assert(!ReleaseSecurity.MatchesReleaseVersion("1.1.2" + padding, "1.0.2"),
            "a different minor version must be rejected");
        Assert(!ReleaseSecurity.MatchesReleaseVersion("2.0.2" + padding, "1.0.2"),
            "a different major version must be rejected");
        Assert(!ReleaseSecurity.MatchesReleaseVersion("1.0" + padding, "1.0.2"),
            "a product version without a build number must be rejected");
        Assert(!ReleaseSecurity.MatchesReleaseVersion(string.Empty, "1.0.2"),
            "a blank product version must be rejected");
        Assert(!ReleaseSecurity.MatchesReleaseVersion(null, "1.0.2"),
            "a missing product version must be rejected");
        Assert(!ReleaseSecurity.MatchesReleaseVersion("garbage" + padding, "1.0.2"),
            "an unparsable product version must be rejected");
        Assert(!ReleaseSecurity.MatchesReleaseVersion("1.0.2", "garbage"),
            "an unparsable release tag must be rejected");
        Assert(!ReleaseSecurity.MatchesReleaseVersion("1.0.2", padding),
            "a blank release tag must be rejected");

        const string subject = "CN=ApexSenseBridge contributors, O=ApexSenseBridge";
        Assert(ReleaseSecurity.IsSamePublisher(subject, subject.ToLowerInvariant()),
            "the same signer subject should match regardless of case");
        Assert(!ReleaseSecurity.IsSamePublisher(subject, "CN=Someone Else, O=Someone Else"),
            "a different signer must be rejected");
        Assert(!ReleaseSecurity.IsSamePublisher(subject, subject + padding),
            "the signer subject is compared strictly and is never padded");
        Assert(!ReleaseSecurity.IsSamePublisher(null, null) &&
               !ReleaseSecurity.IsSamePublisher(string.Empty, string.Empty),
            "missing signer subjects must be rejected");

        const string otherSubject = "CN=Someone Else, O=Someone Else";
        Assert(ReleaseSecurity.IsAcceptedPublisher(subject, string.Empty) &&
               ReleaseSecurity.IsAcceptedPublisher(subject, null) &&
               !ReleaseSecurity.IsAcceptedPublisher(string.Empty, string.Empty) &&
               !ReleaseSecurity.IsAcceptedPublisher(null, null) &&
               ReleaseSecurity.IsAcceptedPublisher(subject, subject) &&
               !ReleaseSecurity.IsAcceptedPublisher(otherSubject, subject),
            "an install without a trusted signature accepts any signer; a signed install accepts only its own publisher");

        string innoFixture = FindRepositoryFile(Path.Combine(
            "third_party", "prerequisites", "USBip-0.9.8.0-x64.exe"));
        Assert(innoFixture != null, "the tracked Inno Setup prerequisite used as a padding fixture is missing");
        FileVersionInfo genuine = FileVersionInfo.GetVersionInfo(innoFixture);
        Assert(genuine.ProductName.Length > "USBip".Length &&
               ReleaseSecurity.NormalizeVersionField(genuine.ProductName) == "USBip",
            "a genuine Inno Setup binary pads its product name with trailing spaces");
        Assert(genuine.ProductVersion.Length > "0.9.8.0".Length &&
               ReleaseSecurity.MatchesReleaseVersion(genuine.ProductVersion, "v0.9.8"),
            "a genuine Inno Setup binary pads its product version with trailing spaces");

        string paddedSetup = CompileVersionedExecutable(
            root, "padded-setup.exe", "ApexSenseBridge" + padding, "1.0.2" + padding);
        Assert(FileVersionInfo.GetVersionInfo(paddedSetup).ProductName.Length > "ApexSenseBridge".Length,
            "the padded test executable should really carry a padded product name");
        string error;
        Assert(!ReleaseSecurity.VerifyInstaller(paddedSetup, "v1.0.2", paddedSetup, out error),
            "an unsigned setup must still be rejected");
        Assert(error != null && error.IndexOf("Authenticode", StringComparison.Ordinal) >= 0,
            "padded identity fields should pass the product and version checks and fail only the "
            + "signature check, not: " + error);
        Assert(!ReleaseSecurity.VerifyInstaller(paddedSetup, null, paddedSetup, out error) &&
               error != null && error.IndexOf("Authenticode", StringComparison.Ordinal) >= 0,
            "a padded product name should pass when no release version is required");
        Assert(!ReleaseSecurity.VerifyInstaller(paddedSetup, "v1.0.3", paddedSetup, out error) &&
               error != null && error.IndexOf("does not match", StringComparison.Ordinal) >= 0,
            "a padded setup for another release must still be rejected by version");

        string otherProduct = CompileVersionedExecutable(
            root, "other-product.exe", "SomethingElse" + padding, "1.0.2" + padding);
        Assert(!ReleaseSecurity.VerifyInstaller(otherProduct, "v1.0.2", otherProduct, out error) &&
               error != null && error.IndexOf("not an ApexSenseBridge setup", StringComparison.Ordinal) >= 0,
            "a padded setup for another product must still be rejected by product name");

        string otherVersion = CompileVersionedExecutable(
            root, "other-version.exe", "ApexSenseBridge" + padding, "9.9.9" + padding);
        Assert(!ReleaseSecurity.VerifyInstaller(otherVersion, "v1.0.2", otherVersion, out error) &&
               error != null && error.IndexOf("does not match", StringComparison.Ordinal) >= 0,
            "a padded setup with a different version must still be rejected by version");

        Assert(!ReleaseSecurity.VerifyInstaller(
                Path.Combine(root, "not-downloaded.exe"), "v1.0.2", paddedSetup, out error) &&
               error != null && error.IndexOf("missing", StringComparison.Ordinal) >= 0,
            "a missing setup file must be rejected");
    }

    private static string CompileVersionedExecutable(
        string root, string fileName, string productName, string productVersion)
    {
        string path = Path.Combine(root, fileName);
        string source =
            "using System.Reflection;\n" +
            "[assembly: AssemblyProduct(\"" + productName + "\")]\n" +
            "[assembly: AssemblyInformationalVersion(\"" + productVersion + "\")]\n" +
            "[assembly: AssemblyFileVersion(\"1.0.2.0\")]\n" +
            "internal static class Program { private static int Main() { return 0; } }\n";
        var parameters = new System.CodeDom.Compiler.CompilerParameters
        {
            GenerateExecutable = true,
            GenerateInMemory = false,
            OutputAssembly = path
        };
        using (var provider = new Microsoft.CSharp.CSharpCodeProvider())
        {
            System.CodeDom.Compiler.CompilerResults results = provider.CompileAssemblyFromSource(parameters, source);
            if (results.Errors.HasErrors)
            {
                throw new InvalidOperationException(
                    "The versioned test executable did not compile: " + results.Errors[0].ErrorText);
            }
        }
        return path;
    }

    internal static string FindRepositoryFile(string relativePath)
    {
        string directory = AppDomain.CurrentDomain.BaseDirectory;
        for (int depth = 0; depth < 8 && !string.IsNullOrEmpty(directory); depth++)
        {
            string candidate = Path.Combine(directory, relativePath);
            if (File.Exists(candidate))
            {
                return candidate;
            }

            directory = Path.GetDirectoryName(directory.TrimEnd('\\'));
        }

        return null;
    }

    private static void TestCoverMemoryBudget()
    {
        Assert(CoverDecodeSize.DecodePixelWidth(1200, 1800) == 360, "A 2x library cover is not decoded at the shelf width.");
        Assert(CoverDecodeSize.DecodePixelWidth(600, 900) == 360, "A library cover is not decoded at the shelf width.");
        Assert(CoverDecodeSize.DecodePixelWidth(460, 215) == 0, "A landscape header is shrunk below the portrait height it fills.");
        Assert(CoverDecodeSize.DecodePixelWidth(1920, 1080) == 960, "A large landscape image does not keep 540 pixels of height.");
        Assert(CoverDecodeSize.DecodePixelWidth(300, 450) == 0, "A small cover is upscaled while decoding.");
        Assert(CoverDecodeSize.DecodePixelWidth(0, 900) == 0, "An unknown image size requests a decode width.");

        var cache = new BoundedLruCache<string, int>(3, StringComparer.OrdinalIgnoreCase);
        cache.Set("a", 1);
        cache.Set("b", 2);
        cache.Set("c", 3);
        int value;
        Assert(cache.TryGet("A", out value) && value == 1, "The cover cache is not case-insensitive.");
        cache.Set("d", 4);
        Assert(!cache.TryGet("b", out value), "The least recently used cover was not evicted.");
        Assert(cache.TryGet("a", out value) && cache.TryGet("c", out value) && cache.TryGet("d", out value) && cache.Count == 3,
            "A recently used cover was evicted.");
        cache.Set("c", 30);
        Assert(cache.Count == 3 && cache.TryGet("c", out value) && value == 30,
            "Replacing a cover changed the cache size or kept the old image.");
        cache.Clear();
        Assert(cache.Count == 0 && !cache.TryGet("a", out value), "Clearing the cover cache kept an entry.");
    }

    private static void TestStartupDiagnosticsReport()
    {
        var previousCulture = Thread.CurrentThread.CurrentCulture;
        var previousUiCulture = Thread.CurrentThread.CurrentUICulture;
        try
        {
            var chinese = new CultureInfo("zh-CN");
            Thread.CurrentThread.CurrentCulture = chinese;
            Thread.CurrentThread.CurrentUICulture = chinese;
            StartupDiagnostics.ResetForTests();

            StartupDiagnostics.Mark("settings");
            var ballast = new byte[8 * 1024 * 1024];
            ballast[ballast.Length - 1] = 1;
            StartupDiagnostics.Mark("tray-icon");
            for (int i = 0; i < StartupDiagnostics.MaxPhases * 3; i++) StartupDiagnostics.Mark("flood");
            StartupDiagnostics.Complete();
            StartupDiagnostics.Mark("late");

            var report = StartupDiagnostics.Describe();
            GC.KeepAlive(ballast);
            var phaseLines = report.Split('\n').Count(line => line.TrimStart().StartsWith("phase ", StringComparison.Ordinal));

            Assert(report.Contains("culture zh-CN/zh-CN"), "startup diagnostics must name the active culture: " + report);
            Assert(report.Contains("phase settings at ") && report.Contains("phase tray-icon at "),
                "startup diagnostics must list recorded phases in order: " + report);
            Assert(phaseLines == StartupDiagnostics.MaxPhases, "startup phase history must stay bounded, got " + phaseLines);
            Assert(!report.Contains("phase late"), "phases after startup completion must not be recorded");
            Assert(report.Contains("during flood") && report.Contains("managed ") && report.Contains("private "),
                "the failure line must report the current phase and both memory figures: " + report);
            Assert(report.Contains("address space: ") && report.Contains("largest free block "),
                "the failure report must describe the address space: " + report);
            Assert(report.All(c => c < 128), "startup diagnostics must be culture invariant ASCII: " + report);
            Assert(report.Length < 8192, "startup diagnostics must stay small, got " + report.Length);
            Assert(StartupDiagnostics.PrivateBytes() >= ballast.Length, "private bytes must include the managed heap");
            Assert(StartupDiagnostics.LargestFreeBlock() > 0, "the address-space walk must find a free block");
        }
        finally
        {
            Thread.CurrentThread.CurrentCulture = previousCulture;
            Thread.CurrentThread.CurrentUICulture = previousUiCulture;
            StartupDiagnostics.ResetForTests();
        }
    }

    private static void Assert(bool condition, string message)
    {
        assertions++;
        if (!condition) throw new InvalidOperationException(message);
    }
}
