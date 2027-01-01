# Remuda Client

The Windows client of Remuda, a multiplayer platform for the PC release of Red Dead Redemption (2024).

**Status:** foundation. The launcher starts the game and loads the game module. The module counts frames and packets, and stops each save write. There is no multiplayer yet.

## Build

You need Visual Studio 2022 with the C++ workload, CMake 3.25 or later, and Ninja.

```
build.cmd release
```

The programs are in `build\release\bin`. The command also runs the tests. Use `build.cmd debug` for a debug build.

## Use

1. Make a copy of your saves.
2. Remove other mods from the game folder.
3. Run `remuda-launch.exe`.

| Option | Result |
|---|---|
| `--wait-only` | Waits for the game, but does not start it through Steam |
| `--stop` | Stops Remuda in the running game. The save guard stays |

**The game cannot save after Remuda loads.** Restart the game without Remuda to save again.

Remuda supports only game build 1.0.42.49788435. It changes no file in the game folder. This repository contains no game file.

## License

GPL version 3 only, with a permission to use it with the game. See `LICENSE` and `LICENSE-EXCEPTION.md`.

Remuda is not affiliated with or endorsed by Rockstar Games or Take-Two Interactive.
