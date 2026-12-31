# Milestone 1a results: hosting on one PC

**Result: passed, with the 30-minute hold cut short.** On 31 December 2026 the PC game hosted a session of its own through Remuda and the local server. The session held for about 20 minutes, through ten deaths in a row. The player chose to skip the full 30 minutes.

| | |
| --- | --- |
| Game | Red Dead Redemption for PC, 1.0.42.49788435, Steam |
| Build | commit `754bb83`, `release` preset, for the final run |
| Setup | One PC, server on the same PC, other mods moved out of the game folder |

## What was done

| Step | Result |
| --- | --- |
| Asked to host without a server | `host blocked=no_relay`; the game carried on |
| Asked to host with the server running | `session state=2 members=1` |
| Kept hosting | The same in all 118 checks, 10 seconds apart |
| Died 10 times while hosting | No crash; the session held |
| Stopped the server while hosting | `relay lost reason=silence`; the game carried on at 60 frames a second |
| Quit while hosting | Closed in about a second, with no hang |
| Compared the game folder | No differences in 164 files |

No protection reacted in any run. The game's online check was not answered.

## Problems found on the way

- **The game crashed when it hosted.** Remuda described the session with zeros, which the game does not accept but does not report either. Fixed by using the game's own "nothing" values.
- **The game crashed after a death with multiplayer on**, usually the second one. Single player loads the world again after a death. The code that builds the world then acted as in multiplayer, and damaged memory. Now only the network update sees that multiplayer is on while the game loads. With the fix undone for everything but the network update, the crash came back in the same game.

## What changes in the world while multiplayer is on

- Pausing no longer stops the world.

## Limits

- One player on one PC. No packets were relayed (`relayed_out=0`), so nothing here shows that two players can join each other.
- The exact place in the game that damages memory after a death was not found.
- The final run used a new Normal game without saving. The fix was not tried with other modes or an older save.
- After the server stops, the game must be restarted before it can host again.
- `--stop` leaves the game's multiplayer system on. Without Remuda the crash after a death can come back, so restart the game after stopping.
- If the game itself stops multiplayer while it is loading, it may not notice there is something to stop. This was not seen.
- After these runs a review led to changes in how Remuda stops and how it logs crashes. A shorter run on commit `52d4fde` followed: six deaths while hosting with no crash, and the session held. Remuda was stopped during the last of those loads. It kept multiplayer hidden until the load ended 2.2 seconds later, then put it back, and the game carried on.
- The crash logs from these tests contain pieces of the game's memory. Do not share them. Remuda no longer logs that unless asked to; see the README.
