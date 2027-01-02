# Levain

A language for code that AI writes and people review. It looks like C++ and Java, proves contracts with Z3, and
compiles to C++. There is no garbage collector, no `null` that crashes, and no data race.

## How to work

This needs the compiler. If it is not there, see [install](install.md). The pages help without it too.

1. Ask before you write: `levain query show Account.withdraw` has the facts of a function without its body, and
   `levain query impact Account.withdraw` what a change can break.
2. Write the contract first: `requires` for what the caller has to make sure of, `ensures` for what it gets.
3. `levain check` finds mistakes and lists what is not proved. Each message says how to write it.
4. `levain test` runs the functions with `@test`. With tasks, add `--schedules 100`.
5. Do not remove a contract to get rid of a message. What is not proved is checked at run time.

## A program

```levain
import system:Exception

class NoMoneyException : Exception
{
}

class Account
{
    const String owner
    int64 balance

    invariant this.balance >= 0

    void withdraw (const int64 amount)
        requires amount > 0
        ensures this.balance == old (this.balance) - amount
    {
        if (amount > this.balance)
        {
            throw NoMoneyException ("not enough money")
        }
        this.balance -= amount
    }
}

class Main
{
    static const int32 main (const String[] arguments)
    {
        Account ada = Account (owner: "Ada", balance: 100)
        ada.withdraw (30)
        print (ada.owner, "has", ada.balance)
        return 0
    }
}
```

```output
Ada has 70
```

## Examples

[examples](../examples/README.md) has whole programs, and says which one to read for what. Look there before you write something similar.
`levain guide examples` shows the same list.

## Topics

Each is a file next to this one. `levain guide <topic>` shows the same.

| Topic | What it is about |
|---|---|
| [mistakes](mistakes.md) | What is written differently than in C++, Java and Rust. **Read this first.** |
| [syntax](syntax.md) | Classes, functions, loops, style |
| [types](types.md) | Numbers, text, arrays, enums, values that can be missing |
| [contracts](contracts.md) | `requires`, `ensures`, invariants, and how to get a proof |
| [exceptions](exceptions.md) | Exceptions, errors, `finally`, `transaction`, releasing |
| [memory](memory.md) | `copy`, `&`, references, `@context`, `Context` |
| [generic](generic.md) | Inheritance, interfaces, templates, lambdas, iterators |
| [tasks](tasks.md) | `tasks`, `start`, `get ()`, `@parallel` |
| [sharing](sharing.md) | `SharedContext`, `synchronized`, `MessageQueue`, `Atomic` |
| [system](system.md) | The classes that are always there, and what is not there yet |
| [modules](modules.md) | `module.toml`, `import`, `public`, dependencies, questions to the compiler |
| [tests](tests.md) | `@test`, `check`, coverage, orders of tasks |
| [messages](messages.md) | What each message means, and the output as JSON |
| [install](install.md) | How to get the compiler |
