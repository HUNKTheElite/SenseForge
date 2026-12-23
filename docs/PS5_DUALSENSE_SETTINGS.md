# DualSense settings copied from PS5 games

SenseForge copies the layout of the controller settings menus in PS5 games, meaning the option names, choices, ranges and defaults, and connects every option to its own feedback engine. Only the menu structure is copied. No game assets or haptic data are copied. In the app you choose a layout under **DualSense settings layout**, and each game profile can set a default with `[settings] menu=<id>`.

## Layouts included

| id | Game | Options as they appear in the game | What SenseForge does with each |
|---|---|---|---|
| `ps5system` | PS5 console, Settings > Accessories > Controllers | Vibration Intensity (Off/Weak/Medium/Strong), Trigger Effect Intensity (Off/Weak/Medium/Strong), Volume (Speaker for Controller), Brightness of Controller Indicators | Master haptic gain, trigger gain, speaker gain, lightbar/LED brightness |
| `spiderman2` | Marvel's Spider-Man 2 | Vibration Setting: Experiential / Functional / Off; Vibration Intensity 1–10 | Experiential = every effect. Functional = gameplay cues only (impacts, shots, reloads, damage, warnings). Off = none. Intensity = master gain |
| `milesmorales` | Marvel's Spider-Man: Miles Morales | Haptic Feedback on/off (off = classic rumble) | HD haptics vs. classic style (no fine texture or ambience, body rumble only) |
| `gt7` | Gran Turismo 7 | Vibration Strength 0–100; Vibration Effect (Accelerator) Off/Weak/Strong; Vibration Effect (Brake) Off/Weak/Strong; vibration events: Off / Collisions Only / Collisions and Impacts | Master gain; separate R2 and L2 strength; event filter (Collisions Only = Functional) |
| `f1` | EA SPORTS F1 series | Adaptive Triggers Off/Weak/Medium/Strong; Trigger Vibration on/off; Vibration Strength; environmental effects | Trigger gain; vibrating trigger effects toggle; master gain; ambience filter |
| `gta6` | Grand Theft Auto VI (PS5) | Adaptive Triggers Resistance on/off; Adaptive Triggers Vibration on/off; Vibration | Resistance-type effects (feedback, weapon, bow) and vibrating effects switch independently |
| `gta5ps5` | Grand Theft Auto V (PS5) | Haptic Feedback Off/Low/Medium/High; Adaptive Triggers on/off | Master gain; trigger resistance on/off |
| `cyberpunk` | Cyberpunk 2077 (PS5) | Controller Vibration slider (range assumed 0–100); Haptic Feedback on/off; Adaptive Triggers on/off | Master gain; vibration on/off; trigger resistance on/off |
| `cod` | Call of Duty (PS5) | Trigger Effect: Off / Light / Full Haptics; Controller Vibration | Trigger gain tiers; body vibration on/off |
| `gowr` | God of War Ragnarök | Controller Vibration 0–10 | Master gain |
| `tlou` | The Last of Us Part I / II | Combat Vibration Cues; dialogue played as haptics (Part I); vibration intensity | Double pulse on hits and alerts; speech envelope felt through haptics (audio recognition path) |
| `re4` | Resident Evil 4 (remake) | Controller Vibration on/off; Adaptive Triggers on/off | Vibration on/off; trigger resistance on/off |

What the survey showed. PS5 games use a small set of controls, and SenseForge implements all of them:

1. **Overall vibration intensity.** Every game and the console have it, as a slider or as Off/Weak/Medium/Strong.
2. **Trigger effect intensity**, in tiers (Off/Weak/Medium/Strong, or Off/Light/Full).
3. **Experiential vs. Functional vibration.** Every haptic event in SenseForge is tagged as one or the other.
4. **HD haptics vs. classic rumble.**
5. **Trigger resistance and trigger vibration as separate switches.**
6. **Separate accelerator and brake trigger strength.**
7. **Event filters**, e.g. collisions only.
8. **Accessibility cues**: combat vibration cues and dialogue haptics.
9. **Controller speaker volume** and **indicator brightness**.

## Games without native haptics

Profiles set `genre=`, which picks a template of module gains and an audio-recognition bias. These templates are in `src/core/profile.cpp` → `genreTemplates()`:

| genre | Main emphasis |
|---|---|
| driving | Engine and road-surface texture, gear shifts, pedal resistance with ABS and wheelspin vibration |
| shooter | Trigger weight per weapon, recoil, reloads, explosions |
| action | Impacts, traversal, weather, mixed combat |
| horror | Heartbeat, tense footsteps, heavy weapon feel, little ambience |
| competitive | Functional cues only, light triggers, speaker off |
| flight | Engine rumble, wind and turbulence, throttle detent |
| sports | Impacts and contact, light triggers |
| platformer | Footsteps by surface, landings, playful speaker cues |

A game is handled in one of three ways:
- **Official telemetry** (BeamNG OutGauge, Forza Data Out): the game reports exact state and events.
- **Audio recognition**, for any game: SenseForge captures that game's audio (per-process loopback on Windows 10 2004 and later). It detects shots, explosions, impacts, footstep rhythm and engine tone, works out the play context (driving, combat or on foot), and feeds the game's low-frequency sound into the haptics.
- **Hybrid**: telemetry supplies the game state, and audio recognition adds what the game doesn't report, such as nearby explosions.

All three are external: nothing is installed into a game, and SenseForge never touches a game process.
