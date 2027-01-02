# Remuda Client

The Windows client of Remuda, a multiplayer platform for the PC release of Red Dead Redemption (2024).

**Status:** early work. The launcher asks a server for a place, starts the game, and takes the player directly into the world of that server. Players cannot see each other yet.

The client has two parts:

| Part | Folder | Work |
|---|---|---|
| Launcher | `launcher/` and `src/launcher/` | The window, and `remuda-launch.exe`, which starts the game and loads the module |
| Game module | `src/` | `remuda_game.dll`. It connects to the server and controls the start of the game |

The server is a separate program in the repository `remuda-server`. The launcher never starts a server.

## Build

You need:

1. Visual Studio 2022 with the C++ workload, CMake 3.25 or later, and Ninja.
2. vcpkg in `../tools/vcpkg`, or its path in `REMUDA_VCPKG`.
3. The repository `remuda-server` next to this one. Both use the same messages.
4. Node.js, for the launcher window.

```
build.cmd release
```

The programs are in `build\release\bin`. The command also runs the tests. Use `build.cmd debug` for a debug build. The first build also builds the libraries.

To start the launcher window:

```
copy build\release\bin\remuda-launch.exe launcher
copy build\release\bin\remuda_game.dll launcher
cd launcher
npm install
npm run setup
npm start
```

## Use

1. Make a copy of your saves.
2. Remove other mods from the game folder.
3. Start the launcher window.
4. Type a player name and the address of a server, and press Connect.

`remuda-launch.exe` also works without the window:

| Option | Result |
|---|---|
| `--server <address> --name <player>` | Starts the game and connects it to this server |
| `--name-from-input` | Reads the player name from the program input |
| `--json` | Writes one line of JSON for each stage |
| `--wait-only` | Waits for the game, but does not start it through Steam |
| `--stop` | Stops Remuda in the running game. The save guard stays |

**The game cannot save after Remuda loads.** Restart the game without Remuda to save again.

Remuda supports only game build 1.0.42.49788435. It changes no file in the game folder. This repository contains no game file.

## License

GPL version 3 only, with a permission to use it with the game. See `LICENSE` and `LICENSE-EXCEPTION.md`.

Remuda is not affiliated with or endorsed by Rockstar Games or Take-Two Interactive.
