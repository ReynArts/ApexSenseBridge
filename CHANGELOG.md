# Changelog

## Unreleased — stick-driven touchpad (APEX 6)

### Added

- **APEX 6 / 6 Pro: touchpad from the sticks while holding an expansion
  button.** The raw `0xEF` operator report carries LM/RM, M1–M4, FN (quick
  profile switch) and TURBO, which the mapped HID collection does not expose
  separately. Holding a selected button and moving the left or right stick now emits
  virtual DualSense touchpad contacts: the contact starts at its anchor when
  the stick leaves the deadzone, follows the stick and lifts when the stick
  returns to centre or the button is released. Holding a modifier alone does
  not tap the pad, so profile switching and TURBO usage stay usable.
- **Choose one or several activation buttons.** The same settings card has
  toggle chips for **LM, RM, M1, M2, M3, M4, FN and TURBO** — all selected by
  default, any subset can be chosen. At least one stays selected while the
  mode is not **Выкл**. Persisted in `tray_settings.json` and passed to the
  engine as `--touchpad-stick-buttons LIST|all|none` (also per controller in
  `bridge-dual`).
- **Pressing a stick now presses the touchpad.** While holding a selected
  modifier button, **L3** or **R3** emits the virtual DualSense touchpad click
  (`TouchpadClick`) and shows a contact at the anchor when the stick is
  centred (centre; L3 = left contact and R3 = right contact in **По
  сторонам**); a deflected stick clicks at its current contact. While the
  modifier is held, a normal L3/R3 press is not reported to the game (see the
  next bullet). Without a held modifier, pressing a stick never clicks the
  touchpad.
- **No camera / stick-click conflict.** While a selected modifier is held (and
  the mode is not **Выкл**), the same sticks are hidden from the game: the
  report carries centred stick axes and no L3/R3, while the virtual DualSense
  still receives the touchpad contacts and touchpad click. Other buttons are
  unaffected. Releasing the modifier immediately restores the normal stick and
  L3/R3 input. Final statistics include `touchpad_stick_suppressed_reports=…`.
- **Two placement modes**, selected in **Параметры → Эксперимент → Тачпад
  стиками (APEX 6)** (click cycles **По центру → По сторонам → Выкл**) or with
  `--touchpad-stick-mode off|center|split` (per controller in `bridge-dual`):
  - **По центру** (default): one contact point starts at the centre and
    follows the stronger stick across the whole 1920×943 pad.
  - **По сторонам**: two independent contacts — the left stick starts at the
    left side and stays in the left half; the right stick starts at the right
    side and stays in the right half. One stick alone creates one contact;
    both give two.
- **The gamepad test window now shows the live touchpad.** It decodes touch
  points 1/2 from the virtual DualSense input report (contact bit, 12-bit X/Y)
  and draws warm/cyan dots over the controller's touchpad artwork, with the
  live X/Y coordinates below the controller. While the touchpad is pressed the
  touchpad artwork itself lights up (blue glow) and the readout adds
  **«нажатие тачпада»**; at rest the touchpad stays plain.
- The Tray settings are localized in all nine UI languages and covered by
  C++/Tray tests. The bridge's startup diagnostics and final statistics report
  the mode, selected buttons, touch activation counters and touchpad clicks.
- Docs: README "Touchpad from the Sticks" section and TROUBLESHOOTING FAQ.

## 1.2.0 (11) — pre-release (`v1.2.0-11`)

Fork build on top of upstream 1.2.0. This pre-release includes everything from
the `v1.2.0-10` pre-release plus bridge-mode gamepad diagnostics, the audio
test tab and the fifth Off charging-dock profile below; the source version
stays 1.2.0.

### Пятый профиль «Выкл» на зарядной док-станции (controller off)

#### Added

- **Fifth profile «Выкл» for the Flydigi Charging Dock 2 Pro.** The preset
  editor now has a fifth standard preset with an amber-to-red power-symbol
  artwork, a matching **Выкл** button in **Вставить цифру или «Выкл»**, and a
  **Выкл** choice in **Показывать для профиля**. Standard presets are now five
  (digits 1–4 and «Выкл»); the default assignment maps profile slots 1–4 to the
  digits and the new Off profile (slot 5) to the Off preset.
- **The dock shows the Off profile when the gamepad turns off.** While a
  bridge is waiting for a powered-off / out-of-range controller, the bridge
  dock sync uploads the preset assigned to «Выкл» (within a few seconds). The
  standalone `dock-profile-sync` helper does the same whenever no profile
  controller is found. When the gamepad reconnects, the active profile's preset
  is shown again.
- If the «Выкл» profile has **no preset assigned**, the dock keeps the last
  preset it was showing instead of going dark. An unreadable/unknown active
  profile likewise leaves the last preset untouched; explicitly unassigned
  onboard slots 1–4 still leave the dock dark as before.

#### Changed

- `dock_presets.bin` is now **version 2** with five profile-slot bytes. Old
  version-1 files are migrated automatically on load (both C++ helper/engine
  and the Tray editor): the Off standard preset is inserted after digit 4,
  old custom presets and their slot mappings shift by one where needed, and
  the new Off profile is assigned to it. Saving writes version 2.
- Shareable `.asbdockpreset` exports are version 2 and accept `profileSlot` 5
  (Off); version-1 files still import. All nine UI locales have the new labels
  and updated five-profile descriptions (RU/EN translations, other languages
  fall back to English for the changed texts).

### Диагностика геймпада через активный мост и вкладка «Звук»

#### Added

- **The gamepad diagnostic window now works while the bridge is active.**
  Previously it showed *Another ApexSenseBridge session is already active* and
  refused trigger, vibration, RGB and motion tests until the Tray bridge was
  stopped. The window now talks to the running bridge's virtual DualSense
  through its HID input/output reports:
  - live sticks, triggers, buttons, d-pad, touchpad and PS preview, decoded
    from the virtual DualSense input report (works even though no XInput slot
    is exposed while the bridge runs);
  - adaptive trigger effects, grip vibration, lightbar RGB, reset and the
    6-axis test/stream use the same bridge translation path as game feedback;
    RGB returns to PlayStation blue after the test, and **Сброс** releases
    triggers/rumble and restores that colour;
  - the live view reports **Мост → DualSense** and the footer explains that the
    tests run through the virtual controller. Direct tests without a bridge
    are unchanged.
- **Audio tab in the gamepad diagnostic window:**
  - **Вывод звука** plays a three-note stereo test tone (left, right, both).
    With an active bridge and speaker routing it goes into the virtual
    DualSense speaker and should come out of the selected playback device;
    otherwise it plays directly on the selected/default Windows device.
  - **Микрофон** records for four seconds from the virtual DualSense
    microphone (active bridge with microphone routing) or directly from the
    selected Windows microphone, shows a live RMS meter and peak dBFS, and
    reports whether speech was detected. The bridged path verifies the whole
    physical microphone → bridge → virtual DualSense chain and opens the real
    microphone only while capturing.
  - The cards show whether the test is going through the active bridge or
    directly to a Windows endpoint, including the selected device name and
    speaker gain. A missing saved device is called out instead of silently
    falling back. Routing changes still apply on the next bridge start.
- Engine diagnostics used by the audio tab:
  `audio-test-tone [--virtual] [--device ID] [--seconds 1..10] [--json]` and
  `audio-test-mic [--virtual] [--device ID] [--seconds 1..15] [--json]`.
  `--virtual` targets the virtual DualSense endpoints; without it the
  selected/default Windows endpoint is tested directly. The microphone command
  streams `level` JSON lines followed by a `summary` line.
- **`Звук` tab** in all nine UI locales (Russian and English translations, the
  other languages fall back to English), with the new diagnostic labels.

#### Changed

- The bridge-active message in the latency tab now explains that latency
  launch measurements require the bridge stopped, while live input, triggers,
  vibration, RGB, motion and audio work through the active bridge.
- Bridge-mode trigger tests make weapon presets use the standard DualSense
  translation (train presets → vibration, others → weapon effect) and say so in
  the success status. Direct tests keep the APEX 6-specific presets.
- The window holds one virtual DualSense HID reader while the bridge is active
  and only selects a USBIP-attached DualSense, so a real DualSense controller
  can never be mistaken for the bridge's virtual controller.

#### Fixed

- **Bridge-mode tests now connect in the shipped 32-bit Tray process.**
  The virtual DualSense HID interface lookup filled the
  `SP_DEVICE_INTERFACE_DETAIL_DATA` size field using the 64-bit layout. The
  Tray is a 32-bit process, where `SetupAPI.h` packs that structure to 6 bytes
  (DWORD + first WCHAR); the API rejected the buffer, so the Tray reported
  «Ожидание ввода» and «виртуальный DualSense пока не отвечает» even though
  64-bit probes and the WPF harness could connect. The finder now uses the
  correct per-architecture size and was verified with a 32-bit WPF harness and
  a 32-bit reconnect probe, matching the real Tray bitness.
- **Dragging the test window no longer stutters while the bridge starts or
  reconnects.** `PollInputState` blocked the WPF UI thread for up to 350 ms
  waiting for the virtual HID reader. The reader is maintained on background
  threads, so polling now only takes the latest snapshot and lets the next
  33 ms tick pick it up without a synchronous wait.
- **The bridge-mode test window no longer stays at «Ожидание ввода» after the
  bridge is restarted while the window is open.** A synchronous HID read can
  stay pending when the bridge removes its virtual DualSense. The service now
  notices when the reader has produced no input for 1.2 s, retires that reader
  on a background task and starts a fresh client that opens the recreated
  device. Live input, gyroscope and all feedback tests recover automatically.
  The window also clears the temporary «виртуальный DualSense не отвечает»
  hint and restores the bridge-mode ready status on reconnect.
- **Repeated sound tests no longer crash the Tray.** The first reconnect attempt
  used overlapped `ReadFile` with a managed `byte[]` / `NativeOverlapped` that
  was pinned only for the P/Invoke call. While the I/O was pending, a GC or
  stack change could corrupt the CLR heap (Windows event log showed
  `0xc0000005` in `clr.dll`, exit code `80131506`). That path was replaced by
  the memory-safe synchronous reader with stale-client replacement. A 32-bit
  stress run (six sequential tone tests, extra rapid presses and forced GC)
  finished without a crash.
- **The audio test signal no longer crackles.** The generator advanced its
  tone time by wall-clock elapsed time while 20 ms blocks were written ahead
  into the WASAPI buffer, so consecutive blocks overlapped or skipped part of
  the waveform every time. It now advances by the exact stream frame position:
  one C5 → E5 → G5 stereo chime (left, right, both) followed by silence, exactly
  2.000 s / 96 000 frames at the default duration, with a 120 ms fade for other
  durations. The tone is also lower and quieter than the first version.

#### Tests

- Tray learning tests cover the virtual DualSense input report decoder, trigger
  effect encoding, rumble/RGB/reset feedback, audio JSON protocol and engine
  argument construction; the bridge-session guard test now expects the
  bridge-mode path instead of unconditional refusal.
- New `audio_test_meter` CTest covers the RMS/peak meter used by the microphone
  diagnostic and asserts that the chime is phase-continuous and channel-correct;
  the window-shown regression includes the new **Звук** tab.
- The 32-bit WPF harness and reconnect probe both passed across a real bridge
  restart; a separate 32-bit WPF stress harness ran six repeated tone tests
  with forced GC while polling stayed below 0.1 ms per call.

---

## 1.2.0 (10) — pre-release (`v1.2.0-10`)

Fork build on top of upstream 1.2.0. This pre-release includes everything from
the `v1.2.0-9` pre-release plus the charging-dock editor and charging-animation
changes below; the source version stays 1.2.0.

### Added

- **Dock preset editor: replace a group of colours in one frame.** A new
  **Заменить цвет** mode in the preset editor selects colour groups on the
  canvas instead of painting: click an LED to select all LEDs within the
  **Допуск цвета** tolerance (0 = exact, default ±16), click more LEDs to add
  groups, or **Все цветные** to select every lit LED of the current frame.
  Right click removes a group, **Снять выделение** clears the selection, and
  **Заменить на цвет кисти** recolours all selected LEDs in one step. Selected
  LEDs are outlined in amber. The change applies only to the current frame and
  drops an imported GIF source link, like manual painting.
- **More drawing and animation tools in the dock preset editor.**
  - **Кисть / Линия / Прямоуг. / Овал** shape tools with **Толщина** 1–5;
    rectangles and ovals are filled with the visible brush colour, right-drag
    draws a shape in black. The brush itself now paints a round neighbourhood
    of LEDs instead of a single LED.
  - **Undo / Redo** buttons (**↶** / **↷**, **Ctrl+Z** / **Ctrl+Y**) for up to
    40 actions: brush strokes, shapes, fill/clear, digits, colour replacement,
    frame add/delete, GIF import and reset. Undo restores the frame's LEDs,
    selected frame, brightness and delay.
  - **Показывать предыдущий кадр** (English UI: **Onion Skin**): shows the
    previous frame as a dim ghost on LEDs that are off in the current frame,
    for frame-by-frame animation.
  - **Добавить кадр** is now explicitly documented (tooltip) as adding a copy of
    the current frame, the basis for frame-by-frame animation.

### Fixed

- **Dock editor layout no longer pushes controls off-screen.** The long
  preview note lived in an Auto-width matrix column, so WPF measured it at
  infinite width and pushed the brush/RGB/replace panels and the animation card
  outside the window. The matrix column is now fixed at 470 DIP; the loaded
  1120×1010 window keeps the matrix, brush/replace controls, animation card
  and footer inside the window. The replacement controls fit in the same
  column; the brightness note wraps under the matrix.
