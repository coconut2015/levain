# `@unsafe`: assembly, C and C++

**Status: decided for now.** Nothing here is implemented, and details of the syntax can still change. The decisions are
at the end. The examples use the syntax of [syntax.md](syntax.md).

## The idea

The compiler checks Levain, and nothing else. A program still needs the operating system, libraries in C and C++, and now
and then an instruction of the processor. There, a person has to say what is true, and the compiler believes it.

**`@unsafe` marks each place where the compiler believes a person.** So a reviewer can find all of them, and has to look
at nothing else to know that the rest is checked.

- **It is always a whole function**, with a contract. Its code is assembly or C++, and never Levain.
- **It gives Levain code no more rights.** It does not switch off a check, change what is `const`, or silence the prover.
  Rust allows more in an `unsafe` block, since it has raw pointers there. Levain has none, so there is nothing to allow.
- **It has a reason**, which says why the contract is right.
- **Callers need no mark.** The function promises something, and they can rely on that as for any other one.

## 1. What is believed, and what is checked

```
/// The number of bytes that were read, which is 0 at the end of the file.
@unsafe ("pread writes at most as many bytes as it is told, and keeps no pointer")
static const int64 readAt (const NativeHandle file, uint8[] buffer, const int64 position)
    requires position >= 0
    ensures result >= 0 and result <= buffer.length
    throws only IOException
    changes only buffer
```

**What can be checked is checked at run time, in each build.** That is every `requires` that is not proved, and every
`ensures`. So a wrong `ensures` is an error at the call, and not a wrong proof. Leaving the check out would make a program
do something else with proofs than without. It costs little next to a call into the operating system.

**What cannot be checked has to be written, or the compiler assumes the worst:**

| If nothing is written | Written |
|---|---|
| It changes each argument with `&` | `changes only buffer` |
| It allocates memory | `never allocates` |
| It can wait ([threads.md](threads.md)) | `never waits` |
| It uses something that others change too, so tasks cannot call it at once | a limit for this, whose name is open |
| It can throw any exception | `throws only`, `never throws` |
| It may never return, so no contract can use it | open |

**What it can never do**, whatever is written:

- keep an argument, or a part of one, after it has returned
- change an argument that is `const`
- end by jumping out, as with `longjmp`

An `ensures` that allocates, or that may not end, is an error here, since it could not be checked each time.

`never errors` can rely on an unsafe function, and `levain query` says on which ones it does.

## 2. C and C++

**The code is in a file of its own**, in C++, next to the source in Levain. The module file names the directory and what
has to be linked:

```toml
source = ["src"]
native = ["native"]
link = ["sqlite3"]
```

The compiler writes a header with the exact declaration of each unsafe function. The file in C++ includes it, so a wrong
type or a missing parameter is an error of the C++ compiler:

```cpp
#include "levain/native/files/FileSystem.hpp"
#include <unistd.h>

std::int64_t
files::FileSystem::readAt (lv::NativeHandle file, lv::Slice<std::uint8_t>& buffer, std::int64_t position)
{
    ssize_t count = pread (file.asInt (), buffer.data (), buffer.length (), position);
    if (count < 0)
    {
        throw files::IOException {errno};
    }
    return count;
}
```

Why not declare C functions in Levain, as with `extern "C"` in Rust:

- C passes an array as a pointer and a length, reports mistakes in `errno`, and has macros. Each function is different, so
  Levain would need words for all of it.
- C++ libraries have templates and classes, which no declaration could reach.
- Editors, debuggers and sanitizers know C++.

It is tedious to write, and AI writes it. What people have to read is the contract, and one small function in C++.

**What the C++ gets and gives:**

| Levain | C++ |
|---|---|
| Numbers, `bool`, `char` | The type with the same size, such as `std::int64_t` |
| `const String` | A reference. It has a length, and does not end with a 0. The runtime has a function that adds one. |
| `const T[]`, `T[]` | A reference to the array, with `data ()` and `length ()` |
| Objects | A reference, for the classes of the same module |
| A result with memory | Made with functions of the runtime, in the context of the caller |

