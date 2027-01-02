# ApexSenseBridge 1.3.0

**Your Flydigi APEX. Native DualSense features. On Windows.**

ApexSenseBridge brings native PlayStation 5 DualSense input and feedback to
Flydigi **APEX 4, APEX 5 and APEX 6 Pro** controllers through a virtual DualSense.
Adaptive triggers become FORCEADAPT resistance on the APEX 4 and APEX 5, and vibration on
the APEX 6 Pro, whose four voice-coil actuators also play the game's native haptics.

> [!NOTE]
> **1.3.0 is in public testing (1.3.0-beta.2).** Many of its changes have not been checked
> with a real controller or in a game yet. The stable version is 1.2.2.

[Download ApexSenseBridge 1.2.2 (stable)](https://github.com/ReynArts/ApexSenseBridge/releases/latest) ·
[1.3.0 test versions](https://github.com/ReynArts/ApexSenseBridge/releases) ·
[Troubleshooting](TROUBLESHOOTING.md) · [Changelog](CHANGELOG.md) ·
[Roadmap](ROADMAP.md)

[![License](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![Platform](https://img.shields.io/badge/platform-Windows%2010%20%7C%2011%20x64-lightgrey.svg)](#installation)
[![Release](https://img.shields.io/github/v/release/ReynArts/ApexSenseBridge?color=brightgreen)](https://github.com/ReynArts/ApexSenseBridge/releases/latest)
[![Downloads](https://img.shields.io/github/downloads/ReynArts/ApexSenseBridge/total?label=downloads&color=blue)](https://github.com/ReynArts/ApexSenseBridge/releases)
[![Authenticode](https://img.shields.io/badge/code%20signing-Authenticode-blueviolet.svg)](#security-and-recovery)

<img width="500" alt="screen ASB 1 0" src="https://github.com/user-attachments/assets/c47eba4c-e718-4890-9947-4afcca206aa8" />

---

## Contents

- [Supported controllers](#supported-controllers)
- [What's new in 1.3.0](#whats-new-in-130)
- [Installation](#installation)
- [First session](#first-session)
- [Documentation](#documentation)
- [Game compatibility](#game-compatibility)
- [How it works](#how-it-works)
- [Reporting a problem](#reporting-a-problem)
- [Security and recovery](#security-and-recovery)
- [Code signing policy](#code-signing-policy)
- [Privacy policy](#privacy-policy)
- [License and notices](#license-and-notices)

---

## Supported Controllers

All three work by USB cable or with their 2.4 GHz receiver. The APEX 4 must be in **DInput mode**.

| | APEX 4 | APEX 5 | APEX 6 Pro |
|---|---|---|---|
| Adaptive triggers | Resistance | Resistance, with per-zone forces and rhythms | Vibration that follows the effect |
| Haptics | Grip vibration | Grip vibration | Native voice-coil haptics, up to 2 kHz |
| Haptics from the game's sound (Resonance) | — | — | Experimental |
| Gyro aiming | Yes, with sensitivity settings | Yes | Yes |
| Onboard slots 1–4 per game | — | Yes | Yes |
| Lightbar sync | — | Yes | Yes |
| Battery level in the Tray | — | Yes | Yes |
| Touchpad with a stick | — | Yes, not yet checked | Yes |

> [!WARNING]
> **On the APEX 6 Pro, 2 kHz haptics are on by default and have not been tested over the long
> term.** The stability of the controller hardware in long sessions is not validated. See
> [what was checked and how to turn it off](docs/APEX6_HAPTICS.md#2-khz-grip-haptics).

---

## What's New in 1.3.0

In public testing. The [changelog](CHANGELOG.md) has the complete list and says what is not checked yet.

- **Resonance (APEX 6 Pro, experimental):** haptics made from the sound of games that have none. See [Resonance](docs/SETTINGS.md#resonance-sound-haptics-apex-6-pro-experimental).
- **Two APEX controllers at the same time**, each with its own virtual DualSense. **Not yet checked with two controllers.**
- **Virtual Xbox controller** for a game that you added. **Not yet checked in a game.**
- **Add a game missing from the list**, and settings per game under continuous activation.
- **Start with Windows, activate at launch and wait for the controller**, from the Tray settings.
- **Battery level in the Tray** (APEX 5 and APEX 6 Pro).
- **Speaker, microphone and touchpad tests** in Controller Diagnostics.
- **Touchpad with a stick on the APEX 5.** **Not yet checked with an APEX 5.**

Earlier versions: [1.2.1](RELEASE_NOTES_1.2.1.md) · [1.2.0](RELEASE_NOTES_1.2.0.md) ·
[1.1.0](RELEASE_NOTES_1.1.0.md) · [all changes](CHANGELOG.md).

---

## Installation

You need Windows 10 or 11 **x64**, a supported controller, and administrator access once to
install the USBip and HidHide drivers.

### Installer (recommended)

1. Download **`ApexSenseBridge-Setup.exe`** from the [latest release](https://github.com/ReynArts/ApexSenseBridge/releases/latest).
2. Run it. It installs the app, the USBip and HidHide drivers, and the Playnite extension if
   Playnite is present.
3. **Restart your PC** if the installer asks for it.

> [!IMPORTANT]
> **USBip 0.9.7.x already installed?** Uninstall it in Windows Settings (*Installed apps*),
> restart Windows, then run the installer. This avoids a known hang on *"Uninstalling USBip..."*.
> Do not remove driver packages by hand with `pnputil`.

**Smart App Control** blocked the installer? See
[Troubleshooting](TROUBLESHOOTING.md#windows-11-smart-app-control-blocks-the-app).

### Portable version

1. Download **`ApexSenseBridge-Portable.zip`** and extract it.
2. Run `Install-Drivers.cmd` as administrator once, then restart Windows.
3. Start `ApexSenseBridgeTray.exe`.

The portable version does not install the Playnite extension or Start-menu shortcuts.

### Uninstalling

Your settings and HidHide are kept unless you choose otherwise in the uninstaller. **USBip is
never removed**, because its removal restarts the Windows USB hubs: uninstall it yourself in
Windows Settings if you want to. A silent uninstall keeps the drivers and your data;
`/REMOVEUSERDATA` removes the data only.

---

## First Session

1. Open **`ApexSenseBridgeTray.exe`**, connect the controller and wait for its model to appear.
2. For a Steam game, **disable Steam Input for that game**. A few games
   [need it on](TROUBLESHOOTING.md#issue-h-games-that-only-accept-controllers-through-steam-input-monster-hunter-wilds).
3. Start a supported game. The bridge starts by itself, and stops when the game closes.

- **The game does not see the controller?** Some games look for it only at startup. Close the
  game, turn on **Force continuous activation**, wait for **Bridge active**, then start it again.
- **Steam shows two controllers?** Exit Steam, start the bridge, then open Steam again. See
  [Troubleshooting](TROUBLESHOOTING.md#issue-e-steam-shows-both-the-physical-controller-and-the-virtual-dualsense).

**With Playnite**, the extension starts the bridge with the game, in Desktop and Fullscreen
modes. Right-click a game > **ApexSenseBridge** for its options. Do not use the Tray and
Playnite automation for the same game.

---

## Documentation

| Page | What it covers |
|---|---|
| [Tray settings](docs/SETTINGS.md) | Automatic starts, strengths, lightbar, two controllers, audio routing, Resonance, virtual Xbox controller, Xbox button icons, disconnections |
| [Touchpad and rear buttons](docs/TOUCHPAD.md) | Touchpad with a stick, gestures of each game profile, M1–M4 |
| [APEX 6 Pro haptics](docs/APEX6_HAPTICS.md) | 2 kHz mode, trigger effects, known limits |
| [Xbox Game Bar widget](docs/GAME_BAR_WIDGET.md) | Optional widget, to build yourself for now |
| [Command line](docs/COMMAND_LINE.md) | Diagnostic commands |
| [Building from source](docs/BUILDING.md) | Tools and scripts |
| [Troubleshooting](TROUBLESHOOTING.md) | Common problems and their solutions |

---

## Game Compatibility

The Tray and the Playnite extension recognize **more than 225 games** with native DualSense
support, listed from PCGamingWiki and updated every day:
**[browse the full list](GAMES.md)**. Being in the list does not mean that every effect was
checked on every APEX model.

Checked in play: Call of Duty: Modern Warfare 4 Beta, Marvel's Spider-Man 2, Marvel's
Spider-Man: Miles Morales, Grand Theft Auto V Enhanced, Death Stranding 2, Ghost of Tsushima
Director's Cut and Warframe. The effects depend on the game and the controller.

A **Manual fix** badge means that the game needs a mod or a setting that **you** apply. The
bridge stays off for these games until you allow it. See
[What does "Manual fix" mean?](TROUBLESHOOTING.md#8-what-does-manual-fix-mean).

---

## How It Works

```text
Game outside the list (unless you add it or use Force continuous activation):
APEX Controller ──► Native XInput ──► Game (ApexSenseBridge is idle)

Supported or added game:
APEX Controller ──► ApexSenseBridge (C++20 Engine) ──► Virtual DualSense ──► Game
                      └── HidHide isolates physical gamepad
                          (Space Station M/K macros remain whitelisted)
```

- **Zero In-Game Injection:** No process injection, DLL hijacking, or memory tampering. All translation operates strictly via OS-level HID/controller interfaces and standard Windows APIs.
- **Sub-2 ms Latency:** Measured 0.67–1.54 ms p99 report forwarding on the validated APEX 5 setup at ~800–900 Hz. This measures bridge forwarding, not total input-to-display latency.
- **Fail-Closed Isolation:** If physical controller isolation cannot be guaranteed, the session halts safely to prevent confusing dual-input states.

---

## Reporting a Problem

In the Tray, open **Settings** > **Send a report** and pick Bug, Feature or improvement, Unsupported game or Download the logs. A bug report prepares an anonymized installation report that you can preview before anything is published, and can be sent without a GitHub account. Please also attach:

- `tray_bridge.log` and `tray_detection.log` from `%LocalAppData%\ApexSenseBridge\logs\` (the report only holds the latest lines).
- Whether the controller is on the USB cable or the 2.4 GHz receiver.
- Whether Flydigi Space Station is running or fully closed.
- The game, its executable, and whether Steam Input is disabled for it.

The full checklist is in [Troubleshooting](TROUBLESHOOTING.md#9-what-to-attach-to-a-bug-report).

---

## Security and Recovery

- **Signed files:** all executables of a release are signed. The certificate is self-signed for
  now, so Windows does not trust it and SmartScreen may warn: compare your download with
  `SHA256SUMS.txt`. See the [code signing policy](#code-signing-policy).
- **After a crash or a power cut**, the controller's visibility and its original onboard slot
  are restored automatically.
- **To unhide the controller by hand**, open the Control Panel or run
  `ApexSenseBridge.exe restore-controller-visibility`.

---

## Code Signing Policy

**Status: the application to the [SignPath Foundation](https://signpath.org) free certificate programme for open source projects is pending.** Until the certificate is issued, official releases are signed with a self-signed certificate, which Windows does not trust. Once it is issued, releases will carry this notice:

> Free code signing provided by [SignPath.io](https://about.signpath.io), certificate by [SignPath Foundation](https://signpath.org).

- **What is signed:** `ApexSenseBridge.exe`, `ApexSenseBridgeTray.exe`, `ApexSenseBridgeControl.exe`, `ApexSenseBridgeUpdater.exe`, `viiper.exe`, `libVIIPER.dll`, `capstone.dll`, `ApexSenseBridge.Playnite.dll`, the installer's uninstaller and `ApexSenseBridge-Setup.exe`. The files inside `ApexSenseBridge-Update.zip` are the same signed files.
- **What is not signed by this project:** the USBip (usbip-win2) and HidHide installers are bundled unmodified, with their own upstream signatures. `viiper.exe` and `libVIIPER.dll` are built from this repository's patched fork of VIIPER, whose source and patch are published with each release. `capstone.dll` is the unmodified library of the [Capstone 5.0.9 package](third_party/capstone/README.md); it is signed because the updater accepts only signed libraries.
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
| Same moment, only if **Receive test versions (beta)** is on (the default in a test version) | `api.github.com` | A plain request for the list of recent releases, with no identifier | **Settings** > **Receive test versions (beta)** in the Tray |
| The Tray refreshes the game catalogue | `raw.githubusercontent.com`, then `cdn.jsdelivr.net` | A plain download of `supported_games.json`, with no identifier | Block it in your firewall; the catalogue bundled with the app keeps working |
| You send a report from **Settings** > **Send a report** | The project's relay, or a GitHub issue you open yourself | The text you wrote and, if you ticked them, anonymized installation details and logs, shown in a preview first | Do not send one |
| You accept an update | GitHub Releases | A download of the installer or of `ApexSenseBridge-Update.zip`, checked before it runs (Authenticode signature, product name, version and publisher, plus file hashes for the update package) | Decline the update |

- **What the relay keeps:** the version and a hash of the installation ID that changes every month, so installations cannot be followed from one month to the next. It does not store IP addresses. The statistics only tell the maintainer which versions are still in use. If the relay is unreachable, the check falls back to GitHub.
- **Updates:** when a release provides `ApexSenseBridge-Update.zip` and the drivers are unchanged, the Tray and the Playnite extension apply it through `ApexSenseBridgeUpdater.exe` (one UAC prompt, no setup wizard) after checking its signatures and file hashes. The update waits while a game session is active and falls back to the full setup in any doubtful case.
- **Third-party components:** usbip-win2 and HidHide are local drivers and VIIPER is a local USB/IP server. ApexSenseBridge uses them over loopback and does not configure them to contact any remote system. GitHub, jsDelivr and Cloudflare (which hosts the relay) apply their own privacy policies to the requests they receive.
- **Local data:** settings, logs and learned game associations stay in `%LOCALAPPDATA%\ApexSenseBridge`. They leave your PC only inside a report you choose to send.

---

## License and Notices

- Distributed under the MIT License. See [LICENSE](LICENSE) for details.
- Uses patched components from VIIPER, usbip-win2, and HidHide. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
