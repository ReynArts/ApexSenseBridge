using ApexSenseBridge.Common;
using ApexSenseBridgeTray.Common;
using ApexSenseBridgeTray.Models;
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Text.RegularExpressions;
using System.Threading;

namespace ApexSenseBridgeTray.Services
{
    public class EngineSessionManager
    {
        private const string HidHideBusyMarker = "HidHide is busy: ";
        private const string HidHideFilterMissingMarker = "HidHide filter missing: ";
        private const string HidHideInverseMarker = "HidHide is in inverse mode, ";
        private const string SpaceStationProxyUnverifiedMarker = "Space Station virtual gamepad unverified: ";
        // Engine waits up to 10 s for the HidHide control device on top of its normal startup.
        private const int MinimumInitializationSeconds = 30;
        private const int DualBridgeExtraSeconds = 45;
        private static readonly Regex ExecutableInParentheses =
            new Regex(@"\(([^()\s]+\.exe)\)", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);

        // Recognizes the engine's "HidHide control device is held by another application" failure.
        internal static bool TryParseHidHideBusy(string reason, out string[] executables)
        {
            executables = new string[0];
            if (string.IsNullOrEmpty(reason)) return false;
            int marker = reason.IndexOf(HidHideBusyMarker, StringComparison.Ordinal);
            if (marker < 0) return false;
            var found = new List<string>();
            foreach (Match match in ExecutableInParentheses.Matches(reason.Substring(marker + HidHideBusyMarker.Length)))
                if (!found.Contains(match.Groups[1].Value)) found.Add(match.Groups[1].Value);
            executables = found.ToArray();
            return true;
        }

        internal static string IsolationFailureKey(string reason)
        {
            if (string.IsNullOrEmpty(reason)) return null;
            if (reason.IndexOf(HidHideFilterMissingMarker, StringComparison.Ordinal) >= 0) return "Loc_HidHideFilterMissing";
            if (reason.IndexOf(HidHideInverseMarker, StringComparison.Ordinal) >= 0) return "Loc_HidHideInverse";
            if (reason.IndexOf(SpaceStationProxyUnverifiedMarker, StringComparison.Ordinal) >= 0) return "Loc_SpaceStationProxyUnverified";
            return null;
        }

        public bool CanRetryHidHideBusy
        {
            get
            {
                string[] ignored;
                lock (syncLock)
                    return failed && !isStarting && !isStopping && activeSession == null &&
                           activeGameTitle != null && activeProfileName != null &&
                           TryParseHidHideBusy(lastReason, out ignored);
            }
        }

        public bool RetryLastStart(TraySettings settings, out string error)
        {
            string game, profile;
            int slot;
            lock (syncLock)
            {
                game = activeGameTitle; profile = activeProfileName; slot = activeApexSlot;
            }
            if (game == null || profile == null) { error = "Loc_RecoveryBusy"; return false; }
            return StartSession(game, profile, settings, slot, out error);
        }

        private const string EngineSessionMutexName =
            @"Local\ApexSenseBridge.ActiveSession.Owner.v1";
        private readonly object syncLock = new object();
        private BridgeSession activeSession;
        private string activeGameTitle;
        private string activeProfile;
        private bool isStarting;
        private bool isStopping;
        private bool switchingController;
        private bool controllerSwitchCancelled;
        private bool firmwareUpdateRunning;
        private string activeControllerKey;
        private string manualModeGame;
        private string appliedTuningTitle;
        private BridgeRequest modelChangeRequest;
        private bool stopAfterStart;
        private string lastReason;
        private bool failed;
        private bool unexpectedExit;
        private bool controllerLost;
        private int unexpectedExitCode;
        private string controller;
        private readonly Timer healthTimer;
        private int checkingHealth;
        private string activeProfileName;
        private int activeApexSlot;
        private string padGame;
        private string refusedPadGame;
        private bool xboxPad;
        private readonly SessionRecoveryState recovery = new SessionRecoveryState();
        private BridgeSession.SessionInfo observedExternalSession;
        private readonly Func<string> engineLocator;
        private readonly Func<bool> externalSessionProbe;
        private readonly string sessionDiscoveryName;
        public SessionRecoveryState Recovery { get { lock (syncLock) return recovery.Snapshot(); } }
        public bool AutomaticActivationBlocked { get { lock (syncLock) return switchingController || firmwareUpdateRunning || recovery.BlocksAutomaticActivation; } }
        public bool FirmwareUpdateRunning { get { lock (syncLock) return firmwareUpdateRunning; } }
        public string ActiveControllerKey { get { lock (syncLock) return activeControllerKey; } }
        public void UpdateRecoveryController(bool available) { lock (syncLock) recovery.ControllerDetected(available); }
        public void DismissRecovery() { lock (syncLock) recovery.Dismiss(); StateChanged?.Invoke(); }
        internal void RefreshState() { StateChanged?.Invoke(); }

