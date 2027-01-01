# Levain Programming Language

Levain is a programming language for code that AI writes. Its initial goal is to compete with Rust, C and C++
for system programming.

1. **The spec says what the code has to do.** A person writes it, or AI derives it from another spec. Much of it
   becomes contracts in the code, such as `requires` and `ensures` below.
2. **AI writes the code**, and much of that needs no help from people.
3. **The compiler checks the code against its contracts.** It proves as much as it can, and the program checks the
   rest while it runs.
4. **People review what matters most**: the contracts, the key decisions and the important algorithms, and not every
   line.

The syntax is mainly borrowed from C++ and Java, and some of it from Rust. Features that only save
typing, such as overloading, are left out, since AI does not need them.
[The ideas behind Levain](https://coconut2015.github.io/levain/getting-started/ideas.html) explains the rest.

[Documentation](https://coconut2015.github.io/levain/)

```
/// Moves money between two accounts.
static void transfer (Account from, Account to, const uint64 amount)
    requires from.id != to.id
    requires amount <= from.balance
    requires amount <= MAX_BALANCE - to.balance
    ensures  from.balance == old (from.balance) - amount
    ensures  to.balance == old (to.balance) + amount
{
    from.balance -= amount
    to.balance += amount
}
```

## For AI

**Start with [skills/levain/SKILL.md](skills/levain/SKILL.md)**, and then read
[what is different from C++, Java and Rust](skills/levain/guide/mistakes.md). The
[other pages](skills/levain/guide/overview.md) are short and have one topic each. None of them needs a compiler, and the tests run every
program in them.

An agent that reads skills gets all of it with a copy of the directory `skills/levain`. For Claude Code, that is
`.claude/skills/levain` in a project.

## Status

Levain is at its beginning. Small programs work: `levain` checks them, proves what it can with the
solver Z3, writes C++ and compiles that. [tests/prove/sort.lev](tests/prove/sort.lev) is a sorting
function that is proved completely, so it runs without a single check.

- **Contracts**: `requires`, `ensures`, `invariant`, `never errors` and more
- **Types** without implicit conversions or silent overflow, where only a `T?` can be `null`
- **Exceptions** that the compiler tracks, and limits such as `throws only`
- **Tasks** that run at the same time, without data races
- **Memory** that is freed as soon as nothing refers to it, in contexts, with
  [CookMem](https://github.com/coconut2015/cookmem) built in

A standard library does not exist yet. The documentation has the
[full list](https://coconut2015.github.io/levain/reference/status.html).

## Using it

```sh
levain check bank.lev           # look for mistakes, and list what is not proved
levain run bank.lev             # build and run
levain build bank.lev -o bank   # make an executable
levain run                      # the module that this directory is in
```

| | `--debug` (default) | `--release` |
|---|---|---|
| **`--no-proof`** | trying something out | measuring it |
| **`--proof`** (default) | everyday work | what you ship |

A program does the same in all four. A proof only removes checks that can never fail.

Programs are compiled with GCC or Clang, and the proofs need [Z3](https://github.com/Z3Prover/z3).

## Building

This needs CMake 3.20+, a C++17 compiler, Java 8+ and:

- [cookcc-cpp](https://github.com/coconut2015/cookcc-cpp), installed, which generates the lexer and
  the parser from `src/grammar.hpp`
- a jar of [CookCC](https://github.com/coconut2015/cookcc) 1.0, such as `tool/cookcc-latest.jar` in
  its repository

[toml++](https://github.com/marzer/tomlplusplus) 3.4.0 reads module files. It has the MIT license and is in
`third_party/`, next to [SQLite](https://sqlite.org) 3.55.0, which is in the public domain. CMake downloads
CookMem. `-DCOOKMEM_DIR=<checkout>` uses a local copy instead. `levain` keeps the headers that its programs need
next to itself, in `include/levain`.

```sh
cmake -S . -B build -DCMAKE_PREFIX_PATH=<cookcc-cpp> -DCOOKCC_JAR=<jar>
cmake --build build
ctest --test-dir build
./build/levain run tests/run/bank.lev
cmake --install build --prefix <dir>
```

The tests give the `.lev` files in `tests/` to `levain` and compare what comes out with the `.expected`
file next to each; [tests/CMakeLists.txt](tests/CMakeLists.txt) says what each directory is for. Every
program runs twice, without proofs and with them. After a deliberate change,
`LEVAIN_UPDATE_GOLDEN=1 ctest --test-dir build` rewrites the files; review the diff.

The documentation is in `docs_src/` and is built with Sphinx:

```sh
pip install -r docs_src/requirements.txt
sphinx-build -W --keep-going -b html docs_src build/docs
```

## License

[Apache License 2.0](LICENSE)
