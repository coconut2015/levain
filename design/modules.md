# Modules, builds and libraries

**Status: decided.** Steps 1 to 8 are implemented. `docs_src/` describes the language as it is. The
examples use the syntax of [syntax.md](syntax.md).

It covers modules, the build tool with its database, dependencies, and compiled libraries, also from
companies that do not show their source. The decisions are at the end.

## The idea

**A module depends on what another one promises, never on how it does it.** What it promises is its
*interface*: the public types and functions, their contracts, and what the compiler found out about
them. Everything else follows from that:

- When a body changes but its interface does not, nothing outside of the module is built or proved
  again. Templates, and functions that others run in the compiler, are the exception: their bodies are a
  part of the interface, with everything that they use.
- A library without source is a module of which only the interface is there.
- The database is the interfaces of all modules in a program and who uses what, in a form that can be
  asked.

One command does it all: `levain`. CMake only builds the compiler.

## 1. Modules

A module is what its **module file** says. The file stands at the top of the module and names the
directories with its source and those with its tests. Everything below them belongs to the module.

```
bank/
  module.toml
  src/
    Account.lev
    Main.lev
    transfer/
      Limits.lev
      TooLittleException.lev
  test/
    AccountTest.lev
```

```toml
name = "bank"
version = "0.3.0"
source = ["src"]
test = ["test"]

[dependencies]
money = { path = "../money" }
```

`source` and `test` are lists, so a module can have several of each. Without them they are `src` and
`test`.

A source directory is below the module file, and none is inside another one, so each file has one name. What
starts with a dot is skipped, and links are errors.

The names `system` and `std` are only for what comes with Levain, see [syntax.md](syntax.md). A module file does not name them. Later, `std` gets versions of its own, and then it does.

A module is the only unit there is. It is what gets built, has a version, is depended on and is shipped
as a library. There is no package or project besides it.

### Names

**The directory is part of the name.** The full name of a file is its module, a colon, and its path
below the source directory, without `.lev`:

| File | Full name |
|---|---|
| `bank/src/Account.lev` | `bank:Account` |
| `bank/src/transfer/Limits.lev` | `bank:transfer/Limits` |

**A file is one class, with the same name.** There are no two classes in a file and none inside another
one, also not for exceptions or for small classes that only one other needs. So a class is always found by
its name, and a change of it is a change of one file. The same holds for annotations, enums
and the `interface` of [syntax.md](syntax.md), which is not the interface of a module below.

**Every function is in a class.** One that works on an object is a method. One that does not is
`static`, as in C++ and Java, and is called with the name of its class.

An `import` has the full name. The code then uses the name of the class:

```
import bank:Account
import bank:transfer/Limits

class Payment
{
    static void pay (Account from, Account to, const int64 amount)
        requires amount > 0
    {
        Limits.checkAmount (amount)
        from.transferTo (&to, amount)
    }
}
```

The full name is only in the `import`, since in an expression `a: b/c` already is an argument with a
name and a division. Messages and `levain query` write `bank:transfer/Limits.checkAmount`.

| Rule | Why |
|---|---|
| The full name is written inside the module too | One way to write it, and a search finds every use |
| A static function is always called with its class: `Limits.checkAmount (...)` | A reviewer sees where each name comes from. There is no `import *` and no import of a single function |
| `import bank:transfer/Limits as TransferLimits` gives it another name | For two classes with the same name in different directories |
| Imports are at the top, sorted, and each one is used | One way to write it |
| Without `public`, a name can be used in all files of its module, and nowhere else | A promise to others is made on purpose |
| Files of a module can import each other in a circle; modules cannot depend on each other in one | A module is checked as a whole, after those that it uses |
| The name in `dependencies` is the one that the module has in its own file. Two different modules with one name in a program are an error | The name is a part of each symbol, each type and each entry in the database |
| What is public can only mention what is public: types, exceptions, and functions in a contract | A caller has to be able to read, catch and check it |
| A class and its file have the same name, and directories are named like variables. Two names cannot differ only in upper and lower case | They become names in the language, and macOS does not tell such files apart |
| Two files with the same full name, from two source directories or from source and test, are an error | A name means one thing |
| A single file without a module file, as in `levain run first.lev`, can have several classes | It has no other files to put them into |
| A module file below the source of another module is an error | A file belongs to one module |

Files have no order, so a constant can use those of all other files. One that needs itself is an error. In a file
it can still only use those before it.