- **Memory of `malloc` never gets into Levain.** The C++ copies it and frees it, or keeps it behind a handle.
- **An exception that the contract does not name** becomes an error at the border, as for a library in
  [modules.md](modules.md).

### Handles

C libraries give out pointers and numbers that stand for something, such as a `sqlite3*` or an open file. In Levain, that
is a `NativeHandle`. Nobody can look into one, calculate with it or make one, except unsafe functions.

```
public class Database : Closeable
{
    NativeHandle handle
    ...
}
```

- A class with such a field has to be `Closeable`, so the end of the block closes it.
- It cannot be copied, since then two objects would close the same thing.

### Calls from C into Levain

A C library that sorts or draws calls back. Such a function gets a `static` function of Levain that cannot throw. If it
ends with an error, the error must not go through frames of C, which do not know it. So it is kept at the border, and goes
on when the C function has returned. This comes later, with the first library that needs it.

## 3. Assembly

```
@unsafe ("popcnt counts the bits, and changes only the flags")
@asm (arch: "x86_64", input: value, output: count, clobbers: "flags")
static const uint64 countBits (const uint64 value)
    ensures result <= 64
    never allocates
{
    popcnt {count}, {value}
}
```

- The function has nothing but instructions. So it is short, and what is around it is checked.
- It can only use what `input` and `output` name, and has to say what else it changes. It cannot call anything or
  jump out.
- **There is always a version in Levain**, for all other processors. A test calls both with the same random values, and
  compares. This is worth more than any comment, since the contract alone would allow any number up to 64.
- Which one is used depends on the configuration of the module ([modules.md](modules.md)).

## 4. Finding and allowing it

- `levain query unsafe` lists each unsafe function with its reason and its contract, also in the modules that a program
  uses.
- **A program says which modules may have unsafe functions**, and all others are an error. So a new version of a library
  that suddenly has one is noticed:

  ```toml
  [dependencies]
  sqlite = { path = "../sqlite", unsafe = true }
  ```

  Without `unsafe = true`, the compiler says which function of which module needs it. This also holds for modules that
  others use.
- `levain check` says how many there are.
- It is good style to keep them in a small module, whose public classes are safe to use. The standard library does so
  for files and the network.

**None of this protects against code that means harm.** It runs in the same process and can do anything. It makes
such code visible, and that is all.

## 5. Tests

`levain test --sanitize` builds the C++ with the address, undefined behavior and thread sanitizers. They find what no
contract can say, such as a write behind the end of an array.

## What happens to `@unproven`

`@unproven ("reason")` exists for a block, and only documents a reason. The design wanted it for C and assembly. `@unsafe`
takes its place, and `@unproven` goes away. A check in Levain code that is not proved needs no mark, since it is made at run
time.

## Steps

They come after errors that can be caught. The standard library needs the first two for files.

1. `@unsafe` functions in C++, with the header, the limits, the checks in each build, and `NativeHandle`
2. `levain query unsafe`, and `unsafe = true` in the module file
3. `levain test --sanitize`
4. `@asm`, after configurations, since only they can choose a version
5. Calls from C into Levain

## Decisions

They hold for now, and can change once the first libraries are written with them.

1. **Only whole functions, and never Levain code in them.**
2. **`ensures` is checked in each build**, also in release builds. A compiled library in Levain is trusted there
   ([modules.md](modules.md)), since the compiler has proved it. Nobody has proved this.
3. **C++ in files of its own**, and no declarations of C functions in Levain.
4. **A program has to allow it for each module**, with `unsafe = true`. The module `system` needs no permission, since it
   comes with the compiler.
5. **`@unproven` goes away.**

Still open: the limit that says that several tasks can call a function at once, and the one that says that it always
returns.