- **Charging animation is no longer interrupted by a profile digit.** While the
  wireless controller is charging on the dock, the bridge's dock-profile sync
  and the outside-bridge helper now pause automatically (closing the dock
  handle / skipping profile reads and uploads) so the dock's own charging
  animation (Space Station's **Дисплей батареи** / battery display) plays
  without a profile digit flashing over it. The charging state is read from
  the controller (Apex 6 device-info replies every 4 s while dock sync is on;
  Apex 5 identity replies; helper probes both), wired controllers are ignored,
  and the active preset is restored as soon as charging ends. Logs report
  `dock preset uploads paused so the charging animation can play.` and
  `controller charging ended; resuming dock preset sync.`
- **Dock preview and colour picker now match the physical dock.** The dock
  drives its LEDs from linear values and its maximum brightness is protocol
  byte 60, while the editor previewed raw sRGB bytes at full brightness and
  treated 60 as 60 %. As a result `#FF1F1F` looked red in the preview but pink
  on the dock and the default "60 %" preset was previewed darkened even though
  it was already the dock's maximum. The editor now:
  - uses **RGB sliders and editable R/G/B fields (0–255)** instead of HEX;
  - converts the visible sRGB colour to linear drive bytes when painting and
    back to sRGB for the preview (`#FF1F1F` previews pink, `#FF0000` red);
  - shows brightness as physical percent 1–100 % (100 % = protocol byte 60 =
    dock maximum) and redraws the preview on slider movement;
  - uses pure `#FF0000` as palette red and converts imported GIF/image colours
    to linear drive so they match the source on the dock;
  - replaces the old "60 %" default with 100 % physical (same stored byte 60);
    stored presets keep working (byte 60 now displays as 100 %).
  The editor window is slightly taller (1010 px) for the replace controls.

## 1.2.0 (9) — pre-release (`v1.2.0-9`)

Fork build on top of upstream 1.2.0. This section lists the fork-only changes
published as the `v1.2.0-9` pre-release; none of it is part of the upstream
1.2.0 release. The source version stays 1.2.0, as in `v1.1.0-audio.*`.

### Added

- **Experimental dual-bridge mode: two APEX controllers at once.** A new
  **Dual bridge (experimental)** (**Два моста (эксперимент)**) switch in
  **Settings → Experiment** and a matching Home action tile let the Tray bridge
  two connected APEX controllers at the same time. In this experimental build
  the switch is **on by default**; turn it off to return to the normal
  single-bridge path. With two controllers (for example an APEX 5 and an
  APEX 6 Pro) the engine command `bridge-dual` starts one bridge child per
  controller and creates one virtual DualSense for each; with one controller it
  falls back to a single bridge, and more than two are refused. Clicking the
  Home tile starts or restarts a forced manual dual session immediately and
  stops it when turned off; the manual bridge tile, the prepared launch and
  normal game launch start both controllers automatically while the toggle is
  on. The Tray passes its normal `bridge-triggers` option set (including all
  per-model calibration profiles and the manual reconnect flags), omits the
  positional device index and adds 30 s to the startup timeout for the
  sequential child startup; `tray_bridge.log` records `Starting dual bridge:
  ...`. The engine supervisor strips options two children cannot share safely:
  in two-controller mode audio routing, charging-dock sync, APEX onboard
  profile switching and the trigger trace log are disabled, and the per-game
  APEX profile slot is ignored; RGB lightbar sync continues per model through
  the per-model calibration (only the global `--sync-lightbar` flag is
  stripped). Physical reconnect/reattach
  around bridge start/stop and live tuning are unavailable in every
  `bridge-dual` session (the single-controller fallback keeps the other
  single-bridge features, including in-session reattach). With two controllers,
  one falling off stops the pair, and there is no per-controller watchdog or
  Tray mid-session recovery.
  Settings, hint and tooltip strings are translated in English and Russian,
  with the English text synced to the other seven locale files; the README has
  a new [Dual-bridge mode section](README.md#dual-bridge-mode-experimental)
  and the troubleshooting guide a dual-bridge item. Experimental and fork-only:
  not part of upstream 1.2.0; published as the `v1.2.0-9` pre-release.
  The Tray WPF regression scripts and `tray_learning_tests` cover the toggle,
  navigation, command selection and localization parity.
- **Unique virtual DualSense identity for Steam.** Each integrated-libVIIPER
  child now passes its own serial number and pairing MAC through `DSMetaState`.
  Previously both children used libVIIPER's default identity (the C API creates
  devices directly and bypasses the TCP API's duplicate-serial dedupe), so
  Steam logged `Ignoring PlayStation controller due to duplicate serial number`
  and showed only one controller. Verified in Steam's `controller.txt`: both
  virtual pads are opened and reserve XInput slots under distinct identities.
  Start the dual bridge before Steam, or restart Steam after it is ready.
  Also documented the Flydigi X-Haptics conflict: it shares the APEX 6 Pro voice
  coils with the bridge and can leave a controller vibrating; stop the bridge,
  close X-Haptics and run `clear 1` (or power-cycle the controller).
- **Stable Steam identities and safer restarts.** Virtual DualSense serial/MAC
  now derive from a stable per-controller seed (physical serial when available,
  otherwise model/USB ID) instead of a random per-process value, so Steam
  names/configs survive bridge restarts. `bridge-dual` waits up to 8 s for a
  second controller to re-enumerate before falling back to one bridge.
  `Apex6HapticBridge::start` clears latched voice-coil state before enabling
  haptics, and `clear` also sends zero XInput rumble to all slots. Documented
  that Steam's vibration test on the APEX 6 Pro can latch the voice coils in
  the experimental dual path and requires stop + `clear 1` + power-cycle.
- **Dual rumble mirroring.** The two `bridge-dual` children share a small
  shared-memory channel: each publishes the rumble it receives from its virtual
  DualSense, and the other mirrors it when its own controller got no rumble.
  This makes both physical pads vibrate in games such as Fortnite that accept
  both controllers but send rumble only to the primary one. Mirrored values are
  not echoed back; `bridge-dual --no-rumble-mirror` disables the feature for
  local two-player sessions. Summary counters
  (`mirrored_rumble_updates`, `apex6_mirrored_rumble_updates`) were added.
  Documented that Steam's Identify button sends no rumble to the virtual pads,
  and that a low Apex 5 vibration calibration makes it much weaker than Apex 6.
- **RGB lightbar tuning and Tray switch for mirroring.** The Tray's lightbar
  brightness slider (0–100%, default 100%) now sets the actual LED brightness
  instead of only capping the Space Station value; a dimmed Space Station
  profile (28% on the APEX 5) no longer makes the synchronized color look
  almost unlit. The APEX 6 Pro color gap drops from 1.5 s to 200 ms and the
  color tolerance from 12 to 6 per channel (writes still take about a second
  and remain capped at 300 per session). Added **Mirror rumble to both
  controllers (dual)** to Settings → Experiment (on by default, persisted,
  passed as `--no-rumble-mirror` when off), plus 3 localization keys in all 9
  languages and updated brightness hints. Unit tests updated for the new
  brightness semantics.
- **Faster Apex 6 Pro color writes.** The Apex 6 RAM exchange gap for lighting
  writes was reduced from 220 ms to 60 ms (profile/RAM reads keep 220 ms),
  the LightbarBridge worker post-write gap from 200 ms to 50 ms, and the
  test-rgb write timeout was raised from 500 ms to 3 s (the old value reported
  a timeout before a full Apex 6 stored write could finish). A color change now
  takes roughly 0.3–0.5 s instead of about a second; the summary reports
  `lightbar_last_write_ms` / `lightbar_max_write_ms`. Stored writes remain
  capped at 300 per session.
- **Dual bridge supports same-model pairs.** Removed the different-model
  restriction, so APEX 5 + APEX 5, APEX 6 Pro + APEX 6 Pro and APEX 5 + APEX 6
  Pro all work. For identical models the virtual DualSense identity adds a
  discriminator derived from the HID instance path (unique serial/MAC so Steam
  does not reject the second pad as a duplicate), while mixed pairs keep the
  existing model-based identity and names. XInput slot matching is ambiguous
  for identical models, so the children use mapped HID + vendor trigger input
  (`apex6-hid+vendor-triggers+vendor-imu` for APEX 6, `apex5-v9-mapped+
  vendor-guarded` for APEX 5); the expected APEX 6 warning is documented.
  Tray dual-bridge hints in all 9 languages, README and TROUBLESHOOTING now
  list all three supported pairs.
- **Active onboard profile as one large digit on the Flydigi Charging Dock 2
  Pro.** A connected CD2 dock (`37D7:6001`, 162 RGB LEDs in 16 rows) now shows
  the controller's active APEX 5 / APEX 6 Pro onboard profile (1–4) as a single
  large cyan-to-blue LED digit. A hidden `dock-profile-sync` helper polls the
  active profile when no bridge is running. On APEX 5, while the Flydigi Space
  Station 4 desktop app is open it does not poll the controller at all, and
  instead follows `ApplyOnboardConfig` lines in Space Station's service log
  (one profile read at startup or after a bridge), so the Space Station page
  no longer refreshes continuously. APEX 6 keeps the normal 1 s polling: its
  profile replies do not make SpaceStationService refresh the page (measured
  0 % spinner), and its profile switches are not written to the
  `ApplyOnboardConfig` service log. Inside a bridge session the engine
  polls it every 4 s so the dock follows profile changes made in Space Station
  or by the game's APEX slot. The dock is driven directly over its vendor HID
  interface (`5A A5` framing, one custom frame via commands 97/98, brightness
  60), so it works while Space Station or Flydigi's service also holds the
  dock; a changed dock lighting preset in Space Station overwrites the digit
  until the next profile change, bridge start or Tray restart. The helper
  releases the controller while Tray identity probes or a bridge engine talk
  to it (the engine holds a named presence mutex and Tray writes a short-lived
  probe pause file), and a single-instance mutex prevents duplicate helpers.
  The Tray setting **Зарядная док-станция → Показывать активный профиль на
  зарядной док-станции** is on by default and hides itself for controllers
  without profile slots (APEX 4 / disconnected). Verified live on an APEX 6 Pro
  with CD2: idle profile changes 2→3→2 appeared within about a second, a bridge
  with `--apex-profile 3` showed 3 while the helper was paused and 2 after the
  session restored the original profile, and the dock configuration read back
  custom mode / brightness 60. `ctest` 47/47 at the time of that live check.
- **Charging-dock preset editor: four editable standard presets and custom
  animated presets.** The Tray's **Параметры → Зарядная док-станция** card now
  has **Редактор пресетов…**, a dedicated editor for the 162-LED dock matrix.
  The first four presets are standard and map to APEX profile slots 1–4 by
  default, drawing the digits 1–4; they cannot be deleted, but their brightness
  (1–100 %), lit pixels and per-pixel RGB colours can all be edited, and
  **Сбросить** restores the standard digit. Custom presets can be added,
  duplicated, renamed and deleted (up to 64 presets in total) and assigned to
  any profile slot or left unassigned; one preset may serve several slots and
  assigning a preset to a slot replaces the previous preset there. The LED
  triangle is painted directly: left click/drag paints the brush colour, right
  click/drag erases, each LED keeps its own colour, the brush offers a palette,
  RGB sliders and a HEX field, and **Заполнить кадр** / **Очистить кадр** and the
  digit buttons speed up editing. **Анимация** is available in every preset,
  including the four standard ones: up to 48 frames per preset, frame delay
  20–1000 ms (20 ms units on the dock), frame add/delete, an in-editor
  **Проиграть** preview and a frames/duration summary. The dock loops all
  uploaded frames; **Сбросить** restores a standard preset's default digit.
  **Показать на доке** saves the
  presets and uploads the selected preset (including animation) immediately;
  the editor pauses the helper while open and resumes the active slot's preset
  on close. Presets are stored in `%LOCALAPPDATA%\ApexSenseBridge\dock_presets.bin`
  (binary format shared by C++ and C#); a missing or malformed file falls back
  to the four built-in digits. The helper and the in-bridge sync now upload the
  preset assigned to the active profile slot and reload it when the file
  changes; a slot with no assigned preset leaves the dock dark. The engine
  gained `dock-show-preset <1..N>` for preview. Verified by unit tests for the
  multi-frame lighting blob, preset-file parsing/fallback and slot mapping, by
  the Tray WPF regression scripts, and live on an APEX 6 Pro with the CD2 dock.
- **Dock animation import: load a GIF/image animation for each profile.** The
  animation card in the preset editor now has a visible **Загрузить анимацию…**
  button next to **Добавить кадр**, **Удалить кадр** and **Проиграть**. It
  imports an animated GIF (or a still PNG/JPG/JPEG/BMP) into the selected
  preset: every frame is fitted (cover, centred) into the 162-LED triangle and
  sampled per LED; transparent/near-black pixels leave the LED off; GIF frame
  delays are read (constant delays map directly, varying delays are averaged)
  and rounded to the dock's 20 ms grid; imported presets get
  brightness 100 %. GIFs longer than the 48-frame dock limit are shortened
  while preserving the total loop duration (60 frames × 40 ms becomes 40
  frames × 60 ms), reported in the status line. Because standard presets 1–4
  can now be animated too, importing a file into an unassigned standard preset
  automatically maps it to its matching profile slot when that slot is free
  (existing custom assignments are never replaced); custom presets can be
  assigned to any slot. The file dialog accepts `*.gif;*.png;*.jpg;*.jpeg;*.bmp`.
  Verified live on APEX 6 Pro + CD2: `pulse.gif` (6 frames × 100 ms) imported
  into profile 2, `long.gif` (60 → 40 frames × 60 ms) into profile 3,
  transparent `alpha.gif` (4 frames × 120 ms) into the custom profile-1 preset,
  add/delete/play toggles, save, and preview on the dock (dock config read back
  brightness 100, period 5).
- **GIF position controls after loading (move / centre / scale).** Imported
  GIFs and images can be off-centre inside the triangle. The editor now shows
  a **Положение GIF** row once a source is loaded: **Перемещать GIF** toggles
  drag-to-move on the LED matrix, X/Y sliders shift the picture by up to ±100 %
  of its size, **Масштаб** zooms 50–300 %, and **Центр** restores the centred
  cover fit. Frames are re-rendered from the decoded source as the position
  changes, so the dock and preview use the moved animation. The source file
  path and transform are stored in an optional trailing metadata block in
  `dock_presets.bin` (ignored by the C++ helper/engine, which keep reading the
  rendered frames): reopening the editor reloads the GIF with the same
  position. If the source file was moved or deleted, the saved frames are
  shown and the position row is hidden with a note. Manual painting,
  fill/clear, digit insertion or frame add/delete drops the GIF source link
  (the current frames stay as manual LED frames).
- **Export/import of the selected profile for sharing.** The dock preset
  editor footer has **Экспорт профиля…** and **Импорт профиля…**. Export writes
  the selected preset to a shareable `.asbdockpreset` JSON file: name, first
  assigned profile slot (0 = unassigned), brightness, frame delay and all
  rendered LED frames as base64 (486 bytes each); the local GIF path and
  position are deliberately omitted. Import validates the format/version, LED
  count and frame sizes (1–48 frames, ≤ 512 KB file), adds the preset as a new
  custom preset (existing presets are never overwritten) and, when the file
  carries profile slot 1–4, asks whether to assign it to that profile; the
  previous occupant stays in the list but is no longer shown on the dock.
  Name clashes get an `(импорт)` suffix. Verified by a reflection round-trip
  (including malformed JSON, wrong format/version, bad frame size and
  >48-frame rejection) and live export/import in the editor.
- **Trigger Effect Studio (APEX 6 Pro trigger effects).** The Tray now has a
  per-game trigger effect studio, opened from a game's **Параметры** page or the
  main **Trigger effect** entry. It records the actual APEX 6 trigger effects a
  game sends, keeps only the trigger(s) physically pressed during the recording
  (trigger travel is logged as `kind=input` samples next to the effect events),
  and lists the recorded effects with the game process, effect ID bytes, type,
  zone range and strength. The history contains only recorded effects; saved
  triggers and games live in a separate **Игры и триггеры** tab. Each recorded
  effect gets an editable name and derived defaults: start/end come from the
  recorded zone mask, strength from the recorded zone/force level, and frequency
  from the recorded 0x26 byte. The editor supports every recorded type:
  **Feedback** (vibration band + up to 8 click effects, 12 presets, start/end/
  strength/frequency), **Weapon** (one or more shots at trigger positions with
  strength and shot character), **Bow** (draw start/end, draw strength, release
  snap strength and character) and **Vibration/Rhythm** (native vibration or
  pulse train with editable zone range, strength level and frequency). Editing
  preserves the effect type: shifting the start by a percent moves the band or
  pulse range instead of replacing the effect with another character; custom
  profiles are matched per game, side, effect mode and raw effect ID, with an
  optional **Применять к обоим триггерам** match.
  **Play on controller** reproduces the untouched recorded bytes natively
  (`--bytes`); after any edit or with a saved profile it plays the custom
  rendering, and **Stop** leaves the bridge off. **Edit all recorded effects**
  opens the recording timeline: effects are listed in order with time offsets,
  each has a checkbox and its own timeline track on the right, and **Play
  selected** mixes the checked tracks as separate tracks in the engine
  (`--mix-profiles`, each track keeps its type, range, strength and frequency);
  **Save all changes** stores profiles for every recorded effect of the game.
  **Import/export vibration config** saves the selected game or all games to a
  `.ini` file and imports it either into the selected game or into the games
  named in the file (affected games are replaced as a whole). **Restore trigger
  effects** removes the game's profiles and returns the original game effects.
  Trigger logging and profile options are available on the engine as
  `--trigger-log`, `--trigger-profiles`, `--trigger-game`, `--trigger-profile`
  (single preview), `--mix-profiles` (multi-track preview) and `--bytes`
  (native preview); the engine loads profiles with modes
  0x21/0x22/0x23/0x25/0x26/0x27. Verified on an APEX 6 Pro in *Avatar: Frontiers
  of Pandora* (bow vibration/rhythm effects, feedback and weapon) and *Grand
  Theft Auto V* (resistance); `ctest` 46/46.
- **Virtual DualSense speaker and microphone routing.** The Tray now has an
  **Audio routing** card with a speaker route and a microphone route, inspired
  by APEXtoDS. Speaker routing captures the virtual DualSense speaker endpoint
  with WASAPI loopback and renders its front channels to the selected Windows
  playback device, with a 0-2x gain. Microphone routing captures the selected
  Windows recording device and feeds interleaved 48 kHz stereo 16-bit PCM into
  the virtual DualSense microphone through new libVIIPER exports; capture starts
  only when an application opens the virtual microphone. Both selectors support
  following the Windows default (resolved before the virtual controller is
  created, so the new DualSense microphone cannot become its own source), list
  only physical endpoints, and refresh on demand. Settings persist in
  `tray_settings.json` and apply to the next Tray session. The same routes are
  available to the engine as `--audio-routing`, `--audio-output`, `--audio-gain`,
  `--microphone-routing` and `--microphone-device`; `audio-devices --json`
  enumerates the usable endpoints. Speaker routing works with either virtual
  backend, microphone routing requires the integrated libVIIPER backend. The
  VIIPER patch is now `v0.9.0-asb3` and the microphone path was exercised on an
  APEX 6 Pro with live speaker and microphone captures.

### Changed

- **Upstream 1.2.0 merged; next fork prerelease is `1.2.0-audio.*`.** The fork
  now builds on upstream 1.2.0 and keeps its features on top. From upstream:
  APEX 6 Pro DeviceType `0x99` / ZZZ edition acceptance (#125, #126), Tray
  cover-memory and game-list scroll-position fixes (#122, #123), APEX 6
  power-cycle survival, APEX 5 gyroscope/accelerometer forwarding, APEX 4 rear
  button mapping (`--rear-map`), slow trigger vibration zones near edges,
  HidHide class filters, installer privacy/statistics choice and the new logo /
  code-signing metadata. Fork-only features retained: Trigger Effect Studio,
  speaker/microphone routing, charging-dock presets, WebHID browser whitelist,
  clean shutdown/SessionEnding restore and HidHide takeover. Without a Tray
  calibration (which records the APEX 6 extended-vibration acknowledgement) the
  engine caps APEX 6 grip vibration at 100 %; APEX 6 trigger strength remains
  0–200 % and APEX 4/5 trigger strength stays capped at 100 %.
- **APEX 6 Pro trigger effects now default to the game's own behaviour.** The
  baseline rendering of Feedback effects no longer adds a synthetic localized
  kickdown or click; a game's Feedback effect is rendered natively from its
  zone strengths, and Weapon, Bow, Vibration and Rhythm already used their
  native translations. Custom bands, clicks and shots apply only when the user
  saves or edits a trigger profile for that game and effect ID; unedited
  recorded effects play their raw bytes. This removes the extra vibration/click
  users heard on baseline triggers and keeps the studio's edited effects
  distinct from the game's original ones. The trigger studio records with the
  bridge automatically, stops the bridge before preview and leaves it off after
  **Stop**, and the Tray passes the current game to the engine so profiles of
  other games do not apply.
- **APEX 6 Pro trigger strength up to 200 %.** The trigger-strength slider
  (global and per game), `--trigger-strength` and `--controller-calibration`
  accept 0–200 % on the APEX 6 Pro; APEX 4/5 stay at 100 %. The 1.2.0 vibration
  warning and linear grip gain apply to the grip signal only, so trigger output
  is controlled by this setting. The Game Bar widget uses the same trigger and
  vibration limits as the Tray; the Continue / Cancel warning is shown in the
  Tray. This supersedes the 1.2.0 note that the widget stays at 100 % on the
  APEX 6 Pro.
- **VIIPER patch `v0.9.0-asb3` supersedes the `v0.9.0-asb2` note in 1.2.0.** The
  fork's patch adds the microphone audio exports described under Virtual
  DualSense speaker and microphone routing; the adaptive-trigger feedback,
  2 kHz haptics frames, firmware report and existing exports are unchanged.

### Fixes

- **The dock preset editor's animation controls are no longer clipped under
  the footer.** The editor window was 790 px tall while the pixel matrix and
  animation card needed more; the frame toolbar (play/add/delete) overlapped
  the footer and was invisible, which made animation look unavailable. The
  window is now 970 px tall, the LED triangle is slightly shorter, and the
  animation card has its own visible toolbar row (load animation, add frame,
  delete frame, play) plus a separate frame-delay row. Preview output from
  `dock-show-preset` is printed without the UTF-8 preset name in the engine's
  stdout, and the editor reads the child process output as UTF-8, so the
  status line no longer shows mojibake for Russian preset names.
- **The frame list no longer turns white while the animation is playing.**
  Playback disabled the frame list (`LstFrames.IsEnabled = false`), and WPF's
  default disabled ListBox template replaced the dark background with the
  system light brush. The list now stays enabled and dark; clicking another
  frame during playback simply stops playback and selects that frame, while
  add/delete/load/move controls remain disabled until playback stops.
- **Flydigi Space Station 4's desktop page no longer refreshes every second
  while the charging-dock helper runs.** SpaceStationService reacts to the
  `0xA1` mapping-status replies it sees on the shared Apex 5 vendor HID
  interface (it logs `ReadMappingConfigVersionAllCommandNewXInput` and queues
  `DeviceConnectionChanged`), which made the Electron page show its loading
  spinner and reload. Measured on an APEX 5 with the Space Station 4.2.3.1
  desktop app and CD2: the top-right loading spinner was visible in 64 % of
  samples with a 1 s helper poll, 15 % with a 5 s poll, 0 % while the helper was
  paused, and 0 % with Tray/helper stopped. While `Flydigi Space Station.exe` is
  running the helper now sends no periodic profile query: it watches
  `C:\Program Files\Flydigi Space Station\Logs\service_log_*.txt` for
  `IpcCommandEnum_ApplyOnboardConfig` lines, takes the applied `cfgId` for the
  dock digit (or performs one `0xA1` read for an apply without `cfgId`, and one
  initial read when the helper starts), and falls back to a profile read every
  10 s only if the log is missing. Tray identity probes already pause the
  helper and do not produce `0xA1` replies; they do not refresh the page. When
  the desktop app closes, the helper returns to 1 s polling (web Space Station
  and controller-side profile changes use the same 1 s path). Verified on
  APEX 5: holding the controller HID handle open without sending `0xA1`
  produces no spinner, and while Space Station 4.2.3.1 was open the helper
  entered event-driven mode and followed the applied `cfgId` values
  (digits 1 → 2 → 3 at 20:59:04/08). APEX 6 uses a different profile protocol
  and does not emit `ApplyOnboardConfig` entries for its slot switches, so the
  first version of the event-driven mode stopped updating digits after
  switching from APEX 5 to APEX 6 Pro. The helper now keeps the normal 1 s
  polling on APEX 6; measured with Space Station 4 open: spinner 0 % over 20 s,
  and a temporary profile switch 1 → 3 → 1 was shown on the dock
  (`active profile digit 3` then `digit 1`).
- **Space Station's web configuration app can see the controller during a
  bridge session.** HidHide used to hide every physical APEX interface from
  the browser, so the Space Station web app (WebHID) reported no gamepad while
  the bridge was active. The temporary HidHide whitelist now includes the
  running WebHID-capable browsers (Firefox, Edge, Chrome, Brave, Opera, Vivaldi,
  Chromium, LibreWolf, Waterfox, Floorp) and standard installations of them,
  including Yandex Browser; they are added for the session only and the
  original whitelist is restored on stop. The bridge logs how many WebHID
  browser paths were allowed. Refresh the Space Station page after starting the
  bridge; the bridge log and `tray_bridge.log` show the notice. Verified live on
  an APEX 6 Pro: `firefox.exe` and `msedge.exe` appeared in HidHide's
  application list during the session and the browser saw the controller as
  **APEX 6 Pro**.
- **Windows shutdown or logoff now restores HidHide instead of leaving a
  session behind.** The Tray handles `SessionEnding` and stops the bridge
  synchronously before Windows terminates processes, so HidHide's original
  configuration and the temporary APEX profile are restored and the deferred
  physical-controller reconnect/UI updates are skipped. Previously a reboot
  while the bridge was active could leave HidHide's session state behind; after
  one such reboot Windows had the Apex 6 XInput interface in Code 28
  (`STATUS_PNP_NO_COMPAT_DRIVERS`) with a pending reboot, leaving no HID
  gamepad for isolation. The XInput isolation error now also tells the user to
  reconnect the controller/dongle and, if Windows reports a problem code or a
  pending restart, to restart Windows with the bridge off.
- **A pre-existing HidHide configuration no longer blocks the bridge.** If
  HidHide already had cloaking active or inverse mode enabled (for example a
  manual configuration in HidHide Client, or a leftover from another tool), the
  session failed with "HidHide already has a user-managed active or inverse
  configuration" and the bridge could not start until the user changed HidHide.
  The engine now snapshots that configuration, takes it over for the session
  (switching inverse mode off while active, preserving unrelated hidden devices
  in normal mode, and not carrying an inverse allow-list into the temporary
  blacklist), adds its APEX and Space Station targets, and restores the original
  active/inverse state and lists on clean stop, rollback, watchdog recovery or
  the next start after a crash or reboot. A notice is written to the bridge log.
  Verified live on an APEX 5 with HidHide Client cloaking enabled and the
  physical gamepad hidden: the session reached Ready, and stopping it restored
  the original HidHide state and lists exactly. If the manual configuration is
  not needed, turn cloaking off or unhide the controller in HidHide Client so
  the physical APEX works outside bridge sessions.
- **A running game now hands over to the virtual DualSense and back without
  losing the physical pad.** In **Force continuous activation** started after
  the game and Steam already opened the physical Apex, HidHide now hides every
  physical HID collection of the selected controller (DirectInput gamepad,
  auxiliary keyboard/mouse and vendor `MI_02`/`MI_03` collections), not only
  the gamepad and XInput nodes. A hidden elevated helper then reconnects the
  controller's USB port before the virtual DualSense is created, so Steam sees
  a real device removal, drops the old physical controller entry and opens the
  virtual DualSense as controller 0. The bridge waits for the physical pad to
  return under isolation before it initializes feedback, so trigger/grip
  haptics and rumble are set up on the new device handle; previously a
  reconnect after virtual-controller setup could leave the bridge without
  vibration. On shutdown HidHide is restored first and the USB port is
  reconnected once more, so a still-running game receives a physical-controller
  arrival and resumes control; Steam reopens `XInput Controller #1` as
  controller 0. This also removes the post-bridge state where the game lost
  input even though Steam had reopened XInput slot 0. The extra `Flydigi APEX 6`
  entries in Steam's controller page while the physical pad is visible are the
  Apex's own HID interfaces, not bridge duplicates. Topologies without a
  cyclable USB hub fall back to restarting the physical HID/XInput nodes. The
  helper asks for UAC at start and stop unless the Tray is elevated; manual
  sessions get a longer startup watchdog and initialization timeout for the
  reconnect. Verified live on an APEX 6 Pro in *Avatar: Frontiers of Pandora*
  with the game and Steam already running: bridge on showed PlayStation prompts
  with working controls and vibration; bridge off restored the physical pad in
  the same running session. Detection/prepared-launch sessions continue to
  start isolation before or as the game starts and do not request the elevated
  helper.
- **Vibration and gamepad return without minimizing the running game.** After a
  manual bridge starts while a supported game is already running, the Tray now
  watches for the game window to become foreground, sends it a window-size
  minimize/restore message pair (`WM_SIZE`), and then briefly moves focus to an
  off-screen transparent helper window and back (~0.45 s). The game reinitializes
  its DualSense haptic audio binding; previously vibration only appeared after
  the user minimized the game or switched windows by hand. During the pulse the
  game window is held topmost so a fullscreen or borderless game does not reveal
  the windows behind it; nothing is minimized and no other window is left on
  screen. When a manual bridge stops, the engine restores HidHide and leaves the
  physical USB reconnect to the Tray (`--defer-physical-controller-stop`); once
  the game is foreground again and has settled for 1.2 s, the Tray runs the
  elevated `reconnect-physical-controller` helper once. The still-running game
  receives a single clean physical-controller arrival and resumes control.
  Removing the engine's separate shutdown reconnect fixed repeated on/off cycles
  where the game saw two back-to-back controller arrivals and missed the second.
  CLI and non-Tray stops still use the engine's shutdown reconnect. The deferred
  helper asks for UAC once unless the Tray is elevated. Verified live on an APEX
  6 Pro in *Avatar: Frontiers of Pandora*, windowed and fullscreen, including
  repeated enable/disable cycles and a fullscreen session with the Tray, browser
  and other windows open behind the game: vibration appeared without a manual
  window switch, other windows did not unfold, and the physical gamepad worked
  after disabling the bridge. If a long-lived game process has accumulated many
  rapid hot toggles and its controller stack stays stuck, restart the game.

## 1.2.0

### Highlights

1.2.0 follows 1.1.0 by six weeks. The sections below are the detail; in short:

- **New APEX 6 Pro editions are accepted.** Controllers that report DeviceType
  `0x99` (the Zenless Zone Zero edition, issues
  [#124](https://github.com/ReynArts/ApexSenseBridge/issues/124),
  [#125](https://github.com/ReynArts/ApexSenseBridge/issues/125) and
  [#126](https://github.com/ReynArts/ApexSenseBridge/issues/126)) are no longer
  refused with "unsupported APEX 6 DeviceType". Thanks to Cormor for the patch.
- **Vibration up to 200 % on the APEX 6 Pro**, behind a Continue / Cancel
  warning, like the APEX 4 and APEX 5.
- **Lower input latency** from the VIIPER v0.9.0 virtual-controller backend.
- **Change strength, grip mute and touchpad profile during a game**, from the
  Tray sliders or the first version of the Xbox Game Bar widget (the widget is a
  separate package, not in the installer yet).
- **APEX 6 Pro fixes:** RGB sync no longer stops the bridge
  ([#87](https://github.com/ReynArts/ApexSenseBridge/issues/87)), no more buzzing
  while idle, a bow shot's trigger vibration stops
  ([#90](https://github.com/ReynArts/ApexSenseBridge/issues/90)), LT and RT work
  in the Xbox Full Screen Experience, and a one-trigger effect no longer plays on
  both triggers on firmware 9.0.7.6.
- **Privacy and code signing:** the installer now shows the privacy policy and
  lets you turn off the anonymous version statistics at install time, and the
  README has a code signing policy and a privacy policy.
- **New logo.**

### Added

- **APEX 6 Pro editions with DeviceType `0x99` (features `0x9F`).** The identity
  check refused them ("only verified Apex 6 Pro variants 0x96/0x98 may receive
  haptic writes"), so the Zenless Zone Zero edition connected and showed its
  battery but never bridged
  ([#124](https://github.com/ReynArts/ApexSenseBridge/issues/124),
  [#125](https://github.com/ReynArts/ApexSenseBridge/issues/125),
  [#126](https://github.com/ReynArts/ApexSenseBridge/issues/126); the collab pad of
  [#103](https://github.com/ReynArts/ApexSenseBridge/issues/103) may be the same
  device, to confirm). `0x99` now takes the same path as `0x96` and `0x98`. Its
  gyroscope axes are wired differently, so it uses its own axis order and signs
  for the motion sensors, in the bridge as well as in `test-gyro` and
  `input-status`. Contributed by Cormor in
  [#113](https://github.com/ReynArts/ApexSenseBridge/pull/113) with a unit test of
  the axis conversion; **not checked on a real `0x99` controller by the
  maintainer**, whose controller is a standard APEX 6 Pro, and the yaw direction
  of that edition still has to be confirmed in a game.
- **Privacy policy and a statistics option in the installer.** SignPath Foundation
  asks that software which sends data to a system the user did not choose
  describes it in a privacy policy, shows that policy during installation and
  offers an installation option to disable it. The version check goes through the
  project's relay with an anonymous installation ID, so the setup now shows the
  privacy policy (`installer/PRIVACY.en.txt`, `PRIVACY.fr.txt` for the French
  wizard) before the directory page and has a **Send anonymous version
  statistics** task, ticked by default. Unticking it (or
  `/MERGETASKS="!anonymousstats"` in a silent install) writes
  `HKLM\SOFTWARE\ApexSenseBridge\StatisticsOptOut`, a timestamp unique to that
  installation. At its next start the Tray and the Playnite extension turn the
  statistics off once per such value, delete their installation ID and then check
  GitHub directly; the user can switch it back on and the choice is not
  overridden again until a later setup writes a new value. The installer never
  turns statistics on. The decision logic is `shared/InstallerChoices.cs`,
  covered by `TestInstallerStatisticsChoice`. The two texts match the README
  "Privacy policy" section.
- **Code signing policy and privacy policy in the README.** The README now states
  the SignPath Foundation status, what is signed and what is not, how builds are
  verified, who holds the author, reviewer and approver roles, and lists every
  network connection the program makes with what it sends and how to stop it. The
  "Authenticode Signed" line says that the signature is self-signed until the
  certificate is issued, and the self-signed release notice in `release.yml` no
  longer promises a version number for the first signed release.
- **Vibration strength above 100 % on the APEX 6 Pro, with a warning.** The
  Tray's vibration slider (global and per game) now goes up to 200 % on the
  APEX 6 Pro, like the APEX 4/5. Each time the slider moves from 100 % or less to
  above 100 %, a Continue / Cancel window warns that intensities that are too
  high can, over time, wear out the motors or reduce the precision of the
  vibrations. Above 100 % the value and the slider turn amber and a one-line
  warning appears under the slider (also on APEX 4/5). In the engine the grip
  signal (native PCM, envelopes and rumble) gets a linear gain, `value * percent
  / 100`, clipped at the protocol's ±127 limit, so high levels add energy and
  distortion rather than a cleaner, stronger sensation. Up to 100 % the output is
  unchanged bit for bit, triggers stay capped at 100 %, and the live tuning limit
  and the `--controller-calibration` vibration field now accept up to 200 % for
  the APEX 6 too. Nothing changes until the warning has been accepted once:
  before that the Tray still sends at most 100 % to an APEX 6 Pro (a 150 % saved
  for an APEX 5, or a per-game value, never reaches it), and without a Tray
  profile the engine still caps an APEX 6 at 100 %. The Game Bar widget stays at
  100 % for the APEX 6 Pro. Checked with a fake transport and the Tray unit
  tests; not yet felt on a real APEX 6 Pro. This supersedes the "Not done" item
  about intensity above 100 % in the 1.1.0 notes.
- **Live tuning channel in the engine** ([#86](https://github.com/ReynArts/ApexSenseBridge/issues/86),
  first step toward an Xbox Game Bar widget). A session started with a token now
  creates a 128-byte shared mapping, `Local\ApexSenseBridge.Session.<token>.Tuning`
  (magic `ASBT`, version 1). A client writes a request (offset 8: sequence counter,
  trigger strength, grip strength, grip mute, trigger effects off, touchpad profile,
  APEX slot; `0xFFFFFFFF` leaves a field unchanged) and reads the applied state the
  engine publishes (offset 40: sequence counter, acknowledged request, the same
  values, sample rate, controller model). The engine polls it once per main-loop
  turn, bounds every value and ignores out-of-range ones, so nothing runs on the
  haptic thread. Grip and trigger strength, grip mute, trigger effects off and the
  touchpad gesture profile now change without restarting the bridge, on the APEX 6
  Pro (atomics read by the render loop, 1 kHz and 2 kHz alike) and on the APEX 4/5
  (the armed trigger effect is re-sent at the new strength). Not live yet: the APEX
  slot, the activation threshold, grip haptics on or off, the 1 kHz / 2 kHz rate,
  zone emulation and the lightbar. `shared/SessionTuning.cs` is the C# client. The
  Tray uses it: moving the trigger or vibration strength sliders (per model or per
  game) during a Tray session now applies at once, using the same per-game
  override and APEX 6 limit as at session start. Sessions owned by Playnite are
  not touched. The two texts that said these settings wait for the next session
  were updated in the nine languages and in the README.
- **Xbox Game Bar widget (first version)**
  ([#86](https://github.com/ReynArts/ApexSenseBridge/issues/86)). New
  `ApexSenseBridgeWidget` UWP project, built with the Game Bar SDK, laid out like the
  native Game Bar panels and usable with the controller alone (D-pad, A, left and
  right on the sliders). It shows the bridge state, game and controller, and
  changes live the trigger and grip strength, grip mute, trigger effects off and the
  touchpad profile, listing the gestures of the profile with the same button and
  touchpad glyphs as the Tray. "Remember for this game" stores the strengths as that
  game's tuning. A packaged app cannot open the engine's objects (access denied),
  so the Tray now hosts a named pipe, `ApexSenseBridge.Widget.v1`, whose access list
  grants only the current user and the widget package family. Requests are one JSON
  line (`status`, `set`), values are range-checked, and sessions owned by Playnite
  are live-only. In the Xbox full-screen experience through Playnite, Explorer does
  not run and the Tray's startup entry never starts it, so the Playnite extension
  hosts the same pipe when the Tray is not running (one broker at a time, through a
  named lease; the extension steps aside within seconds when the Tray starts and
  keeps the pipe otherwise). That broker cannot save per-game tuning and sends the
  gesture labels untranslated, so the widget translates them itself. The widget
  follows the broker's language (the Tray sends it in every reply, the extension
  sends Playnite's): all nine Tray languages are covered, reusing
  the Tray's own wording for the shared terms. The remapping (profile and gesture
  glyphs) comes first, then the coral sliders, the toggles and "remember for this
  game"; the layout adapts to the window size.
  The package is built by `scripts/build-widget.ps1` (.NET Native, about 0.8 MB, signed with a test or release
  certificate, or left unsigned for an external signing step) into
  `dist/widget` with its framework dependencies and `Install-ApexSenseBridgeWidget.ps1`.
  The Tray finds the installed package in the registry whatever its publisher, so
  a release certificate needs no code change. Not done yet: Stop and Restart
  actions, switching the APEX onboard slot, and adding the package to the installer,
  the CI and a signing stage (SignPath documents an `<msix-file>` element; it is not
  wired into the release yet).
- **APEX 4: rear buttons M1–M4 in DInput mode**
  ([#109](https://github.com/ReynArts/ApexSenseBridge/issues/109)). In DInput mode the
  APEX 4 reports M1–M4 only as raw bits in byte 7 of its vendor report, without the
  button assigned in Flydigi Space Station, and the bridge ignored them, so they did
  nothing in games or in `joy.cpl`. They are now decoded, and the new `--rear-map`
  option of `bridge-triggers` gives each rear button a DualSense button, a D-pad
  direction or a full L2/R2, for example `--rear-map M1=R1,M2=L1,M3=R3,M4=L3`. It is
  off by default (nothing changes without the option), it is applied again after a
  controller reconnect, and the engine warns when the controller in use cannot apply
  it (APEX 5 and APEX 6 Pro for now). There is no Tray setting yet. The binding format
  follows PR [#100](https://github.com/ReynArts/ApexSenseBridge/pull/100) so the APEX 5
  can share it later. Thanks to DarkTama for the detailed report. Checked with unit
  tests; **not yet checked on an APEX 4**.

### Changed

- **New ApexSenseBridge logo**: an APEX 6 Pro and a DualSense, each half keeping its own
  silhouette, joined by a light seam. `assets/logo.png` (rounded dark plate, Tray and
  installer), `assets/app.ico` (16 to 256 px, Tray, installer, updater and executable),
  the Playnite extension icon and the Game Bar widget tiles now use it.
  `assets/logo-transparent.png` is the version without a background and
  `assets/logo.svg` / `assets/logo-plate.svg` are vector versions.
  `scripts/compose-widget-logo.ps1` rebuilds the transparent logo from
  `assets/controllers-reference.png`, `scripts/generate-app-logo.ps1` the plate logo, the icon
  and the Playnite icon, and `scripts/generate-widget-assets.ps1` the widget tiles.
- **VIIPER upgraded from v0.7.0 to v0.9.0.** The patched virtual DualSense backend is rebuilt on VIIPER v0.9.0. The
  integrated `libVIIPER.dll` and the fallback `viiper.exe` now share one version,
  `v0.9.0-asb2` (they were `v0.7.0-asb14` and `v0.7.0-asb11`). The adaptive-trigger
  feedback, the 2 kHz haptics frames and the firmware report are unchanged, and
  the library exports the same functions.
- VIIPER 0.9 answers the controller's input polls when the bridge sends a new
  state or at least every 4 ms, instead of answering every poll at once. It also
  stamps the reports with the real clock, which gives the gyroscope a correct
  time step, and it removes a virtual device at once when it is closed.
- **Lower input latency.** A new controller state now reaches Windows as soon as
  the bridge sends it, instead of waiting for the next 1 ms tick, and states are
  no longer overwritten before they go out. In a loopback test of the virtual
  device alone (no driver, no game), the delay between the bridge and the report
  fell from about 1.5 ms to about 0.04 ms at 1 kHz, and lost states from 1.2 % to
  0.2 %. The Tray's own measurement on an APEX 6 Pro, with the new build, shows a
  bridge overhead of 0.022 ms (median) and 0.105 ms (99th percentile) at about
  760 virtual reports per second. The loopback figures leave out the Windows
  driver and the game, so the gain felt in a game is smaller. Checked in Call of
  Duty, where triggers and input work normally.
- The native attach also understands the driver layout of usbip-win2 0.9.8.1.
  The installer still bundles 0.9.8.0.
- The fallback `viiper.exe` is started with write batching on, as the
  integrated library already is, because VIIPER 0.9 turned batching off by
  default. Batching no longer uses a 1 ms timer: replies that are ready together
  are sent together, and nothing waits for a tick. It grows by about 2 MB with
  VIIPER's new installer interface, which ApexSenseBridge never opens. The new
  Go modules are in `THIRD_PARTY_NOTICES.md`.
- Fixes in our VIIPER patch, found while porting it: input reports always leave
  in order, a cancelled request gets exactly one answer, the 2 kHz haptics
  stream no longer stalls about 15 ms every few seconds or waits about 200 ms
  when it restarts, haptics packets that come due together stay in order, and
  an app that opens the DualSense microphone no longer keeps a CPU core busy.
- The release build needs Go 1.27.2, which VIIPER 0.9 requires. The build script
  downloads that exact archive and checks its SHA-256; the release workflow
  uses the same version.
- Checked with the VIIPER unit tests, a new test that drives the merged USB/IP
  server over TCP (isochronous haptics and microphone transfers, unlink, trigger
  feedback) and the ApexSenseBridge protocol tests. **Not yet validated in games
  or on an APEX 6 Pro**: adaptive triggers, 2 kHz haptics pacing, gyroscope and
  report timing still have to be confirmed on hardware.

### Fixes

- **APEX 6 Pro with RGB sync no longer fails to start**
  ([#87](https://github.com/ReynArts/ApexSenseBridge/issues/87)). The Tray sends the
  RGB setting in the APEX 6 calibration since 1.1.0, but the engine still refused
  RGB for that model, so the bridge stopped at once ("stopped before reporting it
  was ready (code 1)") in both auto-detection and force-always-on. The APEX 6
  calibration now accepts RGB and the brightness limit, as on the APEX 5.
- **APEX 6 Pro motors no longer buzz while the bridge is idle.** With no game
  effect, the bridge sends a silent keepalive about every 50 ms. That keepalive
  still enabled the grip channels, so the firmware started and stopped a few
  milliseconds of silent playback each time, which made all four motors buzz
  quietly at 1 kHz and at 2 kHz. The keepalive now leaves every motor channel off.
  Checked by ear on the controller (dongle): buzz with the old keepalive in 2 of 2
  blind runs, none with the new one or with no keepalive at all, and an effect
  still plays normally after 8 s of idle.
- **APEX 6 Pro trigger effect stops even when the game keeps sending "off"**
  ([#90](https://github.com/ReynArts/ApexSenseBridge/issues/90)). Since 1.1.0 a
  trigger "off" is held 100 ms before the effect stops, but every new "off" pushed
  that deadline back. Horizon Forbidden West sends the left-trigger "off" many times
  a second while aiming, so the full-strength 4 Hz kick of a bow shot on LT never
  stopped until LT was released. A repeated "off" no longer restarts the 100 ms
  hold. Reproduced and checked with the packet sequence from the report's
  diagnostics, not in the game.
- **APEX 6 Pro: LT and RT work in the Xbox Full Screen Experience.** In a session
  started by Playnite under the Xbox Full Screen Experience, LT and RT read zero
  while the sticks and buttons worked: the APEX 6 Pro took its two independent
  triggers from XInput, which reads nothing there. The bridge now notices that
  XInput stays released for 120 ms while the mapped HID collection or the vendor
  stream shows a pressed trigger, and then takes LT and RT from the mapped HID
  axis, and from the vendor stream (bytes 15 and 16 of the `0xEF` frame) while both
  are held together. XInput is used again as soon as it reports a trigger; on the
  desktop nothing changes. A session without any XInput device now starts with a
  warning instead of failing. The bridge summary, the JSON telemetry,
  `input-status` and `test-gyro` report the highest trigger seen per source
  (`input_trigger_max_xinput`, `input_trigger_max_mapped_hid`,
  `input_trigger_max_vendor`) and the fallback use (`input_trigger_fallback_used`,
  `input_trigger_fallback_reports`). Checked in a 41-minute Call of Duty session
  launched by Playnite after a Full Screen Experience boot: XInput read 0, the
  fallback took over, the virtual DualSense reached 255 on both triggers and LT
  and RT worked in the game.
- **APEX 6 Pro on firmware 9.0.7.6: a one-trigger effect no longer plays on both
  triggers.** Since the controller firmware moved from 9.0.6.8 to 9.0.7.6, every
  realtime frame puts any trigger without an override back into realtime mode, so
  turning the other trigger off (`0x53 01 <side> 00`) no longer lasted: the effect
  meant for RT was felt on LT too whenever LT was pressed. The only per-side mute
  left is RAM mode 4, but a trigger in mode 4 reports a constant 255 whatever the
  lever does. For a firmware of 9.0.7.6 or later, while a one-trigger effect
  plays, the bridge now parks the other trigger in mode 4 with a one-shot that
  never fires (`01 <other> 04 01 01 01 00`) just before the first frame, and the
  input fusion reads both triggers from the controller's vendor stream (about 85
  reports per second) for as long as a trigger is parked. The park is released
  about 400 ms after the last trigger frame, and on stop. It is only used when the
  vendor stream is running; older firmware and two-trigger effects are unchanged.
  New log line `input_trigger_parked_reports`. Checked on an APEX 6 Pro (dongle,
  firmware 9.0.7.6) with the engine's own device and input code: LT alone
  `255,0`, RT alone `0,255`, both `255,255`, hands off `0,0` (also right after the
  park is released), and the effect stayed in the right trigger only. Known
  limits: the trigger that is parked is read at the vendor stream's rate instead
  of XInput's;
  the firmware dual-trigger policy "Firmware" also makes triggers digital and is
  not covered. Checked in a game by the maintainer; not checked wired or in the
  Full Screen Experience.
- **APEX 6 Pro: a trigger parked by the bridge is released if the engine is
  killed.** While a trigger is parked, the engine now raises a named event
  (`Local\ApexSenseBridge.Apex6TriggerPark.<pid>`) that the controller recovery
  watchdog opens when it starts. If the engine exits with the event still raised,
  the watchdog switches the APEX 6 Pro haptics off (`0x53 01 02 00` and
  `01 12 00`), which releases the parked trigger, before restoring the controller
  visibility. Before, that trigger kept reporting 255 until the next bridge session
  or a controller power cycle. Checked on an APEX 6 Pro (firmware 9.0.7.6): a
  process killed while the left trigger was parked left it at 255 without the
  watchdog and at 0 with it. The watchdog only runs when the controller isolation
  is active.
- **Isolation errors say what actually failed**
  ([#91](https://github.com/ReynArts/ApexSenseBridge/issues/91), based on PR
  [#115](https://github.com/ReynArts/ApexSenseBridge/pull/115) by Cormor). The Tray
  showed "HidHide isolation could not be verified" for any isolation error, and the
  diagnostic report cut the engine's line at 180 characters, so a refused Flydigi
  Space Station virtual gamepad ("GeniTech Virtual Gamepad Device") looked like a
  HidHide problem. A GeniTech devnode that is not started is now ignored, since it
  cannot expose a controller; a started one with a missing or foreign service is
  still refused, and the message names the service and the device instance. Before
  hiding the controller, the bridge also checks that HidHide is registered as an
  upper filter on the device classes it actually hides (HIDClass, plus XnaComposite
  for the APEX 5/6 XInput interface); an unreadable registry value is ignored rather
  than counted as missing. The Tray shows both cases with their own message in the
  nine languages, and the diagnostic report lists the HidHide class filters and the
  GeniTech devnodes with their service. Checked with unit tests; not seen on a PC
  where HidHide or the GeniTech driver is actually broken.
- **Tray: covers use far less memory and the game list stays in place** (PRs
  [#122](https://github.com/ReynArts/ApexSenseBridge/pull/122) and
  [#123](https://github.com/ReynArts/ApexSenseBridge/pull/123) by draviken, related to
  [#84](https://github.com/ReynArts/ApexSenseBridge/issues/84)). Covers are decoded
  to fit a 360×540 box without upscaling instead of 600×900, kept in a cache of at
  most 32, loaded only for the dashboard shelf, the selected and active game and the
  visible list rows, and released when rows leave the screen. Downloads of the same
  cover are shared, a failed download waits two minutes before a retry, and cover
  files are written atomically. Closing the dashboard now frees its window, which
  event handlers and, after a close with the controller, the focus ring kept alive.
  In an offscreen test with 226 games, the 32-bit Tray's private memory with the
  dashboard open fell from about 460 MB to about 93 MB. The game list only scrolls
  when the selected row is outside the view, measured on the real row, so clicking a
  visible game no longer makes the list jump, and a game opened from the home shelf
  is scrolled into view. Checked with the Tray unit tests and an offscreen window
  test; not yet checked by hand in the Tray.
- **APEX 5: clearer log when the controller comes back without its LT/RT stream**
  ([#116](https://github.com/ReynArts/ApexSenseBridge/issues/116)). The "no live
  independent LT/RT stream" message, shown while the bridge waits for a returning
  controller and when a start fails, now says whether the controller's mapped input,
  its Flydigi reports and its LT/RT states arrived during the check. Diagnostic only;
  behaviour unchanged.
- **APEX 6 Pro: slow trigger vibrations follow the game's zones** (based on PR
  [#99](https://github.com/ReynArts/ApexSenseBridge/pull/99) by TomHuynhSG). A
  DualSense trigger vibration at 30 Hz or less, played as a pulse train, used its
  strongest zone's strength from the first active zone to the end of the pull, so it
  also pulsed in zones the game left empty, after the last zone and with the trigger
  released. It now pulses only in the active zones, each with its own strength, like
  faster vibrations, and stops when the trigger is released. The pulse rhythm is kept
  while the trigger rests near a zone edge instead of restarting on every frame.
  Checked with unit tests; **not yet felt on an APEX 6 Pro**.
- **APEX 5: gyro aiming no longer behaves like a steering wheel**
  ([#121](https://github.com/ReynArts/ApexSenseBridge/issues/121)). The APEX 5
  reports its motion sensors with X to the right, Y forward and Z up, and the bridge
  passed them to the virtual DualSense unchanged, so a game reading the DualSense axes
  took a flat turn for roll and a tilt of the grips for yaw (Pragmata). Gyroscope and
  accelerometer now use the DualSense axes: X unchanged, sensor Z on Y, sensor Y
  inverted on Z, the mapping of SDL's Flydigi driver and of the APEX 6 Pro
  accelerometer. Scales are unchanged, and games that build their gyro aiming from
  gravity ("world space") stay right. `test-gyro` now computes pitch and roll in the
  DualSense axes for every model, which also fixes the APEX 4 horizon in the Tray
  (about −90° of pitch at rest). Checked with unit tests; **not yet checked on an
  APEX 5 or in a game**.
- **APEX 6 Pro: the virtual DualSense survives a controller power cycle** (based on
  PR [#112](https://github.com/ReynArts/ApexSenseBridge/pull/112) by leef627). Until
  now, switching the APEX 6 Pro off and on stopped the bridge. It now uses the same
  reattach as the APEX 4/5: the game keeps its virtual DualSense, the returning
  controller must be the same one (DeviceType, real-time haptics, serial number), its
  onboard slot and motion stream are restored, the `0x99` gyroscope calibration and
  the trigger parking are applied again, and the haptics restart with the session's
  current strength and mute. With the receiver still plugged in, three seconds
  without a vendor `0xEF` report now count as a disconnect (the input fusion's
  heartbeat hid it before); with `--reattach-seconds 0` the bridge stops, as before.
  A trigger effect that was playing returns with the game's next trigger command.
  The gyroscope axis change proposed in the same PR is not included yet: it waits for
  a check on a `0x96` controller with firmware 9.0.7.6. Checked with unit tests;
  **not yet checked on an APEX 6 Pro**.

## 1.1.0

### Highlights

1.1.0 is a major update that keeps the 1.x numbering. The sections below are the
detail; in short:

- **2 kHz haptics on the APEX 6 Pro, on by default (flagship).** The grip voice
  coils now receive the full 2000 samples per second, so native game haptics keep
  their 500 to 1000 Hz content instead of folding down, a large step for
  reproducing DualSense effects. **It has not been tested over the long term, so
  the stability of the controller hardware under long sessions is not
  validated.** Turn it off with the Tray switch or `--apex6-rate 1000`.
- **Reworked trigger effects on the APEX 6 Pro and the APEX 5** (APEX 4
  unchanged): effects follow what they mean, vibration on the APEX 6 Pro, per-zone
  and rhythmic emulation on the APEX 5.
- **APEX 6 Pro:** gyroscope and accelerometer, real battery level and charge
  state, onboard profile slots, trigger effects translated into vibration by
  meaning, twelve weapon presets, and no more trigger hum after a release.
- **Several controllers:** the Tray lets you choose which APEX is bridged, and
  sessions no longer fail when two or more are connected.
- **Reliability:** the virtual DualSense is kept alive across an APEX 4/5 power
  cycle (validated on hardware on the APEX 5, not yet on the APEX 4), and automatic activation
  no longer loops on elevated, anti-cheat or repeatedly failing games.
- **APEX 5/4:** per-zone and rhythmic trigger emulation on by default (APEX 5),
  faster rumble cadence (APEX 4).
- **Tray:** new report window, per-game tuning and reset buttons, manual-fix
  notes in nine languages, `--force-always-on`.
- **APEX 6 Pro lightbar sync** and an unlocked onboard profile selector, weapon
  snaps that are no longer cut by a game's rapid effect resets, and an update
  package with a signed updater (see below).

### Anonymous version statistics (on by default, can be turned off)

- The Tray and the Playnite extension now ask the project's Cloudflare relay
  (`GET /v1/latest`) for the latest release instead of calling the GitHub API
  directly. The relay caches the release for 15 minutes, which also removes the
  60-requests-per-hour GitHub limit for shared IP addresses, and falls back to
  GitHub when it is unreachable.
- The request carries the component, its version and a random installation ID.
  The relay stores a monthly salted hash of that ID with the version in
  a D1 database, so distinct installations per version can be counted without
  following an installation across months. No IP address is stored.
- A switch in the Tray (**Settings** > **Anonymous version statistics**, nine
  languages) and a checkbox in the Playnite settings turn it off. Turning it off
  deletes the installation ID and checks GitHub directly.
- Installers are still downloaded from GitHub Releases, so release download
  counts are unchanged, and the installer identity checks are unchanged.

### Updates without the setup

- Each release now also publishes `ApexSenseBridge-Update.zip`: the application
  files, a `manifest.json` (version, SHA-256 and size of every file, USBip and
  HidHide versions) and the Playnite extension files. It is downloaded from
  GitHub Releases like the setup, and has its own download counter.
- The Tray and the Playnite extension use it when it is available and the
  drivers are unchanged; otherwise they use the full setup exactly as before.
  Every `.exe` and `.dll` in the package must carry a valid Authenticode
  signature from the same publisher as the installed engine, every file must
  match the manifest, and unsafe paths, unlisted files and older versions are
  rejected.
- New `ApexSenseBridgeUpdater.exe`, installed next to the Tray: it runs
  elevated, copies the package into an administrator-only folder and verifies
  that copy (not the downloaded file), refuses to run while a bridge session is
  active, backs up the files it replaces, updates the version in the registry,
  rolls everything back on any failure, logs to
  `%ProgramData%\ApexSenseBridge\update.log` and restarts the Tray.
- The Playnite extension swaps its own files by renaming the loaded DLL, then
  asks for a Playnite restart. If an update attempt fails, the Tray offers the
  setup for that version instead of retrying the package.
- Release scripts: `build-update-package.ps1`, `build-updater.ps1`, and
  `verify-version-consistency.ps1` checks the package, its hashes and signatures
  and the updater version.

### APEX 6 Pro: 2 kHz grip haptics (on by default)

- **Not tested over the long term.** The stability of the controller hardware
  under long sessions at 2 kHz is not validated; see the known limits below.

- The APEX 6 Pro plays its haptic stream at 2000 samples per second, but the
  bridge has always fed it 1000: eight samples per 8 ms report, doubled by the
  controller's own interpolation. A new opt-in mode clears that interpolation
  flag and sends two raw eight-sample reports per 8 ms block, 4 ms apart, so
  native game haptics keep their 500 to 1000 Hz content.
- It is on by default: `--apex6-rate 2000` (needs `--rumble`) selects it and
  `--apex6-rate 1000` returns to the previous stream. The Tray has a matching
  "2 kHz grip haptics" switch, shown for the APEX 6 Pro only and on by default.
  With any other controller, or with
  grip vibration off, the engine silently stays at 1000, so the switch can be
  left on.
- It needs the integrated libVIIPER `v0.7.0-asb14`. Its virtual DualSense now
  filters the 48 kHz haptic channels with a proper low-pass FIR (within 0.25 dB
  up to 800 Hz, at least 48 dB down from 1150 Hz) and decimates them to 2 kHz.
  With an older libVIIPER or the sidecar backend the mode falls back to the
  1 kHz data interpolated to 2 kHz; the session summary then shows
  `apex6_waveform_upsampled_blocks` instead of `apex6_waveform_2k_blocks`.
  Effects that the bridge synthesises itself (trigger effects, rumble) are
  interpolated to 2 kHz the same way the controller did it, so they sound the
  same as before.
- Checked on one APEX 6 Pro through its 2.4 GHz receiver (firmware 9.0.6.8),
  by ear: tones of 700 and 900 Hz sent this way were heard an octave above
  their 350 and 450 Hz references in 5 trials out of 5, in both orders, and two
  identical tones were judged identical. Nothing was measured with a sensor,
  and wired mode was not tried. A pure 700 Hz tone and a short fanfare played
  through the real bridge were judged clearly better at 2000 than at 1000: the
  700 Hz tone kept its pitch instead of folding down to a low one.
- Known limits: light stutters can appear during long continuous effects. In a
  side-by-side test they were heard identically with the 1000 and the 2000
  stream, so they are not specific to this mode; the cause is not isolated (the
  controller's clock, the radio link and the PC are suspected; wired mode was not
  tried). The controller's interpolation lowers the top of the band (about -3.6 dB at 700 Hz and -6 dB
  at 900 Hz), the motors give little sensation above roughly 300 Hz, and the
  two triggers still share one signal. Whether real games send enough energy
  between 500 and 1000 Hz for this to be noticeable has not been measured yet.

### Choosing between several APEX controllers

- With two or more APEX controllers or receivers connected, the Tray no longer
  locks the settings. It identifies each controller, and the top bar shows the
  selected model followed by the number of the others, for example
  "Apex 6 Pro + 1".
- Click that badge (or press View on a gamepad, outside the Games tab) to open
  the list and pick a controller. The home picture, the settings and the next
  bridge session follow it: with an APEX 6 Pro and an APEX 5, choosing the
  APEX 5 shows "Apex 5 + 1", its picture and its own settings. Two controllers
  of the same model are listed as "Apex 5 #1" and "Apex 5 #2" and share that
  model's settings.
- The choice is saved by the controller's HID path and given to the engine as
  the device index each time a session starts, including when the dashboard is
  closed. The controller tests (triggers, rumble, RGB, gyro, reset) use the
  same controller. While a bridge session is running the list stays visible
  but the choice is locked: stop the bridge to switch. The engine still bridges
  one controller at a time.
- An unplugged chosen controller is forgotten only when several others remain;
  with a single controller left it is used, and the choice comes back when the
  chosen one returns. A momentary list failure no longer flaps the controller.
- The onboard profile selector is no longer locked on an APEX 6 Pro (the engine
  already supported its profile slot); it stays locked on an APEX 4.
- Home picture: the three controller pictures are cropped to their visible
  area, so an APEX 6 Pro or an APEX 4 is no longer drawn much smaller than an
  APEX 5.

### APEX 6 Pro: lightbar sync

- `--sync-lightbar` and the "DualSense Lightbar sync (RGB)" setting now work on
  an APEX 6 Pro, with the same behaviour as on the APEX 5: the color the game
  sends to the virtual DualSense is shown as a solid color, capped by the
  brightness saved in Space Station and the "Lightbar max brightness" slider,
  and the original lighting is restored when the session ends. The setting is
  off by default, and an old APEX 5 sync preference is not applied to an
  APEX 6 Pro.
- Measured on a real controller: the lighting block (RAM 4, `LGHT`) is written
  with the generic `0xA4` RAM write (CRC32 checked) and it is kept after the
  controller is switched off, so every color is a stored write. The bridge
  therefore limits it: at most one color every 1.5 s (about 1 s of a write is
  needed anyway), colors closer than 12 per channel are ignored, and at most
  300 writes per session, after which the color stays as is until the end.
- The original lighting is saved to `%LOCALAPPDATA%\ApexSenseBridge\apex6_led_backup.bin`
  before the first change, restored (and read back) when the session ends or is
  stopped, and restored by the next session if the bridge was killed. If the
  lighting cannot be read, has an unknown format or the backup cannot be
  saved, nothing is written and the session starts without lightbar sync.
- New `Apex6Lighting` codec (`LGHT` v2: SOLID, BREATHING, GRADIENT, STREAMING,
  DEFAULT; RAM information, block read and `0xA4` begin/chunk/commit/abort
  frames) with `apex6_lighting` unit tests built from bytes captured on the
  controller, and `Apex5Device::readApex6Ram` / `writeApex6Ram`.

### APEX 6 Pro: trigger effects translated into vibration by meaning

- The APEX 6 Pro triggers only vibrate, so each DualSense trigger effect is now
  translated into a vibration that follows what the effect means, instead of a
  flat buzz. The amplitudes and durations are tuned proposals that still need
  to be judged by feel; nothing here is calibrated against a real DualSense.
- **Weapon / break effects** (native Weapon, legacy break modes, Lock): one
  strong vibration burst (about 50 ms) when the trigger crosses the break
  point, then silence. Nothing is played before the break point, nothing is
  repeated while the trigger is held, and the effect re-arms when the trigger
  is released. The burst strength follows the effect strength (never above the
  existing output limit).
- **Bow**: the vibration grows with the draw, one strong burst at the release
  point, then nothing until the trigger is released and drawn again.
- **Progressive resistance (Feedback) and Vibration effects**: the amplitude now
  moves smoothly between zones instead of jumping at each zone boundary, and
  fades in and out where a zone starts and ends. Zone strengths and the
  requested vibration frequency are still honoured as before.
- **Machine and Galloping effects** are decoded and rendered as a rhythm
  (amplitude swinging between the two levels, or two beats per cycle) over the
  requested zones, instead of a constant vibration. Invalid combinations keep
  the previous translation.
- A game that refreshes a trigger effect while a burst is playing no longer cuts
  the burst, and a burst now has priority over a sustained effect on the other
  trigger so it is not lost.
- Twelve weapon presets (machine gun, rifle, submachine gun, light machine gun,
  pistol, shotgun, sniper rifle, sword, blade, dagger, axe, club) can be played
  with `test-trigger --mode <preset>` and from the Tray trigger test. Except
  for the sniper rifle, each preset reproduces the shape of the matching
  weapon scene built into the controller, synthesised from a few damped
  sinusoids: a low carrier (about 56 to 70 Hz) for the firearms, axe and club,
  about 220 to 238 Hz for sword, blade and dagger, a short attack, full
  amplitude, a natural decay and the scene's duration. The pistol and shotgun
  keep the scene's three parts (hit, texture, recoil).
- Rhythmic presets repeat at the scene's own rate, with no gap: about 10.6
  shots per second for the machine gun and light machine gun, 11.9 for the
  rifle and 16.7 for the submachine gun. One-shot presets fire once per press
  and play to the end, as before.
- Level 4 follows the scene's default strength; levels 1 to 3 play 50, 70 and
  85 % of it. The sniper rifle keeps its previous rendering (a strong hit
  followed by a tail of about one second), preferred by feel to the original.
- The presets may now use the full trigger output range (127 instead of 96).
  The controller halves real-time trigger samples, so this stays below the
  level its own scenes drive. The submachine gun, sword, blade, dagger, axe and
  club still cannot reach the scene's full strength over the real-time
  channel. The native DualSense effects keep exactly their previous strength.
- `test-trigger` on an APEX 6 Pro now plays the real native effect through the
  bridge renderer and follows your trigger (press and release it during the
  test), or a scripted travel with `--sweep`. It prints a short summary of the
  frames and bursts it played. APEX 4/5 behaviour is unchanged.
- In the Tray trigger test, the weapon and bow descriptions explain the new
  behaviour in all nine languages, a status line asks you to press the trigger,
  the test runs for 5 seconds, and the twelve presets are selectable.

### APEX 6 Pro: weapon snaps survive a game's rapid effect resets

- Games set and clear the trigger effect about sixteen times a second. A clear
  used to cut the snap in progress, and setting the effect again forgot the
  previous trigger position, so many presses never crossed the break point. A
  clear no longer cuts a snap, and the position and armed state survive a new
  effect.
- A trigger clear is now held for 100 ms before it is applied, and the session
  telemetry reports the peak game rumble (`apex6_rumble_left_peak`,
  `apex6_rumble_right_peak`). The `test-trigger` summary counts the trigger
  presses.

### APEX 6 Pro: grip motors left alone when only the triggers are driven

- When the bridge or `test-trigger` drives only the trigger vibration (grip
  routing off), the grip motors are no longer switched to realtime mode: they
  stay in the controller's own mode, as the official engine does in the same
  situation. With grip routing on, nothing changes. Checked by feel on one
  controller: it does not remove the grip vibration felt during long trigger
  effects, so that vibration has another cause.

### APEX 6 Pro: onboard profile slot

- `test-profile-switch` and `bridge-triggers --apex-profile 1..4` now work on an
  APEX 6 Pro as well as on an APEX 5. The vendor commands `0xA1` (read the slot
  state) and `0xA2` (select a slot) were checked on a real APEX 6 Pro over the
  dongle: both reply with the same 11-byte state (active slot, one checksum per
  slot, one global checksum), the selection takes effect at once, and the
  original slot is restored and verified when the session or the test ends.
  A watchdog restore after a crash accepts the APEX 6 Pro too.
- `test-profile-switch` prints the slot checksums before and after the test on
  the APEX 6 Pro and fails if they changed, so it proves that nothing was saved
  to the controller.
- A `--controller-calibration` entry for the APEX 6 Pro no longer discards
  `--apex-profile` (only the APEX 4 entry does). RGB lightbar synchronization
  on the APEX 6 Pro is described under "APEX 6 Pro: lightbar sync".

### APEX 6 Pro: gyroscope and accelerometer

- A bridge session now forwards the APEX 6 Pro motion sensors to the virtual
  DualSense. The controller only streams them after the vendor routing command
  `0x11` is written, so the session enables the raw-data routing at start, waits
  for a first motion report (1.5 s at most) and restores the routing when the
  session ends. If another application owns the input transport, if the
  controller does not advertise a motion sensor, or if no report arrives, the
  session starts without motion input and prints a warning.
- Checked on a real APEX 6 Pro over the dongle: about 170 reports per second, a
  full turn flat on a table gives 16.4 to 16.7 units per degree per second, and
  gravity reads 10 000 per g. The gyroscope words are stored in a different order
  from the accelerometer words on this model: the axes and signs were fitted
  against the accelerometer and confirmed with a full turn and two tilt poses
  (front edge up, right side down). The scale comes from one controller.
- `test-gyro` works on the APEX 6 Pro and prints the vendor motion report count.
  `test-gyro --stream --seconds N` now stops after N seconds and restores the
  routing, instead of running until it is interrupted.

### APEX 6 Pro: battery level and charge state

- The identity exchange now also decodes the battery level, the charge state and
  the seven firmware versions. When the controller reports a level, the virtual
  DualSense receives the real percentage and charge state, instead of a fixed
  100 %. A level of 0 with no charge indication is
  treated as "not reported", so a controller that does not fill the field keeps
  showing 100 %. The 0-10 scale comes from the vendor protocol and still needs
  confirmation on every firmware. The firmware versions are decoded and kept
  internally, without being displayed. The battery is then refreshed every 15
  seconds without waiting for the reply: one request, then short polls. The
  refresh switches itself off for the session if a controller call takes more
  than 5 ms twice, or if the controller fails to answer three times in a row.
- The telemetry file gains `battery_known`, `battery_source`, `battery_refreshes`
  and `battery_refresh_failures`, so a measured battery can be told apart from the
  default 100 %, plus `battery_refresh_slow_calls`, `battery_refresh_max_call_us`
  and `battery_refresh_disabled` to see what the refresh costs.

### Warning when Flydigi X-Haptics is running

- The bridge now prints a warning at startup when `XHaptics.exe` or
  `x-haptic-engine-fusion.exe` is running, because that engine can send haptic
  frames to the same controller. Nothing is stopped or blocked.

### Alan Wake 2: touchpad remapping and a detailed remapping panel in the Tray

- New `alan-wake-2` touchpad profile. On the Xbox layout, `View` opens the Mind
  Place / Writer's Room and holding it goes straight to the map; the DualSense
  version expects the right and left sides of the touchpad instead. A `View` tap
  is now sent as a right-side click and a hold (400 ms) as a left-side click kept
  down until release. Previously `View` was a centre click, which the game ignores.
  (Issue #73)
- The **Touchpad remapping** pill in the Tray game details now opens a panel,
  like the manual-fix one, that lists for each profile the APEX control (Xbox
  layout) and the DualSense input it becomes, with what it does in the game.
  Available in all nine languages.

### APEX 6 Pro: trigger vibration no longer rings after release on newer firmware

- Newer controller firmware keeps playing the last trigger waveform when the
  trigger channel is simply switched off. When a trigger effect ends, the bridge
  now sends a few explicit zero-amplitude trigger frames (trigger channel still
  enabled) before muting it, so the trigger and grip "hum" stops at release.
  (Issue #74)

### Report window: categories, full logs and saving without a GitHub account

- **Settings → Send a report** opens a choice with an icon and a title for each
  entry: **Bug**, **Feature or improvement**, **Unsupported game** and
  **Download the logs**. The first three open the form for that category (matching
  the GitHub automation; an unsupported game asks for the game name and an
  optional executable or store link; feature requests carry no diagnostics). The
  last one saves the logs as a ZIP straight away.
- The report can attach the **full logs** as a ZIP (user name and personal
  folders removed, last 8 MB of each log). The ZIP is copied like the screenshots
  so it can be pasted into the issue with Ctrl+V.
- Without a GitHub account, a small link next to the main button sends the report
  anonymously: a relay (Cloudflare Worker, `tools/report-relay`) opens the issue
  through the `apexsensebridge-reports` GitHub App, so the issue is public and
  authored by the bot, without the reporter's name. Images are served through
  unguessable links; attached full logs are readable only by the maintainer. If
  the relay cannot be reached, the Tray offers to save the report, diagnostics,
  logs and images as one file instead.
- New `game-request` label and `[Unsupported game]` title rule for the issue
  automation.

### Catalogue: workaround notes for manual-fix games

- The nightly catalogue update now reads each manual-fix game's PCGamingWiki
  page and stores, per feature (adaptive triggers, haptic feedback), the
  workaround note in `manualFixDetails`: a cleaned plain-text note (at most 600
  characters), up to 6 links (external links and namespaced wiki pages such as
  the DSX section) and the well-known helper tools it names (DSX, DSY,
  RacingDSX, DualSenseAT, Special K, SimHub).
- When a page cannot be read, the previous notes are kept, so a PCGamingWiki
  outage never empties the catalogue. Games that no longer need a manual fix
  lose the field.
- `validate_supported_games.py` checks the new field (matching manual-fix
  flag, HTTPS links, known tool names). The compatibility of each workaround
  with the virtual DualSense is not known and is not inferred by the update.
- The Tray shows these notes without adding permanent clutter: the **Manual
  fix** badge of a game's detail pane (also **Manual fix applied**) is now
  clickable and unfolds a panel right below the badges, collapsed by default and
  closed again when another game is selected. The panel lists, per feature, the
  PCGamingWiki note, the tools it names and its links (plain HTTPS addresses
  only, opened in the default browser), a button to the game's PCGamingWiki page
  and a warning that the workaround was not tested with the virtual DualSense.
  The "Allow automatic activation" switch and its explanation moved into this
  panel, so the pane keeps its former layout when it is folded. The panel is
  mouse-only, like the per-game tuning controls.
- The notes and the generic link labels ("Custom config", "Mod") are shown in
  the interface language. The translations live in
  `data/manual_fix_translations.json`, keyed by a hash of the English note, in
  the 8 non-English languages; the nightly update attaches them to the
  catalogue (`translations`). Nothing needs reviewing day to day: when
  PCGamingWiki adds or rewrites a note its hash changes, the old translation is
  dropped and the nightly update translates the new text with the free
  MyMemory web service (no account, no key, nothing to install) and commits it
  to `data/manual_fix_translations.json` together with the catalogue. The tool
  names (DSX, RacingDSX, Special K…) are hidden from the service behind neutral
  tokens and put back afterwards. Each language is checked on its own (one
  line, no added web address, a reasonable length, every tool name of the
  source) and only the good ones are kept; a rejected language, a service
  failure or the daily free quota (about 5000 characters) just leaves the
  English text in the Tray, and the note is retried the next night. The
  validator enforces the same rules on the stored file. Optionally, the
  environment variable `MANUAL_FIX_TRANSLATION_EMAIL` raises the free quota
  tenfold. Machine translation is less polished than the hand-written one the
  25 current notes have, and generic link labels are not translated
  automatically.
- The Tray downloaded its catalogue from a `main` branch that the repository
  does not have; it now reads `stable`, the branch the nightly update keeps
  current. That copy has no manual-fix notes until the updated script and data
  reach `stable`. A manual-fix game whose downloaded entry carries no note now falls back
  to the note embedded in the Tray's own catalogue (as already done for
  profiles); notes present in the downloaded catalogue always win.

### Reset buttons for controller tuning, per-game tuning and a lighter executable control

- Each tuning slider (trigger strength, vibration strength, APEX 4 gyro and
  haptic activation threshold) has a reset button that restores the default.
- A game's detail pane has one "Customize settings for this game" button. It
  reveals trigger strength, vibration strength and (APEX 4 and 5) the haptic
  threshold for that game only; "Default settings" returns all three to the
  global values. Applied when the game's session starts. The APEX 6 Pro keeps
  its fixed threshold of 0 and its 100 % vibration limit.
- The game executable is a single button: choose an .exe, then the same button
  returns to automatic detection. The dropdown of learned executables is gone;
  learned executables are still used automatically and managed in the learned
  executables tab.
- The Support button no longer has a white outline.

### The virtual DualSense survives a controller power cycle (APEX 4 and APEX 5)

- Switching the APEX off, letting it sleep (the 2.4 GHz receiver stays present
  but goes silent for one second) or unplugging it during a session no longer
  ends the engine. It keeps the virtual DualSense connected with a neutral input
  and waits for the same controller, so a game that was running does not have
  to be restarted and its button prompts do not flip. The wait lasts 10 minutes
  by default; `--reattach-seconds N` (0 to 3600) changes it and `0` restores the
  previous behaviour (the engine stops and the Tray offers its voluntary
  recovery).
- When the controller answers again the bridge verifies its identity, accepts
  only the same model and, with several APEX connected, only the interface it
  was using (same path, then serial number, then container). It then refreshes
  the HidHide device list so a controller that came back under new device
  identifiers (other USB port, cable instead of receiver) is hidden again,
  re-applies the requested APEX profile and the input routing when the power
  cycle reset them, re-establishes the neutral trigger and rumble baseline,
  reopens the physical input with three fresh reports and, on an APEX 5, the
  independent LT/RT stream, then recreates the trigger and rumble bridges. The
  game's last trigger effect and RGB colour are replayed; rumble is never
  replayed.
- More than six losses within 10 minutes, no return within the window, an APEX
  6 Pro, a different model or an isolation refresh that keeps failing fall back
  to the previous behaviour. Stopping a session while the controller is off now
  ends cleanly: restoring the original profile and input routing is deferred to
  the next time that controller is awake (the same record as
  [#44](https://github.com/ReynArts/ApexSenseBridge/issues/44)/[#45](https://github.com/ReynArts/ApexSenseBridge/issues/45))
  instead of failing the session.
- The session progress block gains the bit `PhysicalLost` (16) while the engine
  waits; the phase stays Ready. The Tray shows "Waiting for controller" with an
  explanation, offers no recovery and records no failure. Telemetry reports
  `physical_reattaches` and `physical_lost_ms`.
- New tests cover the controller matching, the loss budget, the reattach plan,
  the feedback router that remembers the last effects, the new option, the
  progress bit, closing the device transport and the Tray status. Not yet
  validated on hardware: power-cycling an APEX 4/5 during a game, and a
  controller returning on another USB port.

### Home no longer covered by the running game's cover art

- With a game running, a portrait cover (such as a Steam capsule) could stretch
  the home banner to several thousand pixels: the blurred image filled the whole
  home tab and pushed the status, title and controller out of the window. The
  cover is now painted as a background brush, so it no longer takes part in the
  layout.

### Game detection: Grand Theft Auto V Enhanced was matched to the original game

- `GTA5_Enhanced.exe` carries the product name "Grand Theft Auto V", and the
  detection kept the first exact match, so the process was attached to the
  original "Grand Theft Auto V" entry (which needs a manual fix) and skipped: the
  bridge never started for the real game. When several clues give an exact match,
  the most specific game now wins, so the install folder "Grand Theft Auto V
  Enhanced" beats the product name.

### Why keeping the Xbox prompts with adaptive triggers is not offered

- Tried and removed: delaying the start of the bridge after the game is detected,
  hoping a game that chooses its prompts at launch would keep the Xbox ones. On
  Grand Theft Auto V Enhanced (Steam), one session with the bridge attached 26 s
  after the game process appeared kept the Xbox prompts but the game sent no
  adaptive-trigger effect (5 distinct blocks, all off or zero force); another
  attached after 20 s showed PlayStation prompts with weapon and vibration
  effects, as did the sessions without delay. The game seems to choose its
  controller type once, between roughly 20 and 26 s after it starts, and that same
  choice enables or disables the DualSense effects. Xbox prompts and adaptive
  triggers did not come together with this method; each result is a single
  session.
- Flydigi Space Station has no such delay: its decompiled code enables its
  DualSense as soon as the game process is seen (about 0.5 s on Grand Theft Auto V
  Enhanced in its own log), and on this machine it showed PlayStation prompts
  there as well. An earlier session where it showed Xbox prompts remains
  unexplained.

### Lightbar sync keeps the Space Station brightness, with a limit (APEX 5)

- "DualSense Lightbar sync (RGB)" no longer forces the LEDs to full
  brightness. Each synchronized color is written with the brightness saved in
  the controller profile by Flydigi Space Station, so a dimmed controller stays
  dimmed while its color follows the game.
- A "Lightbar max brightness" slider (0 to 100%, default 100%) next to the
  sync switch in the Tray settings, APEX 5 only and translated in every
  language, caps that brightness further. The Playnite extension has the same
  field. The engine takes it as `--lightbar-brightness 0..100` on
  `bridge-triggers`, or as an optional ninth field of
  `--controller-calibration` (`MODEL:...:YAW:RGBBRIGHTNESS`); older launchers
  that pass eight fields keep the full brightness. The startup banner and the
  end-of-session summary report the brightness used, the Space Station value
  and the limit.

### Per-zone and rhythmic trigger emulation (APEX 5, on by default)

- The APEX 5 now follows DualSense trigger curves and rhythms from the PC. It
  is on by default; `--no-zone-emulation` on `bridge-triggers` turns it off
  (`--zone-emulation` is still accepted and does nothing). The Tray has a
  "Trigger effect emulation" switch in its settings (APEX 5 only, on by
  default, translated in every language), and the Playnite extension has the
  same option in its settings. APEX 4 and APEX 6 are unchanged. A regression test feeds 3,400 varied effects to the bridge with and
  without the emulation: the 3,239 that the emulation does not handle produce
  exactly the same writes and counters as before, and only the 161 that the
  old bridge flattened (graded or gapped `0x21`/`0x26` profiles, Galloping,
  Machine) change.
- Latency on an APEX 5: a zone update costs 4 microseconds on average inside the
  bridge, and the rhythm clock is 0.33 ms late on average (0.91 ms at most). The
  trigger actuator itself needs about 90 ms to react, which dominates. The
  telemetry reports `zone_latency_*` and `periodic_lateness_*`.
- A DualSense Feedback effect (`0x21`, including a slope/progressive
  ramp) carries ten per-zone forces, but the APEX 4/5 command has a single
  resistance. Until now the bridge collapsed such a profile into one constant
  resistance at its peak force.
- The forces now follow the scale measured on an APEX 5 (1, 16, 32, 64, 96, 128,
  160, 192 for DualSense strengths 1 to 8, and amplitudes 1 to 80 for
  vibration), still scaled by the trigger-strength setting. A profile that one resistance cannot represent
  (graded forces, gaps between zones, or ending before the last zone) is
  followed instead: the bridge re-sends the resistance each time the trigger
  crosses a zone boundary, with a small hysteresis on the way back, and releases
  the trigger after the last active zone. Uniform profiles keep the existing
  translation and behaviour. The force scale (8 to 64) and the
  trigger-strength setting are unchanged.
- A vibration profile (`0x26`) with different amplitudes per zone is followed the
  same way, with a constant start position and a wider hysteresis (30 axis
  units) because the vibration itself moves the trigger axis. It is emulated only
  when the requested frequency is 25 or more; slower vibrations keep the static
  translation, because a 15 frequency produced rapid zone toggling on an APEX 5.
- DualSense Galloping (`0x23`) and Machine (`0x27`) have a rhythm that the APEX
  command cannot express, so with the option they are played from the PC over
  time: Galloping as two beats per cycle at 1 to 8 Hz, Machine as an amplitude
  modulated between its two levels over its period. They are interpretations of
  the generator's documentation. On an APEX 5 a heartbeat (Galloping, 1 Hz)
  was recognised and a gallop (2 Hz) was judged fine; very short beats are not
  felt while the trigger is held mid-travel, so a beat lasts at least 150 ms there
  (40 ms when fully pressed). A Machine burst was judged good once its faint
  parts were raised to amplitude 40 away from the fully pressed position.
- Telemetry reports `zone_profiles`, `zone_transitions`, `periodic_profiles` and
  `periodic_transitions`.
- The `Apex45TriggerCapture --zone-check` diagnostic compares the static
  translation with the emulation for a progressive ramp and for a wall followed
  by a free zone. On an APEX 5 over the 2.4 GHz receiver, one tester felt and
  heard the ramp without jolts or delay and found the wall-then-free effect
  working as intended; the ramp's contrast against a constant resistance was
  small on the current 8 to 64 force scale. Single-user, subjective, not
  calibrated.

### Automatic activation loops and stuck sessions ([#53](https://github.com/ReynArts/ApexSenseBridge/issues/53), [#54](https://github.com/ReynArts/ApexSenseBridge/issues/54), [#55](https://github.com/ReynArts/ApexSenseBridge/issues/55), [#59](https://github.com/ReynArts/ApexSenseBridge/issues/59))

- The Tray now counts start failures per game instead of per process: two
  identical failures of the same game within 3 minutes pause automatic starts
  even when a launcher or anti-cheat respawns the game with a new process ID.
  An engine that stops unexpectedly after becoming ready is retried after 10 s
  and paused the same way. The notification shows the engine error and opens the
  dashboard, where Retry is available.
- During the first 3 minutes of a session the bridge waits 10 s (instead of 2 s)
  for a replacement game process, and a process from the active game's install
  folder (such as `*-Win64-Shipping.exe`) is attached to the session instead of
  ending it.
- "Launch a game (.exe)" now ends its session about 15 s after the game closes
  and returns the dashboard to idle (cover art and title included). If a session
  is already active, the Tray offers to stop it first.
- A runtime APEX feedback-writer or virtual-input failure now offers manual
  recovery instead of restarting the bridge immediately, which looped the
  virtual DualSense connecting and disconnecting.

### Elevated and anti-cheat protected games no longer look closed ([#67](https://github.com/ReynArts/ApexSenseBridge/issues/67))

- The Tray no longer treats a running game as exited when Windows denies full
  process access (elevated games, anti-cheat protected games). It used to detach
  the game about a second after the bridge was ready, restart the session, and
  repeat every few seconds, which made the virtual DualSense reconnect
  continuously and the game flip between Xbox and PlayStation glyphs. Liveness
  now needs only limited query rights, falls back to a system process snapshot
  when the process cannot be opened, compares the process creation time to guard
  against reused process IDs, and never detaches on an unclassified error. The
  same defect is fixed in executable learning (such games were never learned),
  the Steam check, the engine start time and the active-session reader.
### Two or more APEX controllers connected ([#70](https://github.com/ReynArts/ApexSenseBridge/issues/70))

- With two or more APEX controllers or receivers connected, bridge sessions no
  longer fail with "More than one Flydigi controller vendor interface was found.
  Run 'list' and pass the wanted index", an error that the Tray retried every
  10 s without ever starting a session. The interfaces are put in a stable order
  (by HID path, the order `list` prints) and the first one that answers the
  identity check is bridged; the choice is logged. Diagnostic commands
  (`identify`, `test-*`, `clear`) stay strict and explain that several
  controllers are present.
- The Tray publishes the model the engine verified during a session and lets
  you choose the controller (see "Choosing between several APEX controllers"
  above). One controller is bridged at a time; bridging two controllers at once
  (couch co-op) is not supported.
### Virtual DualSense readiness

- A HID path that existed before the session and later disappeared is treated
  as new again. A virtual DualSense that reuses the path of the previous
  session's device no longer fails both readiness attempts with "firmware was
  not found".
- The readiness probe waits adaptively (4 s, extended up to 6.5 s while the
  interface is still being published), honours stop requests at every wait
  (exit code 10) and logs one diagnostic line per attempt. Telemetry reports
  `virtual_startup_probes`. The worst-case startup of this step is about 15 s.
  `--verify-virtual-input` watches the interface that was verified, not the
  first DualSense found.

### APEX 4 identity, rumble stop and controller test ([#56](https://github.com/ReynArts/ApexSenseBridge/pull/56), [#62](https://github.com/ReynArts/ApexSenseBridge/issues/62), [#41](https://github.com/ReynArts/ApexSenseBridge/issues/41))

- APEX 4 identity requests are sent at most three times, 1.5 s apart, also
  across reopen retries, instead of up to 30 at 100 ms (contributed by
  @MuhannadYT).
- On an APEX 4 a rumble stop is written before pending trigger effects, and
  audio-haptic rumble stops within about 100 ms when the haptic audio stream
  ends, even if the game sends nothing else.
- The controller test explains that its input preview reads XInput only (an
  APEX 4 in DInput mode does not appear there) and refuses trigger, vibration
  and RGB tests, and the reset on close, while a bridge session is active.

### APEX 4 rumble cadence ([#68](https://github.com/ReynArts/ApexSenseBridge/issues/68))

- On an APEX 4, rumble updates are now spaced 10 ms apart instead of 25 ms, so
  short DualSense haptic bursts are no longer replaced by the following stop
  before they are written. Any write next to a trigger effect keeps the 25 ms
  spacing. `ASB_APEX4_RUMBLE_MS` (10 to 50) overrides the rumble spacing, and
  `25` restores the previous cadence without rebuilding. Telemetry reports
  `apex4_rumble_spacing_ms`, `apex4_rumble_spacing_source` and
  `apex4_trigger_spacing_ms`. APEX 5 and APEX 6 are unchanged. Measured and
  proposed by @CGl123; needs confirmation on an APEX 4.
### APEX 5 Bow effect ([#51](https://github.com/ReynArts/ApexSenseBridge/issues/51), [#40](https://github.com/ReynArts/ApexSenseBridge/issues/40))

- A DualSense Bow (`0x22`) now releases at its end zone. The break no longer
  extends 40 strokes past it, or past the end of the travel when the bow ends
  at zone 8, which kept resisting like a pedal. Bows spanning fewer than 4
  zones (gun triggers such as Gears of War: E-Day and Battlefield 6) use the
  native break: a short draw, a click at the end zone, then free. The draw
  strength of the break is still not rendered. Needs confirmation on hardware.
- `Apex45TriggerCapture --replay-check` replays the effects logged in #35, #40,
  #51 and #58.

### Portable driver helper and automatic updates ([#61](https://github.com/ReynArts/ApexSenseBridge/issues/61), [#49](https://github.com/ReynArts/ApexSenseBridge/pull/49))

- `Install-Drivers.cmd` stages the helper and its two pinned installers in a
  local temporary folder, checks both SHA-256 hashes before running anything,
  and launches the installers directly instead of through the Windows shell.
  A rerun skips what is already installed (for example HidHide alone after
  USBip), a driver installer is never terminated mid-run, and Windows error 1223
  ("operation cancelled") now explains what to check (Protection history,
  antivirus quarantine, manual installation). The log is copied back to the
  package folder.
- Automatic updates no longer reject the genuine Inno Setup installer: its
  version-resource strings are padded with spaces, which made the exact
  comparison fail. The Tray, the Playnite extension and `update-app.ps1`
  trim blanks and trailing NULs on both sides and still reject a wrong
  product, version or publisher (reported and first fixed by @tenmo2003).
### Documentation and Tray hints

- The game detail pane shows a note under "Allow automatic activation" in nine
  languages: a manual fix is a third-party mod or setting the user applies,
  ApexSenseBridge neither installs nor checks it, and the switch only lets the
  bridge start and hide the physical controller ([#52](https://github.com/ReynArts/ApexSenseBridge/issues/52)).
- README and TROUBLESHOOTING gain "What does Manual fix mean?", a decision tree
  for rear buttons in emulators and PC ports, a FACEIT and USBip entry, the
  "start the bridge first, then restart Steam" recipe, a USB or driver trouble
  note, a bug report checklist, and the executable-selection workaround for a
  bridge that turns on and off at game launch ([#63](https://github.com/ReynArts/ApexSenseBridge/issues/63), [#53](https://github.com/ReynArts/ApexSenseBridge/issues/53), [#55](https://github.com/ReynArts/ApexSenseBridge/issues/55), [#32](https://github.com/ReynArts/ApexSenseBridge/issues/32), [#21](https://github.com/ReynArts/ApexSenseBridge/issues/21), [#61](https://github.com/ReynArts/ApexSenseBridge/issues/61)).

### Tray start option `--force-always-on` and Alt+Tab report ([#71](https://github.com/ReynArts/ApexSenseBridge/issues/71))

- `ApexSenseBridgeTray.exe --force-always-on` starts the Tray with Force
  continuous activation already on: the bridge starts at once and automatic
  detection no longer starts or stops it. The option lasts for that run only and
  is never written to the settings file. It is read only by the launch that
  becomes the running Tray (a second launch just shows the running Tray's
  dashboard). If the bridge cannot start, the option is dropped and automatic
  detection resumes.
- Alt+Tab: the only focus-dependent check of the detection is the 1 s sighting
  of the foreground window, which can only attach another process of the same
  game or be ignored while a session is tracked; a new test covers it. Ending a
  session depends only on process liveness. The loop reported on 1.0.2 (the game
  re-detected and the bridge restarted, absent with continuous activation)
  matches the inaccessible-process defect fixed under #67; it was not reproduced
  and needs `tray_detection.log` from a 1.1.0 build to be confirmed.
- Not done: a vibration intensity above 100 % on the APEX 6 Pro. The effective
  ceiling is 100 % from the Tray to the haptic renderer, and the existing PCM
  gain (`--apex6-haptic-gain`) is not exposed in the Tray; it needs a hardware
  comparison first.

### Tray: startup diagnostics for out-of-memory failures ([#84](https://github.com/ReynArts/ApexSenseBridge/issues/84))

- When the Tray fails to start, `tray_startup_error.log` now also records each
  startup phase with its time since launch, private and managed memory, the
  phase that was running, GC counts, free address space and the largest free
  block, to locate memory growth such as the startup `OutOfMemoryException`
  reported on a Chinese-language Windows. The cause is not identified yet: the
  startup code is bounded in 1.0.2 and in 1.1.0 and the failing allocation is a
  victim of an address space already exhausted.

### Troubleshooting: Windows 11 Smart App Control ([#82](https://github.com/ReynArts/ApexSenseBridge/issues/82))

- TROUBLESHOOTING gains "Windows 11 Smart App Control blocks the app" and the
  README installation tip points to it. It explains that Smart App Control only
  runs apps that Microsoft's cloud predicts as safe or that are signed by a
  trusted authority, that a Defender exclusion is not a way around it, that the
  installers from 0.6.1 to 1.0.2 are not code-signed, how to turn the feature off
  and what to include in a report.

### Troubleshooting: Monster Hunter Wilds needs Steam Input ([#83](https://github.com/ReynArts/ApexSenseBridge/issues/83), [#85](https://github.com/ReynArts/ApexSenseBridge/issues/85))

- Monster Hunter Wilds reads controllers only through Steam Input
  (PCGamingWiki: "Steam Input API is required", for Xbox and PlayStation pads
  alike), so with Steam Input disabled, as usually advised, it ignored the
  virtual DualSense entirely. TROUBLESHOOTING gains an entry for such games with
  a not-yet-validated recipe: start the bridge before Steam, then enable Steam
  Input for the game. Whether its adaptive triggers and haptics reach the APEX
  that way is still unconfirmed. Monster Hunter: World and Rise offer no
  DualSense features and are best played without the bridge. The README points
  to the entry.

### Troubleshooting: APEX 5 routing error and manual-fix games with rumble only ([#75](https://github.com/ReynArts/ApexSenseBridge/issues/75), [#80](https://github.com/ReynArts/ApexSenseBridge/issues/80))

- TROUBLESHOOTING gains an entry for the APEX 5 start error "did not retain the
  requested physical-input routing" (cause not confirmed: another program such as
  Space Station or X-Haptics rewriting the routing, or third-party control being
  on), and a section for manual-fix games that only rumble or show no controller.
- The Red Dead Redemption 2 attach/detach loop seen in #80's detection log (an
  elevated game process reported as "Process inaccessible" every second) is the
  defect already fixed under #67.

### APEX 5: clearer error when the controller keeps its old input routing ([#75](https://github.com/ReynArts/ApexSenseBridge/issues/75))

- When an APEX 5 acknowledges the input-routing command but reads back the old
  routing, the error now shows the requested values and the values the
  controller reported (controller data, raw data, keyboard, mouse and
  third-party control). The cause of this failure is not confirmed yet; a failed
  start already closes the virtual DualSense, makes the physical controller
  visible again and restores the original routing.
- The transport snapshot line printed at startup now comes from the same
  formatter as this error.

### APEX 6 Pro: rumble diagnostics for missing cutscene vibration ([#78](https://github.com/ReynArts/ApexSenseBridge/issues/78))

- The telemetry file now counts DualSense output reports whose motor bytes are
  non-zero but carry no compatible-vibration bit (`rumble_ignored_reports`, with
  the last flag byte in `rumble_ignored_last_flags`) and the frames where
  requested rumble was replaced by haptic audio on the same grip
  (`grip_rumble_masked_frames`). It also gains `rumble_active_updates`,
  `grip_rumble_frames` and `grip_envelope_frames`. Behaviour is unchanged. A new
  test shows that the reports of the Onimusha DualSense mod (zeroed motors, no
  compatible-vibration bit, silent haptic audio) do not erase the game's own
  rumble, so the cause of the missing cutscene vibration is still open.
- The end-of-session summary prints the same counters
  (`apex6_rumble_ignored_reports`, `apex6_rumble_ignored_last_flags`,
  `apex6_grip_rumble_masked_frames`).

## 1.0.2

### Automatic activation for manual fixes ([#36](https://github.com/ReynArts/ApexSenseBridge/issues/36), [#46](https://github.com/ReynArts/ApexSenseBridge/pull/46))

- Games with a compatible manual fix can now be activated automatically. The
  Tray shows the applied fix with a green badge (contributed by @tenmo2003).
  Exclusions still take precedence.
- The allowance can be toggled with A, Enter or Space on a manual-fix game;
  the APEX profile stays on Left/Right. The toggle is disabled while the game
  is excluded.

### Pending APEX 5 restore no longer blocks sessions ([#44](https://github.com/ReynArts/ApexSenseBridge/issues/44), [#45](https://github.com/ReynArts/ApexSenseBridge/issues/45))

- HidHide visibility is always restored first. When the APEX 5 whose profile
  and input transport must be restored is off, asleep, connected another way
  (USB cable vs 2.4 GHz receiver) or replaced, those settings are kept in a
  separate deferred record and applied automatically the next time that
  controller is awake and connected the same way.
- A deferred restore never blocks or delays a session on another controller
  (an APEX 6 Pro could no longer start, and the virtual DualSense connected and
  disconnected in a loop). A session on that same controller restores the
  original settings first, before reading its own starting state, and is
  refused while they cannot be restored.
- "Restore HidHide" (`restore-controller-visibility`) succeeds with a clear
  message when visibility is restored and the APEX 5 settings are deferred; it
  fails only when visibility itself cannot be restored. Recovery markers left
  by 1.0.1 are converted automatically.
- The Tray stops automatic engine restarts after two identical failures for the
  same game process and shows a notification; it resumes when the game
  restarts or Retry is clicked, or when the controller changes while the
  dashboard is open. An "APEX identity check failed" start (exit code 3) gets
  one quick retry after about 2 s and is never paused, so a controller woken
  while the game runs is still picked up.

### APEX 5 on the 2.4 GHz receiver, firmware REV_0800 ([#47](https://github.com/ReynArts/ApexSenseBridge/issues/47))

- The input-transport status is no longer rejected as malformed when the
  receiver reports a non-boolean byte at offset 10 (`0x16`). Only the
  controller-data and raw-data routing bytes are validated strictly; keyboard,
  mouse and third-party fields are kept as unknown when they are not 0 or 1, so
  the bridge can snapshot and restore the original transport and the
  independent LT/RT recovery works on that firmware.
- The motion diagnostic refuses only when third-party control is known to be
  active. The transport snapshot log shows unknown fields as `unknown(0xNN)`.

### Bridge startup no longer hangs ([#15](https://github.com/ReynArts/ApexSenseBridge/issues/15))

- Cancelling a HID read or write waits at most 500 ms. An interface that never
  completes the cancellation fails with a clear error instead of blocking
  startup and the Tray's stop request; virtual DualSense feature reads time out
  after 1 s.
- Engine output is flushed immediately, so the Tray log keeps the engine's
  messages even when the process has to be terminated.
- Startup logs each phase (`Startup phase: identity (+8 ms)`) and warns once,
  naming the phase, if the bridge is still not ready after 12 s.
- A stop request during startup, including the controller identity check and
  isolation, is honoured between steps and exits cleanly (exit code 10).
- HID enumeration reads string descriptors only from Flydigi and Sony devices;
  `diagnose` still reports every device.

### APEX 4 receiver identity and onboard profiles ([#41](https://github.com/ReynArts/ApexSenseBridge/issues/41))

- When the controller streams input but does not answer the identity command
  yet, the bridge keeps reopening and re-enumerating the vendor interface for
  up to about 8–10 s instead of failing the first start. The retry stops
  immediately on a stop request; other failures keep the 4 s window.
- The per-game "APEX profile" selector is disabled with an "APEX 5 only" hint
  while an APEX 4, APEX 6 Pro or other non-APEX 5 controller is identified.
  The saved per-game profile is kept and applies again with an APEX 5.

### Adaptive triggers ([#40](https://github.com/ReynArts/ApexSenseBridge/issues/40), [#35](https://github.com/ReynArts/ApexSenseBridge/issues/35))

- DualSense Bow (`0x22`) is decoded with its start zone, end zone, draw
  strength and snap force. It stays a progressive resistance by default (Neverness
  to Everness throttle, Control Resonant LT); a strong snap (7–8) that ends
  before the last zone becomes a resistance released at the end zone (Control
  Resonant RT). Malformed Bow masks fall back to a resistance from the first
  zone. Force strengths (8–64) are unchanged.
- APEX 5: a Bow with a strong snap now plays as a draw tension followed by a
  break. The bridge sends the draw resistance, follows the physical trigger
  position, switches to the break near the end zone (85% of its position on the
  0–255 axis) and brings the tension back when the trigger is released. A
  break alone felt like a gun trigger click rather than a bow. APEX 4 keeps
  the single break, and the DualSense snap-back force is not reproduced.
- Legacy `0x11`/`0x12` effects: their 0–10 strength now maps onto the native
  0–64 force scale instead of being sent raw, which made them up to six times
  weaker than native effects. A strength above 10 is ignored like other invalid
  blocks, and 0 releases the trigger. `0x02`/`0x12` now send their absolute end
  position as the SniperBreak resistance length (end − start), so `{25, 90}`
  resists from 25 to 90 instead of 25 to 115.

### APEX 5 trigger reaches 100% when pressed alone ([#48](https://github.com/ReynArts/ApexSenseBridge/issues/48))

- A single fully pressed LT or RT now reports 255 instead of 254. The mapped
  HID axis carries LT and RT as `0x8000 ± trigger × 128`, so a full trigger is
  `0xFF80`/`0x0080`, not the axis limit; scaling against the axis limit
  capped it at about 99.6%, which games such as EA Skate treat as not fully
  pressed. Pressing both triggers already reached 100% through the independent
  LT/RT bytes.

### APEX 5 triggers and rumble ([#22](https://github.com/ReynArts/ApexSenseBridge/issues/22), [#25](https://github.com/ReynArts/ApexSenseBridge/issues/25), [#40](https://github.com/ReynArts/ApexSenseBridge/issues/40), [#42](https://github.com/ReynArts/ApexSenseBridge/issues/42))

- Over the 2.4 GHz receiver, adaptive-trigger and grip-rumble writes run on a
  background writer instead of inside the game's feedback callback: trigger
  effects go first, pending rumble keeps only the newest value, writes are
  10 ms apart and rumble waits 30 ms after a trigger write (100 ms at most).
  This targets triggers rattling or twitching while vibration is on, seen only
  over the receiver. Battery and lightbar requests respect the same spacing.
  Wired APEX 5 stays synchronous.
- Pending rumble is written at most about 100 ms after it was first queued,
  even while trigger effects keep changing (APEX 4 and the APEX 5 receiver);
  continuous audio haptics could previously delay it indefinitely.
- Switching between the mapped HID triggers and the independent LT/RT bytes
  uses hysteresis (on when both are above 8, off when either drops below 4), so
  a finger resting on one trigger no longer makes LT/RT flip between two values
  on every report.
- The vendor input queue is fully drained, so triggers and motion always use
  the newest report instead of one queued during a stall. Independent LT/RT
  bytes older than 50 ms are used only while the live mapped axis confirms
  them, so a released trigger no longer looks held for up to 250 ms. Motion
  keeps its 250 ms limit.
- The bridge log names the connection (`connection: wired` or
  `2.4 GHz receiver`). The session summary adds APEX 5 write durations
  (`apex5_trigger_*`, `apex5_rumble_*`, `apex_feedback_writer`), per-field
  input changes, trigger source switches, LT/RT oscillations, the longest
  vendor stream gap and button bounces (`input_*`).

### Automatic activation for manual-fix games ([#36](https://github.com/ReynArts/ApexSenseBridge/issues/36), [#46](https://github.com/ReynArts/ApexSenseBridge/pull/46))

- A game marked "Manual fix" can be allowed to activate automatically once the
  fix is applied, from its detail pane (contributed by @tenmo2003). Exclusions
  still take precedence.
- The allowance can be toggled with A, Enter or Space on a manual-fix game;
  the APEX profile stays on Left/Right. The toggle is disabled while the game
  is excluded.

## 1.0.1

### Adaptive triggers on APEX 4/5 ([#35](https://github.com/ReynArts/ApexSenseBridge/issues/35), [#38](https://github.com/ReynArts/ApexSenseBridge/issues/38), [#22](https://github.com/ReynArts/ApexSenseBridge/issues/22), [#23](https://github.com/ReynArts/ApexSenseBridge/issues/23))

- New DualSense effect translations: `0x22` Bow as a draw resistance (Race;
  a break felt like a gun click on the Neverness to Everness throttle),
  `0x25` Weapon with one or three+ zones (SniperBreak), `0x23` Galloping and
  `0x27` Machine (RecoilRattle), `0x11`/`0x12` limited variants
  (Race/SniperBreak).
- Empty blocks and unsupported effects (`0xFC`, unknown modes, invalid zones)
  keep the current effect, like a DualSense. Call of Duty interleaves empty
  blocks with its weapon effect; releasing on them made the trigger reset
  several times per second.
- `0x26` Vibration uses the averaged zone amplitude from where the effect
  reaches half its peak, so a held bow (Horizon, 4 Hz) pulses gently instead of
  rattling at full strength from the top of travel.
- APEX 5: holding LT while starting to press RT (aiming and drawing a bow in
  Horizon) no longer makes LT jump. The mapped HID axis cancels LT against RT,
  so the independent LT/RT values are now used as soon as both triggers leave
  the noise floor instead of only above 30/255.
- Trigger writes are sent before pending grip rumble (rumble waits 100 ms at
  most), reducing trigger latency over the 2.4 GHz receiver.
- Bridge summary adds `last_unsupported_lt/rt_ds_type`, `unsupported_by_type`
  and the first distinct raw trigger blocks (`trigger_block_lt/rt_N`).

### Lower CPU and GPU load ([#39](https://github.com/ReynArts/ApexSenseBridge/issues/39), [#33](https://github.com/ReynArts/ApexSenseBridge/issues/33))

- The Tray no longer re-renders continuously: the Support halo stops after three
  pulses and the main, games and controller-test windows are no longer layered
  (`AllowsTransparency`), which kept the GPU busy while a window was open.
  Background timers pause while a window is hidden or minimized.
- APEX 6 Pro haptics idle after silent frames (one neutral frame every 50 ms)
  and wake instantly on audio, rumble or trigger effects.
- Physical input is forwarded to the virtual DualSense only when it changes,
  plus a 100 ms keepalive.

### APEX 5 startup no longer hangs ([#15](https://github.com/ReynArts/ApexSenseBridge/issues/15))

- A timed-out HID write no longer falls back to the unbounded
  `HidD_SetOutputReport`, which could block startup indefinitely (seen in
  XInput mode). The identity check honors the Tray's stop request and reports
  an actionable error when the vendor interface does not answer.
- The controller test window shows the engine's actual error instead of a
  generic failure.

### Stable controller status in the Tray ([#33](https://github.com/ReynArts/ApexSenseBridge/issues/33))

- A verified APEX no longer appears and disappears every few seconds: the
  verified model is cached per interface and re-checked every 30 s, the HID
  product string no longer affects the fingerprint, and a status is downgraded
  only after three consecutive failures (two for an unplug).

### HidHide held by DSX ([#28](https://github.com/ReynArts/ApexSenseBridge/issues/28))

- The bridge waits up to 10 s for another application to release HidHide,
  then names it (DSX, DS4Windows...). The Tray shows a localized message with a
  Retry button. Initialization timeout is at least 30 s to cover the wait.

### Steam duplicate input notice ([#32](https://github.com/ReynArts/ApexSenseBridge/issues/32), [#21](https://github.com/ReynArts/ApexSenseBridge/issues/21))

- When Steam was already running before the controller was hidden, the Tray
  shows one notification per Steam instance explaining how to fix duplicate
  input. Steam is never restarted automatically.

### Grip vibration strength and haptic threshold ([#25](https://github.com/ReynArts/ApexSenseBridge/issues/25))

- Above 100%, vibration strength lifts medium and strong rumble instead of
  clipping at the maximum; 100% and below are unchanged.
- The haptic activation threshold fades weak vibration with a soft knee
  instead of cutting it off.

### APEX 4 gyro setup warning ([#33](https://github.com/ReynArts/ApexSenseBridge/issues/33))

- The bridge warns once when APEX 4 motion sensors stay at zero for 5 s: the
  gyro must be enabled in the active Flydigi Space Station profile (Gyro tab),
  and motion data is only sent while that gyro is active. Documented in README
  and TROUBLESHOOTING.

### Game covers ([#37](https://github.com/ReynArts/ApexSenseBridge/issues/37))

- 178 game covers that returned 404 now use Steam's hashed asset paths. The
  daily importer resolves covers through the Steam store API and repairs empty
  or outdated URLs.
- Restored the `addedAt` dates removed by the daily stable-to-dev sync.

### Tray UI, gamepad navigation and Windows 11 polish

- Enabled native Windows 11 rounded window corners across Tray windows via DWM API.
- Polished gamepad navigation with calibrated analog stick deadzones, repeated navigation
  support, improved scroll responsiveness, and reliable back button handling.
- Refined Console theme styling, focus adorners, and controller test window gauges.

## 1.0.0

### HidHide in use by DSX or another application ([#28](https://github.com/ReynArts/ApexSenseBridge/issues/28))

- HidHide's control device accepts one application at a time. When DSX (or
  DS4Windows, the HidHide Configuration Client, BetterJoy...) keeps it open,
  isolation failed with a misleading "restart Windows / repair HidHide" message.
  On an access-denied open, ASB now lists the running applications known to use
  HidHide and asks to close them completely before starting the bridge again.
  The same message applies when restoring visibility at the end of a session.
- No process is closed automatically, and isolation, restoration and retry
  behavior are unchanged. When no known application is running, the message
  still mentions these applications before suggesting a restart or repair.

### APEX 5 bridge no longer stops while a game is loading

- A short stall of the bridge loop (session start, CPU spike while Call of Duty
  loads) delivered queued LT/RT vendor reports as one burst that was reported
  as a lost stream; the second occurrence ended the session. The stream now
  gets a 1.5 s grace (mapped input keeps flowing, independent bytes withheld)
  and up to three routing restarts per 10 minutes instead of one per session.

### Recently added DualSense games on the home screen ([#29](https://github.com/ReynArts/ApexSenseBridge/issues/29))

- Each catalogue entry now records `addedAt`, the date it first entered the
  supported-games list. Dates for the current 215 games were rebuilt from the
  catalogue's git history (the initial import plus eight later additions).
- The daily importer keeps every stored date and dates only games absent from
  the previous catalogue; a missing or unreadable cache never marks the whole
  list as new. The validator rejects malformed dates.
- The Tray home shelf leads with the latest additions, newest first, and flags
  those from the last 30 days with a "New" badge (also shown in the games list).
  Older catalogues without dates keep the previous featured shelf.

### Console interface refresh

- Modern console UI for the main window, controller diagnostic and
  language picker, fully usable with a gamepad and now with the keyboard
  (arrows, Enter, Escape, Ctrl+Tab, Ctrl+F). The home shelf scrolls with the
  mouse wheel and hover arrows.
- Always-visible support button (also on the gamepad Menu button) with a
  one-time introduction callout.
- Controller feel settings are shown only for the identified model; the
  diagnostic window draws clean thumbsticks with precise stick pads and
  trigger travel gauges.

### Expanded language localization

- Added 5 new languages: Russian (`ru`), Korean (`ko`), Vietnamese (`vi`),
  Japanese (`ja`), and Brazilian Portuguese (`pt`), bringing the total supported
  languages to 9 (alongside English, French, Spanish, and Simplified Chinese).
- Full 367-key dictionary parity across all 9 languages, covering session
  recovery, controller diagnostics, adaptive triggers, rumble calibration,
  and bug reporting.
- Native system language auto-detection and dynamic language catalog discovery
  in the system tray context menu and console language picker.

## 1.0.0-beta.11

### APEX 4/5 grip vibration gain ([#25](https://github.com/ReynArts/ApexSenseBridge/issues/25))

- Extend conventional grip vibration strength to 0–200% in CLI, verified-model
  Tray profiles and Playnite settings. Preserve the 100% default and the entire
  previous 0–100% mapping. Amplify both HID rumble and audio-derived grip output
  after mixing/gating, saturating at 255 rather than overflowing motor bytes.
  Silence and explicit stop commands remain zero.
- Keep trigger strength at 0–100%, with no changes to trigger resistance,
  translation, travel, frequency or timing. The audio activation threshold still
  filters only audio-derived grip output; it never gates standard HID rumble.
  Amplification cannot recover a signal already removed by that threshold.
- Preserve independent controller profiles and offline UI locking. APEX 6
  profiles retain their 0–100% common-strength range; legacy CLI/Playnite strength
  above 100% is capped only after verifying APEX 6 hardware. Its separate native
  PCM gain/renderer remain unchanged.
- Add localized guidance on moderate increases and the continuing influence of
  Space Station motor intensity. No firmware/profile overwrite, automatic gain,
  per-game intensity, new version or release package is introduced.
- **Far Cry 6 resistance report remains unverified:** tests compare identical
  LT/RT resistance, weapon/recoil and stop commands at audio thresholds 0% and
  95%, including amplified grip output. Request the exact slider/version,
  connection/firmware and a reproducible scene with `tray_bridge.log` before
  claiming a fix for the reported loss of trigger resistance.

### Controller-specific Tray calibration

- Lock controller strength, grip vibration, threshold, gyroscope and RGB controls
  until a single supported controller is connected and its identity is verified.
  Keep general Tray preferences available offline. Relock on disconnect, changed
  HID interface, failed identification or ambiguous multiple-controller detection.
- Save separate APEX 4/5/6 calibration profiles in the existing settings file.
  Migrate existing strength/rumble preferences without resetting them; restrict
  gyro tuning to APEX 4, RGB to APEX 5 and retain fixed zero threshold on APEX 6.
  Settings apply to the next Tray session, not a running bridge.
- Select calibration in the engine **after hardware identity verification**,
  before configuring output. Do not trust the last UI model during hot swaps;
  never fall back to another model's supplied profile. Existing CLI/Playnite
  launches without model profiles retain their previous behavior.
- Fix the detection process timeout by draining stdout/stderr asynchronously;
  fingerprint the single vendor HID interface to avoid retaining a replaced device.
  Reverify idle receivers whose HID path stays present while the controller sleeps.
  During a bridge, use its live verified IPC identity instead of competing HID reads.

### APEX 4 delayed trigger feedback investigation ([#23](https://github.com/ReynArts/ApexSenseBridge/issues/23))

- Fix a Tray dashboard initialization crash found in the reporter's logs:
  ignore navigation/status updates raised while XAML controls are still being
  created, and guard the game-title control during Starting/Failed phases.
- Serialize the APEX 4 async writer's pacing check with synchronous vendor
  writes. Keep the existing 25 ms pacing and latest-state LT/RT/rumble
  coalescing; do not change trigger translation or APEX 5/6 output behavior.
- Add shutdown diagnostics for async write attempts, replaced pending updates,
  writes taking at least 100 ms, and maximum queue/HID-write durations in
  microseconds. Successful writes may still be slow; zero write failures alone
  does not establish low output latency.
- Add a blocked-write regression with 200 trigger/rumble updates: feedback
  capture remains non-blocking and only the latest pending states, including
  recoil cancellation, are sent after the blocked write completes. Add 12 WPF
  initialization/phase/tab regression scenarios.
- **Still requires hardware validation:** the reporter confirms beta.10 fixes
  detection and input lag, but delayed recoil in Cyberpunk is not yet reproduced
  or confirmed fixed. Retest with the instrumented build, stop the bridge
  cleanly, and collect `tray_bridge.log` to distinguish queue delay from slow HID
  writes. No new release package or version change is included in this work.

### APEX 6 Pro native grip intensity ([#12](https://github.com/ReynArts/ApexSenseBridge/issues/12))

- Automatically bypass the envelope activation threshold on APEX 6 Pro (effective
  0), including launches from Tray/Playnite that pass the shared APEX 4/5 setting.
  Preserve that saved setting, the conventional-motor filtering, HID rumble and
  the remaining envelope mapping. Native PCM already bypasses gating since beta.10.
  Diagnostics expose the effective zero threshold; UI hints clarify model scope.
- Prepare experimental CLI-only `--apex6-haptic-gain 100..200` for quiet native
  grip PCM. Default 100 remains bit-identical to beta.10. Higher settings use
  continuous amplitude companding, preserving zero/sign and full-scale endpoints
  without hard clipping, rather than multiplying every game by two. This changes
  amplitude dynamics, not actuator calibration, and requires hardware comparison.
- Restrict the gain option to a verified APEX 6 Pro with `--rumble`; ordinary
  vibration strength/mute still applies afterwards. Gain does not affect trigger
  rendering, envelope fallback, HID rumble, stereo routing or frame rate. APEX 4/5
  behavior remains unchanged.
  Startup and JSON diagnostics record the selected PCM gain. No UI preset,
  automatic gain, frequency remapping or firmware/driver changes are added.
- Beta.10 feedback confirms restored Endfield trigger consistency and good
  PRAGMATA behavior on the reporting tester's setup, while ZZZ grip intensity
  remains weak on another setup. Do not treat those results as universal
  compatibility or as proof that lowering the threshold changes native PCM.
  See the updated hardware comparison checklist. Existing beta.10 packages are
  not replaced by this unreleased adjustment.

## 1.0.0-beta.10

### Open-issue fixes

- **Apex 4 gyro completion ([#10](https://github.com/ReynArts/ApexSenseBridge/issues/10))**:
  preserve the capture-derived calibration at 100% while exposing bounded
  25–400% global sensitivity and a separate yaw correction in the engine,
  Tray and Playnite. This addresses the hardware validation result that all
  axes work in game but remain weak, especially yaw, without pretending the
  available free-hand captures provide factory calibration.
- **Stale external session after startup timeout ([#15](https://github.com/ReynArts/ApexSenseBridge/issues/15))**:
  after a cooperative stop timeout, forcibly reap only the exact engine child
  launched by Tray or Playnite. A failed initialization can no longer discard
  its process handle while the orphan keeps the global session lock.
- **Apex 4 degraded USB identity ([#26](https://github.com/ReynArts/ApexSenseBridge/issues/26))**:
  classify the reported 32-byte output interface separately from the full
  64-byte trigger interface. `identify` and bridge startup now state that HID
  writes can succeed while RT remains unavailable, and advise reconnecting
  instead of falsely reporting complete adaptive-trigger support.

### APEX 6 Pro fixes ([#12](https://github.com/ReynArts/ApexSenseBridge/issues/12))

- **Known Pro variants**: accept the official `0x98` Phantom Blade Zero identity
  alongside `0x96`, retaining checksum and grip/trigger capability checks.
  Non-Pro `0x95` and unknown models remain refused before motor writes. A valid
  but unsupported identity reply is reported explicitly instead of a timeout.
- **Simultaneous trigger carriers**: continuous native feedback/vibration uses
  a shared 1 kHz sample clock, including muted zones and independently installed
  effects. Identical effects no longer remain phase-shifted after asymmetric
  presses and unnecessarily fall back to alternating half-duty routing.
  Different effects/strengths still require the protocol's alternating route.
  This fixes a reproducible renderer defect; Endfield's reported progressive
  weakening still needs an on-controller before/after comparison.
- **Native Bow `0x22`**: decode the captured zones and independent draw/snap
  strengths. Render a bounded draw-progress texture and a single 16 ms snap,
  rearmed after release, including start zone zero. A held trigger does not
  repeat the snap. This is a tactile approximation, not mechanical resistance.
- **Quiet native grip haptics**: preserve native PCM at unity gain instead of
  discarding each quiet 8 ms block below the global audio activation threshold.
  The threshold still controls envelope fallback; strength/mute settings still
  apply. No automatic boost, clipping, speaker-audio substitution or firmware
  change is introduced. Historical PCM threshold-drop counters remain zero;
  telemetry identifies the new `native-pcm-preserved` policy.
- **Windows audio preflight**: inspect the newly observed virtual controller's
  mix channels and speaker masks before announcing APEX 6 PCM-session readiness.
  Stereo, unknown and missing endpoints produce actionable quadriphonic-setup
  guidance and diagnostics. Inspection is read-only; ASB does not overwrite
  Windows audio formats or select the virtual controller as the default output.
  Automatic quadriphonic configuration and live game-audio reacquisition after
  bridge recreation are not claimed fixed.

### Release identification and validation

- **Catalogue packaging regression**: restore the 29 manual-fix flags and
  PCGamingWiki guidance URLs lost in the supported-games merge, from the last
  pre-merge catalogue. Current games, capabilities, profiles, covers and
  executable mappings are preserved; no new compatibility claim is invented.
- Engine help, Windows product versions, Tray/Playnite informational versions
  and setup display identify `1.0.0-beta.10`; numeric `1.0.0` versions, install
  identity and user settings remain compatible. Release checks verify the full
  candidate label as well as the numeric version. Setup and portable include
  the updated APEX 6 validation checklist under `Docs`.
- APEX 4/5 input, FORCEADAPT translation, rumble and audio timing paths remain
  unchanged. The multichannel preflight is requested only for APEX 6 grip-PCM
  sessions. Hardware/game validation and clean-VM installation remain release
  gates; automated tests do not establish physical fidelity.

## 1.0.0-beta.9

### Touchpad & Motion

- **Death Stranding 2 touchpad remapping ([#5](https://github.com/ReynArts/ApexSenseBridge/issues/5))**:
  `View/Back` sends a right-side touchpad click immediately and preserves the
  physical hold duration for Likes, communication and changing the Like icon.
  `LB + Menu` sends a left-side click for Photo Mode, consuming the chord until
  both buttons are released. Automatic Tray/Playnite selection and manual
  profile selection are supported; older standard catalogue entries inherit
  the embedded remapping. Other games remain unchanged. In-game validation
  is still required.

- **Experimental APEX 4 motion decoding**: use the native signed 16-bit gyro
  fields found in the 2026-09-30 USB and dongle captures, including split yaw
  bytes 18/20, instead of firmware mouse deltas. Correct accelerometer axis
  orientation, add captured-report regression tests, and clarify diagnostic
  yaw/roll instructions. Gyro gains are empirical estimates, not factory
  calibration; on-device direction/sensitivity and in-game behavior still
  require tester validation.

### Tray application and shared features — APEX 4/5/6

- **Guided disconnection recovery**: after a confirmed runtime controller or
  virtual-stream disconnection, or physical-input stream loss (including sleep
  with a dongle still connected), Tray pauses automatic activation and offers a
  voluntary bridge restart with the original game, profile and APEX slot.
  Controller identity, virtual DualSense readiness, HidHide isolation and final
  runtime readiness are displayed from token-scoped structured IPC. A failed
  retry remains paused; dismissing the notice does not silently restart it.
  Games are never terminated or relaunched automatically and may need restarting
  to reacquire the recreated DualSense. Playnite-owned interruptions remain
  owned by Playnite and display guidance rather than a Tray takeover.

- **Tray game settings and session status**: optional per-game executable path,
  learned-path choices and exact configured-path detection; explicit session
  phases, owner, controller, game/profile and refusal/stop reasons, including
  sessions managed by the updated Playnite extension. Prepared `.exe` launching
  is now in controller diagnostics rather than the dashboard.
- **Controller feel**: global Tray trigger/vibration strength (0–100%) and
  audio-haptic threshold (0–95%), applied at next session startup on APEX 4/5/6.
  Output scaling preserves effect travel, timing and frequency; zero strength
  stops the corresponding effect. APEX 6 PCM channels now honor the threshold.
- **Clear main entry point**: launching the engine without arguments opens the
  Tray application. Windows file descriptions, installer shortcuts and usage
  distinguish the main Tray application from the command-line engine.

### APEX 6-specific fixes

- **APEX 6 trigger-vibration decoding ([#12](https://github.com/ReynArts/ApexSenseBridge/issues/12))**:
  reads native `0x26` frequency from effect byte 9, not reserved byte 10. Empty
  native zone masks and zero-frequency vibration are valid stop requests rather
  than rejected effects. This corrects a confirmed beta.8 decoding defect;
  Endfield's zipline effect still needs an in-game hardware retest.
- **APEX 6 feedback evidence**: keeps a bounded 64-transition trace with raw
  trigger bytes, elapsed time, side, position and acceptance status, plus the
  last active/rejected request for each side even after an off command. Reports
  malformed parameters separately from unsupported types and rejection-induced
  stops separately from explicit stops. Adds pre-filter 48 kHz audio peaks/RMS,
  filtered active-block RMS, thresholded channels and active queue-drop counts.
  The optional audio trailer is backward compatible; its collection is limited
  to waveform-enabled sessions. The integrated backend identifies its actual
  ASB patch version instead of printing a hard-coded label. No PCM gain, USB
  descriptor, driver installation or APEX 4/5 motor routing is changed by these
  fixes. The reported ZZZ freeze remains unconfirmed and is not marked fixed.

### APEX 4/5-specific fixes

- **APEX 5 simultaneous LT/RT stream guard**: combined-axis HID sessions now
  verify a live independent operator stream before announcing readiness, even
  when the requested onboard profile is already active. Missing or stalled
  streams receive one temporary raw-routing restart at startup and one at
  runtime; settings are snapshotted before changes and restored by the existing
  session/watchdog recovery. Runtime recovery neutralizes virtual input first;
  repeated loss stops cleanly instead of silently canceling aim while firing.
  Cached vendor pairs expire, mapped Space Station controls remain authoritative,
  and separate-axis, APEX 4/6 and explicit XInput sources are unchanged. Recovery
  attempts are logged. Call of Duty hardware validation is still required.

- **Adaptive-trigger translation fixes for Horizon reports on APEX 4/5 ([#22](https://github.com/ReynArts/ApexSenseBridge/issues/22))**:
  corrects defects in the existing adaptive-trigger support identified while
  investigating continuous left-trigger twitching in Horizon Zero Dawn
  Remastered and missing left-trigger effects in Horizon Forbidden West on
  APEX 5. Valid left-trigger vibration effects are no longer discarded or tied
  to grip rumble; native effect zones and strengths are decoded consistently
  for LT and RT, and empty native effects or zero-frequency vibration reset
  the corresponding trigger to Normal. Native weapon effects use the length
  of the resistance interval rather than its absolute end position, matching
  Space Station's breakthrough parameter. These shared translation fixes apply
  to all games using the affected effects on APEX 4/5, rather than a
  Horizon-specific profile. The current APEX 4/5 mapping still approximates
  multi-zone effects with a single start and peak strength. Resolution of the
  reported Horizon symptoms remains pending hardware validation in both games.

## 1.0.0-beta.8

- **APEX 6 DualSense trigger fidelity ([#12](https://github.com/ReynArts/ApexSenseBridge/issues/12))**:
  decodes native feedback, weapon, and vibration effects using their packed
  per-zone strengths. Frequency no longer raises trigger drive strength, weapon
  break is a short retriggerable pulse, and explicit off commands stop the
  corresponding actuator. The renderer remains specific to the APEX 6 voice
  coils; APEX 4/5 FORCEADAPT translation is unchanged.
- **APEX 6 haptic signal and session diagnostics**: reports actual trigger
  requests, supported effects, rumble updates, non-silent left/right PCM blocks,
  waveform peaks, output source, queue age, stale drops, route usage, and motor
  enable/disable counts. APEX 6 summaries no longer present inapplicable APEX
  4/5 effect and audio counters as zeros. The JSON telemetry gains an optional
  `apex6` object without changing the existing schema for other controllers.
- **APEX 6 grip routing**: a silent PCM channel no longer hides an active HID
  rumble request on that side. Blocks older than 24 ms are discarded rather
  than replayed after a transport stall.
- **Prepared game launch**: the Tray dashboard can select a game executable,
  wait for the bridge to become ready, then launch the game. Manual activation
  remains in effect until the user turns it off, accommodating launchers that
  exit before their child game process.
- **Experimental APEX 4 motion decoding ([#10](https://github.com/ReynArts/ApexSenseBridge/issues/10))**:
  decodes the legacy `04 FE` report's packed yaw/pitch rates, roll, and three
  accelerometer axes into the virtual DualSense input path. The capture tool
  now detects the firmware's all-zero IMU state and explains that gyro mapping
  must be enabled in the active onboard profile before recording.
- **APEX 5 Xbox Mode / AnyFSE trigger routing**: uses the controller's existing
  NewXInput `0xEF` vendor stream to recover confirmed simultaneous LT+RT presses
  in both Desktop and FSE. Mapped HID remains authoritative for profile-aware
  controls and either trigger used alone, while ordinary XInput remains a
  startup-only fallback and cannot collapse aim-and-fire input.

## 1.0.0-beta.7

- **APEX 5 simultaneous-trigger regression**:
  keeps mapped HID authoritative for buttons, sticks, and the D-pad while
  sourcing only LT and RT from the matching XInput device. Full-state XInput is
  now limited to startup when mapped HID has not produced its first report,
  preventing source alternation from releasing aim when fire is pressed.
- **APEX 6 idle-input resilience ([#12](https://github.com/ReynArts/ApexSenseBridge/issues/12))**:
  polls the independent XInput trigger axes while mapped HID is quiet and
  publishes a bounded heartbeat. This prevents an otherwise healthy stationary
  controller from tripping the mandatory one-second input watchdog, as observed
  during PRAGMATA testing.
- **APEX 6 waveform continuity ([#12](https://github.com/ReynArts/ApexSenseBridge/issues/12))**:
  replaces the single pending waveform slot with a bounded three-block,
  sequence-aware queue. Batched USB audio delivery can now be absorbed without
  unbounded latency, while gaps, duplicates, reordering, underruns, and genuine
  queue-overflow drops are reported separately.
- **Simultaneous-trigger diagnostics**: bridge session summaries and telemetry
  now record simultaneous LT/RT levels and report counts for both the physical
  input and virtual DualSense paths, making trigger-concurrency regressions
  directly observable in gameplay logs.
- **Bridge runtime modularization**: separates command-line option parsing,
  fixed-allocation runtime measurements, JSON support, and post-session
  telemetry from the hardware bridge command. The input-forwarding loop and
  its latency/button trackers remain allocation-free and inline, while new
  contract tests cover option compatibility, malformed numeric values,
  latency histograms, hold tracking, JSON escaping, and the telemetry schema.
- **Launcher configuration consistency**: Tray and Playnite now share one
  normalized bridge-argument builder, and manual forced-profile state is kept
  transient instead of being serialized into user settings. Production engine
  discovery no longer falls back to development build or distribution paths.
- **Portable-driver verification**: pins the portable HidHide dependency to
  the expected version and SHA-256 and verifies its product registration and
  service state before accepting or completing installation.
- **APEX 5 hardware regression validation**: an end-to-end dongle session
  sustained roughly 800 physical and virtual reports per second with no lost
  or coalesced reports. Simultaneous LT/RT reached 255 on both the physical and
  virtual paths, forwarding latency remained below 30 microseconds at p99, and
  virtual neutralization, trigger reset, profile recovery, and physical-device
  restoration all completed successfully.

## 1.0.0-beta.6

- **APEX 5 physical-input startup ([#15](https://github.com/ReynArts/ApexSenseBridge/issues/15), [#6](https://github.com/ReynArts/ApexSenseBridge/issues/6))**:
  standard controls now initialize from the mapped HID collection without
  waiting for the optional vendor motion stream. Vendor reports are merged as
  they arrive for gyro and accelerometer data, and the required raw-input
  transport is enabled temporarily with crash-safe restoration.
- **APEX 5 identity wake-retry resilience ([#17](https://github.com/ReynArts/ApexSenseBridge/issues/17))**:
  retries read-only APEX 5 identity verification commands across controller
  wake-up and benign detector races instead of aborting the session on the
  first missing reply.
- **APEX 5 mapped-HID XInput fallback ([#18](https://github.com/ReynArts/ApexSenseBridge/issues/18))**:
  adds a seamless XInput polling fallback if the primary mapped-HID collection
  times out, preventing input stalls while continuing to drain vendor motion
  reports.
- **APEX 6 independent trigger input ([#12](https://github.com/ReynArts/ApexSenseBridge/issues/12))**:
  preserves the event-driven mapped-HID controls while sourcing only LT and RT
  from the matching XInput device. This works around the controller's mapped HID
  collection collapsing simultaneous trigger presses, without changing the
  APEX 4 or APEX 5 input paths.
- **APEX 6 haptic strength and cadence**: expands grip waveform samples to the
  full safe signed 8-bit range, uses a high-resolution 125 Hz hardware deadline,
  and keeps VIIPER isochronous completion pacing on an absolute timeline rather
  than accumulating scheduler lateness. Integrated `libVIIPER v0.7.0-asb12`
  and sidecar `v0.7.0-asb10` contain the corrected pacing.

## 1.0.0-beta.5

- **APEX 6 hardware-validation follow-up**: corrects the reversed Flydigi HID
  LT/RT axis ordering shared with the APEX 5 mapped-HID path, drives the APEX 6
  trigger voice coils with bipolar AC instead of a DC force level, and reports
  the APEX 6 realtime routing state accurately in session diagnostics.
- **APEX 6 realtime haptic pacing**: paces each virtual DualSense isochronous
  audio transfer by its USB packet duration instead of completing every URB
  after a fixed 2 ms. This prevents the 1 kHz waveform from being consumed
  roughly six times too fast and losing most samples before the 125 Hz hardware
  writer can render them. The behavior is gated by the APEX 6 waveform opt-in;
  APEX 4/5 keep the original VIIPER path and timing. Diagnostics now report
  rendered waveform blocks and average/maximum APEX 6 HID write duration.
- **Upgraded VIIPER Sidecar & Library**: incorporates `libVIIPER v0.7.0-asb11`
  and sidecar `v0.7.0-asb9` with packet-duration USB pacing and refined
  decimated haptic stream delivery.

## 1.0.0-beta.4

- **In-app project support**: adds a dedicated, prominently placed Ko-fi card
  to the Tray settings while keeping donations visually and functionally
  separate from technical support.
- **Consent-driven bug reports**: adds a localized report window requiring only
  a title and explanation, with up to five optional screenshots, a previewable
  anonymized installation diagnostic, and a prefilled GitHub issue draft. The
  diagnostic reads only bounded local metadata when explicitly requested and
  adds no timer, background scan, bridge activity, or idle network traffic. The
  report entry uses the supplied vector bug icon and supports gamepad settings
  navigation.
- **Manual-fix game safety ([#14](https://github.com/ReynArts/ApexSenseBridge/issues/14))**:
  the PCGamingWiki synchronizer now imports
  `RequireManualFix` separately for adaptive triggers and haptic feedback.
  Games whose selected features require an external modification no longer
  activate the bridge and hide the working physical XInput controller. The
  Tray identifies them with a localized badge and one-shot notification that
  links to their PCGamingWiki instructions.
- **Initial APEX 6 Pro realtime-haptics port**: recognizes the verified
  `37D7:2502` / usage-page `FFA0` interface and its `0x96` identity without
  routing it through the APEX 5 protocol. A dedicated 125 Hz writer performs
  the `0x53` enable/disable handshake and streams `0x57` blocks containing
  eight 1 kHz subframes for the two grip voice coils and the routed trigger
  force channel. Independent LT/RT programs are position-gated and multiplexed
  without starting any realtime worker on APEX 4 or APEX 5.
- **Native APEX 6 haptic waveform transport**: VIIPER retains the existing
  energy/peak/transient frame used by APEX 4/5 and additionally low-pass
  decimates the virtual DualSense stereo haptic endpoint from 48 kHz to eight
  signed 1 kHz samples. Integrated `libVIIPER v0.7.0-asb11` and sidecar
  `v0.7.0-asb9` expose the new frame while preserving the existing format.
- **Safe APEX 6 diagnostics and shutdown**: `identify`, `test-trigger`,
  `test-rumble`, `clear`, and `bridge-triggers` select model-specific behavior.
  Shutdown sends repeated neutral blocks followed by both motor-disable frames;
  protocol, identity, waveform, and streamer tests ensure APEX 6 commands can
  never be sent to APEX 4/5 transports. Real-hardware validation is still
  required before marking APEX 6 support fully verified.
- **Xbox Mode / AnyFSE input and Space Station compatibility**: the APEX 5
  reader now combines the mapped game-controller HID collection with the
  vendor motion stream instead of polling XInput. Full Screen Experience can
  no longer neutralize the bridge's standard controls, and Space Station's
  onboard mappings remain authoritative across Desktop ↔ FSE transitions.
- **Stellar Blade ranged attacks ([#6](https://github.com/ReynArts/ApexSenseBridge/issues/6))**:
  the virtual DualSense now mirrors host
  timestamps and synthesizes the adaptive-trigger mechanism state reported by
  real hardware. Weapon effects advance through ready, firing, and fired as RT
  crosses the game-defined break points, so games that consume Sony's raw
  trigger-status bytes no longer see an analog press with a permanently idle
  trigger. Neutral trigger-arm, device-timestamp, and wired-connection metadata
  now also match a physical USB DualSense.

## 1.0.0-beta.3

- **APEX 4 wireless stability**: avoids the trigger apply flag that stalls the
  controller over its 2.4 GHz receiver, and paces/coalesces trigger and rumble
  writes on a background writer so game input and haptics no longer queue
  behind vendor commands.
- **Game detection exclusions**: a removed game can be added again; both its
  normalized identifier and display-title alias are now cleared together.
- **Interactive Controller Diagnostic & Test suite (`ControllerTestWindow`)**:
  - **6-axis Gyroscope & Accelerometer Suite (`TabGyro`)**: Real-time Artificial Horizon flight instrument with dynamic pitch elevation and roll banking; six telemetry gauges tracking angular velocity (DPS X/Y/Z) and gravitational acceleration (G-force X/Y/Z) at ~300 Hz; dynamic motion state detection (Stationary vs Moving) and interactive zero-calibration centering.
  - **Adaptive Triggers Testing**: Real-time excitation of force feedback motors across multiple modes (Progressive Resistance, Weapon Break/Snap, Haptic Vibration, Elastic Bow Tension) and 4 resistance levels (Soft, Medium, Strong, Rigid/Ultra) with instant zero-reset.
  - **Dual Rumble Motors Testing**: Independent and combined testing of heavy low-frequency and light high-frequency motors with 0-255 sliders, presets (20%, 50%, 100%), and 1-second pulse triggers.
  - **LightSync RGB LED Testing**: Direct color customization and preset testing through the APEX 5 working LED configuration, with instant profile restoration and no flash commit.
  - **Virtual DualSense Visualizer & Persistence Verifier**: Interactive real-time vector visualizer of a PlayStation 5 DualSense controller with pixel-perfect focus highlight overlays and verification of hardware NVRAM persistence and disk configuration integrity.
  - **Zero-Cost Idle Architecture**: In tray/background mode, polling timers and test execution sub-processes are completely shut down (strictly 0% CPU and HID bus overhead).
- **APEX 5 End-to-End Motion Support**: Decodes all three gyroscope and accelerometer axes from the event-driven vendor stream, converts accelerometer scale to virtual DualSense calibration, and forwards all six signed axes through VIIPER.
- **Real Physical Battery & Charge Reporting**: Reports physical controller battery percentage and charging state via VIIPER report byte 53 (`kDischarging = 0`, `kCharging = 2`, `kFull = 4`), with periodic 15-second non-blocking refresh.
- **Dynamic DualSense Lightbar (RGB) Synchronization**: Intercepts virtual DualSense lightbar packets and updates every APEX 5 working RGB frame to one uniform color in one continuous latched transfer, followed by a single unlock packet. Packet runs use protocol-relative indices and wait for the controller's acknowledgement after every report, preventing shifted frames and dropped colors with the smallest reliable transfer sequence. Shutdown restoration uses the same atomic path, avoiding a final half-profile/half-lightbar mixture. No flash commit is sent, and the non-functional factory `0xF5 TestLed` path is no longer used. Configurable via `--sync-lightbar` CLI switch, Tray dashboard, and Playnite extension.
- **Faithful Lightbar Output Filtering**: `libVIIPER v0.7.0-asb8` now carries RGB bytes together with the DualSense `LIGHTBAR_CONTROL_ENABLE` bit in its raw feedback frame. Rumble-only and trigger-only reports are ignored by LightSync instead of being misread as black, eliminating invented color transitions and intermittent flashing.
- **Call of Duty / Playnite Input Reliability**: Uses the APEX 5 vendor HID stream for motion and its matching XInput slot for sticks, triggers, D-Pad, and buttons, then forwards the merged state through the isolated virtual DualSense. Automatic onboard profile switching remains enabled; the bridge waits for the delayed firmware transition, restarts controller and raw-data routing, reopens the hybrid backend, requires three fresh reports, and resynchronizes the virtual controller before Playnite launches the game. Original routing is restored after normal exits and crashes.
- **Physical Input Stall Protection**: Stops a bridge session after one second without a fresh event-driven physical report instead of indefinitely replaying a frozen neutral or cached state through an apparently connected virtual DualSense.
- **LightSync RGB CPU Fix**: Replaces the RGB rate limiter's active wait with a blocking condition-variable wait. Enabled synchronization remains capped at 12.5 Hz without consuming a CPU core between writes; disabling RGB now creates no RGB worker, performs no RGB HID writes, and installs no RGB feedback branch.
- **Gamepad-First Console UI**: Full 2D D-Pad / thumbstick navigation across Tray library and settings window (`GameListWindow`), featuring analog stick deadzone hysteresis, debounce protection, contextual HUD actions, and official Xbox Game Bar button glyphs (A, B, X, Y).
- **Live Controller Hot-Plug Detection**: Polling connected Flydigi hardware every 2 seconds (`ControllerDetectionService`) to dynamically distinguish APEX 4, APEX 5, unsupported devices, or disconnected states with live status badges.
- **Modernized Localization Architecture**: Embedded UTF-8 JSON language files (`en.json`, `fr.json`, `es.json`, `zh.json`) with strict key parity, supporting optional local folder overrides and automated English fallback.
- **Dedicated Modal Language Picker (`LanguagePickerWindow`)**: Controller-friendly grid navigation replacing inline radio selectors.
- **Hardened Virtual DualSense Startup & Recovery**: Preserves and concatenates pending recovery errors instead of overwriting diagnostic traces.
- **Playnite Extension 1.0.0 Alignment**: Updated extension manifest, assembly metadata, settings view with Lightbar sync toggle, and streamlined session launching.

## 0.6.3

Full validation and uninstall-policy details are documented in the 0.6.3 release notes.

- Never removes usbip-win2 from the ApexSenseBridge uninstaller. The Control
  Panel and silent uninstall no longer expose the legacy dependency-removal
  switch, so the upstream USB filter can only be removed separately by the user
  through Windows Settings.
- Preserves HidHide unless the user accepts a separate default-No prompt and a
  fresh-install provenance marker, exact version, product registration and
  service check all succeed. Incomplete or foreign HidHide installations are
  rejected during setup instead of being overwritten.
- Preserves settings, logs, learned bindings and Playnite profiles by default.
  Their separate removal prompt defaults to No; silent deletion requires the
  data-only `/REMOVEUSERDATA` switch.
- Restricts automatic updates to the exact setup asset in the official GitHub
  repository, validates product/version metadata and a trusted Authenticode
  signature, and pins the signer to the installed ApexSenseBridge publisher.
- Adds release contracts for source/tag version consistency, exact artifact
  naming, checksums and publisher signatures, and runs the full CTest suite
  before GitHub can publish a release.
- Closes a narrow Tray shutdown race so a newly learned executable binding is
  marked for synchronous persistence before it becomes visible to readers.

## 0.6.2

- Adds native usbip-win2 0.9.8.0 attach-ABI support to both integrated VIIPER
  and its sidecar, while retaining the two older ABI fallbacks. The command
  fallback now also resolves the standard USBip installation directory instead
  of requiring `usbip.exe` to be present in `PATH`.
- Replaces the vulnerable bundled usbip-win2 0.9.7.7 prerequisite with the
  Microsoft-attestation-signed OSSign 0.9.8.0 x64 build from upstream commit
  `83bd1f78`. This contains both the 0.9.7.7 send-spinlock fix and critical
  memory-corruption fix `4139f44`; installer, portable helper and build-time
  SHA-256 checks are pinned to the exact signed payload.
- Refuses to preserve or upgrade older USBip packages in place. Users with a
  0.9.7.x installation must uninstall it and restart first, avoiding the known
  nested-uninstaller hang while preventing continued use of vulnerable drivers.
- Fixes the installer's post-prerequisite registry checks using section-escaped
  product IDs inside Pascal Script. A successful USBip installation is no
  longer misreported as failed or as unregistered driver remnants; existing
  HidHide installations are detected through their correct product key too.
- Temporarily hides Space Station's verified GeniTech gamepad bus and its
  DualSense/XInput proxies while a bridge session is active, preventing its
  obsolete or duplicate controllers from appearing beside ApexSenseBridge's
  current A-0630 DualSense.
- Preserves Space Station keyboard and mouse remapping by keeping its service
  whitelisted and leaving its distinct shortcut endpoints visible. The full
  pre-session HidHide configuration is restored when the session ends or is
  recovered after an unexpected exit.
- Prevents Tray and Playnite sessions from terminating or replacing each
  other's bridge/VIIPER processes. The engine now owns a machine-session mutex,
  and the Tray stops only the child session it created.
- Rejects weak fuzzy matches for short game names such as `Control`, preventing
  utilities such as Controlify or controller-control panels from repeatedly
  activating the bridge. Exact title, executable and Steam AppID matches remain
  supported.
- Improves game detection and executable learning with independent concurrent
  process tracking, a stable 30-second observation window that is not restarted
  by repeated sightings, limited-rights path resolution for most elevated game
  processes, reliable persistence on shutdown, and detection diagnostics under
  `%LocalAppData%\ApexSenseBridge\logs`.
- Retries transient HidHide control-device access failures and reads the final
  active/device/application lists back before reporting `Ready`. Windows error
  5 now includes an actionable restart/repair message instead of a raw failure.
- Gives the standalone Playnite package a readable release filename:
  `ApexSenseBridge-Playnite-0.6.2.pext`.
- Adds independent per-game controls for bridge activation, automatic touchpad
  remapping, and APEX 5 onboard profiles 1-4 in Playnite. The standalone tray's
  compatible-games list also stores an optional onboard profile per game.
- Switches the selected APEX 5 onboard profile only for the game session and
  restores the exact previous profile on exit. The crash watchdog and RunOnce
  recovery marker now protect both HidHide visibility and profile restoration.

## 0.6.1

- Kept Flydigi Space Station keyboard and mouse shortcuts available during an
  active DualSense bridge by granting its installed `SpaceStationService.exe`
  targeted access through HidHide. The physical APEX game interfaces remain
  hidden from games, preserving the existing double-input protection.
- Replaced the virtual DualSense's mixed A-0356/0x0630 firmware identity with
  the complete 64-byte report captured from current 0x0630 hardware.
  PlayStation Accessories and native games no longer see an obsolete controller
  while runtime telemetry reports the newer update word.

## 0.6.0

- Added Authenticode digital code signing support (`sign-windows-artifacts.ps1`)
  for all release binaries (`ApexSenseBridge.exe`, `ApexSenseBridgeTray.exe`,
  `ApexSenseBridgeControl.exe`, `viiper.exe`, `libVIIPER.dll`, and `ApexSenseBridge-Setup.exe`)
  as well as the Playnite extension, ensuring release integrity and eliminating
  Windows SmartScreen warnings.
- Added full Flydigi APEX 4 hardware bridge support over wired USB and 2.4 GHz
  receiver on retail DeviceTypes `84` and `103`, firmware `0x6830`/`0x6837`:
  read-only identity verification, complete 32-byte `04 FE` event-driven input
  decoding on vendor interface `MI_02`, grip rumble, and FORCEADAPT trigger resistance.
- Implemented targeted HidHide isolation for APEX 4, hiding both the `MI_00`
  gamepad and `MI_01` auxiliary HID mouse nodes while leaving the `MI_02/MI_03`
  vendor transports accessible to prevent double-input or sticky aim.
- Added dynamic game library learning and executable tracking to the Standalone
  Tray application (`ExecutableLearningService.cs`, `LearnedExecutablesWindow.xaml`),
  supporting exact executable resolution, launcher filtering (Steam/Epic/EA),
  and cover caching without runtime external web requests.
- Added clarification in documentation and troubleshooting on upstream `usbip-win2`
  kernel driver instability (issue #172), confirming that BSOD risks occur strictly
  within the third-party kernel driver and not in user-space ApexSenseBridge.
- Hardened APEX 4 isolation so launch fails closed unless both HID and USB nodes
  for the `MI_00` gamepad and `MI_01` auxiliary input have been identified.
- Added last-active adaptive-trigger type and translated FORCEADAPT parameters
  to session telemetry for diagnosable trigger effects.
- Added a compact, no-install APEX 4 tester bundle and interactive validation
  script (`scripts/Test-Apex4-Full-Session.ps1`, `scripts/Test-Apex4-Port.ps1`).

## 0.5.0

- Promoted the in-process `libVIIPER v0.7.0-asb5` backend to the official
  default after complete Call of Duty and Spider-Man 2 hardware validation.
  The release payload still contains the validated `asb3` sidecar and falls
  back to it automatically when the DLL or its ASB exports are unavailable.
- Added an advanced `--virtual-backend auto|integrated|sidecar` selector for
  controlled A/B validation. `auto` prefers the integrated DLL and retains the
  sidecar as its compatibility fallback.
- Hardware-validated asb5 in Call of Duty with full-range sticks and triggers,
  active adaptive-trigger and grip-rumble feedback, no lost input or write
  failures, and 0.671-1.545 ms p99 forwarding latency. Spider-Man 2 additionally
  validated touchpad taps plus up/down/left swipes and active audio haptics.
- Added the integrated DLL to the installer, portable ZIP and release CI while
  keeping `viiper.exe` beside it for automatic recovery.
- Removed the integrated backend's roughly two-second USB/IP attach penalty.
  Its private server now binds an ephemeral TCP port in the form expected by
  usbip-win2, while an ASB-only accept guard rejects every non-loopback client
  before any USB/IP payload is read. On the APEX 5 test system, a stabilized
  hardware launch fell from about 2.33 s to 0.28 s total initialization, with
  device attachment near 1 ms, roughly 800 Hz virtual HID input and no lost
  physical reports.
- Added per-stage virtual-backend initialization telemetry. Bootstrap, server,
  bus, device, feedback and initial-input timings are now present in both the
  console summary and telemetry JSON, making integrated/sidecar startup costs
  directly comparable.
- Fixed final telemetry for the automatic integrated/sidecar backend selector.
  Closing a session no longer discards the backend name, input/output counters
  or audio-haptics counters before the summary and JSON report are generated.
  With virtual-input verification enabled, the virtual report rate now uses
  the actual observed HID stream instead of only changed-state submissions.

## 0.4.0

- Removed the obsolete Spider-Man 2 WGI compatibility override completely:
  the CLI switch, registry mutation, recovery marker and Steam-closed launch
  requirement are gone. The profile keeps its verified touchpad gestures and
  works through the same path in Playnite and automatic standalone detection.
- Made Spider-Man 2's camera remapping behave like the original Xbox control:
  successive long D-pad Up presses now alternate touchpad swipe up (open) and
  swipe down (close), while short presses remain unchanged. The behavior is
  automatic in both Playnite and the standalone detector.
- Promoted the post-0.3.0 VIIPER `v0.7.0-asb3` backend to the official release
  payload after Call of Duty and Spider-Man 2 validation. The reproducible build
  kept the upstream libVIIPER output API intact, and isolated the complete
  adaptive-trigger/audio-haptics stream behind an ASB extension. The port adds
  composite USB audio, USB/IP isochronous transfers, old-wire input adaptation,
  firmware `0x0630`, usbip-win2 ABI fallback and regression tests. Bare upstream
  VIIPER builds are now rejected because they omit the required feedback fields.
  The second prototype restores the exact 273-byte standard DualSense HID
  descriptor instead of v0.7's shared 427-byte descriptor containing Edge-only
  reports, after Call of Duty rejected the inconsistent standard-controller
  identity.
- Fixed COD's 48-byte HID `SET_REPORT` path in `asb3`. The preceding prototype
  removed report ID `0x02` only from padded 64-byte writes, shifting flags,
  motor values and both adaptive-trigger payloads by one byte for short writes.
  Added an exact 48-byte regression fixture covering every routed field. The
  resulting prototype is validated in Call of Duty with full virtual input and
  feedback; the apparent right-stick regression was COD's in-game Aiming Input
  Device left on Mouse, not an input-proxy defect.
- Completed the VIIPER `v0.7.0-asb3` in-game regression pass in Spider-Man 2:
  lossless full input, 94 active adaptive-trigger effects, peak-preserving
  audio-haptics routing, clean motor/trigger shutdown and exact touchpad-click
  hold preservation. The release builder, installer, portable ZIP and GitHub
  workflow now all consume the promoted v0.7 backend.
- Fixed near-continuous false grip rumble in Call of Duty by no longer treating
  DualSense `HAPTICS_SELECT` alone as validation of the compatibility-motor
  bytes. Only `COMPATIBLE_VIBRATION` or `COMPATIBLE_VIBRATION2` now updates the
  APEX motors, matching Sony's Linux driver semantics.
- Added automatic Playnite profile selection from normalized game titles and
  installation-folder names. Only the four verified games are recognized;
  unknown titles remain native XInput. Manual profiles take priority, explicit
  per-game disable is now persistent, and both a global toggle and a
  restore-automatic menu action are available.
- Fixed the Playnite startup path so it actually resolves automatic profiles
  instead of consulting only manually saved profiles. Playnite and the
  standalone tray now pass the same explicit per-game touchpad profile into the
  engine; this also removes the contradictory legacy Spider-Man arguments.
- Replaced the global View-hold/up-swipe shortcut with conservative per-game
  touchpad profiles for Spider-Man 2, Miles Morales, Ghost of Tsushima and
  Warframe. The mapper now supports holds, modifier chords, four swipe
  directions, source-input consumption, safe short-tap replay, per-direction
  telemetry and an explicit `none` fallback. The legacy CLI switch remains
  accepted, while Playnite exposes the four verified profiles.
- Locked DualSense profiles to a mandatory full-input proxy: the physical APEX
  is hidden before `Ready`, all controls transit through ApexSenseBridge, and a
  proxy/isolation failure cancels the Playnite launch. Unconfigured games keep
  native XInput and start no bridge process.
- Added `PhysicalInputSource`, overlapped event-driven HID discovery and a
  lossless internal XInput fallback associated by APEX VID/PID. Replaced the
  fixed 4 ms loop with events/high-resolution waits and allocation-free mapping.
- Added buffered VIIPER TCP feedback, 5 ms peak-preserving audio aggregation,
  initialization-stage metrics and optional JSON latency/CPU/memory telemetry.
- Removed the remaining Playnite launch pause by bounding the initial loopback
  `connect()` itself; socket send/receive timeouts did not cover that call.
  Also reduced the pre-VIIPER audio snapshot to endpoint IDs and resolves slow
  topology properties only for newly-created endpoints in the background.
- Added the single offline Inno Setup installer, pinned usbip-win2 0.9.7.7 and
  HidHide 1.5.230 payloads, exact dependency ownership metadata, static MSVC
  runtime, a non-resident Win32 control panel and full uninstall/recovery paths.
- Prevented setup from entering usbip-win2's potentially hanging nested
  uninstaller. Healthy ABI-compatible 0.9.7.5-0.9.7.7 drivers are preserved;
  unsupported or damaged packages are rejected with repair instructions.
  Fresh installs are bounded, logged and verified, and releases also include a
  standalone portable ZIP with a one-time guarded driver helper.
- Added an acknowledged global maintenance-stop event. Uninstall now waits for
  virtual-input neutralization, VIIPER detach and controller-visibility/HidHide
  restoration before
  using `taskkill` only as a bounded fallback for a hung engine.
- Kept HidHide fail-closed after an unexpected engine exit: the recovery
  watchdog now waits for Playnite's game-stop signal before exposing the APEX
  physical interfaces again.
- Removed the engine path and XInput-index choices from the Playnite UI. The
  engine is resolved from HKLM and legacy fields are accepted only for migration.
- Fixed a Playnite Fullscreen race where residual `A/Cross` input could relaunch
  a game after it stopped. Shutdown now publishes a neutral virtual state,
  waits for physical release before restoring visibility, and debounces a
  duplicate same-game startup for four seconds.
- Made the Playnite release build independent of a local Playnite installation
  by pinning/verifying PlayniteSDK 6.16.0 and packaging the official ZIP-based
  `.pext` format in CI.
- Completed the `0.3.0` virtual DualSense output-capture milestone.
- Added an isolated `VirtualDualSense` interface and Windows VIIPER backend.
- Added `virtual-ds [--seconds N] [--json] [--viiper PATH]` with a static neutral
  input state and explicit `apex_routing=disabled` behavior.
- Added compact DualSense HID-output/audio-haptics frame decoding and counters
  for output, adaptive-trigger, rumble, audio, malformed, and unknown frames.
- Added compatible patched-VIIPER version checks, usbip-win2 missing-driver
  detection, sidecar launch, and clean stream/device/bus teardown.
- Added platform-independent protocol tests and a Windows fake-VIIPER lifecycle
  integration test. Real driver-backed enumeration remains to be validated.
- Built and started the real `v0.6.1-steamless9` sidecar from its pinned source.
- Updated the virtual DualSense firmware feature report from obsolete `0x0224`
  to current `0x0630`, matching VIIPER v0.7.0, and added runtime verification
  telemetry so native games can no longer silently reject adaptive feedback as
  outdated controller firmware.
- Installed the signed usbip-win2 `0.9.7.7` driver after creating a Windows
  restore point; deliberately avoided the officially warned-against `0.9.7.8`.
- Hardware-validated the virtual DualSense as Sony `VID 054C`, `PID 0CE6`,
  `MI_03` and captured output reports with clean device/bus teardown.
- Added the OpenFlydigi DualSense-to-FORCEADAPT trigger translation, guarded
  APEX routing, effect deduplication, detailed telemetry and automatic reset.
- Added the full-input proxy foundation so games associate actions and
  adaptive-trigger output with the same virtual DualSense.
- Hardware-validated that proxy mode makes Spider-Man 2 emit active type-33
  trigger effects, translated to APEX command 81 with no write failures.
- Initially used a 4 ms submission cadence to keep the emulated DualSense
  counter and sensor timestamp advancing; the current implementation is
  event-driven with keepalive only when physical reports stop.
- Added explicit `--isolate-apex` routing through the official signed HidHide
  driver. It targets only the selected controller's HID-game and XInput
  interfaces, preserves the FORCEADAPT handle, and is implied by the
  Spider-Man 2 profile.
- Added exact HidHide configuration snapshot/restore, an independent crash
  watchdog, an HKCU RunOnce power-loss fallback, and the manual
  `restore-controller-visibility` recovery command.
- Installed signed HidHide 1.5.230 after validating the Nefarius installer,
  MSI, Microsoft-signed driver and catalog. Its broken optional updater action
  was skipped with an external MSI transform; Windows uninstall registration
  remains present.
- Hardware-validated the complete Spider-Man 2 profile: all controls, adaptive
  triggers and touchpad gestures work when Steam is already running.
- Added optional standard DualSense rumble routing to the APEX grip motors via
  Flydigi command `0x12`, preserving low/high-frequency motor ordering. The
  route coalesces unchanged levels, reports detailed telemetry and always
  attempts a zero-motor command during shutdown.
- Added a gentle isolated `test-rumble` hardware command, extended `clear` to
  stop grip rumble, and added a dedicated rumble bridge test (7/7 tests pass).
- Hardware-validated Flydigi rumble command `0x12`, then added native DualSense
  audio-haptics translation using VIIPER's 5 ms energy/peak/transient windows.
  The route preserves stereo channels, mixes with standard rumble, coalesces
  small changes, caps writes at 200 Hz, exposes signal telemetry and fails safe
  to zero if the audio stream becomes stale.
- Corrected `dualsense_rumble_reports` to count only reports whose DualSense
  motor-enable flags request an update, excluding residual non-zero bytes.
- Added the Playnite-ready session IPC foundation: a validated 128-bit token,
  manual-reset Windows `Ready`/`Stop` events, a versioned 512-byte shared status
  block, initialization failure signalling, graceful stop polling and stable
  error messages. The Windows lifecycle test brings the suite to 9/9 tests.
- Implemented the official Playnite GenericPlugin (`playnite/ApexSenseBridge`)
  targeting .NET Framework 4.6.2 and the installed Playnite 10 SDK 6.16. It
  hooks `OnGameStarting`, `OnGameStopped`, `OnGameStartupCancelled`, and
  `OnApplicationStopped` to handle bridge launch, readiness verification, and clean
  shutdown without killing processes.
- Added per-game profile selection via Playnite context menu (DualSense standard,
  Spider-Man 2, and Disabled), showing the active mode with selection
  checkmarks and persistent configuration
  storage in Playnite's user data directory.
- Added a full WPF settings interface (`ApexSenseBridgeSettingsView.xaml`) with
  automatic installation status, rumble toggle, haptic threshold slider,
  timeout, and configured game profile overview.
- Added the automated extension packaging script (`scripts/build-playnite-extension.ps1`)
  producing `.pext` packages via Playnite `Toolbox.exe`.
- Added a configurable audio-haptics activation gate after the first physical
  Spider-Man 2 test showed that thousands of very short texture pulses feel
  nearly continuous on conventional APEX motors. The 12% default suppresses
  low-level texture and re-expands the remaining dynamic range; users can tune
  `--haptic-threshold 0..95`. Added low/medium/high frame buckets, active duty
  percentage and runtime telemetry.
- Hardware-validated the 12% haptic gate in Spider-Man 2: active audio windows
  fell from 35.65% to 5.07% while strong intensity variations remained.
- Fixed the XInput View/Back mapping for native DualSense games: it now emits
  touchpad click (`0x0002`) instead of Create/Share (`0x1000`), restoring the
  Spider-Man map action. Added a complete pure mapping test (10/10 tests).
- Added the read-only `xinput-view-test` diagnostic and bridge-side hold
  telemetry. Hardware measurements confirmed that a 6.465-second View hold
  reaches the virtual DualSense HID report without being shortened.
- Initially added `--view-hold-swipe-up` gesture emulation for controllers with
  no touch surface. It remains accepted for command-line compatibility, but the
  per-game mapper above now supersedes it. The codec carries both VIIPER touch
  contacts and the native suite now covers the profile state machines.
- Made VIIPER logging optional when an existing log file is inaccessible, so
  a logging ACL mismatch cannot prevent virtual-controller startup.
- Added automatic Windows default-playback protection around virtual DualSense
  creation. The bridge snapshots all playback roles, recognises only a new Sony
  `054C:0CE6 MI_00` audio endpoint, and restores the previous output only when
  Windows redirected a role to it. The DualSense endpoint remains enabled for
  haptic audio, with explicit status telemetry and a pure identity-guard test
  (11/11 tests pass).
- Hardware-validated the audio guard on Windows: VIIPER created an active
  `Wireless Controller` render endpoint, all three default playback roles were
  restored, and haptic-audio frames continued to arrive.
- Added strictly read-only `diagnose`, `diagnose --all-hid`, and `diagnose --json` commands.
- Added extended SetupAPI diagnostics: serial, feature-report length, hardware and compatible IDs, instance and parent IDs, class, friendly name, and USB `MI_xx` interface number.
- Added unit tests for HID relevance filtering and text/JSON formatting.
- Build script now clears CMake caches that still reference a previous source directory.
- Added Flydigi command `0x01` identity verification and an `identify` command.
- FORCEADAPT writes are now refused until the open device reports an Apex 5 `k5` DeviceType.
- Added bounded overlapped HID reads for reply handling without busy polling.
- Hardware-validated the Windows dongle path on an Apex 5 DeviceType `128`.
- Hardware-validated a gentle RT command `81` effect and automatic LT/RT reset.

## 0.2.2
- Fix MSVC build failure by including `<iterator>` for `std::back_inserter`.
- Build script now auto-detects Visual Studio Build Tools 2026 or 2022.
- Automatically clears a stale CMake generator cache when switching Visual Studio versions.

## 0.2.0

- Refactored the prototype into protocol / device / platform layers.
- Corrected the vendor HID transport framing to the measured `0x03 0x5A 0xA5` interface used by the APEX 5 command collection.
- Added strict APEX-family candidate filtering: VID `0x37D7`, PID family `0x2xxx`, usage page `0xFFA0`.
- Added native Windows HID enumeration using SetupAPI + HID APIs; no third-party runtime dependency.
- Added direct output-report transport with `WriteFile` and `HidD_SetOutputReport` fallback.
- Added `list`, `test-rt`, `clear`, and `dry-run` commands.
- Added a gentle physical RT test with automatic LT/RT reset.
- Added Ctrl+C-aware test loop and RAII cleanup.
- Expanded protocol tests.
