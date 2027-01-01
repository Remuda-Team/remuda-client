# AI policy

We understand that LLMs are powerful tools for reverse engineering, and we vow to use them responsibly.

Remuda uses AI tools. Most commits in this repository credit Claude. You can use AI tools too, but you do not have to. This policy applies to everyone, maintainers included.

## The rules

1. **Say so.** Name the tool in the pull request, and say what it did. Add a credit line to each commit that it helped to write.
2. **A person is responsible.** Read, understand and test the work before you send it. You must be able to explain each line in the review.
3. **Protect private and stolen material.** Do not give an AI tool leaked code, private logs, passwords or keys. Do not use an AI tool to get around the [provenance rules](docs/PROVENANCE.md).
4. **Keep the clean room clean.** Do not write code for a game mode if you read the decompiled scripts for that mode. This rule also applies to an AI session.
5. **Ask before you add AI content that players see or hear.** This means art, voices, music and in-game text. Get a maintainer's approval first. The release notes must disclose it.

You do not have to disclose a spelling correction or a simple autocomplete.

## Reverse engineering with an LLM

An LLM can read disassembly quickly, and it can also be wrong with full confidence. Treat its answer as an idea, not as a fact.

- Examine the claim in your own copy of the game, with a disassembler, a debugger or a test.
- Record the game version, the address and how you made sure that the claim is correct.
- If you did not examine a claim, mark it as a guess.
- Never use an LLM to defeat an ownership, protection or integrity check.
- Describe what the game does in your own words. Do not publish decompiler output, even if an LLM changed it.

## How to credit an AI tool

Put one line at the end of the commit message. If the tool writes its own credit line, keep that line:

```
Co-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>
```

If it does not, name the tool and its version:

```
Assisted-by: <tool and version>
```

In the pull request, say what the tool did and how you examined the result:

```
AI use: Claude Opus 5.6 wrote the first version of the packet tests.
I read each test and ran both presets.
```

A credit line shows how we made the work. It does not move the responsibility to the tool.

## Review

- AI work gets the same review and the same tests as other work.
- Send it in pieces that one person can review. We do not accept bulk output.
- A test result counts only if the test ran. Do not copy a result that a tool only claimed.
- A person must open the pull request and answer the review.

If you forgot to disclose AI use, tell us and correct the pull request. A maintainer can close a pull request that hides it.

## Where these rules come from

The rules for responsibility, disclosure and bulk output follow the example of [scarface_decomp](https://github.com/NoahBPeterson/scarface_decomp/blob/main/docs/PROVENANCE.md). The rule for content that players see or hear takes its scope from [Valve's content survey](https://partner.steamgames.com/doc/gettingstarted/contentsurvey). The text here is our own.
