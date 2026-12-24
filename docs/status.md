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
  settings picks Direct3D 12 instead. It matches Vulkan in every scene compared so far, snow included.
  Its runs write the same pacing lines and periodic captures, so `tools/run_check.py` checks them too.
- **Audio.** DirectSound through SDL3. Level, balance and spectrum match the reference above about
  60 Hz in menus and gameplay, and voices don't leak over long sessions. In gameplay the reference has
  5-8 dB more energy below 60 Hz. No game sample carries that energy, and it isn't explained.
- **Input.** Gamepads through SDL3, with analog trigger and button pressure passed through. The
  keyboard and mouse work as player 1's pad. Pads can be plugged in or removed while the game runs.
- **Performance and stability.**
  - 60 frames per second in menus and on the field, on a low-end integrated GPU too (at 1080p without MSAA).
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
| Desktop | Ryzen 3 2200G | Radeon Vega 8 (integrated) | 8 GB | Windows | Play on Vulkan and Direct3D 12, the launcher, the in-game panel; the Windows check of every runtime change | Passes; 60 fps in menus and on the field at 1080p without MSAA |
| Desktop | Core i7-6700K | GeForce RTX 3060 | 16 GB | Linux | The regression run with its picture check; the `v0.3.2` download in an Ubuntu 24.04 container: first start, launcher and play in a window on a virtual screen | Passes: no faults, 42 play calls, no sound or commentary gaps; speed under [NVIDIA](#nvidia) |
| Steam Deck (LCD) | Steam Deck APU | Steam Deck APU (integrated) | 16 GB | Linux | A full game in Gaming Mode (`v0.3.2`); the regression run on an earlier build | Passes: 60 fps, no errors; in the regression run no faults, 43 play calls, no sound or commentary gaps |

The regression runs are headless. On the Steam Deck the game was also checked by hand in Gaming Mode
(`v0.2.0`): the picture, the launcher, and two controllers at once. Its
frame times are under [Integrated graphics](#integrated-graphics). On the GeForce, a real
monitor, controllers, sound output and Windows are not yet checked.

## 4K

3840×2160 rendering on a Ryzen 5 5600X / Radeon RX 6800 (Vulkan, Linux): a scripted game at normal speed, headless,
`XBE_RNG_SEED=5eed1234`, about 205 s on the field each. The cost of showing the picture on a 4K display isn't included.

| MSAA | Seconds below 57 fps | GPU ms a frame, median / 95th percentile | Presents/s, median / lowest |
| --- | --- | --- | --- |
| off | 0 | 2.1 / 2.4 | 61 / 60 |
| 4x | 0 | 2.8 / 3.1 | 61 / 60 |
| 8x | 0 | 5.3 / 6.1 | 61 / 60 |

On a Radeon Vega 8, 2160 lines without MSAA take about 24 ms a frame, so 4K at 60 needs a dedicated card (#8).

## NVIDIA

GeForce RTX 3060 / Core i7-6700K, Vulkan, Linux (driver 535), the `v0.3.2` download, 16x texture filtering, no window:

| Output | MSAA | Seconds in play | Seconds below 57 fps | GPU ms a frame, median / 95th percentile |
| --- | --- | --- | --- | --- |
| 1920×1080 | off | 228 | 0 | 4.4 / 5.6 |
| 1920×1080 | 4x | 230 | 6 | 3.7 / 7.5 |
| 1920×1080 | 8x | 226 | 10 | 5.2 / 6.2 |
| 2560×1440 | 8x | 211 | 11 | 5.5 / 6.5 |
| 3840×2160 | 8x | 226 | 1 | 6.2 / 6.7 |

- **The card has room to spare.** These times are at low clocks (often 210 to 250 MHz of 1807), so they aren't its limit.
- **8x drops frames after the play-call screen.** The card idles there, and when the field comes back it takes about
  0.3 s to raise its clock: 4 to 7 frames of 30 ms or more. It didn't happen at 4x or without MSAA, so the launcher
  recommends 4x on dedicated cards. A Radeon RX 6800 doesn't show it.
- **The rest at 4x** is the game's own CPU work at the same moment (#3), slower here because this processor was saving power.
- The picture matches the Radeon's in the scenes compared.

## Integrated graphics

**Radeon Vega 8.** 1920×1080 output on a Ryzen 3 PRO 2200G / Radeon Vega 8 with one 8 GB memory module (Vulkan, Windows, 4x texture
filtering): headless, one run of 180 s on the field each (#11).

| Render scale | MSAA | Seconds below 57 fps | GPU ms a frame, median / 95th percentile |
| --- | --- | --- | --- |
| 100 % | 2x | 123 | 19.7 / 22.7 |
| 100 % | off | 0 | 11.1 / 12.2 |
| 75 % | 2x | 0 | 11.6 / 13.6 |
| 75 % | off | 0 | 6.9 / 7.9 |
| 67 % | 2x | 0 | 11.1 / 12.3 |

So the launcher recommends no MSAA on integrated graphics, and a render scale of about 1080 lines on taller displays.

**Steam Deck (LCD).** A full game in Gaming Mode at the recommended settings (`v0.3.2`, Vulkan, 1280×800 full screen,
100 %, 2x MSAA, 4x texture filtering), 2692 s in play: 1 second below 57 fps, in the first two minutes, with the graphics
card nearly idle in it. GPU time was 3.3 ms a frame, 95th percentile 3.6. More MSAA would likely fit but isn't measured;
the launcher offers the next step itself after such a game.

## Open

- One or two dropped frames at each cut between plays, from the game's own CPU work there (#3): 34–39 ms
  frames on a Ryzen 5 5600X, 39–43 ms on a Ryzen 3 2200G. Pregame scene-cut hitches are mostly fixed; the tunnel
  cut takes 24 ms on the 5600X and 39 ms on the 2200G once shaders are cached, mostly texture uploads. A shader's
  first build costs more, once.
- Distant yard lines shimmer as the camera pans, on both renderers: aliasing of lines thinner than a pixel. The `msaa` setting fixes it on both renderers; the launcher's recommended settings turn it on, except on integrated graphics.
- Not exercised: memory units, stick clicks, and comparison with real hardware.

Technical notes behind these results are in [findings.md](findings.md).
