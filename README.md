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

Levain is at its very beginning. So far there is a parser for a first part of the language, which
prints the syntax tree of a file. Nothing is type-checked, proved or compiled yet.

It covers functions, structs, contracts, annotations, `let`, `use`, `if`, `for`, `while`,
`try`/`catch`/`finally`, lambdas, quantifiers and `@asm` blocks. It does not cover generics,
specialization, interfaces, modules, stored closures and the declaration of annotations.

The style rules are part of the grammar. Two statements on one line, or an assignment inside a
condition, are syntax errors:

```
block_on_one_line.lev:4:5: error: unexpected 'b', expecting a new line; each statement goes on its own line
```

## Building

This needs CMake 3.20+, a C++17 compiler, Java 8+ and:

- [cookcc-cpp](https://github.com/coconut2015/cookcc-cpp), installed, which generates the lexer and
  the parser from `src/grammar.hpp`
- a jar of [CookCC](https://github.com/coconut2015/cookcc) 1.0, such as `tool/cookcc-latest.jar` in
  its repository

[CookMem](https://github.com/coconut2015/cookmem), which holds the syntax tree, is downloaded by
CMake. `-DCOOKMEM_DIR=<checkout>` uses a local copy instead.

```sh
cmake -S . -B build -DCMAKE_PREFIX_PATH=<cookcc-cpp> -DCOOKCC_JAR=<jar>
cmake --build build
ctest --test-dir build
./build/levain parse tests/accept/transfer.lev
```

The tests parse each `.lev` file in `tests/accept` and `tests/reject` and compare the output with the
`.expected` file next to it. After a deliberate change, `LEVAIN_UPDATE_GOLDEN=1 ctest --test-dir build`
rewrites those files; review the diff.

## License

[Apache License 2.0](LICENSE)
