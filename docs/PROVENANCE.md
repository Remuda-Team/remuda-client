# Provenance

Provenance means where something came from. Each contributor must be able to answer that question for their work.

## What you can use

- **Your own copy of the PC game.** You can study how it behaves, and you can examine it with a disassembler or a debugger.
- **Your own work.** This includes code, notes, tests and names that you chose.
- **Public documents and published research.** Credit the source.
- **Open-source code with a compatible license.** Keep its license text, and add it to the [credits](CREDITS.md).

## What you cannot use

- Leaked, stolen or unreleased source code, debug symbols or internal documents. This includes names and structures that come from them.
- Rockstar's scripts, in original, decompiled or translated form.
- Game files, and data copied from them.
- Code from another mod or project without a compatible license and a credit. Code that you can see is not always code that you can use.

Code can contain the small facts that it needs to work with the game. Examples are an address, a short byte pattern and the name of a function. Do not add lists of them that the code does not use.

If you do not know where something came from, do not add it. Ask in an issue, but do not attach the material.

## Clean-room rule for game modes

We want to make the original game modes again without Rockstar's scripts. Three roles keep the work apart:

| Role | Task |
| --- | --- |
| Rules writer | Writes the rules of the mode in plain language, and records the source of each rule |
| Reviewer | Makes sure that the rules contain only behavior and facts |
| Mode writer | Writes the mode from the approved rules only |

- The rules contain no code, no script names, and no copied tables or coordinates.
- The mode writer must not read the decompiled scripts or notes about them.
- The same limits apply to an AI session. Start a new session for the mode writer, and give it only the approved rules.
- We choose spawn points and item positions ourselves. We do not copy them.
- Say in the pull request which role you had.

**This rule covers game modes only.** To write the game module, we examine the game program itself. Do not describe all of Remuda as "clean room".

## What the tests can find

The `no_game_files` test fails if git tracks a file with the extension of a game file or a built program. It examines file names only. It cannot find copied code, so the review must do that.
