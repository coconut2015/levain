# Exceptions as classes

**Status: proposed.** Nothing here is implemented. It builds on errors that can be caught, which are a pull request of
their own, and comes before [ways-out.md](ways-out.md), whose contracts name exceptions. The examples use the syntax of
[syntax.md](syntax.md).

## The idea

There are two kinds of things that can go wrong, and each has a class in the module `system`:

| | `Exception` | `Error` |
|---|---|---|
| What it is | something that a program can expect | a mistake in the program, or memory that is used up |
| Who makes one | `throw` | a check that fails, see [below](#kinds-of-errors) |
| Classes of a program | inherit from `Exception` | none |
| A call shows it | with `try` | no, since it can come from anywhere |
| `catch` | by its class, or by one that it inherits from | the same |

**Neither inherits from the other.** So `catch (const Exception exception)` never hides a mistake such as a wrong index. In
Java, a `RuntimeException` is an `Exception`, and that is what happens there.

In `src/BankException.lev` of the module `bank`:

```
import system:Exception

public class BankException : Exception
{
}
```

In `src/NoMoneyException.lev`:

```
import bank:BankException

public class NoMoneyException : BankException
{
    public const int64 missing
}
```

And where somebody uses them:

```
try
{
    try payer.take (amount)
}
catch (const NoMoneyException exception)
{
    print ("missing", exception.missing)
}
catch (const Exception exception)
{
    print ("failed:", exception.message)
}
```

**This takes the place of `@exception`.** Today no exception can inherit from another class. So nobody can catch all of
them, although a function that others can replace can throw any, and a caller of it has no `catch` for that.

## The class

```
public class Exception
{
    public const String message
}
```

- **Every exception has a `message`**, so whoever catches one without knowing it has something to write down:
  `throw NoMoneyException (message: "not enough money", missing: 5)`. Values go into fields of their own, and the text is a
  literal for now, as for each text in an exception.
- **`Exception` itself cannot be thrown.** It would say nothing about what happened. All that inherit from it can, also one
  that others inherit from.
- A program that ends with an exception prints its class and its message.
- It is imported where its name is used, like `Closeable` and `Error`. Who only throws or catches a `NoMoneyException` does not
  need it.
- No `virtual` function is needed to inherit from an exception, and none is allowed in one. An exception is data. It can have
  other functions, and interfaces with `@implements`, as today.
- **An exception is never copied or stored.** It is made, thrown and caught, and a function can get it as a `const` argument.
  `copy` of one is an error, also of `this`, and no field, array, `?` or result has such a type. So no object can lose the
  part that a wider name does not show, whatever way it takes.

## Names

**Decided: each exception has a name that ends in `Exception`, each error one that ends in `Error`, and nothing else does.** So a `throw`, a `catch` and
a contract can be read without looking anything up. The compiler enforces it in both directions:

| Mistake | Message |
|---|---|
| `class NoMoney : Exception` | an exception has a name that ends in `Exception`, such as `NoMoneyException` |
| `class NoMoneyException` without a base class | only what inherits from `Exception` has such a name |
| `class ParseError` in a program | only errors have such a name, and a program has none of its own |
| `import bank:NoMoneyException as Poor` | the other name has to end in `Exception` too |

- It holds for classes, interfaces and enums. Names of variables and functions are free.
- A compiler that is written in Levain has objects for the mistakes that it finds. They are called `Mistake` or
  `Diagnostic` there, since nobody can throw or catch them.

## `catch`

**A `catch` gets the exceptions of its class and of all that inherit from it.** The first one that fits gets it, from top to
bottom.

- **One that can never get anything is a mistake.** Either nothing in the block throws such an exception, as today, or those
  before it get them all. So the wider class always comes last.
- That is so too for a `catch (const Exception exception)`, if each exception that can come has its own. When a new one comes
  later, the compiler says so at the call. In a template it is never a mistake, since it depends on the types, and those that
  only tests use must not decide whether a program is right.
- **The caught object is whole.** The name only shows the fields of the class that is written, but it refers to the
  object itself, and nothing is cut off.
- **It can be passed on as an argument**, such as `Main.log (exception)` for a `const Exception`.

**`throw` takes one of two things:**

- **A new object**: `throw NoMoneyException (...)`, or a variable that got a new object in this function. There the exact
  class is known.
- **What the innermost `catch` around it has caught.** This throws the same object again, and counts as each exception that
  this `catch` can get. The object of an outer `catch` cannot be thrown from an inner one, also not from one for errors. C++
  would throw the inner one again, and the compiler would believe something else. A flag, or a `throw` after the inner
  `try`, does it. Today `throw copy (exception)` works, and `throw exception` takes its place.

A parameter cannot be thrown, since only the caller knows what it is.

## Kinds of errors

**Nobody throws an error. A check that fails makes it**, and each check knows its kind when the program is compiled. Some of
them somebody has written, such as a `check` or a `requires`. The others the compiler adds, such as the one for `values[i]`,
unless it is proved that they cannot fail. All of these classes are in `system` and inherit from `Error`:

| Class | Made by |
|---|---|
| `CheckError` | `check (...)` |
| `ContractError` | a `requires`, `ensures` or `invariant` that does not hold, the same element for two parameters that change, and C++ code that breaks its contract |
| `IndexError` | an index, a slice or a length that an array or a text does not have, and a `T[max]` that is full |
| `ArithmeticError` | a result or a conversion that does not fit, a division by zero, and too many bits to shift |
| `BrokenObjectError` | a call on an object that an earlier error has left in the middle of a change |
| `OutOfMemoryError` | a context that has reached its limit, and a computer without memory |

```
catch (const OutOfMemoryError error)
{
    return "too large"
}
catch (const Error error)
{
    print ("a bug:", error.file, error.line, error.message)
    return "failed"
}
```

### Libraries that make errors

The library in `system` is written in Levain, and a list there has to answer a wrong index as an array does. So its checks
can say which kind they are:

```
public const T get (const int64 index) const
    requires (errors IndexError) index >= 0 and index < this.count
{
    ...
}
```

```
check (bytes.length % 2 == 0, errors: IndexError)
```

- **It is still a check, and not a `throw`.** So the condition can be read in the contract, the prover can show that it always
  holds, and then it goes away. With `never errors`, a caller has to show it. An `if` with a `throw` in it would hide the
  condition in the body, where nobody outside looks.
- Without a kind, a `requires`, `ensures` or `invariant` makes a `ContractError` and a `check` makes a `CheckError`.
- **Only the module `system` can name a kind.** So an `IndexError` always means the same, whoever catches it. Other libraries
  write `requires` and `check` without one. This can be opened later if a library needs it, and could not be taken back.
- `BrokenObjectError` and `OutOfMemoryError` cannot be named there either. Only the compiler and the runtime know when they
  happen.
- What the runtime does in C++, such as arrays and arithmetic, makes its errors there.

### An index is an error, and not an exception

**Decided.** A wrong index is a mistake in the program. As an exception, each `values[i]` would need a `try`. Leaving that out
where the index is proved would make it depend on the prover whether a program is right.

For a container, what a function promises decides, and one class can have several of these:

| Situation | Written as | If it is not there |
|---|---|---|
| It has to be there | `values[i]`, `map.get (key)` | an error |
| It may be missing | `const T? value = map.find (key)` | `null` |
| It is missing for a reason that somebody handles | `try config.require ("port")` | an exception |

### Rules

- `Error` itself is never made, only one of these. A new kind of check gets one of them, or a new class in `system`.
- **Nobody outside of `system` can inherit from them or choose one.** Whoever finds a mistake writes a `check`.
- A `catch` for one of them lets the others go on. All that holds for `catch (const Error error)` holds for it too: the block
  changes nothing outside but singletons, and nothing in it is known afterwards.
- One after a wider one is a mistake, as for exceptions. **But it is no mistake if the block cannot have such an error.**
  Whether it can depends on what is proved, and a program has to be right with and without proofs.
- `@test (errors: IndexError)` expects this kind, and `errors: true` any.

## What the compiler knows

**It still tracks the exact exceptions**, and not only the classes that somebody writes. For each function it knows a list,
and an entry is one of these:

| Entry | Where it is from |
|---|---|
| Exactly `NoMoneyException` | a `throw` of a new object, also in a function that is called |
| `BankException`, or any that inherits from it | a function that others can replace, with `throws only BankException` |
| The same without `NoMoneyException` and what inherits from it | the second one after a `catch (const NoMoneyException exception)` |

A `catch` takes away each exact entry that fits. From one that is open, it takes away only its own part, and the rest stays.
So after a `catch` of `NoMoneyException`, a call that can throw any `BankException` still breaks a `never throws`. Without a
limit, the open entry is `Exception`.

- `levain query exceptions` and the messages name each entry, and the way it takes.
- **`throws only BankException` allows all that inherit from it.** So a public function can promise little, and get another
  exception later without a change of its contract. More names are a narrower limit, but none of them is exact, since
  another class can always inherit from it.
- `throws only Exception` says nothing, and is a mistake. Leaving it out means the same.
- A function that others can replace, and that has no limit, can throw `Exception`, which is any. A function that replaces
  another one can throw what that one allows, and less.
- `@test (throws: BankException)` passes for all that inherit from it.
- **An exception that is not public never leaves its module**, and that its base class is public is not enough. What counts
  is the exact class, and not the limit. This is checked for each public function, and for each one that replaces a function
  of another module or belongs to an interface of one. If a public function calls one that only its own module can
  replace, those that replace it are all known, and what they throw counts there.
- At the border to C++ and of a compiled library, an exception that is not public is an error, like one that the contract
  does not allow.
- The prover knows in a `catch` what holds for every exception that it can get, and the fields only of the class that is
  written.
- **What a contract says about an exception is about the moment when it leaves that function**, and does not travel with the
  object. What a `catch`, a `finally` or a `close ()` changes afterwards has changed, also if the same object is thrown
  again.
- In [ways-out.md](ways-out.md), `ensures (throws BankException)` covers all that inherit from it, and `ensures (throws)` is the
  same as `ensures (throws Exception)`.

## Tasks and libraries

- **`get ()` throws the whole object** that the task has thrown, with its exact class. C++ keeps it with
  `std::exception_ptr` until somebody has it, also if the task has ended. Its texts are literals, so it needs nothing from
  the context of the task. `get ()` has the same entries as the function of the task, also the open ones. `@parallel` does
  the same with the exception that it chooses.
- **A compiled library** hands over which class it was and all of its fields, and the caller makes the object again.
- **C++ makes one with its message first**: `throw files::IOException ("cannot read the file", errno)`. The message has to be a
  literal there too, and anything else does not compile.

## Why a `catch` for all is not only good

With exact names, the compiler points at each place that does not know a new exception yet. A `catch (const Exception
exception)` hides that. It is right where a service handles one request, and wrong where somebody only wants to be done.

So it stays visible: `levain query exceptions` marks each `catch` that gets exceptions which it does not name. In a review,
these are the places to look at.

## Left out

- **Classes of a program that inherit from `Error`.** Nobody can throw one.
- **One `catch` for several classes**, such as `catch (const A | B exception)`. A common base class does the same.
- **A `cause`**, the exception that led to this one. It would have to keep an object of a class that nobody knows. It can
  follow with the logging of the standard library.
- **Values in the message.** That needs exceptions with a memory of their own, which are not designed yet.

## What changes in the compiler

- **`library/system`:** `Exception.lev`.
- **Type checker:** the base class in place of `@exception`, the names, the order of `catch`, and `throw` of a caught object.
- **Effects:** `catch`, `throws only` and the comparison with a replaced function look at base classes.
- **Prover:** a `catch` joins what is known for each exception that fits.
- **Emitter:** the C++ classes inherit too, so C++ finds the `catch`. A `throw` of a caught object is a `throw;`, since C++
  would copy only the part that the name shows. That is right only for the innermost `catch`, which is why nothing else is
  allowed.
- **All programs with exceptions.** In our tests these are 64 classes in 57 files, and a tool can do most of it.

## Steps

1. `Exception` with one level and the names, in place of `@exception`
2. Several levels, `catch` by a base class, and `throw` of a caught object
3. The kinds of errors

Then [ways-out.md](ways-out.md), and the threads.

## To decide

1. **`Exception` in place of `@exception`.** Decided by the owner of the language.
2. **The suffixes `Exception` and `Error`, and that nothing else can have such a name.** Decided too.
3. **A `message` in each exception.** Recommended. Without it, a `catch` for all would only know the name of the class.
4. **`Error` and `Exception` have no common base class.** Recommended. A service that wants both writes two `catch`.
5. **`Exception` itself cannot be thrown.** Recommended.
6. **The six kinds of errors.** That there are classes for them is decided. The list and the names are recommended.
7. **Code in `system` names the kind at a `requires` or a `check`**, with `errors IndexError`. That libraries in Levain can make
   errors is decided. The form is recommended, and so is that only `system` can do it.
