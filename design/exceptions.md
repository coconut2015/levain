# Exceptions as classes

**Status: proposed.** Nothing here is implemented. It builds on errors that can be caught, which are a pull request of
their own, and comes before [ways-out.md](ways-out.md), whose contracts name exceptions. The examples use the syntax of
[syntax.md](syntax.md).

## The idea

There are two kinds of things that can go wrong, and each has a class in the module `system`:

| | `Exception` | `Error` |
|---|---|---|
| What it is | something that a program can expect | a mistake in the program, or memory that is used up |
| Who makes one | `throw` | the compiler and the runtime, and `check` |
| Classes of a program | inherit from `Exception` | none |
| A call shows it | with `try` | no, since it can come from anywhere |
| `catch` | by its class, or by one that it inherits from | `catch (const Error error)` |

**Neither inherits from the other.** So `catch (const Exception exception)` never hides a mistake such as a wrong index. In
Java, a `RuntimeException` is an `Exception`, and that is what happens there.

```
import system:Exception

public class BankException : Exception
{
}

public class NoMoneyException : BankException
{
    public const int64 missing
}
```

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

## Names

**Each exception has a name that ends in `Exception`, and each error one that ends in `Error`.** So a `throw`, a `catch` and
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
  later, the compiler says so at the call. In a template it is only a mistake if it is one for all types that are used.
- **The caught object is whole.** The name only shows the fields of the class that is written, but it refers to the
  object itself, and nothing is cut off.
- **It can be passed on as an argument**, such as `Main.log (exception)` for a `const Exception`. It cannot be copied or stored
  under the wider name.
- **`throw exception` in its `catch` throws the same object again**, and it counts as each exception that this `catch` can get.
  Elsewhere, an object that is only known by a class that others inherit from cannot be thrown, since the compiler would
  not know which one it is.

## What the compiler knows

**It still tracks the exact exceptions**, and not only the classes that somebody writes:

- `levain query exceptions` and the messages name each one, and the way it takes. A `catch` takes away those that fit.
- **`throws only BankException` allows all that inherit from it.** So a public function can promise little, and get another
  exception later without a change of its contract. Whoever wants the exact list writes the exact names.
- `throws only Exception` says nothing, and is a mistake. Leaving it out means the same.
- A function that others can replace, and that has no limit, can throw `Exception`, which is any. A function that replaces
  another one can throw what that one allows, and less.
- `@test (throws: BankException)` passes for all that inherit from it.
- **What is public can only throw what is public**, as today. That a base class is public is not enough. Otherwise a caller
  could not find out what the exact one is.
- The prover knows after a `catch` what holds for every exception that it can get, and the fields only of the class that is
  written.
- In [ways-out.md](ways-out.md), `ensures (throws BankException)` covers all that inherit from it, and `ensures (throws)` is the
  same as `ensures (throws Exception)`.

## Why a `catch` for all is not only good

With exact names, the compiler points at each place that does not know a new exception yet. A `catch (const Exception
exception)` hides that. It is right where a service handles one request, and wrong where somebody only wants to be done.

So it stays visible: `levain query exceptions` marks each `catch` that gets exceptions which it does not name. In a review,
these are the places to look at.

## Left out

- **More kinds of errors**, such as an `IndexError` that inherits from `Error`. The name is kept free for them. They can
  follow when a program has to treat one of them in another way, and memory that is used up is the likely first one.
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
  would copy only the part that the name shows.
- **All programs with exceptions.** In our tests these are 64 classes in 57 files, and a tool can do most of it.

## Steps

1. `Exception` with one level and the names, in place of `@exception`
2. Several levels, `catch` by a base class, and `throw` of a caught object

Then [ways-out.md](ways-out.md), and the threads.

## To decide

1. **`Exception` in place of `@exception`.** Decided by the owner of the language.
2. **The suffixes `Exception` and `Error`.** Decided too. That nothing else can have such a name is recommended, since the name
   would promise something wrong.
3. **A `message` in each exception.** Recommended. Without it, a `catch` for all would only know the name of the class.
4. **`Error` and `Exception` have no common base class.** Recommended. A service that wants both writes two `catch`.
5. **`Exception` itself cannot be thrown.** Recommended.
