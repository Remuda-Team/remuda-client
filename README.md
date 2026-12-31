# Remuda

An open-source multiplayer client and server for the PC release of Red Dead Redemption (2024).

**Status:** early test code. Milestone 0 (a client can load into the game safely) has passed. Milestone 1a, hosting a session on one PC through a local server, has passed too. Nobody can join yet.

You need your own genuine copy of the game. Remuda never changes the game folder, and never bypasses an ownership, protection or integrity check. It never contacts Rockstar's servers.

## Build

Needs Visual Studio 2022 with the C++ tools, CMake 3.28 or newer, and Ninja.

```powershell
.\tools\dev.cmd cmake --preset debug
.\tools\dev.cmd cmake --build --preset debug
.\tools\dev.cmd ctest --preset debug
```

For use with the game, build the `release` preset and run `build\release\bin\remuda-launch.exe`. The `debug` build is only for the tests: its hooks do not pass everything through exactly as the game sent it.

## Host a session

This only works on one PC for now: the server accepts connections from the same computer only.

1. Start `build\release\bin\remuda-server.exe`.
2. Start the game with `build\release\bin\remuda-launch.exe` and load a save.
3. Run `build\release\bin\remuda-launch.exe --host`. This starts the game's own multiplayer system, which single player leaves off.
4. Run the same command again. Now the game hosts a session.

The client writes what happens to `build\release\bin\logs`. `remuda-launch.exe --stop` takes Remuda out of the running game. It does not turn the game's multiplayer system off again. If you had turned that on, restart the game before you play on: without Remuda, the game can crash after a death.

Two files in the logs folder turn on tools for developers. They are off unless you make the file yourself, and Remuda looks for them when it starts.

- `test-kill.txt`: F8 kills your character.
- `crash-details.txt`: a crash is logged with much more detail. That includes pieces of the game's memory, which may hold private things, so do not share such a log.

## Licence

GPL-3.0-or-later. See [LICENSE](LICENSE).

Remuda is not affiliated with or endorsed by Rockstar Games or Take-Two Interactive.
