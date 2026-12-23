# Launcher

The first thing the recomp shows: a menu, in the style of the game's own menus, to choose the game
and give the players names before the game boots. It contains none of the game's logos or artwork.
Everything can be done with a controller alone: D-pad or stick, A to select, B to go back. Keyboard
(arrows, Enter, Esc) and mouse work too. Every connected controller is read, and the launcher's window
does not need focus for that.

| Screen | Entries |
|---|---|
| Home | **Play** boots the game. **Game disc** chooses it. **Rosters** loads a console's roster, created school or Dynasty, or names the players. **Settings**, **Graphics**, **Exit** |
| Game disc | The disc in use, and **Choose another...**, which opens the file browser for a disc image (.iso / .xiso) or the folder it was extracted to. A file or folder dropped on the window works too |
| Rosters | **Load a console save...** (a roster, a created school or a Dynasty from an Xbox, PS2 or GameCube), **Save a blank names sheet...** (choose a folder, saved as `roster-template.csv`), **Load a filled sheet...** (choose the CSV), **Reset to the game's roster** (select twice), as in [rosters.md](rosters.md) |
| Settings | Frame rate (60, or 30 if the game stutters), the frame rate counter, texture packs, the interface (below); on Windows also the renderer |
| Graphics | Display mode, aspect ratio, render scale, anti-aliasing, texture filtering, v-sync, and **Recommended settings**, which checks this PC again |

Settings are saved as soon as they change ("Saved automatically" in the hint band). On the first start, once the game
is found, the launcher offers settings for this PC; **Choose myself** goes to Graphics instead. **Exit** asks first
(**Stay** has the focus, **Exit** is red), and so does the window's close button.

### After a game

The game measures how it ran on the field, and Home may offer one step of settings under **Play**. **Try** (Y, or T on a
keyboard) applies it from the next Play; **Keep** (X, or K) leaves things alone, and that step isn't offered again for
the same settings. Nothing changes without one of those.

| Last game | Offer |
|---|---|
| Below 57 fps in more than 5 % of the seconds, with the graphics card busy 14 ms or more of each frame in them | One step down: render scale to 100 % first, then anti-aliasing, then render scale below 100 % |
| 5 minutes or more, at most 1 % of the seconds below 57, and the card busy 7 ms or less a frame (95th percentile) | One step up: render scale to 100 %, then anti-aliasing (within the limit for a PC with little memory). Never back to settings that dipped |

- **What counts:** seconds on the field from the kickoff on (play call, the play, play over, presentation), at normal
  speed and 60 fps, and at least two minutes of them. Menus, the pregame, loads and the in-game panel don't count.
- **No offer** when the card wasn't the cause (a dip from the processor or the display isn't cured by a step down), when
  the settings, display size or renderer changed since, at a 30 fps lock, or with temporal upscaling.
- **Where it's kept:** `last-game.toml` beside `settings.toml`, on this PC only; the log has the same summary
  (`last game: ...`). Deleting it is safe.
- **Code:** `sdk/runtime/app/last_game.h` (the rules, tested by `tools/test_last_game.cpp`) and `last_game.cpp`. The
  game says when it's in play (`GameInfo::in_play`, `InPlay()` in `src/game/hooks.cpp`).

## File browser

