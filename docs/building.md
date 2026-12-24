# Building from source

Players don't need this: the [releases](https://github.com/digitalpigskin/college-football-2004/releases) are ready to run
([README](../README.md)).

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
| `docs/` | Status, findings, testing, launcher and roster docs, XDK 5455 symbol work ([index](README.md)) |
| `assets/`, `local/`, `out/`, `generated/` | **Gitignored.** Your game files, local data, build output and generated code |
