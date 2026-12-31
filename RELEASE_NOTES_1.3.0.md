# ApexSenseBridge 1.3.0-beta.1 — Release Notes

This is the first public test version of 1.3.0. The stable version is still 1.2.1. The complete list is in `CHANGELOG.md`.

---

## 1. What is new

- **Resonance (APEX 6 Pro, experimental):** games without DualSense haptics get grip vibration made from their sound: shots, explosions, impacts, footsteps, hoofbeats, engines and rain. Nothing is recorded or sent. This version is Resonance 1 prev 11.
- **Two APEX controllers at the same time**, each with its own virtual DualSense.
- **Virtual Xbox controller** for a game that you added to the list.
- **Add a game** that is missing from the list, and per-game settings under continuous activation.
- **Start with Windows**, activation at launch, and waiting for a controller that is off.
- **Battery level** in the Tray (APEX 5 and APEX 6 Pro).
- **Speaker, microphone and touchpad tests** in Controller Diagnostics.
- **Touchpad with a stick** on the APEX 5.
- **Tray settings split into pages.**

## 2. What has not been checked yet

- Two controllers at the same time, and switching from one to another.
- The Xbox controller in a game.
- Resonance blended with a game's own rumble in a real game. This version of Resonance was only felt on game videos.
- The stick touchpad on an APEX 5, the battery level, and the waiting and activation options with a real controller.
- HidHide already used by another application, and a real Flydigi firmware update.

## 3. Known limits of Resonance

- Some footsteps and some engines are missed. Music with drums and some voices can cause light vibrations.
- The vibration follows the sound by about 100 ms, which you can notice with a wired headset. The delay can be adjusted in the Tray.
- To turn it off, open the **Resonance** page of the Tray settings.

## 4. Installing and going back

- Run `ApexSenseBridge-Setup.exe` over your current version; your settings are kept.
- 1.3.0-beta.1 does not offer the versions that follow it: download the next one from the releases page. After that, the Tray offers the next test versions and the final 1.3.0, unless you turn off **Receive test versions (beta)** in its settings.
- To go back, install 1.2.1 again.

Please report problems with the logs, your controller model and the name of the game.
