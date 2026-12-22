# Testing

CI builds the host tools and checks the repository for game data. It can't run the game, so runtime
changes are tested locally with these scripts. Runs, logs and captures go under `local/`
(gitignored); captures are game screenshots and are never committed.

## Regression run

```sh
scripts/regress.sh [minutes]          # default 12
```

This plays a scripted Play Now game headless (`scripts/play-route.sh`), then
`tools/run_check.py` checks the log. It fails the run on any of these:
- a guest trap, a host exception or a Vulkan device loss;
- no play call for 240 s;
- no new sound started for 90 s, or no commentary read for 120 s;
- two consecutive blank captures.

It also reports presents per second and the slowest presents. Run it before merging a runtime change
that could affect play. `tools/run_check.py <run dir | game.log>` also works on any log written with
`XBE_TRACE_MODE`, `XBE_TRACE_FILEIO_MATCH=spchdata`, `XBE_VK_TRACE_PACING` and `XBE_TRACE_DSOUND` set
(without `XBE_TRACE_DSOUND` there are no `dsound: mix` lines, and the sound check fails).

## Scripted input

`NCAA_STEP=<file>` makes the runtime read player 1's pad from a file. Each line is a token such as
`A`, `START`, `DOWN`, `LSLEFT`, `RT:40` (with a pressure) or `NONE`, and `NCAA_STEP_PULSE_MS` sets the
press length. `tools/drive_steps.py` writes tokens with delays. `tools/probe_mode.py` drives whole
routes, reacting to the game's mode changes (mode map in [findings.md](findings.md)); `play-route.sh`
is its Play Now route.

A held direction auto-repeats in the game's menus: the route holds each mode-4 token 0.5 s, long enough
to move the pause menu's cursor two items. `--mode4-hold 0.15` steps one item. With it,
`--mode4-script START,DOWN,A,A` opens the pause menu, picks Instant Replay, starts the replay and
pauses it.

`--team-script` picks the teams on Team Select (the default matchup is Ohio State vs Michigan). Its tokens are
short presses; `BUTTON>SIDE:TEAM` repeats the press until Team Select shows that team, with `XBE_TRACE_TEAMSEL`
set. Side 1 is the away team (the top row, selected first), side 0 the home team (DOWN selects it); team ids
are those in the `TEAMSEL` log lines. For example, Maine at Jackson State:

```sh
XBE_TRACE_TEAMSEL=1 scripts/regress.sh 25 --team-script "LEFT@0.6>1:180,DOWN@1.2,LEFT@0.6>0:131,NONE@2"
```

A full game ends on the post-game screen, which the route doesn't leave, so the run's gap checks fail from
there on.

## Headless and captures

- `NCAA_HEADLESS=1` (with `SDL_VIDEODRIVER=dummy`) runs without a window; `scripts/run-headless.sh`
  sets this up.
- `XBE_CAPTURE_DIR`, `XBE_VK_CAPTURE_EVERY` and `XBE_VK_CAPTURE_FROM` save frames.
- With a window, the play route's faster game clock (`XBE_TIME_SCALE_STAGE2`, 2 by default) stops the
  window updating: from the switch at the first engine entry (around the pregame loading screen) it keeps
  its last picture. Vulkan presents nothing while the game clock runs above real time, so that vsync can't
  hold the game to the display's rate. The frames still render, and captures show them. To watch a
  scripted run, set `XBE_TIME_SCALE_STAGE2=1`.
- `XBE_VK_TRACE_PACING=1` logs frame timing; add `XBE_VK_TRACE_GPU_TIME=1` for GPU time per present.
  When measuring pacing:
  - the present right after a periodic capture is stalled by the capture's readback
    (`tools/run_check.py` leaves those out);
  - per-draw traces such as `XBE_TRACE_FIELD_MESH` log hundreds of thousands of lines and cause their
    own 100–270 ms stalls, so leave them off;
  - use `--no-gate-capture` with the play route.
- `XBE_PROF_TITLE=1` (Linux) samples the title thread in frames over 20 ms. `python3 tools/title_prof.py <game.log>`
  totals where that CPU went, by function, resolved against the binary that wrote the log.
- `XBE_RNG_SEED=<hex>` pins the game's random seeds, which otherwise come from the clock. Weather, time
  of day and the crowd then match from run to run and between renderers, so comparing captures across
  runs compares like with like.
- `XBE_WEATHER=clear|rain|snow` fixes the weather of a Play Now game in an open stadium. Snow is rare otherwise.

Every switch is listed in [switches.md](switches.md), and all of them are off when unset.

## Windows

Runtime changes to the SDK (renderer, input, audio, window host, kernel) are checked on Windows
before the submodule bump merges here.