Every file choice uses the launcher's own browser, so nothing needs a mouse or keyboard. A strip above
the list shows where you are as a trail of folders. The list is **Up one folder** (**Up to places** at the
top of a drive), then the files that fit, then the folders, then the entry that chooses the folder itself
(**Use this folder**, **Save it here**) where the mode has one. Each file says what it is at its right ("Disc
image", "Extracted game", "Spreadsheet"). The focus starts on the file most likely wanted: the game in use if
it's in the folder, otherwise the first disc image (before a `default.xbe` beside it). With a mouse, click a row,
a folder in the trail, or any button in the hint band (it does what that button does). On a touch screen, drag
the list to scroll it and tap a row to open it (it opens when the finger lifts, not after a drag).

The hint band shows the buttons of whatever was used last: the pad's (A, B, LB RB) after a pad press, the
keyboard's (Enter, Esc, PgUp PgDn) after a key press, a click or a mouse move. Before any input it shows the
pad's on the TV and Handheld interfaces and the keyboard's on Desktop. A touch doesn't change it.

| Button | Does |
|---|---|
| D-pad / stick up, down | move |
| LB / RB (or D-pad left, right; PgUp / PgDn) | a page up or down |
| A | open a folder, or choose the file or the folder entry |
| B | up a folder; from the top of a drive to the places; from the places back out |
| X / F2 | the places: last folder used, where your game is, home and its Desktop, Documents, Downloads and Games, this program's folder, and each drive (Windows: the drive letters from the system's list, read without touching the media, so an empty card reader or a disconnected network drive can't stall it; Linux: removable drives and `/`). The order follows the interface (below) |
| Y / F3 | the system's own file picker instead, for a mouse; not offered on the Handheld interface, nor on TV while full screen |

### Interface

The menu detects the device it runs on and fits itself to it. Settings → **Interface** (Auto, Desktop, TV,
Handheld; `interface` in `settings.toml`) overrides the guess, and its panel shows what was detected. The log
has a `device:` line with the signals used.

| Interface | Detected from | Window | Places first | System file picker |
|---|---|---|---|---|
| Desktop | anything else | a window | as above | yes |
| TV | Steam Big Picture (`SteamGamepadUI=1`, `SteamTenfoot=1`), or a gamescope session on a machine that is not a handheld | full screen | removable drives | only while windowed |
| Handheld (Steam Deck, Gaming Mode) | `SteamDeck=1` or the firmware's Valve Jupiter / Galileo, under gamescope | full screen | microSD cards, Internal Storage, Downloads, `Emulation/roms/xbox` on a card or in home | no |
| Steam Deck, Desktop Mode | the same, outside gamescope | a window | as Gaming Mode | yes |
| Handheld (PC) | the firmware's product name (ROG Ally, Legion Go, Claw, AYANEO, OneXPlayer): on Windows always, on Linux under gamescope or Big Picture | full screen | removable drives, home, Downloads | no |

Confirmed on a Steam Deck in Gaming Mode (`v0.2.0`): the detected profile, full screen, the pad hints, the microSD place and touch. Not yet confirmed on a PC handheld or in Big Picture.

Only folders and the files that fit are listed: disc images and xbe files for the game, CSV files for the names, and
for a console save the save files it reads and files without an ending that hold a save, as Xbox saves do.
Hidden entries are left out: names starting with `.` or `$`, and on Windows anything with the hidden or system
attribute. Names in Latin script show with their accents; other scripts (CJK, Cyrillic and so on) show as `?`,
because the typeface has no such letters. The files still open.

The Game disc panel shows the game's state:
- **Ready**: this build's release.
- **A different release of the game**: it will most likely crash; Play still asks first.
- **The game's data files are missing**: only `default.xbe` was found.
- **No game found here**, or **No game chosen yet**.

The game chosen here is saved as `game` in `settings.toml` and used from then on. Before any game is
chosen, the launcher uses the `assets` folder beside the executable, as the recomp always has.

## When it doesn't show

- `--game <path>` on the command line: that game, straight away (a disc image, folder or `default.xbe`).
- `XBE_NO_LAUNCHER=1`.
- Automation: `NCAA_HEADLESS`, `NCAA_AUTOSTART` or `NCAA_STEP` set, or SDL's video driver is `dummy` or
  `offscreen`. `scripts/run-headless.sh` sets `XBE_NO_LAUNCHER=1`.
- A relaunch (the game switching executables) never shows it again.

## How it is built

- The SDK runs it (`sdk/runtime/app/launcher_sdl.cpp`) before the game window exists. It uses its own SDL
  window with SDL's 2D renderer and an ImGui context. When it closes, all of that is torn down, and
  startup carries on exactly as without it.
- The screens are drawn by the SDK's menu module (`sdk/runtime/menu`), with ImGui draw lists on a 960x540 canvas
  scaled to the window. `GameInfo::launcher` calls `menu::Frame(launcher, game)` every frame.
  - **The SDK's screens:** Home (Play, Game disc, the game's items, Settings, Graphics, Exit), Game disc and the file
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
    The disc image is the SDK's own mode; Rosters adds Load a console save, Save the names sheet and Load a filled sheet. A mode can
    also name each file's kind by its extension (`kinds`) and put a word beside the folder entry (`choose_hint`).
  - **Helpers for a game's screens:** `DrawTitle`, `Menu`, `Panel`, `DrawBar`, `DrawNote`, `SaveNow`, `Key`, `KeyOnce`, `Back`,
    `menu::GameFound()` and `menu::GamePath()`.
- The system file picker (Y in the browser) is SDL's: native on Windows, the desktop portal or zenity on Linux.
  Its answer is taken on the launcher's thread in a later frame.
- Disc checks and the names sheet's work run off the window's thread.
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
