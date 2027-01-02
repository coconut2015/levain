# The library

**Status: decided, and nothing here is built.** What the user has decided is at the end. The details are proposals, which the steps can still change. The examples use the
syntax of [syntax.md](syntax.md), and details of each class can still change when it is written.

It covers what a program gets from Levain besides the language: collections, texts, files, the network, time, logging, encryption, and
numerical calculations.

## The idea

**Write in Levain what shows what the language can do, and wrap what others have proven for decades.**

| | Examples | Why |
|---|---|---|
| **Written in Levain** | Collections, texts, JSON, logging, `Decimal` | They can be proved, run without a border to C, and are the best test of the language |
| **A thin wrapper around the operating system** | Files, sockets, the clock | There is no other way |
| **A wrapper around a known library** | Encryption, TLS, compression, SQLite, BLAS | Years of work are in them. Encryption is never written by ourselves, since a mistake there is dangerous and looks like nothing |

**As large as the libraries of C and C++, with the names of Java.** The library of the JDK is too large to follow. What C and C++ have is about what a program needs, and the network and encryption come on top. A class that Java has too
gets the name from there, and its functions as well, as long as they mean the same. Where Levain has to differ, this file says so.

| C and C++ | Levain |
|---|---|
| `<vector>`, `<array>`, `<algorithm>`, `<optional>` | `T[]`, `T[SIZE]`, their functions, and `T?`. They are there already |
| `<unordered_map>`, `<unordered_set>` | `HashMap`, `HashSet` |
| `<map>`, `<set>` | `TreeMap`, `TreeSet` |
| `<deque>`, `<queue>`, `<stack>` | `ArrayDeque`, `PriorityQueue` |
| `<string>`, `<sstream>`, `<charconv>`, `<format>` | `String`, `StringBuilder`, `int64.parse`, `Format` |
| `<cstdio>`, `<fstream>`, `<iostream>` | `Files`, `FileChannel`, `InputStream`, `OutputStream`, `BufferedReader`, `BufferedWriter`, `print` |
| `<filesystem>` | `Files`, `Path`, `DirectoryStream` |
| `<chrono>`, `<ctime>` | `Duration`, `Instant`, `ZonedDateTime`, `Stopwatch` |
| `<random>` | `Random`, `SecureRandom` |
| `<cmath>`, `<complex>` | `Math`. No complex numbers for now |
| `<cstdlib>` | `Program`, `Process` |
| `<thread>`, `<mutex>`, `<atomic>`, `<future>` | [threads.md](threads.md) |
| `<regex>` | the module `regex` |
| `<locale>` | left out. `unicode` has what programs need of it |
| sockets, OpenSSL | `Socket`, `ServerSocket`, and the modules `crypto` and `ssl` |

Rules for all of it:

1. **Each public function has a contract** that says what it needs and what it promises, as far as Levain can say it. What a caller got wrong is an
   error. What can go wrong in the world is an exception.
2. **What is public uses getters and setters**, as `getMessage ()` does.
3. **Nothing is hidden**: no copy, no conversion and no default that matters. A function that has to choose takes the choice as an argument with a name.
4. **The same input gives the same result on every computer.** Where a library cannot promise that, its documentation says so in the first
   sentence. Section 9 has the one large exception.
5. **What waits can be stopped**, as [threads.md](threads.md) says, if the operating system can interrupt it. The network, pipes and processes can. Reading a file on a disk
   cannot: a task stops right after it.
6. **No function takes a time limit**, since `tasks within` is one for everything. The exception is a `release ()`: nothing stops in it, so **no `release ()` of the library waits for
   somebody else**. It gives up what is not finished, and a function before it, such as `close ()`, does it properly.
7. **Memory of Levain comes from the current context.** What a wrapped library keeps behind a handle comes from `malloc`. It does not count for the limit of a context, and the
   documentation of the class says so.

## 1. Three places: `system`, `std` and other modules

**Decided:** `system` has what the language itself needs. What most programs use is in `std`. What is large, or wraps somebody else's library, is a module of its own.

| Module | What is in it | Changes with |
|---|---|---|
| **`system`** | What the compiler knows or what belongs to the basic types: arrays, `String`, `Iterator`, `Comparable`, `Hashable` and `Hasher`, `Exception` and `Error`, `Releasable`, `Transaction`, `Task`, `Context`, `SharedContext`, `MessageQueue`, `Duration`, `Math` | the language |
| **`std`** | `HashMap` and the like, files, the network, and other useful classes | its own pace, as the goal |
| **Modules of their own** | `ssl`, `zlib` and others | their own pace |

**What is in `std`:**

| Directory | Classes |
|---|---|
| `std:collections/...` | `HashMap`, `HashSet`, `TreeMap`, `TreeSet`, `ArrayDeque`, `PriorityQueue` |
| `std:text/...` | `StringBuilder`, `Format` |
| `std:numbers/...` | `Decimal`, `BigInteger`, `BigDecimal` |
| `std:io/...` | `InputStream`, `OutputStream`, `BufferedReader`, `BufferedWriter`, `Console` |
| `std:files/...` | `Path`, `Files`, `FileChannel`, `DirectoryStream` |
| `std:network/...` | `Socket`, `ServerSocket`, `DatagramSocket`, `InetAddress`, `Connector`, `PlainConnector`, `HttpClient`, `HttpServer` |
| `std:time/...` | `Instant`, `ZonedDateTime`, `Clock`, `Stopwatch` |
| `std:utils/...` | `Random`, `SecureRandom`, `Program`, `Process` |
| `std:log/...` | `Log` |
| `std:json/...` | the classes of section 8 |

```
import std:collections/HashMap
import std:files/Files
import system:Iterator
import system:Math
```

