# Remuda

An open-source multiplayer client and server for the PC release of Red Dead Redemption (2024).

**Status:** early test code. Milestone 0 only checks that a client can load into the game safely. There is no multiplayer yet.

You need your own genuine copy of the game. Remuda never changes the game folder, and never bypasses an ownership, protection or integrity check.

## Build

Needs Visual Studio 2022 with the C++ tools, CMake 3.28 or newer, and Ninja.

```powershell
.\tools\dev.cmd cmake --preset debug
.\tools\dev.cmd cmake --build --preset debug
.\tools\dev.cmd ctest --preset debug
```

## Licence

GPL-3.0-or-later. See [LICENSE](LICENSE).

Remuda is not affiliated with or endorsed by Rockstar Games or Take-Two Interactive.
