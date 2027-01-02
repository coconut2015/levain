# What the messages mean

Each error ends with a name, as in `nothing changes 'total', so it has to be 'const' [missing-const]`. The name stays the same, also
if the text gets better. `levain guide missing-const` shows only that one.

`levain check --json` and `levain test --json` write one object instead of lines:

| Key | What it has |
|---|---|
| `errors` | What is wrong. Each has a `name` and a `text`, and most have a `file`, a `line` and a `column`. |
| `notes` | What to know, but not an error |
| `unproved` | Only for `check`: what is checked at run time, often with an `example` of values for which it could fail. With `--strict`, these are in `errors`. |
| `proved`, `checks` | How many of the checks are proved, both 0 if there is nothing to prove. They are missing if the prover did not run: with `--no-proof`, or after an error. |
| `tests` | Only for `test`: each with its `name`, `file`, `line`, `seconds`, and `passed`, `proved`, `failed` or `skipped` as its `result`. A failed one has its `text` and `output`. |

The exit code is 0 if all is right, and 1 if there are errors or failed tests. With 2, levain could not do its work, and there can be a
text in the error output and no JSON.

## Names and types

- **unknown-name**: Nothing has this name. Is the import there? A field is `this.name`, and a function of a class `Main.name (...)`.
- **name-taken**: Something else has this name here, maybe further out. Choose another one.
- **wrong-name**: Classes are `MaxBalance`, variables and functions `maxBalance`, constants `MAX_BALANCE`. Exceptions end in `Exception`, and a
  file has the name of its class.
- **wrong-type**: A value of another type is needed, or a type of another kind, as in `Atomic<String>`. Nothing is converted silently, so write `int64 (count)`.
- **impossible-type**: There is no such type, such as an object that contains itself, or an array with a fixed length that is too long.
- **not-a-value**: A type, a function or a lambda is where a value has to be.
- **may-be-null**: A `T?` can be `null`. Compare it with `null` first, or write `value != null and ...`.
- **number-too-large**: The type cannot have this number.
- **wrong-constant**: A constant is made of literals, operators and constants before it.
- **wrong-enum**: The values of an enum are all with a number or all without, and no two have the same.
- **wrong-word**: Another language writes this so. The message has the word of Levain.
- **not-supported**: The language has this, but the compiler cannot do it yet. Write it in another way.

## What changes, and who has it

- **missing-const**: Nothing changes this, so it has to be `const`. That also goes for functions that do not change their object.
- **unneeded-const**: This `const` says something that is not so, or that is clear without it.
- **missing-ampersand**: A call can change this argument, so it is `f (&total)`. A field that refers to an object has `&` after its type.
- **unneeded-ampersand**: Nothing changes this argument, or this result is no part of something.
- **cannot-change**: This is `const`, or cannot be replaced, such as an object of a class with others below it.
- **missing-copy**: Two names would have the same array or object, and one of them can change it. Write `copy (...)`.
- **cannot-copy**: There is only one of these, such as a `Context`, a singleton or a file. Give it to functions as an argument.
- **handed-over**: This has another owner now, or cannot get one here. Nobody uses it after that.
- **lives-longer**: This would be there for longer than what it refers to. Use `copy`, or give the value a name first.
- **still-used**: Another name, a loop or a task still uses this. Change it after that, or let the other one end first.
- **wrong-context**: The memory of an `@context` block, a `Context` or a `Link` is used where it does not fit.
- **wrong-release**: Something `Releasable` needs one owner with a name, and a class that contains one needs `release` too.
- **wrong-singleton**: A singleton has one object, which everybody gets from `getInstance ()`.

## Statements and calls

- **wrong-syntax**: This is not Levain. The message says what could be here.
- **wrong-style**: Spaces, lines and braces are a part of the language. The message says what to write.
- **separate-line**: A call that changes something or can throw is a statement of its own. Give its result a name first.
- **unused-result**: Nobody uses this result, or sees this change. Give it a name, or leave the call out.
- **never-reached**: Nothing gets to this statement.
- **missing-return**: The function can end without a result. It needs a `return` at its end, also after `while (true)`.
- **missing-value**: This variable gets its value from a `complete`, so it has none before `if (t.isSuccessful ())`.
- **wrong-arguments**: These are too many or too few arguments, or their names are missing. Two of the same type need names.
- **wrong-call**: A `static` function is called with its class, and another one with an object.
- **cannot-make**: There are no objects of this, such as of an interface. Make one of a class that has it.
- **wrong-loop**: This cannot be gone through, or the loop would change what it goes through.
- **wrong-jump**: A `break` or `return` cannot be here, such as in a `finally`.
- **wrong-switch**: Each `case` is a different constant, and the value is a whole number, a `char` or an enum.

