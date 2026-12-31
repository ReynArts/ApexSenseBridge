# ApexSenseBridge Release Checklist

Use this checklist for every public installer release. Driver lifecycle tests
must run in disposable Windows virtual machines with a snapshot and a recovery
input path; do not test USB filter removal on a development workstation.

## Self-signed release (until the SignPath production certificate is imported: 1.1.0 and 1.2.x)

- Run the "Release ApexSenseBridge" workflow manually from `dev` with the tag
  (for example `v1.2.1`). Manual runs always use the self-signed
  `test-signing` policy. Run it once with "publish" unchecked, then again with
  "publish" checked to create the release.
- The workflow creates the tag itself; a tag created that way does not start the
  tag-triggered run. Never push a `v*` tag by hand before the SignPath production
  certificate is imported: that run uses `release-signing` and fails without it.
- An installed 1.1.0 or older refuses every self-signed release: its update button
  shows an identity error and opens the release page. Do not publish
  `ApexSenseBridge-Update.zip` with any 1.2.x (the workflow leaves it out): 1.1.0 would
  close and ask for administrator rights before refusing it. 1.2.0 and later then
  update with `ApexSenseBridge-Setup.exe`.
- From 1.2.0 on, an update is accepted when it is trusted by Windows or signed with
  the project's SignPath test certificate, pinned by its SHA-256 fingerprint in
  `shared/ReleaseSecurity.cs` and `scripts/update-app.ps1` (valid until
  2029-11-06). If SignPath replaces that certificate, the workflow fails at "Test
  and verify signed release artifacts": add the new fingerprint in a release that is
  still signed with the old one.
- Once the installed build is signed by SignPath Foundation, only the same publisher
  is accepted; the test certificate is refused.

## Automated release gates

- The SignPath account is created, the OSS organization invitation is accepted,
  and only then is the CI user email confirmation completed.
- The SignPath GitHub App has access to this repository and the SignPath project
  is linked to the predefined GitHub.com trusted build system.
- SignPath contains the three artifact configurations from
  `signpath/payload-artifact-configuration.xml` and
  `signpath/uninstaller-artifact-configuration.xml` and
  `signpath/installer-artifact-configuration.xml`. Record their slugs in the
  repository variables listed below.
- GitHub Actions secret `SIGNPATH_API_TOKEN` contains the CI user's SignPath API
  token. Repository variables `SIGNPATH_ORGANIZATION_ID`,
  `SIGNPATH_PROJECT_SLUG`, `SIGNPATH_TEST_SIGNING_POLICY_SLUG`,
  `SIGNPATH_RELEASE_SIGNING_POLICY_SLUG`,
  `SIGNPATH_PAYLOAD_ARTIFACT_CONFIGURATION_SLUG` and
  `SIGNPATH_UNINSTALLER_ARTIFACT_CONFIGURATION_SLUG` and
  `SIGNPATH_INSTALLER_ARTIFACT_CONFIGURATION_SLUG` match the SignPath project.
- A manual `workflow_dispatch` run succeeds with the self-signed test policy.
  SignPath must approve the project and provision the production certificate
  before `SIGNPATH_RELEASE_SIGNING_POLICY_SLUG` is used by a release tag.
- Tag is exactly `v<major>.<minor>.<patch>` and matches every source manifest:
  `powershell -File .\scripts\verify-version-consistency.ps1 -ExpectedVersion vX.Y.Z`.
- The workflow signs the six Windows payload files, Inno Setup's generated
  uninstaller, and then the final installer through SignPath. No release is
  published if any signing request fails.
- All native and installer contract tests pass:
  `ctest --test-dir .\build-win -C Release --output-on-failure`.
- Final artifacts, SHA-256 file and Authenticode publisher agree:
  `powershell -File .\scripts\verify-version-consistency.ps1 -CheckArtifacts -RequireSignatures`.
- `dist` contains exactly one versioned Playnite package, the setup, portable
  ZIP and checksum file—no loose executables or expanded portable directory.
- The only local runnable Tray build is
  `build-win\Release\ApexSenseBridgeTray.exe`; no copy remains in the project
  `bin\Release` folder or as an executable under `obj\Release`.

## Clean-VM install and uninstall matrix

- No prerequisites installed: setup installs pinned USBip and HidHide, records
  verified HidHide provenance, and requests a restart.
- Exact prerequisites already installed: setup reuses them and never claims
  ownership; uninstall leaves both untouched.
- Upgrade from the previous ApexSenseBridge release: settings and Playnite
  profiles survive, and legacy ownership state cannot authorize driver removal.
