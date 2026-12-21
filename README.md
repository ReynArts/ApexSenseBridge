# ApexSenseBridge 1.2.0

**Your Flydigi APEX. Native DualSense features. On Windows.**

ApexSenseBridge brings native PlayStation 5 DualSense input and feedback to
Flydigi **APEX 4, APEX 5 and APEX 6 Pro** controllers through a virtual DualSense.
APEX 4/5 translate adaptive triggers into FORCEADAPT resistance and audio haptics
into grip vibration. APEX 6 Pro uses its four voice-coil actuators for native
haptic audio and translated trigger feedback.

**1.2.0 accepts the new APEX 6 Pro editions** (DeviceType `0x99`, such as the
Zenless Zone Zero edition), **lets the APEX 6 Pro vibrate up to 200 %** behind a
warning, **lowers the input latency**, fixes several APEX 6 Pro problems, and
adds a privacy policy to the installer. See [What's new in 1.2.0](#whats-new-in-120).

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

[Download ApexSenseBridge 1.2.0](https://github.com/ReynArts/ApexSenseBridge/releases/latest) ·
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
- [Dual-bridge mode (experimental)](#dual-bridge-mode-experimental)
- [Touchpad shortcuts](#touchpad-shortcuts)
- [Security and recovery](#security-signing--crash-recovery)
- [Code signing policy](#code-signing-policy)
- [Privacy policy](#privacy-policy)
- [Diagnostics](#diagnostics--cli)
- [Reporting a problem](#reporting-a-problem)
- [Building from source](#building-from-source)
- [License and notices](#license--third-party-notices)

---

## What's New in 1.2.0

1.2.0 follows 1.1.0 by six weeks. These are the changes you will notice; the
[changelog](CHANGELOG.md) has the complete list, with measurements and issue links.

### APEX 6 Pro

- **🆕 New editions accepted.** Controllers that report DeviceType `0x99` (the Zenless Zone Zero edition) were refused with "unsupported APEX 6 DeviceType" and never bridged ([#124](https://github.com/ReynArts/ApexSenseBridge/issues/124), [#125](https://github.com/ReynArts/ApexSenseBridge/issues/125), [#126](https://github.com/ReynArts/ApexSenseBridge/issues/126)). They now take the same path as the other APEX 6 Pro, with their own gyroscope axes. Contributed by Cormor ([#113](https://github.com/ReynArts/ApexSenseBridge/pull/113)); **not checked on a real `0x99` controller by the maintainer**. If your edition is still refused, open an issue with the logs.
- **🔊 Vibration up to 200 %.** The vibration slider goes beyond 100 %, behind a Continue / Cancel warning each time you cross 100 %. See [Controller Feel & Per-Model Settings](#controller-feel--per-model-settings).
- **🐞 Fixes.** RGB sync no longer stops the bridge ([#87](https://github.com/ReynArts/ApexSenseBridge/issues/87)); the motors no longer buzz while the bridge is idle; a bow shot's trigger vibration stops even when the game repeats "off" ([#90](https://github.com/ReynArts/ApexSenseBridge/issues/90)); LT and RT work in the Xbox Full Screen Experience; on firmware 9.0.7.6 a one-trigger effect no longer plays on both triggers.

### All controllers

- **⚡ Lower input latency.** The virtual-controller backend is now VIIPER v0.9.0: a new controller state reaches Windows as soon as the bridge sends it, instead of waiting for the next 1 ms tick.
- **🎚️ Change settings during a game.** Trigger strength, vibration strength, grip mute and the touchpad profile apply at once from the Tray sliders. A first version of an [Xbox Game Bar widget](#3-xbox-game-bar-widget-optional) does the same with the controller alone.
- **🔒 Privacy at install time.** The installer shows the [privacy policy](#privacy-policy) and lets you turn off the anonymous version statistics during setup. The README also has a [code signing policy](#code-signing-policy).
- **🖼️ New logo.**

### Good to know when upgrading

- **Releases are still signed with a self-signed certificate** until the SignPath Foundation certificate is issued. Windows does not trust it, so SmartScreen may warn on first launch; verify the download against `SHA256SUMS.txt`.
- **Not in upstream 1.2.0:** DualSense speaker and microphone routing to a Windows audio device, and free-form touchpad input, are planned (see the [roadmap](ROADMAP.md)). This fork adds speaker and microphone routing, the Trigger Effect Studio, the charging-dock presets/editor and an experimental [dual-bridge mode](#dual-bridge-mode-experimental) (fork-only, not part of upstream 1.2.0); see [Audio Routing](#audio-routing), [Trigger Effect Studio](#trigger-effect-studio-apex-6-pro) and [Charging Dock Presets](#charging-dock-presets-flydigi-charging-dock-2-pro).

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

### Trigger Effect Studio (APEX 6 Pro)

The Tray can record the actual trigger effects a game sends and turn them into
per-game, editable trigger profiles. Open **Студия эффекта триггера** from a
game's **Параметры** page in the game list.

- **Record from the game.** **Записать телеметрию** starts the bridge if needed;
  reproduce the action in the game and stop. Only trigger effects on the
  trigger(s) physically pressed during the recording are listed, with the game
  process, effect ID bytes, type, zone range and strength. The history contains
  only recorded effects; saved triggers live in **Игры и триггеры**.
- **Every recorded type is editable and keeps its type.** Feedback uses a
  vibration band plus up to eight click effects (twelve presets); Weapon is a
  list of shots at trigger positions with strength and character; Bow keeps its
  draw from start to end and release snap; Vibration and Rhythm keep their
  native vibration or pulse train, with editable range, strength level and
  frequency taken from the recording. Moving the start or end by a percent
  shifts the band/range instead of changing the effect's character.
- **Preview faithfully.** **Воспроизвести на контроллере** plays the raw recorded
  bytes while nothing is edited, and the edited custom effect after an edit or
  with a saved profile. Playing stops an active bridge; **Стоп** leaves it off.
- **Timeline, tracks and multi-track playback.** **Редактировать все записанные
  эффекты** opens the recording timeline in order with each effect's checkbox
  and its own timeline track on the right. Check several effects and press
  **Воспроизвести выбранные** to mix them as separate tracks (each keeps its
  type, range, strength and frequency); **Сохранить все изменения** saves
  profiles for every recorded effect of the game.
- **Per-game profiles and import/export.** Profiles are matched by game,
  trigger side, effect mode and raw effect ID (or to both triggers of the game
  with **Применять к обоим триггерам**), and apply after the bridge restarts.
  **Восстановить эффекты триггера** removes the game's profiles and returns the
  original game effects. In **Игры и триггеры**, **Экспорт игры / Экспорт всех**
  save a `.ini` config for the selected game or all games; **Импорт в игру /
  Импорт всех** load such a config into the selected game or into the games
  named in the file (affected games are replaced as a whole).

The engine options behind the studio are `--trigger-log`,
`--trigger-profiles`, `--trigger-game`, `--bytes`, `--trigger-profile` and
`--mix-profiles`.

### APEX 6 Pro

- **💡 Lightbar sync** is now available on the APEX 6 Pro and the onboard profile selector is unlocked.
- **🔌 Active onboard profile on the Flydigi Charging Dock 2 Pro.** A connected CD2 dock (USB `37D7:6001`) shows the active APEX 5 / APEX 6 Pro onboard profile (1–4) as a preset, or the dedicated **«Выкл»** profile when the gamepad is powered off / not connected. Five standard presets draw the digits 1–4 and the Off power symbol; each can be edited (brightness, lit LEDs, per-LED colour), animated with its own frames or an imported GIF/PNG/JPG/BMP, and custom presets can be added and assigned to profiles 1–4 or «Выкл». If no preset is assigned to «Выкл», the dock keeps the last preset shown. A hidden helper updates the preset within about a second while no bridge is running; during a bridge session the engine follows profile changes within a few seconds, including temporary per-game slots, and switches to the Off profile while it waits for a powered-off controller. Turn automatic display off in **Параметры → Зарядная док-станция → Показывать активный профиль на зарядной док-станции** (on by default) or open **Редактор пресетов…** to edit, import animations and preview presets. The dock is driven over its vendor HID interface and can be used while Space Station is open; choosing another dock lighting effect in Space Station replaces the preset until the next profile change, preset save/preview, bridge start or Tray restart. See [Charging dock presets](#charging-dock-presets-flydigi-charging-dock-2-pro).
- **🎯 Weapon snaps that no longer get cut.** Games set and clear a trigger effect about sixteen times a second; a clear used to cut a snap in progress and the trigger position was forgotten, so many presses never crossed the break point. A clear no longer cuts a snap, and the position memory survives a new effect.
- **🧭 Gyroscope and accelerometer.** A bridge session now forwards the motion sensors to the virtual DualSense. The session switches on the controller's raw-data routing when it starts, waits up to 1.5 s for the first motion report and restores the routing when it ends; if no report arrives, it starts without motion and prints a warning. `test-gyro` works on the APEX 6 Pro.
- **🖐️ Touchpad from the sticks (APEX 6 / 6 Pro).** Choose one or several modifier buttons (**LM**, **RM**, **M1–M4**, **FN** quick profile switch, **TURBO**; all are selected by default), hold a selected button and move the left or right stick to drive a virtual DualSense touchpad contact. Pressing the stick (L3/R3) while holding a selected button also presses the touchpad. **По центру** (default) uses one touch point from the middle; **По сторонам** gives the left stick the left half and the right stick the right half (two independent contacts). While the touchpad is active, the same stick is hidden from the game: its axes are centred and L3/R3 are not reported, so the camera does not move and a stick press only clicks the touchpad. Configure in **Параметры → Эксперимент → Тачпад стиками (APEX 6)** or with `--touchpad-stick-mode off|center|split` and `--touchpad-stick-buttons LIST|all|none`. The gamepad test window draws the live contacts and X/Y coordinates and lights up the touchpad artwork itself while it is pressed. Holding a modifier alone does not touch the pad.
- **🔋 Real battery level and charge state** reach the virtual DualSense instead of a fixed 100 %, refreshed every 15 seconds with self-timing safeguards. A controller that reports nothing keeps showing 100 %.
- **🗂️ Onboard profile slots 1–4** (`bridge-triggers --apex-profile`, `test-profile-switch`). The original slot is restored and verified when the session ends, and after a crash by the watchdog. `test-profile-switch` compares the slot checksums before and after and fails if they changed.
- **🎯 Trigger effects translated into vibration by meaning.** The APEX 6 Pro triggers only vibrate, so each DualSense effect becomes a vibration that follows what the effect means instead of a flat buzz: one burst when the trigger crosses the break point for weapon effects, a draw that builds up to a release burst for Bow, smooth transitions between zones for progressive resistance and vibration, and a rhythm for Machine and Galloping. They are tuned by feel, not calibrated against a real DualSense, and they reproduce vibration rather than mechanical resistance.
- **🔫 Twelve weapon presets** (machine gun, rifle, submachine gun, light machine gun, pistol, shotgun, sniper rifle, sword, blade, dagger, axe, club) to try from the Tray trigger test or with `test-trigger --mode <preset>`. `test-trigger` now plays the real native effect and follows your trigger.
- **Cleaner trigger release.** The trigger hum that newer firmware kept playing after a release is stopped ([#74](https://github.com/ReynArts/ApexSenseBridge/issues/74)). When only the triggers are driven, the grip motors stay in the controller's own mode.

### All controllers

- **🎛️ Choose between several APEX controllers.** With two or more APEX controllers or receivers connected, the Tray identifies each one and shows the selected model followed by the number of the others in the top bar, for example "Apex 6 Pro + 1". Click it, or press View on a gamepad outside the Games tab, to pick the controller: the home picture, the settings and the next bridge session follow your choice. The choice is saved, and locked while a session runs. The engine still bridges one controller at a time; bridging two at once (couch co-op) is not supported. Sessions no longer fail outright with several controllers connected ([#70](https://github.com/ReynArts/ApexSenseBridge/issues/70)).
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
- **APEX 6 Pro:** the virtual DualSense now survives a controller power cycle (added in 1.2.0): the bridge reattaches the same controller and the game keeps its virtual DualSense. See [Disconnection Recovery](#disconnection-recovery).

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
- **🛡️ Pre-existing HidHide configuration is taken over safely:** if cloaking is already enabled (for example a manual setup in HidHide Client) or inverse mode is active, the bridge snapshots that configuration, uses its own isolation for the session and restores the original active/inverse state and lists on stop, rollback, watchdog recovery or the next start after a crash or reboot. A manual cloak that hides the physical controller is preserved after the session, so turn cloaking off or unhide the controller in HidHide Client if the physical APEX should work outside bridge sessions.
- **🌐 Space Station web app during a bridge:** WebHID-capable browsers (Firefox, Edge, Chrome, Brave, Opera, Vivaldi, Chromium, LibreWolf, Waterfox, Floorp and standard installs including Yandex Browser) are added to HidHide's temporary whitelist for the session, so the Flydigi Space Station web app still sees the controller while the bridge hides it from games. Refresh the page after starting the bridge; the whitelist is restored on stop. A reboot or logoff with the bridge active now stops the bridge synchronously so HidHide and the temporary APEX profile are restored before Windows shuts down. Details: [Space Station web app cannot see the controller during a bridge](TROUBLESHOOTING.md#space-station-web-app-cannot-see-the-controller-during-a-bridge) and [XInput Code 28 after rebooting with the bridge active](TROUBLESHOOTING.md#xinput-device-shows-a-problem-code-code-28-after-rebooting-with-the-bridge-active).
- **🔌 Charging-dock presets:** the active APEX 5 / APEX 6 Pro onboard profile (1–4) selects a preset on a Flydigi Charging Dock 2 Pro, both outside and inside bridge sessions; when the gamepad is powered off or absent, the fifth **«Выкл»** profile is shown (or the last preset is kept if «Выкл» has none assigned). The five standard presets (digits 1–4 and the Off power symbol) and custom presets are editable (brightness, pixels, per-pixel colours, animation in any preset) in **Параметры → Зарядная док-станция → Редактор пресетов…**; the automatic-display toggle is in the same card.
- **🕹️ Death Stranding 2 Touchpad Remapping:** Dedicated profile mapping `View/Back` to right-touchpad click (Likes, Communication) and `LB + Menu` to left-touchpad click (Photo Mode).
- **🛡️ Guided Disconnection Recovery & Zombie Reaper:** Automatic bridge recovery guidance on controller disconnect or sleep, plus automatic orphan child process termination on startup timeout.
- **🏎️ Built-In libVIIPER v0.9.0 Backend & Kernel USBip 0.9.8.0:** Attestation-signed Microsoft kernel driver with loopback-only communication and measured sub-2 ms report forwarding.

See the [changelog](CHANGELOG.md) for the development history and the
[release checklist](RELEASE_CHECKLIST.md) for packaging and validation requirements.

---

## Supported Controllers

| Controller | Connection Modes | Hardware Verification Status | Special Features |
|---|---|---|---|
| **Flydigi APEX 6 Pro** | 2.4 GHz Dongle / Wired USB | ✅ Verified in Hardware (Standard & PBZ `0x98`), including the 1.1.0 additions | Four voice-coil actuators, native DualSense PCM haptics & companding gain, trigger effects translated into vibration by meaning, 12 weapon presets, gyroscope & accelerometer, battery level, onboard profile slots 1–4 |
| **Flydigi APEX 5** | 2.4 GHz Dongle / Wired USB | ✅ Fully Verified in Hardware & Gameplay | Full FORCEADAPT Trigger Resistance with per-zone & rhythmic emulation, Audio Haptics, 0–200% Grip Rumble Gain, Onboard Profiles 1–4 switching, survives a controller power cycle |
| **Flydigi APEX 4** | 2.4 GHz Dongle / Wired USB (DInput) | ✅ Fully Verified in Hardware & Gameplay | Direct 16-bit Native Gyroscope with 25–400% sensitivity & yaw correction, FORCEADAPT Resistance, 0–200% Grip Rumble Gain, 32-byte/64-byte interface auto-detection |

The APEX 6 Pro recovery path was hardware-tested with the 2.4 GHz receiver left connected on the fork's v1.1.0-based branch.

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
                      └── HidHide isolates every physical Apex HID interface
                          (Space Station M/K macros remain whitelisted)
```

- **Zero In-Game Injection:** No process injection, DLL hijacking, or memory tampering. All translation operates strictly via OS-level HID/controller interfaces and standard Windows APIs.
- **Sub-2 ms Latency:** Measured 0.67–1.54 ms p99 report forwarding on the validated APEX 5 setup at ~800–900 Hz. This measures bridge forwarding, not total input-to-display latency.
- **Fail-Closed Isolation:** If physical controller isolation cannot be guaranteed, the session halts safely to prevent confusing dual-input states.
- **Single-controller handoff:** When the bridge starts in **Force continuous activation** after a game or Steam already opened the physical controller, HidHide hides all of its HID collections and an elevated helper reconnects the controller's USB port. Steam drops the old physical controller cleanly and opens the virtual DualSense as controller 0; the bridge waits for the physical pad to return under isolation before creating the virtual controller, so feedback and vibration start cleanly. When the bridge stops, HidHide is restored first. For a manual bridge the engine leaves the shutdown USB reconnect to the Tray: once the game is foreground and has settled, the Tray runs the elevated `reconnect-physical-controller` helper once so the running game receives a single clean physical-controller arrival. The Tray does not minimize the game. Once the game window is foreground after a manual bridge start, it replays a window-size minimize/restore message pair and briefly pulses focus through an off-screen transparent helper window (the game is held topmost during the pulse so a fullscreen or borderless game does not reveal windows behind it), then returns focus to the game; this rebinds DualSense haptic audio without a visible minimize or window switch. The helper asks for administrator approval at start and once for the Tray's deferred stop reconnect, unless the Tray is already elevated.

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
> **Steam shows two controllers or double inputs?** Steam or the game may have opened the physical controller before the bridge hid it. In **Force continuous activation** the bridge reconnects the physical USB port before creating the virtual DualSense and again when stopping, so a running game switches to the virtual controller and back to the physical pad after a short reconnect. For a manual bridge, vibration is initialized without a visible minimize: once the game is foreground after starting the bridge, the Tray replays a window-size transition and a brief masked focus pulse; after stopping it performs one reconnect when the game returns to the foreground. A fullscreen game stays above other windows during the pulse. Keep Steam Input disabled for the game. If the game still keeps the old Xbox layout, exit Steam completely, start **Force continuous activation**, wait for **Bridge ready**, then reopen Steam. See [Troubleshooting](TROUBLESHOOTING.md#issue-e-steam-shows-both-the-physical-controller-and-the-virtual-dualsense).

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
The home screen features a curated shelf of newly added games with "New" badges
(for titles added within the last 30 days). The diagnostic panel contains the
prepared `.exe` launch tool, which waits for bridge readiness before starting the game.
Its manual session can be stopped from the home toggle or tray.

### Controller Feel & Per-Model Settings

The home page shows session phase, owner (Tray or Playnite), game, controller,
profile and refusal/stop reason. Per-model controller-feel settings live in Tray
preferences: trigger strength (0–200% on APEX 6 Pro, 0–100% on APEX 4/5),
grip vibration strength (0–200%) and audio-haptic threshold (0–95%). They apply
on the next Tray session, except trigger and grip strength, which also apply at
once to a running Tray session; a setting of 100% preserves original strength
and 0% mutes the effect.
On APEX 6 Pro, values above 100% boost trigger and grip vibrations in proportion
to the setting, with a gradual transition near the existing output limits. The
controller tests use the saved global APEX 6 Pro strengths. The perceived
strength varies with the game effect.
Standard rumble is not gated by the audio threshold.
On APEX 4/5, values above 100% amplify existing rumble and audio-derived grip
vibrations, saturating at the existing 255 motor-command limit. Gain does not
restore audio removed by the threshold or alter trigger resistance, timing or
frequency. Start with a modest increase; Space Station's saved motor intensity
still influences the result. Playnite exposes the same grip-strength setting;
without the Tray's per-model profile, the engine still caps an APEX 6 identity
at 100%.
On the APEX 6 Pro the grip slider also reaches 200%, but only after you accept a
warning: each time you move it from 100% or less to above 100%, the Tray asks
you to Continue or Cancel. Above 100% the bridge applies a linear digital gain
to the grip signal and clips it at the protocol's ±127 limit, so high levels add
energy and distortion rather than a cleaner, stronger sensation. Intensities
that are too high can, over time, wear out the motors or reduce the precision of
the vibrations: start with a modest increase and stop if the grips get hot or
noisy. The vibration gain applies to the grip signal only; it does not change
trigger strength. The Game Bar widget uses the same trigger and vibration ranges
as the Tray; the Continue / Cancel warning is shown in the Tray.
Connect a single supported controller and wait for its verified identity before
editing hardware settings. Controls lock on disconnect, failed identification
or ambiguous detection. APEX 4, APEX 5 and APEX 6 profiles are saved separately
in the settings file; the engine selects the matching profile after
verifying the actual hardware, not from the last model displayed in the UI.
Gyro tuning is APEX 4-only (25–400% sensitivity and separate yaw correction);
for APEX 4 gyro to work, the gyro must be enabled in the active Flydigi Space
Station profile (Gyro tab). The RGB lightbar sync is available on the APEX 5 and
the APEX 6 Pro (off by default): it writes the game color at the brightness set
by the "Lightbar brightness" slider (0–100%, default 100%). The Space Station
brightness is still read and reported for diagnostics, but it no longer caps the
slider; previously a dimmed profile (for example 28% on the APEX 5) made the
synced color look almost unlit at a 100% slider. The APEX 6 Pro keeps what is
written to its lighting setting after a power cycle, so the bridge first saves
your Space Station lighting in
`%LOCALAPPDATA%\ApexSenseBridge\apex6_led_backup.bin`, coalesces color changes
with a short 50 ms gap and caps writes at 300 per session. The stored Apex 6
write uses 60 ms spacing between its begin/chunk/commit frames instead of the
conservative 220 ms used for profile/RAM reads, so a color update takes roughly
0.3–0.5 s instead of about a second. The summary reports
`lightbar_last_write_ms` / `lightbar_max_write_ms`. It restores your lighting
when the session ends,
and restores it at the next start if a session was killed. The APEX 6 haptic
threshold is fixed at 0. General Tray preferences remain editable without a
controller. Existing strength/rumble preferences migrate without being reset;
subsequent edits affect only the selected model. Playnite keeps its independent
settings.

### Audio Routing

Tray preferences include an **Audio routing** card for the virtual DualSense
audio endpoints:

- **Speaker audio routing** captures the virtual DualSense speaker with Windows
  WASAPI loopback and plays it on a selected playback device (or the Windows
  default at session start). Gain runs from 0 to 2x; 0 mutes the route. The game
  must send audio to the DualSense speaker/headphone endpoint for this route to
  carry sound; the normal game output device is not redirected.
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

### Gamepad Diagnostics: Bridge Mode and Audio Tests

**Тест геймпада…** opens the controller diagnostic window (**Триггеры**,
**Вибрация**, **RGB**, **6 осей**, **Задержка**, **Маппинг**, **Звук**).
Previously the whole window refused to work while the Tray bridge was running.
Now it works in the background too:

- **Live preview, triggers, vibration, RGB, 6-axis motion and reset work in
  bridge mode.** The window reads the virtual DualSense HID input reports and
  sends ordinary DualSense feedback reports to it. The running bridge translates
  them exactly as it translates a game's feedback, so the test exercises the
  real bridge path. Trigger tests use the same base DualSense effects as the
  direct test; in bridge mode weapon presets use the standard DualSense
  translation (train presets → vibration, other presets → weapon effect). RGB
  tests return to the standard PlayStation blue afterwards, like **Сброс**.
  The experimental dual-bridge mode has two virtual DualSense devices; the
  diagnostic window follows the first one.
  If the bridge is stopped and started while this window is open, the HID
  reader is replaced in the background, opens the new virtual controller and
  the tests resume automatically.
- **Latency tests need the bridge stopped.** They start their own bridge or
  call XInput directly, so in an active bridge session the window explains that
  launch-latency measurement is unavailable while the other tests keep working.
- **Звук → Вывод звука.** With an active bridge and **Speaker audio routing**
  enabled, **Проиграть тестовый сигнал** sends a short stereo chime (left, then
  right, then both channels) into the virtual DualSense speaker. If you hear it
  on the selected playback device, virtual speaker → bridge → output works.
  Without a bridge, or with speaker routing disabled in settings, the same
  button plays the chime directly on the selected Windows playback device.
- **Звук → Микрофон.** With an active bridge and **Microphone routing**
  enabled, **Проверить микрофон (4 с)** captures the virtual DualSense
  microphone while displaying a live level meter and peak dBFS. This tests the
  whole physical microphone → bridge → virtual DualSense microphone chain. Speak
  during the test: a peak below about −54 dBFS is reported as no signal. Without
  a bridge or with microphone routing disabled, the selected Windows microphone
  is captured directly. Both paths use the same selected endpoints as the audio
  routing settings.
- **Disconnected selections are reported.** If the saved playback or recording
  device is missing, the card says **выбранное устройство не найдено** and the
  tone test explains that routing is waiting for it. Reconnect it or choose an
  available device in **Параметры → Аудио**; routing changes take effect on the
  next bridge start.
- The engine commands behind the audio tab are
  `ApexSenseBridge.exe audio-test-tone [--virtual] [--device <id>] [--seconds 1..10] [--json]`
  and `audio-test-mic [--virtual] [--device <id>] [--seconds 1..15] [--json]`.
  `--virtual` targets the virtual DualSense speaker or microphone (which
  exercises audio routing); without it the selected/default Windows endpoint is
  tested directly.

<a id="charging-dock-profile-digit-flydigi-charging-dock-2-pro"></a>

### Charging Dock Presets (Flydigi Charging Dock 2 Pro)

With a Flydigi Charging Dock 2 Pro connected (USB `37D7:6001`), the dock's 162
LEDs show a preset for the active APEX 5 / APEX 6 Pro onboard profile
(profile 1–4), or the dedicated **«Выкл»** profile when the gamepad is powered
off / not connected. Five standard presets show the profile digits 1–4 as
large cyan-to-blue digits on a dark background and **Выкл** as an amber-to-red
power symbol; each standard preset can be edited (brightness, which LEDs are
lit and each LED's colour), animated with its own frames or a loaded
GIF/image, and custom presets can be added, duplicated, renamed and assigned
to a profile.

Open **Параметры → Зарядная док-станция → Редактор пресетов…**. The card is
visible for APEX 5 / APEX 6 Pro and the editor can be opened even when automatic
display is turned off. In the editor:

- **Пресеты:** the first five are standard (digits 1–4 and «Выкл») and cannot
  be deleted; **Добавить**,
  **Дублировать** and **Удалить** manage custom presets (up to 64 in total).
  **Сбросить** restores a standard digit or the Off power symbol, or clears a
  custom preset to one empty frame; **Название** renames the selected preset.
- **Показывать для профиля:** assign the selected preset to onboard profile
  1–4, to the **«Выкл»** profile (shown when the gamepad is off or absent), or
  leave it unassigned. The active profile selects exactly one preset; assigning
  a preset to a profile replaces the previous preset there, and one preset can
  be assigned to several profiles. Standard presets are mapped to profiles
  1–4 and «Выкл» by default. An onboard profile with no assigned preset leaves
  the dock dark. For **«Выкл»**, if no preset is assigned (or the active
  profile cannot be read), the dock keeps the last preset it was showing
  instead of going dark. If an unassigned standard preset receives an imported
  animation and its own profile is free, it is assigned to that profile
  automatically; an existing custom assignment is never replaced.
- **Пиксели:** the 162-LED triangle is paintable. Left click/drag paints the
  selected brush colour, right click/drag erases; each LED stores its own RGB
  colour. The brush has a 24-colour palette and **RGB sliders + editable R/G/B
  fields (0–255)** — visible sRGB colour, no HEX field; the palette red is pure
  `#FF0000`. The dock drives its LEDs from linear values, so the editor converts
  the visible sRGB colour into linear drive bytes when painting and converts
  the stored bytes back to sRGB for the preview; a raw `255,31,31` (`#FF1F1F`)
  looks pink on the dock and is therefore shown pink in the preview, while
  pure red `#FF0000` stays red. Existing frames painted with the old raw
  colours are shown as the dock renders them; **Заменить цвет** can recolour
  them in one step.
  **Заполнить кадр**, **Очистить кадр**, the digit buttons (`1`–`4`) and the
  **Выкл** power-symbol button speed up editing. **Заменить цвет** switches the
  matrix into colour-replacement mode:
  click an LED to select its whole colour group (within the **Допуск цвета**
  tolerance; right click removes the group), add more groups with further
  clicks, or use **Все цветные** to select every lit LED in the current frame.
  **Заменить на цвет кисти** turns all selected LEDs into the current brush
  colour without repainting them one by one; **Снять выделение** clears the
  selection. Selected LEDs are outlined in amber.
- **Яркость:** per-preset physical brightness 1–100 % (default 100 %); the
  dock's protocol brightness byte tops out at 60, which is the physical
  maximum. The editor maps 100 % ↔ 60 and stores the byte; the canvas applies
  the same linear-light dimming as the dock and shows the result in sRGB, so
  100 % is full brightness and 60 % looks like 60 % of the dock's maximum.
  Changing the brightness slider immediately redraws the preview. The note
  under the matrix explains this; the brush swatch/RGB fields show the visible
  colour you are painting, not the dimmed preview.
- **Инструменты рисования:** below the palette choose **Кисть**, **Линия**,
  **Прямоуг.** or **Овал**. **Толщина** (1–5) sets the brush size and line
  thickness and expands rectangles/ovals; shapes are filled with the visible
  brush colour, and right-drag draws the shape in black (erases). **↶** /
  **↷** (or **Ctrl+Z** / **Ctrl+Y** outside text fields) undo and redo up to
  40 actions: brush strokes, fill/clear, digit insertion, colour replacement,
  shape drawing, frame add/delete, GIF import and reset;
  the frame, brightness and delay are restored too. Colour groups and selection
  obey the same undo history.
- **Анимация:** every preset, including the five standard ones, can hold up to
  48 frames. The animation card has clearly visible **Загрузить анимацию…**,
  **Добавить кадр**, **Удалить кадр** and **Проиграть** buttons, plus the frame
  delay slider (20–1000 ms, default 100 ms). **Добавить кадр** adds a **copy of
  the current frame** (so you can tweak it into the next animation frame);
  delete frames, paint each one, and preview in the editor with **Проиграть**;
  the dock loops all frames while the preset is shown. **Показывать предыдущий
  кадр** (English UI: **Onion Skin**) shows the previous frame as a dim ghost
  in the LEDs that are off in the current frame — helpful when drawing the
  next frame. A standard preset can be animated directly and **Сбросить** still
  restores its default digit.
- **Загрузить анимацию…** imports an animated **GIF** (or a still
  **PNG/JPG/JPEG/BMP**) into the selected preset. Each frame is fitted
  (cover, centred) into the 162-LED triangle and sampled per LED; transparent
  or near-black pixels leave the LED off. GIF frame delays are read (constant
  delays map directly; varying delays are averaged) and rounded to the dock's
  20 ms grid; the imported preset gets brightness 100 %
  (adjustable afterwards). A GIF longer than the 48-frame dock limit is
  shortened while keeping its total loop duration (for example, 60 frames ×
  40 ms becomes 40 frames × 60 ms), and the status line reports the result.
  After loading, the **Положение GIF** row appears under the frame toolbar:
  **Перемещать GIF** toggles drag mode on the LED matrix (left-drag moves the
  picture), X/Y sliders shift it by up to ±100 % of its size, **Масштаб**
  zooms 50–300 %, and **Центр** restores the centred cover fit. The source
  path and placement are saved with the preset, so reopening the editor
  reloads the GIF with the same position; if the source file has moved, the
  saved frames are shown and the position controls are unavailable. Painting
  a pixel, filling/clearing a frame, inserting a digit or adding/deleting a
  frame returns the preset to manual LED editing (the GIF source link is
  dropped).
  This is the quickest way to give profile 1–4 its own Space Station-style
  animation: select its preset (1–4) and import the GIF; for a custom preset,
  assign it to the profile slot afterwards.
- **Показать на доке** saves and uploads the selected preset immediately
  (including its animation); **Сохранить** writes the presets; **Закрыть**
  returns to the active profile's assigned preset. The editor pauses the dock
  helper while open and restores the active slot's preset when it closes.
  While the **wireless controller is charging** on the dock (and Space Station's
  **Дисплей батареи / Battery display** is enabled), the automatic dock sync
  pauses its uploads and does not touch the dock, so the dock's own charging
  animation plays without a profile digit flashing over it. When charging ends,
  the active profile's preset is shown again automatically. An explicit
  **Показать на доке** still uploads on demand.
- **Экспорт профиля…** saves the selected preset (whatever it is assigned to)
  to a shareable file, by default `<name>.asbdockpreset` (JSON). The file
  contains the preset name, the first assigned profile (1–4, 5 for «Выкл», or
  0 if unassigned),
  brightness, frame delay and all rendered LED frames (base64, 486 bytes each);
  the local GIF source path/position is not included. **Импорт профиля…**
  reads such a file (or a compatible `.json`) and adds it as a **new custom
  preset** — existing presets are never overwritten. If the file carries a
  profile 1–4 or «Выкл» (5), a question offers to assign the imported preset
  to that profile (the previous preset of that profile stays in the list but
  stops being shown on the dock); choose **No** to import it unassigned and
  assign it manually. A name clash gets an `(импорт)` suffix. Imported presets
  contain
  rendered frames only, so the GIF position row is available for them only
  after reloading the original GIF file.

Presets live in `%LOCALAPPDATA%\ApexSenseBridge\dock_presets.bin` (shared with
the helper and engine, written by the Tray editor). If the file is missing or
malformed, the helper and engine fall back to the five built-in presets. Old
version-1 files with four standard presets are migrated automatically: the
«Выкл» preset is inserted after digit 4, existing custom presets keep their
mapping, and the new «Выкл» profile is mapped to the inserted preset. The
setting **Параметры → Зарядная док-станция → Показывать активный профиль на
зарядной док-станции** is enabled by default, saved in `tray_settings.json` and
hidden when the detected controller has no profile slots (APEX 4 or no
controller); it controls automatic display for the active profile. Turning it
off stops the helper and the in-bridge updates, while **Показать на доке** in
the editor still works. No setup is needed beyond a working dock and
controller; the helper and bridge upload custom lighting frames (with optional
animation) over the dock's vendor HID interface and do not require Space
Station or the Flydigi service to be closed.

Outside a bridge session, a hidden `ApexSenseBridge.exe dock-profile-sync`
helper started by the Tray polls the active profile about once a second and
updates the preset. **On APEX 5, while the Flydigi Space Station 4 desktop app is
running**, the helper does not query the controller periodically, because Space
Station's service reflects every `0xA1` profile-status reply in its UI and the
page keeps showing its loading spinner. Instead it watches
`C:\Program Files\Flydigi Space Station\Logs\service_log_*.txt` for
`ApplyOnboardConfig` entries and takes the applied `cfgId` as the profile slot; an
apply without `cfgId` or the initial helper start triggers one read, and a
10 s fallback read is used only when the log cannot be found. With the web
Space Station in a browser, or when profiles are switched on the controller
itself, the normal 1 s polling applies. On **APEX 6 Pro** the helper keeps the
normal 1 s polling even when Space Station 4 is open: APEX 6 profile replies do
not make the service refresh the page (measured 0 % spinner) and its slot
switches are not written to the `ApplyOnboardConfig` log. This keeps the Space
Station desktop page stable on APEX 5 while still following profile changes
made in it (hardware profile switches with the APEX 5 desktop app open update
when the app closes or the helper is restarted).

During a bridge session the helper releases the controller and the engine
polls the active profile every 4 s, including a temporary per-game APEX slot
and the restored slot at the end. The helper also pauses briefly while Tray
runs an identity probe, while the preset editor is open, or while another
diagnostic command uses the controller, so those commands keep working. A dock
that is unplugged and replugged gets the active preset again when it returns;
editing and saving presets redraws the active slot's preset within about a
second (outside a bridge) or within about four seconds (during a bridge).

When the controller is powered off, out of range, or not connected, both the
helper and the bridge sync show the preset assigned to **«Выкл»** instead of
the last onboard profile. During a bridge, the switch happens while the engine
is waiting for the physical controller to return (within a few seconds); when
the controller reconnects, the active profile's preset is shown again. If the
«Выкл» profile has no preset assigned, the last preset stays on the dock.

If you choose another lighting effect or custom material for the dock in
Flydigi Space Station, Space Station replaces the preset; the next profile
change, preset save/preview, bridge start or Tray restart brings the preset
back. Toggle the setting off and on to redraw the active preset immediately.
The helper writes
`%LOCALAPPDATA%\ApexSenseBridge\logs\dock_profile.log` (`Space Station desktop
detected; watching its service log...` confirms the event-driven mode);
engine-side updates also appear in `tray_bridge.log` as `dock_profile:
bridge: ...`. The CLI command `ApexSenseBridge.exe dock-show-preset <1..N>`
uploads one stored preset (used by **Показать на доке**).

<a id="dual-bridge-mode-experimental"></a>

### Dual-Bridge Mode (Experimental)

This fork can bridge **two connected APEX controllers at once**. Each bridged
controller gets its own virtual DualSense, so Windows and games see two
PlayStation controllers (for example for local multiplayer or a two-player
setup). This is an experimental fork-only path: it is not part of upstream
1.2.0; the fork publishes it in the `v1.2.0-11` pre-release, and it does not
have the normal recovery and long-session guarantees. Dual mode is **on by default in
this experimental build**; turn the toggle off to return to a single bridge.

**How to start two bridges**

1. Connect **two supported APEX controllers** (for example an APEX 5 and an
   APEX 6 Pro) over USB or their 2.4 GHz receivers. The mode accepts one or two
   controllers: with **one** connected controller it falls back to a single
   bridge, and with **more than two** the engine refuses to start (unplug the
   extra controller(s) or turn the mode off).
   Any supported pair works: **APEX 5 + APEX 5**, **APEX 6 Pro + APEX 6 Pro**,
   or **APEX 5 + APEX 6 Pro**. When both controllers have the same USB identity,
   the two virtual DualSenses get distinct serial/MACs derived from their HID
   instance paths (identical models rarely expose a HID serial number), and
   each child uses its own mapped HID/vendor trigger input because XInput slot
   matching is ambiguous for identical models. On an APEX 6 Pro pair the log
   therefore shows `apex6-hid+vendor-triggers+vendor-imu` and a warning that
   XInput triggers are unavailable (`LT/RT come from the mapped HID and vendor
   streams`); on an APEX 5 pair triggers come from the mapped HID and the
   independent vendor stream. Steam names for identical models are tied to the
   HID instance path, so moving one pad to a different port can reset its name;
   the mixed APEX 5 + APEX 6 Pro pair keeps the model-based stable identity.
2. Check the toggle: it is on by default in this experimental build. It lives
   in **Settings → Experiment → Dual bridge (experimental)**
   (*Настройки → Эксперимент → Два моста (эксперимент)*) and on the Home page as
   the **Dual bridge (experimental)** (*Два моста (эксперимент)*) tile next to
   the manual bridge tile; turn it off to return to a single bridge.
   - The Settings toggle changes the mode for the next session only.
   - Clicking the Home tile turns dual mode on and immediately starts a forced
     manual dual session, or restarts a running forced manual session so it
     runs dual. Clicking it again turns dual mode off and stops a forced manual
     session; an automatic game session that is already running is left alone.
3. While dual mode is on, any manual bridge start (the **Force continuous
   activation** tile, the Home dual tile, or `--force-always-on`) and any
   automatic game launch start both controllers through the engine command
   `bridge-dual`. The normal `bridge-triggers` path is used again as soon as
   the toggle is off.

`bridge-dual` accepts the same options as `bridge-triggers` except the
positional device index, which the supervisor chooses itself. The Tray passes
its normal option set, including all per-model calibration profiles; each
child selects the profile matching its own verified controller. The Tray log
`tray_bridge.log` records `Starting dual bridge: ...`; the engine logs
`[C0 ...]` / `[C1 ...]` child output and `Dual bridge ready: ...` when the
controllers are bridged. Because the children start one after the other, the
Tray adds 30 seconds to the startup timeout in dual mode.

**What to expect**

- With two controllers, Windows and the game see **two separate virtual
  DualSense controllers** (check `joy.cpl`). The Tray status shows the combined
  model names (for example `Apex 5 + Apex 6 Pro`).
- Each virtual DualSense gets its **own pairing MAC and serial number**, so
  Steam no longer treats the second pad as a duplicate serial and merges it
  into the first. Start the dual bridge **before** Steam (or restart Steam once
  the bridge reports ready): if Steam was already open with the physical
  controllers, it may keep those old entries beside the two virtual DualSense
  controllers until Steam restarts.
  The identity is **stable per physical controller** (serial when exposed,
  otherwise model/USB ID), so names and per-controller settings saved in Steam
  survive bridge restarts and reconnects.
- **One game, one rumble source.** Many games (for example Fortnite) accept
  input from both controllers but send rumble only to the first one. In a
  two-controller session the first child publishes the rumble it receives, and
  the second child mirrors it whenever its own virtual DualSense received no
  rumble. Both physical controllers therefore vibrate in single-player games
  where the game rumbles only controller 1. Mirrored values are never
  published back, so the two children cannot echo each other. In a local
  two-player game, if player 2's controller receives no rumble of its own, it
  also mirrors player 1's rumble; pass `--no-rumble-mirror` to `bridge-dual`
  to disable mirroring. The Tray exposes the same switch as **Mirror rumble to
  both controllers (dual)** (*Зеркальная вибрация (dual)*) in **Settings →
  Experiment**, on by default and passed as `--no-rumble-mirror` when off.
- With one controller, you get one virtual DualSense as in single-bridge mode.
  The single-controller fallback keeps audio routing, dock sync, APEX profile
  switching, RGB lightbar sync and trigger trace logging; physical reconnect
  and live tuning stay unavailable in `bridge-dual`.
- Startup takes longer than a single bridge because the second child starts
  only after the first one is ready.
- If only one controller is visible at bridge start, the supervisor waits up to
  8 seconds for the second one to finish re-enumerating (for example after a
  power cycle or a dongle reconnect) before falling back to a single bridge.
  If the second pad is still off after that window, restart the bridge once
  both controllers are on.
- Some games only use the first controller or only support one local player.
  In that case turn dual mode off and use the controller badge in the top bar
  to choose the controller you want.

**Experimental limitations**

Physical controller reconnect/reattach around bridge start/stop
(`--release-physical-controller`, `--defer-physical-controller-stop`) is
disabled for every `bridge-dual` session, including the single-controller
fallback. Live controller-feel tuning is also unavailable in `bridge-dual`:
Tray sliders are saved and apply to the next session.

When two controllers are bridged, the engine strips options that two children
cannot share safely. The following are **disabled** in that mode:

- Speaker and microphone audio routing.
- Flydigi Charging Dock 2 Pro profile sync and presets.
- APEX onboard profile switching (`--apex-profile`); the controller's current
  onboard profile is used as-is, and the per-game APEX profile slot is ignored.
- The trigger-effect trace log.

RGB lightbar sync is still active per model: the Tray passes each model's
calibration (including its Lightbar sync setting) to both children, and each
controller synchronises its own LEDs. Only the global `--sync-lightbar` CLI
flag is stripped in two-controller mode.

Flydigi **X-Haptics** (`xHaptics Engine.exe`) competes with the bridge for the
APEX 6 Pro voice coils, and the engine logs a warning when it is running. Close
X-Haptics (or Space Station) before a dual session. If a controller keeps
vibrating after a session, stop the bridge, close X-Haptics/Space Station, run
`ApexSenseBridge.exe clear 1` (APEX 6 Pro; `0` for APEX 5) and, if needed,
switch the controller off and on again. See
[Dual-bridge mode troubleshooting](TROUBLESHOOTING.md#dual-bridge-mode-experimental-both-controllers-or-only-one).
`clear` also sends zero XInput rumble to all four XInput slots, and a new
`bridge-dual` session clears latched Apex 6 voice-coil state before enabling
haptics. Steam's own "send vibration test" for the APEX 6 Pro is the known
trigger for a stuck coil in the experimental dual path: stop the bridge, close
Steam/X-Haptics, run `clear 1`, and power-cycle the controller if it keeps
vibrating.

Steam's controller page **Identify / "Send signal"** button is unreliable for
these virtual DualSense controllers: Steam does not send a rumble report for it,
so nothing vibrates even though the bridge and web DualSense testers work. Test
vibration in a game (or on the website); "Vibration in game" must be on in
Steam. The Apex 5's own vibration strength is whatever the Tray calibration
says (for example 20% by default in some setups); raise it in the Tray's APEX 5
settings if it feels much weaker than the Apex 6 Pro.

There is no per-controller watchdog and no Tray mid-session recovery for a
`bridge-dual` session. When two controllers are bridged, in-session reattach is
disabled too: if one controller is switched off, unplugged or falls asleep, its
child exits, the supervisor stops the other bridge and the session ends; the
virtual DualSense controllers disappear. Stop and restart the bridge (and the
game, if it cannot reacquire a controller) to try again. With the
single-controller fallback, the normal single-bridge reconnect/reattach
behavior applies. If a dual session was killed, the next `bridge-dual`
start recovers the stale dual-isolation snapshot, and
`ApexSenseBridge.exe bridge-dual --restore` can restore controller visibility
manually; the installer/updater recovery command
`restore-controller-visibility` also checks the dual snapshot.

**Going back to a single bridge**

Turn **Dual bridge (experimental)** off in **Settings → Experiment**, or click
the Home tile (which also stops a forced manual dual session). Stop a running
manual dual session if one is active. The next session uses the normal
single-bridge path with the controller chosen by the controller badge. An
automatic game session that was already running in dual mode continues until
the game exits.

See [Dual-bridge mode troubleshooting](TROUBLESHOOTING.md#dual-bridge-mode-experimental-both-controllers-or-only-one)
for what to try if only one controller is bridged or the second virtual
DualSense is missing.

### Disconnection Recovery

**Switching the controller off and on.** On an APEX 4, APEX 5 or APEX 6 Pro, turning the
controller off, letting it fall asleep or unplugging it during a session does
not end the session. The virtual DualSense stays connected with neutral input,
so the game never sees a controller disappear, does not need to be restarted
and does not change its button prompts. The bridge waits up to 10 minutes (the
`--reattach-seconds` option of `bridge-triggers`; `0` turns it off) for the same
controller, then re-checks it, hides it again if Windows gave it new device
identifiers (another USB port, cable instead of receiver), restores the profile
and input routing the session needs. On APEX 4/5, it replays the game's last
trigger effect and RGB colour. On the APEX 6 Pro, it verifies the returning
model and input stream, then restarts the voice-coil output with the current
trigger positions. Only fresh trigger and vibration effects are delivered. The Tray shows
"Waiting for controller" meanwhile. If the controller does not return in time,
or is lost more than six times within 10 minutes, the bridge
stops as before and the voluntary recovery below applies.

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
(produced by Space Station itself, which must then be running).
ApexSenseBridge keeps the verified mapping service authorized through HidHide
during an active session. A game, emulator or PC port that reads only the
DualSense ignores keyboard/mouse mappings, so use a gamepad-button mapping
there. A step-by-step check is in
[Troubleshooting](TROUBLESHOOTING.md#rear-buttons-m1m4-do-nothing-in-an-emulator-or-pc-port).

### Touchpad from the Sticks (APEX 6 / 6 Pro)

The APEX 6 raw operator report carries the six expansion buttons and the
**FN** / **TURBO** keys, which the ordinary mapped HID collection does not
expose separately. ApexSenseBridge can use them as a temporary touchpad:

- Hold a selected button and move the left or right stick. A contact starts at
  its anchor when the stick leaves the deadzone, follows the stick across the
  panel, and lifts when the stick returns to centre or the button is released.
  Holding the button without moving a stick does not produce a touch — so
  ordinary profile switching or TURBO usage does not tap the touchpad.
- **Кнопки активации:** in the same settings card, choose **one or several**
  buttons from **LM, RM, M1, M2, M3, M4, FN, TURBO** with the toggle chips.
  All eight are selected by default; at least one stays selected while the
  mode is not **Выкл**. Click a chip again to exclude that button. The
  equivalent CLI option is
  `--touchpad-stick-buttons M1,M2,M3,M4,LM,RM,FN,TURBO` (any subset, or
  `all` / `none`); the selection is passed to both children in `bridge-dual`.
- **Нажатие тачпада:** while holding a selected button, press a stick
  (**L3** or **R3**). The virtual DualSense receives a touchpad click
  (`TouchpadClick`) for as long as the stick is pressed. If the stick is
  centred, a contact is placed at the anchor (centre; in **По сторонам** L3
  belongs to the left contact and R3 to the right); if the stick is already
  deflected, the click happens at the current contact. While the modifier is
  held, the normal L3/R3 press is not reported to the game (see below). Without
  a held modifier, pressing a stick never clicks the touchpad.
- **Без конфликта со стиком:** while a selected button is held and the mode is
  not **Выкл**, the same sticks belong to the touchpad, so the game receives
  **centred stick axes** (`lx/ly/rx/ry = 128`) and **no L3/R3**. Moving the
  stick drives the touchpad without turning the camera, and pressing it clicks
  the touchpad without triggering a normal stick click. Other buttons (face,
  shoulders, d-pad, etc.) are still reported normally. Release the modifier —
  the raw stick axes and L3/R3 return immediately; without a held modifier they
  behave as usual. The stick visualisation in **Тест геймпада** shows the
  game-facing view, so the stick pads stay centred while you drive the
  touchpad.
- **Режим:** **Параметры → Эксперимент → Тачпад стиками (APEX 6)** cycles
  through **По центру → По сторонам → Выкл** (saved in `tray_settings.json`,
  applied at the next bridge start). The equivalent CLI option is
  `--touchpad-stick-mode off|center|split`; it works per controller with
  `bridge-dual` too.
  - **По центру** (default): one touch point that starts in the middle and can
    travel across the whole pad; the stronger of the left/right sticks drives
    it.
  - **По сторонам**: two independent points. The left stick starts at the left
    side and stays in the left half; the right stick starts at the right side
    and stays in the right half. Either stick can be used alone (then only that
    contact is active); using both gives a two-finger touch.
  - **Выкл**: the extra buttons no longer affect the touchpad.
- **Визуальная проверка:** open **Тест геймпада** while the bridge is active.
  The live DualSense view draws a warm dot for touch 1 and a cyan dot for touch
  2 on the touchpad artwork, and shows the same X/Y coordinates (0–1920 ×
  0–943) in the line below the controller. Hold a modifier and move a stick:
  the dot should start at its anchor (center or side), follow the stick and
  disappear on release. No dot means the game receives no touchpad contact.
  Pressing L3/R3 while holding a modifier lights up the touchpad artwork itself
  (the panel's blue glow) and adds **«нажатие тачпада»** to the readout line;
  releasing it turns the highlight off. At rest the touchpad stays plain.
- Only APEX 6 / 6 Pro has this raw expansion-button stream; APEX 4 and APEX 5
  keep their existing inputs and touchpad gesture profiles. A per-game
  **touchpad gesture profile** still works independently; while a stick
  contact is active, its touch fields take precedence for that frame.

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
| The Tray starts, and Playnite starts with the extension | The project's relay (`asb-reports.reynarts.workers.dev`), then GitHub if the relay does not answer | The component and its version (for example `tray/1.2.0`) and a random installation ID generated on first use, never derived from your hardware or account | **Settings** > **Anonymous version statistics** in the Tray, or the matching checkbox in the Playnite extension settings. The ID is then deleted and the check asks GitHub directly. |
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
- Go 1.27.2 on `PATH` for the VIIPER sidecar
- Inno Setup 6 (for packaging)

```powershell
# 1. Build native engine and tests
.\scripts\build-windows.ps1
ctest --test-dir .\build-win -C Release --output-on-failure

# 2. Build both VIIPER backends and package the release
.\scripts\build-viiper-windows.ps1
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
