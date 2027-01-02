# Xbox button icons with working DualSense triggers

Adaptive triggers need the virtual DualSense, and a game that sees one shows PlayStation buttons.
Somewhere the game turns "which controller is this" into "which set of icons". This code finds that
place in the running game and exchanges one value there, so only the icons change.

There is no code for a single game. The search is the same for all of them; what it finds is different
for each game.

## How the search goes

1. `bridge-triggers --xbox-icons` starts `xbox-icons` as a process of its own. It can ask the bridge for
   a virtual Xbox 360 pad next to the virtual DualSense. Both talk through a small block of shared memory
   (`dualsense/PadRouterControl.h`): which pad is active, which one is plugged in, extra input.
2. In a menu with button prompts the search lets the two pads take turns and compares pictures of the
   game's window. That shows where the icons are and what makes the game change them: the pad that
   speaks, or the pad that is plugged in (`Menu`, `Replug`, `Screen`).
3. Breakpoints collect which code runs, and with which register values, for one pad and for the other
   (`GameCode`, `Traps`, `TrapHandler.asm`, `Values`).
4. Places where the value differs between the pads are tried out: a few added instructions exchange the
   value (`Caves`), and the picture tells whether the icons are Xbox ones now (`Search`).
5. The place that works is kept: module, offset, 48 bytes of the code around it and the two values
   (`Answers`). At the next launch it is put in by itself. If the code is not the same, nothing is
   touched and a new search is needed.

`IconWatch` ties it together: it waits for games and for the keys, puts answers in, switches an answer
off when a game goes down with it, and tells `Toast` what to show. `data/xbox_icon_games.json` tells
which of the supported games are searched without pressing the keys, once their settings are open.

## Limits

- x64 games only. Not every game is found.
- A search can close the game: it runs breakpoints in live code.
- Games that `data/xbox_icon_games.json` marks as `hands off` are refused, and so is every game with a file of
  a known anti-cheat next to it. An anti-cheat that is in neither is not noticed.
- A game that was started before the controller woke up may take the real one for its first pad and send
  no trigger effects. Wake the controller first.

## Where it keeps things

`%LOCALAPPDATA%\ApexSenseBridge\xbox-icons`: `known.json` (answers), `settings.json` (keys and language,
written by the Tray), `xbox-icons.log`, and one folder with a log for each searched game. Pictures stay in
memory and are never saved. Nothing is sent anywhere.
