# Status

What works, how it was checked, and what is open. Open work is tracked as GitHub issues; this page
names them but does not repeat them.

## What works

- **Boot and storage.** The title maps its own save drives (the disc-authentication step is stubbed,
  since there is no disc). Settings, Dynasty, roster, Create-A-Player and Create-A-School saves are
  written and read back after a restart.
- **Front end.** Every front-end menu, the pause and post-game menus and the Dynasty screens were
  compared side by side with the original game running in a reference emulator, using the same input.
  Text, layout, contrast and layering match.
- **Game modes.** Play Now (pause, half time, overtime, post-game), Dynasty through the off-season into
  season 2, Practice, College Classics, Rivalry and Mascot.
- **Play.** Play calling, snaps, kicks, passing to every receiver button, hot routes, audibles, the
  running clock, penalties, scoring and quarter breaks. The left stick steers the ball carrier and the
  kick-off aim. Whole games play to the Post-Game screen.
- **Graphics.** D3D8 on Vulkan (Linux and Windows). On Windows, `renderer = "d3d12"` in the
  settings picks Direct3D 12 instead. It matches Vulkan in every scene compared so far; snow is not yet
  compared (#6).
  Its runs write the same pacing lines and periodic captures, so `tools/run_check.py` checks them too.
- **Audio.** DirectSound through SDL3. Level, balance and spectrum match the reference above about
  60 Hz in menus and gameplay, and voices don't leak over long sessions. In gameplay the reference has
  5-8 dB more energy below 60 Hz. No game sample carries that energy, and it isn't explained.
- **Input.** Gamepads through SDL3, with analog trigger and button pressure passed through. The
  keyboard and mouse work as player 1's pad. Pads can be plugged in or removed while the game runs.
- **Performance and stability.**
  - 60 frames per second in menus and on the field, on a low-end integrated GPU too.
  - An hour of play with flat memory, and no guest faults, traps or device loss.
  - The remaining slow frames are one or two dropped frames at play transitions. They come from the
    game's own work at the transition and from real texture rewrites.

## How it is checked

- **Side by side with the original.** The same input drives the original game in a reference emulator
  and the recomp, and the screens, saves and audio are compared. Only conclusions are committed.
- **Regression run.** `scripts/regress.sh` plays a scripted game and fails it on a crash, a stalled
  game, gaps in sound or commentary, or blank frames. See [testing.md](testing.md).
- **Both platforms.** Runtime changes are checked on Linux and Windows before they merge.

## Tested hardware

As of December 2026 (main at 149048d, SDK 59f25dd). The regression run is `scripts/regress.sh 12`: a
scripted 12-minute game, headless.

| Machine | CPU | GPU | RAM | OS | What was run | Result |
| --- | --- | --- | --- | --- | --- | --- |
| Desktop | Ryzen 5 5600X | Radeon RX 6800 | 32 GB | Linux | Development and play: every mode, the launcher, the in-game panel, the regression run before each runtime merge | Passes; 60 fps |
| Desktop | Ryzen 3 2200G | Radeon Vega 8 (integrated) | 8 GB | Windows | Play on Vulkan and Direct3D 12, the launcher, the in-game panel; the Windows check of every runtime change | Passes; 60 fps in menus and on the field |
| Desktop | Core i7-6700K | GeForce RTX 3060 | 16 GB | Linux | Build and the regression run | Passes: no faults, 42 play calls, no sound or commentary gaps |
| Steam Deck (LCD) | Steam Deck APU | Steam Deck APU (integrated) | 16 GB | Linux | The Linux build copied over as-is, and the regression run | Passes: no faults, 43 play calls, no sound or commentary gaps |

Not yet checked on the GeForce and the Steam Deck: the game on a screen (window, v-sync), controllers and
sound output. Those runs were headless.

## Open

- One or two dropped frames at each cut between plays, from the game's own CPU work there (#3): 34–39 ms
  frames on a Ryzen 5 5600X, 39–43 ms on a Ryzen 3 2200G. Pregame scene-cut hitches are mostly fixed; the tunnel
  cut still takes about 50–70 ms on the 2200G, mostly first-time shader and pipeline builds.
- Distant yard lines shimmer as the camera pans, on both renderers: aliasing of lines thinner than a pixel. The opt-in `msaa` setting (off by default) fixes it on both renderers.
- Not exercised: memory units, stick clicks, and comparison with real hardware.

Technical notes behind these results are in [findings.md](findings.md).