        internal bool ClearRecovery(string game)
        {
            lock (syncLock)
            {
                if (activeSession != null || isStarting || isStopping || recovery.Resuming || recovery.Owner != "Tray" ||
                    !string.Equals(recovery.Game, game, StringComparison.Ordinal)) return false;
                recovery.Clear();
                failed = false;
                lastReason = null;
                unexpectedExit = false;
            }
            StateChanged?.Invoke();
            return true;
        }

        internal bool StoppedUnexpectedly
        {
            get { lock (syncLock) return unexpectedExit && !SessionInProgress; }
        }

        private bool SessionInProgress
        {
            get { return activeSession != null || isStarting || isStopping || switchingController || recovery.Resuming; }
        }

        internal BridgeRequest TakeUnexpectedStop()
        {
            lock (syncLock)
            {
                if (!unexpectedExit || SessionInProgress || activeGameTitle == null || activeProfileName == null) return null;
                unexpectedExit = false;
                recovery.Clear();
                return new BridgeRequest { Title = activeGameTitle, Profile = activeProfileName, ApexSlot = activeApexSlot };
            }
        }

        internal const string FirmwareUpdateReason = "Loc_FirmwareUpdatePaused";

        internal BridgeRequest PauseForFirmwareUpdate()
        {
            BridgeRequest request = null;
            lock (syncLock)
            {
                firmwareUpdateRunning = true;
                if (activeSession != null || isStarting)
                    request = new BridgeRequest { Title = activeGameTitle, Profile = activeProfileName, ApexSlot = activeApexSlot };
                else if (recovery.Pending && recovery.Owner == "Tray")
                    request = new BridgeRequest { Title = recovery.Game, Profile = recovery.Profile, ApexSlot = recovery.ApexSlot };
                if (request != null) request.ModelChanged = true;
            }
            StopSession(FirmwareUpdateReason);
            StateChanged?.Invoke();
            return request;
        }

        internal void ResumeAfterFirmwareUpdate()
        {
            lock (syncLock)
            {
                firmwareUpdateRunning = false;
                if (lastReason == FirmwareUpdateReason) lastReason = null;
            }
            StateChanged?.Invoke();
        }

        internal BridgeRequest TakeModelChange()
        {
            lock (syncLock)
            {
                var request = modelChangeRequest;
                modelChangeRequest = null;
                return request;
            }
        }

        internal BridgeRequest TakeControllerLoss()
        {
            lock (syncLock)
            {
                if (activeSession != null || isStarting || isStopping || !recovery.Pending || recovery.Resuming ||
                    recovery.Owner != "Tray" || recovery.Interruption != 1) return null;
                var request = new BridgeRequest { Title = recovery.Game, Profile = recovery.Profile, ApexSlot = recovery.ApexSlot };
                recovery.Clear();
                unexpectedExit = false;
                return request;
            }
        }

        public bool ResumeSession(TraySettings settings, out string error)
        {
            string game, profile;
            int slot;
            lock (syncLock)
            {
                if (activeSession != null || isStarting || isStopping || !recovery.Begin())
                { error = "Loc_RecoveryBusy"; return false; }
                game = recovery.Game; profile = recovery.Profile; slot = recovery.ApexSlot;
            }
            StateChanged?.Invoke();
            bool success = false;
            int exitCode;
            try { success = StartSessionCore(game, profile, settings, slot, true, null, out error, out exitCode); return success; }
            finally { lock (syncLock) { if (recovery.Resuming) recovery.Complete(success); } StateChanged?.Invoke(); }
        }

        public EngineSessionManager() : this(() => InstallLocator.ResolveEngine(),
            "Local\\ApexSenseBridge.ActiveSession.Info.v1", IsExternalSessionActive) { }

