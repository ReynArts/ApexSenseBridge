# ApexSenseBridge 1.3.0, work in progress

> [!WARNING]
> **This branch is experimental.** It is where version 1.3.0 is being put together.
> Things can change, break or be removed without notice, and several of them have
> **not been checked on a controller or in a game yet**.
>
> To play, use the [latest release](https://github.com/ReynArts/ApexSenseBridge/releases/latest).

There is no build to download from this branch. The code still calls itself 1.2.1
until the release is prepared.

## What is being tried here

### Sound haptics (APEX 6 Pro)

For games that send no DualSense haptics. A small sound recognition model listens to
the game **on your PC** and turns shots, explosions, impacts, footsteps and hoofbeats
into grip vibration, blended with the game's own rumble. Nothing is recorded or sent. It
is **on by default for games that are not in the supported list**, and off for the
others.

What to expect today:

- It can miss sounds, or vibrate on the wrong ones, such as some dialogue.
- Vibration can come about 100 ms after the sound. **Delay** and its **Test** button help
  match the two, but sounds are recognized less well below about 100 ms.
- Recognition has been measured on recorded game sound. It has not been checked in a
  running game yet.
- Some footsteps are missed, and an explosion right after a fight can end early.

### Everything else in 1.3.0

Starting the bridge with the Tray, waiting for the controller, changing controller during
a session, new audio and touchpad tests, reorganized settings, and more. The
[changelog](../CHANGELOG.md) lists each change and says when it has not been checked yet.

## Trying it

You need to build it yourself: see
[Build Requirements](../README.md#build-requirements) in the main README. Keep the
installer of the latest release at hand so you can go back.

## Reporting a problem

[Open an issue](https://github.com/ReynArts/ApexSenseBridge/issues) and say that you
built the `work/1.3.0-audio-haptics` branch, with your controller model, the game, and
what you felt or expected.

---

The full documentation is in the [main README](../README.md).
