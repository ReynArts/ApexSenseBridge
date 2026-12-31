# Touchpad and Rear Buttons

[← README](../README.md) · [Tray settings](SETTINGS.md) · [Troubleshooting](../TROUBLESHOOTING.md)

- [Touchpad with a stick](#touchpad-with-a-stick-apex-5-and-apex-6-pro)
- [Create button](#create-button-apex-5-and-apex-6-pro)
- [Game profiles](#game-profiles)
- [Rear buttons M1–M4](#rear-buttons-m1m4)

## Touchpad With a Stick (APEX 5 and APEX 6 Pro)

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

## Create Button (APEX 5 and APEX 6 Pro)

`View` presses the DualSense touchpad and **TURBO presses Create**, in every game.
Use TURBO in the games and emulators that open their map or menu with Create.

- The APEX 5 only sends a short press, even while TURBO is held.
- If TURBO is the button to hold for the stick touchpad, it does not press Create.
- TURBO is not available on the APEX 4.

## Game Profiles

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

## Rear Buttons M1–M4

Rear buttons M1–M4 are not independent controls in a standard DualSense input
report. Assign them in Flydigi Space Station to a standard controller button
(forwarded to the game like any other button) or to a keyboard/mouse input
(produced by Space Station itself, which must then be running). The exception is
the **APEX 4 in DInput mode**, which reports M1–M4 only as raw bits:
`bridge-triggers --rear-map M1=R1,M2=L1,M3=R3,M4=L3` maps each of them to a
DualSense button, a D-pad direction or a full L2/R2. It is off by default, there is
no Tray setting yet and it has not been checked on an APEX 4.
ApexSenseBridge keeps the verified mapping service authorized through HidHide
during an active session. A game, emulator or PC port that reads only the
DualSense ignores keyboard/mouse mappings, so use a gamepad-button mapping
there. A step-by-step check is in
[Troubleshooting](../TROUBLESHOOTING.md#rear-buttons-m1m4-do-nothing-in-an-emulator-or-pc-port).

