# Exceptions as classes

**Status: proposed.** Nothing here is implemented. It builds on errors that can be caught, which are a pull request of
their own (https://github.com/coconut2015/levain/pull/52), and comes before `ways-out.md`
(https://github.com/coconut2015/levain/pull/53), whose contracts name exceptions. The examples use the syntax of
[syntax.md](syntax.md).

## The idea

There are two kinds of things that can go wrong, and each has a class in the module `system`:

| | `Exception` | `Error` |
|---|---|---|
| What it is | something that a program can expect | a mistake in the program, or memory that is used up |
| Who makes one | `throw` | a check that fails, see [below](#kinds-of-errors) |
| Classes of a program | inherit from `Exception` | none |
| The compiler knows where it can come from | yes, and `throws only` limits it | only which checks are not proved |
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
    const int64 missing

    public const int64 getMissing () const
    {
        return this.missing
    }
}
```

And where somebody uses them:

```
try
{
    payer.take (amount)
}
catch (const NoMoneyException exception)
{
    print ("missing", exception.getMissing ())
}
catch (const Exception exception)
{
    print ("failed:", exception.getMessage ())
}
```

**This takes the place of `@exception`.** Today no exception can inherit from another class. So nobody can catch all of
them, although a function that others can replace can throw any, and a caller of it has no `catch` for that.

## The class

```
public class Exception
{
    const String message // read with getMessage ()
}
```

- **Every exception has a message**, read with `getMessage ()`, so whoever catches one without knowing it has something to write down:
  `throw NoMoneyException (message: "not enough money", missing: 5)`. Values go into fields of their own, and the text is a
  literal for now, as for each text in an exception.
- **`Exception` itself cannot be made**, since it would say nothing about what happened. All that inherit from it can,
  also one that others inherit from. What a `catch (const Exception exception)` has caught can be thrown again: it is
  one of those.
- A program that ends with an exception prints its class and its message.
- It is imported where its name is used, like `Releasable` and `Error`. Who only throws or catches a `NoMoneyException`
  does not need it.
- No `virtual` function is needed to inherit from an exception, and none is allowed in one. An exception is data. It can
  have other functions, and interfaces with `@implements`, as today.
- **A program never copies or keeps an exception.** It is made, thrown and caught, and a function can get it as a `const`
  argument. `copy` of one is an error, also of `this`, and no field, array, `?` or result has such a type. So no object can
  lose the part that a wider name does not show. Only a `Transaction` has one, behind `getException ()` and `getError ()`, with its real class
  ([transaction.md](transaction.md)). The one variable that can have an exception is described at
  [`throw`](#catch). What the runtime does to get one out of a task or a library keeps the whole object.

## Names

**Decided: each exception has a name that ends in `Exception`, each error one that ends in `Error`, and nothing else
does.** So a `throw`, a `catch` and a contract can be read without looking anything up. The compiler enforces it in both
directions:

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
- That is so too for a `catch (const Exception exception)`, if each exception that can come has its own. When a new one
  comes later, the compiler says so at the call.
- In a template, what the block throws can depend on the types, and those that only tests use must not decide whether a
  program is right. So there a `catch` for something that never comes is allowed. One after a wider `catch` is a mistake
  there too, since no type changes that.
- **The caught object is whole.** The name only shows the fields of the class that is written, but it refers to the
  object itself, and nothing is cut off.
- **It can be passed on as an argument**, such as `Main.log (exception)` for a `const Exception`.
- **It is only there until its `catch` ends.** So no reference to it or to one of its fields can leave the block,
  whether as a result, in an object or in a local function. A text of it can, since that is counted, or a literal.

**`throw` takes one of two things:**

- **A new object**: `throw NoMoneyException (...)`, or a variable that was made like this: `const NoMoneyException
  problem = NoMoneyException (...)`. It is `const`, and its type is the class that is made. So nothing can replace the
  object, and the exact class is known.
- **What the innermost `catch` around it has caught.** This throws the same object again, and counts as each exception
  that this `catch` can get. The object of an outer `catch` cannot be thrown from an inner one, also not from one for
  errors. A local function or a lambda in a `catch` is a function of its own, and cannot throw it either. Nor can a
  `finally`, as today. C++ would throw the inner one again, and the compiler would believe something else. A flag, or a
  `throw` after the inner `try`, does it. Today `throw copy (exception)` works, and `throw exception` takes its place.

A parameter cannot be thrown, since only the caller knows what it is.

## The class `Error`

```
public class Error
{
    const String message // read with getMessage (), and so on
    const String file
    const int64 line
}
```

- **Only a failed check makes one.** `IndexError (...)` in a program is a mistake, and so is `Error (...)`, which works
  today.
- It is never copied or kept, as an exception, but for the one in a `Transaction`. Its texts can be. It can be passed on as a `const` argument.
- **An error that somebody catches prints nothing.** One that nobody catches prints its message, and ends the program.
- The message can need memory, and that may be what is missing. Then it is only the part that is the same for all errors
  of its kind, such as `the context reached its limit`. That part, the file and the line are always there.
- **The texts of an error live as long as somebody uses them**, also after the task or the context that made it. If they
  cannot be kept, the message is the part that is the same for all of its kind.
- **In a compiled library, `getFile ()` and `getLine ()` do not tell what is private.** For each check in it, also in a public function,
  `getFile ()` is the public function that was called, and `getLine ()` is the number for its maker, as in [modules.md](modules.md).
  That is so from the start, with and without the setting, and inside the library too.

## `getName ()`

**`Exception` and `Error` have `const String getName () const`**, which returns the full name of the real class: the module and the path, as in an `import`
([modules.md](modules.md)). It is for logs, and for whoever only knows an `Exception` or an `Error`:

```
print (problem.getName (), problem.getMessage ())    // bank:transfer/NoMoneyException too little
```

- An `IndexError` returns `system:IndexError`. A class of a program without a module has only its own name.
- The result is a fixed text. So it needs no memory, cannot fail, and is the same in debug and release builds.
- `getMessage ()`, and for an `Error` also `getFile ()` and `getLine ()`, are functions like `getName ()`, and the fields behind them are not
  public. A public class of a library does not show how it keeps something.
- No class can have a function `getName` of its own if it inherits from `Exception`. Otherwise the name could be wrong.
- What leaves a library is public, so the name shows nothing private.
- **There is no `instanceof`**, and no way from an `Exception` to the fields of its real class. A `catch` for that class gives them.

## Kinds of errors

**Nobody throws an error. A check that fails makes it**, and each check knows its kind when the program is compiled. Some of
them somebody has written, such as a `check` or a `requires`. The others the compiler adds, such as the one for `values[i]`,
unless it is proved that they cannot fail. All of these classes are in `system` and inherit from `Error`. This is what makes
each, if nothing else is written:

| Class | Made by |
|---|---|
| `CheckError` | `check (...)` |
| `ContractError` | a `requires`, `ensures` or `invariant` that does not hold, the same element for two parameters that change, a text that is not UTF-8, and C++ code that breaks its contract or throws something unknown |
| `IndexError` | an index, a range or a length that an array or a text cannot have. That includes `removeLast` without elements, a negative length, a `T[max]` that is full, and `setMaxLength` below the length |
| `ArithmeticError` | a result that does not fit, a conversion to a type that does not have this value, such as `char (0xd800)`, a division by zero, and too many bits to shift |
| `BrokenObjectError` | a call on an object that an earlier error has left in the middle of a change |
| `OutOfMemoryError` | a context that has reached its limit, a computer without memory, also in C++ (`std::bad_alloc`), and an array that is larger than any memory |

Two mistakes with threads are a `ContractError`: a lock for the same object twice, and `send` to a queue that is
finished. When all tasks wait for each other, the program ends. Nobody is left to catch that, so it has no class. The
same goes for a stack that is too deep.

```
catch (const OutOfMemoryError error)
{
    return "too large"
}
catch (const Error error)
{
    print ("a bug:", error.getFile (), error.getLine (), error.getMessage ())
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

- **It is still a check, and not a `throw`.** So the condition of a `requires` can be read in the contract, and a caller
  with `never errors` has to show that it holds. An `if` with a `throw` in it would hide the condition in the body,
  where nobody outside looks.
- **If it is proved, it cannot fail.** It is left out under the same rules as every other check: only if nobody can notice.
  A condition that needs memory, for example, still runs.
- **The kind is only for a condition that is false.** If something fails while it is calculated, such as `values[i]` in it,
  that has its own kind.
- **It belongs to the contract.** Whoever replaces a function or implements an interface gets the kind with the
  condition, so each call fails in the same way. A `requires` is written once for each kind.
- Without a kind, a `requires`, `ensures` or `invariant` makes a `ContractError` and a `check` makes a `CheckError`.
- **Only the module `system` can name a kind.** So an `IndexError` always means the same, whoever catches it. Other
  libraries write `requires` and `check` without one. This can be opened later if a library needs it, and could not be
  taken back.
- The kinds that can be named are `IndexError` and `ArithmeticError`. The others say who found the mistake, and not what it
  is, so they are never written at a check.
- What the runtime does in C++, such as arrays and arithmetic, makes its errors there.

### An index is an error, and not an exception

**Decided.** A wrong index is a mistake in the program. As an exception, nearly each function could throw it, and
`throws only` would have to name it everywhere. Leaving that out where the index is proved would make it depend on the prover
whether a program is right.

For a container, what a function promises decides, and one class can have several of these:

| Situation | Written as | If it is not there |
|---|---|---|
| It has to be there | `values[i]`, `map.get (key)` | an error |
| It may be missing | `const T? value = map.find (key)` | `null` |
| It is missing for a reason that somebody handles | `config.require ("port")` | an exception |

### Rules

- `Error` itself is never made, only one of these. A new kind of check gets one of them, or a new class in `system`.
- **Nobody outside of `system` can inherit from them, or say which one a check makes.** Whoever finds a mistake writes a
  `check`.
- **A `catch` for one of them lets the others go on.** All that holds for `catch (const Error error)` holds for it too:
  - The `try` block, with all that it calls, changes nothing outside but singletons, also not `this`. The `catch` itself
    can. A `transaction` in the block can set variables outside, and give arrays more room ([transaction.md](transaction.md)).
  - A singleton that an error leaves in the middle of a change is marked before the `catch` starts, and nobody can use it.
  - In the `catch`, the prover knows nothing about singletons that the block can change, whichever kind it catches. An
    error can come before or after each change. The same goes for the variables that a `transaction` in the block can set, and for
    the capacity of the arrays for which it reserves, also through calls. It keeps what it knew before the block about all else.
  - A function with such a `catch` can have another result for the same arguments, since that can depend on the memory
    that is left. So the prover never takes two calls for equal. That goes for its callers too, and through interfaces
    and libraries.
- **`never errors` means that no error leaves the function**, but for an `OutOfMemoryError`, a stack that is too deep, and
  unsafe code that breaks its contract. A `catch` for errors in it counts, but only for its own kind: after
  `catch (const IndexError)`, a sum that could be too large is still in the way. `ways-out.md` adds broken objects.
- One after a wider one is a mistake, as for exceptions. **But it is no mistake if the block cannot have such an error.**
  Whether it can depends on what is proved, and a program has to be right with and without proofs.
- `@test (errors: IndexError)` expects this kind, and `errors: true` any. What counts is the error that leaves the test
  in the end. If a `finally` or a `release ()` has another one, it is that one, as for a `catch`.

## Backtraces and logs

**The traces are built, with `printTrace ()`. The rest is proposed.** The file and the line say where something went
wrong, and not how the program got there. Two things make the way more important here than elsewhere:

- **AI writes the code and looks for the mistakes in it**, and there is no debugger. So the trace is most of what it has.
- **A service has its mistakes far away from whoever repairs them.** What they get are the logs.

**Nothing is collected unless a setting asks for it.** That is so in a debug build and in a release build. The setting
is the environment variable `LEVAIN_TRACE`, which is read when the program starts, so nothing has to be compiled again:

| `LEVAIN_TRACE` | Who gets a trace |
|---|---|
| not set | nobody |
| `errors` | each error |
| `all` | each error and each exception |
| `errors,bank:BankException` | each error, and the exceptions of this class with all that inherit from it |

- **Without it, a failed check and a `throw` cost one look at the setting**, and nothing else. What does not fail costs
  nothing in either case.
- **A service and the tests that an AI runs should set it to `errors`.** An error is rare, so it costs them nothing that
  matters. Without it, the first failure leaves only its message, file and line. `levain test` prints how to set it when a
  test ends with an error.
- An exception is expected and can come often, so `all` is for looking for something.
- **The setting is the most that there can be.** While the program runs, the logging can turn traces off and on again,
  or ask for fewer of them, but not for more. Without the variable, nothing turns them on. A change counts for what
  fails after it, in all tasks and libraries.

### What is in it

```
error: there is no such element: index 7, length 2
    at bank:Statement.getLine (src/Statement.lev:31)
    at bank:Report.write (src/Report.lev:58)
    at app:Main.main (src/Main.lev:12)
```

- **Each call is a line of its own, with function, file and line**, the innermost first, so that a tool can read it. The
  names are those of Levain, and `levain query` takes them as they are.
- **It is collected where the check fails or the `throw` is**, before anything is left, since the calls are gone later.
  If a `catch` throws the exception again that it caught, that one keeps its place and its trace, or has none. Each
  other `throw` is a new one, also if a variable with the same exception was thrown before.
- **For C++** it is where the exception of Levain is made there. One that Levain does not know, such as
  `std::bad_alloc`, is only seen at the border, so the border is its place, and the trace starts there.
- It is a list of the last 64 calls, including those of the runtime, which are not written. **A program writes only
  positions**: each line has the program or library, the number of its build, and the position in it, which is the same
  in each run. `levain trace` turns that into names and lines, and `levain run` and `levain test` do so at once. It
  needs what the C++ compiler writes for debuggers, in the program or next to it, which a release build has too. So a
  program needs no other file or tool to write a trace. A call at the end of a function can be missing in a release
  build.
- **The list belongs to the one error or exception**, for as long as that is there. So two of them never share a list,
  also if one comes from a task that has ended.
- **Collecting and writing a trace never fails**, and takes no memory of a context. If there is no room for the list, or
  something cannot be found out, the trace is shorter or missing. The error or exception goes on as it would without.
- **A task hands its trace on in each way that an error or exception can leave it**: through `get ()`, at the end of the
  block, after `stop ()` and out of `@parallel`. The places where the tasks were started come after it, the innermost
  first, at most eight, in a list of their own.
- **A compiled library follows the setting of the program.** It gets it with the context. The trace goes over the border
  next to the error or exception, in both directions, and stays with it if it is thrown again. What a library must not
  tell is never written, also not by the library itself: calls of its private functions are one line, with the public
  function that was called and a number for its maker, as in [modules.md](modules.md). That goes for the place of a
  `throw`, for the start of a task, and for lines without names too.

### Writing it

**A program can write a trace, and not read it.** It depends on the build and the setting. If a program could decide
something with it, it would do different things in two builds, and that must never be. So there is no field and no text with
the trace:

```
static void handle (const Request request)
    never throws
{
    try
    {
        Service.answer (request)
    }
    catch (const Error error)
    {
        Log.error ("request failed", error)
    }
}
```

- `error.printTrace ()` writes to the error output. Exceptions have it too. If there is no trace, it writes only the
  message and the place. An exception that was made and not thrown has no place, so it writes only the message. A
  `throw` of a variable changes nothing in that variable: only what a `catch` gets has a place and a trace, also when it
  is passed on as an argument.
- **The place of the `throw` is always known**, also without the setting, as the file and the line of an error are. It is
  known when the program is compiled, so it costs nothing.
- **The runtime writes the trace, piece by piece**, to the error output or to the file of a log, for which `system` has a function. Only one trace is written at a time, so those of several tasks do not mix. No code in Levain ever
  gets it as a text, nor its length, nor whether it could be written. That goes for `system` too. A format or a
  destination that a program has written gets all but the trace. Another library for logs calls `printTrace ()`. **If a
  log cannot be written, the program does not learn that from `Log`**, for any message. The promise that a program does
  the same in all builds ends at what it writes: a longer trace can fill a disk that something else needs too, as a
  slower build can miss a deadline. Whoever cannot have that gives the logs a place of their own.
- Both functions print. So they follow the rules for `print`, whatever the setting is: a function that only answers
  something cannot call them, and neither can a contract.
- `printTrace ()` is no place where a task can stop, wherever it is called, and it can stand in a `synchronized` block. In both
  it is like `print`, also if nobody reads the output and it takes long. It reads no file, since it writes
  only the build and the positions. The same is decided for
  all of `Log` in [library.md](library.md): by default it writes each line at once, and never to the network. Writing in the background is a setting.
- An error or exception that nobody catches prints its trace by itself, after the message.
- The message stays as it is. The trace is written apart from it, and tests do not compare it.

**What a `catch` hides from the logs is a question for people.** An error that is caught prints nothing by itself, since
the program has taken care of it. `levain query catches` lists each `catch` for errors that does not use its error.

### Logging

**`Log` is a class in `std`, written in Levain.** The compiler and the runtime only collect and write the trace.
It comes with the standard library. Its model is log4j, which has proved itself in Java:

- A logger for each module and class, with a level. What has none gets it from what it is in, so `bank` counts for
  `bank:Account`.
- Where the logs go and how a line looks are apart from the code that logs, and there can be several of them.
- A configuration. The levels can change while the program runs, and all else is read at the start. It can ask for fewer traces, as said above.
- **What is logged is only text.** Log4j 2 also looked for commands in it, such as `${jndi:...}`, and that was its
  well-known security hole.

## What the compiler knows

**It still tracks the exact exceptions**, and not only the classes that somebody writes. For each function it knows a list,
and an entry is one of these:

| Entry | Where it is from |
|---|---|
| Exactly `NoMoneyException` | a `throw` of a new object, also in a function that is called |
| `BankException`, or any that inherits from it | a function that others can replace, with `throws only BankException`. Also what a `catch` of such a call throws again |
| The same without `NoMoneyException` and what inherits from it | the second one after a `catch (const NoMoneyException exception)` |

A `catch` takes away each exact entry that fits. From one that is open, it takes away only its own part, and the rest stays.
So after a `catch` of `NoMoneyException`, a call that can throw any `BankException` still breaks a `never throws`. Without a
limit, the open entry is `Exception`, which stands for all that inherit from it.

An entry is a set of exact classes, and that gives the rest:

- **Two paths that meet** keep the entries of both, each with what is taken away from it. They are not joined into one. So
  "all but `NoMoneyException`" and "all but `FrozenException`" together are all.
- **A limit allows an entry** if the class of the entry is one that it names, or inherits from one.
- **Several limits for one function**, from what it replaces and its interfaces, allow what each of them allows. From
  `BankException` and `NoMoneyException` that is `NoMoneyException`, with all that inherit from it.

- `levain query exceptions` and the messages name each entry, and the way it takes.
- **`throws only BankException` allows all that inherit from it.** So a public function can promise little, and get another
  exception later without a change of its contract. No name is exact, since another class can always inherit from it. The
  narrower class is the narrower limit, and each further name allows more.
- `throws only Exception` says nothing, and is a mistake. Leaving it out means the same.
- A function that others can replace, and that has no limit, can throw each class that inherits from `Exception`. A
  function that replaces another one can throw what that one allows, and less.
- `@test (throws: BankException)` passes for all that inherit from it. It is a mistake if the test can throw none of them.
- **An exception that is not public never leaves its module**, and that its base class is public is not enough. What counts
  is the exact class, and not the limit. This is checked for each public function, and for each one that replaces a function
  of another module or belongs to an interface of one. If a public function calls one that only its own module can
  replace, this check looks at each one that replaces it. That is the only thing that it is for. For `catch`, `never throws`
  and callers, what is written still counts, as for every function that others can replace.
- At the border to C++ and of a compiled library, an exception that is not public is an error, like one that the contract
  does not allow.
- The prover knows in a `catch` what holds for every exception that it can get, and the fields only of the class that is
  written.
- **What a contract says about an exception is about the moment when it leaves that function**, and does not travel with the
  object. What a `catch`, a `finally` or a `release ()` changes afterwards has changed, also if the same object is thrown
  again.
- In `ways-out.md`, `ensures (throws BankException)` covers all that inherit from it, and `ensures (throws)` is the
  same as `ensures (throws Exception)`.

## Tasks and libraries

- **`get ()` throws the whole object** that the task has thrown, with its exact class. C++ keeps it with
  `std::exception_ptr` until somebody has it, also if the task has ended. Its texts are literals, so it needs nothing from
  the context of the task. `get ()` has the same entries as the function of the task, also the open ones. `@parallel` does
  the same with the exception that it chooses. When a task is stopped, its exception is dropped and its error is not, as
  [threads.md](threads.md) says.
- **A compiled library** hands over the object with a table, as for objects of a class with `virtual` functions in
  [modules.md](modules.md): its class, all that it inherits from, how to read it and how to free it. The other side
  finds its `catch` with the names. If it knows the class, it makes the object again. **If it does not, it keeps the
  object released**, can read the fields of the base class that it knows, and hands the same object on when it is thrown
  again. So an exception of the program can go through a library that is older than its class.
- **C++ makes one with its message first**: `throw files::IOException (LEVAIN_TEXT ("cannot read the file"), errno)`.
  The macro puts `""` around its argument, so only a literal compiles. A plain `const char*` is not accepted, since it
  could be freed before somebody reads it.

## Why a `catch` for all is not only good

With exact names, the compiler points at each place that does not know a new exception yet. A `catch (const Exception
exception)` hides that. It is right where a service handles one request, and wrong where somebody only wants to be done.

So it stays visible: `levain query catches` lists each `catch` that gets exceptions which it does not name, unless it
always throws them again. In a review, these are the places to look at.

## Left out

- **Classes of a program that inherit from `Error`.** Nobody can throw one.
- **One `catch` for several classes**, such as `catch (const A | B exception)`. A common base class does it if all that
  inherit from it are meant. Otherwise the two blocks call the same function.
- **A `cause`**, the exception that led to this one. It would have to keep an object of a class that nobody knows. It can
  follow with the logging of the standard library.
- **Values in the message.** That needs exceptions with a memory of their own, which are not designed yet.

## What changes in the compiler

- **`library/system`:** `Exception.lev`, and one file for `Error` and for each kind. The compiler knows them by name.
- **Type checker:** the base class in place of `@exception`, the names, the order of `catch`, and `throw` of a caught
  object.
- **Effects:** the entries above in place of a list of classes, for `catch`, `throws only` and the comparison with a
  replaced function. The check for exceptions that are not public is one of its own.
- **Facts:** each `catch` for errors, of any kind, makes a function depend on more than its arguments.
- **`never errors`:** each check knows its kind, and a `catch` takes away only those that fit.
- **Prover:** a `catch` joins what is known for each exception that fits.
- **Emitter:** the C++ classes inherit too, so C++ finds the `catch`. A `throw` of a caught object is a `throw;`, since C++
  would copy only the part that the name shows. That is right only for the innermost `catch`, which is why nothing else is
  allowed.
- **Runtime:** a class for each kind, and each check makes the right one.
- **Tests:** the program that runs a test compares what leaves it with the class that is expected. The exit code alone, as
  today, does not say which error it was.
- **All programs with exceptions.** In our tests these are 64 classes in 57 files, and a tool can do most of it.

## Steps

1. `Exception` with one level and the names, in place of `@exception`
2. Several levels, `catch` by a base class, and `throw` of a caught object
3. The kinds of errors
4. Backtraces, and the setting for them. `Log` comes with the standard library

Then `ways-out.md`, and the threads.

## To decide

1. **`Exception` in place of `@exception`.** Decided by the owner of the language.
2. **The suffixes `Exception` and `Error`, and that nothing else can have such a name.** Decided too.
3. **A `message` in each exception.** Recommended. Without it, a `catch` for all would only know the name of the class.
4. **`Error` and `Exception` have no common base class.** Recommended. A service that wants both writes two `catch`.
5. **`Exception` itself cannot be made.** Recommended.
6. **The six kinds of errors.** That there are classes for them is decided. The list and the names are recommended.
7. **Code in `system` names the kind at a `requires` or a `check`**, with `errors IndexError`. That libraries in Levain
   can make errors is decided. The form is recommended, and so is that only `system` can do it, and only for
   `IndexError` and `ArithmeticError`.
8. **Backtraces only with a setting**, which is read when the program starts, in both builds. Decided. So is that
   logging is a library, with log4j as its model. **That a program writes only positions, which `levain trace` names, is
   decided too.** A customer does not see much in a log then, and whoever has the build sees everything. How a trace
   looks, and that a program can write it but not read it, is recommended.
