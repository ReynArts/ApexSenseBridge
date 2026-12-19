# ApexSenseBridge 1.2.0 — Release Notes

ApexSenseBridge 1.2.0 follows 1.1.0 by six weeks. It accepts the new APEX 6 Pro editions, lets the APEX 6 Pro vibrate harder, lowers the input latency and fixes several APEX 6 Pro problems. The complete list is in `CHANGELOG.md`.

---

## 1. Flydigi APEX 6 Pro

- **New editions accepted:** controllers that report DeviceType `0x99` (the Zenless Zone Zero edition, issues [#124](https://github.com/ReynArts/ApexSenseBridge/issues/124), [#125](https://github.com/ReynArts/ApexSenseBridge/issues/125) and [#126](https://github.com/ReynArts/ApexSenseBridge/issues/126)) are no longer refused with "unsupported APEX 6 DeviceType". Their gyroscope axes are wired differently and are converted accordingly. Contributed by Cormor ([#113](https://github.com/ReynArts/ApexSenseBridge/pull/113)); not checked on a real `0x99` controller by the maintainer.
- **Vibration up to 200 %:** the vibration slider (global and per game) goes beyond 100 %, like the APEX 4 and APEX 5. Each time you move it from 100 % or less to above 100 %, a Continue / Cancel window warns that intensities that are too high can, over time, wear out the motors or reduce the precision of the vibrations. Above 100 % the signal is clipped, so high levels add energy and distortion rather than a stronger peak. Triggers stay at 100 %.
- **Fixes:** RGB sync no longer stops the bridge ([#87](https://github.com/ReynArts/ApexSenseBridge/issues/87)); the four motors no longer buzz while the bridge is idle; a bow shot's trigger vibration stops even when the game repeats "off" ([#90](https://github.com/ReynArts/ApexSenseBridge/issues/90)); LT and RT work in the Xbox Full Screen Experience; on firmware 9.0.7.6 a one-trigger effect no longer plays on both triggers.

## 2. All controllers

- **Lower input latency:** the virtual-controller backend is now VIIPER v0.9.0. A new controller state reaches Windows as soon as the bridge sends it instead of waiting for the next 1 ms tick.
- **Change settings during a game:** trigger strength, vibration strength, grip mute and the touchpad profile now apply at once from the Tray sliders, without restarting the bridge. A first version of an Xbox Game Bar widget does the same with the controller alone; it is a separate package and is not in the installer yet.
- **New logo.**

## 3. Privacy and signing

- The installer now shows the privacy policy and has a **Send anonymous version statistics** option, on by default, that you can untick during setup (`/MERGETASKS="!anonymousstats"` for a silent install). The same choice stays in the Tray settings and in the Playnite extension settings.
- The README has a **code signing policy** and a **privacy policy**. Releases are still signed with a self-signed certificate until the SignPath Foundation certificate is issued; Windows does not trust it, and SmartScreen may warn on first launch. Verify downloads against `SHA256SUMS.txt`.

## 4. Known limits

- The APEX 6 Pro does not ride out a controller power cycle.
- Bridging two controllers at once is not supported.
- The 2 kHz grip haptics mode introduced in 1.1.0 has still not been tested over the long term.
- The VIIPER v0.9.0 backend has been checked in Call of Duty and by tests; other games and long sessions are still to be confirmed on hardware.
- Speaker and microphone routing of the DualSense, free-form touchpad input and other requested features are not in 1.2.0; see [`ROADMAP.md`](ROADMAP.md).
