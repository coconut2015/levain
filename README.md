# Levain

A programming language for code written by AI and reviewed by people.

A person states what must be true, the AI writes the code and its proof, and the compiler checks
both.

```
/// Moves money between two accounts.
fn transfer(from: mut Account, to: mut Account, amount: u64)
  requires from.id != to.id
  requires amount <= from.balance
  requires amount <= MAX_BALANCE - to.balance
  ensures  from.balance == old(from.balance) - amount
  ensures  to.balance   == old(to.balance) + amount
{
  from.balance -= amount
  to.balance += amount
}
```

## Status

Levain is young, but small programs work: `levain` checks them, writes C++ and compiles that. This is
[tests/run/find_max.lev](tests/run/find_max.lev), with its contract:

```
fn find_max(values: [i64]) -> i64
  requires values.length > 0
  ensures  result in values
  ensures  forall v in values: v <= result
```

**Contracts are not proved yet.** They are checked while the program runs, and one that does not hold
stops it with a fault. The prover, which will make most of these checks unnecessary, comes later.

What works:

- **Types** without implicit conversions. Overflow, a bad index and a number that does not fit are
  faults, never silent.
- **No null.** `User?` may be missing, and has to be compared with `none` before it is used.
- **Contracts**: `requires`, `ensures`, `invariant`, `old`, `forall` and `exists`.
- **Errors** are structs marked `@error`, raised with `fail`. The compiler finds which ones a function
  can raise, and `fails only` and `never fails` limit them.
- **Memory** has [CookMem](https://github.com/coconut2015/cookmem) built in. An `@context` block
  releases everything it allocated at its end, all at once, and can have a limit. `promote` copies a
  value out. A value that would outlive its memory is an error. `append` grows a slice, in place when
  the memory after it is free, and `memory_used` tells the size of the current context.
- **No aliases of what can change**: a slice that can change belongs to one variable, and `copy` makes
  another one.

What is parsed but not supported yet: lambdas, `use`, `@asm`, `@parallel`, `@simd`, `@when`, `@config`
and annotations of libraries. Generics, modules, interfaces and tasks do not exist yet. Going over the
limit of a context is a fault for now, and will be an error that can be caught.

The style rules are part of the grammar. Two statements on one line, or an assignment inside a
condition, are syntax errors.

## Using it

```sh
levain check bank.lev           # look for mistakes
levain run bank.lev             # build and run
levain build bank.lev -o bank   # make an executable
levain emit bank.lev            # print the C++
levain parse bank.lev           # print the syntax tree
```

Programs are compiled with the C++ compiler that built `levain`, or the one in the environment variable
`CXX`. It has to be GCC or Clang.

## Building

This needs CMake 3.20+, a C++17 compiler, Java 8+ and:

- [cookcc-cpp](https://github.com/coconut2015/cookcc-cpp), installed, which generates the lexer and
  the parser from `src/grammar.hpp`
- a jar of [CookCC](https://github.com/coconut2015/cookcc) 1.0, such as `tool/cookcc-latest.jar` in
  its repository

CMake downloads CookMem. `-DCOOKMEM_DIR=<checkout>` uses a local copy instead. `levain` keeps the
headers that its programs need next to itself, in `include/levain`.

```sh
cmake -S . -B build -DCMAKE_PREFIX_PATH=<cookcc-cpp> -DCOOKCC_JAR=<jar>
cmake --build build
ctest --test-dir build
./build/levain run tests/run/bank.lev
cmake --install build --prefix <dir>
```

The tests give the `.lev` files in `tests/` to `levain` and compare what comes out with the `.expected`
file next to each: syntax trees in `accept`, syntax errors in `reject`, mistakes in `wrong`, and the
output of programs in `run`. After a deliberate change, `LEVAIN_UPDATE_GOLDEN=1 ctest --test-dir build`
rewrites those files; review the diff.

## License

[Apache License 2.0](LICENSE)
