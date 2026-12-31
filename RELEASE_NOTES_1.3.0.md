# ApexSenseBridge 1.3.0-beta.2 — Release Notes

This is the second public test version of 1.3.0. The stable version is 1.2.2. The complete list is in `CHANGELOG.md`.

---

## 1. What changed since 1.3.0-beta.1

- **Test versions can update themselves:** the Tray offers the next test versions and the final 1.3.0. You can turn this off with **Receive test versions (beta)** in its settings.
- **All the 1.2.2 fixes are included**, mostly for the APEX 5.
- **APEX 5:** vibration is sent at most every 50 ms, which should mean fewer input freezes. This is not proven yet.
- **TURBO presses Create** on the APEX 5 and APEX 6 Pro, for the games that open their map with Create. View stays the touchpad click.
- **A color of your choice** on the APEX 5 and APEX 6 Pro, for all games or for one game.
- **The bridge restarts by itself** after a failure, if you chose to wait for the controller indefinitely.
- **A game can vibrate while grip vibration is off** for the others.
- An interrupted session no longer blocks its game, and the bridge no longer leaves two virtual controllers visible.
- **Resonance 1 prev 12:** car crashes and gear shifts can now be felt, the engine holds better under music, hesitant hits are felt better in fights, and strong jolts are reduced in menus.

## 2. What is new in 1.3.0

- **Resonance (APEX 6 Pro, experimental):** games without DualSense haptics get grip vibration made from their sound: shots, explosions, impacts, footsteps, hoofbeats, engines and rain. Nothing is recorded or sent. This version is Resonance 1 prev 12.
- **Two APEX controllers at the same time**, each with its own virtual DualSense.
- **Virtual Xbox controller** for a game that you added to the list.
- **Add a game** that is missing from the list, and per-game settings under continuous activation.
- **Start with Windows**, activation at launch, and waiting for a controller that is off.
- **Battery level** in the Tray (APEX 5 and APEX 6 Pro).
- **Speaker, microphone and touchpad tests** in Controller Diagnostics.
- **Touchpad with a stick** on the APEX 5.
- **Tray settings split into pages.**

## 3. What has not been checked yet

- From section 1, only five things were checked with a real controller, an APEX 6 Pro: the general controller color, the general vibration, the automatic restart of the bridge, TURBO as Create, and Resonance with game videos.
- Still to check from section 1: everything on an APEX 5, the color and the vibration of a single game, a session that was interrupted, the refusal of a second virtual controller, and an automatic update from one test version to the next.
- Two controllers at the same time, and switching from one to another.
- The Xbox controller in a game.
- Resonance blended with a game's own rumble in a real game. This version of Resonance was only felt on game videos.
- The stick touchpad on an APEX 5, the battery level, and the waiting and activation options with a real controller.
- HidHide already used by another application, and a real Flydigi firmware update.

## 4. Known limits of Resonance

- Some car crashes are felt when there is none. Light contacts, the road signs hit in Forza and crashes covered by loud music are missed.
- Some footsteps and some engines are missed. Music with drums and some voices can cause light vibrations.
- The vibration follows the sound by about 100 ms, which you can notice with a wired headset. The delay can be adjusted in the Tray.
- To turn it off, open the **Resonance** page of the Tray settings.

## 5. Installing and going back

- Run `ApexSenseBridge-Setup.exe` over your current version; your settings are kept.
- 1.3.0-beta.1 cannot offer this version: download it from the releases page. The Tray offers the next ones.
- To go back, install 1.2.2.

Please report problems with the logs, your controller model and the name of the game.
