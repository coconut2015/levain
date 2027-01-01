# Levain

A language for code that AI writes and people review. It looks like C++ and Java, proves contracts with Z3, and
compiles to C++. There is no garbage collector, no `null` that crashes, and no data race.

## How to work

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
    static void main ()
    {
        Account ada = Account (owner: "Ada", balance: 100)
        ada.withdraw (30)
        print (ada.owner, "has", ada.balance)
    }
}
```

```output
Ada has 70
```

## Topics

`levain guide <topic>` has one page for each:

| Topic | What it is about |
|---|---|
| `mistakes` | What is written differently than in C++, Java and Rust. **Read this first.** |
| `syntax` | Classes, functions, loops, style |
| `types` | Numbers, text, arrays, enums, values that can be missing |
| `contracts` | `requires`, `ensures`, invariants, and how to get a proof |
| `exceptions` | Exceptions, errors, `finally`, `transaction`, releasing |
| `memory` | `copy`, `&`, references, `@context`, `Context` |
| `generic` | Inheritance, interfaces, templates, lambdas, iterators |
| `tasks` | `tasks`, `start`, `get ()`, `@parallel` |
| `sharing` | `SharedContext`, `synchronized`, `MessageQueue`, `Atomic` |
| `modules` | `module.toml`, `import`, `public`, dependencies |
| `tests` | `@test`, `check`, coverage, orders of tasks |
