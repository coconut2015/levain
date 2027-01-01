# The library

**Status: proposed.** Nothing here is built. What people have to decide is at the end, with a recommendation for each. The examples use the
syntax of [syntax.md](syntax.md), and details of each class can still change when it is written.

It covers what a program gets from Levain besides the language: collections, texts, files, the network, time, logging, encryption, and
calculations for science.

## The idea

**Write in Levain what shows what the language can do, and wrap what others have proven for decades.**

| | Examples | Why |
|---|---|---|
| **Written in Levain** | Collections, texts, JSON, logging, `Decimal` | They can be proved, run without a border to C, and are the best test of the language |
| **A thin wrapper around the operating system** | Files, sockets, the clock | There is no other way |
| **A wrapper around a known library** | Encryption, TLS, compression, SQLite, BLAS | Years of work are in them. Encryption is never written by ourselves, since a mistake there is dangerous and looks like nothing |

Rules for all of it:

1. **Each public function has a contract** that says what it needs and what it promises, as far as Levain can say it. What a caller got wrong is an
   error. What can go wrong in the world is an exception.
2. **What is public uses getters and setters**, as `getMessage ()` does.
3. **Nothing is hidden**: no copy, no conversion and no default that matters. A function that has to choose takes the choice as an argument with a name.
4. **The same input gives the same result on every computer.** Where a library cannot promise that, its documentation says so in the first
   sentence. Section 9 has the one large exception.
5. **What waits can be stopped**, as [threads.md](threads.md) says. Each function that waits for a file, the network or a process is such a place.
6. **No function takes a time limit**, since `tasks within` is one for everything.
7. **Memory comes from the current context**, and nothing in the library keeps some of its own behind that. Singletons are the exception, as everywhere.

## 1. What is in `system`, and what is not

[syntax.md](syntax.md) says: `system` is the only name for what comes with Levain, and it has only what nearly every program could need. So:

| Part | Where | Needs |
|---|---|---|
| Collections | `system:collections/...` | |
| Texts and numbers | `system:text/...`, `system:numbers/...` | |
| Input and output, files | `system:io/...`, `system:files/...` | the operating system |
| Network | `system:network/...` | the operating system |
| Time, random numbers, the program itself | `system:time/...`, `system:random/...`, `system:program/...` | the operating system |
| Logging | `system:log/...` | |
| Encryption and TLS | a module `crypto` | OpenSSL |
| JSON | a module `json` | |
| HTTP | a module `http` | `crypto` for HTTPS |
| Compression | a module `compression` | zlib, zstd |
| SQLite | a module `sqlite` | SQLite |
| Science | a module `science` | BLAS, LAPACK |

**The line is easy to draw: a part of `system` needs nothing but the operating system.** Each of the other modules is in a repository of its own,
made by the same people, and a program names it in its module file as any other one:

```toml
unsafe = ["crypto"]

[dependencies]
crypto = { git = "https://example.com/levain-crypto", commit = "...", hash = "sha256:..." }
```

- So a program that only sorts numbers does not need OpenSSL to be installed.
- A hole in OpenSSL can be closed without a new version of the compiler.
- The `unsafe` line shows a reviewer at once which foreign code a program relies on. `system` needs none, as [unsafe.md](unsafe.md) says.

**The wrapped libraries are not copied into our repositories.** `link` in the module file names them, and the system has them, with its
updates. SQLite is the exception, since its authors recommend to build it in.

**Licenses count.** What a program is linked with must not force its own source to be open. So FFTW, which is under the GPL, is out.

## 2. Collections

| Class | What it is |
|---|---|
| `HashMap<K, V>` | Finds a value by its key |
| `HashSet<T>` | Each value once |
| `TreeMap<K, V>` | Sorted by key, also for "all from here to there" |
| `Queue<T>` | Takes from the front, adds at the end |
| `PriorityQueue<T>` | Always gives the smallest one first |

```
import system:collections/HashMap

class Words
{
    /// How often each word is in the list.
    static HashMap<String, int64> count (const String[] words)
    {
        HashMap<String, int64> counts = HashMap<String, int64> ()
        for (const String word in words)
        {
            const int64 before = counts.getOr (key: word, other: 0)
            counts.put (key: word, value: before + 1)
        }
        return counts
    }
}
```

