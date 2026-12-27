# ApexSenseBridge 1.2.1 — Release Notes

ApexSenseBridge 1.2.1 is a small corrective release for the APEX 6 Pro, the sound of the virtual DualSense on the APEX 4 and APEX 5, and speaker routing. The complete list is in `CHANGELOG.md`.

---

## 1. Flydigi APEX 6 Pro

- **`0x99` editions, gyroscope:** left and right were reversed in 1.2.0 on recent firmware. From firmware 9.0.7.6 on, these editions now use the same axes as the other APEX 6 Pro. Not yet confirmed on a `0x99` controller.
- **False full trigger pull:** when the controller's motion stream did not start or stopped, a vibration on one trigger could make the game read the other one as fully pulled. This no longer happens; without that stream, the vibration can be felt on both triggers.
- **Trigger test in the diagnostic center:** on firmware 9.0.7.6 and later, a test on one trigger now plays on that trigger only. Checked on an APEX 6 Pro.
- **Missing gyro for a whole session:** if the controller's first reply was lost, the session had no gyro. The bridge now tries up to three times. Repeated starts and a power cycle work on an APEX 6 Pro; the lost reply itself was only checked with a simulated controller.

All four were reported and measured by funyhao0930 ([#131](https://github.com/ReynArts/ApexSenseBridge/issues/131)).

## 2. DualSense sound

- **APEX 4 and APEX 5, sound speed:** the virtual DualSense could take sound several times too fast. It now runs at normal speed. This is the probable cause of the sped-up cutscenes when the DualSense is the Windows output device ([#102](https://github.com/ReynArts/ApexSenseBridge/issues/102)). Vibration made from game audio can feel different from 1.2.0. Not yet checked with these controllers.
- **Speaker routing:** it no longer stays silent for the whole session when Windows is slow to publish the virtual speaker or reuses it after a quick restart. Checked with quick restarts on an APEX 6 Pro.

Both are based on work by flippo2kk ([#150](https://github.com/ReynArts/ApexSenseBridge/pull/150)).

## 3. Accelerometer, all controllers

- **Scale:** a game could read gravity as 1.22 g instead of 1 g. The scale now matches what the virtual DualSense announces. The gyroscope is unchanged. The effect in a game is not measured.

## 4. Tray

- **Cleaner look:** the Tray no longer draws outlines around cards, switches, tooltips, arrows, covers and windows; they stand out by their background only. The drawn controller icon is gone.
- **Controller picker:** each model is now shown with its picture.
- **Selection ring:** the white ring around the selected item only appears when you navigate with a controller or the keyboard.
- **Controller off:** the "APEX identity check failed" notification now appears once per game instead of at every automatic retry. The bridge still starts when you turn the controller on ([#157](https://github.com/ReynArts/ApexSenseBridge/issues/157), reported by funyhao0930).

## 5. Updating

- **From 1.2.0:** use the update button, or run `ApexSenseBridge-Setup.exe` over your current version.
- **From 1.1.0 or older:** the update button refuses this release because it is signed with the project's own test certificate. Download `ApexSenseBridge-Setup.exe` and run it over your current version; your settings are kept.