**The goal is that `std` changes without the compiler.** A mistake in `HashMap` should not need a new compiler, and a new compiler should not change `HashMap`. So it is made in a way that it can leave at any time:

- **It throws only exceptions, and never makes an error.** Like any other module, it can have a `requires`. If a caller breaks that, the check of the language makes the `ContractError`, and not the library.
- **It can do nothing that other modules cannot.** Nothing in the compiler knows its classes, and it cannot call what only `system` can. A class for which the compiler needs to know the name belongs into `system`.
- It has a directory and a module file of its own, `library/std`, and its tests run with `levain test`.
- **For now it comes with the compiler**, and a program imports from it without naming it in its module file. Later it gets versions, and a program names the one that it wants, as for any dependency.
- It needs the operating system and nothing else. Like `system`, it needs no `unsafe` line as long as it comes with the compiler.
- Only what a program uses is compiled, so a large `std` costs nothing.

**Modules of their own:**

| Module | What it is | Needs |
|---|---|---|
| `crypto` | Encryption, hashes and keys | OpenSSL (`libcrypto`) |
| `ssl` | Secret connections with TLS, which is the new name of SSL | OpenSSL (`libssl`), `crypto` |
| `ssh` | Commands and files on another computer | libssh2, `crypto` |
| `zlib` | Compression as in gzip and zip | zlib |
| `zstd` | Newer compression, which is faster and smaller | zstd |
| `sqlite` | | SQLite |
| `unicode` | Upper case, sorting and encodings for all languages | ICU |
| `regex` | Regular expressions, written in Levain | |
| `csv` | Tables as text, with other separators too. Written in Levain | |
| `xml` | Documents piece by piece, or as a tree, as for JSON. Written in Levain | |
| `blas` | Calculates with vectors and matrices, section 9 | BLAS |
| `lapack` | Solves systems of equations and the like, section 9 | LAPACK, `blas` |

Each is in a repository of its own, made by the same people, and a program names it in its module file as any other one:

```toml
unsafe = ["crypto"]

[dependencies]
crypto = { git = "https://example.com/levain-crypto", commit = "...", hash = "sha256:..." }
```

- **Decided: each of them that wraps a library is thin, and wraps only one**, since not every program needs it. OpenSSL has two libraries, and so there are two modules: who only hashes a file needs no `ssl`.
- **Decided: `regex`, `csv` and `xml` need no foreign library, and are modules of their own all the same**, so that they change on their own.
- **`xml` never opens a file or an address that a document names, and expands no entities that a document defines.** The best-known attacks use these two. It is tested against Expat. Schemas and XSLT are left out.
- So a program that only sorts numbers does not need OpenSSL to be installed.
- A hole in OpenSSL can be closed without a new version of the compiler or of `std`.
- The `unsafe` line shows a reviewer at once which foreign code a program relies on.

**Where a wrapped library comes from:**

| | Linux | macOS |
|---|---|---|
| OpenSSL, libssh2 | the system | Homebrew, since macOS has none to build with |
| BLAS, LAPACK | OpenBLAS from the system | Accelerate, which is a part of macOS |
| zlib | the system | the system |
| zstd | the system | Homebrew |
| ICU | the system | Homebrew, since macOS hides its own |
| SQLite | built in, as its authors recommend | the same |

- **This is an exception to "exact versions only"** of [modules.md](modules.md), and on purpose: a hole in OpenSSL is closed by an update of the system, or of Homebrew. Each module says which version it needs at least,
  and checks that when it is used for the first time.
- **SQLite is the exception from that**: it comes with its module, in an exact version, so a hole in it needs a new version of the module.
- ICU has its version in the names of its functions. So a program with `unicode` has to be built again for another ICU.
- Correct rounding for `Math` (section 3) is the only foreign code of others in `system`, and comes with the compiler. How large it is, and whether it runs everywhere, has to be checked first.
- Windows follows when Levain runs there.

**Licenses count.** What a program is linked with must not force its own source to be open. So a library under the GPL is out.

## 2. Collections

| Class | What it is |
|---|---|
| `HashMap<K, V>` | Finds a value by its key |
| `HashSet<T>` | Each value once |
| `TreeMap<K, V>` | Sorted by key, also for "all from here to there" |
| `TreeSet<T>` | Each value once, sorted |
| `ArrayDeque<T>` | Adds and takes at both ends, for a queue or a stack |
| `PriorityQueue<T>` | Always gives the smallest one first |

```
import std:collections/HashMap

class Words
{
    /// How often each word is in the list.
    static HashMap<String, int64> count (const String[] words)
    {
        HashMap<String, int64> counts = HashMap<String, int64> ()
        for (const String word in words)
        {
            const int64 before = counts.getOrDefault (key: word, other: 0)
            counts.put (key: word, value: before + 1)
        }
        return counts
    }
}
```

- **`get (key)` requires that there is one**, and hands out a part of the map without a copy. So a mistake is an error at that line. `containsKey (key)` asks before that, and `getOrDefault` has
  a value for when there is none.
- **`find (key)`, which gives a part of the map or `null`, has to wait.** A result with `&` cannot be `null` today. It would save the second search after `containsKey`, so it is on the list in section 11.
- **A `HashMap` promises no order**, as in Java and C++. Few programs need one, and a `TreeMap` has one. But going through it gives the same order in each run and on each computer, so a program and its tests always give the same result. That costs
  nothing: the entries are in one array without gaps, next to the table of hashes, and `remove` moves the last one into the gap. If programs need the order in which entries were added, they can get a `LinkedHashMap` later, which is the name in Java.
