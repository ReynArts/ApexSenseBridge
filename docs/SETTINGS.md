# Tray Settings

[← README](../README.md) · [Touchpad](TOUCHPAD.md) · [APEX 6 Pro haptics](APEX6_HAPTICS.md) · [Troubleshooting](../TROUBLESHOOTING.md)

- [Navigation and languages](#navigation-and-languages)
- [Games and automatic starts](#games-and-automatic-starts)
- [Controller feel](#controller-feel)
- [Lightbar](#lightbar)
- [Several controllers](#several-controllers)
- [Audio routing](#audio-routing)
- [Resonance: sound haptics](#resonance-sound-haptics-apex-6-pro-experimental)
- [Virtual Xbox controller](#virtual-xbox-controller-for-one-game)
- [Xbox button icons](#xbox-button-icons-experimental)
- [Disconnection recovery](#disconnection-recovery)

## Navigation and Languages

- **Gamepad:** D-pad or sticks, Cross/A, Circle/B, Options/Menu, bumpers and triggers.
- **Keyboard:** arrows, Enter, Escape, Ctrl+Tab, Ctrl+F.
- **Languages:** English, French, Spanish, Simplified Chinese, Russian, Korean, Vietnamese,
  Japanese and Brazilian Portuguese. The Tray follows Windows; the language picker changes it.
- The home page shows the session phase, its owner (Tray or Playnite), the game, the
  controller, the profile and the reason for a refusal or a stop.

## Games and Automatic Starts

- **Automatic detection** starts the bridge when a supported game starts, and stops it when
  the game closes.
- **Executable learning:** after 30 seconds of a stable session that was detected
  automatically, the Tray remembers a renamed, modded or multi-process executable. Game
  launchers are left out.
- **Executable of a game:** in the game's details, a path that you choose has priority over
  learned paths and over the catalogue. Leave it empty for automatic detection.
- **Add a game** adds a game missing from the list: a title and its .exe file. The bridge
  starts only when that exact file runs.
- **Customize** gives a game its own strengths, touchpad profile and onboard slot (1–4 on the
  APEX 5 and APEX 6 Pro).
- **Force continuous activation** keeps the bridge on whatever runs. The settings saved for a
  game still apply while that game runs.
- **Start with Windows**, **activate the bridge at launch** (waits for a controller, then turns
  on Force continuous activation) and **wait for the controller indefinitely** are three
  separate switches. With the last one, a controller that is off no longer turns continuous
  activation off, and a bridge that stops by itself starts again, up to three failures in a row.
- The diagnostic panel can start an .exe file once the bridge is ready.

**`ApexSenseBridgeTray.exe --force-always-on`** starts the Tray with Force continuous
activation already on, for that run only. It is ignored if the Tray is already running, so
close the Tray first. If the bridge cannot start, for example because no APEX is connected, the
Tray goes back to automatic detection.

## Controller Feel

Settings are saved separately for the APEX 4, APEX 5 and APEX 6 Pro. They unlock once a
connected controller has been identified, and the engine picks the profile of the controller it
really finds. Playnite keeps its own settings.

| Setting | APEX 4 | APEX 5 | APEX 6 Pro |
|---|---|---|---|
| Trigger strength | 0–100% | 0–100% | 0–200% |
| Grip vibration strength | 0–200% | 0–200% | 0–200% |
| Audio-haptic threshold | 0–95% | 0–95% | fixed at 0 |
| Gyro sensitivity (25–400%) and yaw correction | Yes | — | — |
| Trigger effect emulation | — | Yes | — |
| 2 kHz grip haptics | — | — | Yes |

- 100% keeps the original strength and 0% turns the effect off. The two strengths apply at
  once to a running Tray session; the other settings apply to the next one.
- With grip vibration off, a game can still vibrate: raise its own vibration in **Customize**.
- The threshold filters haptics made from audio, never standard rumble.
- **APEX 4 and APEX 5 above 100%:** rumble and grip haptics are amplified up to the limit of the
  motors. Trigger resistance does not change. The motor intensity saved in Space Station still
  counts.
- **APEX 6 Pro above 100%:** the Tray asks you to Continue or Cancel each time you cross 100%.
  Weak and medium effects get stronger; the strongest ones, already near the limit, barely
  change. Intensities that are too high can, over time, wear out the motors or make the
  vibrations less precise: raise them little by little, and stop if the grips get hot or
  noisy. Playnite and the Game Bar widget stay at 100% for this model.
- **APEX 4 gyro:** it must also be enabled in the active Space Station profile (Gyro tab). See
  [Troubleshooting](../TROUBLESHOOTING.md#51-apex-4-gyro-setup-for-dualsense-aiming).
- **APEX 4 rumble cadence:** the environment variable `ASB_APEX4_RUMBLE_MS=25` restores the
  slower spacing used before 1.1.0.
- **APEX 5 trigger effect emulation** follows the per-zone force curves and the rhythms
  (Galloping, Machine) of the DualSense. It is on by default; turn it off, or pass
  `--no-zone-emulation`, for a single constant resistance.

## Lightbar

RGB sync is available on the APEX 5 and the APEX 6 Pro, and is off by default. It shows the
game's color with the brightness saved in Space Station; **Lightbar max brightness** caps it
further.

**Controller color** lights the controller with a color that you choose, on the same two models.
A game can have its own color in its **Customize** options. With RGB sync on, the game's color
comes first, and yours is used when the game sends none or black. A change applies at once if
the session already controls the lighting, otherwise at the next session. The command-line
equivalent is `--lightbar-color RRGGBB`.

The APEX 6 Pro keeps what is written to its lighting after a power cycle. The bridge therefore
saves your Space Station lighting in `%LOCALAPPDATA%\ApexSenseBridge\apex6_led_backup.bin`,
sends at most one color every 1.5 s and 300 per session, and restores your lighting at the end
of the session, or at the next start if the session was killed.

## Several Controllers

- **Two controllers at once:** when two APEX controllers are connected and awake at the start,
  each one gets its own virtual DualSense. The controller chosen in the Tray is the first
  player. Turn off **Use two controllers together** to bridge only the chosen one.
- When a game only vibrates the first controller, the second one vibrates too; this can be
  turned off.
- With two controllers, audio routing, Resonance, per-game onboard slots and changing settings
  during a session are not available.
- **Choosing a controller:** click the controller in the top bar, or press View on a gamepad
  outside the Games tab. During a Tray session, the bridge stops and starts again with the new
  controller; the virtual DualSense disappears for a few seconds.

## Audio Routing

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

## Resonance: Sound Haptics (APEX 6 Pro, experimental)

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

## Virtual Xbox Controller for One Game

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

## Xbox Button Icons (experimental)

Games that see a DualSense show PlayStation buttons. **Settings** > **General** >
**Xbox button icons** shows Xbox ones instead and keeps the adaptive triggers. It is off by
default and applies from the next launch of a game.

1. Wake the controller, start the game and open its own settings menu, where button prompts
   are visible.
2. Press **Ctrl + Shift + F9** and leave the controller, mouse and keyboard alone. A card over
   the game says how it goes; it usually takes one to two minutes.
3. The result is kept in `%LOCALAPPDATA%\ApexSenseBridge\xbox-icons` and used at every later
   launch, until an update changes the game.

- **Ctrl + Shift + F10** brings the original icons back. Both combinations can be changed in
  the same place.
- It changes code in the memory of the running game, never files of the game. Games with a
  known anti-cheat and the online games of the list are left alone; do not use it in other online games.
- It does not find the icons in every game, and a game can close during the search. Save first.
- It is left out with two controllers and with the virtual Xbox controller.
- The command-line equivalent is `--xbox-icons`. The Playnite extension does not offer it yet.
- How it works: [`src/xbox_icons/README.md`](../src/xbox_icons/README.md).

## Disconnection Recovery

**Switching the controller off and on.** Turning the controller off, letting it fall asleep or unplugging it during a session does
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
[APEX 6 setup and validation](../APEX6_DUALSENSE_VALIDATION.md). Its voice-coil
trigger effects reproduce vibration rather than DualSense mechanical resistance.

