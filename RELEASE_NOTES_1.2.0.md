# ApexSenseBridge 1.2.0 — Release Notes

ApexSenseBridge 1.2.0 follows 1.1.0 by six weeks. It accepts the new APEX 6 Pro editions, lets the APEX 6 Pro vibrate harder, keeps its virtual DualSense through a power cycle, lowers the input latency, fixes the APEX 5 gyro axes, maps the APEX 4 rear buttons and cuts the Tray's memory use. **Some of these changes are not yet checked on real hardware or in a game** (section 5). The complete list is in `CHANGELOG.md`.

---

## 1. Flydigi APEX 6 Pro

- **New editions accepted:** controllers that report DeviceType `0x99` (the Zenless Zone Zero edition, issues [#124](https://github.com/ReynArts/ApexSenseBridge/issues/124), [#125](https://github.com/ReynArts/ApexSenseBridge/issues/125) and [#126](https://github.com/ReynArts/ApexSenseBridge/issues/126)) are no longer refused with "unsupported APEX 6 DeviceType". Their gyroscope axes are wired differently and are converted accordingly. Contributed by Cormor ([#113](https://github.com/ReynArts/ApexSenseBridge/pull/113)); not checked on a real `0x99` controller by the maintainer.
- **Vibration up to 200 %:** the vibration slider (global and per game) goes beyond 100 %, like the APEX 4 and APEX 5. Each time you move it from 100 % or less to above 100 %, a Continue / Cancel window warns that intensities that are too high can, over time, wear out the motors or reduce the precision of the vibrations. Weak and medium effects get stronger with a soft limit instead of a flat cut (curve by TomHuynhSG, [#99](https://github.com/ReynArts/ApexSenseBridge/pull/99)); the strongest effects, already near the limit, barely change.
- **Trigger strength up to 200 %** ([#98](https://github.com/ReynArts/ApexSenseBridge/issues/98)): same slider range and same warning. Weak and medium trigger effects get stronger; the strongest shots do not change. Not yet felt on the controller.
- **Fixes:** RGB sync no longer stops the bridge ([#87](https://github.com/ReynArts/ApexSenseBridge/issues/87)); the four motors no longer buzz while the bridge is idle; a bow shot's trigger vibration stops even when the game repeats "off" ([#90](https://github.com/ReynArts/ApexSenseBridge/issues/90)); LT and RT work in the Xbox Full Screen Experience; on firmware 9.0.7.6 a one-trigger effect no longer plays on both triggers.

- **Power-cycle recovery:** switching the APEX 6 Pro off and on no longer stops the bridge; the virtual DualSense stays connected and the same controller is reattached, as on the APEX 4 and APEX 5. Three seconds without a vendor report count as a disconnect. Based on a patch by leef627 ([#112](https://github.com/ReynArts/ApexSenseBridge/pull/112)).
- **Gyro aiming uses the right axes on recent firmware** ([#97](https://github.com/ReynArts/ApexSenseBridge/issues/97)): from firmware 9.0.7.6 on, a tilt no longer moves the aim sideways. From the same patch, measured on two controllers with firmware 9.0.8.6.
- **Slow trigger vibrations follow the game's zones:** a vibration at 30 Hz or less now pulses only in the zones the game set, each with its own strength. Based on a patch by TomHuynhSG ([#99](https://github.com/ReynArts/ApexSenseBridge/pull/99)).

- **Automatic Quadraphonic setup** of the virtual DualSense, so audio-driven haptics (Zenless Zone Zero, for example) work without the Windows sound settings. By Cormor ([#114](https://github.com/ReynArts/ApexSenseBridge/pull/114)).
- **Free touchpad with a stick** ([#101](https://github.com/ReynArts/ApexSenseBridge/issues/101)): hold FN (or LM, RM, M1–M4, TURBO) and move the right stick to touch the DualSense touchpad anywhere, press it to click. Off by default. Based on work by flippo2kk ([#129](https://github.com/ReynArts/ApexSenseBridge/pull/129)).

## 2. APEX 5 and APEX 4

- **APEX 5 gyro aiming:** the gyroscope and accelerometer are now sent in the DualSense axes, which fixes the "steering wheel" aiming ([#121](https://github.com/ReynArts/ApexSenseBridge/issues/121)). `test-gyro` uses the same axes for every model, which also fixes the APEX 4 horizon in the Tray.
- **APEX 4 rear buttons M1–M4 in DInput mode** ([#109](https://github.com/ReynArts/ApexSenseBridge/issues/109)): `bridge-triggers --rear-map M1=R1,M2=L1,M3=R3,M4=L3` maps each to a DualSense button, a D-pad direction or a full L2/R2. Off by default, no Tray setting yet.
- **APEX 5:** the log says which streams arrived when the LT/RT check fails ([#116](https://github.com/ReynArts/ApexSenseBridge/issues/116)); diagnostic only.

## 3. All controllers

- **DualSense speaker and microphone routing** ([#101](https://github.com/ReynArts/ApexSenseBridge/issues/101)): play the sounds a game sends to the DualSense speaker on any Windows audio device, and feed the DualSense microphone from a recording device you choose. Off by default, in the Tray settings under **Audio routing**. Based on work by flippo2kk ([#129](https://github.com/ReynArts/ApexSenseBridge/pull/129)).
- **Tray memory and game list:** covers are decoded smaller, cached and loaded only when visible, closing the dashboard frees its window (about 460 MB down to 93 MB in an offscreen test with 226 games), and the list only scrolls when the selected row is out of view. By draviken ([#122](https://github.com/ReynArts/ApexSenseBridge/pull/122), [#123](https://github.com/ReynArts/ApexSenseBridge/pull/123)).
- **Isolation errors say what failed:** a Flydigi Space Station virtual gamepad (GeniTech) that is not started is ignored, a started one is named, and HidHide's class filters are checked before the controller is hidden ([#91](https://github.com/ReynArts/ApexSenseBridge/issues/91), based on a patch by Cormor in [#115](https://github.com/ReynArts/ApexSenseBridge/pull/115)).
- **Lower input latency:** the virtual-controller backend is now VIIPER v0.9.0. A new controller state reaches Windows as soon as the bridge sends it instead of waiting for the next 1 ms tick.
- **Change settings during a game:** trigger strength, vibration strength, grip mute and the touchpad profile now apply at once from the Tray sliders, without restarting the bridge. A first version of an Xbox Game Bar widget does the same with the controller alone; it is a separate package and is not in the installer yet.
- **New logo.**

## 4. Privacy, signing and updates

- **Updating from 1.1.0 or older:** the update button says that the installer's identity could not be verified, then opens the release page. This is expected, because 1.1.0 only accepts certificates that Windows trusts. Download `ApexSenseBridge-Setup.exe` and run it over your current version. From 1.2.0 on, the update button also accepts releases signed with the project's own certificate.
- The installer now shows the privacy policy and has a **Send anonymous version statistics** option, on by default, that you can untick during setup (`/MERGETASKS="!anonymousstats"` for a silent install). The same choice stays in the Tray settings and in the Playnite extension settings.
- The README has a **code signing policy** and a **privacy policy**. Releases are still signed with a self-signed certificate until the SignPath Foundation certificate is issued; Windows does not trust it, and SmartScreen may warn on first launch. Verify downloads against `SHA256SUMS.txt`.

## 5. Known limits and what is not yet checked on hardware

- **Checked on a real APEX 6 Pro (firmware 9.0.8.6), outside a game:** the gyro axes, the stick touchpad with FN, the power-cycle recovery, the slow trigger vibration zones, the speaker routing with a test sound, and vibration above 100 % (150 % and 200 % felt stronger than 100 %, but 200 % did not feel stronger than 150 %).
- **Not yet checked on real hardware:** the microphone routing, the APEX 4 rear buttons (`--rear-map`), the `0x99` edition by the maintainer (including its yaw direction), the stick touchpad on older firmware, the Tray memory changes in the real Tray, and the isolation messages on a PC where HidHide or the GeniTech driver is actually broken. The APEX 5 gyro axes match raw captures from a real controller but are not yet checked in a game. If one of them misbehaves, please open an issue with the logs.
- Bridging two controllers at once is not supported.
- The 2 kHz grip haptics mode introduced in 1.1.0 has still not been tested over the long term.
- The VIIPER v0.9.0 backend has been checked in Call of Duty and by tests; other games and long sessions are still to be confirmed on hardware.
- The stick touchpad works on the APEX 6 Pro only. Microphone routing needs the integrated libVIIPER backend. Neither is available in sessions started by Playnite yet.