## Contracts and promises

- **not-proved**: The prover does not know that this holds. With `--strict`, that is an error. [contracts](contracts.md) says what helps.
- **wrong-contract**: A contract only looks and never changes anything. It can only depend on what callers know.
- **broken-promise**: The function does what it says it never does, or what nobody would expect of it, such as `never errors`.
- **wrong-annotation**: This annotation does not belong here, or needs something else in its `(...)`.

## Exceptions and transactions

- **not-allowed-exception**: The function can throw more than its `throws only` or `never throws` says. Catch it, or allow it.
- **not-allowed-change**: The function changes more than a `changes only` says, its own or that of what it replaces. Do not change it, or allow it.
- **never-thrown**: Nothing throws this here, or a `catch` above has caught it.
- **wrong-exception**: An exception is a new object of a class that inherits from `Exception`. Only checks make errors.
- **catches-errors**: An error could stop this block in the middle of a change, so it changes nothing from outside. Return a result.
- **wrong-transaction**: The first part of a `transaction` changes nothing from outside. Do that in `complete`, or after the block.

## Classes

- **wrong-inheritance**: Nobody can inherit from this. A base class has a `virtual` function.
- **wrong-constructor**: Each field gets its value once, outside of any other block, and the whole object is only there after that. A constructor has
  no `return`, and calls the one of its base class with `: Base (...)`.
- **wrong-override**: The function does not fit to the one that it replaces, or a mark is missing: `override` for a base class, and
  `@overrides` for an interface.
- **wrong-interface**: This is no interface, or the class does not have it.
- **missing-interface**: A template asks for a type with an interface, as in `template <K : Comparable<K>>`, and this type does not have it.
  A class of yours gets it with `@implements (Comparable<Account>)` and its functions. `float64`, `bool` and arrays cannot have one.
- **wrong-template**: The types or constants in the `<...>` are wrong, or nothing says which ones are meant.
- **wrong-lambda**: A lambda is one expression for a parameter that is a function. It changes nothing and throws nothing.
- **wrong-immutable**: An object of an `@immutable` class never changes, so each field and each function in it is `const`.
- **wrong-shared**: Several tasks can use an object of a `@shared` class at once, so nothing in it can change.

## Tasks

- **wrong-task**: A task is started in a `tasks` block, and has one `get ()` or `stop ()`. It cannot use what others can change or count at
  the same time. [tasks](tasks.md) has what it can get.
- **lost-exception**: A task can throw, and nobody would get that. Call its `get ()` on each way through the block.
- **parallel-loop**: The rounds of a `@parallel` loop run at the same time, so each only changes its own element.
- **wrong-lock**: `synchronized` is for a `SharedContext` and the like, and its `when` looks at the locked object.
- **waits-in-lock**: Nothing waits in a `synchronized` block, in a `@parallel` loop, or in a function with `never waits`. Do it before or after.
- **wrong-queue**: A `MessageQueue` or a `wait` is used in a way that cannot work.

## Modules, tests and commands

- **wrong-module**: Something is wrong with `module.toml`, or with the files and directories of the module.
- **wrong-import**: This import leads to nothing that can be used here, or is written in another way.
- **unused-import**: Nothing in this file uses this import, so leave it out.
- **not-public**: Other modules cannot use this, or something public would show it to them. Often there is a getter.
- **wrong-test**: A test is a `static void` function with `@test` and without parameters.
- **no-tests**: There is no function with `@test`.
- **no-main**: A program starts with `static const int32 main (const String[] arguments)`, and there is none.
- **wrong-main**: This `main` has another form. Each program has the one above, also if it uses no arguments.
- **wrong-option**: The command names a test or a place that is not there.
- **compiler-failed**: The C++ compiler failed. That is a mistake in Levain, or of the C++ compiler on this computer.