- **Nobody can slow down a server with chosen keys.** The hash function has a random start for each program, which even equal numbers from a class cannot get around, see below. Since the order does not depend on
  the hash, a program still does the same each time.
- `TreeMap` is a B-tree in arrays, so it needs no class that contains itself. **Its keys have the order**, with the interface `Comparable`. A lambda for it, as `sort` has one, would have to
  be kept in the map, which is not possible. Who needs another order uses a small class as the key. `String` is in the order of its bytes. `PriorityQueue` does the same. `put` gives nothing back, and not the old value as in Java, since a result cannot be ignored.
- **A map cannot change while somebody goes through it.** The reference checker finds that when compiling, where Java throws an exception.

**A key of a `HashMap` needs an interface.** Numbers, `bool`, `char`, enums and `String` have it built in. A class says so:

```
import system:Hasher

template <T>
public interface Hashable
{
    const bool equals (const T other) const
        never throws

    /// Gives the hasher all fields that 'equals' compares.
    void addTo (Hasher hasher) const
        never throws
}
```

**This is not as in Java**, where a class calculates a `hashCode`. Here it does not calculate the number itself. The `Hasher` comes from the map and has its random start, so a class is protected as a text is. For a text or an array it also adds the length, so `"ab", "c"` and `"a", "bc"` differ. Nobody but the map can read
the result, since it is another one in each run. That equal keys add the same cannot be
written as a contract of one object. It is in the documentation, and `levain test` gets a function that checks it for a list of values.

**Containers can be in each other**, such as a `HashMap<String, int64[]>` or a `HashMap<String, TreeMap<int64, String>>`. Storing and reading works today. An inner one should change in its place, as in
`orders.getMutable (name).append (order)`, without a copy. That works since arrays
in arrays can change in place (section 11).

**The contracts need a word for what is in a map.** The prover sees an object as a plain value, but does not know what a map means. At first, only the
size and `containsKey` are in the contracts: after `put (key, value)`, `containsKey (key)` holds, and `size ()` is at most one larger. More comes
when programs need it.

## 3. Texts and numbers

| | |
|---|---|
| `StringBuilder` | A text of many parts, in one array that grows |
| `text.split (separator)`, `trim ()`, `startsWith`, `endsWith`, `indexOf`, `contains`, `replace`, `substring (from, to)` | By bytes, which is right for UTF-8 if the text that is looked for is whole |
| `a.compareTo (b)` | The order of the bytes, for sorting and `TreeMap`. Done, since `String` is `Comparable` |
| `text.toUpperAscii ()`, `toLowerAscii ()` | Only `a` to `z`. Other letters depend on the language, and stay as they are |
| `int64.parse (text)`, `float64.parse (text)` | Throws `NumberFormatException`. Done for all integer types |
| `int64.tryParse (text)` | `null` if it is no number. Done for all integer types |
| `Format.fixed (x, digits: 2)`, `Format.hex (n)`, `Format.padLeft (text, width: 8)` | One function for each form, for `float64` and `int64`. Other numbers are converted by the caller. No text with signs such as `%5.2f`, which a compiler would have to understand |

- **A cut in the middle of a character is an error** in `substring`, so a `String` is always valid UTF-8.
- **Bytes become a text only by a check**: `String.fromBytes (bytes)` throws `CharacterCodingException`. It is no `IOException` as in Java, since a text in memory has nothing to do with files.
- `float64` is written with as few digits as give the same number again, and read exactly. Both are known algorithms, and give the same on every computer.
- **A number has only digits, with a `-` or `+` in front of them or without.** Spaces, `_` and `0x` are refused, so nobody has to guess what a text means. An unsigned type has no `-`, also not for `-0`.
- **The exception does not have the text in its message**, since it can come from a stranger and be long. Who throws it further can add that.
- Upper case for all languages, sorting for people, and other encodings need large tables. They come later, in a module `unicode` around ICU.
- Regular expressions come in the module `regex`, which is the first demonstration of Levain.

**Numbers:**

- `int128` and `uint128` are types of the compiler with operators, like `int64`.
- `Decimal`, then `BigInteger` and `BigDecimal`, are classes with functions, as [syntax.md](syntax.md) describes. They have no operators.
- **`Math` is in `system`**, and has `sqrt`, `sin`, `exp`, `log` and the like for `float64`. Those for `float32` have names of their own, such as `sqrt32`, since no two functions have one name. The functions of the operating system differ in the last digit from one computer to the next, which
  would break the rule that floating point gives the same result everywhere. So they come from a library that rounds exactly, such as CORE-MATH, which is built in. Its
  license allows that. The speed is measured first. If it is much slower, a fast version gets a name of its own.

## 4. Input, output and files

**All that reads or writes bytes has one of two interfaces:**

```
public interface InputStream : Releasable
{
    /// Reads at least one byte, and waits for it. 0 only at the end.
    const int64 read (uint8[] buffer)
        requires buffer.length > 0
        ensures result >= 0 and result <= buffer.length
        throws only IOException
        changes only this, buffer
}

public interface OutputStream : Releasable
{
    /// Writes all of it.
    void write (const uint8[] bytes)
        throws only IOException
        changes only this

    /// Hands on what is still kept. More can be written after it.
    void flush ()
        throws only IOException
        changes only this

    /// Writes what is still kept, and closes it. It is closed after an exception too.
    void close ()
        ensures this.isReleased ()
        ensures (throws IOException) this.isReleased ()
        throws only IOException
        changes only this
}
```

Files, connections, memory and compressed data have them, so a function that reads a format works with each of them, and a test gives it bytes from
memory. They are `Releasable`, since otherwise nobody could release a file under this name. For bytes in memory, `release ()` does nothing else than to note it. The exceptions of compression and
TLS inherit from `IOException`, since nothing else can come out of these functions.

