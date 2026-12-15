# Porting policy: what stays original, what may be smoothed

This project is a recompilation, not a remake. It follows the usual split in recomp ports:

## 1. The game stays faithful, by default and without options

Gameplay, timing, rules, menus, text, and the save and load flow behave as on the Xbox. That
is what the side-by-side comparison with the original checks ([status.md](status.md)), and any change that makes the game differ from retail is a bug unless this document lists it.

## 2. The host layer may be adapted, normally as a setting

These may differ from the console, through `settings.toml`:
- **Display:** resolution, render scale, aspect ratio and widescreen, frame cap, vsync, HDR.
  These are SDK settings.
- **Input:** keyboard and mouse, and host controllers.
- **Console-only leftovers:** steps that exist only for the console's certification rules or
  hardware (memory units, dashboard hand-offs, free-space warnings). They may be shortened or
  skipped, *only* when the step does no real work for the game.

## 3. Rules for any smoothing hook

- **Reversible:** a hook replaces or skips a recompiled function and leaves the original
  reachable as `__imp__sub_XXXXXXXX` (`src/game/hooks.cpp`). Setting the option to off must
  restore the original behaviour exactly.
- **A setting, not a build flag:** declare it in `app::kGame.options` (`src/common/game_info.cpp`).
  The SDK then loads it from `settings.toml` and writes it back on save. Name it after what it
  changes, for example `skip_<thing>`. A smoothing option may default to on; anything that
  changes the game itself stays off by default, as in rule 1.
- **Evidence first:** before skipping a step, show what it does (logs, a hook trace, paired
  runs) and record the conclusion in [findings.md](findings.md). A step that does real work is not a
  leftover, even if it looks like one.
- **Text stays as the game has it.** Rewording the game's strings, for example to drop
  "Xbox console", is out of scope: it edits the game, not the host layer.
- Diagnostics remain separate: off by default, behind `XBE_*` / `NCAA_*` environment variables
  (see [CONTRIBUTING.md](../CONTRIBUTING.md)).

## 4. Decided so far

| Step | Decision | Why |
|---|---|---|
| Boot "Checking hard disk." (2026-12-10) | **Kept** | No free-space query runs. The counter 0..8 most likely walks the hard disk and the eight memory-unit slots ("Checking controller 4, slot A." shows during it). |
| Minimum display time of storage messages such as "Loading settings from hard disk." (2026-12-10) | **Option `skip_message_hold`, default on** | UI script commands 0x187/0x186 keep the message up until 2.7 s of `GetTickCount` time have passed. The settings read finishes 0.04 s after it appears, and about 1.4 s of game-time work follows. With the option on, the message closes when that work is done: boot is 1.2 s shorter. `false` restores the wait. A first analysis on 2026-12-10 called this wait real work; that was wrong. The wait follows the tick count, which `XBE_TIME_SCALE` did not scale. |
| Storage progress popups ("Checking hard disk.", "Loading ...", "Saving ...", "Deleting ...") and the dimmed backdrop behind them (2026-12-11) | **Option `hide_progress_popups`, default on** | They are UIStudio screen 8. The message builder writes each popup's button list beside its text, and progress messages have no buttons. With the option on, screen 8 layer 4 (the popup) isn't drawn when the message that opened it has no buttons; other screen 8 layers are whole screens, such as the Load Dynasty Location picker, and always draw. Questions and errors use other screens. The game still runs the popup, so the work and the timing are unchanged; at boot the title screen stays up instead. Every popup with buttons (errors, overwrite and save questions) still shows. `false` shows them as the game does. |
| Wait between START on the title screen and the main menu, about 7.5 s with the title held still (2026-12-13) | **Option `fast_boot_storage`, default on** | After START the game runs its storage checks (hard disk and eight memory-unit slots), the settings load, a second check and a "Loading" step behind hidden progress popups. Stack samples show the game thread idle, waiting for its frames: the time is timed waits, not work. Until the main menu first appears, the game clock runs 8x while such a popup is up, and returns to 1x when it closes. The menu now follows START in about 1.2 s. Every guest clock follows the change without a jump, including the tick count behind `GetTickCount`, which the last step waits on. Later popups (Dynasty saves and loads) keep normal time. `false` keeps the original timing. |
| Save prompts and the profile save in Play Now and Dynasty | **Kept** | The game's real save system, mapped to `hdd3/E/UDATA` on the host. |
| Frame rate counter (2026-12-14) | **Option `show_fps`, default off** | A host overlay, not part of the game: a small "NN FPS" readout in the top right corner of the picture, drawn by `GameInfo::ui` (`src/common/fps_overlay.cpp`) from the renderers' present count over half a second. It is set in the launcher's Settings screen (on Linux and Windows) or in `settings.toml`. Off, nothing is drawn. |
| Frame rate lock (2026-12-15) | **Option `frame_lock`, 60 (default) or 30** | The game advances a fixed step per frame, so capping it at 30 (`fps_cap = 30`) halves its speed: play, clock and commentary. `frame_lock = 30` keeps the game at full speed and draws and shows every second frame (SDK `frame_lock`), halving GPU work for a GPU that can't hold 60. Set in the launcher's Settings screen ("Frame rate: 60 / 30") or in `settings.toml`. Regress at 30: the same play count as at 60, half the presents (#160). |
| Graphics settings in the launcher (2026-12-15) | **Settings → Graphics** | Display mode, render scale (50–200%), anti-aliasing (Off, 2x, 4x, 8x MSAA), texture filtering (game default, 2x–16x) and v-sync, next to the renderer, frame rate and frame rate counter. Every launcher setting is written to `settings.toml` as soon as it changes, so it holds however the launcher is left (Play, Quit or closing the window), and the game uses it from the next Play. The defaults are unchanged: borderless, 100%, no MSAA, the game's own filtering, v-sync on. |

The original disc stays the preservation copy: the build needs it, and every original behaviour
remains in the recompiled code.