        internal EngineSessionManager(Func<string> engineLocator, string discoveryName, Func<bool> externalSessionProbe)
        {
            this.engineLocator = engineLocator;
            this.externalSessionProbe = externalSessionProbe;
            sessionDiscoveryName = discoveryName;
            healthTimer = new Timer(CheckHealth, null, 500, 500);
        }

        public string StateName { get { lock (syncLock) { return isStarting ? "Starting" : isStopping ? "Stopping" : activeSession != null ? activeSession.ReadStatus().Phase.ToString() : failed ? "Failed" : "Stopped"; } } }
        public string LastReason { get { lock (syncLock) { return lastReason; } } }
        public string ActiveController { get { lock (syncLock) { return controller; } } }
        public bool ControllerLost { get { lock (syncLock) { return controllerLost; } } }
        public bool HasExternalSession { get { return externalSessionProbe(); } }
        public event Action StateChanged;

        internal static bool IsWaitingForController(string phase, bool controllerLost)
        {
            return controllerLost && phase == "Ready";
        }

        internal static string SessionStatusKey(string phase, bool controllerLost, bool interrupted)
        {
            if (interrupted) return "Loc_SessionInterrupted";
            return IsWaitingForController(phase, controllerLost) ? "Loc_SessionControllerLost" : "Loc_Session" + phase;
        }

        private bool SetControllerLost(bool lost)
        {
            if (controllerLost == lost) return false;
            controllerLost = lost;
            return true;
        }

        private static bool ReportsLostController(BridgeSession.SessionInfo info)
        {
            return info != null && info.Phase == SessionPhase.Ready && info.ControllerLost;
        }

        private void CheckHealth(object unused)
        {
            if (Interlocked.Exchange(ref checkingHealth, 1) != 0) return;
            try
            {
                string exitReason;
                bool lostToggled;
                bool stopped;
                lock (syncLock) stopped = ObserveHealth(out exitReason, out lostToggled);
                if (lostToggled) StateChanged?.Invoke();
                if (!stopped) return;
                StateChanged?.Invoke();
                SessionStopped?.Invoke(exitReason);
            }
            catch (Exception ex) { RaiseLogMessage("Session health: " + ex.Message); }
            finally { Interlocked.Exchange(ref checkingHealth, 0); }
        }

        private bool ObserveHealth(out string exitReason, out bool lostToggled)
        {
            exitReason = null;
            lostToggled = false;
            if (activeSession == null)
            {
                if (isStarting || isStopping) return false;
                var external = BridgeSession.ReadActiveSession(sessionDiscoveryName);
                if (external != null && external.Owner != "Tray")
                {
                    observedExternalSession = external;
                    lostToggled = SetControllerLost(ReportsLostController(external));
                    if (external.Phase == SessionPhase.Ready) recovery.Clear();
                    return false;
                }
                lostToggled = SetControllerLost(false);
                if (observedExternalSession == null) return false;
                var previous = observedExternalSession;
                observedExternalSession = null;
                var final = BridgeSession.ReadSessionStatus(previous.Token);
                if (final == null || final.Phase != SessionPhase.Failed ||
                    !recovery.Offer(previous.Game, previous.Profile, 0, final.Interruption, final.Stages, previous.Owner)) return false;
                activeGameTitle = previous.Game;
                activeProfile = previous.Profile;
                controller = previous.Controller;
                failed = true;
                lastReason = final.Message;
                exitReason = lastReason;
                return true;
            }
            var status = activeSession.ReadStatus();
            if (activeSession.ProcessId != 0)
            {
                lostToggled = SetControllerLost(ReportsLostController(status));
                return false;
            }
            SetControllerLost(false);
            failed = status.Phase != SessionPhase.Stopped;
            lastReason = status.Message;
            if (string.IsNullOrWhiteSpace(lastReason) || status.Phase == SessionPhase.Ready || status.Phase == SessionPhase.Stopping)
                lastReason = "Loc_ErrEngineUnexpectedExit";
            exitReason = lastReason;
            bool modelChanged = status.Interruption == BridgeSession.ModelChangedInterruption;
            modelChangeRequest = modelChanged
                ? new BridgeRequest { Title = activeGameTitle, Profile = activeProfileName, ApexSlot = activeApexSlot, ModelChanged = true }
                : null;
            if (modelChanged && !failed) lastReason = null;
            unexpectedExit = !modelChanged;
            unexpectedExitCode = status.ExitCode;
            if (!recovery.Offer(activeGameTitle, activeProfileName, activeApexSlot, status.Interruption, status.Stages)) recovery.Clear();
            activeSession.Dispose();
            activeSession = null;
            return true;
        }

