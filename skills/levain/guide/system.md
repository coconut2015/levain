# The module `system`

It is always there, and each class needs an import, such as `import system:Exception`. There is **no other library yet**: no files, no network, no
maps, no conversion of a number to a text. Do not invent one. Arrays, texts and numbers have their functions without an import, which
are in [types](types.md).

| Class | What it has |
|---|---|
| `Exception` | `getMessage ()`, `getName ()`, `printTrace ()`. Your exceptions inherit from it. Their message is a literal. |
| `Error` | The same, and `getFile ()`, `getLine ()`. For `catch (const Error error)`. |
| `ArithmeticError`, `IndexError`, `ContractError`, `CheckError`, `BrokenObjectError`, `OutOfMemoryError` | The kinds of errors. Only to catch them, or in `@test (errors: IndexError)`. |
| `Releasable` | An interface with `isReleased () const` and `release ()` |
| `Transaction` | `isSuccessful ()`, `getException ()`, `getError ()`. The statement makes it, so it needs no import. |
| `Iterable<T>`, `Iterator<T>` | `getReadIterator () const`, and `hasNext () const`, `next ()` |
| `MutableIterable<T>`, `MutableIterator<T>` | The same for loops with `&` |
| `Comparable<T>` | `compareTo (other) const`, for a class with an order. Integers, `char` and `String` have it without an import. |
| `Duration` | `nanoseconds (n)`, `microseconds (n)`, `milliseconds (n)`, `seconds (n)`, `minutes (n)`, `hours (n)`, `getMilliseconds ()` and the like |
| `Task<T>` | `get ()`, `stop ()`, `Task.isStopped ()` |
| `TimeoutException` | From `tasks within` |
| `NumberFormatException` | From `int64.parse (text)` and those of the other integers |
| `Context<T>` | `getContent ()`, `getMutableContent ()`, `getUsed ()`, `add (object)`, `get (link)`, `getMutable (link)`, `contains (link)` |
| `Link<T>` | Leads to an object in a `Context`. `==` compares two of them. |
| `SharedContext<T>`, `ReadWriteContext<T>`, `PublishedContext<T>` | Only for `synchronized`. Each has `from (context)`, which copies nothing. |
| `MessageQueue<T>` | `MessageQueue<T> (max: 10)`, `send (message)`, `receive ()`, `finish ()` |
| `QueueFinishedException` | From `receive ()`, if nothing more comes |
| `Atomic<T>` | `get ()`, `set (x)`, `add (x)`, `getAndAdd (x)`, `compareAndSet (expected: a, value: b)` |

Their contracts are in `library/system/src` in the repository of Levain.