- **`find (key)` gives `null` if there is none**, and `get (key)` requires that there is one. So who knows that the key is there writes `get`, and a
  mistake is an error at that line. Both hand out a part of the map and copy nothing.
- **A `HashMap` gives its entries in the order in which they were added.** In other languages the order looks random, and a program gives
  another result on the next computer. It costs an array of positions.
- **Nobody can slow down a server with chosen keys.** The hash function gets a random start for each program. Since the order does not depend on
  the hash, a program still does the same each time.
- `TreeMap` is a B-tree in arrays, so it needs no class that contains itself. It gets the order from a lambda, as `sort` does.
- **A map cannot change while somebody goes through it.** The reference checker finds that when compiling, where Java throws an exception.

**A key needs `equals` and `hash`.** Numbers, `bool`, `char`, enums and `String` have both. A class says so with an interface:

```
template <T>
public interface Hashable
{
    const bool equals (const T& other) const
        never throws

    /// Equal ones have the same number.
    const uint64 getHash () const
        never throws
}
```

That equal keys have the same hash cannot be written as a contract of one object. It is in the documentation, and `levain test` gets a
function that checks it for a list of values.

**The contracts need a word for what is in a map.** The prover sees an object as a plain value, but does not know what a map means. At first, only the
size and `contains` are in the contracts: after `put (key, value)`, `contains (key)` holds, and `getLength ()` is at most one larger. More comes
when programs need it.

## 3. Texts and numbers

| | |
|---|---|
| `StringBuilder` | A text of many parts, in one array that grows |
| `text.split (separator)`, `trim ()`, `startsWith`, `endsWith`, `indexOf`, `contains`, `replace`, `substring (from, to)` | By bytes, which is right for UTF-8 if the text that is looked for is whole |
| `String.compareBytes (a, b)` | The order of the bytes, for sorting and `TreeMap`. Its name says what it compares |
| `text.toUpperAscii ()`, `toLowerAscii ()` | Only `a` to `z`. Other letters depend on the language, and stay as they are |
| `int64.parse (text)`, `float64.parse (text)` | Throws `NumberFormatException` |
| `int64.tryParse (text)` | `null` if it is no number |
| `Format.fixed (x, digits: 2)`, `Format.hex (n)`, `Format.padLeft (text, width: 8)` | One function for each form, and no text with signs such as `%5.2f`, which a compiler would have to understand |

- **A cut in the middle of a character is an error** in `substring`, so a `String` is always valid UTF-8.
- **Bytes become a text only by a check**: `String.fromBytes (bytes)` throws `EncodingException`.
- `float64` is written with as few digits as give the same number again, and read exactly. Both are known algorithms, and give the same on every computer.
- Upper case for all languages, sorting for people, and other encodings need large tables. They come later, in a module `unicode` around ICU.
- Regular expressions come in a module of their own. They are a good first demonstration of Levain.

**Numbers:**

- `int128` and `uint128` are types of the compiler with operators, like `int64`.
- `Decimal`, then `BigInteger` and `BigDecimal`, are classes with functions, as [syntax.md](syntax.md) describes. They have no operators.
- **`Math` has `sqrt`, `sin`, `exp`, `log` and the like.** The functions of the operating system differ in the last digit from one computer to the next, which
  would break the rule that floating point gives the same result everywhere. So they come from a library that rounds exactly, such as CORE-MATH, which is built in. Its
  license allows that.

## 4. Input, output and files

**All that reads or writes bytes has one of two interfaces:**

```
public interface ByteReader
{
    /// Reads at least one byte, and waits for it. 0 only at the end.
    const int64 read (uint8[] buffer)
        requires buffer.length > 0
        ensures result >= 0 and result <= buffer.length
        throws only IOException
        changes only this, buffer
}

public interface ByteWriter
{
    /// Writes all of it.
    void write (const uint8[] bytes)
        throws only IOException
        changes only this
}
```

