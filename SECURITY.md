# Security policy

## Reporting a vulnerability

Please report security problems privately through GitHub: on the repository's **Security**
tab, choose **Report a vulnerability**. Do not open a public issue for them.

Expect a first reply within a week. Fixes land on `main`; there are no maintained release
branches.

## Scope

In scope:

- The runtime in this repository and in the SDK submodule (`sdk/`), for example memory safety
  in its file-system, kernel or graphics emulation when it runs a game image.
- The build scripts, CI workflows and tools in `scripts/` and `tools/`.
- Anything in the repository's history that should not be there, such as credentials, keys or
  personal data.

Out of scope:

- Bugs in the original game itself.
- Problems that need a modified or malicious game image. The runtime only aims to run the
  retail disc image correctly; treat any other image as untrusted.

## Game data

This repository must never contain game data, firmware or derived code (see
[CONTRIBUTING.md](CONTRIBUTING.md)). If you find any in its files or history, report it the same
way so it can be removed.