| Class | |
|---|---|
| `Path` | Names a file. `resolve`, `getParent`, `getFileName`, `normalize`. It asks nobody whether the file exists, and keeps the bytes, since a file name does not have to be valid UTF-8 |
| `Files` | All that is done with a path. Whole files: `readString`, `readAllBytes`, `readAllLines`, `writeString`, `write`. Open ones: `newBufferedReader`, `newBufferedWriter`, `newInputStream`, `newOutputStream`. And `exists`, `size`, `delete`, `move`, `copy`, `createDirectory`, `createDirectories`, `createTempFile`, `list` |
| `FileChannel` | An open file that is read and written at any position |
| `DirectoryStream` | The files in a large directory, one after the other |
| `BufferedReader`, `BufferedWriter` | Lines and texts in UTF-8 |
| `Console` | Reads what somebody types, and writes what `print` cannot: `write`, `writeError` |

**Decided: `print` stays as it is, in no class, and `Console` has the rest.** `print` takes any number of values of different types, which no Levain function can, and the compiler knows it for contracts.

| | |
|---|---|
| `print (...)` | A line to the normal output |
| `Console.write (text)` | The same output, without a new line at the end |
| `Console.writeError (text)` | A line to the error output |

Both functions of `Console` take one text and follow the rules of `print`: what they write is there at once, they are no place where a task stops, and no contract can call them. A program whose results
another program reads needs `writeError`, to keep its messages apart from them.

**Decided: files follow the design of Java**, in its newer form with `Path` and `Files` (`java.nio.file`), and with its names. C# names files with a text, and has the functions in `File`, `FileInfo` and `FileStream`. There is no class `File`: in
Java it is an old one that only has a name, and everywhere else it is an open file.

```
static const int64 countLines (const Path path)
    throws only IOException, CharacterCodingException
{
    BufferedReader reader = Files.newBufferedReader (path)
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

- **All are `Releasable`**, so the end of the block releases them.
- **Decided: three functions for a writer, and each does one thing.** The first two are those of Java:

  | | What it does | Can it throw? |
  |---|---|---|
  | `flush ()` | Hands on what is still kept. The writer stays open | yes |
  | `close ()` | Writes the rest and closes the file. All is complete after it | yes |
  | `release ()` | Runs by itself at the end of the block. If the file is still open, closes it, and drops what was not written. After `close ()` it does nothing | no |

  `release ()` cannot throw, since it also runs when there is an exception already. But writing the rest can fail, for example if the disk is full, and then somebody has to hear of it. Not calling `close ()` after an exception is right, since nobody
  wants the half file then. **If it is forgotten, the last bytes are missing.** So the compiler should report a writer that gets to the normal end of its block without it. How is open.
- **Each function takes a `Path`**, and a program writes `Path ("data.txt")`, which is `Path.of` in Java. Nothing is converted by itself, and there are no two functions with one name. A name from `Files.list` that is not valid UTF-8 can be opened as any other, and `getText ()` throws `CharacterCodingException` for it. In Java that is `toString ()`, which cannot throw.
- **`Files.replaceString (path, text)`, which Java does not have, gives the old file or the new one, and never half of it**, also if the computer loses power. It writes a new file with a random name in the same directory, gives it
  the rights of the old one, waits until it is on the disk (`fsync`, and `F_FULLFSYNC` on macOS), renames it, and waits for the directory. If anything fails or stops it, the new file is deleted. For a link, the file behind it is replaced. This is
  the form that a program should use for its own data.
- A loop `for (const String line in reader)` is not possible, since an `Iterator` never throws. Whether there is a second interface for that is open.
- **The first part of a `transaction` can open files for reading, and read them.** Writing, connecting and whatever else cannot be taken back should be an error there. Today's rules do not find that, since a file that was opened in the block
  is not from outside. They need to know which functions do something outside of the program, see section 11. `complete` can only set variables, so a file is written after the block.

**Exceptions:** `IOException` with `getPath ()` and `getCode ()`, and below it those that programs treat in a different way: `NoSuchFileException`,
`FileAlreadyExistsException`, `AccessDeniedException`, `DiskFullException`.

## 5. The network

| Class | |
|---|---|
| `Socket` | A `InputStream` and a `OutputStream` |
| `ServerSocket` | Waits for connections |
| `DatagramSocket` | Single packets |
| `InetAddress` | An address, also found by a name |

```
static const String ask (const String host, const String question)
    throws only IOException, CharacterCodingException
{
    Socket socket = Socket.connect (host: host, port: 80)
    socket.writeText (question)
    const String answer = socket.readText (max: 65536)
    socket.close ()
    return answer
}
```

```
tasks within Duration.seconds (5)
{
    const Task<String> task = start Main.ask (host: host, question: request)
    const String text = task.get ()
    answer = copy (text)
}
```

- **Each wait for the network can be stopped**, so a server that ends does not hang at a silent client. The operating system cannot interrupt looking up a name, so a thread of the runtime does that, and the task only waits for it. If the task
  stops, nobody wants the answer any more, and the thread ends when it comes.
- `release ()` of a connection never waits. `close ()` sends the rest, waits until all is sent, and closes it. `shutdownOutput ()` only says that nothing more comes, so the answer can still be read.
- At first, a task that waits needs a thread. Step 7 of [threads.md](threads.md) changes that, and programs stay the same.
- How a connection that a loop has accepted goes to a new task is open there. Until that is decided, a `MessageQueue` takes it to a worker.
- **`SocketException` is an `IOException`**, with `ConnectException` below it. `UnknownHostException` is an `IOException` of its own, as in Java.

**HTTP is in `std:network`, and HTTPS is the same code with another connection.** HTTPS is HTTP through TLS, and TLS needs OpenSSL, which `std` must not need. So the client only knows an interface:

| | Where | What it makes |
|---|---|---|
| `Connector` | an interface in `std:network` | A `Connection`, which is an `InputStream` and an `OutputStream` |
| `PlainConnector` | `std:network` | A `Socket`, for `http://` |
| `TlsConnector` | the module `ssl` | A `TlsConnection`, for `https://` |

