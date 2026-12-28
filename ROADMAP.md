# Roadmap

Next steps and ideas. No dates and no commitment: items under "To explore" are experiments and may be dropped.

## Done in 1.2.2

- APEX 5 with the USB cable: spaced commands, and a held trigger survives a silence of about a second (issue #80). Not yet checked on a controller.
- APEX 5 frozen over the receiver: restart of the controller's output (issue #116). Cause unknown, not yet checked on a controller.
- Longer wait for Windows when a controller comes back (issue #156), and a more realistic touchpad click in Alan Wake 2 (issue #160).

## Done in 1.2.1

- APEX 6 Pro corrections reported in issue #131: gyroscope direction of the `0x99` editions on recent firmware, no false trigger pull without the motion stream, and a one-trigger test in the diagnostic center.
- Sound sent to the virtual DualSense runs at normal speed on the APEX 4 and APEX 5 (probable cause of #102), and speaker routing keeps looking for the virtual speaker (based on PR #150 by flippo2kk). The sound speed is not yet checked on an APEX 4 or APEX 5; speaker routing is checked with quick restarts on an APEX 6 Pro.
- The Tray shows the identity check notification once per game while the controller is off, instead of at every automatic retry (issue #157).

## Done in 1.2.0

- APEX 6 Pro editions reporting DeviceType `0x99` are accepted (issues #124, #125, #126, patch by Cormor in PR #113).
- DualSense speaker and microphone routing, and a free touchpad with a stick on the APEX 6 Pro (issue #101, based on PR #129 by flippo2kk).
- Vibration and trigger strength up to 200 % on the APEX 6 Pro, behind a Continue / Cancel warning.
- The APEX 6 Pro keeps its virtual DualSense through a controller power cycle and uses the gyroscope axis order of recent firmware (PR #112 by leef627).
- APEX 5 gyroscope and accelerometer in the DualSense axes (#121), APEX 4 rear buttons M1–M4 with `--rear-map` (#109; the same binding format could serve the APEX 5, PR #100), slow trigger vibrations in the game's zones (part of PR #99), a lighter Tray (PRs #122 and #123) and clearer isolation errors (#91, PR #115). The rear buttons are not yet checked on hardware.
- VIIPER v0.9.0 backend and lower input latency; live tuning channel and a first Xbox Game Bar widget (not in the installer yet).
- Privacy policy and code signing policy in the README, privacy page and statistics option in the installer.

## Done in 1.1.0

- APEX 6 Pro battery level and charge state are sent to the virtual DualSense, read when the session starts and refreshed every 15 seconds with self-timing safeguards.
- The APEX 6 Pro firmware versions are decoded and kept internally, without being displayed.
- A warning is printed at startup when another haptics engine (`XHaptics.exe`, `x-haptic-engine-fusion.exe`) is running.

## Next

- **Issue #101 follow-up.** Speaker and microphone routing in Playnite sessions, routing changes without restarting the bridge, and the stick touchpad on the APEX 5 and APEX 4, which needs their extra buttons to be readable.
- **Code signing of the releases with SignPath.** The workflow signs the seven payload files, the Inno Setup uninstaller and the installer; a full manual run with the self-signed test policy passed. The SignPath Foundation application is pending: README now carries the code signing policy and the privacy policy, and the installer shows the privacy policy with an option to turn the statistics off. Still to do once SignPath answers: import the production certificate, enforce the product name and version in the artifact configurations, and publish the first signed release. No `v*` tag can be published before the certificate is imported, because the release policy has nothing to sign with. Each release signing request needs a manual approval.
- **Self-update (1.1.0).** `ApexSenseBridgeUpdater.exe` and `ApexSenseBridge-Update.zip` ship with 1.1.0: the updater is in the SignPath payload (the `pe-file` entry in `signpath/payload-artifact-configuration.xml`), built by a CI step, and the zip is in the published files. The zip itself is not signed, only the binaries inside it. Still to do before tagging: add the same `pe-file` entry to the `release-payload` configuration on the SignPath site, and run the manual update tests listed in `COLLABORATION.md` (a real signed update has never been run).
- **APEX 6 battery refresh: validation on hardware.** The refresh is on (`kApex6PeriodicBatteryRefresh` in `src/cli/BridgeCommand.cpp`): every 15 seconds, one request, then zero-timeout polls spaced by 5 ms (8 reads at most per poll, 300 ms reply window). It times every controller call and switches itself off for the session after two calls over 5 ms or three misses in a row. The telemetry reports `battery_refresh_slow_calls`, `battery_refresh_max_call_us` and `battery_refresh_disabled`. Checked so far on a real APEX 6 Pro (dongle): the battery byte is filled and decoded (`identify` reported 60 %, after readings of 8/10 and 7/10 earlier the same day, so the scale is not 0-6); the charge flag and the "full" value are not checked, and no bridge session has run. To do: read these on a real APEX 6 during a bridge session and compare `forward_latency_us_p99` and `deadline_overruns` with the refresh on and off. Each poll submits and cancels a read; if that shows a cost, keep a read pending between passes, as the APEX 5 input source does.
- **Battery in the Tray.** Continuous icon with the percentage written inside, one colour per state (critical up to 10 %, low up to 20 %, normal, charging, full, unavailable). It needs a live channel from the bridge to the Tray (an extension of the session status block), the nine languages and the key-parity tests.
- **Two different trigger effects at once on the APEX 6 Pro (find a better solution).** Today the bridge mixes both effects into one signal and plays the sum on both triggers; the user judged it acceptable but each trigger feels a blend. The firmware (K6 9.0.6.8) has one trigger sample per frame copied to both actuators, forces the route bits of host frames to "both", and every side change by the 0x53 enable frames is a hard cut that wipes the queued samples, so time-slicing the stream between the two sides was tested blind and always stutters (slices of 2 to 12 blocks, 1 kHz and 2 kHz, enable order, lead and lag all tried). Firmware effects (0x53 mode 4, RAM only, persist byte 01) play independently on both sides and were judged "super", but they are fixed waves of about 60 Hz that follow the trigger position, and a realtime stream on one side silences the firmware effect on the other. Firmware scenes (mode 1) did not play with the RAM-only flag, and persist byte 00 writes flash, so they are not usable. Ideas to explore: a richer mapping of native effects onto the firmware presets (wave family from the frequency, strength, start position), a mix with per-side weights instead of a plain sum, and a new look at the firmware if a later version adds a second trigger channel. The behaviour is selectable in the bridge (mix, one trigger at a time, firmware effects).
- **Firmware compatibility warning** for the APEX 6 Pro, using the stored versions, once a known incompatible version exists.

## To explore

- **Grip attenuation while a trigger is pressed.** Idea: strong grip vibration masks the trigger vibration. Implemented and switched off (`--apex6-grip-duck 0..100`, enabled by `kApex6ShapingOptionsEnabled` in `src/cli/BridgeOptions.h`). Needs A/B listening tests and the right press curve.
- **Trigger output ceiling**, possibly preceded by a gain stage. Implemented and switched off (`--apex6-trigger-ceiling 20..100`, same switch). On its own it can only lower the force.
- **Battery source arbitration.** In the XInput relay mode the generic gamepad reading overwrites the controller's own reading every 15 seconds. Also a staleness rule (45 s) and an age field in the telemetry.
- **Third-party control flag on the APEX 6**, the mechanism already used on the APEX 5, once confirmed on hardware.
- **Motor configuration check after a reconnection**, before streaming haptic frames again.
- **Embedded button remapping** (on-board profiles, issue #73). Large: it writes to the controller flash, so it needs backup, restore and checksum verification.
- **Reading buttons from the vendor input stream** if a firmware exposes them, as an alternative to the XInput fusion.

## Not planned

- Controller screen, firmware updates, racing-telemetry haptics.

## Switching the two experimental options back on

Set `kApex6ShapingOptionsEnabled` to `true` in `src/cli/BridgeOptions.h`, then restore the two options in `bridgeCommandUsage()` and in the help text of `src/cli/CliApplication.cpp`. The tests in `tests/test_bridge_options.cpp` already cover both states.