**Moving a file changes its name.** Inside a module that is a change of imports. If the file has
something public, it is a change for all who use the module, as if a function got another name.

`import`, `as` and `public` become keywords. Names with a dot are parsed today, but not supported.

A module with a class that has `static const int32 main (const String[] arguments)` is a program, and it can have only one. A module
without one is only used by others.

### Tests

What is below `test` is part of the module, but not of what others get:

- **Tests can use everything in the module**, also what is private.
- The source cannot use anything from the tests. Neither can another module.
- Tests are not in the interface, in a program or in a library.
- `test_dependencies` in the module file are modules that only the tests can use.

```
import bank:Account

class AccountTest
{
    @test
    static void withdrawLeavesTheRest ()
    {
        Account mine = Account (id: 1, balance: 100)
        mine.withdraw (30)
        check (mine.balance == 70)
    }
}
```

`levain test` runs each function with `@test`. Unless it says so, a test fails if it ends with an error or an exception. The
next one runs all the same. `check (c)` is an error if `c` is false; the prover treats it as any other
check, and tells when a test is proved and could never fail. `@test (errors: true)` is for a test that
has to end with an error, such as a call that breaks a `requires`.

**Decided:** `throws: TooLittleException`, `limit: 10s` and `skip: "the reason"` stand there too. `levain test` runs several
tests at once, has `--only` and writes `--report` for other tools. A failed `check` of a comparison writes both
values, so there is no list of functions such as `assertEquals`. Setup is a call of a function, and there is no
mocking: a class with the same interface does that, once there are interfaces.

**Decided:** `--coverage` lists the exact places that no test reaches, since AI has to know what is not tested, and
marks what is proved. `--covers` tells which tests reach a place. The program writes down each place when it comes
there for the first time, so a crash loses nothing. Only such builds do that. Once there is a database, `levain
query` can answer the same without running anything again.

- Each test runs in a process of its own, so a crash does not stop the others, and singletons start anew.
- A `check` runs even if it is proved, since what it calls can print. It is there for all code.
- What a test prints is only shown if it fails. Nothing else can call a test.
- What is not proved in a test is not listed and does not matter for `--strict`: tests run anyway.
- `levain check` includes the tests; `run` and `build` do not. What only a test changes still has to be
  `const`, or the two would not agree on what is right. A module without its test directories can be built.
- A single file can have tests too. In a module they are only below its test directories.

### What is public

**Each class, field and function says for itself whether it is `public`.** What does not say so can be
used in all files of its module, and nowhere else. There is no other list of what a module exports.

```
public class Vault
{
    const uint64 id
    int64 coins

    public const uint64 getId () const
    {
        return this.id
    }

    public static Vault open (const uint64 id)
        ensures result.getId () == id and result.total () == 0
    {
        return Vault (id: id, coins: 0)
    }

    public const int64 total () const
    {
        return this.coins
    }

    public void put (const int64 amount)
        requires amount > 0
        ensures  this.total () == old (this.total ()) + amount
    {
        this.coins += amount
    }
}
```

- Another module can keep, copy and pass a `Vault`, and call the public functions.
- It can change a public field, unless that is `const`. But what is public uses getters and setters, see [syntax.md](syntax.md).
- It can only make a `Vault` with `Vault.open`, since `Vault (id: 1, coins: 0)` names fields that are
  not public. A class of which all fields are public can be made anywhere.
- A public contract cannot name `coins`, so it speaks through functions such as `total`. Inside the
  module the prover knows the fact that `total ()` is `this.coins`, and needs it to prove `put`. Others
  only know that `total ()` has the same result as long as the vault does not change.
- All of this holds in a single file too, so that it stays right when the file moves into a module.
- Something public in a class that is not public is an error, since nobody could reach it. The exception is a
  class with `virtual` functions: a public class can inherit from it, and then has its public functions.
- A public class without anything public in it can still be kept, passed and given back.

### Annotations

**An annotation has a file of its own**, like a class: `Json.lev` has `@Json`. It is found, imported and
made `public` in the same way.

An annotation is exported if it is public itself and stands on something that is exported. A private one
on a public class is no mistake: it is left out, since others can use the class without it.

- An exported annotation is a part of the interface, so a change of it checks the modules again that use
  it. It is not a part of the hash in the symbol of a function, since it changes neither contract nor
  size.