Files, connections, memory and compressed data have them, so a function that reads a format works with each of them, and a test gives it bytes from
memory.

| Class | |
|---|---|
| `File` | An open file. Reads and writes at a position, or from the front to the end |
| `Files` | Whole files: `readText (path)`, `readBytes`, `writeText`, `exists`, `delete`, `move`, `copyFile` |
| `Directory` | Lists, makes and deletes directories |
| `Path` | Takes a path apart and puts it together. It is only text, and asks nobody |
| `TextReader`, `TextWriter` | Lines and texts in UTF-8 |
| `Console` | Reads what somebody types. `print` stays as it is |

```
static const int64 countLines (const String path)
    throws only IOException, EncodingException
{
    TextReader reader = TextReader.open (path)
    int64 count = 0
    String? line = reader.readLine ()
    while (line != null)
    {
        count++
        line = reader.readLine ()
    }
    return count
}
```

- **All are `Closeable`**, so the end of the block closes them.
- **A `close ()` cannot throw, but writing can fail as late as there**, for example if the disk is full. Other languages lose that. So a writer has `finish ()`,
  which writes the rest and throws if it cannot. Without it, the last bytes may be missing. Not calling it
  after an exception is right, since nobody wants the half file then. Whether the compiler can find a forgotten `finish ()` is open.
- **`Files.replaceText (path, text)` gives the old file or the new one, and never half of it.** It writes a second file next to the first one and
  renames it. This is the form that a program should use for its own data.
- A loop `for (const String line in reader)` is not possible, since an `Iterator` never throws. Whether there is a second interface for that is open.
- **The first part of a `transaction` can open and read files.** It cannot write one, since that could not be taken back. `complete` can only set variables,
  so a file is written after the block.

**Exceptions:** `IOException` with `getPath ()` and `getCode ()`, and below it those that programs treat in a different way: `FileNotFoundException`,
`FileExistsException`, `AccessDeniedException`, `DiskFullException`.

## 5. The network

| Class | |
|---|---|
| `TcpConnection` | A `ByteReader` and a `ByteWriter` |
| `TcpListener` | Waits for connections |
| `UdpSocket` | Single packets |
| `NetworkAddress`, `Dns` | Addresses, and names that become some |

```
tasks within Duration.seconds (5)
{
    TcpConnection connection = TcpConnection.connect (host: "example.com", port: 80)
    connection.write (request)
    answer = Main.readAnswer (&connection)
}
```

- **Each wait can be stopped**, so a server that ends does not hang at a silent client.
- It follows step 7 of [threads.md](threads.md): a task that waits for the network costs no thread later, and programs stay the same.
- How a connection that a loop has accepted goes to a new task is open there. Until that is decided, a `MessageQueue` takes it to a worker.
- **`NetworkException` is an `IOException`**, with `ConnectionRefusedException` and `ConnectionLostException` below it.

**HTTP** is a module of its own:

- The client and the server are written in Levain, for HTTP/1.1 at first. Parsing what strangers send is where C has most of its holes, and where contracts and
  checked indexes help most.
- HTTP/2 and 3 are large. If a program needs them soon, a wrapper around a known library comes first.
- It has limits for the size of headers and bodies from the start, and a program has to give the one for bodies.

## 6. Encryption

The module `crypto` wraps OpenSSL 3, since that has both encryption and TLS.

**It offers what a program wants, and not what the library has.** Most holes come from a right algorithm that is used in a wrong way:

| A program wants | Function | What it cannot do wrong |
|---|---|---|
| Keep data secret | `Cipher.encrypt (data, key)`, `decrypt` | The nonce is chosen inside. Changed data is found, and throws `DecryptionException` |
| Store passwords | `Password.hash (text)`, `matches` | The slow function and the salt are chosen |
| Compare files | `Sha256.hash (bytes)` | |
| Show who wrote something | `Signature`, `Hmac` | They are compared in a time that gives nothing away |
| Random keys | `SecureRandom` | It is a class of its own, and never the one for games and tests |
| A secret connection | `TlsConnection.connect (host, port)` | The certificate and the name are always checked |

