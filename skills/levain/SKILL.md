---
name: levain
description: Writes, changes and checks code in Levain, a language with proved contracts. Use it for each task with .lev files or a module.toml.
---

# Working with Levain

You have not seen much Levain, and it is not C++, Java or Rust. The pages in `guide/` next to this file explain it. They need no compiler.

1. **Read [mistakes](guide/mistakes.md) before your first line.** It has what you would write, and what Levain has in its place.
2. [syntax](guide/syntax.md) and [types](guide/types.md) have whole programs to look at.
3. [overview](guide/overview.md) lists the other topics. Read the one that you need, such as [tasks](guide/tasks.md).
4. [examples](examples/README.md) lists whole programs, and what each one shows. Read the one that is closest to your task.
5. [system](guide/system.md) has all classes that exist. There are no others yet, so do not invent one.

Is there a compiler? Try `levain --help`. If not, [install](guide/install.md) says how to build it. Until then, write what you can, and say
that it is not checked. With a compiler, `levain guide <topic>` shows the page for its version.

## Before you change something

With a compiler, ask it. That is shorter than reading the files, and includes what no file says, such as the exceptions of a function.

- `levain query show Account.withdraw`: its declaration, contract and facts
- `levain query impact Account.withdraw`: what a change can break
- `levain query exceptions Account.withdraw`: what it can throw, and where that comes from

## The loop

1. Write the signature with its contract: `requires`, `ensures`, `throws only`.
2. Write the body.
3. `levain check`. Fix the first message first, since others can follow from it. Most say how to write it, and `levain guide missing-const` explains
   the name at the end of one.
4. Look at what is not proved. [contracts](guide/contracts.md) says what to do. It is checked at run time, so it is no mistake.
5. Write a test for what no proof covers, and run `levain test`. With tasks, run `levain test --schedules 100`.

`levain check --no-proof` is faster while you still look for mistakes.

## What people rely on

People review the signatures, the contracts and the decisions, and not each line. So:

- **Never make a contract weaker to get rid of a message**, and never remove a test for that. Fix the code, or say what is wrong with the contract.
- Do not catch an `Error` to hide it. It is a mistake in the program.
- Do not write `never errors` or `throws only` where nobody needs it. They are promises.
- Say in your answer which contracts are new or different, and what is not proved.

## A file to start from

```levain
class Main
{
    static const int64 half (const int64 value)
        requires value >= 0
        ensures result * 2 <= value
    {
        return value / 2
    }

    static const int32 main (const String[] arguments)
    {
        print (Main.half (7))
        return 0
    }
}
```

```output
3
```

`levain run first.lev` runs it.
