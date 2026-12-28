# APEX 6 Pro Haptics

[← README](../README.md) · [Tray settings](SETTINGS.md) · [Setup and validation](../APEX6_DUALSENSE_VALIDATION.md)

## 2 kHz Grip Haptics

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

## Trigger Effects

The APEX 6 Pro triggers only vibrate, so each DualSense effect becomes a vibration that follows
its meaning. They are tuned by feel, not measured against a DualSense, and they do not
reproduce its mechanical resistance.

- **Weapon:** one burst when the trigger crosses the break point.
- **Bow:** a draw that builds up to a release burst.
- **Progressive resistance and vibration:** smooth transitions between zones. A vibration at
  30 Hz or less pulses only in the zones chosen by the game.
- **Machine and Galloping:** a rhythm.

Twelve weapon presets can be tried in the Tray trigger test, or with
`test-trigger --mode <preset>`: machinegun, rifle, smg, lmg, pistol, shotgun, sniperrifle,
sword, blade, dagger, axe, club.

**Known limit.** The firmware drives both triggers from one signal. When a game plays two
different effects at the same time, each trigger feels a blend of both. One effect on one
trigger, or the same effect on both, is not affected.

## Haptics From the Game's Sound

See [Resonance](SETTINGS.md#resonance-sound-haptics-apex-6-pro-experimental).
