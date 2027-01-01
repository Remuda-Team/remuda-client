# Contribute to Remuda

Code, tests, documents, bug reports and test results are all useful. This page tells you how to send them.

Read these two pages before your first pull request:

- [AI policy](AI_POLICY.md): how to use AI tools, and how to credit them.
- [Provenance](docs/PROVENANCE.md): where code and facts can come from.

## Hard rules

We do not accept a change that breaks one of these rules, even if the feature works.

1. Players must own a genuine copy of the game. Do not bypass an ownership check.
2. Do not patch, bypass or hide from a protection or integrity check.
3. Do not add Rockstar material. This includes scripts, translated scripts, edited game files, art and symbol tables.
4. Do not contact Rockstar's online services. Do not forge a sign-in.
5. Do not change files in the game folder.

If a hook causes a reaction from a protection check, stop the test. Then report it in an issue.

## Report a bug

Open an [issue](https://github.com/Remuda-Team/remuda-client/issues). Include these facts:

- What you did, what you expected, and what occurred.
- The Remuda commit and the game version.
- The other mods in the game folder.
- The related lines from the log.

**CAUTION:** Do not share a log that you made with `crash-details.txt`. It contains pieces of the game's memory, which can hold private data.

## Build and test

The [README](README.md#build) lists the necessary tools. You do not need the game to build Remuda or to do the automatic tests.

Do the tests with both presets:

```powershell
.\tools\dev.cmd cmake --preset debug
.\tools\dev.cmd cmake --build --preset debug
.\tools\dev.cmd ctest --preset debug

.\tools\dev.cmd cmake --preset release
.\tools\dev.cmd cmake --build --preset release
.\tools\dev.cmd ctest --preset release
```

For a test in the game, use the `release` build. Make a backup of your saves first.

## Send a change

1. For a large change, open an issue first. A new feature, a new dependency and a change to these rules are all large changes.
2. Make a branch from `main`.
3. Keep the pull request to one subject, and keep it small enough for one person to review.
4. Add a test for each change in behavior. If a test is not possible, tell us why.
5. Complete the checklist in the pull request.

A maintainer reviews each pull request before the merge.

## Commits

Start the first line with a type: `feat`, `fix`, `docs`, `test`, `build` or `revert`. Then say what the change does:

```
fix: stop the crash after dying with multiplayer on
```

Use the body to give the reason. If an AI tool helped, add the credit line from the [AI policy](AI_POLICY.md#how-to-credit-an-ai-tool).

## Code

- Use C++20. The build treats a compiler warning as an error.
- Match the style of the code near your change.
- Treat data from the network as hostile. Check its size and its values before you use it.
- If the game's code does not match what a hook expects, do not install the hook.
- Use a comment to give a reason that the code cannot show.

## Documents

We write documents in the style of [ASD-STE100 Simplified Technical English](https://asd-ste100.org/). Use short sentences, common words and the active voice. Use one name for one thing.

Do not say that a feature works before a test shows it. Record a failed test and a skipped test too.

## License

Remuda uses the [GNU GPL, version 3 only](LICENSE), with an [additional permission](LICENSE-EXCEPTION.md) to combine it with the game. When you send a contribution, you agree to license it under these terms, including the permission. You also confirm that you have the right to do so.
