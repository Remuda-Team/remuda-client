# Remuda

Remuda is an unofficial, open-source multiplayer mod for the 2024 PC release of Red Dead Redemption.

**Nobody can join a session yet, and there is no download.** This is early test code for developers. The game can crash while you use it.

You need your own genuine copy of the game. Remuda changes nothing in the game folder. It never bypasses an ownership, protection or integrity check, and it never contacts Rockstar's servers.

## Status

| Step | Status |
| --- | --- |
| Load into the game | Done. Remuda ran inside the game for an hour ([results](docs/results/milestone-0.md)) |
| Host a session through our server | Done, with one player on one PC ([results](docs/results/milestone-1a.md)) |
| Go straight into the world, with no menus | In progress |
| Two players in one session | Not tested. It needs a second PC |
| Lua scripts and the Remuda Client app | Not started |

## The parts

| Name | What it is | Files |
| --- | --- | --- |
| Remuda Client | The app that players will open. It is not started | None yet |
| Test launcher | Starts the game and loads the game module. The Remuda Client will use it | `remuda-launch.exe`, `src/launcher` |
| Game module | The part that runs inside the game | `remuda_client.dll`, `src/client` |
| Remuda Server | The program that people host. For now, it accepts only connections from the same PC | `remuda-server.exe`, `src/server` |

The game module and the server share the network code in `src/net`.

## Build

You need Windows, Visual Studio 2022 with the C++ tools, CMake 3.28 or newer, Ninja and Git. The first build downloads MinHook and doctest from GitHub.

Build the debug version and run the tests. You do not need the game for this.

```powershell
.\tools\dev.cmd cmake --preset debug
.\tools\dev.cmd cmake --build --preset debug
.\tools\dev.cmd ctest --preset debug
```

Build the release version for use with the game:

```powershell
.\tools\dev.cmd cmake --preset release
.\tools\dev.cmd cmake --build --preset release
```

The programs are in `build\release\bin`. Do not use the debug version with the game, because its hooks do not pass everything through exactly as the game sent it.

## Host a session

Before you start:

- Use version 1.0.42.49788435 of the game, from Steam. Remuda does not load into any other version.
- Move other mods out of the game folder. The test launcher stops if it finds `dinput8.dll` or an `.asi` file.
- Make a copy of your saves.

Then do these steps in `build\release\bin`:

1. Start `remuda-server.exe`.
2. Start `remuda-launch.exe`. It opens the game through Steam.
3. Load a save.
4. Run `remuda-launch.exe --host`. This starts the game's own multiplayer system, which single player does not use.
5. Run `remuda-launch.exe --host` again. Now the game hosts a session.

If you start the game yourself, use `remuda-launch.exe --wait-only` in step 2.

## Stop

Run `remuda-launch.exe --stop` to remove Remuda from the running game.

If you hosted a session, restart the game before you continue to play. The game's multiplayer system stays on after `--stop`. Without Remuda, the game can then crash after your character dies.

## Logs and developer tools

The game module writes its logs to `build\release\bin\logs`. To turn on a developer tool, make one of these files in that folder before you start Remuda:

- `test-kill.txt`: the F8 key kills your character.
- `crash-details.txt`: the log of a crash has much more detail.

Do not share a log that you made with `crash-details.txt`. It contains pieces of the game's memory, and those can hold private information.

## Contribute

Read [CONTRIBUTING.md](CONTRIBUTING.md) before you send a change. The [AI policy](AI_POLICY.md) tells you how to use and credit AI tools.

## License

GNU GPL, version 3 only, with an additional permission to combine Remuda with the game. See [LICENSE](LICENSE) and [LICENSE-EXCEPTION.md](LICENSE-EXCEPTION.md).

Remuda is not affiliated with or endorsed by Rockstar Games or Take-Two Interactive.
