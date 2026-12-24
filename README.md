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
> **Work in progress.** Whole games play, but there are open issues. See [Status](#status).

## Download

[Releases](https://github.com/digitalpigskin/college-football-2004/releases) have a Linux (x86-64) archive and a
Windows (x86-64) zip. They contain none of the game's code: unpack one anywhere you can write to, start
`NCAA2004` and choose your disc image in the launcher, or put it in `assets/`. On first start the game is built
from your disc ([Distributable build](#distributable-build)), which takes from about half a minute to a few
minutes; later starts go straight to the game. Linux needs glibc 2.38 and libstdc++ from GCC 13 or newer
(Ubuntu 24.04 or later, for example) and a Vulkan driver; Windows needs Windows 10 or 11.

## Status

| Area | State |
| --- | --- |
| Build | clang, CMake and Ninja on Linux and on Windows (clang against the MSVC runtime). |
| Game | Boot, every front-end menu, all game modes, whole games to the Post-Game screen, and saving and loading. |
| Graphics | D3D8 on Vulkan; on Windows, Direct3D 12 can be chosen instead. |
| Audio | DirectSound through SDL3. |
| Input | Gamepads through SDL3, with analog pressure; the keyboard and mouse as player 1's pad. |
| Performance | 60 fps in menus and on the field. |
| Tested on | Radeon RX 6800 and Radeon Vega 8 (Linux, Windows); Steam Deck (Linux, Gaming Mode); GeForce RTX 3060 (Linux, no monitor). See [tested hardware](docs/status.md#tested-hardware). |

Details, how they were checked and what is open: [docs/status.md](docs/status.md).

## Controls

A gamepad works as the original Xbox controller: Xbox, PlayStation, Switch Pro and most other pads SDL knows, up to four players. Pads can be plugged in or removed while the game runs. Each pad takes the lowest free port (player 1 to 4) and keeps it. A pad that disconnects, such as a wireless pad going to sleep, gets the same port back when it returns, and a newly connected pad doesn't take that port while a free one remains. When player 1's pad is unplugged, the game pauses and says so, as on the console; plug it back in, or press a key to go on with the keyboard.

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

**Steam.** Started from Steam with Steam Input on, pads come through Steam Input, and the log's `input: controller N plugged in` line ends with `Steam Input` for them. With Steam Input off, or started outside Steam, the pads are read directly. Steam Input is not yet checked on real hardware (#12).

**A pad that isn't recognised** is named in the log (`has no controller mapping`) with its GUID. Add a line for it, in SDL's `gamecontrollerdb.txt` format, to a `gamecontrollerdb.txt` file beside `settings.toml`, or map it in Steam Input.

To quit from a controller, hold L + R + Back + Start on the main menu for half a second; the menu's button bar shows it as EXIT. The combo closes the program. It works only on the main menu, so it can't end a game in progress: to leave one, pause with Start, choose Quit Game to return to the main menu, then hold the combo. Closing the window also quits, after asking.

On offense, pick a play on the play-call screen with the button shown beside it. Once the players have walked to the line and are set, A snaps the ball. A pressed before the offense is set does nothing, as on the original console, so wait a moment after the huddle breaks. The play clock keeps running meanwhile.

## Launcher

The recomp opens to a launcher in the style of the game's menus. It's where you choose your disc image or
game folder, load rosters, change settings and start the game. `--game <path>` skips it. Render scale
is a percentage of the display's height, and Graphics shows the size it draws at (for example 150% on a 1440p
display draws 3840 × 2160 at 16:9). The picture is 16:9 at most: on an ultrawide display (21:9, 32:9)
it stays 16:9 with black bars at the sides, and wider-than-16:9 widening isn't supported. See
[docs/launcher.md](docs/launcher.md).

## Custom rosters

The game's players are unnamed ("QB #16"). The launcher's Rosters screen, or `ncaa_roster`, loads a roster,
a Create-A-School school or a Dynasty saved by this game on an Xbox, a PlayStation 2 or a GameCube. It also makes a template of every player from your
own copy of the game, and imports the names you fill in. No names ship with the project. See [docs/rosters.md](docs/rosters.md).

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

Requirements: x86-64 Linux, a Vulkan GPU driver, clang, CMake 3.25+, Ninja, Python 3, Git and
SDL3. glslang (the shader compiler) is fetched and built into the game, so the executable runs on
a system without it, such as a Steam Deck. On Arch Linux:

```sh
sudo pacman -S --needed clang cmake ninja git python vulkan-icd-loader sdl3 zlib
```

On Ubuntu 22.04, two packages are too old or incomplete, so it needs a few extra steps:

```sh
sudo apt-get install -y clang-15 libstdc++-12-dev ninja-build libvulkan-dev zlib1g-dev python3-venv \
  libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxss-dev libxtst-dev \
  libxkbcommon-dev libwayland-dev libasound2-dev libpulse-dev libdbus-1-dev libudev-dev
python3 -m venv ~/.local/cmake-venv && ~/.local/cmake-venv/bin/pip install 'cmake>=3.25'
```

- **CMake:** 22.04 ships 3.22, so install 3.25 or newer with pip (above) and put it on `PATH`.
- **clang:** link or alias `clang-15` as `clang`/`clang++`. Without `libstdc++-12-dev`, clang
  picks GCC 12 and fails with `cannot find -lstdc++`.
- The X11, Wayland, audio, D-Bus and udev headers are for SDL3, which the build fetches and compiles.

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

`build.ps1` loads the MSVC developer environment itself. Windows uses the same SDL3 host as Linux.
It builds two renderers: Vulkan, the default, and Direct3D 12. To use Direct3D 12, pick
it under Settings in the launcher, or put `renderer = "d3d12"` in `settings.toml` beside the exe; the change
applies on the next launch. If the
chosen renderer can't start, the game uses the other and logs why. HDR output (`hdr = "auto"` or
`"on"`) works only with Direct3D 12 (#6).

`msaa = 4` in `settings.toml` (or 2 or 8) multisamples the frame on both renderers: distant yard
lines stop breaking up as the camera pans. Without the setting it is off, which
keeps the console's look; the launcher's recommended settings turn it on, except on integrated graphics. At 4x on a 960x720 render, Vulkan's GPU time went from about 5 to 11 ms a frame; both renderers
held 60 frames a second.

## Distributable build

The `linux-dist` and `dist` presets build an executable that contains none of the game's code and
needs neither the disc nor `generated/` to build:

```sh
cmake --preset linux-dist && cmake --build --preset linux-dist
```

On first start it reads `default.xbe` from the player's disc and recompiles it into a game module.
It shows a progress window and caches the module in `module/` beside the executable, then loads it.
Later starts load the cached module. The build uses the compiler named in
`module-kit/toolchain.txt`: the one this build used, or, in a release, the clang and lld under
`toolchain/`. Building the module takes about a minute on 12 threads. Compile jobs are limited to
one per 768 MB of free memory.

`.github/workflows/release.yml` packages both: the Linux build with LLVM's clang and a static lld, and the
Windows build with LLVM's clang and lld-link, the Visual C++ runtime DLLs and DXC
(`sdk/tools/release/package_split.py`). Run it by hand for test archives; a `v*` tag attaches them to that
release.

## Repository layout

| Path | What it is |
| --- | --- |
| `sdk/` | XboxXBERecomp runtime and recompiler (git submodule, MIT) |
| `config/game.toml` | Per-game recompiler config: symbol addresses, partitions, HLE bindings |
| `src/game/` | Hand-written hooks that replace or wrap individual recompiled functions |
| `src/common/` | Host-side code: keyboard/mouse input, overlay, game info |
| `tools/` | XISO extraction, symbol tools, the switch list, the scripted-run probe and log check, the roster tool, C++ tests |
| `scripts/` | Setup, headless run, the scripted play route (`play-route.sh`) and the regression run (`regress.sh`) |
| `docs/` | Status, findings, testing, launcher and roster docs, XDK 5455 symbol work ([index](docs/README.md)) |
| `assets/`, `local/`, `out/`, `generated/` | **Gitignored.** Your game files, local data, build output and generated code |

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
- [xboxrecomp](https://github.com/sp00nznet/xboxrecomp), [UnleashedRecomp](https://github.com/hedge-dev/UnleashedRecomp) and [NCAAFootball14Recomp](https://github.com/LegendaryDoors/NCAAFootball14Recomp): prior art for how recompilation projects are run.
- [Barlow](https://github.com/jpt/barlow) by Jeremy Tribby: the launcher's typeface (Barlow and Barlow Condensed, SIL Open Font License 1.1), compiled in from the SDK (`sdk/res/fonts/OFL.txt`).
