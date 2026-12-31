# Milestone 0 results: safe to hook

**Result: passed, with one step skipped.** On 31 December 2026 Remuda ran inside the game for an hour with three hooks in place. No protection reacted, and the hooks came out of the running game cleanly.

| | |
| --- | --- |
| Game | Red Dead Redemption for PC, 1.0.42.49788435, Steam |
| Build | commit `60518d0`, `release` preset |
| Setup | One PC, single player, other mods moved out of the game folder |

## What was done

| Step | Result |
| --- | --- |
| Played about 10 minutes without Remuda | No files in the game folder changed |
| Loaded Remuda and played for an hour | Hooks in place at all 362 checks, 10 seconds apart |
| Took Remuda out of the running game (second, shorter run) | `stop removed=1`; the game ran on for 131 seconds until the player quit |
| Compared the game folder after each run | No differences in 164 files |
| Played 5 minutes without Remuda afterwards | **Skipped** by the player's decision |

In the first run the game was closed before the stop command was given, so the stop was tested in a second run.

## What the log showed

- `pre_update` ran in single player, about 60 times a second in play and much faster during loading. The fewest calls in any 10 seconds of the hour were 598.
- `send_packet` and `unpack` stayed at 0, as expected in single player.
- All 61 probes were the same: `probe manager=1 net_state=1 allocator=1 players=1 player_index=0`. The network manager, its allocator and the player list already exist in single player, and the local player is number 0.

Last lines of each run:

```
tick t=3622 pre_update=255429 send_packet=0 unpack=0 intact=1
```

```
tick t=110 pre_update=50142 send_packet=0 unpack=0 intact=1
stop removed=1
```

## Limits

- This shows that hooking these three functions was tolerated for one hour, on one PC and one build. It does not show that other functions are safe to hook, or that a check could not run later.
- Files of 64 MB or more were compared by size and time only.
- The player reported no problems. Which activities they did (fight, fast travel, mission) was not recorded.