        public void Dispose() { healthTimer.Dispose(); }

        public bool TryTakeUnexpectedExit(out int exitCode, out string reason)
        {
            lock (syncLock)
            {
                exitCode = unexpectedExitCode;
                reason = lastReason;
                if (!unexpectedExit || activeSession != null || isStarting || isStopping) return false;
                unexpectedExit = false;
                return true;
            }
        }

        public void ReportActivationRefused(string gameTitle, string reason)
        {
            lock (syncLock)
            {
                if (activeSession != null || isStarting || isStopping || recovery.BlocksAutomaticActivation) return;
                activeGameTitle = gameTitle;
                activeProfile = null;
                lastReason = reason;
                failed = true;
            }
            StateChanged?.Invoke();
        }

        public bool IsSessionActive
        {
            get
            {
                lock (syncLock)
                {
                    return activeSession != null;
                }
            }
        }

        public bool IsBusy
        {
            get
            {
                lock (syncLock)
                {
                    return isStarting || isStopping || switchingController;
                }
            }
        }

        private int gameProcessEngine;
        private uint gameProcessId;
        private string gameProcessTitle;

        public void SetManualModeGame(string title, TraySettings settings)
        {
            lock (syncLock) manualModeGame = title;
            RefreshTuningTitle(settings);
        }

        internal static string TuningTitle(string sessionTitle, string runningGame, TraySettings settings)
        {
            return settings != null && settings.ForcedProfile != "none" && settings.GetGameTuning(runningGame) != null
                ? runningGame : sessionTitle;
        }

        private void RefreshTuningTitle(TraySettings settings)
        {
            lock (syncLock)
            {
                if (activeSession == null || isStopping ||
                    string.Equals(appliedTuningTitle, TuningTitle(activeGameTitle, manualModeGame, settings), StringComparison.Ordinal)) return;
            }
            ApplyLiveTuning(settings);
        }

        public bool ApplyLiveTuning(TraySettings settings)
        {
            if (settings == null) return false;
            return UseTuningClient((client, applied, engine, sessionGame) =>
            {
                var model = applied.ControllerModel == 6 ? "apex6" : applied.ControllerModel == 4 ? "apex4" : "apex5";
                string tuningTitle;
                lock (syncLock) tuningTitle = TuningTitle(sessionGame, manualModeGame, settings);
                var change = settings.BuildLiveTuning(tuningTitle, model);
                if (change == null) return false;
                if (model == "apex6") settings.AddAudioHaptics(change, AudioHapticsGame(engine, tuningTitle));
                if (audioHapticsTest) change.AudioHaptics = true;
                if (!client.Submit(change)) return false;
                lock (syncLock) appliedTuningTitle = tuningTitle;
                return true;
            });
        }

        private volatile bool audioHapticsTest;

        internal bool BeginAudioHapticsTest(uint processId, TraySettings settings)
        {
            audioHapticsTest = true;
            var started = UseTuningClient((client, applied, engine, sessionGame) =>
            {
                if (!applied.AudioHapticsSupported) return false;
                var change = new SessionTuningChange { AudioHapticsProcessId = processId };
                settings.AddAudioHaptics(change, null);
                change.AudioHaptics = true;
                return client.Submit(change);
            });
            if (!started) audioHapticsTest = false;
            return started;
        }

        internal void EndAudioHapticsTest(TraySettings settings)
        {
            if (!audioHapticsTest) return;
            audioHapticsTest = false;
            UseTuningClient((client, applied, engine, sessionGame) =>
            {
                uint processId;
                lock (syncLock) processId = gameProcessEngine == engine ? gameProcessId : 0;
                var change = new SessionTuningChange { AudioHapticsProcessId = processId };
                if (settings != null) settings.AddAudioHaptics(change, AudioHapticsGame(engine, sessionGame));
                return client.Submit(change);
            });
        }