- **Old methods are not there**: no MD5, no SHA-1, no ECB. Who has to read old data needs another module, with a name that says so.
- **A key is a class `SecretKey`**, which is `Closeable`. `close ()` overwrites it. It cannot be copied, printed or logged.
- **A check cannot be turned off.** A test with a certificate of its own gives it as an argument: `trusting: testCertificate`.
- **The contracts cannot say that something is secure.** They say sizes and states. The tests use the official test values of each algorithm.

## 7. Time, random numbers and the program itself

- **`Duration`** is a length of time, **`Instant`** a point of a clock that never goes back, and **`DateTime`** what people write, with a `TimeZone`. They are classes of
  their own, so nobody adds seconds to milliseconds.
- **`Clock`** is an interface, and a test gives its own. So nothing has to wait in a test.
- **`Random (seed)`** gives the same numbers on every computer. There is no version without a seed, since a test that fails once could not be
  repeated. `Random.fromSystem ()` takes one from the operating system, and `getSeed ()` tells it.
- **`Program`** has the arguments, variables of the environment, and the exit code. `Process` starts other programs, with the arguments as an array and never as a
  line for a shell.

## 8. Logging and JSON

**`Log`** is described in [exceptions.md](exceptions.md): levels, places to write to, and log4j as the model. New here:

- A message is a text that the caller builds. A lambda that is only run if the level is on saves that: `LOG.debug (() => describe (order))`.
- Each line has the time, the level, the class and the task.
- Writing goes through a `MessageQueue` to a task of its own, so a slow disk does not stop the program. If the queue is full, lines are dropped and counted, and the
  log says how many.

**JSON** has two ways:

- `JsonReader` and `JsonWriter` go through a file piece by piece, and need little memory.
- `JsonValue` has all of it as a tree. This is the first case where enums that carry data would help, see [rust.md](rust.md). Until that is decided, it is an enum
  for the kind, and getters with `requires`.

Filling objects by themselves waits for annotations that are processed when compiling.

## 9. Science

The module `science`, for which this is only the outline. It gets a design of its own, with people who calculate for a living.

- **`Matrix<T>` and `Vector<T>`** for `float32`, `float64` and complex numbers, and later an `NdArray<T, 3>` with any number of dimensions. The elements are one
  piece of memory, row after row, as in C and NumPy.
- **No operators**: `Matrix.multiply (a, x)` and `Matrix.multiplyElements (a, x)`. Each step has a name and a line.
- **The sizes are in the contracts**: `requires a.getColumns () == x.getRows ()`. So the compiler finds many mistakes before a calculation of some hours starts.
- **Views of rows, columns and blocks** copy nothing. For reading they are possible today, as an object with a field that refers to the matrix. Views that change something wait for
  point 6 of the list in [rust.md](rust.md).
- BLAS and LAPACK for the calculations, PocketFFT for Fourier transforms, and files of NumPy and HDF5 to work together with Python.

**BLAS breaks the fourth rule.** Each version of it adds in another order, often also with each number of threads, so the last digits differ. Two things
follow from that:

- `Matrix.multiply` is written in Levain. It gives the same everywhere, and is fast enough for small matrices.
- `Blas.multiply` calls the library. It is much faster for large ones, and its name says that the last digits are not fixed.

GPUs are left out for now.

## 10. Wrapping C

[unsafe.md](unsafe.md) has the rules, and the library is their first large user. Two additions are proposed here:

**Two marks in place of one.** Many C functions only take numbers and return one, such as those of `Math`. If they have the same mark as `memcpy`, people stop looking at it.

| | For | What the compiler checks |
|---|---|---|
| `@native ("reason")` | Only numbers, `bool`, `char` and enums go in and out | That the types are only these. That nothing else is touched is believed |
| `@unsafe ("reason")` | All others: arrays, texts, objects, handles | As described in [unsafe.md](unsafe.md) |

The list in the module file, `unsafe = [...]`, is for both, since a program has to know which foreign code is in it. `levain query unsafe` shows them apart.