- Normal interactive uninstall, choose **No** for both prompts: application and
  extension code are removed; USBip, HidHide and user data remain.
- Silent uninstall: USBip, HidHide and user data remain.
- Silent uninstall with `/REMOVEUSERDATA`: only user data is additionally
  removed; both drivers remain.
- Interactive uninstall with verified HidHide provenance, choose **Yes** only
  for HidHide: USBip remains, HidHide is removed, and Windows requests restart.
- Existing mismatched, incomplete or orphaned USBip/HidHide state: setup stops
  with recovery guidance and does not attempt an in-place driver replacement.
- After every uninstall scenario and restart, verify keyboard and mouse input in
  Windows as well as controller enumeration in `joy.cpl`.

## Privacy checks (SignPath Foundation condition)

- The setup shows the privacy policy (`installer\PRIVACY.en.txt`, or
  `PRIVACY.fr.txt` with the French wizard) before the directory page, and its
  text matches the README "Privacy policy" section.
- The "Select Additional Tasks" page has **Send anonymous version statistics**,
  ticked by default. Leave it ticked: no `StatisticsOptOut` value under
  `HKLM\SOFTWARE\ApexSenseBridge`, and the Tray still sends the version check.
- Untick it (or pass `/MERGETASKS="!anonymousstats"` to a silent install): the
  value is written, and at its next start the Tray and the Playnite extension
  show the statistics switch off, delete their installation ID and query GitHub
  directly. Switching it back on in the Tray survives the next start.
- Uninstall removes the `StatisticsOptOut` value with the rest of the key.

## Pre-releases

- The tag and the release label carry a suffix (`v1.3.0-beta.2`, `ASB_RELEASE_LABEL`,
  `AppReleaseLabel`, the three `AssemblyInformationalVersion`, the CHANGELOG heading);
  every other version number stays `1.3.0`. Run the workflow from `release/1.3.0`.
- A tag with a suffix is published as a GitHub pre-release, so 1.2.x is not offered it.
- `1.3.0-beta.1` is never offered anything with the number `1.3.0`: say in the notes of each
  beta and of the final release that it must be updated by hand.
- From `1.3.0-beta.2` on, **Receive test versions** (on by default in a beta) offers the next
  beta, then the final release. Check it by updating one published beta to the following one,
  with `ApexSenseBridge-Update.zip`: the Tray must restart and show the new label.

## Hardware checks for 1.3.0

- Resonance in a real game, with the CPU load; then the blend with the game's rumble.
- A game with its own DualSense haptics: they are kept, and Resonance comes back after 20 seconds.
- A game added by hand and set to the Xbox controller: vibration, gyro on the right stick.
- Two controllers at the same time; one turned off and on again; one controller alone.
- Start with Windows, activation at launch, waiting for the controller, model swap.
- Battery level, speaker, microphone and touchpad tests; stick touchpad on an APEX 5.
- HidHide already active in another application; a real Flydigi firmware update.
- APEX 5, USB cable and receiver: vibration still feels right with one change every 50 ms,
  short hits included; `apex5_rumble_spacing_ms=50` appears in `tray_bridge.log`.