        public bool SetGameProcess(uint processId, string game, TraySettings settings)
        {
            if (settings == null || audioHapticsTest) return false;
            return UseTuningClient((client, applied, engine, sessionGame) =>
            {
                lock (syncLock)
                {
                    if (gameProcessEngine == engine && gameProcessId == processId && gameProcessTitle == game) return true;
                }
                if (applied.AudioHapticsSupported)
                {
                    var change = new SessionTuningChange { AudioHapticsProcessId = processId };
                    settings.AddAudioHaptics(change, game ?? sessionGame);
                    if (!client.Submit(change)) return false;
                }
                lock (syncLock)
                {
                    gameProcessEngine = engine;
                    gameProcessId = processId;
                    gameProcessTitle = game;
                }
                return true;
            });
        }

        internal SessionTuningState ReadLiveState()
        {
            SessionTuningState state = null;
            UseTuningClient((client, applied, engine, sessionGame) => { state = applied; return true; });
            return state;
        }

        internal string AudioHapticsGameTitle
        {
            get
            {
                lock (syncLock)
                {
                    return activeSession == null ? null : AudioHapticsGame(activeSession.ProcessId, activeGameTitle);
                }
            }
        }

        private string AudioHapticsGame(int engine, string sessionGame)
        {
            lock (syncLock) return gameProcessEngine == engine && gameProcessTitle != null ? gameProcessTitle : sessionGame;
        }

        private bool UseTuningClient(Func<SessionTuningClient, SessionTuningState, int, string, bool> action)
        {
            int processId;
            string gameTitle;
            lock (syncLock)
            {
                if (activeSession == null || isStopping) return false;
                processId = activeSession.ProcessId;
                gameTitle = activeGameTitle;
            }
            if (processId == 0) return false;
            try
            {
                var discovered = BridgeSession.ReadActiveSession(sessionDiscoveryName);
                if (discovered == null || discovered.EngineProcessId != processId) return false;
                using (var client = SessionTuningClient.Open(discovered.Token))
                {
                    if (client == null) return false;
                    var applied = client.ReadApplied();
                    return applied != null && action(client, applied, processId, gameTitle);
                }
            }
            catch
            {
                return false;
            }
        }

        public bool IsSessionHealthy
        {
            get
            {
                lock (syncLock)
                {
                    return activeSession != null && activeSession.ProcessId != 0;
                }
            }
        }

        public string ActiveGameTitle
        {
            get
            {
                lock (syncLock)
                {
                    return activeGameTitle ?? "Aucun";
                }
            }
        }

        public string ActiveProfile
        {
            get
            {
                lock (syncLock)
                {
                    return activeProfile ?? "none";
                }
            }
        }

        public event Action<string, string> SessionStarted;
        public event Action<string> SessionStopped;
        public event Action<string> SessionError;
        public event Action<string> SessionErrorNotification;
        public event Action<string> LogMessage;
        public event Action SteamAlreadyRunning;

        internal const string ControllerSwitchReason = "Switching bridge controller";

        internal bool UsesXboxPad { get { lock (syncLock) return activeSession != null && xboxPad; } }

        internal bool FollowGamePad(string game, TraySettings settings)
        {
            string key, session, profile;
            int slot;
            bool xbox;
            lock (syncLock)
            {
                if (settings == null || activeSession == null || isStarting || isStopping || switchingController ||
                    controllerLost || audioHapticsTest || string.IsNullOrEmpty(activeControllerKey)) return false;
                var title = string.IsNullOrWhiteSpace(game) ? activeGameTitle : game;
                xbox = settings.UsesXboxPad(title);
                if (xbox == xboxPad)
                {
                    refusedPadGame = null;
                    return false;
                }
                if (string.Equals(refusedPadGame, title, StringComparison.OrdinalIgnoreCase)) return false;
                padGame = title;
                key = activeControllerKey;
                session = activeGameTitle;
                profile = activeProfileName;
                slot = activeApexSlot;
            }
            RaiseLogMessage("Changing the virtual controller to " + (xbox ? "Xbox" : "DualSense") + " for the running game");
            string error;
            if (SwitchController(key, settings, out error)) return true;
            if (error == "Loc_ErrStartCancelled" || error == "Loc_RecoveryBusy") return false;
            string refused;
            lock (syncLock)
            {
                refused = padGame;
                padGame = null;
            }
            var restarted = StartSession(session, profile, settings, slot, out error);
            lock (syncLock) refusedPadGame = restarted ? refused : null;
            return false;
        }

