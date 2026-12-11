# Porting policy: what stays original, what may be smoothed

This project is a recompilation, not a remake. It follows the usual split in recomp ports:

## 1. The game stays faithful, by default and without options

Gameplay, timing, rules, menus, text, and the save and load flow behave as on the Xbox. That
is what the paired A/B against xbased (`docs/oracle-compare.md`, `docs/handoff.md`) checks, and
any change that makes the game differ from retail is a bug unless this document lists it.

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
  runs) and record the conclusion in `docs/handoff.md`. A step that does real work is not a
  leftover, even if it looks like one.
- **Text stays as the game has it.** Rewording the game's strings, for example to drop
  "Xbox console", is out of scope: it edits the game, not the host layer.
- Diagnostics remain separate: off by default, behind `XBE_*` / `NCAA_*` environment variables
  (see [CONTRIBUTING.md](../CONTRIBUTING.md)).

## 4. Decided so far

| Step | Decision | Why |
|---|---|---|
| Boot "Checking hard disk." / "Loading settings from hard disk." (2026-12-10) | **Kept**, no option | No free-space query runs during it. "Checking" (about 0.8 s) steps a counter 0..8. "Loading" stays up about 2.75 s after the 0.04 s settings read, and running guest time and frames 4× faster does not shorten it, so it covers real start-up work rather than a timer. Skipping it would skip that work. |
| Save prompts and the profile save in Play Now and Dynasty | **Kept** | The game's real save system, mapped to `hdd3/E/UDATA` on the host. |

The original disc stays the preservation copy: the build needs it, and every original behaviour
remains in the recompiled code.