**Separate memory for what C gets.** An array or a text for an `@unsafe` function can be copied into memory of its own, with a page right behind it that nobody can touch. Writing past the end
stops the program at that place, and not somewhere else later. What may change is copied back.

- **Tests and debug builds do it always.** A right function does the same as before, so this is no difference between debug and release builds.
  A wrong one is found.
- **Release builds do it for the modules that ask for it**, since it costs a copy and some microseconds for each call: `isolated = ["images"]` in the
  module file of the program.
- **It is no wall.** A wrong pointer can still reach everything, and so can a library that keeps one. Only a process of its own stops that, and it could come later.
- An array is at the end of its page, so writing in front of it is only found by the sanitizers.

## 11. What the language needs first

| Needed | For | State |
|---|---|---|
| `Locked`, `MessageQueue`, time limits | logging, servers | [threads.md](threads.md), steps 2 and 3 |
| `@unsafe`, `NativeHandle` | files, the network, and all wrappers | [unsafe.md](unsafe.md), steps 1 and 2 |
| Constructors | `HashMap<String, int64> ()` | decided, not built |
| A template that asks for an interface | keys of a `HashMap` | not designed |
| `Closeable` in arrays and as `T?` | a list of connections | not designed |
| A `T[]` in an array that changes in place | tables | not designed |
| Results that are a part of an argument, and slices that change | views of a matrix | not designed |

A class that contains itself is not needed for the library, since trees can be in arrays. Programs still want it.

## 12. Tests and documentation

- **Each public function has tests**, also for each exception. `levain test` with coverage shows what is missing.
- **All that reads what strangers send gets random input** for some hours before a release: JSON, HTTP, `parse`.
- **Each wrapper runs with the sanitizers**, as [unsafe.md](unsafe.md) says.
- Each class has a page in `docs_src/library`, whose examples are tests.
- **What is public can change until version 1.0** of Levain. After that, a change that breaks a program is a new version of its module.

## Steps

Each step is one pull request or a few. The steps of [threads.md](threads.md) come before all of them.

1. **What the language needs**: constructors, templates that ask for an interface, `Closeable` in arrays, and arrays in arrays. Each has a design of its own first.
2. **Collections and texts.** They need no C. `int128` comes here too.
3. **`@unsafe`**, with the separate memory, and with `Math` and the clock as its first users.
4. **Files**, input and output, `Program`, time and random numbers.
5. **`Log`**, and JSON.
6. **A demonstration**, such as a small engine for regular expressions. It shows what is missing before more is built.
7. **The network**, and `crypto` with TLS, then HTTP.
8. **SQLite and compression.**
9. **`Decimal`**, `BigInteger` and `BigDecimal`.
10. **Science**, after its own design.

Steps 7 to 10 do not depend on each other, but for HTTPS. So their order can change with what is needed most.

## To decide

1. **What needs more than the operating system is a module of its own**, and not in `system` (section 1). *Recommended.* The other way is one large
   `system`, where everything is there at once, and everybody needs OpenSSL.
2. **OpenSSL for encryption and TLS** (section 6). *Recommended.* libsodium is harder to use wrongly, but has no TLS, so there would be two.
3. **No old methods in `crypto`**, and no way to turn off a check (section 6). *Recommended.*
4. **HTTP written in Levain**, and not as a wrapper (section 5). *Recommended.* It takes longer.
5. **A `HashMap` keeps the order in which entries were added** (section 2). *Recommended.* It costs a little memory.
6. **`finish ()` for writers**, since `close ()` cannot throw (section 4). *Recommended.*
7. **Two marks, `@native` and `@unsafe`** (section 10). *Recommended.*
8. **Separate memory for what C gets**, always in tests and debug builds, and in release builds for the modules that ask for it (section 10). *Recommended.*
9. **`Matrix.multiply` gives the same everywhere, and `Blas.multiply` is fast** (section 9). *Recommended.* The other way is only the fast one.
10. **The demonstration comes after step 5**, and not after the whole library. *Recommended*, since it shows early what is missing.

**Decided already:** the library comes before a demonstration, input and output, the network and encryption are part of it, wrappers are fine, science is
considered, `int128` and `uint128` have operators, and no class has any.