        public bool SwitchController(string key, TraySettings settings, out string error)
        {
            string game, profile;
            int slot, exitCodeForSwitch;
            lock (syncLock)
            {
                if (string.IsNullOrEmpty(key) || activeSession == null ||
                    isStarting || isStopping || switchingController)
                { error = "Loc_RecoveryBusy"; return false; }
                switchingController = true;
                controllerSwitchCancelled = false;
                game = activeGameTitle;
                profile = activeProfileName;
                slot = activeApexSlot;
            }
            try
            {
                StopSession(ControllerSwitchReason);
                if (StateName == "Failed")
                { error = LastReason; return false; }
                return StartSessionCore(game, profile, settings, slot, false, null, out error, out exitCodeForSwitch, key);
            }
            finally
            {
                lock (syncLock) switchingController = false;
                StateChanged?.Invoke();
            }
        }

        public bool StartSession(string gameTitle, string profileName, TraySettings settings, out string error)
        {
            return StartSession(gameTitle, profileName, settings, 0, out error);
        }

        public bool StartSession(string gameTitle, string profileName, TraySettings settings,
                                 int apexProfileSlot, out string error)
        {
            int exitCode;
            return StartSession(gameTitle, profileName, settings, apexProfileSlot, out error, out exitCode);
        }

        public bool StartSession(string gameTitle, string profileName, TraySettings settings,
                                 int apexProfileSlot, out string error, out int exitCode)
        {
            return StartSession(gameTitle, profileName, settings, apexProfileSlot, null, out error, out exitCode);
        }

        internal bool StartSession(string gameTitle, string profileName, TraySettings settings,
                                 int apexProfileSlot, Func<int, string, bool> isAlreadyAnnounced,
                                 out string error, out int exitCode)
        {
            return StartSessionCore(gameTitle, profileName, settings, apexProfileSlot, false, isAlreadyAnnounced, out error, out exitCode);
        }