```
TlsConnector connector = TlsConnector ()
HttpClient client = HttpClient (connector: connector)
```

- **A `Connector` is `Releasable`**, since a `TlsConnector` keeps something of OpenSSL. So it gets a name first, and is then handed over to the client, which releases it.
- **The caller always says which one.** There is no default, so nobody sends a password without encryption by accident, and a reviewer sees `PlainConnector` at once. It is right behind a proxy, on the same computer, and in tests.
- **The address has to fit.** A client with a `PlainConnector` refuses `https://`, and one with a `TlsConnector` refuses `http://`, both with an exception before anything is sent.
- A server gets its connections in the same way, from a `ServerSocket` or from a `TlsServerSocket` of `ssl`.

**More about HTTP:**

- The client and the server are written in Levain, for HTTP/1.1 at first. Parsing what strangers send is where C has most of its holes, and where contracts and
  checked indexes help most.
- HTTP/2 and 3 are large. If a program needs them soon, a wrapper around a known library comes first.
- **Limits from the start**: for the size of headers, for the number of connections, and for how long a client can take to send a request. A program has to give the one for bodies.
- **Two readers must never understand a request in two ways.** One with both `Content-Length` and `Transfer-Encoding`, or with either of them twice, is refused. So attackers cannot hide a second request in the first one.
- A line end in the value of a header is an error, so nobody can add headers through a text.
- The client follows no redirect by itself. If a program asks for it, passwords and cookies never go to another host, and `https` never becomes `http`.

## 6. Encryption

The module `crypto` wraps the encryption of OpenSSL, and `ssl` its TLS. **Both need version 3.0 or later.** Many Linux systems in use, such as Ubuntu 24.04 and Debian 12, have 3.0, which has no Argon2 and no AES-GCM-SIV.
So the methods below are those that 3.0 has. Newer ones can follow, since all results say how they were made.

**It offers what a program wants, and not what the library has.** Most holes come from a right algorithm that is used in a wrong way:

| A program wants | Function | What is taken care of |
|---|---|---|
| Keep data secret | `Cipher.encrypt (data, key, belongsTo: id)`, `decrypt` | AES-256-GCM, with a key of its own for each message: HKDF makes it from the key and a long random number, so no nonce can come twice with the same key. All of that is chosen inside. Changed data is found, and throws `DecryptionException`. `belongsTo` ties the data to its place, so nobody can move it to another record |
| The same for large files | `CipherWriter`, `CipherReader` | In numbered pieces, so that none can be left out, moved or cut off at the end |
| Store passwords | `Password.hash (text)`, `matches`, `needsNewHash` | scrypt with a salt, and with N = 2^17, r = 8, p = 1. That takes 128 MB for each, so the wrapper raises the limit of OpenSSL, and a server has to limit how many run at once. The result says how it was made, so old ones still work after a change |
| A key from a password | `SecretKey.fromPassword (text, salt)` | scrypt, and not a plain hash |
| Several keys from one | `key.derive (purpose: "cookies")` | HKDF |
| Compare files | `Sha256.hash (bytes)` | Its documentation says that it is not for passwords |
| Show that a message is from somebody with the same key | `Hmac.sign`, `Hmac.verify` | `verify` takes the same time for each wrong answer |
| Show who wrote something | `Signature.sign`, `verify` | Ed25519 |
| A secret connection | `TlsConnection.connect (host, port)` | TLS 1.3, or 1.2 with only those methods that have ECDHE and AEAD. The certificate and the name are always checked |

- **The first byte of all that is encrypted says how**, so a later version can use another algorithm and still read the old data.
- **Old methods are not there**: no MD5, no SHA-1, no ECB. Who has to read old data needs another module, with a name that says so.
- **A key is a class `SecretKey`**, which is `Releasable`. Its bytes are never in Levain memory, but behind a handle, and `release ()` overwrites them. It cannot be copied, printed or logged. `SecretKey.generate ()` makes one, and `SecretKey.load (path)` and `store (path)` keep one in a file
  that only its owner can read, all without the bytes in Levain. A password that was
  typed is a `String`, which nobody overwrites. `Console.readPassword ()` gives a `SecretText` for that, with the same rules.
- **Whom TLS trusts:** on Linux the certificates of the system, and on macOS the check of the system itself, which also knows what a user has marked as not trusted. OpenSSL alone would not. A test gives its own with `trusting: testCertificate`, and then only that one
  counts. There is no way to turn the check off.
- **Whether a certificate was revoked is not checked**, as in most programs. The documentation says so.
- **The contracts cannot say that something is secure.** They say sizes and states. The tests use the official test values of each algorithm.
- **Somebody who knows encryption should review this module** before others rely on it. AI and people who only read contracts are not enough here.

## 7. Time, random numbers and the program itself

- **`Duration`** is a length of time. It is in `system`, since `tasks within` needs it. **`Stopwatch`** measures one, with a clock that never goes back. **`Instant`** is a point in time in UTC, to store and to log, and **`ZonedDateTime`** is what people write, with a `ZoneId`. They are classes of
  their own, so nobody adds seconds to milliseconds.
