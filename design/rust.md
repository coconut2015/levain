# The main features of Rust

**The goal: what Rust can do, Levain can do too**, in its own form. It is about what a program can do, and not about how Rust writes it. C and
C++ stay the model for that. This file says what is there, what is planned, and what is missing. It lists features of the language and its tools,
and of the standard library only what most programs need.

## There

| Rust | Levain |
|---|---|
| Memory safety without a garbage collector | The checks for owners and references, and `@context` blocks that release everything at once |
| Ownership, borrowing | One owner for what can change, and `&` at calls. A result can refer to a part of `this` with `const T&`, or `T&`. No lifetimes are written, since the compiler finds what refers to what |
| `Rc<str>`, `Rc<[T]>` | Texts and arrays are counted without writing it. A task only borrows them, or makes a `copy` |
| `Drop` | `Closeable`, closed at the end of the block |
| `Option` for a value that may be missing | `T?`, which has to be checked for `null` |
| `Result` and `?` to pass failures on | Exceptions, which the compiler finds and `throws only` limits. A call needs no mark |
| `panic`, `catch_unwind` | Errors, and `catch (const Error error)` |
| Generics with types and constants | `template <T>` and `template <const int64 SIZE>` |
| Traits, static and with `dyn` | Interfaces, with `@implements` or after the `:` |
| Closures as arguments, which only read what is around them | Lambdas |
| Iterators | `Iterator` and `Iterable`, and `MutableIterator` and `MutableIterable` for elements that change, if these hold no arrays |
| Slices for reading, arrays of a fixed size | `slice`, `T[SIZE]`, and `T[max]` with room for at most `max` |
| Constants | `static const`, calculated by the compiler if no function is called |
| Checked and wrapping calculation | Always checked, and `wrappingAdd`, `saturatingAdd` and the like |
| Scoped threads | `tasks`, `start`, `get ()` |
| Modules, Cargo, dependencies from Git | Modules with `public`, `module.toml` |
| Tests, documentation in the code | `@test`, `levain test` with coverage, `///` |

**What Rust does not have in the language or its tools:** contracts that are proved or checked, proofs that remove checks, `transaction`, and `levain query`.

## Decided, and not built

| Rust | Levain | Where |
|---|---|---|
| `Mutex`, `Condvar` | `Locked` with `lock` and `when` | [threads.md](threads.md) |
| `RwLock`, atomics, channels | `ReadWriteLocked`, `Atomic`, `MessageQueue` | [threads.md](threads.md) |
| `async` and `await`, Tokio | No second kind of function. Later the runtime puts a task aside while it waits for I/O, so a few threads serve very many | [threads.md](threads.md), "Waiting" |
| Rayon | `@parallel` in front of a `for` | [threads.md](threads.md) |
| `unsafe`, calling C, assembly | `@unsafe`, `@asm` | [unsafe.md](unsafe.md) |
| `const fn` | A `static const` that calls functions, and `if const` | [syntax.md](syntax.md), section 10 |
| `cfg`, features | Configurations of a module | [modules.md](modules.md) |
| `i128` | `int128` in the standard library | [syntax.md](syntax.md) |
| Libraries that are compiled already | The format, the contracts in it, and what is believed. A wrong promise of such a library can remove a check, which is an exception to two rules of `CLAUDE.md` | [modules.md](modules.md) |

## Missing, and not designed

In the order in which programs need them most:

1. **A template that asks for an interface**, such as a `T` that is `Comparable`. In Rust these are trait bounds. Without it, a mistake
   is only found with the types of a caller, and a map with keys of any type has no clear contract.
2. **A class that contains itself**, as with `Box`: a list whose node has the next one, or a tree with a left and a right side. `Node? next` is an
   error today, and only `Node[] children` works. There is one owner and no cycle, so this is much easier than the next point.
3. **Data with cycles or parents that changes**: graphs, and trees whose nodes know their parent. Rust uses `Weak`, `RefCell` or an arena with
   indexes.
4. **Objects that have to be closed in arrays and as `T?`**, such as a list of open connections.
5. **Arrays in arrays that change in place.** With a borrow that can change, Rust can change any part.
6. **Results that refer to a part of an argument**, or to a slice of `this`, and slices that can change. Today only a part of `this` can be handed out.
7. **Maps, sets, files and the network**, as libraries. That they come is clear, but not what they look like.
8. **Sharing any object**, as `Rc` and `Arc` do. Only texts and arrays are counted, and not across tasks.
9. **Lambdas that are kept**, as `Box<dyn Fn>`, and lambdas that change what is around them. For the first, an interface with one function does it today.
10. **More for interfaces**: functions with a body, as the default methods of traits, and types that belong to an interface, as `Iterator::Item`.
11. **Steps one after another on iterators**, such as `map` and `filter` without an array in between.
12. **A place where modules are found by name**, as crates.io.
13. **Other targets**: Windows, WebAssembly, and small devices without an operating system.

Points 1, 2, 4 and 5 help the standard library, so they should come before it.

## Left out on purpose

These were decided against, each for a reason. Whether the goal changes that is for people to decide:

| Rust | Why not in Levain | What does it today |
|---|---|---|
| **Enums that carry data, and `match`** | Looked too much like Rust | An `enum` field next to the values with contracts, or a base class |
| **Operators for own types** | A short line could hide much work | Functions, such as `int128.add (a, b)` |
| **Macros and `derive`** | What a line does is not in the source. Annotations that make code wait for later | AI writes the code out |
| **Several values as one without a name (tuples)** | The names say what the values are | A small class |
| **Types that are left out (`let x = ...`)** | AI writes the type, and people read it | The type |

**Of these, enums with data are the largest gap.** The result of a parser, a message or a syntax tree is often one of several kinds, each with its own
values. Today a class has an `enum` field and all values, and a contract such as `requires this.kind == NodeKind.NUMBER` keeps others from reading the
wrong one. But somebody has to write that for each value, nothing stops an object with the wrong values for its kind, and a `switch` does not
have to treat all kinds.

`Result` as a value belongs here too, such as an array with what became of each request. So does a missing value within one that may be missing
(`Option<Option<T>>`), which `T?` cannot say.
