# SenseForge

**PS5-style controller feedback for PC games.** SenseForge brings DualSense haptics, adaptive triggers, speaker sounds and reactive light to PC games, including older ones that never supported the controller.

**[Download SenseForge 1.4.1](https://github.com/HUNKTheElite/SenseForge/raw/main/download/SenseForge-1.4.1-win64.zip)** for Windows 10 or 11 (64-bit), or [give a tip on Ko-fi](https://ko-fi.com/K3K52B19PL). This app was made free with love.

![SenseForge showing a live controller](docs/screenshots/home.png)

> SenseForge is an early release. It has been tested with automated tests and simulated games, but not yet on a Windows PC with a real DualSense. If something feels wrong, please [open an issue](https://github.com/HUNKTheElite/SenseForge/issues) and include the Activity list from Settings.

## Install

1. Download [SenseForge-1.4.1-win64.zip](https://github.com/HUNKTheElite/SenseForge/raw/main/download/SenseForge-1.4.1-win64.zip) and extract it somewhere you can write to, such as Documents.
2. Run `SenseForge.exe`. The app isn't code-signed, so Windows SmartScreen may warn you the first time.

**Updates:** SenseForge asks GitHub once a day whether there is a newer release and shows a card in the sidebar. It installs only when you click it, checks the download against GitHub's checksum, and keeps your settings and any profiles you edited. Turn checks off under Settings.

## Quick start

1. Connect the DualSense **with a USB cable**. HD haptics and the speaker use the controller's USB audio device. Over Bluetooth, SenseForge drives the classic rumble motors instead.
2. Run `SenseForge.exe`. Open **Demos** and pick a scene to try the effects without a game.
3. Start a game. SenseForge detects it, switches profile and starts the matching adapter. Fullscreen games without a profile get audio recognition, if *Enhance games without DualSense support* is ticked.
4. Closing the window keeps SenseForge running in the tray. To quit, right-click the tray icon and choose Exit.

## Ban safety

SenseForge is designed to stay outside the game. No anti-cheat vendor has reviewed it, so this is a design choice, not a guarantee:

- **No mods, plugins, DLL injection or game files.** The ScriptHookV plugin from v1.0 has been **removed** completely. Using it means switching BattlEye off, and leaving it installed while playing online was a real ban risk.
- **No access to game processes.** SenseForge only reads the public Windows process list to see which game is running. It never opens a handle to a game, reads its memory or hooks it.
- **No input of any kind:** no virtual controllers, no macros, no turbo or remapping. Button presses go from the controller to the game exactly as before.
- **Only external, official channels:** writing to your own controller (as Steam, DS4Windows and DSX do), listening to the game's audio output through the standard Windows capture API (as OBS does), and official telemetry features (Forza Data Out, BeamNG OutGauge).
- **Anti-cheat aware.** If an anti-cheat service is running (EAC, BattlEye, Vanguard, FACEIT, EA AC and others), the status line says so. Games with native support and anti-cheat, like Call of Duty, have **passive** profiles, so SenseForge doesn't even send them controller reports.

## PS5 features on the PC version of the same game

Every cross-platform game has a profile that lists the **PS5 version's DualSense features** and what the **PC version already does natively**. In `parity` mode, SenseForge supplies only the difference, and the matching PS5 game's own settings menu is shown in the app:

| Game | PS5 version | PC version natively | SenseForge adds |
|---|---|---|---|
| GTA V Enhanced | triggers, haptics, lightbar | triggers, police lightbar (Steam Input off) | haptics |
| Cyberpunk 2077 | triggers, haptics | triggers (2.1+, Steam Input off, wired) | haptics |
| Forza Horizon 5 | pedal triggers, surface/traction haptics | none | triggers + haptics (from official Data Out) |
| Metro Exodus EE | triggers, haptics | triggers, normal rumble | haptics |
| Spider-Man Remastered / Miles Morales, TLOU Part I, Ratchet & Clank, GoW Ragnarök, Witcher 3, CoD, RE4 (2023) | full | full (wired) | nothing (passive, native kept) |

Games without native support (BeamNG, FH4, GoW 2018, GTA SA, HL2, Skyrim, Fallout 4, NFS MW 2005, RE4 2007) get the full SenseForge treatment.

For GTA V Enhanced, SenseForge now works by audio recognition. It only listens to the game's sound, so it's safe in story mode and GTA Online.

## Controller speaker

The app has a **Volume** slider (0–100%, set on the controller's own speaker volume), **Mute**, and **Test speaker**. The PS5 console layout's "Volume (Speaker for Controller)" option controls the same thing, and each profile can set `speaker_volume=`. *Speaker cue level* sets how loud SenseForge's own cues are within that volume. The speaker needs USB.

## Controller not detected?

The Home page says what SenseForge found, and Settings > Activity has the details. Common causes:

- **The cable only charges.** Windows should make its "device connected" sound when you plug in. If it doesn't, try another cable and a USB port directly on the PC.
- **Another controller app has it.** DS4Windows, DSX, reWASD and HidHide can lock or hide the controller. Close them (including the tray icon), or add `SenseForge.exe` to HidHide's allowed apps, then plug the controller in again.
- **It isn't a DualSense.** SenseForge works with the PS5 DualSense and DualSense Edge, not PS4 or third-party controllers.

## New in 1.4.1

- **Clear reasons when a controller isn't detected**, instead of the same message every time.
- Notices when the controller is unplugged and reconnects by itself.
- Switches from Bluetooth to USB when you plug in the cable.

## New in 1.4

- **Updater** linked to this repository's releases.

## New in 1.3

- **New interface.** Drawn on the GPU, borderless, sharp at any display scaling. The controller on the Home page is live: touchpad colour, buttons, sticks, trigger resistance and haptic strength all mirror what is happening.
- **Quick panel** (Ctrl+Alt+Home): the main controls in a small window that stays on top without taking focus from the game. It needs borderless or windowed mode. It is an ordinary window, not drawn into the game, and it is replaced by the normal window while an anti-cheat service is running.
- **Lower resource use.**
  - The interface redraws only when something changes, at up to 60 fps while you use it and 30 fps for live meters.
  - In the tray, the interface and its graphics memory are released.
  - With no game running, the engine drops from 120 updates a second to about 8 and closes the haptics audio stream.
- **Fixes.** Effects no longer pile up while no controller is connected, status keeps updating while feedback is stopped, and the device scan only opens Sony devices.

## New in 1.2

These ideas come from studying DSX, HaptiChi and audio-to-rumble tools. They were implemented without any of those tools' virtual-controller drivers.

- **Audio-to-haptics chain:** 5-band haptic EQ, attack/release envelope, adaptive background gate, gamma, transient "punch" vs "texture", and **Voice Guard**, which mutes buzzing from dialogue.
  - **Stereo haptics** put left/right sound on the matching actuator.
  - Seven tone presets: Balanced, Punchy, Deep rumble, Fine texture, Cinematic, Music, Feel the sound (accessibility).
  - Three modes: Hybrid, Audio only, and Recognised events only.
- **More trigger effects:** Galloping (bicycle pedalling, a misfiring engine) and Machine (helicopter rotor, minigun, diesel idle). A safety guard blocks the firmware debug modes that can lock up the triggers.
- **Button-press haptics:** an optional click under your fingers on each press, plus 10% travel ticks on free triggers. It only reads the controller.
- **Controller info:** battery level with charge state (charging, full, fault), firmware version and feature level, a low-battery warning and a live trigger readout. Older firmware falls back automatically to classic rumble emulation.
- **Official telemetry:** EA SPORTS F1 22–25 (UDP: surfaces, kerbs, collisions, gears) and Assetto Corsa / ACC (Kunos's read-only shared-memory pages).
- **Safety and comfort:**
  - A Stop all feedback button and a **Ctrl+Alt+End** hotkey.
  - Auto-pause while the game is in the background.
  - A lightbar mode for when no game is running (static, breathing, rainbow, battery).
  - A Bluetooth rumble strength slider.

**Left out on purpose** (ban risk or game mods):
- virtual controllers (ViGEm), HidHide, remapping, macros, turbo, gyro/touchpad-to-mouse
- a DSX-compatible UDP listener (everything that sends to it is a game mod)
- telemetry that needs a DLL loaded into the game (rFactor 2 / Le Mans Ultimate, ETS2)

Bluetooth HD haptics (report 0x32) is reverse-engineered but not settled, so it waits for a hardware test.

## Other integrations

| Game | Adapter | Setup |
|---|---|---|
| BeamNG.drive | OutGauge UDP | Options > Other > Protocols > OutGauge → 127.0.0.1 : 4444 |
| EA SPORTS F1 22–25 | F1 UDP telemetry | Telemetry Settings → UDP on, 127.0.0.1 : 20777 |
| Assetto Corsa / ACC | Official shared memory | Automatic |
| Forza Horizon 4/5, Forza Motorsport | Forza Data Out | Data Out → 127.0.0.1 : 5300 (suspension, surface rumble, puddles, slip, rumble strips) |
| Any other game | Audio recognition | Automatic. Captures only that game's audio on Windows 10 2004+ |

To add a game, copy `profiles/TEMPLATE.ini.txt`. Exe names in the profiles are best-known values; if a game isn't detected, check its exe in Task Manager and edit `process=`.

## Native support is preserved

Each profile declares `native_dualsense` and a `mode`:
- `replace`: SenseForge drives everything.
- `augment`: SenseForge adds HD haptics. Windows mixes these with the game's own haptic audio. SenseForge leaves the HID features the game already drives (triggers, lightbar) untouched unless you opt in.
- `passive`: SenseForge does nothing.

Features SenseForge doesn't own keep their "valid" flags cleared in the output report, so the controller ignores them.

## Settings modelled on PS5 games

See `docs/PS5_DUALSENSE_SETTINGS.md`. The app can show the DualSense options of the PS5 console, Spider-Man 2, Miles Morales, GT7, F1, GTA VI, Call of Duty, God of War Ragnarök, The Last of Us and RE4, and each one controls the engine.

## Architecture

```
game ──► adapter (OutGauge / Forza Data Out / audio recognition) - all external
           │  universal GameState + GameEvents (vehicle, foot, weapon, vitals, environment)
           ▼
     FeedbackEngine ── vehicle · weapon · locomotion · environment · vitals · lights · speaker
           │                  (genre systems shared by every game)
           ├─► HapticSynth (procedural waveforms) ─► USB audio ch 3/4 (haptics), ch 2 (speaker)
           │                                      └► rumble motors (Bluetooth fallback)
           └─► OutputState (triggers, lightbar, LEDs) ─► HID report (USB 0x02 / BT 0x31 + CRC)
```

- `src/core`: protocol, trigger encoders, synth, waveforms, engine, profiles, settings menus, test scenarios (portable C++17)
- `src/adapters`: OutGauge, Forza, F1, Assetto Corsa shared memory, audio analyser (+ `src/core/audio_haptics` chain)
- `src/platform/win`: HID, WASAPI output/capture, process detection
- `src/ui`: the interface (portable, Dear ImGui with custom controls)
- `src/app`: runtime and Windows host (Direct3D 11, tray, hotkeys)
- `tools/make_art.py`: generates the controller artwork and icon. `build/linux/ui_preview` renders every page to PNG
- `tests`: unit tests. `src/tools/simulate.cpp`: offline renderer (`senseforge-sim drive` → WAV + trigger CSV)

Build: `make` (Linux tests and sim), `make test`, `make win` (MinGW-w64 cross-build).

## Known limits

- HD haptics and the speaker need USB. Bluetooth uses rumble emulation.
- If Steam Input is on for a game, Steam also writes lightbar/rumble reports, and these can flicker against SenseForge's. Turn off Steam's lightbar options, or use Steam Input only for games that need XInput.
- Games with no XInput/DualSense input support still need an input mapper (Steam Input or similar). SenseForge provides feedback, not button remapping.
- Audio recognition is less precise than telemetry: it detects moments (shots, explosions, impacts, steps, engine tone), not exact values like weapon type or ammo.
- A game with native DualSense support but no profile gets the full treatment and could clash with its own effects. Add a passive profile, or untick *Enhance games without DualSense support*.
- Visual (screen) context recognition is not implemented. Audio recognition is the fallback.

*SenseForge is an independent project, not affiliated with or endorsed by Sony or any game publisher. Game and product names belong to their owners.*