- The rules for time zones change, and come from the computer. So a `ZonedDateTime` can differ between two computers, and its documentation says so.
- **`Clock`** is an interface, and a test gives its own. The limits of `tasks within` use the real one.
- **`Random (seed)`** gives the same numbers on every computer. There is no version without a seed, since a test that fails once could not be
  repeated. `Random.fromSystem ()` takes one from the operating system, and `getSeed ()` tells it. Its algorithm has a name and never changes: another one would be another class.
- **`SecureRandom`** is for keys, tokens and whatever nobody must guess. It comes straight from the operating system. It is next to `Random` in `std`, so that nobody takes `Random` for that.
- **`Program`** has the arguments as bytes, and variables of the environment. As texts, `main` gets the arguments, and it returns the exit code. `Process` starts other programs:
  - The arguments are an array, and never a line for a shell. The program is a path, or a name that is looked up in `PATH` if the caller asks for it.
  - It gets the variables of the environment only as far as the caller says, and none of our open files. So all files and connections of the library are opened in a way that no other program inherits.
  - `release ()` kills it if it still runs, and does not wait. `waitForEnd ()` comes before that.
- **A program that is asked to end** with SIGINT or SIGTERM stops the tasks of `main`, as `stop ()` does. So files are closed, and each `finally` runs. This belongs into [threads.md](threads.md).
- Arguments, variables and file names can be any bytes. They throw `CharacterCodingException` if somebody wants a text from this class and they are none. In the arguments of `main`, such a byte is `U+FFFD`.

## 8. Logging and JSON

**`Log`** is described in [exceptions.md](exceptions.md): levels, places to write to, and log4j as the model. New here:

- A message is a text that the caller builds. A lambda that is only run if the level is on saves that: `LOG.debugLazy (() => Main.describe (order))`. It has a name of its own, since no two functions have one name.
- Each line has the time, the level, the class and the task.
- **Decided: by default, a line is written at once, by the one who logs, as `print` does.** So the last lines before a crash are there, and they are the ones that matter. It follows the rules of `print`: it is no place where a task stops, and it can
  stand in a `synchronized` block. This answers what [exceptions.md](exceptions.md) has left open. A slow disk makes the program slower.
- **Several tasks can log at once, without a lock.** The level of a logger is an `Atomic`, so it can change while the program runs. A line goes to the file in one piece, which is opened for adding at the end, so lines never mix. Other settings are
  only read when the program starts.
- A destination that a program writes itself has `never waits` in its interface. So it cannot use a file or the network directly, and hands lines to a task of the program. `Log` itself writes through an `@unsafe` function that promises `never waits`, as `print` does.
- **Decided: writing in the background is a setting**, for all loggers or only some, as in log4j. A program that logs a lot turns it on, and no code that logs changes.
  - A thread of the runtime writes the lines, as another one looks up names (section 5). It is no task, since a task belongs to a `tasks` block, and then the program would have to start it. Finished lines go to it in a queue of a fixed size, outside of all contexts. At a normal end of the program, all that is in the queue is written first. After a crash, those lines are lost.
  - **`warn` and `error` are still written at once.** So such a line can come before older ones that are in the queue, and its time tells.
  - **If the queue is full, `info` and below are dropped**, and a line says how many. Log4j waits by default, but whoever logs can be in a `synchronized` block, where nothing waits.
  - The first version of `Log` only writes at once.
- Logs are for a file or the error output. Sending them over the network is the job of another program.