- **Annotations are read when compiling, never when the program runs.** Java has levels for this: kept
  in the source, in the class file, or at run time. Here `public` already says who sees one, the
  database has all of them, and there is no reflection. Code that needs one at run time gets a constant
  from it.
- **An annotation says where it can stand**: on classes, fields, functions, parameters, loops or blocks.
  Anywhere else it is an error.
- Those of the language, such as `@test`, are not exported. What matters to a caller is a fact in the
  interface.

How a program declares and reads its own annotations is in [syntax.md](syntax.md).

## 2. The interface

### What is in it

The compiler never looks into the body of a function when another one calls it. It finds out these facts
once, and callers ask for them. `src/facts.cpp` does that within a program, and `levain facts` shows them.
Modules will write them down:

| Fact | Who uses it |
|---|---|
| Parameters, result, contracts | everyone |
| Exceptions that it can throw | `throws only`, `catch` |
| Whether it allocates | `never allocates`, and which proved contracts stay |
| Whether it prints | contracts, and the order of effects |
| What it changes of each parameter that is not `const`: which fields, and whether the length of an array | the prover |
| Whether its result depends on more than its arguments, such as `Memory.used ()` | the prover |
| Whether it may run forever (`while`, recursion) | which proved contracts stay |
| Whether a check in it, or in what it calls, is not proved | `never errors` |
| Which texts and arrays it counts, and for what it gets or frees memory | what a task can be given ([threads.md](threads.md)) |
| What its result refers to: nothing, a literal, a part of the object or of a parameter, or what one of these refers to | the check that nothing outlives its context |
| What it can have changed when it throws an exception | the prover, after a `catch` |

These facts are inside a module too, so that a function is proved the same way whether it calls its own
module or another one.

The compiler also works out facts that nobody wrote:

| Fact | Example |
|---|---|
| About the result | never `null`, one of the parameters, greater than 0 |
| About what changes | only `account.balance`, so `account.id` is the same after a call |

One is implemented: what a function returns, if it does nothing else and only looks at fields, constants and
comparisons. Nothing in that can end with an error, and a function with `requires` is left out, so it holds wherever the
function is called. `levain facts` shows it.

They are proved like a written contract, and left out when that does not work. One that names something
private stays inside the module. They say what a function does, not what it should do, so `ensures`
stays necessary. A written contract also keeps a change of the body from breaking proofs elsewhere, and
the compiler can propose which facts of a public function to write down.

Nothing else can refer to what a function was given, since only a result can do that (section 3 of
[syntax.md](syntax.md)).

For a class it is whether it can be copied, and its public fields with their types and positions, its size and
alignment, and whether it holds pointers or arrays. The compiler of another module needs the numbers to store
an object. Its base class and its interfaces are there if they are public. Otherwise only the public functions
that it inherits are there, as its own. For a constant it is its value.

The interface of a module is all of this for what is public. It has a **hash**, which covers all of the
above and the hashes of the interfaces that it mentions. It leaves out comments, line numbers and names
of private functions.

### Proving `requires` for each call

This is done. Before, a `requires` was removed when *every call in the program* was proved to keep it. A module cannot
know every call.

Now each call decides for itself. A function with a `requires` has two entries in C++: one that
checks and goes on to the other, and one that does not check. A call uses the second one only if all
that is required is proved there, **and** nobody can notice that it is not evaluated: it allocates
nothing and always ends. [syntax.md](syntax.md) has the whole rule in section 8.

This is also better without modules. One call that is not proved does not cost all others their proof,
and the message stands at the call that is the problem. `never errors` is only about the function itself: whoever calls
it without keeping what it requires is the one that gets the error.

## 3. Dependencies

A dependency is another module, from one of three places:

```toml
[dependencies]
money = { path = "../money" }
table = { git = "https://example.com/table", commit = "5a867fa7...", hash = "sha256:..." }

# 2.4 changed how rates are rounded, so stay here until that is checked
rates = { library = "vendor/rates-docker.so", hash = "sha256:..." }
```

A repository with several modules has several module files, which name each other with `path`.

