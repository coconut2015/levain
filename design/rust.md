# The main features of Rust

**The goal: what Rust can do, Levain can do too**, in its own form. It is about what a program can do, and not about how Rust writes it. C and
C++ stay the model for that. This file says what is there, what is planned, and what is missing. It lists features of the language and its tools,
and of the standard library only what most programs need.

## There

| Rust | Levain |
|---|---|
| Memory safety without a garbage collector | The checks for owners and references, and `@context` blocks that release everything at once |
| Ownership, borrowing | One owner for what can change, and `&` at calls. A result can refer to a part of `this` with `const T&`, or `T&`. No lifetimes are written, since the compiler finds what refers to what |
| `Rc<str>`, `Rc<[T]>` | Texts and `T[]` are counted without writing it, and a `T[SIZE]` is a plain value. A task only borrows them, or makes a `copy` |
| `Drop` | `Releasable`, released at the end of the block |
| `Option` for a value that may be missing | `T?`, which has to be checked for `null` |
| `Result` and `?` to pass failures on | Exceptions, which the compiler finds and `throws only` limits. A call needs no mark |
| `panic`, `catch_unwind` | Errors, and `catch (const Error error)` |
| Generics with types and constants | `template <T>` and `template <const int64 SIZE>` |
| Traits, static and with `dyn` | Interfaces, with `@implements` or after the `:` |
| Closures as arguments, which only read what is around them | Lambdas |
| Iterators | `Iterator` and `Iterable`, and `MutableIterator` and `MutableIterable` for elements that change, if these hold no `T[]` |
| Slices for reading, arrays of a fixed size | `slice`, `T[SIZE]`, and `T[max]` with room for at most `max` |
| Constants | `static const`, where the compiler only knows simple integers in advance |
| Checked and wrapping calculation | Always checked, and `wrappingAdd`, `saturatingAdd` and the like |
| Scoped threads | `tasks`, `start`, `get ()`, and `stop ()`, which Rust does not have for threads |
| Modules, Cargo, dependencies from Git | Modules with `public`, `module.toml` |
| Tests, documentation in the code | `@test`, `levain test` with coverage, `///` |

**What stable Rust does not have built in:** contracts that are proved where possible and checked otherwise, proofs that remove checks, `transaction`, and
`levain query`. For contracts, Rust has experiments and tools of others, such as Kani.

## Decided, and not built

| Rust | Levain | Where |
|---|---|---|
| `Mutex`, `Condvar` | `SharedContext` with `lock` and `when` | [threads.md](threads.md) |
| `RwLock`, atomics, channels | `ReadWriteContext`, `Atomic`, `MessageQueue` | [threads.md](threads.md) |
| `async` and `await`, Tokio | No second kind of function. Later the runtime puts a task aside while it waits for I/O, so a few threads serve very many | [threads.md](threads.md), "Waiting" |
| Rayon | `@parallel` in front of a `for` | [threads.md](threads.md) |
| `unsafe`, calling C, assembly | `@unsafe`, `@asm` | [unsafe.md](unsafe.md) |
| `const fn`, and constants known for certain when compiling | Each `static const` is computed by the compiler, also with functions, and `if const` | [syntax.md](syntax.md), section 10 |
| `cfg`, features | Configurations of a module | [modules.md](modules.md) |
| `i128` | `int128` in the standard library | [syntax.md](syntax.md) |
| Libraries that are compiled already | The format, the contracts in it, and what is believed. A wrong promise of such a library can remove a check, which is an exception to two rules of `CLAUDE.md` | [modules.md](modules.md) |

## Missing, and not designed

In the order in which programs need them most:

1. **A template that asks for an interface**, such as a `T` that is `Comparable`. In Rust these are trait bounds. Without it, a mistake
   is only found with the types of a caller, and a map with keys of any type has no clear contract.
2. **A class that contains itself**, as with `Box`: a list whose node has the next one, or a tree with a left and a right side. `Node? next` is an
   error today. It works with `Node[] children`, or with a base class that has `virtual` functions. There is one owner and no cycle, so this is much easier than the next point.
3. **Data with cycles or parents that changes**: graphs, and trees whose nodes know their parent. Rust uses `Weak`, `RefCell` or an arena with
   indexes. [contexts.md](contexts.md) has `Context` and `Link` for that.
4. **Objects that have to be released in arrays and as `T?`**, such as a list of open connections.
5. **A `T[]` in an array that changes in place**, such as `rows[i][k] = x` for an `int64[][]`. With a `T[SIZE]` inside it works, as in `int64[][2]`.
6. **Results that are a part of an argument**, or a slice of `this`, and slices that can change. Today only a part of `this` can be handed out, or a
   new object with a field that refers to the argument.
7. **Maps, sets, files and the network**, as libraries. That they come is clear, but not what they look like.
8. **Sharing any object**, as `Rc` and `Arc` do. Only texts and `T[]` are counted, and not across tasks.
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
values. Today a class has an `enum` field and all values. A contract such as `requires this.kind == NodeKind.NUMBER` protects a getter, but not the field
itself within the module, and an `invariant` keeps the values right for the kind. But somebody has to write both for each kind, the compiler does not
derive them from the `enum`, and a `switch` does not have to treat all kinds.

`Result` as a value belongs here too, such as an array with what became of each request. So does a missing value within one that may be missing
(`Option<Option<T>>`), which `T?` cannot say.