**JSON** is in `std:json`. Its API is that of [cookjson-cpp](https://github.com/coconut2015/cookjson-cpp), with the same names, and there are the same two ways.

The **tree** has all of a document in memory:

```
const JsonValue root = JsonValue.parse (text)
const JsonValue items = root.get ("items")
const JsonValue item = items.at (0)
const JsonValue number = item.get ("id")
const int64 id = number.getInt64 ()
```

Each step can throw, so each has a name. `findPointer ("/items/0/id")` does all of them at once.

The **pull parser** gives one event after the other, and keeps nothing:

```
static const String readName (JsonReader reader)
    throws only IOException, JsonException
{
    String name = ""
    reader.next ()
    while (reader.getEvent () == Event.KEY_NAME)
    {
        const String key = reader.getString ()
        reader.next ()
        if (key == "name")
        {
            name = reader.getString ()
        }
        else
        {
            reader.skipValue ()
        }
        reader.next ()
    }
    return name
}
```

`JsonWriter` writes piece by piece:

```
writer.startObject ()
writer.writeKey ("name")
writer.writeString ("lamp")
writer.writeKey ("price")
writer.writeFloat64 (12.5)
writer.endObject ()
writer.close ()
```

What stays the same:

- **The classes** `JsonValue`, `JsonArray`, `JsonObject`, `JsonReader`, `JsonWriter` and `Event`, with the same events.
- **Reading**: `hasNext`, `next`, `getEvent`, `getString`, `getDouble`, `isIntegralNumber`, `skipValue`, `skipObject`, `skipArray`, `getDepth` and `getLocation`. `JsonValue.read (reader)` reads a part into memory.
- **Trees**: `getType`, `isNull` and the like, `getArray`, `getObject`, and `set`, `add` and `remove` of an object. They take a `JsonValue`, such as `JsonValue.fromInt64 (3)`. An object keeps its order. `findPointer`, `setPointer` and `removePointer` are for paths such as `/items/0/id`.
- **Writing**: `startObject`, `startArray`, `writeKey`, `writeRaw`, `toJson`, and the options for indents and digits.
- **Rules**: RFC 8259, with the same options for comments, trailing commas and `NaN`. Integers of 64 bits are exact. A tree has at most 1000 levels, unless the program says otherwise.

What has to differ, and why:

| cookjson-cpp | Levain | Why |
|---|---|---|
| `root["items"][0]` | `root.get ("items")`, and then `items.at (0)` | No class has operators, no two functions have one name, and a call that can throw is a whole value |
| `finish ()` | `close ()` | It checks that nothing follows, or that all is complete, and closes. That is `close ()` everywhere in the library |
| `getInt<int> ()` | `getInt32 ()`, `getInt64 ()` and so on | A call of a template function cannot name the type today |
| `write (value)`, `write (key, value)` | `writeKey (key)`, and then `writeString (value)`, `writeInt64 (value)` and so on | No two functions have one name. `startObject` and `startArray` come after a `writeKey` too |
| `while (reader.next () == Event::KEY_NAME)` | `next ()` gives nothing, and `getEvent ()` tells the event | A call that changes something cannot be a part of a condition, and a result cannot be ignored |
| `find (key)` gives `nullptr` | `has (key)` and then `get (key)` | A result cannot be a part or `null` yet (section 11) |
| `push_back`, `erase` | `add`, `remove` | The names of Java |
| `parseJson`, `readValue` | `JsonValue.parse`, `JsonValue.read` | Each function is in a class |
| Sources and outputs as template parameters | `InputStream` and `OutputStream` | The reader takes a whole block at a time, so there is one call for each block. How fast that is will be measured against cookjson-cpp |
| UTF-16 | bytes that are converted before | A `String` is always UTF-8 |
| Allocators | none | The context of the caller does that |
| `getError ()` with `JsonError` | `getProblem ()` with `JsonProblem` | Names that end in `Error` are for errors |
| `JsonError::IO` | `IOException` | It comes from the file, and not from JSON |
| `JsonError::STATE` | an error, through a `requires` | A value without its key, or `next ()` after the end, is a mistake in the program |

- **What is in a document is never an error, but a `JsonException`**: a missing key, a text in place of a number, or a number that is too large. It comes from outside, so a program has to expect it. `getLocation ()` has the line and the column.
- The tests of cookjson-cpp are used for it too.
- A tree that can change needs arrays inside arrays that change in place, as containers do (section 2).

Filling objects by themselves waits for annotations that are processed when compiling.

## 9. BLAS and LAPACK

**Decided: there is no module `science`, and what ships with Levain has no class for a matrix.** There is a module `blas` and a module `lapack`, as interfaces to the libraries of these names.

- **There is no official matrix.** Each library has its own: uBLAS of Boost has classes, and BLAS and LAPACK take an array of numbers with the sizes next to it. A module of somebody else can have a class, on top of these two.
- **Both are wrapped as they are**, for an array in one piece with the number of rows and columns. LAPACK wants it column after column.
- **The sizes are in the contracts**: `requires a.length == rows * columns`. Where the prover can follow them, a mistake is found before the program runs. Everywhere else it is an error at that call, and not a
  wrong result.
- Only `float32` and `float64` for now. Complex numbers, Fourier transforms and the files of NumPy and HDF5 are not planned.

**BLAS breaks the fourth rule.** Each version of it adds in another order, often also with each number of threads, so the last digits differ. The documentation of these functions has to say so.

GPUs are left out for now.

## 10. Wrapping C

[unsafe.md](unsafe.md) has the rules, and the library is their first large user. Here are two additions. The first one is decided, and the second one proposed.

**Decided: two marks in place of one.** Many C functions only calculate, such as those of `Math`. If they have the same mark as `memcpy`, people stop looking at it.

| | For | What is believed |
|---|---|---|
| `@native` | Functions that only calculate | The same arguments always give the same result. It touches nothing else, never waits, never throws, and always returns |
| `@unsafe ("reason")` | All others | What its contract says, see [unsafe.md](unsafe.md) |

- **`@native` needs no reason**, since it is always the same one: the function only calculates.
- **The types alone do not decide it.** `close (number)` and `kill (process, signal)` only take numbers too, and are as `@unsafe` as it gets. So is the clock, since it gives another result each time.
- The compiler checks that a `@native` function only has numbers, `bool`, `char` and enums. The rest is a promise, but a much simpler one.
- A contract can use a `@native` function, and a task can call it. This answers two of the open limits in [unsafe.md](unsafe.md) for the simple case.
- The list in the module file, `unsafe = [...]`, is for both, since a program has to know which foreign code is in it. `levain query unsafe` shows them apart.

**Separate memory for what C gets.** An array or a text for an `@unsafe` function can be copied into memory of its own, with a page right behind it that nobody can touch. Writing past the end
stops the program at that place, and not somewhere else later. What may change is copied back.

- **Tests and debug builds do it always.** A right function does the same as before, so this is no difference between debug and release builds.
  A wrong one is found.
- **Release builds do it for the modules that ask for it**, since it costs a copy and some microseconds for each call: `isolated = ["images"]` in the
  module file of the program.
- **It is no wall.** A wrong pointer can still reach everything, and so can a library that keeps one. Only a process of its own stops that, and it could come later.
- An array is at the end of its page, but it has to be aligned. So some bytes can be between both, which get a pattern that is checked after the call. Writing in front of it is checked in the same way.
- What is `const` is on a page that nobody can write, so breaking that promise stops the program too.
- It is for arrays of numbers and for texts. Objects and arrays of texts are not copied.
- What can change is copied back on each way out, also after an exception. So a right function does the same with and without it.
- This memory is outside of the contexts, and does not count for their limits.

## 11. What the language needs first

| Needed | For | State |
|---|---|---|
| `SharedContext`, `MessageQueue`, time limits | servers | [threads.md](threads.md), steps 2 and 3 |
| `@unsafe`, `NativeHandle` | files, the network, and all wrappers | [unsafe.md](unsafe.md), steps 1 and 2 |
| The limits of `@unsafe` that have no name yet: several tasks can call it at once, the same arguments give the same result, it does nothing outside of the program | without the first one, no task can read a file. The last one keeps writing out of a `transaction` | open in [unsafe.md](unsafe.md) |
| `changes only` | the interfaces for reading and writing | done |
| Constructors | `HashMap<String, int64> ()` | built |
| A template that asks for an interface | keys of a `HashMap` and a `TreeMap` | done ([syntax.md](syntax.md), section 9) |
| A result that is a part of `this`, or `null` | `find` | not designed |
| `Releasable` in arrays and as `T?` | a list of connections | not designed |
| A `T[]` in an array that changes in place, also in a field of an element | tables, and an array as the value in a map | built ([syntax.md](syntax.md)) |
| Results that are a part of an argument, and slices that change | a row or a block of a large array | not designed |
| A program that is asked to end stops the tasks of `main` | servers | not designed, belongs into [threads.md](threads.md) |
| Functions of number types that are written in Levain | `int64.parse` | built for integers, as `system:Integers`. Those of `float64` come with step 2 |
| `exists` as the name of a function. It is a word for contracts today | `Files.exists` | not designed, small |

A class that contains itself is not needed for the library, since trees can be in arrays. Programs still want it.

## 12. Tests and documentation

- **Each public function has tests**, also for each exception. `levain test` with coverage shows what is missing.
- **All that reads what strangers send gets random input** for some hours before a release: JSON, HTTP, `parse`.
- **Each wrapper runs with the sanitizers**, as [unsafe.md](unsafe.md) says.
- Each class has a page in `docs_src/library`, whose examples are tests.
- **What is public can change until version 1.0** of Levain. After that, a change that breaks a program is a new version of its module.

## Steps

Each step is one pull request or a few. Steps 1 to 6 of [threads.md](threads.md) come before all of them, and so do steps 1 to 3 of [agents.md](agents.md). Its step 7, tasks that cost no thread, comes together with the network.

1. **What the language needs**: arrays in arrays that change in place (done), constructors (done), `changes only` (done), templates that ask for an interface (done), functions of number types in Levain (done), then a part or `null` as a result, and `Releasable` in arrays. Each that is not designed gets a design of its own first.
2. **Texts, `TreeMap`, `TreeSet`, `PriorityQueue` and `ArrayDeque`.** They need no C. `int128` comes here too.
3. **`@unsafe` and `@native`**, with the limits that are open and the separate memory. `Math`, the clock and `SecureRandom` are the first users, and then `HashMap` and `HashSet`, which need a random start.
4. **Files**, input and output, `Console`, `Program`, `Process`, time and random numbers.
5. **`Log`**, JSON, and the module `csv`.
6. **Decided: a small demonstration**, which is the module `regex` and a search tool like `grep` on top of it. It shows what is missing before more is built.
   - **The algorithm is that of Ville Laurikari**: an automaton with tags, which remembers where each group begins and ends in one pass over the text. So the time only grows with the length of the text, whatever the pattern is.
   - It follows all states at once, and builds a DFA from that for speed, up to a limit. There are no backreferences, since nobody knows how to do them in that time. At first, classes of characters are only those of ASCII.
   - **It is tested against TRE**, the C library of the same author: both get the same patterns and texts. Where they have different rules, such as which of several matches counts, the tests say so. Backreferences and matches that only fit roughly, which TRE also has, are left out. No program needs TRE.
   - **The search tool is the own ripgrep of Levain**, as decided on 2027-01-01: it looks through a directory with several tasks, and is measured against ripgrep, which is hard to reach.
   - The goal is that the search is `never errors`. TRE had holes where a pattern damages memory, so this shows what the checks are worth. The speed of both is compared too.
7. **The network**, with the end of a program by a signal, then HTTP, and `crypto` and `ssl`, which make it HTTPS.
8. **`sqlite`, `zlib`, `zstd`, `ssh`, `xml` and `unicode`.**
9. **`Decimal`**, `BigInteger` and `BigDecimal`.
10. **`blas` and `lapack`.**

Steps 7 to 10 do not depend on each other. So their order can change with what is needed most.

## Decided

All of these were decided by the user:

- **Three places:** `system` has only what the language needs, with `Math`. `std` has collections, files, the network with HTTP, logging, JSON and what is useful, and will change without the compiler one day. All else is in
  modules of its own: thin ones, each for one library, such as `ssl`, `zlib`, `ssh`, `blas` and `lapack`, and `regex`, `csv` and `xml`, which are written in Levain.
- **Size and names:** as large as the libraries of C and C++, with the names of Java. Files follow the design of Java too. JSON has the API of cookjson-cpp.
- `std` throws only exceptions, and no errors.
- `close ()` completes and closes, and `release ()` closes what is still open, without completing it.
- A `HashMap` promises no order.
- `Math` rounds exactly. Its speed is measured before it is built, and if it is much slower, a fast version gets a name of its own.
- `int128` and `uint128` have operators, and no class has any. No class for a matrix ships with Levain.
- **C:** two marks, `@native` and `@unsafe`. What C gets has separate memory: always in tests and debug builds, and in release builds for the modules that ask for it.
- **Wrapped libraries come from the system**, with its updates, and not in an exact version, but for SQLite. OpenSSL has to be 3.0 or later.
- **Encryption** has no old methods and no way to turn off a check.
- HTTP is written in Levain.
- **`print` belongs to no class.** `Console.write` writes without a new line, and `Console.writeError` to the error output.
- **A log line is written at once**, and in the background if a program asks for it.
- **A small demonstration comes midway**: our own `regex`, tested against TRE. The large one comes after the library.
