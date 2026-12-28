# ApexSenseBridge 1.2.2 — Release Notes

ApexSenseBridge 1.2.2 is a corrective release, mostly for the APEX 5. The fixes come from the logs users sent. They are covered by automated tests, but **none has been checked on a controller or in a game yet**. The complete list is in `CHANGELOG.md`.

---

## 1. Flydigi APEX 5

- **USB cable, trigger released while you hold it:** in Horizon Zero Dawn Remastered, the controller went silent for about a second around the bow's trigger effects, and the bridge released the trigger. Triggers and buttons now stay held for up to 1.6 seconds, and commands to the controller are spaced to avoid the silence ([#80](https://github.com/ReynArts/ApexSenseBridge/issues/80)).
- **2.4 GHz receiver, controller frozen until it is switched off and on:** the bridge now tries to restart the controller's output by itself. The cause of the freeze is not known, so this may not be enough ([#116](https://github.com/ReynArts/ApexSenseBridge/issues/116)).

## 2. Controller coming back during a game

- **Short silences** that end in less than two seconds no longer count towards the limit that stops the bridge.
- **Slow return:** the bridge waits up to 30 seconds, instead of about three, for Windows to publish all of the controller's interfaces ([#156](https://github.com/ReynArts/ApexSenseBridge/issues/156)).

## 3. Alan Wake 2

- **Touchpad with View:** the simulated finger now touches the pad before clicking, and a short press clicks for longer. Short press: Mind Place / Writer's Room. Hold: map ([#160](https://github.com/ReynArts/ApexSenseBridge/issues/160)).

## 4. Diagnostic center

- **APEX 6 Pro:** during a one-trigger test, the other trigger no longer shows 100 % ([#131](https://github.com/ReynArts/ApexSenseBridge/issues/131)).

## 5. Updating

- **From 1.2.0 or 1.2.1:** use the update button, or run `ApexSenseBridge-Setup.exe` over your current version.
- **From 1.1.0 or older:** the update button refuses this release because it is signed with the project's own test certificate. Download `ApexSenseBridge-Setup.exe` and run it over your current version; your settings are kept.