- APEX 5, receiver, vibration at 100 % (issue #116): one hour of play; after a freeze, look for
  `Apex 5 input transport after the loss` in the log.
- TURBO as Create, on an APEX 6 Pro (press and hold) and an APEX 5 (short press): Controller
  Diagnostics lights Create alone, View still lights the touchpad, and TURBO chosen for the
  stick touchpad does not press Create. Rapid fire set with TURBO still works.
- Controller color, general and for one game, on an APEX 5 and an APEX 6 Pro: the Space
  Station lighting comes back at the end of the session.
- Continuous activation with the indefinite wait: a bridge that stopped by itself restarts.
- Grip vibration off, one game with its slider raised: only that game vibrates.

## Hardware checks for 1.2.2

- APEX 5, USB cable, Horizon Zero Dawn Remastered (issue #80): hold the bow drawn for ten
  seconds, several times; it stays drawn and `physical_reattach_count` stays at 0.
- APEX 5, USB cable: trigger effects and vibration feel the same as in 1.2.1, and
  `apex_feedback_writer=async` appears in `tray_bridge.log`.
- APEX 5, receiver: switch the controller off and on during a game; the bridge reattaches.
- APEX 5, receiver, controller frozen (issue #116): look for `Apex 5 controller output
  restart sent` in the log, and whether input comes back without a power cycle.
- After such a restart, stop the bridge: buttons and sticks still work without it.
- Alan Wake 2 (issue #160): View opens the Mind Place at the first press, a hold opens the map.
- APEX 6 Pro, diagnostic center: during an RT vibration test, the LT gauge stays at 0 %.

## Hardware checks for 1.2.1

- APEX 6 Pro, firmware 9.0.7.6 or later: in the diagnostic center, a vibration on RT is
  felt on RT only, then the same on LT, and both triggers read 0 to 255 afterwards.
- APEX 6 Pro, in a game: a one-trigger effect still stays on its trigger, and
  `input_trigger_parked_reports` in `tray_bridge.log` is above 0.
- A `0x99` with firmware 9.0.8.6 (issue #131): turning left aims left.
- APEX 4 or APEX 5, virtual DualSense as the Windows output device: a video and a game
  cutscene run at normal speed (issue #102), with speaker routing off, then on.
- APEX 4 or APEX 5, a game with DualSense haptics: compare the grip vibration with 1.2.0.
- Speaker routing: stop and restart the session quickly several times; the sound comes
  back each time on the chosen device.
- Controller off, a supported game in the foreground for one minute (issue #157): one
  identity notification only; turn the controller on and the bridge starts by itself.
- Update an installed 1.2.0 to 1.2.1 with the Tray's update button: first update that
  uses the pinned test certificate.

## Hardware checks for 1.2.0

Done on 2026-12-27 on an APEX 6 Pro `0x96` (firmware 9.0.8.6, dongle), outside a game:
gyro axes, FN + right stick touchpad, vibration at 100 / 150 / 200 %, two controller
power cycles, slow trigger zones, speaker routing with a test sound, and
`apex6_audio_format=quadraphonic` at session start.

Still pending:

- APEX 6 Pro: trigger strength at 100 / 150 / 200 % with a weak and a strong effect.
- APEX 6 Pro: the Continue / Cancel window on each crossing of 100 %; the feel of the
  triggers after a power cycle; a game with gyro aiming; a game with slow trigger
  vibrations (zones only).
- Speaker routing: in a game that uses the DualSense speaker (Returnal, reload), the
  sound comes out of the chosen device, without clicks or audible delay, and the grip
  haptics are unchanged. Unplug and replug that device during the session.
- Microphone routing: with a real microphone, Windows sound settings show a level on
  the DualSense microphone, and a game's voice chat hears it.
- Automatic Quadraphonic setup: with a virtual DualSense never configured before,
  `apex6_audio_format=quadraphonic` and `apex6_audio_physical_speaker_mask=51` in the
  log, and the default output device and its volume are unchanged.
- APEX 6 Pro stick touchpad, in a game: the left stick still moves the character while
  FN is held, and nothing changes when it is off.
- APEX 5: a game with gyro aiming (no more "steering wheel"); the axes are confirmed by
  leef627's raw captures (PR #112).
- APEX 4: Tray horizon at rest, and `bridge-triggers --rear-map M1=R1,M2=L1,M3=R3,M4=L3`
  in DInput mode.
- A `0x99` edition if one is available: it bridges, and the yaw direction in a game.
- Install 1.2.0 over an installed 1.1.0 with `ApexSenseBridge-Setup.exe`; the 1.1.0
  update button must show the identity error and open the release page.

## Update-path checks

- Tray, Playnite and PowerShell updaters accept only
  `ApexSenseBridge-Setup.exe` from the official repository release path.
- Unsigned, untrusted (other than the pinned test certificate), wrong-version, wrong-product and different-publisher
  installers are rejected before elevation or execution.
- A valid signed installer for the new version launches successfully from each
  supported updater.

Record VM image, Windows build, existing prerequisite versions, choices made,
restart result and logs for every matrix row before publishing the tag.

## Game Bar widget package (not part of the automated release yet)

- Build it with `scripts\build-widget.ps1` using the release certificate:
  the package publisher must equal the certificate subject exactly. The script
  prints the signature status (must be `Valid`) and the package family name.
- Install it with `Install-ApexSenseBridgeWidget.ps1` on a clean user profile
  without the test certificate, open it in Game Bar with a bridge session
  running, and check controller navigation, live strength changes, the mute
  and trigger-effects switches, the profile row and "Remember for this game".
- The Tray finds the installed package from the registry, so a new publisher
  needs no code change; confirm the widget connects before publishing. Repeat
  the check without the Tray, in the Xbox full-screen experience through
  Playnite: the Playnite extension then hosts the pipe.
- SignPath's artifact configuration has an `<msix-file>` element for `.msix`
  packages (see its artifact configuration reference). Adding a signing stage
  to `release.yml` and the package to the release assets is still to do.
