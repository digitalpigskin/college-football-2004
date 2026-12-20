# Launcher

The first thing the recomp shows: a menu, in the style of the game's own menus, to choose the game
and set up a custom roster before the game boots. It contains none of the game's logos or artwork.
Everything can be done with a controller alone: D-pad or stick, A to select, B to go back. Keyboard
(arrows, Enter, Esc) and mouse work too. Every connected controller is read, and the launcher's window
does not need focus for that.

| Screen | Entries |
|---|---|
| Main Menu | **Play** boots the game. **Game** chooses it. **Rosters** sets up custom names. **Quit** |
| Choose Game | **Browse...** opens the file browser for a disc image (.iso / .xiso), a folder of extracted files, or `default.xbe` |
| Rosters | **Make Template...** (choose a folder, saved as `roster-template.csv`), **Import Roster...** (choose the CSV), **Use Default Roster** (select twice), as in [rosters.md](rosters.md) |

## File browser

Every file choice uses the launcher's own browser, so nothing needs a mouse or keyboard. A strip above
the list shows where you are as a trail of folders; the first row goes up a folder and names it
("Up to Documents"). With a mouse, click a row, a folder in the trail, or any button in the bar at the
bottom (it does what that button does).

| Button | Does |
|---|---|
| D-pad / stick up, down | move |
| LB / RB (or D-pad left, right) | a page up or down |
| A | open a folder, or choose the file or the green entry (**Use This Folder**, **Save the Template Here**) |
| B | up a folder; from the top of a drive to the places; from the places back out |
| X | the places: last folder used, the game's folder, home and its Desktop, Documents, Downloads and Games, the recomp's folder, and each drive (Windows: the drive letters from the system's list, read without touching the media, so an empty card reader or a disconnected network drive can't stall it; Linux: removable drives and `/`) |
| Y | the system's own file dialog instead, for a mouse |

Only folders and the files that fit are listed: images and xbe files for the game, CSV files for a roster.
Hidden entries (names starting with `.` or `$`) are left out. Names in Latin script show with their accents; other scripts (CJK,
Cyrillic and so on) show as `?`, because the typeface has no such letters. The files still open.

The panel on the right explains the focused entry and shows the game's state:
- **Ready**: this build's release.
- **A different release**: it will most likely crash; Play still asks first.
- **Data files missing**: only `default.xbe` was found.
- **No game found**.

The game chosen here is saved as `game` in `settings.toml` and used from then on. Before any game is
chosen, the launcher uses the `assets` folder beside the executable, as the recomp always has.

## When it doesn't show

- `--game <path>` on the command line: that game, straight away (a disc image, folder or `default.xbe`).
- `XBE_NO_LAUNCHER=1`.
- Automation: `NCAA_HEADLESS`, `NCAA_AUTOSTART` or `NCAA_STEP` set, or SDL's video driver is `dummy` or
  `offscreen`. `scripts/run-headless.sh` sets `XBE_NO_LAUNCHER=1`.
- A relaunch (the game switching executables) never shows it again.
- The Win32/D3D12 host has no launcher yet; it starts the game as before (`src/launcher` compiles only for
  the SDL host).

## How it is built

- The SDK runs it (`sdk/runtime/app/launcher_sdl.cpp`) before the game window exists. It uses its own SDL
  window with SDL's 2D renderer and an ImGui context. When it closes, all of that is torn down, and
  startup carries on exactly as without it.
- The screens are drawn by the SDK's menu module (`sdk/runtime/menu`), with ImGui draw lists on a 960x540 canvas
  scaled to the window. `GameInfo::launcher` calls `menu::Frame(launcher, game)` every frame.
  - **The SDK's screens:** Home (Play, Game, the game's items, Settings, Graphics, Exit), Choose Game and the file
    browser (`choose.cpp`), Settings, Graphics, the first-start offer and Detect again, and the exit sequence (the
    confirm, the fade, and the close-button confirm). The game check uses `app::ProbeGame`; Play remembers a game
    chosen in the menu.
  - **What the game supplies** (`menu::Game`, here `src/launcher/launcher.cpp`): its look (`Theme`, a backdrop and
    a title lockup); pointers to its `show_fps` and `hardware_checked` settings; its rules for recommended settings
    (`Rules`, first matching row wins); its anti-aliasing and texture-filtering texts; the line shown for a different
    release; Play's extra lines; its Home items; setup, poll and busy hooks for its own slow work; and `draw` for its
    own screens (`menu::screen` 1 and up). Here that's Rosters.
  - **Browse modes** (`menu::BrowseMode`, opened with `menu::Browse(mode, back)`): the files shown (extensions), an
    optional entry that chooses the folder itself, the panel's help line, a history key (modes with the same key
    start in the same folder), the system dialog's filters and whether it saves, and a callback for the chosen path.
    The disc image is the SDK's own mode; Rosters adds Save Template and Import Roster.
  - **Helpers for a game's screens:** `DrawTitle`, `Menu`, `Panel`, `DrawBar`, `SaveNow`, `Key`, `KeyOnce`, `Back`,
    `menu::GameFound()` and `menu::GamePath()`.
- The system dialog (Y in the browser) is SDL's: native on Windows, the desktop portal or zenity on Linux.
  Its answer is taken on the launcher's thread in a later frame.
- Disc checks and roster work run off the window's thread.
- Typeface: Barlow and Barlow Condensed (`sdk/res/fonts`, SIL Open Font License 1.1), compiled into the
  executable by the SDK.

Diagnostics for testing without a desktop (all off by default; see [switches.md](switches.md)):
- `XBE_LAUNCHER_SHOT=<dir>` writes a BMP every 30 frames.
- `XBE_LAUNCHER_KEYS=down,a,b,...` presses keys, one every 20 frames. `pad_up`, `pad_a`, `pad_x`, `pad_lb` and the
  like press pad buttons, so a controller-only route can be tested without a controller. `click:X:Y` clicks at X,Y in
  window units (pixels divided by the display scale).
- `XBE_LAUNCHER_PICK=<path>|<path>` answers the system dialogs in turn.

## Later

The launcher is also meant to be a stop between games (options before the next one). That needs the
running game to hand back to it, which isn't built yet.

## In game

**F1**, or both stick clicks held for half a second, opens a panel over the game and pauses it:
**Resume**, **Settings**, **Graphics** and **Quit to desktop**. B, Esc or F1 resume.

- While it is open the game stands still. Its clocks, sound and vertical blanks stop, and the game
  reads every pad at rest. The last frame is shown again under the panel. When the panel closes, each
  pad stays at rest for the game until all of its buttons are released, so the press that closed the
  panel doesn't reach the game.
- Settings and Graphics are the launcher's own pages. Most changes apply at once: display mode, frame
  rate, the frame rate counter, texture filtering and v-sync. Render scale and aspect ratio apply on
  resume. Rows tagged **After restart** (anti-aliasing, the renderer, texture packs) take effect the
  next time the game starts.
- **Quit to desktop** asks first: "Anything since your last save in the game is lost". **Keep
  playing** has the focus, and the confirm ignores the press that opened it. The window's close
  button opens the same confirm; pressed again while it asks, the window closes.

The SDK side is `menu::PauseSetup` / `menu::PausePanel` (`sdk/runtime/menu/menu.h`) and
`app::SetPaused` (`sdk/runtime/app/app.h`); `src/common/fps_overlay.cpp` opts in.
