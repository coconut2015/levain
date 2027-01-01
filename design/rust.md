# The main features of Rust

**The goal: what Rust can do, Levain can do too**, in its own form. It is about what a program can do, and not about how Rust writes it. C and
C++ stay the model for that. This file says what is there, what is planned, and what is missing. It lists features of the language and its tools,
and of the standard library only what most programs need.

## There

| Rust | Levain |
|---|---|
| Memory safety without a garbage collector | The checks for owners and references, and `@context` blocks that release everything at once |
| Ownership, borrowing, lifetimes | One owner for what can change, `&` at calls, and `const T&` for a part. No lifetimes are written, since the compiler finds what a result refers to |
| `Rc`, `Arc` | Texts and arrays are counted without writing it. A task gets its own, or only reads, so no counter has to be atomic |
| `Drop` | `Closeable`, closed at the end of the block |
| `Option` | `T?`, which has to be checked for `null` |
| `Result` and `?` | Exceptions, which the compiler finds and `throws only` limits. A call needs no mark |
| `panic`, `catch_unwind` | Errors, and `catch (const Error error)` |
| Generics with types and constants | `template <T>` and `template <const int64 SIZE>` |
| Traits, static and with `dyn` | Interfaces, with `@implements` or after the `:` |
| Closures as arguments | Lambdas |
| Iterators | `Iterator<T>` and `Iterable<T>`, also with elements that change |
| Slices, arrays of a fixed size | `slice`, `T[SIZE]`, `T[max]` |
| Checked and wrapping calculation | Always checked, and `wrappingAdd`, `saturatingAdd` and the like |
| Scoped threads | `tasks`, `start`, `get ()` |
| Modules, Cargo, dependencies from Git | Modules with `public`, `module.toml` |
| Tests, documentation in the code | `@test`, `levain test` with coverage, `///` |

**Only in Levain:** contracts that are proved or checked, proofs that remove checks, `transaction`, `float16` and `bfloat16`, and `levain query`.

## Decided, and not built

| Rust | Levain | Where |
|---|---|---|
| `Mutex`, `Condvar` | `Locked` with `lock` and `when` | [threads.md](threads.md) |
| `RwLock`, atomics, channels | `ReadWriteLocked`, `Atomic`, `MessageQueue` | [threads.md](threads.md) |
| `async` and `await`, Tokio | No second kind of function. Later the runtime puts a task aside while it waits for I/O, so a few threads serve very many | [threads.md](threads.md), "Waiting" |
| Rayon | `@parallel` in front of a `for` | [threads.md](threads.md) |
| `unsafe`, calling C, assembly | `@unsafe`, `@asm` | [unsafe.md](unsafe.md) |
| `const fn` | `static const` and `if const`, computed by the compiler | [syntax.md](syntax.md), section 10 |
| `cfg`, features | Configurations of a module | [modules.md](modules.md) |
| `i128`, `HashMap`, files, network | The standard library | [syntax.md](syntax.md) |

## Missing, and not designed

In the order in which programs need them most:

1. **A template that asks for an interface**, such as a `T` that is `Comparable`. In Rust these are trait bounds. Without it, a mistake
   is only found with the types of a caller, and a map with keys of any type has no clear contract.
2. **Data with cycles or parents that changes**: graphs, and trees whose nodes know their parent. Rust uses `Weak`, `RefCell` or an arena with
   indexes.
3. **Objects that have to be closed in arrays and as `T?`**, such as a list of open connections.
4. **Arrays in arrays that change in place.** Rust can change any part that it has borrowed.
5. **Lambdas that are kept**, as `Box<dyn Fn>`: a list of what to call when a button is pressed. Today an interface with one function does that.
6. **Functions with a body in an interface**, as the default methods of traits.
7. **Steps one after another on iterators**, such as `map` and `filter` without an array in between.
8. **A library that others use compiled**, and a place where modules are found by name, as crates.io.
9. **Other targets**: Windows, WebAssembly, and small devices without an operating system.

Points 1, 3 and 4 help the standard library, so they should come before it.

## Left out on purpose

These were decided against, each for a reason. Whether the goal changes that is for people to decide:

| Rust | Why not in Levain | What does it today |
|---|---|---|
| **Enums that carry data, and `match`** | Looked too much like Rust | An `enum` field next to the values, or a base class |
| **Operators for own types** | A short line could hide much work | Functions, such as `int128.add (a, b)` |
| **Macros and `derive`** | What a line does is not in the source. Annotations that make code wait for later | AI writes the code out |
| **Several values as one without a name (tuples)** | The names say what the values are | A small class |
| **Types that are left out (`let x = ...`)** | AI writes the type, and people read it | The type |

**Of these, enums with data are the largest gap.** The result of a parser, a message or a syntax tree is often one of several kinds, each with its own
values. With an `enum` field and values that are only sometimes there, the compiler cannot check that only the right ones are read. Rust programs use
it everywhere.