        private bool StartSessionCore(string gameTitle, string profileName, TraySettings settings,
                                 int apexProfileSlot, bool resuming, Func<int, string, bool> isAlreadyAnnounced,
                                 out string error, out int exitCode, string switchKey = null)
        {
            error = null;
            exitCode = 0;
            int engineExitCode = 0;

            lock (syncLock)
            {
                if (firmwareUpdateRunning) { error = FirmwareUpdateReason; return false; }
                if (switchKey != null && controllerSwitchCancelled)
                { error = "Loc_ErrStartCancelled"; return false; }
                if (activeSession != null || isStarting || isStopping || (switchingController && switchKey == null))
                {
                    error = "Une session est déjà active ou en cours d'initialisation.";
                    return false;
                }
                if (!resuming && recovery.BlocksAutomaticActivation)
                { error = "Loc_RecoveryBusy"; return false; }
                if (!resuming) recovery.Clear();
                if (switchKey == null)
                {
                    padGame = null;
                    refusedPadGame = null;
                }
                isStarting = true;
                stopAfterStart = false;
                activeGameTitle = gameTitle;
                activeProfile = profileName + (apexProfileSlot > 0 ? " / APEX " + apexProfileSlot : "");
                lastReason = null;
                failed = false;
                unexpectedExit = false;
                modelChangeRequest = null;
                controllerLost = false;
                controller = null;
                activeProfileName = profileName;
                activeApexSlot = apexProfileSlot;
            }
            StateChanged?.Invoke();

            try
            {
                if (externalSessionProbe())
                {
                    error = "Loc_ErrExternalSessionActive";
                    RaiseLogMessage(error);
                    RaiseSessionError(error);
                    return false;
                }

                var enginePath = engineLocator();
                if (string.IsNullOrWhiteSpace(enginePath))
                {
                    error = "Loc_ErrEngineMissing";
                    RaiseSessionError(error);
                    return false;
                }

                string tuningTitle;
                bool xbox;
                lock (syncLock)
                {
                    tuningTitle = TuningTitle(gameTitle, manualModeGame, settings);
                    xbox = settings != null && settings.UsesXboxPad(padGame ?? gameTitle);
                }
                var deviceArgument = switchKey != null
                    ? ControllerSelection.ExplicitDeviceArgument(switchKey)
                    : ControllerSelection.DevicePathArgument(settings != null ? settings.SelectedControllerKey : null);
                var args = BuildArguments(profileName, settings, apexProfileSlot, tuningTitle) + deviceArgument +
                    (xbox ? " --virtual-pad xbox" : string.Empty);
                RaiseLogMessage(string.Format("Starting bridge: {0} {1}", enginePath, args));

                int timeoutSec = Math.Max(MinimumInitializationSeconds,
                    settings != null ? settings.InitializationTimeoutSeconds : 20);
                if (deviceArgument.Length > 0 && settings != null && settings.DualBridgeEnabled) timeoutSec += DualBridgeExtraSeconds;
                var session = BridgeSession.TryStart(
                    enginePath,
                    args,
                    TimeSpan.FromSeconds(timeoutSec),
                    msg => RaiseLogMessage(msg),
                    err => RaiseLogMessage("[ERROR] " + err),
                    out error, gameTitle, activeProfile, sessionDiscoveryName, progressChanged: state =>
                    {
                        if (state.Phase == SessionPhase.Failed) engineExitCode = state.ExitCode;
                        lock (syncLock) recovery.Observe(state.Stages);
                    });

                if (session == null)
                {
                    exitCode = engineExitCode;
                    RaiseSessionError(error ?? "Loc_ErrBridgeStartFailed",
                        isAlreadyAnnounced == null || !isAlreadyAnnounced(exitCode, error));
                    return false;
                }

                bool cancelled;
                lock (syncLock)
                {
                    cancelled = stopAfterStart;
                    if (!cancelled)
                    {
                        activeSession = session;
                        xboxPad = xbox;
                        activeGameTitle = gameTitle;
                        activeProfile = profileName + (apexProfileSlot > 0 ? " / APEX " + apexProfileSlot : "");
                        var status = session.ReadStatus();
                        controller = BridgeSession.ReadyController(status.Message);
                        activeControllerKey = BridgeSession.ReadyControllerKey(status.Message);
                        appliedTuningTitle = tuningTitle;
                    }
                }
                if (cancelled)
                {
                    session.StopAndEnsureExit(TimeSpan.FromSeconds(15), TimeSpan.FromSeconds(5));
                    session.Dispose();
                    error = "Loc_ErrStartCancelled";
                    return false;
                }

                try
                {
                    if (session.ProcessId != 0)
                    {
                        var engineStartTicks = ProcessLiveness.TryGetCreationTimeUtcTicks((uint)session.ProcessId);
                        if (engineStartTicks > 0 &&
                            SteamProcessChecker.ShouldWarn(new DateTime(engineStartTicks, DateTimeKind.Utc)))
                        {
                            var handler = SteamAlreadyRunning;
                            if (handler != null) handler();
                        }
                    }
                }
                catch { }

                RefreshTuningTitle(settings);

                var startHandler = SessionStarted;
                if (startHandler != null)
                {
                    startHandler(gameTitle, profileName);
                }
                return true;
            }
            finally
            {
                lock (syncLock)
                {
                    isStarting = false;
                }
                StateChanged?.Invoke();
            }
        }

        public void StopSession(string reason)
        {
            BridgeSession sessionToStop = null;
            lock (syncLock)
            {
                if (switchingController && reason != ControllerSwitchReason)
                    controllerSwitchCancelled = true;
                recovery.Clear();
                unexpectedExit = false;
                modelChangeRequest = null;
                if (isStarting && activeSession == null) stopAfterStart = true;
                if (activeSession == null) return;
                sessionToStop = activeSession;
                activeSession = null;
                isStopping = true;
                activeGameTitle = null;
                activeControllerKey = null;
                activeProfile = null;
                failed = false;
                controllerLost = false;
                lastReason = reason == ControllerSwitchReason ? null : reason;
            }

            RaiseLogMessage(string.Format("Stopping session: {0}", reason));

            StateChanged?.Invoke();
            if (sessionToStop != null)
            {
                var clean = sessionToStop.StopAndEnsureExit(
                    TimeSpan.FromSeconds(15), TimeSpan.FromSeconds(5));
                var final = sessionToStop.ReadStatus();
                lock (syncLock)
                {
                    isStopping = false;
                    if (!clean || final.Phase == SessionPhase.Failed)
                    {
                        failed = true;
                        lastReason = !clean ? "Loc_ErrStopNotConfirmed" : final.Message;
                    }
                }
                sessionToStop.Dispose();
            }
            StateChanged?.Invoke();

            var stopHandler = SessionStopped;
            if (stopHandler != null)
            {
                stopHandler(reason);
            }
        }

