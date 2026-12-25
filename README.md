# College Football 2004

**Play *NCAA Football 2004* (original Xbox) as a native PC game on Windows, Linux and Steam Deck.** 60 frames a second, up to
4K, with the controller you already have. It isn't an emulator, and it needs no console or BIOS.

**[Download](https://github.com/digitalpigskin/college-football-2004/releases)** · **[Tell us how it runs](https://github.com/digitalpigskin/college-football-2004/discussions/new?category=works-on-my-pc)** · **[Report a problem](https://github.com/digitalpigskin/college-football-2004/issues/new/choose)** · **[Ask a question](https://github.com/digitalpigskin/college-football-2004/discussions)**

> [!IMPORTANT]
> **You need your own copy of the game.** The download contains no game code, artwork, sound or rosters. It builds
> the game from your disc image, on your PC.

> [!NOTE]
> **This is a public beta.** Whole games play from start to finish, and a Dynasty has been taken into its second season, but it
> has run on only a few PCs so far. Reports from yours help, especially with an NVIDIA or Intel graphics card on Windows.

## Get started

1. **Have your disc image ready.** *NCAA Football 2004*, USA release, original Xbox, as an `.iso` or a folder of
   extracted files. Other releases and other consoles' discs don't work ([how to check yours](#which-release-of-the-game)).
2. **[Download](https://github.com/digitalpigskin/college-football-2004/releases)** the zip for Windows or the `.tar.gz` for Linux and Steam Deck, and unpack it into a folder of
   its own, such as one in your home folder (not `Program Files`).
3. **Start `NCAA2004`** and choose your disc image under **Game disc**. Take the recommended settings, then **Play**.

The first start builds the game for your PC, which takes from about half a minute to a few minutes. Later starts go
straight to the game. Nothing is downloaded, and nothing is sent anywhere.

**If Windows shows a blue "Windows protected your PC" window:** the program isn't signed. If you downloaded it from this page, choose **More info**, then **Run anyway**.

**Updating:** unpack the new version into a new folder. To keep your saves and settings, copy `hdd/` and
`settings.toml` over from the old one before the first start.

## Will it run on my PC?

| | You need |
| --- | --- |
| Windows | Windows 10 or 11, 64-bit |
| Linux | 64-bit, with glibc 2.38 and libstdc++ from GCC 13 or newer (Ubuntu 24.04 or later, for example) |
| Steam Deck | Gaming Mode or Desktop Mode: add `NCAA2004` to Steam as a non-Steam game |
| Graphics | A card with a current Vulkan driver |

| Tried on | How it runs |
| --- | --- |
| Radeon RX 6800, Linux | 60 fps, up to 4K with 8x anti-aliasing |
| Radeon Vega 8 (built into a Ryzen 3 processor), Windows | 60 fps at 1080p, without anti-aliasing |
| Steam Deck (LCD) | 60 fps for a full game in Gaming Mode |
| GeForce RTX 3060, Linux | Fast enough for 4K at 60 fps; not yet tried on a real monitor |
| **NVIDIA on Windows, Intel graphics** | **Not tried yet. [Tell us](https://github.com/digitalpigskin/college-football-2004/discussions/new?category=works-on-my-pc)** |

The measurements are in [docs/status.md](docs/status.md#tested-hardware).

## What you get

- **The whole game:** Play Now, Dynasty, Practice, College Classics, Rivalry and Mascot games, with saving and loading.
- **Sharper than the console:** up to 4K, widescreen, anti-aliasing and texture filtering.
- **Up to four controllers:** Xbox, PlayStation, Switch Pro and most others, or keyboard and mouse.
- **Your old saves:** load a roster, created school or Dynasty saved on an Xbox, PlayStation 2 or GameCube.
- **Named players:** the game only has "QB #16". Fill in a names sheet, or load a roster that has them
  ([docs/rosters.md](docs/rosters.md)). No names come with the project.
- **A launcher made for the couch:** everything in it works with a controller ([docs/launcher.md](docs/launcher.md)).

## Known issues

- One or two frames can drop when the picture cuts between plays ([#3](https://github.com/digitalpigskin/college-football-2004/issues/3)).
- Generic controllers on Windows, and controllers through Steam Input on a desktop PC, haven't been tested ([#12](https://github.com/digitalpigskin/college-football-2004/issues/12)).
- On Windows, put the game in a folder whose full path has only plain English letters, such as `C:\Games\NCAA2004`. With accented letters in the path your settings aren't kept, and with others, such as Japanese, the game doesn't start. A Windows user name counts, so Downloads or the Desktop can be affected.
- Ultrawide displays show the game at 16:9 with black bars at the sides.
- A save copied from a real console hasn't been tried yet. If you have one, please say how it went.

## Controls

| Xbox controller | Xbox-style pad | Keyboard and mouse |
| --- | --- | --- |
| A / B / X / Y | A / B / X / Y | Space / Escape / X / Y |
| Black / White | right bumper / left bumper | 1 / 2 |
| Left / right trigger | left / right trigger | Z / C |
| Left stick | left stick | W A S D |
| Right stick | right stick | Q / E and R / F |
| D-pad | D-pad | arrow keys |
| Start / Back | Menu / View | Enter / Tab |

- **Settings during a game:** press **F1**, or click both sticks and hold for half a second.
- **The snap does nothing?** Wait until the offense is set, as on the console.
- **To quit with a controller:** hold both triggers, Back and Start on the main menu.

More on controllers, Steam Input and pads that aren't recognised: [docs/controls.md](docs/controls.md).

## Help and feedback

- **It works (or runs badly):** a [short report](https://github.com/digitalpigskin/college-football-2004/discussions/new?category=works-on-my-pc) with your graphics card is useful either way.
- **Something is broken:** [report a problem](https://github.com/digitalpigskin/college-football-2004/issues/new/choose) and attach the newest file from the `logs`
  folder beside the program. The log names your PC's parts and folders, which can include your user name, so look through it first.
- **Please never post** disc images, game files, or links to them.

## Which release of the game

Only one release is supported:

| | |
| --- | --- |
| Title | NCAA Football 2004 (USA), original Xbox |
| Title ID | `0x45410035` (EA-53) |
| `default.xbe` SHA-1 | `479dac8b5430c74438aa0a2a3dbb4fc006ff0ccb` |
| XDK | 5455 |

Check your copy with `sha1sum default.xbe` on the extracted file. The launcher also checks it and says **Ready** for the right one.

## For developers

This is a static recompilation: the game's x86 code is translated to C++ and runs on the
[XboxXBERecomp](https://github.com/digitalpigskin/XboxXBERecomp) runtime, with Vulkan or Direct3D 12 graphics and SDL3 for windowing, input and audio.
Generated code is never committed or distributed.

- [Building from source](docs/building.md), and what is in this repository
- [Contributing](CONTRIBUTING.md): read it first, especially what must never be committed
- [Status](docs/status.md): what works, how it's checked, and what is open
- [All documentation](docs/README.md)

## License

The code in this repository is licensed under the [GNU GPL v3.0](LICENSE). The SDK submodule is
MIT-licensed. *NCAA Football 2004* and all of its code and assets remain the property of their
owners and are not covered by this license.

## Disclaimer

This is an unofficial fan project. It is not affiliated with, endorsed by, or sponsored by
Electronic Arts, EA Sports, the NCAA, Microsoft or any college or university. All trademarks
belong to their respective owners. Official builds are only published on this repository's
[Releases page](https://github.com/digitalpigskin/college-football-2004/releases).

## Acknowledgements

- [XboxXBERecomp](https://github.com/abilliontokens/XboxXBERecomp) by TGP482 and contributors: the recompiler and runtime this port is built on.
- [xbased](https://github.com/crazyriddler/xbased): the retail reference emulator used for comparisons.
- [xboxrecomp](https://github.com/sp00nznet/xboxrecomp), [UnleashedRecomp](https://github.com/hedge-dev/UnleashedRecomp) and [NCAAFootball14Recomp](https://github.com/LegendaryDoors/NCAAFootball14Recomp): prior art for how recompilation projects are run.
- [Barlow](https://github.com/jpt/barlow) by Jeremy Tribby: the launcher's typeface (Barlow and Barlow Condensed, SIL Open Font License 1.1), compiled in from the SDK (`sdk/res/fonts/OFL.txt`).
