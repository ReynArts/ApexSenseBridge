# ApexSenseBridge Knowledge Base & Troubleshooting Guide

This document covers common questions, diagnostic interpretations, game-specific setups, and troubleshooting steps for ApexSenseBridge.

---

## Table of Contents
1. [Understanding the "Test APEX" Diagnostic Output](#1-understanding-the-test-apex-diagnostic-output)
2. [Game Not Registering Input or Showing Xbox Button Prompts](#2-game-not-registering-input-or-showing-xbox-button-prompts)
3. [Step-by-Step Hardware & Virtual Controller Validation (`joy.cpl`)](#3-step-by-step-hardware--virtual-controller-validation-joycpl)
4. [HidHide Behavior and Controller Hiding](#4-hidhide-behavior-and-controller-hiding)
5. [Driver Installation Issues, USBip Stability & Portable Version](#5-driver-installation-issues-usbip-stability--portable-version)
5.1. [APEX 4 Gyro Setup for DualSense Aiming](#51-apex-4-gyro-setup-for-dualsense-aiming)
6. [Hardware Feedback: Trigger Clicking / Motor Noise at Startup](#6-hardware-feedback-trigger-clicking--motor-noise-at-startup)
7. [Interface & System Tray Quick Reference (FR / EN)](#7-interface--system-tray-quick-reference-fr--en)
8. [What Does "Manual fix" Mean?](#8-what-does-manual-fix-mean)
9. [What to Attach to a Bug Report](#9-what-to-attach-to-a-bug-report)
10. [Gamepad Diagnostics in Bridge Mode and Audio Tests](#10-gamepad-diagnostics-in-bridge-mode-and-audio-tests)

---

## 1. Understanding the "Test APEX" Diagnostic Output

When clicking **"Test APEX"** (or *"Tester l'APEX"* in the Tray/Control Panel),
the expected backend depends on the connected model. APEX 4 must be connected
over USB or the 2.4 GHz receiver in DInput mode with Flydigi Space Station
closed; its successful backend is `apex4-v1-hid-event`. APEX 5 can produce
diagnostic output similar to this:

```json
{
  "backend": "xinput-fallback",
  "event_driven": false,
  "received_state": true,
  "reports": 8,
  "state_changes": 1,
  "timeouts": 0,
  "parse_failures": 0,
  "lx": 128,
  "ly": 127,
  "rx": 128,
  "ry": 127,
  "l2": 0,
  "r2": 0,
  "dpad": 0,
  "dpad_name": "neutral",
  "seen_dpad": 0,
  "seen_dpad_directions": "neutral",
  "buttons": 0,
  "warning": "APEX HID input unavailable (The APEX HID descriptor does not expose the complete X/Y/Rx/Ry/Z/Rz state required for a lossless DualSense proxy. Available value usages: page=0x1 usage=0x31 page=0x1 usage=0x30 page=0x1 usage=0x34 page=0x1 usage=0x33 page=0x1 usage=0x32 page=0x1 usage=0x39); trying XInput fallback."
}
```

### Is this an error?
> [!NOTE]
> **No, this indicates a 100% successful test of your physical controller!**

- **`"backend": "apex4-v1-hid-event"`:** This is the expected APEX 4 result. The bridge reads its complete 32-byte `04 FE` state stream directly and does not need the compact DInput game interface.
- **`"backend": "xinput-fallback"` & Warning:** This is the expected APEX 5 result on current firmware. Its native direct HID descriptor omits the `Rz` axis control, so ApexSenseBridge automatically and losslessly uses its optimized internal XInput reader.
- **`"received_state": true`, `"timeouts": 0`, `"parse_failures": 0`:** Confirms that the bridge opened the controller communication channel cleanly without dropped data.
- **`"state_changes": 1`:** If you held the controller still during the 2-second test window, `state_changes: 1` is completely normal (initial state capture). If you move the analog sticks or press buttons during the test, this counter will increase.
- **`"dpad"` is a bit mask:** `1` is Up, `2` Down, `4` Left and `8` Right. Values combine for diagonals, so `5` means Up+Left. `dpad_name` spells out the final value, while `seen_dpad` and `seen_dpad_directions` combine every direction observed during the test window.
- **Physical Test Only:** The "Test APEX" button *only* verifies reading from the physical controller. It does **not** create the virtual DualSense or start the active game bridge session.

---

## 2. Game Not Registering Input or Showing Xbox Button Prompts

If you launch a game and it does not detect any controller, or shows Xbox button glyphs (A, B, X, Y) instead of PlayStation glyphs (✕, ○, □, △) and lacks adaptive triggers:

### Issue A: Steam Input is Overriding the DualSense (Most Common)
By default, Steam intercepts DualSense controllers and converts them into standard Xbox 360 (XInput) controllers. This completely disables PlayStation features, adaptive triggers, and audio haptics.

**Solution:**
1. Open your **Steam Library**.
2. Right-click the game ➔ select **Properties...**
3. Navigate to the **Controller** tab.
4. Under *Override for [Game]*, select **Disable Steam Input**.
5. Restart the game.

---

### Issue B: Game Only Scans for Controllers at Startup / Late Controller Detection (Controller Enumeration Timing)
ApexSenseBridge's automatic game detection hooks into games as soon as their executable process is detected in Windows. However, some games and launchers (e.g. *007 First Light*, certain Unreal Engine, Unity, Frostbite, or older DirectX titles) only enumerate connected input devices during their very first startup frames. If the game launches faster than the virtual DualSense USB device finishes its Windows plug-and-play attachment, the game may miss the controller entirely or fallback to keyboard/mouse.

**Symptoms:**
- The game launches but ignores all controller inputs, or only responds to keyboard/mouse.
- In-game prompts remain keyboard keys even when the bridge shows as active in the Tray.
- Plugging in a physical controller or restarting the game while the bridge is already running makes it work.

**Recommended Solution (Force Continuous Activation before Launch):**
1. Exit the game completely.
2. In the **ApexSenseBridge Tray** (right-click the taskbar tray icon), enable **Force continuous activation** (or *Activation continue forcée*).
3. Wait 1–2 seconds until the tray status/notification confirms **"Bridge active"**.
4. *(Optional verification)* Press <kbd>Win</kbd> + <kbd>R</kbd>, run `joy.cpl`, and confirm **Wireless Controller** is visible.
5. Launch your game (ensuring Steam Input is disabled).
6. The game will now detect the virtual DualSense already fully plugged in from frame 1!

**Tip:** to have it on from the start, launch the Tray with `ApexSenseBridgeTray.exe --force-always-on`. The option lasts for that run only and is not saved. It is ignored if a Tray is already running (close it first); if the bridge cannot start, automatic detection resumes. See the README (*Usage Modes*).

---

### Xbox button prompts instead of PlayStation ones with adaptive triggers

A game that started with the physical pad may keep Xbox prompts even after the virtual DualSense appears. In **Force continuous activation**, the bridge hides every physical Apex HID collection and reconnects the controller's USB port before creating the virtual DualSense, so a running game or Steam releases handles it opened before isolation. On *Avatar: Frontiers of Pandora* this changed the already-running game to PlayStation prompts after the next controller input, and turning the bridge off reconnected the physical pad to the still-running game after a short USB reconnect. Some titles cache the controller type or only scan for pads at launch; if the prompts stay Xbox, use the game's own button-prompt setting, a Steam Input controller-type override, or restart the game while the bridge is active. On *Grand Theft Auto V Enhanced* a delayed attach kept Xbox prompts and sent no adaptive-trigger effect, so the game's prompt setting or a Steam Input override remains the safer choice there.

---

### Issue C: Known Game-Side Bugs
Some games have known bugs with controller detection on PC.
- *Example:* *007 First Light* has a documented upstream issue where controller input is not recognized on the title/start screen (see [IO Interactive 007 Known Issues](https://007firstlight-support.zendesk.com/hc/en-us/articles/36203682496413-007-First-Light-Known-Issues)).

### Issue D: A game executable is not being learned

Executable learning starts only after the Tray automatically identifies a
supported game and the bridge remains healthy for 30 seconds. **Force continuous
activation** cannot create a learned association by itself because that mode
does not identify a specific game.

Version 0.6.2 tracks concurrent child/render processes independently, does not
restart the stability timer for repeated sightings of the same process, and can
resolve most elevated game paths using limited process-query rights. Keep the
game open beyond the validation window, then check **Learned executables** in
the Tray dashboard. Detection diagnostics are stored in:

```text
%LocalAppData%\ApexSenseBridge\logs\tray_detection.log
```

The log and exported learned-executable list omit local absolute paths when
shared through the dashboard export workflow.

---

### Issue E: Steam Shows Both the Physical Controller and the Virtual DualSense

**Symptoms:** a Steam game registers D-pad or button presses twice, Windows keeps announcing a new controller, or Steam lists both the Flydigi pad and a DualSense. Restarting Steam makes it go away.

**Cause:** Steam or the game was already running when the bridge started and had opened the physical APEX before HidHide began hiding it. HidHide blocks *new* connections to the controller; it cannot take back one that Steam already holds. The bridge never restarts Steam by itself, because that could interrupt a running game or download.

While the physical controller is visible, Steam's **Settings → Controller** page lists `XInput Controller #1` plus several `Flydigi APEX 6` entries (DirectInput gamepad, keyboard/mouse and vendor HID interfaces). Those are the Apex's own interfaces, not duplicates created by the bridge; the game uses `XInput Controller #1`. During a bridge session all of them are hidden and only the virtual DualSense remains.

**Automatic handoff in Force continuous activation:**
1. Leave the game and Steam running.
2. Enable **Force continuous activation**. The bridge hides the gamepad, auxiliary and vendor HID collections of the physical Apex, then starts an elevated helper (approve UAC unless the Tray is already elevated) that reconnects the controller's USB port before creating the virtual DualSense.
3. Wait for **Bridge ready**; a USB port reconnect usually takes a few seconds. Switch to the game and press a controller button once so the game updates its active layout. Once the game window is foreground, the Tray replays a window-size minimize/restore message pair (`WM_SIZE`) and then briefly (about 0.45 s) moves focus to an off-screen transparent helper window and back, so the running game rebinds its DualSense haptic audio and vibration starts without a manual minimize. During that pulse the game window is held topmost, so a fullscreen or borderless game does not reveal the Tray, browser or other windows behind it; no visible window switch or minimize is left on screen. Keep **Steam Input disabled** for the game (see Issue A). If vibration is still missing on a long-lived game process, switch to another window and back once, or restart the game.
4. When you turn **Force continuous activation** off, the bridge restores HidHide. For a manual bridge the engine leaves the shutdown USB reconnect to the Tray; once the game window is foreground again and has settled for about 1.2 s, the Tray runs the elevated `reconnect-physical-controller` helper once, which finds the connected Apex and cycles its USB port. The still-running game then receives a single clean physical-controller arrival and resumes control after a few seconds. The helper may ask for UAC once; no window is minimized and the start focus pulse is not repeated on stop. Direct/CLI bridge stops still use the engine's own shutdown reconnect.

The elevated helper is also used by `ApexSenseBridgeTray.exe --force-always-on`. Detection and prepared-launch sessions do not request it, because they isolate the controller before or as the game starts. For Bluetooth or a hub that cannot be cycled, the helper falls back to restarting the physical HID/XInput nodes; if a running game still does not reacquire the pad, restart the game or Steam. A game process that has been through many rapid bridge on/off cycles can also leave its controller stack stuck; restarting the game restores the clean behavior.

**Fallback: start the bridge first, then restart Steam.** Use this if the game or Steam still lists both pads after the automatic handoff:
1. Exit Steam completely (**Steam** ➔ **Exit**) and make sure its icon is gone from the notification area.
2. In the Tray, enable **Force continuous activation** and wait for **Bridge ready** / **Bridge active**.
3. Start Steam again and keep **Steam Input disabled** for the game (see Issue A).
4. Launch the game. Turn **Force continuous activation** off when you are done.

If the duplicate input still appears after this exact order, attach the automatic report and a screenshot of `joy.cpl` taken while the session is active (see [section 9](#9-what-to-attach-to-a-bug-report)). One user also reported the duplicate returning every time the controller disconnected and reconnected while Steam was running; the cause there has not been confirmed.

---

### Issue F: The Bridge Turns On and Off Repeatedly While the Game Starts

**Symptoms:** while a game is starting, the Tray status flips several times between active and idle, the virtual DualSense connects and disconnects, and in-game prompts or button labels flicker between DualSense and Xbox styles. One user saw it calm down once the game had fully loaded and had focus, and also saw the physical and virtual controllers behave as if both were active (LT not working, laggy camera).

**What is known:** the loop was reported with Automatic detection on some Unreal Engine titles. The exact cause has not been confirmed; the workaround below avoids relying on Automatic detection.

**Workaround one user reported as effective (not guaranteed):**
1. In the Tray Dashboard, select the game. Under **Game executable (optional)**, choose the game's actual executable instead of **Automatic detection**: pick it in the list if it appears there (*learned*), or use **Choose an .exe file…**.
2. Unreal Engine games typically start from a small `<Game>.exe` in the install folder, while the real game process is `<Game>-Win64-Shipping.exe` in a `Binaries\Win64` subfolder. To find the real process, start the game, open Task Manager ➔ **Details**, right-click the game's process ➔ **Open file location**.
3. Restart the game.

Enabling **Force continuous activation** before launching the game (Issue B) keeps the virtual DualSense plugged in during startup and is another way to avoid the flip-flopping.

**If it still loops, attach:** `tray_bridge.log` and `tray_detection.log` covering one launch, the names of the game's processes in Task Manager ➔ **Details** during startup, a screenshot of the Tray status while it flips, and the automatic report (see [section 9](#9-what-to-attach-to-a-bug-report)).

---

### Issue G: The Controller Was Switched Off or Unplugged During a Game

**What should happen (APEX 4 and APEX 5):** the Tray shows **Waiting for controller**, the game keeps its virtual DualSense (it receives a neutral input and does not see a disconnection), and when you switch the controller back on the bridge reattaches by itself within a few seconds. You do not need to restart the game or the bridge. The bridge waits 10 minutes by default.

**If it did not come back:**
1. Switch the controller on with the same connection as before (the same receiver or the same cable). Another APEX connected at the same time cannot take over the session: with several controllers only the one the bridge was using is accepted.
2. Close Flydigi Space Station if it is running; it competes for the controller's vendor interface while the bridge asks it to identify itself.
3. Check `tray_bridge.log` for lines starting with `Physical APEX lost`, `Waiting for the physical APEX:` (the last reason shown) and `Physical APEX reattached`. A message about controller isolation means HidHide did not accept the returning controller; the bridge then stops instead of exposing it to the game.
4. After 10 minutes without the controller, after more than six losses within 10 minutes, or on an APEX 6 Pro, the bridge stops as before; use **Resume bridge** in the Tray and restart the game if it does not pick the new DualSense up.

`bridge-triggers --reattach-seconds N` changes the wait (0 to 3600 seconds); `0` disables the automatic reattachment. The telemetry file reports `physical_reattaches` and `physical_lost_ms`.

---

### Issue H: Games That Only Accept Controllers Through Steam Input (Monster Hunter Wilds)

**Symptoms:** the Tray detects the game and the bridge is active, **Wireless Controller** responds in `joy.cpl`, but the game reacts to no button, stick, rumble or trigger. With Steam Input disabled, no controller works in the game at all, with or without ApexSenseBridge.

**Cause:** a few games read controllers only through Steam Input, not directly from Windows. [PCGamingWiki](https://www.pcgamingwiki.com/wiki/Monster_Hunter_Wilds) lists Monster Hunter Wilds this way ("Steam Input API is required", for Xbox, PlayStation and other controllers alike), and Steam community users report that even an Xbox controller does nothing there with Steam Input off. Its adaptive triggers and haptic feedback also go through Steam Input (USB only). Disabling Steam Input, the usual advice in [Issue A](#issue-a-steam-input-is-overriding-the-dualsense-most-common), therefore leaves such a game with no controller.

**What you can try (not validated with ApexSenseBridge yet):**
1. Exit Steam completely (**Steam** ➔ **Exit**).
2. In the Tray, enable **Force continuous activation** and wait for **Bridge ready** / **Bridge active**, so that Steam only sees the virtual DualSense (see [Issue E](#issue-e-steam-shows-both-the-physical-controller-and-the-virtual-dualsense)).
3. Start Steam again. In the game's **Properties** ➔ **Controller**, set the override to **Enable Steam Input**.
4. Launch the game. Under **Options** ➔ **Controls** ➔ **Controller Button Icons**, pick the DualSense icons yourself; the game does not detect the controller type.

Steam then reads the virtual DualSense and passes it to the game, so buttons and sticks should work. Whether the game's adaptive triggers and haptics reach your APEX this way has not been confirmed: a first test on an APEX 6 Pro (issue #85) gave working buttons and sticks but no vibration at all, so do not expect adaptive triggers or haptics in this mode yet. If you try it, please report what works on the GitHub issue, with `tray_bridge.log`.

Monster Hunter: World and Monster Hunter Rise are not in the catalogue and offer no adaptive triggers or haptic feedback (PCGamingWiki): World uses Xbox (XInput) controllers and DualShock 4, Rise uses Xbox controllers and accepts PlayStation controllers only through Steam Input. The bridge does not help there; leave **Force continuous activation** off and do not add their executables, so the game keeps using your physical APEX directly.

---

### Issue I: APEX 5 Start Fails With "did not retain the requested physical-input routing"

**Symptoms:** the session never becomes ready, `tray_bridge.log` shows `Could not restart the Apex 5 physical input stream after transport refresh: The Apex 5 did not retain the requested physical-input routing`, and after two identical failures the Tray pauses automatic starts for the game (code 8).

**What it means:** on an APEX 5 the bridge needs both the ordinary controller data and the raw (vendor) data stream, which carries the independent LT/RT values and motion. When the startup snapshot shows one of them off, the bridge turns both on, then reads the setting back. This error means the controller acknowledged the command but the read-back still showed the old routing. The bridge then closes the virtual DualSense, makes the physical controller visible again and restores the original routing, so nothing is left behind by the failed start. The cause has not been confirmed. Another program that changes the same setting (Flydigi Space Station, Flydigi X-Haptics) is one possibility, and so is a firmware or receiver that refuses the change.

**What to try:**
1. Close Flydigi Space Station and X-Haptics completely (Task Manager ➔ **Details**: no `SpaceStationService.exe`, `XHaptics.exe` or `x-haptic-engine-fusion.exe`), then start the game again or click **Retry**.
2. Unplug and reconnect the receiver or cable, then retry.
3. If it still fails, attach the full `tray_bridge.log` (see [section 9](#9-what-to-attach-to-a-bug-report)). The line `Apex 5 input transport snapshot:` from the failed start shows the routing the controller reported before the change. From 1.1.0 the error itself also shows the values that were requested and the values read back.

If Steam showed two controllers with doubled input during a session that did start, see Issue E.

---

## 3. Step-by-Step Hardware & Virtual Controller Validation (`joy.cpl`)

If a game is not responding, follow this quick diagnostic flow to determine whether the issue is with ApexSenseBridge/Windows or isolated to the game itself:

1. **Start the Virtual Controller:**
   - In ApexSenseBridge Tray, enable **Force continuous activation**.
   - Ensure the tray says **Bridge active**.
2. **Open the Windows Game Controller Control Panel:**
   - Press <kbd>Win</kbd> + <kbd>R</kbd>, type **`joy.cpl`**, and press <kbd>Enter</kbd>.
3. **Verify the Device List:**
   - You should see **Wireless Controller** (the virtual DualSense device).
   - *(Note: Your physical Flydigi controller should be hidden by HidHide while the bridge is active).*
4. **Test Inputs:**
   - Click on **Wireless Controller** ➔ **Properties**.
   - Move your APEX sticks and press buttons.
   - **Result Analysis:**
     - **If inputs move in `joy.cpl`:** ApexSenseBridge, the drivers, and Windows are operating perfectly. The issue is inside the game (e.g., Steam Input enabled, in-game controller settings disabled, or game launch timing).
     - **If inputs do not move in `joy.cpl`:** Verify that no other software (like Flydigi Space Station in exclusive mode) is locking the physical device.

---

## 4. HidHide Behavior and Controller Hiding

### Why is "Enable device hiding" unchecked in the HidHide Configuration Client?
> [!NOTE]
> **This is normal and intentional!**

- When no bridge session is active, ApexSenseBridge leaves "Enable device hiding" unchecked so you can use your APEX as a standard Xbox/XInput controller in Windows or non-DualSense games.
- When an active bridge session starts, ApexSenseBridge **automatically enables HidHide** to hide the physical controller from the game (preventing double-input) and maps it exclusively through the virtual DualSense.
- If Flydigi Space Station is installed, ApexSenseBridge keeps its installed
  `SpaceStationService.exe` mapping service authorized through HidHide. Rear-button
  keyboard/mouse shortcuts configured in Space Station therefore remain available
  while the physical gamepad and Space Station's duplicate DualSense/XInput
  gamepad proxies stay hidden from the game.
- Run either the standalone Tray automation or the Playnite automation for a
  game. ApexSenseBridge prevents two simultaneous engine sessions, but using a
  single owner avoids duplicate notifications and ambiguous lifecycle events.
- When the game exits, ApexSenseBridge automatically restores the previous HidHide state.
- If HidHide was already active before the session (cloaking enabled by hand in HidHide Client, or inverse mode set by another tool), the bridge snapshots that configuration, takes it over for the session and restores it when the session ends, including crash or reboot recovery. A notice is written to the bridge log. Your manual configuration is preserved: if it hides the physical gamepad, the gamepad stays hidden outside sessions until you turn cloaking off or unhide it in HidHide Client.

### Why M1–M4 do not appear as separate buttons in a game

The virtual controller is a standard DualSense, whose input report has no four
independent Flydigi rear-button fields. HidHide whitelisting lets Space Station
continue reading the physical APEX, but it does not add new controls to the
virtual DualSense descriptor.

Assign M1–M4 in Flydigi Space Station to standard controller buttons or
keyboard/mouse inputs. Those configured mappings remain usable in game while
ApexSenseBridge is active. Leaving them as unassigned independent "extra
buttons" will not make them appear in a game's binding menu.

### Rear Buttons (M1–M4) Do Nothing in an Emulator or PC Port

**What the bridge forwards** (checked in the source):
- Sticks, triggers, D-pad, face and shoulder buttons, stick clicks, View and Menu come from the controller's *mapped* gamepad state. A rear button that Space Station assigns to one of these standard buttons therefore reaches the virtual DualSense as that button.
- The bridge decodes no rear-button field from the Flydigi vendor stream it also reads (motion, battery, PS button), so M1–M4 never appear as separate buttons.
- A rear button assigned to a keyboard key, mouse button or macro is not handled by the bridge. Flydigi's `SpaceStationService.exe` produces those inputs itself and stays authorized in HidHide so it can keep reading the controller.

**Decision tree:**
1. Open Space Station and check what the rear button does.
   - *Nothing, or its default:* there is nothing to forward. Assign it a gamepad button (step 2) or a key (step 3).
   - *A gamepad button:* go to step 2.
   - *A keyboard key, mouse button or macro:* go to step 3.
2. **Gamepad-button mapping.**
   1. Enable **Force continuous activation**, wait for **Bridge active**, open `joy.cpl` ➔ **Wireless Controller** ➔ **Properties** and press the rear button.
   2. If a button lights up, the bridge forwards it. If the game or emulator still ignores it, open its own binding screen and make sure it reads the controller as a DualSense (not through Steam Input or an XInput layer) and supports that button.
   3. If nothing lights up, the rear button is not producing a standard gamepad button. Check that the assignment is saved in the profile that is active on the controller, then test again. Then close Space Station and test once more: the source treats the controller's own mapped state as authoritative, so the result should not change, but this has not been verified for every mapping. Tell us if it does change.
3. **Keyboard or mouse mapping.**
   1. Space Station must be running (`SpaceStationService.exe` in Task Manager), because it generates the keystrokes. Test in Notepad: the key should appear when you press the rear button.
   2. The game must accept keyboard or mouse input while a controller is in use. Many emulators and PC ports bind the keyboard separately, switch every prompt to the keyboard after a key press, or ignore the keyboard while a gamepad is the active device. A game that reads only the DualSense never sees these keys: use a gamepad-button mapping (step 2) instead.
   3. Bind the key in the game's own keyboard bindings.
4. Space Station's duplicate DualSense and XInput gamepads are hidden from games on purpose, so they are not a workaround.

**When reporting a rear-button problem, tell us:**
- The game, emulator or port and its version, and how it reads controllers (SDL, DirectInput, XInput, Steam Input).
- What each rear button is assigned to in Space Station (a screenshot of the mapping page) and which onboard profile is active.
- Whether the same assignment works in that game with the bridge off (physical pad visible).
- What `joy.cpl` shows with the bridge active (step 2.1) and whether Space Station was running.
- Cable or receiver, plus `tray_bridge.log` and the automatic report ([section 9](#9-what-to-attach-to-a-bug-report)).

### Minecraft/Controlify shows duplicate or frozen controllers

Version 0.6.2 isolates Space Station's verified GeniTech gamepad root together
with its DualSense and XInput children, including proxies created after the
bridge starts. It also prevents the Tray and Playnite extension from replacing
each other's running engine session.

1. Restart Windows after installing USBip 0.9.8.0.
2. Use either the standalone Tray or Playnite as the automation owner, not both.
3. Enable **Force continuous activation** before starting CurseForge or
   ATLauncher, then wait for **Bridge active**.
4. In `joy.cpl`, verify that **Wireless Controller** responds before Minecraft
   starts. Controlify should receive only the ApexSenseBridge virtual DualSense.
5. If input still freezes, preserve the ApexSenseBridge log and record the
   controller list shown by Controlify before and after Minecraft loads.

### `Opening the HidHide control device` / Windows error 5

ApexSenseBridge retries short-lived access conflicts automatically. If access is
still denied, close the HidHide Configuration Client, restart Windows, and try
again. If the same error returns immediately after the restart, repair or
reinstall HidHide 1.5.230 before changing its device list manually.

### Restoring Controller Visibility After an Unexpected Crash
If the PC lost power or a game crashed unexpectedly while the controller was hidden:
- Click **"Restore controller visibility"** (*Restaurer la visibilité*) in the Tray app.
- Or run in Command Prompt / PowerShell:
  ```cmd
  ApexSenseBridge.exe restore-controller-visibility
  ```

### Space Station web app cannot see the controller during a bridge

While the bridge runs, HidHide hides the physical APEX from games. Browsers
that host the Flydigi Space Station web configuration app through WebHID are
added to the session's temporary HidHide whitelist: running Firefox, Edge,
Chrome, Brave, Opera, Vivaldi, Chromium, LibreWolf, Waterfox and Floorp
processes, plus standard installations of those browsers (including Yandex
Browser), are allowed to see the controller. The original whitelist is
restored when the bridge stops.

If Space Station still shows no gamepad while the bridge is **Ready**:

1. Reload the Space Station page (or close the tab and open it again). A tab
   opened before the bridge started can keep an old WebHID permission.
2. Check `tray_bridge.log` for `Notice: WebHID browsers (N) are allowed to see
   the controller during this session`. `N = 0` means the running browser was
   not recognized as a standard installation.
3. For a portable or renamed browser, add that browser's `.exe` manually in
   **HidHide Configuration Client → Applications** while the bridge is stopped.
   The bridge preserves unrelated application entries in the whitelist.
4. If the tab still does not see the pad, restart the browser once; closing
   Flydigi's native service or X-Haptics is not required for WebHID.

Space Station can configure the pad during a bridge session, but the game
still receives input only through the virtual DualSense.

### XInput device shows a problem code (Code 28) after rebooting with the bridge active

After a reboot that happened while the bridge was active, the Tray may report
that it could not identify the HID gamepad and USB game interfaces of the
selected APEX. Device Manager shows the Apex XInput interface (for example
`USB\VID_37D7&PID_2502&MI_00\...`) with a yellow warning, Code 28
(`STATUS_PNP_NO_COMPAT_DRIVERS`), and `pnputil /restart-device` says the device
is pending a system restart. Windows may also have updated the `xusb22` driver
while the previous session was active.

The bridge cannot hide a partial controller group, so it refuses to start until
the XInput interface and its HID gamepad node are healthy again. Fix it in this
order:

1. Stop the bridge and close the Tray (or let Windows shut down normally; since
   `audio.8` the Tray stops the bridge synchronously on shutdown/logoff so
   HidHide and the temporary APEX profile are restored).
2. **Restart Windows.** A pending restart for the XInput driver cannot be
   cleared with `pnputil /restart-device` or by removing and rescanning the
   device.
3. After the reboot, plug the 2.4 GHz dongle into another USB port or unplug
   and replug it, then wake the controller. If the controller was wired, use
   the dongle or another cable.
4. Check Device Manager → **Xbox 360 Peripherals** / **Human Interface
   Devices**: the XInput entry should have no warning, and an
   `HID\VID_37D7&PID_2502&IG_*` gamepad node should exist. Then start the Tray
   again.

If the warning survives a reboot and a dongle replug, reinstall the Flydigi
driver (or let Windows reinstall the Xbox 360 controller driver) before
retrying. Do not leave HidHide cloaking on while repairing the driver: with
cloaking active the physical controller stays hidden when Windows binds it.

### Flydigi Space Station 4 desktop page keeps refreshing

Space Station 4's desktop app and `SpaceStationService` run the controller
through the same vendor HID interface as the charging-dock helper. Every
`0xA1` profile-status reply makes the service queue `DeviceConnectionChanged`,
which the Electron page renders as its top-right loading spinner and a page
reload. With a helper that polled the profile every second, the spinner was
visible most of the time on an APEX 5; with a 5 s poll it still appeared every
5 s.

On APEX 5 the current helper avoids this: while `Flydigi Space Station.exe` is
running it does not query the controller periodically. It follows the app's own
`ApplyOnboardConfig` entries in
`C:\Program Files\Flydigi Space Station\Logs\service_log_*.txt` and updates the
dock from the applied `cfgId`; an apply without `cfgId` (and the first read
when the helper starts) causes one profile read, and a 10 s fallback read is
used only if the service log cannot be found.

On APEX 6 Pro the helper keeps its normal 1 s profile polling even while Space
Station 4 is open: APEX 6 profile replies do not make the service emit a page
refresh (measured 0 % spinner over 20 s), and APEX 6 slot switches are not
written to the `ApplyOnboardConfig` log. The event-driven mode is intentionally
APEX 5-only for that reason.

If the page still refreshes on APEX 5:

1. Make sure the updated engine is deployed (`ApexSenseBridge.exe` next to the
   Tray). In `%LOCALAPPDATA%\ApexSenseBridge\logs\dock_profile.log`, look for
   `Space Station desktop detected; watching its service log for profile
   switches.`
2. If the log says `service log not found; polling the active profile every 10
   s`, Space Station is installed elsewhere or the log directory is unreadable.
   Send that line with your Space Station version and installation path; the
   fallback still works but refreshes the page every 10 s.
3. Tray identity probes, diagnostics and the open dock preset editor pause the
   helper without sending `0xA1`, so they should not refresh the page. If the
   spinner appears only when opening a profile or changing a setting, that is
   Space Station's own update, not the helper.
4. Closing the Space Station desktop app stops the event-driven mode and the
   helper returns to 1 s polling; the web Space Station in a browser does not
   listen to the service's `DeviceConnectionChanged` events.
5. With the desktop app open, switching the profile on the controller hardware
   itself (not in the app) is picked up when the app closes or the helper is
   restarted; switching in the app is followed immediately.

### Charging dock does not show the active profile preset or digit

Presets are available on a Flydigi Charging Dock 2 Pro with an APEX 5 or
APEX 6 Pro. Check, in order:

1. **Параметры → Зарядная док-станция → Показывать активный профиль на
   зарядной док-станции** must be on. The card is hidden for APEX 4 and when
   no controller is detected.
2. The dock only shows the preset while its custom lighting mode is ours. A
   lighting preset, animation or uploaded material chosen in Flydigi Space
   Station replaces the preset; switch back to the profile or change the
   profile once, or click **Показать на доке** / toggle the Tray setting off and
   on to redraw it.
3. The helper polls the active profile about once a second when Space Station's
   desktop app is closed (and the bridge engine every 4 s during a session).
   With the Space Station 4 desktop app open on APEX 5 it follows profile
   switches from the service log instead (see the previous section); on
   APEX 6 Pro it keeps polling every second. Allow a few seconds after
   switching the slot in Space Station, on the controller or in the Tray.
   With the bridge active, a temporary per-game slot is shown and the original
   slot returns when the session ends. When the gamepad is powered off or out
   of range, the **«Выкл»** profile preset is shown instead (within a few
   seconds during a bridge); if «Выкл» has no preset, the last preset remains.
4. A "Про" bank slot is shown as 1–4, like the "База" bank; the dock does not
   distinguish the bank.
5. Check `%LOCALAPPDATA%\ApexSenseBridge\logs\dock_profile.log` for
   `active profile slot N -> preset K shown on the charging dock` (or
   `(built-in digits)` when `dock_presets.bin` is missing/invalid),
   `has no dock preset assigned; the dock is dark`, `helper waiting for dock`,
   `dock upload failed` or `Space Station desktop detected`. Engine updates
   during a session also appear in `tray_bridge.log` as `dock_profile:
   bridge: ...`.
6. Reconnect the dock if the log says it is missing; the helper redraws the
   preset when the dock returns. A Tray restart also redraws it.
7. If a custom preset is not shown, open **Редактор пресетов…** and check its
   **Показывать для профиля** assignment. The active profile selects exactly
   one preset; assigning a preset to a profile replaces the previous preset
   there. An onboard profile 1–4 assigned to **Не привязан** is intentionally
   dark. The fifth profile **«Выкл»** is shown when the gamepad is powered off
   or not connected; if it has no assigned preset, the dock keeps the last
   preset shown. Standard presets are mapped to profiles 1–4 and «Выкл» by
   default, so a newly added custom preset is not shown until it is assigned or
   previewed with **Показать на доке**.
8. The preset editor pauses the helper while it is open and restores the active
   slot's preset when closed. **Показать на доке** uploads the saved selected
   preset directly (`ApexSenseBridge.exe dock-show-preset <1..N>`) and can show
   an unassigned preset temporarily. While a bridge session is active, the
   engine's 4 s sync may redraw the active slot's preset after a preview.
9. If `%LOCALAPPDATA%\ApexSenseBridge\dock_presets.bin` is missing or malformed,
   the helper and engine use the five built-in presets (digits 1–4 and the
   amber/red «Выкл» power symbol) and the editor rewrites the file from its
   defaults when opened (a malformed copy is kept as
   `dock_presets.bin.bad`). Old version-1 files are migrated automatically;
   the helper log says `controller off (slot 5) -> preset N` when the Off
   profile is shown.
10. **Animation controls:** the **Анимация** card in the editor has a visible
    toolbar — **Загрузить анимацию…**, **Добавить кадр**, **Удалить кадр** and
    **Проиграть** — with the frame-delay slider below it. **Удалить кадр** is
    disabled while the preset has one frame; **Проиграть** needs at least two
    frames. If those buttons are missing or hidden under the footer, an older
    Tray build is running; replace `ApexSenseBridgeTray.exe` with the current
    build. Animation works in every preset, including the five standard ones.
11. **Imported GIF/image animation:** only animated **GIF** provides multiple
    frames; PNG/JPG/JPEG/BMP are static images (one frame). GIF frames and
    delays are read from the file (constant delays map directly; varying
    delays are averaged); transparent/near-black pixels leave the LED
    off; the image is cover-fitted into the triangle. Importing sets the preset
    brightness to 100 %. A GIF with more frames than the 48-frame dock limit is
    shortened while preserving its total length (the status line reports, for
    example, `60 → 40 frames × 60 ms`). Importing into a standard preset 1–4
    maps it to the matching profile slot automatically only when the preset and
    that slot are free; an existing custom preset on the slot is kept, and a
    custom preset must be assigned to a profile slot (or previewed with
    **Показать на доке**). **Показать на доке** status reports the frame count,
    brightness and delay, for example `Showing dock preset 2 (6 frames,
    brightness 100, 100 ms)`.
12. **GIF position (centring an off-centre animation):** after loading a
    GIF/image, the **Положение GIF** row appears under the frame toolbar.
    Turn on **Перемещать GIF** and left-drag on the matrix, or use the X/Y
    sliders (±100 % of the image size) and **Масштаб** (50–300 %); **Центр**
    restores the cover fit centred in the triangle. Frames are re-rendered from
    the decoded GIF as you move it, and the source file path plus X/Y/scale are
    stored in `dock_presets.bin` (a trailing block ignored by the helper and
    engine), so reopening the editor restores the same position. If the source
    file was moved/deleted, the saved frames are shown and the position row is
    hidden with a note; load the file again to reposition it. Painting pixels,
    fill/clear, digit insertion or adding/deleting frames drops the GIF source
    link and keeps the current frames as manual LED frames.
13. **Frame list colour during playback:** clicking **Проиграть** used to
    disable the frame list, and WPF's disabled ListBox template turned it
    white. The list now stays dark and enabled; clicking another frame stops
    playback and selects that frame. If the list still turns white, an older
    Tray build is running.
14. **Sharing a profile with a friend (export/import):** select the preset
    (for example your custom preset on profile 3), click **Экспорт профиля…**
    and send the resulting `.asbdockpreset` file. The friend opens **Редактор
    пресетов…**, clicks **Импорт профиля…**, selects the file and answers the
    question: **Да** adds the preset and shows it for the same profile number
    (the friend's previous preset for that slot stays in the list but is no
    longer shown on the dock), **Нет** adds it unassigned so it can be assigned
    manually, **Отмена** imports nothing. Imported presets are added as new
    custom presets and never overwrite existing ones; a name clash gets an
    `(импорт)` suffix. The file contains only the rendered LED frames and
    metadata — not the original GIF file — so GIF position controls are
    available for the imported preset only after loading the GIF again. The
    format is JSON (`format: ApexSenseBridge.DockPreset`, `version: 1`); a
    malformed, wrong-format or too-large file is rejected with an error and
    nothing is imported.
15. **Preview colours look different from the dock:** the dock drives its LEDs
    from linear values, so a raw `255,31,31` (`#FF1F1F`) looks pink on the dock
    while the same numbers look red on an sRGB screen. The editor now converts
    the visible sRGB colour picked in the palette/RGB fields into linear drive
    bytes when painting, and converts stored bytes back to sRGB for the canvas;
    `#FF1F1F` therefore previews pink and pure red `#FF0000` stays red, matching
    the dock. Brightness is physical: **100 % is the dock maximum** (protocol
    byte 60), so the old default "60 %" now shows as 100 % and is not dimmed in
    the preview. The brush swatch and RGB fields show the visible colour; the
    **Яркость** slider redraws the preview immediately. If the preview still
    differs noticeably from the physical dock, check that the preset was saved
    and uploaded with **Показать на доке** (Space Station can overwrite the dock
    until the next upload).
16. **Replacing a group of colours without repainting:** turn on **Заменить
    цвет** under the pixel matrix. Left click an LED to select all LEDs of its
    colour group within the **Допуск цвета** slider (0 = exact, default ±16);
    click more LEDs to add more groups, or press **Все цветные** to select every
    lit LED of the current frame. Right click an LED removes its group;
    **Снять выделение** clears everything. Pick the new colour with the
    palette/RGB/HEX brush controls, then press **Заменить на цвет кисти**.
    The replacement applies only to the current frame and makes the frames
    independent of an imported GIF source, like painting does.
17. **Drawing and editing mistakes:** use **↶** / **↷** or **Ctrl+Z** /
    **Ctrl+Y** (outside text fields) to undo/redo brush strokes, shapes,
    fill/clear, digit insertion, colour replacement, frame add/delete, import
    and reset. For larger areas pick **Кисть**, **Линия**,
    **Прямоуг.** or **Овал** under the palette and set **Толщина** 1–5;
    rectangles/ovals are filled, right-drag draws the shape in black. The
    number of stored LEDs and undo steps are reported in the status line or
    button state.
18. **Drawing a frame-by-frame animation:** draw frame 1, press **Добавить
    кадр** (it duplicates the current frame), tweak it, turn on **Показывать
    предыдущий кадр** (English UI: **Onion Skin**) to see the previous frame as
    a dim ghost on unlit LEDs, and repeat. **Проиграть** previews the loop;
    **Сохранить** and **Показать на доке** upload it. **Отменить** returns to
    the previous frame/state; the campfire generator from earlier development
    builds has been removed.
19. **A profile digit flashes for a second while charging / the charging
    animation is interrupted:** with Space Station's **Дисплей батареи**
    (Battery display) enabled, the dock plays its own charging animation while
    the wireless controller charges. The bridge and the helper now detect the
    controller's charging state and pause automatic dock preset uploads (and
    close the dock handle) for the whole charging period; when charging ends
    the active profile's preset is restored. Logs show `dock preset uploads
    paused so the charging animation can play.` / `controller charging ended:
    resuming dock preset sync.` A wired controller's charging/full state is
    ignored because it is not dock charging. **Показать на доке** in the editor
    is still an explicit one-shot upload.

If a preset is upside down or hard to read, the dock's physical orientation and
the LED row layout are fixed; the editor and built-in digits use the default
upright triangle with rows 14, 15, 16 … 3 from the top. Do not leave Space
Station's own effects running on top of the custom mode if you want the preset
visible.

<a id="dual-bridge-mode-experimental-both-controllers-or-only-one"></a>

### Dual-bridge mode (experimental): both controllers or only one

**What it does.** With **Dual bridge (experimental)** (**Два моста (эксперимент)**)
turned on, ApexSenseBridge launches the engine command `bridge-dual`. With two
connected APEX controllers (for example an APEX 5 and an APEX 6 Pro) it bridges
both: each physical controller drives its own virtual DualSense, and the Tray
status shows the combined model names (for example `Apex 5 + Apex 6 Pro`). With
one controller it falls back to a single bridge (one virtual DualSense); with
more than two it refuses to start. This is an experimental fork-only feature,
**on by default in the experimental dual-bridge build**; the toggle still lets
you turn it off and return to a single bridge. This build is published as the
**`v1.2.0-11` pre-release**; the dual-bridge mode is a fork-only experiment, not
part of upstream 1.2.0.

**If only one controller is bridged or the second virtual DualSense is missing:**

1. Check the toggle: **Settings → Experiment → Dual bridge (experimental)**
   (*Настройки → Эксперимент → Два моста (эксперимент)*) or the Home tile
   **Два моста (эксперимент)**. It is on by default in this build. The Settings
   row only changes the mode for the next session; the Home tile also starts
   or restarts a forced manual dual session, and turning it off stops that
   session. Turning the toggle off returns the next session to the normal
   single bridge.
2. Confirm both controllers are connected and enumerated: check the controller
   badge in the top bar and **Test APEX**. Connect them over USB or their
   2.4 GHz receivers. With only one connected controller the single-bridge
   fallback is intentional; with more than two the engine refuses: unplug the
   extra controller(s), or turn dual mode off and pick one with the controller
    badge. Any supported pair works: two APEX 5, two APEX 6 Pro, or APEX 5 +
    APEX 6 Pro. For identical models the children use mapped HID/vendor trigger
    input instead of XInput because XInput slot matching is ambiguous; on an
    APEX 6 Pro pair the log shows `apex6-hid+vendor-triggers+vendor-imu` and a
    warning `Apex 6 XInput triggers unavailable ... LT/RT come from the mapped
    HID and vendor streams`, which is expected. Their virtual DualSense
    serial/MACs include a discriminator from the HID instance path so Steam sees
    two distinct controllers; names for identical models can reset if a pad is
    moved to another port. Verify triggers, sticks and vibration on both pads
    after starting a same-model pair.
3. Wait longer on startup: the dual supervisor starts the children one after
   the other, and the Tray allows 30 s extra. A manual dual session can take
   roughly 105 s with the manual reconnect allowance. Check
   `%LOCALAPPDATA%\ApexSenseBridge\logs\tray_bridge.log` for
   `Starting dual bridge:`, the `[C0 ...]` / `[C1 ...]` child lines and the
   engine's `Dual bridge ready: ...` line.
4. In `joy.cpl` you should see **two** virtual DualSense controllers while both
   are bridged. A game that only uses the first controller, or only supports a
   single local player, ignores the second one; that is a game limitation, not
   a bridge failure.
5. When two controllers are bridged, if one controller is switched off,
   unplugged or falls asleep during the session, its child exits and the
   supervisor stops the other bridge too; the pair ends. In-session reattach is
   disabled in two-controller mode and there is no Tray mid-session recovery:
   stop and restart the bridge (and the game, if it does not reacquire a
   controller). With only one controller connected (the single-bridge
   fallback), the normal single-bridge reconnect/reattach behavior applies.
6. Features that do not work in dual mode: physical reconnect/reattach around
   bridge start/stop and live tuning are unavailable in `bridge-dual` (Tray
   sliders are saved and apply to the next session). While two controllers are
   bridged, audio routing (speaker/microphone), Flydigi Charging Dock 2 Pro
   sync/presets, APEX onboard profile switching, RGB lightbar sync and the
   trigger-effect trace log are also disabled, and the per-game APEX profile
   slot is ignored. RGB lightbar sync itself still works per model: both
   children receive their model's calibration (including its Lightbar sync
   setting), and only the global `--sync-lightbar` flag is stripped. With one
   controller the fallback keeps audio routing, dock sync, profile switching,
   RGB lightbar sync and trigger trace logging.
7. The Home page has a dual-bridge tile next to the manual bridge tile and
   Settings has an **Experiment** section; if the toggle, its hint or the
   **Experiment** section is missing, an older Tray build is running. Replace
   `ApexSenseBridgeTray.exe` with the current build.
8. If a dual session was killed, run `ApexSenseBridge.exe bridge-dual --restore`
   to recover both the dual-isolation snapshot and any single-controller
   snapshot; `restore-controller-visibility` (used by the installer/updater)
   also checks the dual snapshot. The next `bridge-dual` start also recovers a
   stale dual snapshot.
9. **Steam shows only one controller.** Earlier dual builds gave both virtual
   DualSenses the same default pairing MAC/serial (the in-process libVIIPER C
   API bypasses the TCP API's serial dedupe), so Steam logged `Ignoring
   PlayStation controller due to duplicate serial number`. The current build
   passes a unique serial and pairing MAC to each virtual DualSense. In
   `D:\Steam\logs\controller.txt` (or your Steam `logs\controller.txt`) both
   virtual pads should now be opened without that message, each reserving its
   own XInput slot. **Start the dual bridge before Steam, or restart Steam once
   the bridge is ready**; a Steam instance that was already holding the
   physical pads can keep them listed beside the two virtual DualSense pads
   until it restarts. If the old build is still running, replace
   `ApexSenseBridge.exe` (and `libVIIPER.dll` if it differs) with the current
   experimental folder and start the bridge again.
   The virtual identity is now stable per physical controller, so names and
   configs set in Steam survive bridge restarts. If only one controller is
   visible at bridge start, the supervisor waits up to 8 seconds for the second
   one to re-enumerate before falling back to one bridge; after restarting a
   controller, wait until both appear in `ApexSenseBridge.exe list` before
   starting the bridge.
10. **A controller vibrates continuously.** Flydigi X-Haptics
    (`xHaptics Engine.exe`) is a separate audio-haptics engine that competes
    with the bridge for the APEX 6 Pro voice coils; the engine logs a warning
    when it is running. Stop the bridge, close X-Haptics (and Space Station if
    needed), then run `ApexSenseBridge.exe clear 1` for the APEX 6 Pro (`clear
    0` for the APEX 5); `clear` also zeroes XInput rumble on all four slots.
    If it still vibrates, switch the controller off and on (or unplug/replug
    the receiver) to reset the voice coils, then start the bridge only after
    X-Haptics is closed. A new dual session clears latched Apex 6 voice-coil
    state before enabling haptics, but Steam's "send vibration test" for the
    APEX 6 Pro can still latch the voice coils in the experimental dual path:
    stop the bridge, close Steam, run `clear 1`, and power-cycle the pad if it
    keeps vibrating. After a bridge stop, Steam may hold the physical pad as an
    XInput controller; closing Steam releases it.
11. **In a game, only the first controller vibrates.** Games such as Fortnite
    read input from both controllers but send rumble only to the primary one
    (XInput slot 0 = the first virtual DualSense, usually the Apex 5). The
    bridge mirrors that rumble to the second controller when the second one
    received no rumble of its own; the log shows
    `Dual rumble mirroring enabled (slot 0/1)` and the report summary contains
    `mirrored_rumble_updates` / `apex6_mirrored_rumble_updates`. In a local
    two-player game the idle second pad also mirrors player 1's rumble; start
    `bridge-dual` with `--no-rumble-mirror`, or turn off **Mirror rumble to
    both controllers (dual)** in **Settings → Experiment**, to disable
    mirroring. Also check the Apex 5 vibration strength in the Tray (a low
    value such as 20% makes it
    much weaker than the Apex 6 Pro), and note that Steam's Identify / "Send
    signal" button does not send a rumble report to these virtual controllers —
    test in a game or on a DualSense web tester instead.
12. **RGB lightbar is dim or changes slowly.** The Tray's **Lightbar
    brightness** slider (0–100%, default 100%) is now the actual LED brightness;
    the value saved in Space Station is still shown in the summary but no
    longer caps the slider, so a dim Space Station profile no longer hides the
    synchronized color. On the APEX 6 Pro each color is a stored lighting write
    (begin, two chunks, commit). Its frame spacing was reduced from 220 ms to
    60 ms and the worker's post-write gap to 50 ms, so a color change takes
    roughly 0.3–0.5 s instead of about a second; `lightbar_last_write_ms` and
    `lightbar_max_write_ms` in the summary show the measured write time. Writes
    remain capped at 300 per session and each is a stored write, so this is not
    an instantaneous LED path. `test-rgb 1` can be used to check the Apex 6
    color/restore path when the bridge is stopped. Make sure "DualSense
    Lightbar sync (RGB)" is on for the detected model and that Space Station
    itself is not overriding the color.

**How to go back to a single bridge.** Turn **Dual bridge (experimental)** off
on the Home tile (this also stops a forced manual dual session) or in
**Settings → Experiment** (applies to the next session; stop a running manual
dual session if needed). An automatic game session that was already running in
dual mode keeps running until the game exits. The next session uses the normal
single-bridge `bridge-triggers` path and the controller selected with the
controller badge.

---

## 5. Driver Installation Issues, USBip Stability & Portable Version

### Windows 11 Smart App Control blocks the app

**Symptom:** Windows shows a "Smart App Control blocked ..." dialog (the exact wording depends on the Windows version and language) that names a file such as `C:\Program Files\ApexSenseBridge\ApexSenseBridgeTray.exe`. The dialog has no "run anyway" button, and a Microsoft Defender folder exclusion does not change it.

**What is known (Microsoft documentation):**
- Smart App Control (SAC) is a Windows 11 protection that is separate from Microsoft Defender Antivirus and from SmartScreen. While it is **On**, it lets code run only if Microsoft's cloud service predicts that it is safe, or if it is signed with a certificate from a certificate authority in Microsoft's Trusted Root Program. Unknown, unsigned code is blocked, and the check covers all executable files, not only downloads.
- Microsoft documents no exclusion or allow list: "There is currently no way to bypass Smart App Control protection for individual apps." A Defender exclusion is therefore not a way around it, and SAC only considers certificates issued by trusted providers, so a self-signed or test certificate does not help either.
- The ApexSenseBridge installers from 0.6.1 to 1.0.2 are not Authenticode-signed, and neither are the executables inside the 1.0.2 portable package (checked on the published files). Unsigned files carry no publisher reputation, and Microsoft's SmartScreen documentation states that their reputation has to build again with every new version, so Smart App Control can block them.
- SmartScreen's "Windows protected your PC" prompt is a different mechanism: it offers *Run anyway*, SAC does not.

**Options (your choice):**
1. Turn Smart App Control off: Windows Security ➔ App & browser control ➔ Smart App Control settings ➔ **Off**. This affects every app on the PC, not only ApexSenseBridge. Turning it off used to be permanent until Windows was reset or reinstalled. Microsoft's FAQ now says that "Recent Windows updates allow Smart App Control to be enabled without requiring a clean installation" but does not name the builds, so on an older build assume that turning it off cannot be undone.
2. Keep it on and wait for a release that is signed with a certificate from a trusted authority. Nothing in the ApexSenseBridge settings can change SAC's decision.

**What to include in a report:**
- The full path shown in the dialog (the setup, `ApexSenseBridgeTray.exe`, `ApexSenseBridge.exe`, `viiper.exe`, `libVIIPER.dll`, or one of the bundled USBip and HidHide installers), and whether the setup itself was blocked or only the installed files.
- The Smart App Control state (On, Evaluation or Off) and the Windows build shown by `winver`.
- The block events, if any: SAC is built on App Control, and Microsoft documents App Control block events as event 3077 (signature details in event 3089) in Event Viewer ➔ Applications and Services Logs ➔ Microsoft ➔ Windows ➔ CodeIntegrity ➔ Operational.

---

### Keyboard or mouse input after uninstalling ApexSenseBridge / USBip

USBip installs a device-specific USB filter driver. Removing that package can
temporarily interrupt USB devices and an incomplete upstream uninstall can
leave the Windows USB stack in an inconsistent state even though the keyboard
and mouse still work in firmware/BIOS.

- ApexSenseBridge never removes USBip, including during silent uninstall. If it
  must be removed, do so separately through Windows Settings with a recovery
  input path available, then restart Windows.
- HidHide is preserved by default. Interactive removal is a separate,
  default-No choice offered only when its fresh-install provenance, exact
  version, service and product registration are verified.
- Settings, logs, learned associations and Playnite profiles are preserved by
  default. `/REMOVEUSERDATA` is the only silent deletion opt-in and never
  authorizes driver removal.
- If HidHide removal was explicitly selected, restart Windows before judging
  device state. Do not manually delete OEM driver packages with `pnputil`.
- If keyboard/mouse input works in BIOS but not Windows, use Windows Recovery
  to enter Safe Mode or System Restore and repair/remove USBip from Windows
  Settings. Keep the ApexSenseBridge and USBip logs for diagnosis.

### Installer reports that USBip failed although `usbip-install.log` says success

Versions 0.6.0 and 0.6.1 could query an incorrectly escaped uninstall-registry
key after the bundled USBip installer returned success. This produced a false
failure and could be reported as unregistered driver remnants on the next run.
The registry verification is corrected in 0.6.2 and later.

- Do not repeatedly run the older setup or remove driver packages manually.
- If USBip 0.9.7.x is installed, uninstall it from Windows Settings and restart.
- Then run the current installer, which validates the registered 0.9.8.0 package
  and both `usbip2_ude`/`usbip2_filter` services against the correct key.

### Known Upstream `usbip-win2` Kernel Issue (Not Caused by ApexSenseBridge)
ApexSenseBridge is an entirely user-space application that communicates with the system via standard Windows APIs. To emulate a virtual DualSense controller over USB, it relies on the third-party open-source driver **`usbip-win2`**.

> [!WARNING]
> **Important clarification regarding USBip instability:**
> - Any blue screen crash (e.g. `DPC_WATCHDOG_VIOLATION (0x133)`) or kernel fault that occurs during heavy USB/IP I/O takes place strictly inside the third-party `usbip2_ude.sys` kernel driver.
> - **ApexSenseBridge does not run in kernel mode and cannot cause or prevent kernel-level memory corruption in external drivers.** This is a documented upstream issue in `usbip-win2` (see [vadimgrn/usbip-win2 issue #172](https://github.com/vadimgrn/usbip-win2/issues/172)).
> - **Why version `0.9.8.0` is used:** `0.9.7.7` can deadlock in `usbip2_ude!send`; `0.9.7.8` removes that spinlock but has a second critical memory-corruption bug. ApexSenseBridge pins the Microsoft-attestation-signed OSSign `0.9.8.0` build from commit `83bd1f78`, which contains both upstream fixes, including `4139f44`.
> - Attestation signing permits normal installation with Secure Boot but does not certify runtime stability. Keep new minidumps if the 0.9.8.0 build produces any kernel crash.
> - If you ever encounter an unexpected Windows crash, restart your PC, check `C:\Windows\Minidump`, and ensure no conflicting virtual USB tools (e.g. USB forwarding tools, old virtual bus drivers) are interfering.

---

### Installer stuck on "Uninstalling USBip..."
Upstream USBip installers can hang if an older incompatible driver version is already installed.
- **Solution:** Use the **Portable ZIP** package (`ApexSenseBridge-Portable.zip`).
- Extract the ZIP to your desired location.
- Right-click `Install-Drivers.cmd` and select **Run as Administrator**.
- The script checks and installs:
  - **`usbip-win2 0.9.8.0`**, Microsoft-attestation-signed by OSSign from upstream commit `83bd1f78`.
  - **`HidHide 1.5.230`**.
- **Restart Windows** after driver installation.
- If USBip 0.9.7.x is already installed, uninstall it from Windows Settings and restart before running the helper. Automatic in-place upgrades remain disabled because the upstream nested uninstaller can hang.
- Launch `Start-ApexSenseBridge.cmd` or `ApexSenseBridgeTray.exe`.

---

### USB or Driver Trouble After Installing the Drivers

ApexSenseBridge relies on two third-party kernel components: USBip (the `usbip2_ude` driver and the `usbip2_filter` USB filter driver) for the virtual DualSense, and HidHide (`HidHide`) to hide the physical controller. These are the service names the installer and the portable driver helper verify.

- **See what is registered.** The *Installation* block of the automatic report ([section 9](#9-what-to-attach-to-a-bug-report)) lists the registered USBip and HidHide versions and the three service keys, normally `registered (Start=3)`. In PowerShell, without administrator rights:
  ```powershell
  Get-ItemProperty HKLM:\SYSTEM\CurrentControlSet\Services\usbip2_ude, HKLM:\SYSTEM\CurrentControlSet\Services\usbip2_filter, HKLM:\SYSTEM\CurrentControlSet\Services\HidHide | Select-Object PSChildName, Start
  ```
  `Start` 3 is Windows' "start on demand" value. A missing key is reported as an error.
- **Read the driver log.** The installer writes `%ProgramData%\ApexSenseBridge\usbip-install.log`; the portable helper writes `driver-install.log` next to `Install-Drivers.cmd`. A line such as *The operation was canceled by the user* for one component means Windows reported the launch of that component's installer as cancelled, typically a declined elevation prompt or security software blocking it. Allow it and run the installation again.
- **"The `-File` path does not exist."** If PowerShell says the path of `Install-Drivers.ps1` does not exist, the administrator session could not see the folder. One possible cause is that Windows keeps drive mappings per logon session, so mapped network drives are typically not visible to elevated programs. Extract the ZIP to a local folder (for example `C:\ApexSenseBridge-Portable`) and run `Install-Drivers.cmd` as administrator again.
- **Restart Windows** after installing or removing a driver before judging device state.
- **If USB devices stop responding:** keep a second input path (another keyboard or mouse on a different port, or touch) before changing anything, and do not disable USB controllers or delete driver packages by hand. Uninstall USBip, and HidHide if needed, in Windows Settings ➔ Apps ➔ Installed apps, then restart. ApexSenseBridge itself never removes either driver. If no input works in Windows at all, use Windows Recovery: **Troubleshoot** ➔ **Advanced options** ➔ **Startup Settings** ➔ **Restart**, then press <kbd>4</kbd> or <kbd>F4</kbd> for Safe Mode (the path documented by Microsoft), or use System Restore to a point before the driver installation. Whether USBip can be uninstalled from Safe Mode has not been verified. Keep the logs above for diagnosis.

---

### FACEIT Anti-Cheat Refuses to Start Because of the USBip Driver

**Symptom:** FACEIT Anti-Cheat (used for FACEIT matches in Counter-Strike 2) does not start and its message names the USBip driver and asks you to uninstall it.

**What is known:**
- A user reported exactly this message after installing ApexSenseBridge's drivers. FACEIT decides which drivers its anti-cheat blocks; the criteria are not documented in this repository, and FACEIT's own article could not be consulted when this entry was written, so treat the details below as unverified.
- ApexSenseBridge needs USBip to create the virtual DualSense. It cannot bypass, hide or work around an anti-cheat check, and it does not inject into or modify any game.
- Not verified: whether FACEIT objects to the driver being installed or only loaded, and whether a later FACEIT or USBip release changes the outcome. Excluding the game in ApexSenseBridge, or leaving the bridge idle, does not remove the driver, so it is not expected to help.

**Options (your choice):**
1. Uninstall USBip (and HidHide if you wish) in Windows Settings ➔ Apps ➔ Installed apps, restart Windows and play FACEIT. Run the ApexSenseBridge setup, or `Install-Drivers.cmd` for the portable package, again when you want to use the bridge. Follow the precautions in the previous entry before removing USBip.
2. Ask FACEIT support whether this driver can be allowed. ApexSenseBridge has no influence on that decision.

---

## 5.1. APEX 4 Gyro Setup for DualSense Aiming

### APEX 4 gyro aiming does nothing in games

**Symptom:** gyro aiming is enabled in the game, but the camera does not follow
APEX 4 motion. The bridge log may show `APEX 4 motion sensors have reported no
data yet`.

**Cause:** the APEX 4 only includes motion data in its reports while the gyro
of the active Flydigi profile is enabled and active. With the gyro off, every
motion byte is zero, so the virtual DualSense has no gyro data to forward.

**Fix:** in Flydigi Space Station, open the active profile's **Gyro** tab and
enable the gyro (for example *Map to: Right Joystick*), save it, then start a
new bridge session. The game's own gyro settings (sensitivity, gyro aiming
on/off) then apply as on a DualSense.

**Note:** *Way to turn on* decides when motion data is sent. With *Press and
hold to power on* (for example on LT), gyro aiming only works while that button
is held, which suits aim-down-sights gyro. If no gyro button is held when a
session starts, the warning above is expected and can be ignored.

---

## 6. Hardware Feedback: Trigger Clicking / Motor Noise at Startup

### Why do the triggers click or make a motor noise when opening the app?
> [!TIP]
> **This is a positive indicator that hardware communication is working!**

When `ApexSenseBridgeTray.exe` or the bridge engine initializes, it sends a handshake via the Flydigi FORCEADAPT protocol over the 2.4GHz dongle / USB connection to calibrate and set up the motorized trigger gears. Hearing the trigger motors click or reset confirms that ApexSenseBridge is communicating directly with your APEX hardware.

---

### Light stutters during long continuous haptics (APEX 6 Pro)

Symptom: a long continuous vibration occasionally hiccups, more often after
about a minute.

What is known: it was heard the same way with the 1000 and the 2000 samples
per second stream (`--apex6-rate`, Tray switch "2 kHz grip haptics"), so it is
not caused by the 2 kHz mode. The stream is sent in small steps and the
controller's own clock is independent of the PC's, so over a long effect its
small queue can run dry or overflow for a few milliseconds. The 2.4 GHz link
and a heavily loaded PC (compilations, anti-virus scans) are also suspected.
Short effects, and every pause in the game's haptics, start the stream again
from a clean state. Wired mode has not been tested.

If you report it, attach the session summary, in particular
`apex6_waveform_underruns`, `apex6_deadline_overruns`, `apex6_sample_rate_hz`
and `apex6_waveform_upsampled_blocks` (non-zero in 2000 mode means the
libVIIPER in use is older than `v0.7.0-asb14`, which every `v0.9.0-asb` build includes).

## 7. Interface & System Tray Quick Reference (FR / EN)

| Menu Option (French) | English Equivalent | Description |
|---|---|---|
| **Ouvrir l'interface...** | Open Dashboard... | Opens the main window showing compatible games and status. |
| **Activation continue forcée** | Force Continuous Activation | Keeps the virtual DualSense active at all times (useful for games requiring pre-launch controller detection). |
| **Tester l'APEX** | Test APEX Controller | Runs a 2-second physical input test on the Flydigi controller. |
| **Restaurer la visibilité** | Restore Controller Visibility | Unhides the physical controller in HidHide if an abnormal shutdown occurred. |
| **Quitter** | Exit | Safely closes the bridge, detaches the virtual DualSense, and unhides the physical controller. |

---

## 8. What Does "Manual fix" Mean?

Some games in the Tray game list carry an amber **Manual fix** badge (*Correctif manuel* in French). When the fix is allowed, the badge turns into a green **Manual fix applied**.

### What a manual fix is

- The game catalogue is generated from PCGamingWiki's list of games with DualSense support. For some titles PCGamingWiki classes the feature as "hackable": the game does not provide it by itself, but a third-party modification, tool or setting can add it. The badge is set per feature (adaptive triggers, haptic feedback), and the Tray notification shows the address of the game's PCGamingWiki page, which is where to look for the workaround (the page content is not checked by ApexSenseBridge).
- **You apply it.** ApexSenseBridge does not download, install, enable or check any manual fix, and it does not bundle one.
- **Why the bridge stays off by default.** Activating the bridge hides your physical controller with HidHide and offers a virtual DualSense instead. A game that cannot use a DualSense and has no working fix would then see no usable controller. For a manual-fix game whose requested features all need the fix, the Tray therefore does not activate the bridge, leaves the physical controller available and shows *Manual setup required*.

### What "Allow automatic activation" does

- It only records that you consider the fix applied for this game. From the next launch, the bridge starts automatically for it like for any other game, which includes hiding the physical controller.
- It does **not** install or verify the fix, and it does **not** make the game accept the virtual DualSense.
- It is disabled while the game is excluded; exclusion always wins.
- **Leave it off** if you have not applied the fix yourself, if you are not sure the fix works together with a virtual DualSense, or if the game already works with your physical controller. If the game shows no controller or cannot be controlled after you enabled it, turn it off again and restart the game.

### Example: Forza Horizon and Forza Motorsport 7

In the catalogue, Forza Horizon 4, 5 and 6 and Forza Motorsport 7 are marked as manual fix for adaptive triggers only (no haptic feedback), each with its PCGamingWiki page as the reference. The community utility [Forza-Horizon-DualSense-Python](https://github.com/HamzaYslmn/Forza-Horizon-DualSense-Python) is an external fix that users mention for these games: according to its own README, it adds adaptive-trigger feedback from the game's telemetry and drives a real DualSense. ApexSenseBridge does not bundle it, has not validated it together with its virtual DualSense and does not replace it.

One user reported being unable to move the car after enabling **Allow automatic activation** for a Forza Horizon game, and getting normal control back by re-enabling Steam Input and using that utility. The likely explanation (a hypothesis, not verified) is that the game did not use the virtual DualSense on its own and, with Steam Input disabled as ApexSenseBridge normally requires, no layer translated it. If you see this, turn the switch off.

### Only rumble, or no controller at all, in a manual-fix game

- **Rumble but no adaptive triggers or haptics is expected without a working fix.** A manual-fix game does not send DualSense trigger effects by itself. It still sends ordinary rumble, which the bridge plays on the APEX grip motors, so you feel vibration when you shoot or crash and nothing in the triggers. For Red Dead Redemption 2, Control and Forza Horizon 6 the catalogue lists no haptic feedback at all, so no fix brings audio haptics to these games.
- **The trigger effects come from the fix, not from the game.** In the catalogue, the fix for Red Dead Redemption 2 is a custom config that needs DSX, the fix for Control is a mod, and the fix for Forza Horizon 6 is DSX with RacingDSX, or Special K. Each tool sends the trigger commands to a DualSense itself. The bridge can only forward commands that reach its virtual DualSense, and none of these tools has been tested with it. Open the **Manual fix** badge in the Tray for the links, and follow each tool's own instructions.
- **No controller at all with Steam Input disabled.** Disabling Steam Input (Issue A) only helps games that read a DualSense on their own. The README of the Control mod states that the game has no PS5 controller support by default, and asks Epic users to add it to Steam for that reason. A game like this does not see the virtual DualSense without Steam Input or a similar layer, and the physical APEX is hidden during the session, so it shows no controller. In that case, turn **Allow automatic activation** off for the game, or keep Steam Input enabled if the fix you use needs it.
- **Tools that also use HidHide.** If HidHide is already active with a configuration the bridge did not set (for example a manual cloak in HidHide Client, or another tool such as DSX hiding controllers), the bridge now snapshots that state, takes it over for the session and restores it when the session ends. Another tool that changes HidHide while the bridge runs may still conflict with the session, so turn its hiding off while bridging if possible. If you do not need the manual configuration, turn cloaking off or unhide the controller in HidHide Client, otherwise it comes back after the bridge stops and the physical APEX stays hidden outside sessions.

If you test one of these combinations, a report saying what worked and what did not helps (see [section 9](#9-what-to-attach-to-a-bug-report)).

---

## 9. What to Attach to a Bug Report

Open the Tray ➔ **Settings** ➔ **Controller Diagnostics & Test** ➔ **Report a bug**. The window prepares an anonymized installation report that you can preview, and GitHub lets you review the issue before publishing. Then check this list; each item removes a round of questions:

- [ ] **The automatic installation report** (system, ApexSenseBridge version, driver registration, bridge state, recent log lines).
- [ ] **The full `tray_bridge.log` and `tray_detection.log`** from `%LocalAppData%\ApexSenseBridge\logs\`. The report only contains the latest lines. Add `tray_crash.log` or `tray_startup_error.log` if the Tray crashed or did not open. For a bridge that does not become ready, note the last `Startup phase:` line of `tray_bridge.log`.
- [ ] **Cable or receiver:** USB cable, or the 2.4 GHz receiver; the controller model and, for APEX 4, DInput mode.
- [ ] **Flydigi Space Station:** running or fully closed (check Task Manager for `SpaceStationService.exe`), and the mapping involved if rear buttons are concerned.
- [ ] **The game:** title, executable name, store or launcher (Steam, Epic, Game Pass, Playnite, the Tray's **Launch a game (.exe)**), and whether Steam Input is disabled for it.
- [ ] **What you did and what you saw:** the steps, a screenshot of the Tray status or error, and whether **Wireless Controller** in `joy.cpl` responds while the bridge is active.

Attach files on the GitHub issue page itself: replying to a GitHub notification e-mail drops attachments. Read the logs before sharing them; they can contain game names and install paths.

---

## 10. Gamepad Diagnostics in Bridge Mode and Audio Tests

### The diagnostic window works while the bridge runs

When the Tray bridge is active, **Тест геймпада…** reads live input from the
virtual DualSense and sends trigger, vibration and RGB test feedback to it, so
the tests go through the bridge. You do not need to stop the bridge.

- **Restarting the bridge while the window is open.** The window should switch
  to **Ожидание ввода** during the restart and reconnect within a second or two
  after **Мост → DualSense** becomes active again (the footer returns to
  **Режим моста: живой ввод и тесты идут через виртуальный DualSense**).
  If an older window remains at **Ожидание ввода**, close and reopen
  **Тест геймпада…** once; the current build replaces the stalled HID reader
  automatically.
- **Latency tests still need the bridge stopped.** They either call XInput
  directly or launch a temporary bridge to measure its startup path. The
  window tells you this if you press a latency button during an active session.
- **Weapon presets use the base DualSense translation.** In bridge mode the
  twelve APEX 6 Pro weapon presets are played through the standard DualSense
  translation (machine gun/rifle/SMG/LMG as vibration, the other presets as a
  weapon effect); stop the bridge to run the direct APEX 6 preset playback.
- **RGB returns to blue after the test.** The **Цвет RGB отправлен…** test holds
  the chosen colour for about two seconds and then restores the standard
  PlayStation blue. **Сброс** releases both triggers and rumble and restores
  that same blue.

### The audio test tone is not audible

1. Look at the status line under **Вывод звука**. If it says **выбранное
   устройство не найдено**, the playback device saved in
   **Параметры → Аудио** is disconnected or was removed by Windows. Reconnect
   it or pick an available device. Audio routing deliberately waits for a
   missing selected device rather than choosing another one silently.
2. If you changed the audio routing settings while the bridge was already
   running, restart the bridge (stop and start the Tray session). Routing
   settings apply at bridge start.
3. Confirm **Маршрутизация вывода звука** is enabled in **Параметры → Аудио**
   and the selected output is not muted / turned down in Windows. With the
   bridge active the card must say **Через активный мост → …**; if it says
   **Напрямую → …** while the bridge is running, speaker routing is off in
   settings and the button is only testing the Windows output directly.
4. The test chime plays the left channel, then the right, then both. A
   single-channel speaker will only reproduce part of the three-note pattern.
5. Check `tray_bridge.log` for `[audio-routing] Speaker routing started → …`
   or an error explaining why the route could not start.

With the bridge stopped, **Вывод звука** plays the chime directly on the
selected/default Windows output and is a quick check of the speakers alone.

### The microphone test shows only the noise floor

- Speak while the four-second test is running. A peak below about −54 dBFS is
  reported as **Сигнал микрофона не обнаружен**. Background noise around
  −70…−80 dBFS is normal silence on many microphones.
- In bridge mode the capture comes from the virtual DualSense microphone:
  the selected physical microphone is opened by the bridge only during the
  test. Check that **Маршрутизация микрофона** is enabled and that the saved
  microphone exists (**выбранное устройство не найдено** means it is missing).
  Microphone routing requires the integrated libVIIPER backend; a sidecar
  fallback cannot expose the virtual microphone.
- Check the Windows microphone privacy setting, the physical mute button on
  the headset/HID controller, and the input level in Windows Sound settings.
  With the bridge stopped the same button records the selected/default Windows
  microphone directly, which helps separate a microphone problem from a
  routing one.
- For a bug report, include the output of
  `ApexSenseBridge.exe audio-devices --json` and
  `ApexSenseBridge.exe audio-test-mic --virtual --seconds 3 --json`
  (or without `--virtual` when the bridge is stopped).

## 11. Touchpad from the Sticks (APEX 6 / 6 Pro)

### Holding LM/RM, M1–M4, FN or TURBO and moving a stick does nothing

1. The stick touchpad works only on **APEX 6 / APEX 6 Pro** with the bridge
   active. APEX 4 and APEX 5 do not expose these expansion buttons in the raw
   operator stream.
2. Check **Параметры → Эксперимент → Тачпад стиками (APEX 6)**. The value
   cycles **По центру → По сторонам → Выкл**; **Выкл** disables the feature.
   The setting is saved in `tray_settings.json` and applied on the next bridge
   start. The CLI equivalent is `--touchpad-stick-mode center|split|off`.
   Under it, the toggle chips **LM, RM, M1–M4, FN, TURBO** choose **which**
   modifier buttons work: one or several can be selected (all by default; at
   least one stays selected while the mode is not **Выкл**). The CLI equivalent
   is `--touchpad-stick-buttons LM,RM,M1` (or `all` / `none`). If you selected
   only one button, the other expansion buttons will not arm the touchpad.
3. Hold a **selected** modifier button **and move** the left or right stick
   beyond its deadzone.
   The first contact appears at its anchor when the stick leaves the deadzone;
   holding a modifier alone (for example to switch a profile) intentionally
   does not tap the touchpad. A small stick wobble below the deadzone creates
   no contact.
4. Open **Тест геймпада** while the bridge runs and look at the controller
   touchpad in the live view. A warm dot is touch 1, a cyan dot is touch 2; the
   line below the controller shows their X/Y coordinates (0–1920 × 0–943).
   - **По центру:** one dot starts at the centre; either stick (the stronger
     one) moves it across the whole pad.
   - **По сторонам:** the left stick moves a dot in the left half, the right
     stick moves a second dot in the right half. Using just one stick shows
     only its dot.
   - **Нажатие тачпада:** while holding a selected button, press the stick
     (L3/R3). The touchpad artwork itself lights up (blue glow) and the readout
     adds **«нажатие тачпада»**; at rest the touchpad stays plain. With the
     stick centred, a dot appears at the anchor
     (centre; in **По сторонам** L3 belongs to the left dot and R3 to the
     right); if the stick is already deflected, the click happens at the
     current contact. Releasing the stick removes the outline. Without a
     selected modifier held, pressing a stick never clicks the touchpad.
   - **Камера/стик не мешают:** while a selected modifier is held, the game
     receives centred stick axes and no L3/R3 — the stick is used only for the
     touchpad. That is why the stick pads in the test window stay centred while
     you move the touchpad point, and why pressing L3/R3 shows the touchpad
     click without a normal stick click. Release the modifier to get the normal
     stick and L3/R3 back; without a held modifier they work as before. If the
     camera still moves, check whether a button other than the selected chips
     is held, or whether the mode was actually **Выкл**.
   No dot means the game is not receiving a touchpad contact; check
   `tray_bridge.log` for `Touchpad stick mode: …` at startup.
5. The expansion buttons can also keep their ordinary Space Station mapping
   (for example M1 → A); the touchpad contact is additional. While a stick
   contact is active it replaces a contact synthesized by a per-game touchpad
   gesture profile for that frame.
6. After a session, the engine's final statistics include
   `touchpad_stick_mode=…`, `touchpad_stick_buttons=…`,
   `touchpad_stick_touch1_activations=…`,
   `touchpad_stick_touch2_activations=…`,
   `touchpad_stick_active_reports=…` and `touchpad_stick_clicks=…` to help
   diagnose a report (plus `touchpad_stick_suppressed_reports=…` showing how
   many reports had their stick axes/L3/R3 hidden from the game).