        private void RaiseSessionError(string err, bool notify = true)
        {
            lock (syncLock) { lastReason = err; failed = true; }
            StateChanged?.Invoke();
            var errHandler = SessionError;
            if (errHandler != null)
            {
                errHandler(err);
            }
            var notificationHandler = SessionErrorNotification;
            if (notify && notificationHandler != null) notificationHandler(err);
        }

        internal static bool IsExternalSessionActive()
        {
            try
            {
                using (var sessionMutex = Mutex.OpenExisting(EngineSessionMutexName))
                {
                    try
                    {
                        if (!sessionMutex.WaitOne(0)) return true;
                        sessionMutex.ReleaseMutex();
                        return false;
                    }
                    catch (AbandonedMutexException)
                    {
                        // The previous engine crashed. This thread now owns the
                        // abandoned mutex; release it and let the engine's
                        // recovery marker perform its normal cleanup.
                        sessionMutex.ReleaseMutex();
                        return false;
                    }
                }
            }
            catch (WaitHandleCannotBeOpenedException)
            {
                return false;
            }
            catch (UnauthorizedAccessException)
            {
                // Fail closed: launching a second engine is unsafe if ownership
                // cannot be inspected.
                return true;
            }
        }

        private void RaiseLogMessage(string msg)
        {
            var logHandler = LogMessage;
            if (logHandler != null)
            {
                logHandler(msg);
            }
        }

        internal static string SelectBridgeCommand(string arguments, TraySettings settings)
        {
            const string singleCommand = "bridge-triggers";
            if (settings == null || !settings.DualBridgeEnabled || !arguments.StartsWith(singleCommand, StringComparison.Ordinal)) return arguments;
            return "bridge-dual" + arguments.Substring(singleCommand.Length) +
                (settings.DualRumbleMirrorEnabled ? string.Empty : " --no-rumble-mirror");
        }

        private static string BuildArguments(string profileName, TraySettings settings,
                                             int apexProfileSlot, string gameTitle)
        {
            var arguments = BridgeArguments.Build(
                profileName, false, 12, false, apexProfileSlot,
                zoneEmulation: settings == null || settings.ZoneEmulation,
                apex6Rate2k: settings == null || settings.Apex6Rate2kHz,
                speakerAudioRouting: settings != null && settings.SpeakerAudioRoutingEnabled,
                speakerAudioOutputDeviceId: settings != null ? settings.SpeakerAudioOutputDeviceId : null,
                speakerAudioGainPercent: settings != null ? settings.SpeakerAudioGainPercent : 100,
                microphoneAudioRouting: settings != null && settings.MicrophoneAudioRoutingEnabled,
                microphoneAudioDeviceId: settings != null ? settings.MicrophoneAudioDeviceId : null,
                stickTouchpadMode: settings != null
                    ? TraySettings.NormalizeChoice(settings.StickTouchpadMode, TraySettings.StickTouchpadModes) : null,
                stickTouchpadButton: settings != null
                    ? TraySettings.NormalizeChoice(settings.StickTouchpadButton, TraySettings.StickTouchpadButtons) : null,
                audioHaptics: settings != null && settings.IsAudioHapticsEnabled(gameTitle),
                audioHapticsStrengthPercent: settings != null ? settings.AudioHapticsStrengthPercent : 100,
                audioHapticsDelayMs: settings != null ? settings.AudioHapticsDelayMs : TraySettings.AudioHapticsDefaultDelayMs,
                audioHapticsHoovesPercent: settings != null
                    ? settings.AudioHapticsHoovesPercent : TraySettings.AudioHapticsDefaultHoovesPercent,
                audioHapticsKeepGameVibration: settings == null || settings.AudioHapticsKeepGameVibration);
            // Send all model profiles; only the engine's verified device selects
            // one. A stale UI label / hot swap can never select another model's data.
            arguments = SelectBridgeCommand(arguments, settings);
            if (settings == null) return arguments;
            if (settings.XboxIcons && XboxIconFinder.IsAvailable) arguments += " --xbox-icons";
            var tuning = settings.GetGameTuning(gameTitle);
            return arguments + settings.BuildLightbarColorArguments(tuning) + settings.BuildControllerCalibrationArguments(tuning);
        }
    }
}
