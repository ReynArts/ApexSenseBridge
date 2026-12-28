# ApexSenseBridge 1.3.0

**Your Flydigi APEX. Native DualSense features. On Windows.**

ApexSenseBridge brings native PlayStation 5 DualSense input and feedback to
Flydigi **APEX 4, APEX 5 and APEX 6 Pro** controllers through a virtual DualSense.
APEX 4/5 translate adaptive triggers into FORCEADAPT resistance and audio haptics
into grip vibration. APEX 6 Pro uses its four voice-coil actuators for native
haptic audio and translated trigger feedback.

> [!NOTE]
> **1.3.0 is in public testing (1.3.0-beta.1).** Many of its changes have not been checked
> with a real controller or in a game yet. The stable version is 1.2.1. See
> [What's new in 1.3.0](#whats-new-in-130).

**1.2.1 fixes the APEX 6 Pro**: reversed left / right gyro aiming on the `0x99`
editions with recent firmware, a rare false full trigger pull, and the trigger test
of the diagnostic center. It also corrects the speed of the virtual DualSense's sound
on the APEX 4 and APEX 5. See [What's new in 1.2.1](#whats-new-in-121).

**1.2.0 accepts the new APEX 6 Pro editions** (DeviceType `0x99`, such as the
Zenless Zone Zero edition), **lets the APEX 6 Pro grips and triggers go up to 200 %** behind a
warning, **lowers the input latency**, fixes several APEX 6 Pro problems, **keeps
the APEX 6 Pro's virtual DualSense through a controller power cycle**, fixes the
APEX 5 gyro axes, maps the APEX 4 rear buttons, cuts the Tray's memory use and adds
a privacy policy to the installer. Some of these changes are **not yet checked
on real hardware or in a game**; each one says so. See [What's new in 1.2.0](#whats-new-in-120).

**1.1.0 was a major update**, even though the version number only moved from
1.0 to 1.1. **Trigger effects have been reworked on the APEX 6 Pro and the
APEX 5**: each DualSense effect now follows what it means (weapon breaks, Bow,
progressive resistance, vibration, Machine, Galloping) instead of a flat
translation. The APEX 4 triggers are unchanged. The APEX 6 Pro also gains its motion sensors, real battery level,
onboard profile slots and a trigger-effect translation tuned by meaning. You can
now choose between several connected controllers. On APEX 4 and APEX 5 the
virtual DualSense is kept alive across a controller power cycle, and the automatic
activation is far more robust. See [What's new in 1.1.0](#whats-new-in-110).

**The flagship feature of 1.1.0 is 2 kHz haptics on the APEX 6 Pro**, on by
default: the controller's voice coils now receive the full 2000 samples per
second they can play, so DualSense haptic effects keep their 500 to 1000 Hz
content instead of being folded down. See
[2 kHz haptics](#2-khz-haptics-on-the-apex-6-pro).

> [!WARNING]
> **The 2 kHz mode is new and has not been tested over the long term.** The
> stability of the controller hardware under long sessions at this rate is not
> validated. You can turn it off at any time (see
> [how](#2-khz-haptics-on-the-apex-6-pro)).

[Download ApexSenseBridge 1.2.1 (stable)](https://github.com/ReynArts/ApexSenseBridge/releases/latest) ·
[1.3.0 test versions](https://github.com/ReynArts/ApexSenseBridge/releases) ·
[Troubleshooting](TROUBLESHOOTING.md) · [Changelog](CHANGELOG.md) ·
[Roadmap](ROADMAP.md)

[![License](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![Platform](https://img.shields.io/badge/platform-Windows%2010%20%7C%2011%20x64-lightgrey.svg)](#requirements)
[![Release](https://img.shields.io/github/v/release/ReynArts/ApexSenseBridge?color=brightgreen)](https://github.com/ReynArts/ApexSenseBridge/releases/latest)
[![Downloads](https://img.shields.io/github/downloads/ReynArts/ApexSenseBridge/total?label=downloads&color=blue)](https://github.com/ReynArts/ApexSenseBridge/releases)
[![Authenticode](https://img.shields.io/badge/code%20signing-Authenticode-blueviolet.svg)](#security-signing--crash-recovery)

<img width="500" alt="screen ASB 1 0" src="https://github.com/user-attachments/assets/c47eba4c-e718-4890-9947-4afcca206aa8" />

---

## Contents

- [What's new in 1.3.0](#whats-new-in-130)
- [What's new in 1.2.1](#whats-new-in-121)
- [What's new in 1.2.0](#whats-new-in-120)
- [What's new in 1.1.0](#whats-new-in-110)
- [2 kHz haptics (APEX 6 Pro)](#2-khz-haptics-on-the-apex-6-pro)
- [Stable 1.0.0 highlights](#stable-100-highlights)
- [Supported controllers](#supported-controllers)
- [Game compatibility](#game-compatibility)
- [How it works](#how-it-works)
- [Installation and first session](#installation--getting-started)
- [Standalone and Playnite usage](#usage-modes)
- [App settings and disconnection recovery](#app-settings--recovery)
- [Touchpad shortcuts](#touchpad-shortcuts)
- [Security and recovery](#security-signing--crash-recovery)
- [Code signing policy](#code-signing-policy)
- [Privacy policy](#privacy-policy)
- [Diagnostics](#diagnostics--cli)
- [Reporting a problem](#reporting-a-problem)
- [Building from source](#building-from-source)
- [License and notices](#license--third-party-notices)

---

## What's New in 1.3.0

In public testing. The [changelog](CHANGELOG.md) has the complete list and says what is not checked yet.

- **Resonance (APEX 6 Pro, experimental):** haptics made from the sound of games that have none. See [Resonance](#resonance-sound-haptics-apex-6-pro-experimental).
- **Two APEX controllers at the same time**, each with its own virtual DualSense. **Not yet checked with two controllers.**
- **Virtual Xbox controller** for a game that you added. **Not yet checked in a game.**
- **Add a game missing from the list**, and settings per game under continuous activation.
- **Start with Windows, activate at launch and wait for the controller**, from the Tray settings.
- **Battery level in the Tray** (APEX 5 and APEX 6 Pro).
- **Speaker, microphone and touchpad tests** in Controller Diagnostics.
- **Touchpad with a stick on the APEX 5.** **Not yet checked with an APEX 5.**

---

## What's New in 1.2.1

A corrective release. The APEX 6 Pro fixes come from funyhao0930's measurements on 1.2.0
([#131](https://github.com/ReynArts/ApexSenseBridge/issues/131)); the two sound fixes are based on work
by flippo2kk ([#150](https://github.com/ReynArts/ApexSenseBridge/pull/150)).

- **Gyro aiming on the `0x99` editions:** left and right are no longer reversed on firmware 9.0.7.6 and later. **Not yet confirmed on a `0x99` controller.**
- **No more false full trigger pull** when the controller's motion stream does not start or stops during a one-trigger vibration.
- **The trigger test of the diagnostic center** plays on the chosen trigger only, as games already did. Checked on an APEX 6 Pro.
- **No more session without gyro on the APEX 6 Pro** because of one lost reply at start: the bridge tries up to three times. Repeated starts and a power cycle work on an APEX 6 Pro; the lost reply itself was only checked with a simulated controller.
- **Accelerometer scale corrected on all models:** a game could read gravity as 1.22 g instead of 1 g. The gyroscope is unchanged. **Effect in a game not measured.**
- **APEX 4 and APEX 5: DualSense sound at normal speed.** The virtual DualSense could take sound several times too fast, the probable cause of sped-up cutscenes when it is the Windows output device ([#102](https://github.com/ReynArts/ApexSenseBridge/issues/102)). Vibration made from game audio can feel different from 1.2.0. **Not yet checked with these controllers.**
- **Speaker routing keeps looking for the virtual speaker** instead of staying silent for the whole session when Windows publishes it late or reuses it. Checked with quick restarts on an APEX 6 Pro.
- **One identity notification per game while the controller is off**, instead of one at every automatic retry ([#157](https://github.com/ReynArts/ApexSenseBridge/issues/157)). The bridge still starts when you turn the controller on.

---

## What's New in 1.2.0

1.2.0 follows 1.1.0 by six weeks. These are the changes you will notice; the
[changelog](CHANGELOG.md) has the complete list, with measurements and issue links.

### APEX 6 Pro

- **🆕 New editions accepted.** Controllers that report DeviceType `0x99` (the Zenless Zone Zero edition) were refused with "unsupported APEX 6 DeviceType" and never bridged ([#124](https://github.com/ReynArts/ApexSenseBridge/issues/124), [#125](https://github.com/ReynArts/ApexSenseBridge/issues/125), [#126](https://github.com/ReynArts/ApexSenseBridge/issues/126)). They now take the same path as the other APEX 6 Pro, with their own gyroscope axes. Contributed by Cormor ([#113](https://github.com/ReynArts/ApexSenseBridge/pull/113)); **not checked on a real `0x99` controller by the maintainer**. If your edition is still refused, open an issue with the logs.
- **🔊 Vibration and triggers up to 200 %** ([#98](https://github.com/ReynArts/ApexSenseBridge/issues/98)). The vibration and trigger strength sliders go beyond 100 %, behind a Continue / Cancel warning each time you cross 100 %. See [Controller Feel & Per-Model Settings](#controller-feel--per-model-settings).
- **🐞 Fixes.** RGB sync no longer stops the bridge ([#87](https://github.com/ReynArts/ApexSenseBridge/issues/87)); the motors no longer buzz while the bridge is idle; a bow shot's trigger vibration stops even when the game repeats "off" ([#90](https://github.com/ReynArts/ApexSenseBridge/issues/90)); LT and RT work in the Xbox Full Screen Experience; on firmware 9.0.7.6 a one-trigger effect no longer plays on both triggers (checked in a game).
- **🔁 The virtual DualSense survives a controller power cycle.** Switching the APEX 6 Pro off and on no longer stops the bridge: it reattaches like the APEX 4 and APEX 5. Based on a patch by leef627 ([#112](https://github.com/ReynArts/ApexSenseBridge/pull/112)). Checked on an APEX 6 Pro. See [Disconnection Recovery](#disconnection-recovery).
- **🧭 Gyro aiming uses the right axes on recent firmware** ([#97](https://github.com/ReynArts/ApexSenseBridge/issues/97)). From firmware 9.0.7.6 on, the bridge follows the controller's new axis order. Also from leef627's patch, measured on two controllers with firmware 9.0.8.6.
- **🎯 Slow trigger vibrations follow the game's zones.** A vibration at 30 Hz or less now pulses only in the zones the game set, each with its own strength, instead of from the first zone to the end of the pull. Based on a patch by TomHuynhSG ([#99](https://github.com/ReynArts/ApexSenseBridge/pull/99)). Checked on an APEX 6 Pro with a test effect, not yet in a game.

- **🎵 No more manual Quadraphonic setup.** Games that send haptics through the DualSense's audio channels, such as Zenless Zone Zero, now work without opening the Windows sound settings: the bridge configures the virtual DualSense itself, and only that device. By Cormor ([#114](https://github.com/ReynArts/ApexSenseBridge/pull/114)).
- **👆 Free touchpad with a stick** ([#101](https://github.com/ReynArts/ApexSenseBridge/issues/101)). Hold FN (or another button you choose) and move the right stick to touch the DualSense touchpad anywhere; press the stick to click it. Off by default. Based on work by flippo2kk ([#129](https://github.com/ReynArts/ApexSenseBridge/pull/129)). Checked with FN on an APEX 6 Pro with firmware 9.0.8.6; **not yet checked in a game or on older firmware.** See [Touchpad With a Stick](#touchpad-with-a-stick-apex-6-pro).

### APEX 5 and APEX 4

- **🧭 APEX 5 gyro aiming no longer behaves like a steering wheel** ([#121](https://github.com/ReynArts/ApexSenseBridge/issues/121)). The gyroscope and accelerometer are now sent in the DualSense axes; `test-gyro` also uses them for every model, which fixes the APEX 4 horizon in the Tray. The axes match raw captures from an APEX 5; **not yet checked in a game**; if aiming feels worse than in 1.1.0, please tell us.
- **🔘 APEX 4 rear buttons M1–M4 in DInput mode** ([#109](https://github.com/ReynArts/ApexSenseBridge/issues/109)). They are decoded and can be mapped with `bridge-triggers --rear-map M1=R1,M2=L1,M3=R3,M4=L3`. Off by default, no Tray setting yet. **Not yet checked on an APEX 4.** See [Touchpad Shortcuts](#touchpad-shortcuts).
- **A clearer log on APEX 5** when the controller comes back without its LT/RT stream ([#116](https://github.com/ReynArts/ApexSenseBridge/issues/116)); diagnostic only.

### All controllers

- **🔈 DualSense speaker and microphone routing** ([#101](https://github.com/ReynArts/ApexSenseBridge/issues/101)). Sounds a game sends to the DualSense speaker (a gun reload in Returnal, for example) can be played on any Windows audio device, and a microphone of your choice can feed the DualSense microphone. Off by default. Based on work by flippo2kk ([#129](https://github.com/ReynArts/ApexSenseBridge/pull/129)). The speaker was checked with a test sound; **neither is checked in a game yet, and the microphone has not been checked at all.** See [Audio Routing](#audio-routing).
- **🧠 The Tray uses far less memory and the game list stays in place.** Covers are decoded smaller, cached and loaded only when visible, and closing the dashboard frees its window (about 460 MB down to 93 MB in an offscreen test with 226 games, related to [#84](https://github.com/ReynArts/ApexSenseBridge/issues/84)). The list only scrolls when the selected row is out of view. By draviken ([#122](https://github.com/ReynArts/ApexSenseBridge/pull/122), [#123](https://github.com/ReynArts/ApexSenseBridge/pull/123)); not yet checked by hand in the Tray.
- **🛡️ Isolation errors say what failed** ([#91](https://github.com/ReynArts/ApexSenseBridge/issues/91), based on a patch by Cormor in [#115](https://github.com/ReynArts/ApexSenseBridge/pull/115)). A Flydigi Space Station virtual gamepad (GeniTech) that is not started is ignored, a started one is named, and HidHide's class filters are checked before the controller is hidden. Checked with unit tests only.

- **⚡ Lower input latency.** The virtual-controller backend is now VIIPER v0.9.0: a new controller state reaches Windows as soon as the bridge sends it, instead of waiting for the next 1 ms tick.
- **🎚️ Change settings during a game.** Trigger strength, vibration strength, grip mute and the touchpad profile apply at once from the Tray sliders. A first version of an [Xbox Game Bar widget](#3-xbox-game-bar-widget-optional) does the same with the controller alone.
- **🔒 Privacy at install time.** The installer shows the [privacy policy](#privacy-policy) and lets you turn off the anonymous version statistics during setup. The README also has a [code signing policy](#code-signing-policy).
- **🖼️ New logo.**

### Good to know when upgrading

- **Releases are still signed with a self-signed certificate** until the SignPath Foundation certificate is issued. Windows does not trust it, so SmartScreen may warn on first launch; verify the download against `SHA256SUMS.txt`.
- **APEX 5:** the gyroscope and accelerometer axes changed (see above). Games should now read your aim correctly; if they do not, tell us with `test-gyro` output.
- **APEX 4:** `--rear-map` is off by default, so nothing changes until you pass it.

---

## What's New in 1.1.0

1.1.0 is a major update. These are the changes you will notice; the
[changelog](CHANGELOG.md) has the complete list, with measurements and issue links.

### 🔊 Flagship: 2 kHz haptics on the APEX 6 Pro, on by default

Native game haptics now reach the grip voice coils at the full 2000 samples per second the controller can play, instead of 1000, with a proper low-pass filter in between. Their 500 to 1000 Hz content keeps its pitch instead of folding down into low tones, which brings the APEX 6 Pro noticeably closer to the way a DualSense renders haptic effects. It is on by default and can be turned off. **It has not been tested over the long term, so the stability of the controller hardware under long sessions is not validated.** Details, checks and limits: [2 kHz haptics](#2-khz-haptics-on-the-apex-6-pro).

### Reworked trigger effects (APEX 6 Pro and APEX 5)

- **APEX 6 Pro:** each DualSense effect is translated into a vibration that follows its meaning (see below), with twelve weapon presets.
- **APEX 5:** the bridge follows DualSense per-zone force curves and rhythms (graded or gapped profiles, Galloping, Machine) instead of one constant resistance, and the Bow effect releases at its end zone. On by default; the **Trigger effect emulation** switch turns it off.
- **APEX 4:** trigger behaviour is unchanged in 1.1.0.

### APEX 6 Pro

- **💡 Lightbar sync** is now available on the APEX 6 Pro and the onboard profile selector is unlocked.
- **🎯 Weapon snaps that no longer get cut.** Games set and clear a trigger effect about sixteen times a second; a clear used to cut a snap in progress and the trigger position was forgotten, so many presses never crossed the break point. A clear no longer cuts a snap, and the position memory survives a new effect.
- **🧭 Gyroscope and accelerometer.** A bridge session now forwards the motion sensors to the virtual DualSense. The session switches on the controller's raw-data routing when it starts, waits up to 1.5 s for the first motion report and restores the routing when it ends; if no report arrives, it starts without motion and prints a warning. `test-gyro` works on the APEX 6 Pro.
- **🔋 Real battery level and charge state** reach the virtual DualSense instead of a fixed 100 %, refreshed every 15 seconds with self-timing safeguards. A controller that reports nothing keeps showing 100 %.
- **🗂️ Onboard profile slots 1–4** (`bridge-triggers --apex-profile`, `test-profile-switch`). The original slot is restored and verified when the session ends, and after a crash by the watchdog. `test-profile-switch` compares the slot checksums before and after and fails if they changed.
- **🎯 Trigger effects translated into vibration by meaning.** The APEX 6 Pro triggers only vibrate, so each DualSense effect becomes a vibration that follows what the effect means instead of a flat buzz: one burst when the trigger crosses the break point for weapon effects, a draw that builds up to a release burst for Bow, smooth transitions between zones for progressive resistance and vibration, and a rhythm for Machine and Galloping. They are tuned by feel, not calibrated against a real DualSense, and they reproduce vibration rather than mechanical resistance.
- **🔫 Twelve weapon presets** (machine gun, rifle, submachine gun, light machine gun, pistol, shotgun, sniper rifle, sword, blade, dagger, axe, club) to try from the Tray trigger test or with `test-trigger --mode <preset>`. `test-trigger` now plays the real native effect and follows your trigger.
- **Cleaner trigger release.** The trigger hum that newer firmware kept playing after a release is stopped ([#74](https://github.com/ReynArts/ApexSenseBridge/issues/74)). When only the triggers are driven, the grip motors stay in the controller's own mode.

### All controllers

- **🎛️ Choose between several APEX controllers.** With two or more APEX controllers or receivers connected, the Tray identifies each one and shows the selected model followed by the number of the others in the top bar, for example "Apex 6 Pro + 1". Click it, or press View on a gamepad outside the Games tab, to pick the controller: the home picture, the settings and the next bridge session follow your choice. The choice is saved, and locked while a session runs. With two controllers awake, the bridge gives each one its own virtual DualSense (couch co-op), and your choice is the first player; turn off **Use two controllers together** in the Controller settings to bridge only the chosen one. Sessions no longer fail outright with several controllers connected ([#70](https://github.com/ReynArts/ApexSenseBridge/issues/70)).
- **🔁 The virtual DualSense survives a controller power cycle (APEX 4 and APEX 5).** Switching the controller off, letting it sleep or unplugging it no longer ends the session: the game keeps a connected DualSense with neutral input and its button prompts do not flip. Validated on real hardware on the APEX 5; not yet validated on the APEX 4. See [Disconnection Recovery](#disconnection-recovery).
- **🛠️ Far more robust automatic activation.** Elevated and anti-cheat protected games are no longer taken for closed, which made the virtual DualSense reconnect in a loop ([#67](https://github.com/ReynArts/ApexSenseBridge/issues/67)). Repeated start failures of the same game pause automatic starts instead of looping, an engine that stops unexpectedly after becoming ready is retried after 10 s and paused the same way ([#53](https://github.com/ReynArts/ApexSenseBridge/issues/53), [#54](https://github.com/ReynArts/ApexSenseBridge/issues/54), [#55](https://github.com/ReynArts/ApexSenseBridge/issues/55), [#59](https://github.com/ReynArts/ApexSenseBridge/issues/59)), and Grand Theft Auto V Enhanced is no longer matched to the original game.
- **🎚️ Per-game tuning and reset buttons.** Every tuning slider has a reset button, and a game's detail pane can override trigger strength, vibration strength and (APEX 4/5) the haptic threshold for that game only.
- **🐞 New report window.** **Settings** > **Send a report** offers Bug, Feature or improvement, Unsupported game and Download the logs. Reports can attach the full logs, and be sent anonymously without a GitHub account.
- **📚 Manual-fix notes in the Tray.** The game catalogue (over 225 games) keeps each manual-fix game's PCGamingWiki workaround note, with the tools and links it names, shown in the interface language. See [What does "Manual fix" mean?](#what-does-manual-fix-mean).
- **⚠️ Competing engine warning.** The bridge prints a warning at startup when Flydigi X-Haptics (`XHaptics.exe`, `x-haptic-engine-fusion.exe`) is running, because it can write haptic frames to the same controller. Nothing is stopped or blocked.
- **🕹️ Alan Wake 2 touchpad profile** and a detailed **Touchpad remapping** panel in the Tray.
- **🚀 `ApexSenseBridgeTray.exe --force-always-on`** starts the Tray with Force continuous activation already on, for that run only.

### APEX 5 and APEX 4

- **APEX 5, per-zone and rhythmic trigger emulation, on by default.** The bridge follows DualSense trigger curves and rhythms (graded or gapped profiles, Galloping, Machine) from the PC, and the Bow effect now releases at its end zone. The lightbar sync keeps the brightness saved in Space Station, with a **Lightbar max brightness** slider.
- **APEX 4, faster rumble cadence** (10 ms instead of 25 ms) so short haptic bursts are no longer replaced by the next stop; the identity exchange sends far fewer requests.

### Good to know when upgrading

- **APEX 5:** the per-zone and rhythmic trigger emulation is on by default. Turn it off with the **Trigger effect emulation** switch in the Tray settings, or `--no-zone-emulation`, if you prefer the previous single-resistance behaviour.
- **APEX 6 Pro:** triggers now feel different, because each effect is translated by meaning instead of played as a flat vibration.
- **APEX 6 Pro:** the 2 kHz haptics mode is on by default. Turn it off with the **2 kHz grip haptics** switch in the Tray settings, or pass `--apex6-rate 1000`, if you prefer the previous 1 kHz stream.
- **APEX 4:** `ASB_APEX4_RUMBLE_MS=25` restores the previous rumble spacing without rebuilding.
- **Known limitation (APEX 6 Pro):** the firmware drives both triggers from a single signal, so when a game plays two different effects on the two triggers at the same time, the bridge plays the sum of both effects on both triggers (each trigger feels a blend). One effect on one trigger, or the same effect on both, is unaffected. A better solution is on the [roadmap](ROADMAP.md).
- **Not covered in 1.1.0:** the APEX 6 Pro did not ride out a power cycle (the bridge stopped and the voluntary recovery applied); 1.2.0 adds it, see [What's New in 1.2.0](#whats-new-in-120).

---

## 2 kHz Haptics on the APEX 6 Pro

The APEX 6 Pro plays its haptic stream at 2000 samples per second, but until
1.1.0 the bridge fed it 1000 and the controller interpolated the rest, losing
everything between 500 and 1000 Hz. In 1.1.0 the bridge sends the real 2 kHz
data: the virtual DualSense filters the game's 48 kHz haptic channels with a
low-pass filter (flat within 0.25 dB up to 800 Hz, at least 48 dB down from
1150 Hz) and the engine sends two raw eight-sample reports every 8 ms. It is on
by default for the APEX 6 Pro with grip vibration on; with any other controller,
or with an older libVIIPER or the sidecar backend, the engine falls back to the
previous behaviour automatically.

> [!CAUTION]
> **Not tested over the long term.** The stability of the controller hardware
> (voice-coil actuators, firmware and radio link) under long sessions at 2 kHz is
> **not validated**. The software is provided as is, under the MIT license.

**What has been checked, and what has not.**

- Checked on a single APEX 6 Pro over the 2.4 GHz receiver (firmware 9.0.6.8), by ear: tones of 700 and 900 Hz were heard an octave above their 350 and 450 Hz references in 5 trials out of 5, and a 700 Hz tone and a short fanfare through the real bridge were judged clearly better at 2000 than at 1000.
- Nothing was measured with a sensor. The wired connection, long sessions, other firmware versions and other units have not been tested.
- Light stutters can appear during long continuous effects. In a side-by-side test they were heard identically at 1000 and 2000, so they are not specific to this mode; the cause is not isolated.
- The motors give little sensation above roughly 300 Hz, the two triggers still share one signal, and how much of the 500 to 1000 Hz band real games actually use has not been measured.

**Turning it off.** Switch off **2 kHz grip haptics** in the Tray settings, or pass
`--apex6-rate 1000` to `bridge-triggers`. If you report a problem, say whether
the 2 kHz mode was on and attach the logs.

---

## Stable 1.0.0 Highlights

1.0.0 was the first stable release and everything below is still part of the app.

- **🎮 Console Interface Refresh:** Complete console-grade interface for the Tray app, controller diagnostic, and language picker. Full gamepad navigation (D-pad/stick, Cross/A, Circle/B, Options/Menu, bumpers/triggers) and keyboard shortcuts (arrows, Enter, Escape, Ctrl+Tab, Ctrl+F).
- **🌍 9 Supported Languages:** English, French, Spanish, Simplified Chinese, Russian, Korean, Vietnamese, Japanese, and Brazilian Portuguese, with automatic Windows language detection and in-app language switching.
- **✨ Recently Added Games & 215+ Titles:** The home screen features a curated shelf of newly added games with "New" badges (last 30 days) and date tracking, backed by an automated daily PCGamingWiki sync.
- **🕹️ Controller-Specific Calibration & Hot-Plug Safety:** Independent calibration profiles for APEX 4, APEX 5, and APEX 6 Pro. Settings controls lock when no supported pad is connected, preventing misconfiguration. Engine selects calibration only after verified hardware identity.
- **🔊 Grip Vibration Amplification (0–200%):** Conventional grip vibration strength can be boosted up to 200% on APEX 4 and APEX 5 with saturation at the motor-command limit, without changing trigger resistance.
- **🎯 APEX 6 Pro Native Voice-Coil Haptics:** Full support for the APEX 6 Pro and official Phantom Blade Zero `0x98` variant. Features synchronized 1 kHz trigger carrier clocks, native Bow effect `0x22`, preserved quiet native PCM, experimental companding gain (`--apex6-haptic-gain 100..200`), and an opt-in 2 kHz grip stream (`--apex6-rate 2000` or the Tray switch).
- **🧭 APEX 4 Native Gyroscope Decoding:** Direct 16-bit hardware gyro parsing with customizable sensitivity (25–400%) and independent yaw correction slider.
- **🛡️ Intelligent HidHide Diagnostics:** Diagnoses access conflicts when DSX, DS4Windows, or BetterJoy hold the HidHide driver open and explicitly lists conflicting processes.
- **🕹️ Death Stranding 2 Touchpad Remapping:** Dedicated profile mapping `View/Back` to right-touchpad click (Likes, Communication) and `LB + Menu` to left-touchpad click (Photo Mode).
- **🛡️ Guided Disconnection Recovery & Zombie Reaper:** Automatic bridge recovery guidance on controller disconnect or sleep, plus automatic orphan child process termination on startup timeout.
- **🏎️ Built-In libVIIPER v0.9.0 Backend & Kernel USBip 0.9.8.0:** Attestation-signed Microsoft kernel driver with loopback-only communication and measured sub-2 ms report forwarding.

See the [changelog](CHANGELOG.md) for the development history and the
[release checklist](RELEASE_CHECKLIST.md) for packaging and validation requirements.

---

## Supported Controllers

| Controller | Connection Modes | Hardware Verification Status | Special Features |
|---|---|---|---|
| **Flydigi APEX 6 Pro** | 2.4 GHz Dongle / Wired USB | ✅ Verified in Hardware (Standard & PBZ `0x98`), including the 1.1.0 additions | Four voice-coil actuators, native DualSense PCM haptics & companding gain, trigger effects translated into vibration by meaning, 12 weapon presets, gyroscope & accelerometer, battery level, onboard profile slots 1–4, survives a controller power cycle (1.2.0) |
| **Flydigi APEX 5** | 2.4 GHz Dongle / Wired USB | ✅ Fully Verified in Hardware & Gameplay | Full FORCEADAPT Trigger Resistance with per-zone & rhythmic emulation, Audio Haptics, 0–200% Grip Rumble Gain, Onboard Profiles 1–4 switching, survives a controller power cycle |
| **Flydigi APEX 4** | 2.4 GHz Dongle / Wired USB (DInput) | ✅ Fully Verified in Hardware & Gameplay | Direct 16-bit Native Gyroscope with 25–400% sensitivity & yaw correction, FORCEADAPT Resistance, 0–200% Grip Rumble Gain, 32-byte/64-byte interface auto-detection, rear buttons M1–M4 with `--rear-map` (1.2.0, not yet checked) |

Since 1.2.0 the APEX 6 Pro also keeps its virtual DualSense through a controller power cycle (checked twice on an APEX 6 Pro with firmware 9.0.8.6).

---

## Game Compatibility

### ✅ Hardware Verified in Active Gameplay

Hardware-tested titles include the following. Features depend on the game and controller:
- **Call of Duty: Modern Warfare 4 Beta:** dynamic per-weapon trigger stops (semi-auto wall, full-auto recoil kick, bolt-action reset) and audio haptics (footsteps, slides, explosions).
- **Marvel's Spider-Man 2:** dynamic web-swing tension, web-shooter click feedback, alternating D-pad Up camera gestures, and full FNSM touch swipes.
- **Grand Theft Auto V Enhanced:** throttle resistance, ABS brake pulses, terrain rumble, and engine rev vibrations.
- **Death Stranding 2:** terrain/cargo load trigger resistance, full DualSense controls, and immersive haptics.
- **Ghost of Tsushima Director's Cut:** combat clash resistance, wind guidance swipe gestures (D-pad Right + Stick), and textured haptics.
- **Marvel's Spider-Man: Miles Morales:** venom charge triggers, web-swing tension, and FNSM gestures.
- **Warframe:** instant ability swipe gestures and dynamic weapon trigger resistance.

### 📚 225+ Automatically Detected DualSense Games

The catalogue tracks native PlayStation 5 DualSense support using PCGamingWiki. Catalogue detection does not certify every effect on every APEX model. The Standalone Tray App and Playnite extension automatically recognize and engage the bridge when any supported title launches.

**[🎮 Browse the full game catalogue](GAMES.md)** — an alphabetical list with adaptive-trigger and haptic-feedback support, manual-fix links, and recent additions with cover art. Updated automatically with the daily catalogue refresh.

### What Does "Manual fix" Mean?

A **Manual fix** badge in the game list means the game does not provide the listed DualSense feature by itself: PCGamingWiki classes it as "hackable", so it needs a third-party modification or setting that **you** apply. ApexSenseBridge does not install, run or check these fixes. By default the bridge therefore stays off for such games and leaves your physical controller available.

**Allow automatic activation** only records that you applied the fix: the bridge then starts for that game like for any other and hides the physical controller. It does not make the game accept the virtual DualSense and does not replace a community utility such as the Forza Horizon DualSense scripts, which have their own requirements. Leave it off unless you applied the fix and it is documented to work with a DualSense; if the game shows no controller after enabling it, turn it off again. Details and an example are in [Troubleshooting](TROUBLESHOOTING.md#8-what-does-manual-fix-mean).

---

## How It Works

```text
Non-DualSense / Standard Game:
APEX Controller ──► Native XInput ──► Game (ApexSenseBridge is completely idle)

Supported DualSense Game:
APEX Controller ──► ApexSenseBridge (C++20 Engine) ──► Virtual DualSense ──► Game
                      └── HidHide isolates physical gamepad
                          (Space Station M/K macros remain whitelisted)
```

- **Zero In-Game Injection:** No process injection, DLL hijacking, or memory tampering. All translation operates strictly via OS-level HID/controller interfaces and standard Windows APIs.
- **Sub-2 ms Latency:** Measured 0.67–1.54 ms p99 report forwarding on the validated APEX 5 setup at ~800–900 Hz. This measures bridge forwarding, not total input-to-display latency.
- **Fail-Closed Isolation:** If physical controller isolation cannot be guaranteed, the session halts safely to prevent confusing dual-input states.

---

## Installation & Getting Started

> [!TIP]
> For common diagnostic questions, minidump analysis, or setup help, consult the [Knowledge Base & Troubleshooting Guide](TROUBLESHOOTING.md).
>
> **Windows 11 Smart App Control blocked the installer or `ApexSenseBridgeTray.exe`?** A Defender exclusion does not help. See [Troubleshooting](TROUBLESHOOTING.md#windows-11-smart-app-control-blocks-the-app).

### Requirements

- Windows 10 or 11 **x64**.
- A supported controller connected by **USB or its 2.4 GHz receiver**. For APEX 4, use **DInput mode**.
- Administrator access for the one-time USBip and HidHide driver installation.
- For Steam games, **disable Steam Input for that game** so native DualSense input and feedback reach the virtual controller. A few games, such as Monster Hunter Wilds, accept controllers only through Steam Input; see [Troubleshooting](TROUBLESHOOTING.md#issue-h-games-that-only-accept-controllers-through-steam-input-monster-hunter-wilds).

### Option A: Standard Offline Installer (Recommended)

1. Download **`ApexSenseBridge-Setup.exe`** from the [Latest Release](https://github.com/ReynArts/ApexSenseBridge/releases/latest).
2. Run the installer (elevates once as Administrator).
   - Installs the core engine, Tray app, and Control Panel under `%ProgramFiles%\ApexSenseBridge`.
   - Bundles certified `usbip-win2 0.9.8.0` and `HidHide 1.5.230`.
   - Automatically registers the Playnite extension if Playnite is installed.
3. **Restart your PC** if prompted (required after installing or updating the USBip driver).

Uninstalling ApexSenseBridge never removes USBip. This is intentional: the
upstream USBip filter removal restarts Windows USB hubs and must be handled
separately from Windows Settings if the user really wants to remove it. HidHide
is also kept by default and can only be removed after a separate default-No
confirmation when its exact ApexSenseBridge install provenance is verified.
Settings, logs, learned associations and Playnite profiles are kept by default;
a separate prompt controls their deletion. Silent uninstall preserves all
drivers and data unless `/REMOVEUSERDATA` is explicitly supplied for data only.

> [!IMPORTANT]
> **Upgrading from older USBip versions (0.9.7.x):** If you have an older USBip package installed, uninstall it in Windows Settings (*Installed Apps*), restart Windows, and then run setup. This avoids the known upstream installer hang on *"Uninstalling USBip..."*.
>
> Do not repeatedly run older installers or remove driver packages manually with `pnputil`.

### Option B: Portable Package

1. Download **`ApexSenseBridge-Portable.zip`**.
2. Extract the archive anywhere on your PC.
3. Run `Install-Drivers.cmd` as Administrator once to install the required kernel drivers, then restart Windows.
4. Launch `Start-ApexSenseBridge.cmd` or `ApexSenseBridgeTray.exe`.

---

The portable package is intended for standalone use. Choose the installer for
automatic Playnite registration, Start-menu shortcuts and Windows uninstallation.

### Your First Session

1. Open **`ApexSenseBridgeTray.exe`**, the main app for games, settings and diagnostics.
2. Connect one supported controller and wait for its verified model to appear.
3. Launch a supported game. Tray starts the bridge automatically and displays its status; closing the game ends the session.
4. If the game only detects controllers at startup, close it, enable **Force continuous activation**, wait for **Bridge active**, then launch it again. Turn continuous activation off when finished.

> [!TIP]
> **Steam shows two controllers or double inputs?** Steam may have opened the physical controller before the bridge hid it. Exit Steam completely, start the bridge (for example with **Force continuous activation**) and wait for **Bridge ready**, then reopen Steam and keep Steam Input disabled for the game. See [Troubleshooting](TROUBLESHOOTING.md#issue-e-steam-shows-both-the-physical-controller-and-the-virtual-dualsense).

`ApexSenseBridge.exe` is the engine and CLI diagnostic tool. Opening it without
a command also opens the Tray app.

---

## Usage Modes

### 1. Standalone System Tray App (Steam, Epic, EA, Game Pass, etc.)

- Launch **`ApexSenseBridgeTray.exe`** (or enable *Launch at Windows startup*).
- Sits silently in the System Tray with a modern console-style interface.
- **Automatic Detection:** Launches and closes the DualSense bridge automatically when any of the 225+ supported games start.
- **Dynamic Executable Learning:** Detects renamed, modded, elevated or multi-process game executables after 30 seconds of a stable automatically detected session while filtering out game launchers (Steam, Epic, EA, Ubisoft). Force Continuous Activation alone cannot identify which game should own an executable.
- **Dashboard & Per-Game Profiles:** Right-click the Tray icon to open the game list, force a specific profile, or assign a dedicated APEX 5 or APEX 6 Pro hardware slot (1–4) for each game.
- **Start with Force Continuous Activation (`--force-always-on`):** `ApexSenseBridgeTray.exe --force-always-on` (for example in a shortcut or a scheduled task) starts the Tray with **Force continuous activation** already on, exactly as if you had switched it on from the home screen: the bridge starts at once and automatic detection no longer starts or stops it. It applies to that run only and is never written to the settings file, so launching the Tray without the argument is back to automatic detection. The argument is read only by the launch that becomes the running Tray: if the Tray is already running, the new launch just brings up its window and the argument is ignored, so close the Tray first. If the bridge cannot start (for example no APEX connected), the option is dropped for that run and automatic detection resumes.

### 2. Playnite Integration

- Seamlessly integrated with Playnite Desktop and Fullscreen modes.
- Game launches automatically initiate the bridge, isolate the physical pad, and apply profile mappings.
- Right-click any game in Playnite > **ApexSenseBridge** to customize trigger remapping, touchpad gesture profiles, onboard APEX 5 or APEX 6 Pro hardware slots, or 0–200% grip rumble gain.
- Do not run the Tray and Playnite automation for the same game. ApexSenseBridge protects the active session from being killed, but selecting one owner avoids duplicate notifications and ambiguous start/stop events.

### 3. Xbox Game Bar widget (optional)

- A widget for Xbox Game Bar (Win+G) shows the bridge state and, in game and with the controller alone, changes the trigger and grip strength, grip mute, trigger effects and the touchpad profile, listing the profile's gestures with the Tray's glyphs. **Remember for this game** stores the strengths as that game's tuning. It follows the Tray language. It needs the Tray running or, in the Xbox full-screen experience through Playnite (where the Tray is not started), the Playnite extension, which then answers the widget itself; in that case **Remember for this game** is not offered.
- It is a separate MSIX package, not in the installer or the release assets yet. `scripts\build-widget.ps1` (with `-TestCertificate`, `-CertificatePath` and `-CertificatePassword`, or `-Unsigned`) builds it into `dist\widget` and writes `ApexSenseBridgeWidget-<version>-x64.zip`: the package, its framework dependencies and `Install-ApexSenseBridgeWidget.ps1`. Building needs the Visual Studio *Universal Windows Platform build tools* component.
- Install it as the normal user with `Install-ApexSenseBridgeWidget.ps1` (Windows 10 1809 or later, Xbox Game Bar installed). A package signed with the test certificate also needs `-TrustCertificate`; `-Uninstall` removes it. Then open Game Bar and pick **ApexSenseBridge** in the widget menu.

---

## App Settings & Recovery

### Main App & Navigation

Open **ApexSenseBridgeTray.exe**, the main application (console interface, system tray, games,
controller settings and diagnostics). **ApexSenseBridge.exe** is the engine;
opening it without a command now opens the Tray application. Named commands
remain available for command-line diagnostics.

The Tray application features a modern console interface with full
gamepad navigation (D-pad/analog sticks, Cross/A, Circle/B, Options/Menu, bumpers/triggers)
and keyboard navigation (arrows, Enter, Escape, Ctrl+Tab, Ctrl+F). It automatically
detects the Windows display language among 9 supported localizations (English, French,
Spanish, Simplified Chinese, Russian, Korean, Vietnamese, Japanese, Brazilian Portuguese),
with on-the-fly switching via the language picker.

Each game has an optional executable selector in its details. A configured full
path takes priority over learned paths and catalogue detection; learned executables
are offered in that selector too. Leaving it empty preserves automatic detection.
A game missing from the list can be added with **Add a game**: a title and its .exe file.
The bridge starts only when that exact file runs.
The home screen features a curated shelf of newly added games with "New" badges
(for titles added within the last 30 days). The diagnostic panel contains the
prepared `.exe` launch tool, which waits for bridge readiness before starting the game.
Its manual session can be stopped from the home toggle or tray.

Three switches in **Settings** control automatic starts: start with Windows, activate the
bridge at launch (waits for a controller, then turns on **Force continuous activation**),
and wait for the controller indefinitely. With the last one, a controller that is off no
longer turns continuous activation off: the bridge starts when the controller comes back.

With several APEX controllers connected, the controller shown in the top bar opens a
picker. Choosing another controller during a Tray session stops the bridge and starts it
again with the new one; the virtual DualSense disappears for a few seconds.

### Controller Feel & Per-Model Settings

The home page shows session phase, owner (Tray or Playnite), game, controller,
profile and refusal/stop reason. Per-model controller-feel settings live in Tray
preferences: trigger strength (0–100%, up to 200% on the APEX 6 Pro), grip vibration strength (0–200%) and
audio-haptic threshold (0–95%). With **Force
continuous activation**, the settings saved for a game apply while that game runs. They apply on
the next Tray session, except trigger and vibration strength, which also apply at once to a running Tray session; 100% preserves original strength and 0% mutes the effect.
Standard rumble is not gated by the audio threshold.
On APEX 4/5, values above 100% amplify existing rumble and audio-derived grip
vibrations, saturating at the existing 255 motor-command limit. Gain does not
restore audio removed by the threshold or alter trigger resistance, timing or
frequency. Start with a modest increase; Space Station's saved motor intensity
still influences the result. Playnite exposes the same grip-strength setting;
without the Tray's per-model profile, the engine still caps an APEX 6 identity
at 100%.
On the APEX 6 Pro the same slider also reaches 200%, but only after you accept a
warning: each time you move it from 100% or less to above 100%, the Tray asks
you to Continue or Cancel. Above 100% the bridge amplifies the grip signal and eases it
into the protocol's ±127 limit with a soft knee, so weak and medium effects get
stronger while the strongest ones, already near the limit, barely change. Intensities
that are too high can, over time, wear out the motors or reduce the precision of
the vibrations: start with a modest increase and stop if the grips get hot or
noisy. The trigger strength slider works the same way on the APEX 6 Pro, up to 200%
behind the same warning: weak and medium effects get stronger, while the strongest
shots do not change. The Game Bar widget stays at 100% for the APEX 6 Pro.
Connect a single supported controller and wait for its verified identity before
editing hardware settings. Controls lock on disconnect, failed identification
or ambiguous detection. APEX 4, APEX 5 and APEX 6 profiles are saved separately
in the settings file; the engine selects the matching profile after
verifying the actual hardware, not from the last model displayed in the UI.
Gyro tuning is APEX 4-only (25–400% sensitivity and separate yaw correction);
for APEX 4 gyro to work, the gyro must be enabled in the active Flydigi Space
Station profile (Gyro tab). The RGB lightbar sync is available on the APEX 5 and
the APEX 6 Pro (off by default): it writes the game color with the brightness
saved in Flydigi Space Station, and the "Lightbar max brightness" slider (0–100%)
caps it further. The APEX 6 Pro keeps what is written to its lighting setting
after a power cycle, so the bridge first saves your Space Station lighting in
`%LOCALAPPDATA%\ApexSenseBridge\apex6_led_backup.bin`, sends at most one color
every 1.5 s and 300 per session, restores your lighting when the session ends,
and restores it at the next start if a session was killed. The APEX 6 haptic
threshold is fixed at 0. General Tray preferences remain editable without a
controller. Existing strength/rumble preferences migrate without being reset;
subsequent edits affect only the selected model. Playnite keeps its independent
settings.

### Audio Routing

The **Audio routing** page of the Tray settings covers the virtual DualSense
audio endpoints:

- **Speaker audio routing** captures the virtual DualSense speaker with Windows
  WASAPI loopback and plays it on a selected playback device (or the Windows
  default at session start). Gain runs from 0 to 2x (1x by default); 0 mutes the
  route. The bridge adds about 30 ms of buffering. The game must send audio to
  the DualSense speaker for this route to carry sound; the normal game output is
  not redirected. It also helps when you choose the DualSense as the output
  device of a game to get its haptics: you then hear that sound on the selected
  device.
- **Microphone routing** sends a selected recording device (or the Windows
  default at session start) to the virtual DualSense microphone. The real
  microphone is opened only while an application is capturing from the virtual
  controller microphone. Microphone routing requires the integrated libVIIPER
  backend.
- The selectors exclude the virtual DualSense endpoints. **Refresh** reloads the
  lists. Settings are saved and take effect on the next bridge session. If a
  selected device is disconnected, that route waits for the same device instead
  of silently choosing another one.
- The command-line equivalents are `--audio-routing`, `--audio-output <endpoint id>`,
  `--audio-gain 0..200`, `--microphone-routing` and
  `--microphone-device <endpoint id>`. `ApexSenseBridge.exe audio-devices --json`
  lists usable playback and recording endpoints.

### Resonance: Sound Haptics (APEX 6 Pro, experimental)

For games that send no DualSense haptics, a small sound recognition model listens
to the game on your PC and turns shots, explosions, impacts, footsteps, hoofbeats,
engines and rain into grip vibration. Nothing is recorded or sent.

- It is on by default for games that are not in the supported list, and off for the
  games of the list. The **Resonance** page of the Tray settings turns it off
  everywhere, and the **Customize** options of a game change it for that game.
- For a game missing from the list, turn on **Force continuous activation** with
  automatic game detection, or use **Add a game**. The Tray follows an unlisted game once
  it is in front, when Windows knows it as a game, when it is in a store's game folder,
  when it comes with common game libraries, or when it is full screen. Browsers and common
  video players are left out.
- **Strength** goes from 0 to 200%.
- **Delay** matches the vibration with what you hear. Select **Test**: a hit repeats
  on your speakers and in the grips, and you move the slider until both land
  together. Televisions and wireless headphones need a longer delay. Below about
  100 ms, sounds are recognized less well, so the effects can feel slightly late with
  a wired headset.
- **Keep the game's own vibration** blends the game's rumble with its sound: the rumble
  gives the moment and the force, the sound gives the texture. The rumble then waits for
  the sound, about 100 ms by default. Turn it off to feel the sound haptics alone.
- A game that sends its own DualSense haptics keeps them. The sound haptics come back
  after 20 seconds without any.

### Virtual Xbox Controller for One Game

Some games outside the supported list only vibrate with an Xbox controller. Add the game
with **Add a game**, open its **Customize** options and change **Virtual controller** from
**DualSense** to **Xbox**. Games of the supported list always use the DualSense.

- DualSense stays the default. The bridge goes back to it when the game closes.
- Vibration, buttons, sticks and triggers work as on an Xbox controller. While you hold
  the left trigger, the gyroscope moves the right stick.
- An Xbox controller has no adaptive triggers, touchpad, speaker or microphone, so these
  are off for that game.
- With two APEX controllers connected, the bridge uses only the first one for that game.
- The command-line equivalent is `--virtual-pad xbox`. The Playnite extension does not
  offer this choice yet.

### Touchpad With a Stick (APEX 6 Pro)

Hold a button and move a stick to touch the virtual DualSense touchpad anywhere,
in any game, without a per-game profile. Press the stick to click the touchpad.

- Tray settings, **Controller** page: **Touchpad with a stick** chooses *Off*
  (default), *Right stick*, *Both sticks* or *One half per stick*, and **Button to
  hold** chooses FN (default), LM, RM, M1–M4 or TURBO.
- With *Right stick*, the left stick keeps moving your character. While the button
  is held, the sticks used for the touchpad and their clicks are hidden from the
  game, so avoid a rear button you already use in Space Station.
- It takes effect on the next bridge session. Command line:
  `--touchpad-stick-mode off|right|center|split` and
  `--touchpad-stick-buttons FN,LM,...`.
- Available on the APEX 5 and the APEX 6 Pro. The APEX 5 reports TURBO as a short
  pulse, so TURBO cannot be used as the button to hold there.

### Disconnection Recovery

**Switching the controller off and on.** On an APEX 4, an APEX 5 or, since 1.2.0,
an APEX 6 Pro, turning the
controller off, letting it fall asleep or unplugging it during a session does
not end the session. The virtual DualSense stays connected with neutral input,
so the game never sees a controller disappear, does not need to be restarted
and does not change its button prompts. The bridge waits up to 10 minutes (the
`--reattach-seconds` option of `bridge-triggers`; `0` turns it off) for the same
controller, then re-checks it, hides it again if Windows gave it new device
identifiers (another USB port, cable instead of receiver), restores the profile
and input routing the session needs, and replays the game's last trigger effect
and RGB colour. Rumble is deliberately not replayed. The Tray shows
"Waiting for controller" meanwhile. On the APEX 6 Pro the controller counts as
disconnected after three seconds without a report from its vendor stream, its
onboard slot and motion stream are restored, and a trigger effect that was playing
comes back with the game's next trigger command. If the controller does not return
in time or is lost more than six times within 10 minutes, the bridge stops as
before and the voluntary recovery below applies, unless **Wait for controller
indefinitely** is on with **Force continuous activation**.

**Swapping models.** If another APEX model takes the place of the controller in use, the
bridge stops and the Tray starts it again for the new model.

After a confirmed runtime disconnection that the bridge cannot ride out, Tray pauses automatic activation for
the interrupted session. The home page offers a voluntary **Resume bridge**
action and shows real controller, virtual-device, isolation and runtime checks.
Recovery retains the game/profile/APEX slot and never closes or relaunches the
game. A game that cannot reacquire the recreated DualSense must be restarted.
Playnite-owned sessions show guidance to resume from Playnite; Tray does not
take over. Dismissing the notice keeps detection paused for that game until it
closes; a fresh manual activation can also clear the pause.

For APEX 6 Pro audio configuration and model-specific limits, see
[APEX 6 setup and validation](APEX6_DUALSENSE_VALIDATION.md). Its voice-coil
trigger effects reproduce vibration rather than DualSense mechanical resistance.

---

## Touchpad Shortcuts

For games that use DualSense touchpad regions or swipes, ApexSenseBridge translates physical controller shortcuts:

| Game Profile | Controller Action | Virtual DualSense Touch Output |
|---|---|---|
| **Spider-Man 2** | Hold `View` / Hold `D-pad Up` | Swipe Left (FNSM App) / Swipe Up/Down (Camera) |
| **Miles Morales** | Hold `View` | Swipe Left (FNSM App) |
| **Ghost of Tsushima** | Hold `D-pad Right` + Flick Right Stick | Directional Wind Swipe in flick direction |
| **Warframe** | Hold `RB` + Press `A/B/X/Y` | Ability Swipes (Up / Down / Left / Right) |
| **Death Stranding 2** | Press/hold `View/Back` / `LB + Menu` | Right-side Click/Hold (Likes, Communication, Like Icon) / Left-side Click (Photo Mode) |
| **Alan Wake 2** | Press `View` / Hold `View` | Right-side Click (Mind Place / Writer's Room) / Left-side Click while held (Map) |
| **Standard DualSense** | Press `View` | Touchpad Click (no directional swipe) |

Death Stranding 2 uses the default Xbox layout: `View/Back` is forwarded without
an artificial hold delay, and the Photo Mode chord is consumed until both
buttons are released. `LB` and `Menu` alone retain their ordinary actions.
The left-side Photo Mode gesture is documented in the
[PlayStation guide](https://www.playstation.com/en-id/games/death-stranding-2-on-the-beach/death-stranding-2-on-the-beach-guide/);
the Xbox `LB + Menu` shortcut is corroborated by
[players on Steam](https://steamcommunity.com/app/3280350/discussions/1/809097865497552734/).

Rear buttons M1–M4 are not independent controls in a standard DualSense input
report. Assign them in Flydigi Space Station to a standard controller button
(forwarded to the game like any other button) or to a keyboard/mouse input
(produced by Space Station itself, which must then be running). The exception is
the **APEX 4 in DInput mode** (1.2.0), which reports M1–M4 only as raw bits:
`bridge-triggers --rear-map M1=R1,M2=L1,M3=R3,M4=L3` maps each of them to a
DualSense button, a D-pad direction or a full L2/R2. It is off by default, there is
no Tray setting yet and it has not been checked on an APEX 4.
ApexSenseBridge keeps the verified mapping service authorized through HidHide
during an active session. A game, emulator or PC port that reads only the
DualSense ignores keyboard/mouse mappings, so use a gamepad-button mapping
there. A step-by-step check is in
[Troubleshooting](TROUBLESHOOTING.md#rear-buttons-m1m4-do-nothing-in-an-emulator-or-pc-port).

---

## Security, Signing & Crash Recovery

- **Authenticode Signed:** All executables (`ApexSenseBridge.exe`, `ApexSenseBridgeTray.exe`, `ApexSenseBridgeControl.exe`, `ApexSenseBridgeUpdater.exe`, `viiper.exe`, `libVIIPER.dll`, the uninstaller and the installer) are signed in official release packages. Until the certificate described in the [code signing policy](#code-signing-policy) is issued, that signature comes from a self-signed certificate, which Windows does not trust. Signing does not guarantee the absence of Windows SmartScreen prompts.
- **Auto-Recovery Watchdog & RunOnce:** If a game crashes or power is lost, controller visibility and original APEX onboard profiles are automatically restored via an armed watchdog and HKCU RunOnce registry protection.
- **Manual Visibility Restoration:** Should you ever need to manually unhide your controller, open the Control Panel or run:
  ```powershell
  ApexSenseBridge.exe restore-controller-visibility
  ```

---

## Code Signing Policy

**Status: the application to the [SignPath Foundation](https://signpath.org) free certificate programme for open source projects is pending.** Until the certificate is issued, official releases are signed with a self-signed certificate, which Windows does not trust. Once it is issued, releases will carry this notice:

> Free code signing provided by [SignPath.io](https://about.signpath.io), certificate by [SignPath Foundation](https://signpath.org).

- **What is signed:** `ApexSenseBridge.exe`, `ApexSenseBridgeTray.exe`, `ApexSenseBridgeControl.exe`, `ApexSenseBridgeUpdater.exe`, `viiper.exe`, `libVIIPER.dll`, `ApexSenseBridge.Playnite.dll`, the installer's uninstaller and `ApexSenseBridge-Setup.exe`. The files inside `ApexSenseBridge-Update.zip` are the same signed files.
- **What is not signed by this project:** the USBip (usbip-win2) and HidHide installers are bundled unmodified, with their own upstream signatures. `viiper.exe` and `libVIIPER.dll` are built from this repository's patched fork of VIIPER, whose source and patch are published with each release.
- **How builds are verified:** binaries are built from this repository by the GitHub Actions workflow [`release.yml`](.github/workflows/release.yml) and sent to SignPath from that same run, so a signature means the file is the automated build of the tagged source. Build scripts and CI configuration are part of the source and go through the same review. The signed file lists are in [`signpath/`](signpath/).
- **Manual approval:** every signing request of a release (payload, uninstaller, installer) must be approved by hand before anything is signed or published.

| Role | Who |
|---|---|
| Authors (commit directly) | [ReynArts](https://github.com/ReynArts), maintainer and repository owner |
| Reviewers (every contribution from anyone else, such as a pull request) | [ReynArts](https://github.com/ReynArts) |
| Approvers (every signing request) | [ReynArts](https://github.com/ReynArts) |

All team members use multi-factor authentication on SignPath and on GitHub. To check a download yourself, compare its SHA-256 with the checksum file in the release and read its signature with `Get-AuthenticodeSignature .\ApexSenseBridge-Setup.exe`. Report anything suspicious through a [GitHub issue](https://github.com/ReynArts/ApexSenseBridge/issues).

---

## Privacy Policy

ApexSenseBridge runs on your PC. The engine and the virtual DualSense talk to each other over loopback only. The only network connections are the ones below. The two automatic ones (version check and catalogue refresh) carry no name, account, hardware identifier, game list or controller input; everything else happens only when you ask for it.

| When | Where to | What is sent | How to stop it |
|---|---|---|---|
| The Tray starts, and Playnite starts with the extension | The project's relay (`asb-reports.reynarts.workers.dev`), then GitHub if the relay does not answer | The component and its version (for example `tray/1.1.0`) and a random installation ID generated on first use, never derived from your hardware or account | **Settings** > **Anonymous version statistics** in the Tray, or the matching checkbox in the Playnite extension settings. The ID is then deleted and the check asks GitHub directly. |
| The Tray refreshes the game catalogue | `raw.githubusercontent.com`, then `cdn.jsdelivr.net` | A plain download of `supported_games.json`, with no identifier | Block it in your firewall; the catalogue bundled with the app keeps working |
| You send a report from **Settings** > **Send a report** | The project's relay, or a GitHub issue you open yourself | The text you wrote and, if you ticked them, anonymized installation details and logs, shown in a preview first | Do not send one |
| You accept an update | GitHub Releases | A download of the installer or of `ApexSenseBridge-Update.zip`, checked before it runs (Authenticode signature, product name, version and publisher, plus file hashes for the update package) | Decline the update |

- **What the relay keeps:** the version and a hash of the installation ID that changes every month, so installations cannot be followed from one month to the next. It does not store IP addresses. The statistics only tell the maintainer which versions are still in use. If the relay is unreachable, the check falls back to GitHub.
- **Updates:** when a release provides `ApexSenseBridge-Update.zip` and the drivers are unchanged, the Tray and the Playnite extension apply it through `ApexSenseBridgeUpdater.exe` (one UAC prompt, no setup wizard) after checking its signatures and file hashes. The update waits while a game session is active and falls back to the full setup in any doubtful case.
- **Third-party components:** usbip-win2 and HidHide are local drivers and VIIPER is a local USB/IP server. ApexSenseBridge uses them over loopback and does not configure them to contact any remote system. GitHub, jsDelivr and Cloudflare (which hosts the relay) apply their own privacy policies to the requests they receive.
- **Local data:** settings, logs and learned game associations stay in `%LOCALAPPDATA%\ApexSenseBridge`. They leave your PC only inside a report you choose to send.

---

## Diagnostics & CLI

```text
ApexSenseBridge.exe list
ApexSenseBridge.exe diagnose [--all-hid] [--json]
ApexSenseBridge.exe identify [index]
ApexSenseBridge.exe input-status [index] [--seconds N] [--json]
ApexSenseBridge.exe audio-devices [--json]
ApexSenseBridge.exe test-rt [index]
ApexSenseBridge.exe test-trigger [index] [--side lt|rt|both] [--seconds N]
ApexSenseBridge.exe test-rumble [index] [--left 0..255] [--right 0..255] [--seconds N]
ApexSenseBridge.exe test-audio-haptics [index] --pid N [--delay 0..400] [--strength 0..200]
ApexSenseBridge.exe test-gyro [index] [--stream] [--seconds N]
ApexSenseBridge.exe test-profile-switch [index] [--target 1..4]
ApexSenseBridge.exe restore-controller-visibility
```

---

## Reporting a Problem

In the Tray, open **Settings** > **Send a report** and pick Bug, Feature or improvement, Unsupported game or Download the logs. A bug report prepares an anonymized installation report that you can preview before anything is published, and can be sent without a GitHub account. Please also attach:

- `tray_bridge.log` and `tray_detection.log` from `%LocalAppData%\ApexSenseBridge\logs\` (the report only holds the latest lines).
- Whether the controller is on the USB cable or the 2.4 GHz receiver.
- Whether Flydigi Space Station is running or fully closed.
- The game, its executable, and whether Steam Input is disabled for it.

The full checklist is in [Troubleshooting](TROUBLESHOOTING.md#9-what-to-attach-to-a-bug-report).

---

## Building from Source

### Build Requirements

- Windows 10 / 11 x64
- Visual Studio 2022 or 2026 Build Tools (Desktop C++ & Windows SDK)
- MSBuild and .NET Framework 4.6.2 targeting tools for Tray and Playnite
- CMake 3.25+
- Inno Setup 6 (for packaging)

```powershell
# 1. Build native engine and tests
.\scripts\build-windows.ps1
ctest --test-dir .\build-win -C Release --output-on-failure

# 2. Build VIIPER backend and installer
.\scripts\build-libviiper-windows.ps1
.\scripts\build-installer.ps1
.\scripts\verify-version-consistency.ps1 -CheckArtifacts
```

There is one canonical local Tray executable:
`build-win\Release\ApexSenseBridgeTray.exe`. Files below `obj` are compiler
intermediates and must not be launched; the Tray build removes its intermediate
executable automatically. The repository root never contains runnable copies,
and `dist` is reserved for packaged release artifacts. The portable build
removes its expanded staging directory after creating the ZIP.

Before publishing a tag, follow the clean-VM matrix in
[`RELEASE_CHECKLIST.md`](RELEASE_CHECKLIST.md). The release workflow rejects a
tag/version mismatch, a stale package, a bad checksum or an unsigned payload.

---

## License & Third-Party Notices

- Distributed under the MIT License. See [LICENSE](LICENSE) for details.
- Uses patched components from VIIPER, usbip-win2, and HidHide. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
