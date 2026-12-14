# Contributing

Thanks for helping. Read this whole page before opening a pull request.

## Never commit any of the following

This project is only legally publishable because it contains **no game code or assets**. A pull
request that adds any of these will be closed, and the history rewritten if needed:

- Disc images, `default.xbe`, extracted game files, movies, textures, audio or models.
- Xbox BIOS/MCPX/EEPROM/HDD images or keys.
- Recompiler output (`generated/`) or build output (`out/`).
- Decompiled or disassembled game or XDK code: Ghidra/IDA/REA pseudo-C, raw opcode-byte listings, copied function bodies.
  Describe what a function *does* in your own words, with its address. A short note such as
  "`0x38C00` clears `[0x481614]` every frame" is fine.
- Savestates, RAM dumps, captured frames and screenshots of the game.

The CI `hygiene` job enforces the file-type rules automatically. The rest is on you and the reviewer.

## Workflow

1. Open or pick an issue, then create a branch: `git switch -c fix/field-gate`.
2. Keep each pull request to one logical change. Explain **what you observed**, **what you changed**,
   and **how you verified it**: a comparison with the original game, a scripted run or a regression test
   ([docs/testing.md](docs/testing.md)).
3. CI must pass. `main` is protected: changes land through pull requests only.

## Code style

- C++20, clang. Match the surrounding style.
- Hooks in `src/game/` name the guest address they replace and explain why the override exists.
  Diagnostic hooks must be off by default, behind an `XBE_*` or `NCAA_*` environment variable.
- Generic runtime fixes belong in the SDK ([digitalpigskin/XboxXBERecomp](https://github.com/digitalpigskin/XboxXBERecomp),
  branch `college-football-2004`), not here. Changes to the SDK also need a bump of the `sdk` submodule pointer in this repo.
- Python tools: standard library first, `python3 tools/<tool>.py --help` must work.

## Commit messages

Use the imperative, prefixed by area: `gpu: fix palette upload for P8 textures`, `hooks: ...`,
`tools: ...`, `docs: ...`.
