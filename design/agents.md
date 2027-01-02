# Tools for agents

**Status: steps 1 to 3 are built.** The user has decided that Levain gets these, and that the first three come after
[threads.md](threads.md) and before the library. How each one looks is a proposal.

AI writes Levain, so the compiler is a tool of an agent before it is one of a person. An agent knows little about a new language,
pays for each line that it reads, and works in short rounds: change, check, test. [Blood](https://blood-lang.org), a language for
agents from 2026, does much of this well. What it does is the model here, but not how its language works: in Levain,
the compiler infers which exceptions there are, and proves contracts.

## Before the library

1. **Built:** a skill file, `skills/levain/SKILL.md`. It tells an agent how to work with Levain: what to ask before it writes something, such
   as `levain query`, which loop to follow, and a table with what agents write by mistake and what Levain has in its place. It is
   short, and names the topics of the guide for the rest. Its examples are tests, so it cannot get old.
2. **Built: `levain guide`**, which works without a network. Without a topic it fits on one screen. `levain guide tasks` and the like have
   one topic each. The texts are in the compiler, so they are always for its own version.
3. **Built: `--json`** for `check`, `test` and `query`. Each message has its file, line and column, its text, and **a name that stays the
   same**, such as `missing-const`, also if the text gets better. What is not proved is there too, with what the prover
   knew. `levain guide` explains each name.

4. **Examples and demonstration projects.** An agent learns a language from code more than from rules, and there is no Levain in what it was
   trained with. It takes a while, so it goes on next to all other steps:
   - **Small programs**, in `skills/levain/examples/`. Each shows how to do one thing well, such as a cache, a parser or a pool of workers, and is
     short enough to read as a whole. An index says which one to read for what. They need no library, so they begin now.
   - **Whole projects**, each a module with tests, and with the decisions that were made and why. They show how to divide a program, and what goes
     into contracts. They come with the parts of the library that they need: a tool for the command line with files, a service with the
     network, the search tool of step 8.
   - **The tests run all of them**, so they are right, and the language cannot leave them behind.
   - What an agent without a compiler still gets wrong says what the next example is for. That is measured: it gets only the directory of the skill, writes some
     programs, and the compiler counts the mistakes.

## Together with the library

5. **`levain test` skips what a change cannot reach.** The compiler has hashes of its modules, and `levain query impact` knows who
   calls what. A skipped test is reported as such, and `--all` runs each one. When in doubt, a test runs. A test that looks at a
   file or the clock is never skipped.
6. **Tests with values that the compiler chooses.** A test function with parameters gets many of them, and its `requires` says which ones
   are allowed. If it fails, the smallest values that still fail are shown, with a seed that repeats them. It is for what the
   prover could not prove.
7. **A clock and files for tests.** A test gives the program a clock that it moves itself, and files that are only in
   memory. That needs interfaces in `std` from the start, so it is decided with [library.md](library.md), steps 3 and 4.
8. **A search tool like ripgrep**, as the demonstration in step 6 of [library.md](library.md). It is measured against ripgrep with the
   computer, the versions, the files and the commands next to each number.

## What stays as it is

- **Exceptions are inferred**, and not declared at each function.
- **Contracts are proved** where that is possible, and checked where it is not.
- People review the decisions that matter. So no tool is only for agents: what `--json` says, the normal output says too.

## Decided

- `levain guide` has short texts of its own, in `skills/levain/guide/`. The pages of `docs_src` explain more, and an agent pays for each line.
  The tests run each program in them.
- **They are files next to the skill file**, since an agent often has no compiler yet. `levain guide` shows the same files. So everything that
  an agent needs to begin works without it, also how to build it.
- **A name of a message stands for a kind of mistake** and not for one text, so that about 70 explain them all. The normal output has them
  too, at the end of the line. The page `messages.md` of the guide explains each, and a test compares it with the compiler.

## Open

- How long a check may take after a change of one line. It is measured first, on a large module