The module file is TOML. It has comments, so a file can say why a version is the one it is, and text is
always in quotes, so nothing is guessed. [toml++](https://github.com/marzer/tomlplusplus) reads it:
C++17 and only headers.

- **Exact versions only.** A commit and a hash of the content, and no ranges. A build next year is the
  build of today, and there is no solver to understand.
- **One version of a module in a program.** If two modules want different ones of a third, that is an
  error which names both. Two versions would mean two types with the same name.
- **No scripts run during a build.** So adding a module cannot do anything to the machine that builds
  it. Levain code can run in the compiler, for example to make the tables of a parser from annotations,
  as CookCC does. But it only turns source into constants: it has no files, no network and no clock, and
  it gives the same result each time. It writes no source, so a reviewer finds everything in the files.
  Its results are kept in the database, by the hash of what they were made from.
- **`levain add` and `levain update` change the file.** A build never does, and never uses the network
  when everything is there.
- Only what a module names itself can be used in it, not what its dependencies use. If a public function
  of `bank` takes a type of `money`, whoever calls it has to depend on `money` too.

- **The hash is over the paths, sizes and texts of all files**, sorted by path. The commit alone would not be
  enough, since Git still uses SHA-1. The files come as they are in the repository. A checkout could change them, and could run
  filters. Links and submodules are left out, since they could lead anywhere, and so is
  each `.DS_Store`, which macOS writes by itself.
- **`path` next to `git` is a directory of the repository**, for one with several modules. A module from Git can
  only name others with `path` that are in the same repository.
- **They are kept in `build/modules` of the module that is built**, and each build checks the hash again. A place
  for all modules of a user would save space, but then deleting `build` would not be enough to start again.

There is no central place for modules. Git is enough until there are many.

## 4. Building

```
levain check               # the module that this directory is in, and what it depends on
levain build               # an executable, or a library with --library
levain run
levain test
levain query ...           # section 5
```

A single file still works without a module file, as today: `levain run first.lev`. A file of a module does
not, since its imports only make sense with the rest.

Modules are built after those that they depend on, and at the same time where neither needs the other.
Inside a module:

1. **Parse** each file.
2. **Check** the module as a whole, against the interfaces of its dependencies: names, types, and the
   facts that need no proof, such as exceptions and what allocates.
3. **Prove** it, function by function, each after those that it calls, and several at once where neither
   calls the other. Only what is proved by then can be used. Functions that call each other in a circle
   know only the written contracts of each other. At the end come the limits that depend on all of it,
   such as `never errors`.
4. **Write its interface.**
5. **Compile** the C++ of each few files, several at once.

| Step | Is done again when this changed |
|---|---|
| Parse | the file |
| Check | a file of the module, the interface of a dependency, the compiler |
| Prove the functions of a class | their questions to Z3, or the version of Z3 |
| Compile a few files | their C++, the runtime, the C++ compiler or its options |

So a change in one file checks its module again, which is fast, but proves and compiles only what is
different afterwards. If the interface is the same, no other module is touched at all.

The time of a file is never used, only hashes. Git changes times without changing files.

**Proofs are kept by the text of the question.** The key is a hash of exactly what Z3 is asked, with its version.
If the rest of the build forgets a dependency by mistake, the question is another one, so an old proof cannot
be used wrongly. All functions of a class are asked about together, and the text does not depend on other
classes: names are numbered in each function, and only the types that it uses are declared. Then Z3 starts again
from nothing, so an answer does not depend on what was asked before. Each answer has a hash together with its
question, so a damaged one is asked again.

The first plan was to start again for each function. That takes Z3 longer than most functions do, and
hardly gets faster when several run at once. Measured with 400 files and 52,000 lines, 6000 functions and 17,572
checks:

| | Everything | Nothing or one class changed |
|---|---|---|
| All in one question, nothing kept | 1.14 s | 1.14 s |
| A question for each function | 1.74 s | 0.21 s |
| A question for each class | 0.46 s | 0.17 s |

Without proofs it takes 0.12 seconds.

**The limit for a proof is a number of steps**, 3 million, so a slow computer proves the same as a fast one.
That is about 2 seconds. In all tests, what can be proved took less than half a million. There is also a limit of
a minute, for steps that take long. If it could be the reason that Z3 gives up, the answer is not kept.

**`--release` stays one C++ file** for the whole program, as today, so that functions of different
modules can still be inlined.

**`--debug` compiles groups of files.** The first plan was an object for each file, but starting the C++
compiler takes as long as some thousand lines. Measured with a module of 400 files and 46,000 lines, with the
check but without proofs:

| | From nothing | After a change in one file |
|---|---|---|
| One C++ file for everything | 0.96 s | 0.96 s |
| An object for each file | 3.4 s | 0.3 s |
| Groups | 0.75 s | 0.35 s |

- **The compiler says what an object depends on.** `levain` asks it for the steps that it would run, and for
  the runtime after the preprocessor. So options in files, scripts around the compiler and changed system
  headers count too, and there is no list to keep. That takes 0.06 seconds in each build. If the compiler does
  not answer, the program is compiled as one file.
- A group is about 16 files that follow each other. Only the hash of a file's name decides whether a
  group ends there, so a change never moves a file to another group.
- The C++ of a group has only the declarations that it needs, and no numbers that go through the whole
  program. So it stays the same when something else changes.
- The runtime is compiled once, as a precompiled header. Without it each group would take twice as long.
- Objects are in `build/objects`, with a hash in their names. Two builds at once do not disturb each other.

### Configurations

A module can be built in several ways: for a container, for Windows, for a small device, for a cluster. Each way is a
**configuration**, a section in the module file:

```toml
name = "bank"
version = "0.3.0"
source = ["src"]                     # in every build

[config.docker]
platform = "linux-x86_64"
source = ["linux"]                   # added to the ones above

[config.windows]
platform = "windows-x86_64"
source = ["windows"]

[config.embedded]
platform = "none-arm32"
source = ["small"]
settings = { pageSize = 256 }

[config.mpp]
platform = "linux-x86_64"
source = ["linux", "cluster"]
settings = { nodes = 64 }
```

`levain build --config docker` builds one of them.

- **There is one module file.** Name, version and dependencies are written once, so they cannot drift apart.
- **What differs a lot is in files of its own.** `linux/os/Files.lev` and `windows/os/Files.lev` are both
  `bank:os/Files`, and each configuration has exactly one of them. Whoever imports it does not know which.
- **What differs a little is a setting**, a constant with a type. `if const` of [syntax.md](syntax.md) asks for it, and
  for the platform.
- **What is public is the same in all configurations**, with its contracts. Otherwise a program that uses the module
  could be right in one build and wrong in another. Facts and sizes can differ, so each configuration has an
  interface with a hash of its own.
- **Each configuration is checked and proved for itself.** `levain check --config all` does all of them, so a mistake in
  the files for Windows is found on Linux.
- **A dependency is built in its configuration with the same name**, or else in the one named `default`. If it has
  configurations but neither of these, that is an error. A module without configurations is the same everywhere.
- A program contains a module in one configuration only, as with versions.
- Without `--config`, it is the one named `default`. If there are only others, the command needs the name of one.

A configuration chooses what is built. That a program runs on Windows, or without exceptions and a heap, is the work
of the runtime and comes separately.

**Not decided: sharing configurations between module files.** TOML has no `include`, and one module does not need it:
its sections are short, and what gets long is in the source directories. The need could arise if many modules have the
same configurations, whose copies would drift apart, or if a setting belongs to one computer and not to the module.
These are possible answers then, and not a plan:

| Possible answer | For it | Against it |
|---|---|---|
| A file that only defines configurations, named by each module: `configurations = "../configurations.toml"` | Each module still says where its configurations come from | One more file to read |
| A file for several modules together, which has what they share | Nothing to repeat in the modules | A module cannot be understood or built without the file above it |
| A general `include = [...]`, which Levain would add to TOML | Works for everything | A reader has to find out which file wins. Other tools for TOML do not know it |
| Settings on the command line, or in a file that is not committed | Right for what belongs to one computer | A build depends on something that the module does not show |
| A tool, or AI, writes the sections into each module file | Nothing new in Levain | The copies are still there, and something has to check that they are the same |

Whichever it is, a value that is set twice should be an error, so that nobody has to know which one wins. All of them
can be added later without a change to the module files that exist by then.

### How much this saves

Little today: the largest proof in `tests/` takes 0.03 seconds and compiling its C++ 0.2 seconds. So the
C++ comes first, and keeping proofs pays off only in larger programs. The steps at the end are in that
order.

## 5. The database

`build/levain.db`, filled by every check and every question. A build only keeps its proofs there, since it does
not read the tests. It is only a cache: deleting it loses time and nothing else, and it is never committed.

| Table | What it has |
|---|---|
| modules, dependencies | name, version, module file, and what they use |
| files | module, path, whether it is a test |
| symbols | name, kind, file, line, whether it is public, comment, declaration with its contract, and the facts of section 2 |
| uses | who calls, reads, changes, sets, makes, throws, catches or names what, and on which line |
| exceptions | which exceptions a function can throw, and the way they take |
| switches, cases | each `switch` over an enum: which enum, on which line, its cases, and its `default` |
| unproved | each check that is not proved, with the example |

It also has the proofs, by the hash of the question. A later step adds the constants, by the hash of the code and
values that they were computed from. These do not belong to a file, and stay when everything else is replaced.

**Decided: it has whatever is useful to an AI, as long as that is no burden**: it does not make a check slow, and
nobody has to keep it up to date by hand. Most useful is what a search in the text cannot find: who uses what, also
through others, facts, and what is proved. Comments and contracts are in it too, so that one answer is enough. The
next candidates are which tests reach each function, whether each call is proved to keep what is required, and what
each function reads and changes.

### Keeping it up to date

**When anything changed, everything is checked and entered again**, in one transaction. So nobody sees half of a
program, and nothing old is left behind: no old fact can justify another one. A hash of all sources, module
files and the compiler tells whether anything changed. If the sources have a mistake, the old entries stay, so that
`levain query` still answers, and says that they are old.

This was meant to happen for each file alone. But the compiler reads the whole program each time anyway, and
entering is the smallest part of it: for 400 files with 52,000 lines, a question took 0.13 seconds after a change
without proofs, 0.01 of them for the database, and 0.03 seconds without a change.

**When an enum gets a new value, every `switch` over it is listed**, in all files and modules of the program,
also if it has a `default`. The compiler cannot know why a `switch` is there, and whether its `default` is
right for the new value. So each one has to be looked at, by the AI or by a person. The list says for each
what happens with the new value now:

```
bank:Color has the new value YELLOW. Look at each 'switch' over it:
src/Light.lev:17: bank:Light.next
    YELLOW goes to 'default' in line 23
src/Report.lev:42: bank:Report.show
    YELLOW has no case, so nothing happens
```

These are notes and no errors, since `switch` has no rules of its own in [syntax.md](syntax.md). They come
once, from the check that sees the change. `levain query switches bank:Color` gives the list at any time. A
value that is removed or gets another name needs no list, since each use of it is an error.

**The size is no problem.** A test had made-up data for a program of a million lines, with 5 million uses of
names and 5000 switches. The database had 212 MB, and the switches were less than 1 MB of it. The switches
of one enum were found in less than a millisecond. For this, each full name is stored once, and the other tables
have its number.

SQLite fits: one file, safe when two builds run at once, and it answers questions such as "who calls
this, also through others" with little code of our own. It is the first dependency that is not header-only.

`levain query` brings the database up to date and then answers. This is what an AI uses in place of
documentation, and in place of reading files:

```
levain query show bank:Account.withdraw      # signature, contract, comment and facts, without the body
levain query module bank                     # all of that for what is public
levain query callers bank:Account.withdraw
levain query exceptions bank:Main.main           # each exception and the way it takes
levain query unproved
levain query catches                         # each catch that hides an error or an exception
levain query switches bank:Color             # each switch over an enum, and what it does with each value
levain query impact bank:Account.withdraw    # what a change of its contract touches
```

The answer is text, or JSON with `--json`. So there is no documentation tool: comments and contracts are
in the source, and `query` shows them.

## 6. Libraries

`levain build --library` makes a compiled library of a module: a `.so`, a `.dylib` or a `.dll`, one for each
configuration.

```
rates-docker.so
rates-windows.dll
```

**A library describes itself.** All that others need to know is inside that one file, so nothing has to be shipped,
found or kept up to date next to it, and nobody writes a module that only stands for the library:

| Stored in it | For |
|---|---|
| Name and version of the module, and what it depends on | finding out what it is |
| Its configuration: name, platform and settings | an error if it does not fit the program |
| Versions of the compiler and the runtime | the same |
| Its interface (section 2) as text: what is public, with contracts and facts | checking and proving a program that uses it |

- **It is data in a section of its own**, `levain`, that is a part of what is loaded. Tools that remove symbols keep it.
- **Levain reads the file and never runs it.** So a program for Windows can be checked on Linux, and looking into a
  library does nothing.
- **Exactly the public functions and constants are exported.** All other symbols are hidden.
- `levain query module rates-docker.so` prints what is inside.
- What the linker of Windows needs besides a `.dll` is made from it when the program is built.
- On a small device each byte counts. `--separate-interface` writes the description to a file next to the library
  instead. Both have the same hash, so they cannot be mixed up.

When tried on macOS, the description was still there after `strip`, and only the public function was exported. ELF and
the format of Windows have sections too, but were not tried.

By default a dependency is built from source and linked into the program. Compiled libraries are for
those who do not give their source away, and for those who share one library between programs.

### A program and a library that do not fit

A proof in the program relies on the contract that the library had when the program was built. If the
library is replaced by one with another contract, the proof is wrong and nobody sees it.

So **the hash of a function is part of its symbol**: `rates.Exchange.convert$8f31c2...`. It covers its
interface, the layout of its types and the version of the runtime. With another hash there is no such
symbol, and the program does not start. When tried on macOS, it stopped before `main` with "Symbol not
found". Linux needs the linker option `-z now` for the same.

**Each public constant has such a symbol too**, with a hash of its value, since the program has the value built
in. Each program that uses the constant refers to it.

A library with a corrected body has the same hashes, so it can replace the old one without building the
program again. Levain also compares the hashes when it builds, where it can say which function changed.

### The border of a library

Inside a program, modules call each other as C++. A library is different, because it can come from
another compiler. Three things went wrong or would:

| Problem | What to do |
|---|---|
| The current context is a variable of the runtime. A library that hides its symbols had its own, which was empty | The context is passed as an argument |
| C++ passes a struct in other registers than bytes of the same size, so one with hidden fields would arrive wrong | Structs are passed by their address |
| Exceptions and errors are C++ exceptions, which need the same C++ library on both sides | The library catches them and returns which one it was; the caller throws it again |

So the border is plain C, and small pieces of generated C++ on both sides hide it. A program built with
GCC can then use a library built with Clang.

- **A library always checks its `requires`.** It has only the first entry of section 2, since it cannot
  know who calls.
- **Calls also go back into the program.** If a GUI library gets a `MyButton` as its `Widget`, it calls the
  `draw` of the program. So an object of a class with `virtual` functions brings a table with it: its size,
  how to copy it, and its virtual functions, all in C. The rules above hold in this direction
  too: the context is passed, and exceptions are returned and thrown again on the other side. The table has no
  names, so the library learns nothing about `MyButton`.
- **A library is never unloaded.** The checker lets text from literals live forever, and that text is in
  the library.

## 7. Libraries without source

A company sells a library and does not show how it works. The user gets the library of section 6, with its interface
inside.

### What the user sees

Everything that is needed to use it and to prove something with it, and nothing else:

| In the interface | Not in the interface |
|---|---|
| Public functions, types and constants, with comments and full names | Bodies, and everything private |
| Contracts | Classes that are not public, and names and types of fields that are not |
| Facts of section 2, such as "allocates" | The way an exception takes through private functions |
| Size and alignment of public classes, and positions of public fields | Files with nothing public, lines, what is not proved |

`levain query module rates` works as for any module. For the company, `levain build --library
--show-interface` prints exactly what leaves the house.

**The compiled code must not tell more either.** Today it does: a debug build contains the name of the
file and the text of each `requires`, also of private functions, for the messages of errors. For a
library, an error inside names the public function that was called and a number:

```
rates: error 4127 in rates:Exchange.convert; ask the maker of the library
```

The company keeps a file that says which line 4127 is. The symbols of private functions are removed.

This protects the source, not the idea: machine code can still be studied, as with C++.

### Whom to trust

The user cannot prove a library again. So the question is what happens when its interface is wrong, by
mistake, or because of a bug in the compiler that built it.

- **A debug build does not trust the library.** It checks each `ensures` after a call, with the values of
  `old` from before it. It leaves out one that allocates or may not end, since that could stop a program that
  is right. That includes keeping the value of `old`, which can be a whole array. It also checks the facts
  that the compiler found by itself, such as a result that is never `null`, as far as they can be seen from
  outside. `levain query` lists what is not checked. The contract is public, so the caller can evaluate it. A
  wrong promise is an error at the call, which names the library.
- **A release build trusts it**, and has none of these checks. If a promise is wrong there, a check that
  was removed because of it is missing, and the program can go on with a wrong value or read wrong
  memory.
- It is the build of the program that counts, not that of the library. There is no setting for it.
- Both builds accept the same programs and prove the same. `never errors` can rely on a library that
  promises it; an error in a debug build then means that the library broke its promise.

This is an exception to two rules, and only shows when a library breaks a promise: a program then may
not do the same in debug and release builds, and not the same with and without proofs. `CLAUDE.md` and
the README have to say so when this is built. Everything that is proved with the help of such a library
is only as right as the library, and `levain query` says for a proof which libraries it relies on.

What stays the same in both builds:

- The library checks its own `requires`, since that is about the caller.
- An exception that the interface does not mention becomes an error at the border.

Some facts cannot be checked from the outside: whether a function keeps an array that it was given,
whether it always returns, or whether the same arguments give the same result. There the user relies on
the maker in any case. And **none of this is protection against a library that means harm**: it runs in
the same process and can do anything. The hash in the module file only makes sure that it is the library
that was chosen.

### What a company has to know

- **A new private field usually changes the size of a class**, and so its hash. Users have to build
  again. A company that wants to avoid this keeps a number in the public type and the data elsewhere.
- **Generics need their source**, because they are compiled for each type. When generics exist, a
  library without source either lists the types that it was built for, or shows the source of that one
  function. Anything else is an error when the library is built.
- **Directories with something public are seen by customers**, and moving such a file breaks their code.
  So what is public should stand in few files that stay where they are.
- **A better contract is a new hash**, even when old callers would be fine with it. Deciding that a
  contract is only weaker or stronger is a question for Z3, and can come later.
- **One library for each configuration**, and so for each platform. A program with several configurations names one for
  each.
- **The library also has functions that copy** each public class with private arrays or
  text. The user cannot see those fields, so only the library can do it. The compiler makes them.

## 8. Libraries in C

[unsafe.md](unsafe.md) has the design, with `@unsafe` in place of `@unproven`.

A function in C has no contract and no facts, so a person writes
both, and the compiler believes them. That is `@unsafe` with a reason, in a module of its own, so that
a reviewer finds all of it in one place. The border of section 6 is already plain C.

## What could go wrong

| Risk | What guards against it |
|---|---|
| A fact is missing from the interface, and a proof is wrong after a change elsewhere | The prover gets facts and never the body of another function, so a missing one is noticed when the compiler is built. The tests change programs step by step, and compare each build with one from nothing |
| An old result is used | Everything is found by the hash of what it depends on |
| Inferred facts make interfaces unstable: a body that now allocates touches all callers | Right, since callers can depend on it. `query impact` shows it before, and `never allocates` keeps it from happening |
| A large module is checked as a whole after each change | Checking is the fast part; proofs are kept for each class, and C++ for a few files. If it is still slow, the module is too large |

## Steps

Each is a pull request with its tests, and useful alone.

1. **`requires` for each call** (done), with two entries. It needs no modules, and the proofs get better.
2. **Facts in place of bodies** (done). The prover asks the facts of a function. More is proved, since it knows
   which fields stay the same, and `levain facts` shows them.
3. **Modules** (done): the module file, several source directories, `import` and `public`, dependencies with
   `path`, names in C++, errors that name the right file.
4. **Tests** (done): the test directories, `@test` and `levain test`.
5. **Incremental builds** (done): hashes, and an object for each few files in debug builds.
6. **The database and `levain query`** (done).
7. **Kept proofs** (done): a question for each class, and steps in place of seconds.
8. **Dependencies from Git** (done).
9. **Libraries**: the border in C, the hashes, and the description inside.
10. **Libraries without source**: the checks at the border, errors with numbers.

**Configurations** come after step 3. Their settings need `if const`, which is a later step of
[syntax.md](syntax.md).

Generics come after step 3, or later. They need modules to be useful, and modules do not need them.
`CLAUDE.md` has them the other way round.

## Decisions

Made:

- **A module is what its module file says**, and not a file or a directory. The module file names the
  directories with source and those with tests.
- **Tests see everything in their module**, also what is private, since they are the tests of that
  module.
- **The directory is part of the name**, as in `bank:transfer/Limits`.
- **A file is one class, annotation, enum or `interface`**, and nothing is inside another one.
- **Every function is in a class.**
- **The database is SQLite.**
- **The module file is TOML**, named `module.toml`.
- **Debug builds check the promises of a library without source, release builds trust them.**
- **Hiding is only for the public interface.** Inside a module every file sees everything, since AI
  writes it all.
- **Each class, field and function says for itself whether it is `public`.**
- **A module has one module file, with a section for each configuration.** What is public is the same in all.
- **A compiled library is one file that describes itself**, with its interface and its configuration.
