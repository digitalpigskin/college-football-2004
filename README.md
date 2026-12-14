# College Football 2004 — native PC recompilation

A work-in-progress **static recompilation** of *NCAA Football 2004* for the original Xbox (USA)
into a native Linux and Windows program. The game's x86 code is translated to C++ at
build time and runs against the [XboxXBERecomp](https://github.com/digitalpigskin/XboxXBERecomp)
host runtime, which provides Vulkan graphics and SDL3 windowing, input and audio. It is not an emulator and needs
no original Xbox hardware, BIOS or Wine.

> [!IMPORTANT]
> **This repository contains no game code or game assets.** You must own the game and supply
> your own disc image. The build reads your copy and generates the translated code locally;
> generated code is never committed or distributed.

> [!WARNING]
> **Early build.** Scripted runs play whole games, but human play has not been checked end to end.
> See [Status](#status).

## Status

| Area | State |
| --- | --- |
| Build | Configures and builds with clang, CMake and Ninja on Linux, and on Windows (clang against the MSVC runtime). |
| Boot | Loads `default.xbe`, resolves all 163 kernel imports, runs the title thread and frame loop. The title maps its own save drives, and settings save and load. |
| Graphics | D3D8 on Vulkan. The intro, the front-end menus, team select and gameplay render. |
| Input | Gamepads through SDL3, and the keyboard and mouse as player 1's pad (see Controls). A scripted pad drives automated runs. |
| Audio | DirectSound through SDL3. Against the retail game in the xbased emulator, level and spectrum match within about 1 dB above 150 Hz in menus and gameplay ([docs/audio-fidelity.md](docs/audio-fidelity.md)). |
| Gameplay | Scripted runs (`scripts/play-route.sh`) play whole games, kickoff to the Post-Game screen: play calling, snaps, a running clock, punts, scoring and quarter breaks, with no faults or memory growth over 50 minutes on Linux and Windows. Scripted stick input steers the ball carrier and the kick-off aim; the owner has also played whole games. Open work is in [docs/roadmap.md](docs/roadmap.md) and the issue tracker. |
| Performance | 60 fps in menus and on the field, including on a Ryzen 3 2200G's integrated graphics. |

For where things stand, read the first section of [docs/handoff.md](docs/handoff.md).

## Controls

A gamepad works as the original Xbox controller. Player 1 is the first pad plugged in, and pads can be plugged in or removed while the game runs.

| Xbox controller | Xbox-style pad | Keyboard and mouse (player 1) |
| --- | --- | --- |
| A / B / X / Y | A / B / X / Y | Space / Escape or Backspace / X / Y |
| Black / White | right bumper / left bumper | 1 / 2 |
| Left / right trigger | left / right trigger | Z / C |
| Left stick | left stick | W A S D |
| Right stick | right stick | Q / E and R / F, or hold the right mouse button and drag; mouse wheel = up or down |
| D-pad | D-pad | arrow keys |
| Start / Back | Menu / View | Enter / Tab |
| Left / right stick click | left / right stick click | Shift / Ctrl, or the middle mouse button |

The keyboard and a pad on player 1 can be used together. Keys only count while the game window has focus. The game's own on-screen prompts name the Xbox buttons; this table translates them.

To quit from a controller, hold L + R + Back + Start on the main menu for half a second; the menu's button bar shows it as EXIT. This works only on the main menu, so the combo can't end a game in progress. Closing the window also quits.

## Launcher

The recomp opens to a launcher in the style of the game's menus. It's where you choose your disc image or
game folder, set up custom rosters, and start the game. `--game <path>` skips it. See
[docs/launcher.md](docs/launcher.md).

## Custom rosters

The game's players are unnamed ("QB #16"). `ncaa_roster` makes a template of every player from your
own copy of the game, and imports the names you fill in as a roster save the game loads at start.
No names ship with the project. See [docs/rosters.md](docs/rosters.md).

## Supported game version

Only one release is supported:

| | |
| --- | --- |
| Title | NCAA Football 2004 (USA), original Xbox |
| Title ID | `0x45410035` (EA-53) |
| `default.xbe` SHA-1 | `479dac8b5430c74438aa0a2a3dbb4fc006ff0ccb` |
| XDK | 5455 |

Check your copy with `sha1sum assets/default.xbe` after extraction.

## Building (Linux)

Requirements: x86-64 Linux, a Vulkan GPU driver, clang, CMake 3.25+, Ninja, Python 3, Git,
SDL3 and glslang. On Arch Linux:

```sh
sudo pacman -S --needed clang cmake ninja git python vulkan-icd-loader sdl3 glslang zlib
```

Then:

```sh
git clone --recurse-submodules https://github.com/digitalpigskin/college-football-2004.git
cd college-football-2004
./scripts/dev-setup.sh          # submodule + Vulkan headers if your distro lacks them
cp /path/to/your/NCAA-Football-2004.iso assets/
./build.sh                      # extracts default.xbe, generates code, builds
./scripts/run-headless.sh 30    # or run out/build/linux-release/NCAA2004 directly
```

The first build translates the entire game executable and takes a while.

## Building (Windows)

Requirements: x86-64 Windows 10/11, a Vulkan GPU driver, LLVM (clang), CMake 3.25+, Ninja,
Python 3, Git, the [Vulkan SDK](https://vulkan.lunarg.com/) and the Visual Studio 2022 Build
Tools with the C++ workload (clang links against the MSVC runtime and the Windows SDK). With
winget:

```powershell
winget install -e --id LLVM.LLVM; winget install -e --id Kitware.CMake; winget install -e --id Ninja-build.Ninja
winget install -e --id Python.Python.3.12; winget install -e --id Git.Git; winget install -e --id KhronosGroup.VulkanSDK
winget install -e --id Microsoft.VisualStudio.2022.BuildTools --override "--quiet --wait --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"
```

Then, in a new PowerShell window:

```powershell
git clone --recurse-submodules https://github.com/digitalpigskin/college-football-2004.git
cd college-football-2004
mkdir assets                    # a fresh clone has no assets folder (git keeps no empty folders)
copy C:\path\to\your\NCAA-Football-2004.iso assets\
.\build.ps1                     # extracts default.xbe, generates code, builds (preset: release)
.\out\build\release\NCAA2004.exe
```

`build.ps1` loads the MSVC developer environment itself. Windows uses the same SDL3 + Vulkan host
as Linux (SDK option `XBE_WIN_HOST=sdl`, the default; `win32` selects the older Direct3D 12 path).

## Repository layout

| Path | What it is |
| --- | --- |
| `sdk/` | XboxXBERecomp runtime and recompiler (git submodule, MIT) |
| `config/game.toml` | Per-game recompiler config: symbol addresses, partitions, HLE bindings |
| `src/game/` | Hand-written hooks that replace or wrap individual recompiled functions |
| `src/common/` | Host-side code: keyboard/mouse input, overlay, game info |
| `tools/` | Python tools: XISO extraction, XBE info, symbol alignment, emulator-comparison and probe harnesses, an optional scoreboard reader (`scoreboard_watch.py`); C++ regression tests |
| `scripts/` | Setup, headless run, the scripted play route (`play-route.sh`), the regression run (`regress.sh`) and reverse-engineering environment scripts |
| `docs/` | Design notes, XDK 5455 symbol work, oracle/compare workflow, roadmap |
| `assets/`, `local/`, `out/`, `generated/` | **Gitignored.** Your game files, local research data, build output and generated code |

## How the work is done

Behaviour is checked against the retail game running in the
[xbased](https://github.com/crazyriddler/xbased) emulator. Paired savestates and RAM dumps are
compared with the recompiled build ([docs/tandem.md](docs/tandem.md),
[docs/xbased-oracle.md](docs/xbased-oracle.md)). Reverse-engineering questions are answered
with Ghidra through [REA](https://github.com/morluto/rea) ([docs/rea.md](docs/rea.md)).
None of the outputs of those tools (decompiled code, dumps, screenshots) are committed;
see [docs/local-workflow.md](docs/local-workflow.md).

## Contributing

Read [CONTRIBUTING.md](CONTRIBUTING.md) first, especially the rules on what must never be
committed.

## License

The code in this repository is licensed under the [GNU GPL v3.0](LICENSE). The SDK submodule is
MIT-licensed. *NCAA Football 2004* and all of its code and assets remain the property of their
owners and are not covered by this license.

## Disclaimer

This is an unofficial fan project. It is not affiliated with, endorsed by, or sponsored by
Electronic Arts, EA Sports, the NCAA, Microsoft or any college or university. All trademarks
belong to their respective owners. Official builds, when they exist, will only be published on
this repository's GitHub Releases page.

## Acknowledgements

- [XboxXBERecomp](https://github.com/abilliontokens/XboxXBERecomp) by TGP482 and contributors: the recompiler and runtime this port is built on.
- [xbased](https://github.com/crazyriddler/xbased): the retail reference emulator used for comparisons.
- [REA](https://github.com/morluto/rea) and [Ghidra](https://github.com/NationalSecurityAgency/ghidra): reverse-engineering tooling.
- [xboxrecomp](https://github.com/sp00nznet/xboxrecomp), [UnleashedRecomp](https://github.com/hedge-dev/UnleashedRecomp) and [NCAAFootball14Recomp](https://github.com/LegendaryDoors/NCAAFootball14Recomp): prior art for how recompilation projects are run.
- [Barlow](https://github.com/jpt/barlow) by Jeremy Tribby: the launcher's typeface (Barlow Condensed, SIL Open Font License 1.1, `res/fonts/OFL.txt`).
