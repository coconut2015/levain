# Syntax

**Status: steps 1 to 3 are done**: the new form of what exists, facts in place of bodies, and passing without copies.
The rest is decided, but not there yet. `docs_src/` describes the language as it is. Modules, libraries and the database
are in [modules.md](modules.md).

Everything here is **decided**. What still needs a design of its own is under "Not designed yet".

## The idea

- **C and C++ are the model.** What this file does not mention is as in C++, and it says where Levain
  differs. Names are as in Java.
- **A line shows what it does and what it costs.** AI writes the code, so a longer line costs nothing,
  and something hidden costs every reviewer.
- **Nothing forces a cost that C++ does not have**: no boxing, no lookups by name, no hidden copies.
- **The compiler infers facts, and people write limits.**

A class, as a first look:

```
import bank:TooLittleException

public class Account
{
    public static const int64 MAX_BALANCE = 1000000000000

    const uint64 id
    int64 balance

    public const uint64 getId () const
    {
        return this.id
    }

    public const int64 getBalance () const
    {
        return this.balance
    }

    public void transferTo (Account other, const int64 amount)
        requires amount > 0
        requires other.getBalance () <= MAX_BALANCE - amount
        ensures  this.getBalance () == old (this.getBalance ()) - amount
        ensures  other.getBalance () == old (other.getBalance ()) + amount
        throws only TooLittleException
    {
        if (amount > this.balance)
        {
            throw TooLittleException (message: "too little", missing: amount - this.balance)
        }
        this.balance -= amount
        other.balance += amount
    }
}
```

```
ada.transferTo (&bob, 30)
```

**Decided: a call that can throw looks like any other one**, as in C++ and Java. The compiler knows which exceptions can come, and
`throws only` and `never throws` limit them. Before, such a call had `try` in front of it. A call that can throw is still a
statement of its own, or the whole value after `=` or `return`.

## 1. Style

**Decided:**

- Four spaces, no tabs. One statement on each line. An opening brace goes on its own line.
- A space before `(` in declarations, calls and after `if`, `while`, `for`, `switch` and `catch`. None
  inside of the parentheses, and none before `[`.
- Names as in Java:

| What | Style | Example |
|---|---|---|
| Classes, annotations, enums | `UpperCamelCase`, abbreviations as words | `Account`, `HttpServer` |
| Functions, variables, fields, parameters, directories | `lowerCamelCase` | `checkAmount` |
| Constants and the values of an enum | `UPPER_CASE`, two characters or more | `MAX_BALANCE` |
| Plain values that are built in | lower case | `int64`, `bool`, `char` |

- **One space before and after each operator** with two sides: `a + b`, `total += 5`, `x == y`, `a ? b : c`,
  `(a, b) => a`. A new line can take the place of a space. There is none between an operator with one side
  and its value: `-x`, `~a`, `++i`, `i++`, `&ada`.
- No space before `,` and one after it. The same holds for the `:` of an argument, as in `from: &ada`.
- No spaces around `.`, and none in types: `Queue<int64>`, `int64[]`, `Account?`.

**Decided: the compiler enforces all of this.** Another style is an error that says how to write it.

For names, the parser needs it too: the letters tell it whether a line such as `Account a = ...` is a
declaration. A name of two characters or more without a small letter is a constant, as `MAX` and `V2`. Any
other name with a capital first is a type, as `T` and `Account`.

## 2. Types

**All of this is decided**, except for what is marked under Text.

| Today | New |
|---|---|
| `i8` to `i64`, `u8` to `u64` | `int8` to `int64`, `uint8` to `uint64` |
| `f32`, `f64` | `float32`, `float64` |
| `str` | `String` |
| `none` | `null` |
| `bool`, `T?` | the same |
| `[T]` | `T[]` |

`null` is only for a type with `?`, such as `int64?` or `Account?`. An `Account` is never `null`, and the
compiler asks for a test before an `Account?` is used, as today. So `null` cannot crash a program, unlike in
C++ and Java.

- The type comes before the name, as in C++.
- Each declaration has its type. There is no `auto`: AI writes the type, and a reviewer never
  has to look it up.
- A `T[]` is called an array, not a slice as in the documents of today. A slice is a view of
  another array in Go and Rust, and a `T[]` owns its elements.

### Text

**Decided:** `String` is a class, so it has a capital, as in Java. It is immutable, so it is shared without
`copy`. `StringBuilder` is for text that is put together piece by piece:

```
StringBuilder builder = StringBuilder ()
for (const String line in lines)
{
    builder.append (line)
}
const String text = builder.toString ()
```

With `String.concat` in the loop, each round would copy the whole text so far. The builder grows like an
array, and `toString ()` copies its text once.

**Decided:** a `String` is always valid UTF-8. Anything else comes in as bytes and is converted. There are
two lengths, `text.byteLength` and `text.charLength ()`, and none that is only called `length`.

**Decided:** `text[i]` is a byte, a `uint8`, with `i` from 0 to `text.byteLength - 1`. It can be read but not
changed. A character can have several bytes.

**Decided:**

- `byteLength` is stored, so it is a field. `charLength ()` goes through the whole text, so it is a
  function. It counts Unicode code points: 3 for `"né!"`, which has 4 bytes.
- `String.concat (a, b)` in place of `a + b`, since it allocates memory.
- `\n`, `\t`, `\"`, `\\` and `\u{e9}`. Any other escape is an error. (Today its backslash is lost.)
- The conversions are functions with the encoding in their name, such as `String.fromUtf8 (bytes)` and
  `String.fromUtf16LittleEndian (bytes)`, from a `uint8[]`. They throw an exception if the bytes are not
  valid, and never put another character in their place. `text.toUtf16LittleEndian ()` goes the other way.

#### Characters

**Decided:** a `char` is a Unicode character (a *scalar value*) and has 32 bits, as `char32_t` in C++. A single byte is a
`uint8`.

```
for (const char c in text.chars ())
{
    ...
}
```

- **`text.chars ()` does not convert the text to UTF-32.** It gives an iterator, which is only the text and a
  position. `next ()` reads the 1 to 4 bytes of one character and moves on, like `iconv`. It allocates
  nothing, and since the text is valid, there is no exception to handle.
- `'A'` fits its place, as the number 5 does. Where a `char` is expected, it can be any character. Where a
  `uint8` is expected, it has to be ASCII: `text[0] == 'A'` is right, and `text[0] == 'é'` is an error.
- `==` and `!=` compare two characters, and `<` is only for numbers, as for texts: `uint32 (a) < uint32 (b)`.
- `char (x)` for a number is an error if there is no such character, as for the halves of a pair in UTF-16. So each
  `char` can be put into a `String`. `uint32 (c)` gives the number.
- UTF-8 and UTF-16 are built in. Other encodings come with a library, which can use `iconv`. It also has to
  handle input in pieces, where a character can be cut in half.

## 3. What can change

**Decided: what is not `const` can change.** There are no pointers or references to choose from. Only
`const` makes a difference.

| | Can change | Cannot |
|---|---|---|
| Variable | `int64 fee = 0` | `const int64 before = 5` |
| Parameter | `Account other` | `const Account other` |
| Field | `int64 balance` | `const uint64 id` |
| The object of a method | `void add (const int64 item)` | `const int64 size () const` |

**Decided: a call writes `&` in front of each argument that the function can change**, and only there.
The object before the dot has none: `queue.add (5)` changes `queue`, as every C++ programmer expects.
Nothing can be changed in two ways at once, so `ada.transferTo (&ada, 30)` is an error, as today.

**Decided: a parameter without `const` is changed for the caller too**, also if it is a number. In C++ this
would be `int64&`:

```
public static void addFee (int64 amount)
{
    amount += 5
}
```

```
int64 total = 100
Fees.addFee (&total)            // total is 105
```

A `const` number is passed in a register, as in C++.

**Decided: what is public uses getters and setters**, such as `getBalance ()`, above all where that costs nothing. Others never depend on
a field then, so it can still change. A public field needs a reason, such as a measured cost. Within a module AI decides, and a field is fine. The
compiler does not enforce this.

**Decided: a missing `const` is an error, except where it is public.** If something never changes, the
compiler asks for `const`:

| | Never changes, and has no `const` |
|---|---|
| Local variable | error |
| Parameter, or the object of a method, if the function is not public | error |
| The same in a public function | allowed, since a later version may change it |
| Field that is not public | error |
| Public field | allowed, since other modules may change it |

For a public function, the signature is a promise. If it got its `const` now and lost it later, each call in
other modules would need another `&`. Passing something on with `&` counts as a change, and so does the `release
()` at the end of a block. A function that overrides another one, or belongs to an interface, has the
signature that is asked for, so nothing is missing there.

**Decided: a copy is always written.** If one of the two can change, `Account b = a` is an error that says to
write `copy`:

```
Account b = copy (a)
```

Then `b` is an object of its own, and a change of it never shows in `a`. The same holds for storing an object in
a field or an array. A new object needs no `copy`, as in `Account a = Account (id: 1, balance: 100)`. Numbers,
bools, enums and text do not need it either.

**Decided:**

- **`const` covers everything that an object owns**, also the elements of its arrays. In C++, a `const`
  method can hand out a reference that changes what the object points to. Here that is an error.

### Handing out a part of an object

**Decided:** `Account&` is a result that is still a part of the object, as in C++. `Account` is a new one that
belongs to the caller:

```
public Account& accountAt (const int64 index)
    requires 0 <= index
    requires index < this.accounts.length
{
    return &this.accounts[index]
}
```

```
bank.accountAt (3).deposit (5)
Payment.pay (from: &bank.accountAt (3), to: &bob, amount: 5)
```

The `&` after a type is for results, for the elements in a `for`, and for the fields described below. A parameter
does not need it, since `const` says everything there.

**Decided:**

- **`const Account&`** hands out a part for reading, without a copy. The method can be `const`, and its body
  has `return this.accounts[index]`, without `&`, since nothing can be changed.
- `Account account = bank.accountAt (3)` is an error that says to write `copy`, since it would be a second
  name for a part of the bank. A part that can change is only used in the statement that calls the function.
- **What an `Account&` hands out belongs to `this`, and to nothing else.** A parameter or a local variable is an
  error, since the caller would not know what changes. What `this` refers to with a field such as
  `Queue<T>& queue` counts as its own, since nobody else can use it in that time.
- `const Account account = bank.accountAt (3)` is fine if the result is a `const Account&`. Then `account` refers
  to the bank, with the rules below.
- **A change that is lost is an error.** If `createAccount` returns a new `Account`, then
  `bank.createAccount (3).deposit (5)` changes an account that nobody keeps. This is only so if the function
  returns nothing: in `Parser (text).parse ()` the result is what matters. A result that refers to the
  object is an error too, since the object is gone at the end of the line.
- **Such an object changes only if its arrays are its own.** `Shape.wrap (marks).change ()` is an error, since the
  new object can share `marks` with others. What a function returns counts as shared, also if it is not, since
  only its signature is known here. `copy (Shape.wrap (marks)).change ()` and `Shape (marks: [3]).change ()` are
  fine, and so is an object whose arrays are all in `const` fields, such as a cursor over an array.
- **It holds the whole object until the statement ends.** Nothing else in the statement can use `bank`,
  so `Payment.pay (from: &bank.accountAt (i), to: &bank.accountAt (j), amount: 5)` is an error: `i` and
  `j` can be equal. The compiler goes by the variable, `bank`, so this also works for a library without
  source.
- For now, a method with `Account&` only hands out the part. It changes nothing itself, and cannot print or throw, so
  the order in which a statement does things never matters.
- A method with `Account&` is not `const`, since its caller can change the object. After the statement the
  prover forgets what it knew about `bank`, except for what is proved to be another part.

### Referring to something without a copy

Two names for one object are safe only if neither can change it, and if both are gone before the object is. So
the compiler knows for each name that is no copy which variables it refers to.

**Decided:** a field that refers to an object of someone else has `&`, as in C++: `const Queue<T>& queue`. Without the
`&`, the object has a queue of its own.

**Decided:**

- There are four ways to get such a name: a `const Account&` as a result, an element in a `for`, a parameter, and
  a field with `&`.
- **A field without `const`, such as `Queue<T>& queue`, can change what it refers to.** It is the only name for it
  then: as long as the object with the field is used, nothing else can change or even read the queue. Such an
  object cannot be copied. It is made with `&`, as in `(queue: &this, position: 0)`. After that the prover forgets
  what it knew about the queue.
- **As long as anything that refers to a variable is still used, the variable cannot change** in any other way, and
  cannot go away. This is passed on: if `first` comes from `iter`, and `iter` refers to `queue`, then `first` refers to
  `queue`, also when `iter` is not used any more.
- **An object with such a field is only made new**, and is a local variable or a result. It cannot be put into an
  object, an array or an exception that exists already. So a function can never keep what it was given, except by
  `copy`, and its result says what it refers to.
- Nothing can refer to an object that has no name, as in `const Account a = Bank.load ("db").accountAt (3)`. The
  bank would be gone at the end of the line, so this is an error.
- An element that can change, as in `for (Account& account in accounts)`, is gone at the end of each round.
  Nothing can refer to it after that.

### Freeing before the context ends

**Decided:** there is nothing to write. A text or an array is freed as soon as nothing refers to it any more, and the
`@context` releases what is left at its end. Without this, a loop that replaces a text would keep each old one until
the end of the block.

- **References are counted**, in a header of 16 bytes in front of each text and array. The counter needs no lock, since
  a context belongs to one thread. Literals have none.
- **An array that can change has one owner**, so its counter stays at 1. An array with `const` and a text can be shared.
- **Parameters and elements of a loop do not count.** They are C++ references, which is safe since nothing changes while
  another name for it is used. Only a text can be replaced while a function still reads it, through another argument.
  Then the call keeps it.
- **A name that only looks at a text borrows it.** `const String name = item.name` does not count if nothing can change
  `item` up to the last use of the name. Rust checks the same, but there people have to write it.
- **The last use of a name hands its text over**, as in `names[j] = name`.
- **At the end of a `@context` block**, what its variables have is not freed one by one.
- It never depends on a proof.
- There are no cycles, since an object cannot refer to one that can change and that is kept. What brings them
  later, such as handles, has to be designed so that it stays that way.

First, the compiler worked out alone what could be freed, without counters. That was as fast, but it kept each text in an
object or with a second name, and the rules were so subtle that the reviews found two programs in which a text was freed
too early. With counters this is a property of two C++ classes. The measurements, in seconds and MB:

| Program | without counters | with counters |
|---|---|---|
| Report of 300,000 accounts | 0.07 s, 48 MB | 0.09 s, 31 MB |
| Replacing the text of an object 20 million times | 0.06 s, 1223 MB | 0.08 s, 1 MB |
| Reading 100 million objects with texts | 0.14 s | 0.14 s |
| Swapping texts in an array 100 million times | 0.26 s | 0.28 s |
| 2000 contexts with 5000 texts each | 0.02 s | 0.04 s |
| Prime numbers, with arrays only | 0.04 s | 0.04 s |

Without borrowing and handing over, reading took 0.17 s and swapping up to 0.9 s. Most of what is left is the time to
free memory, which did not happen before.

### Classes whose objects never change

**Decided:** `@immutable` in front of a class or an interface, as `String` is one. Everything in such an object is `const`, and the
compiler checks it. So a `copy` in the same context only counts one more for the arrays in it, and for the object
if it has `virtual` functions.

```
@immutable
class Article
{
    const String title
    const String[] words
}
```

- **Everything has to be `const`**, also what a field has inside. A `SharedContext` or a `Link` in a field is not possible, unlike with `@shared`.
- **`copy` is still written.** It says that the value goes somewhere else, and in another context it is a real copy. So
  the counters need no lock, unlike those of `shared_ptr` in C++ and `Arc` in Rust.
- **Small objects stay where they are**, without a header of their own. Only their arrays are shared. An object of 48 bytes is copied
  faster than it is found through a pointer, and an array of them stays in one piece.
- **Whoever inherits from it or implements it has to be it too.**
- The compiler could find such classes itself. But then a new field without `const` would make each `copy` slow somewhere else, and nobody would
  see why. With the annotation, that is an error in the class.

Copying an object with an array of 1000 numbers 3 million times took 0.3 s, and takes less than 0.01 s with `@immutable`.

### What an array can do

**Decided:** a `T[]` can do what `std::vector` and `Vec` of Rust can, so that nobody has to write it again. The names
are from C++ and Java.

| | Levain | C++ | Rust |
|---|---|---|---|
| Length | `values.length` | `size` | `len` |
| Room before it has to grow | `values.capacity` | `capacity` | `capacity` |
| Make room, or give it back | `reserve (count)`, `shrinkToFit ()` | the same | `reserve`, `shrink_to_fit` |
| Add one, or all of another array | `append (value)`, `appendAll (others)` | `push_back`, `insert` | `push`, `extend` |
| Add in the middle | `insert (index: 0, value: x)` | `insert` | `insert` |
| Take off the last one | `removeLast ()` | `pop_back` | `pop` |
| Take one out, and keep the order | `removeAt (index)` | `erase` | `remove` |
| Take one out, and put the last one in its place | `removeSwap (index)` | none | `swap_remove` |
| Take out several | `removeRange (from: 2, to: 5)` | `erase` | `drain` |
| Make it shorter, or empty | `truncate (length)`, `clear ()` | `resize`, `clear` | `truncate`, `clear` |
| Make it longer with one value | `resize (length: 10, value: 0)` | `resize` | `resize` |
| Set all elements | `fill (value)` | `std::fill` | `fill` |
| Exchange two, or turn it around | `swap (i, j)`, `reverse ()` | `std::swap`, `std::reverse` | `swap`, `reverse` |
| Look for a value | `contains (value)`, `indexOf (value)` | `std::find` | `contains`, `position` |
| Read a part without a copy | `slice (from: 2, to: 5)` | `std::span` | `&values[2..5]` |
| With a function | `sort (less)`, `removeIf (test)`, `binarySearch (value, less)` | `std::sort`, `std::erase_if`, `std::lower_bound` | `sort_by`, `retain`, `binary_search_by` |

- The three `remove` functions for one element give it back, and `indexOf` gives an `int64?`.
- `from` is the first index, and `to` the one after the last, as in the header of a `for`.
- An index that does not exist, or a `removeLast ()` on an empty array, is an error unless it is proved that it cannot
  happen. The prover knows the new length after each of them, and the elements where that is simple.
- `slice` gives a `const T[]&`, with the rules for a reference: the array cannot change while the slice is still used.
  So the pointers that are wrong after a `push_back` in C++ do not exist here.
- A slice does not keep its array. So it cannot be returned, become a field or an element, or be what a field with `&`
  refers to. It can be a name, an argument, or what a loop goes through. If the result of a function can keep an
  argument, that argument cannot be a slice.
- `values[0]` and `values[values.length - 1]` are the first and the last element, without functions of their own.
- `sort`, `removeIf` and `binarySearch` are written in Levain, as `system:Arrays`. So they are checked and proved like all
  other code, for each lambda. `std::sort` would write outside the array if `less` contradicts itself.
- `sort` is not stable, as in C++, and allocates nothing itself. `binarySearch` gives the index of the first element that is
  neither less nor greater, as an `int64?` like `indexOf`.
- `insert`, `removeRange` and `resize` need the names of their arguments. `swap (i, j)` does not, since the order does not
  matter.
- `truncate (length)` is an error if the array is shorter already, since `resize` is there to make it longer.
- A function that takes out an element is a statement or the whole value of one, as any call that changes something.

**Decided: `values.reserve (count)`** makes room for `count` elements in total, as in C++ and not in addition, as in
Rust:

```
int64[] found = []
found.reserve (limit / 2)
```

- It is only about speed. The length and the elements stay the same, and `append` may still go past `count`.
- It does nothing if there is room already. A negative `count` is an error.
- It counts as allocating, for `never allocates` and `@noAlloc`. An `append` after it does too, since the
  compiler does not keep track of the room.
- Without it, a full array doubles its room, starting with 8 elements, or grows in place if it can.

### Arrays in arrays

**Decided:** an array that can change has its inner arrays for itself, at any depth and in the fields of its elements. So they
change in their place, as in `table[i][j] = 1`, `table[i].append (1)` and `rows[i].cells.clear ()`:

```
int64[][] table = array (rows, array (columns, 0))
table[1][0] = 5
```

- **What goes in is new or a `copy`.** An array with `const` could be shared before, but then a change would also be seen
  there. To count and copy at the first change, as Swift does, would be a hidden copy.
- **`array (count, value)` makes a copy for each element**, if the value has arrays. In Python, all rows would be the same one. `fill` and `resize` do
  not do that, and do not work for such elements. Who needs them can add one element after the other.
- **What is taken out was only in there**, so it needs no `copy` to change.
- Two rows that one call changes are compared, as all elements are. Those of `rows[i].cells` and `rows[j].cells` are not, so that is an error.
- The prover treats the whole as one value, and so it knows that the other rows stay the same.

### Arrays with a fixed length

**Decided:** the elements of a `T[SIZE]` are in the variable or the object itself, so it follows the rules for objects and
not those for a `T[]`, whose elements can have several names:

- Another place for it needs `copy`, unless neither of the two can change.
- It never allocates, and lives as long as the variable. Its elements can still have memory of a context, as a new text
  does. So a part made with `slice` cannot leave the function.
- `[a, b, c]` needs as many values as the length, and `array (SIZE, value)` makes all the same.
- A variable can have 65536 values in itself, with those of the objects and arrays inside, since a stack only has a few
  megabytes.
- Two elements that one call changes have to be of the same array, or in different fields. Those of `rows[i].cells` and
  `rows[j].cells` could be the same, and nothing compares them.
- It can do what does not change the length: `fill`, `swap`, `reverse`, `contains`, `indexOf` and `slice`.
- **As in C++, the first brackets are those of the outer array.** `int64[ROWS][COLUMNS]` has rows, and its elements are
  `cells[row][column]`. The same holds for `T[]` and `T[max]`: an `int64[][3]` is any number of `int64[3]`. A `?` ends
  the group, so an `int64[2]?[3]` has 3 elements that can be `null`.

### Arrays with a cap

**Decided:** a `T[max]` never gets longer than its cap, which can be any value, also one that is only known when the
program runs:

```
int64[max] found = array (max: limit)

if (found.length < found.maxLength)
{
    found.append (value)
}
```

- **All of the room is made at once**, so `append` never allocates and never moves an element. It can be used where
  memory is not allowed, unlike an `append` after `reserve`. The cost is that the memory is taken even if few
  elements come, so a large cap that is only for safety is better checked with the length of a `T[]`.
- **Going over the cap is an error**, unless it is proved that it cannot happen, as with the `if` above. If a full array
  is normal, the program tests for it.
- **`found.setMaxLength (count)`** changes the cap later. A larger one allocates and can move the elements. One below
  the length is an error, since it would lose elements. An `int64[max] found = []` starts with a cap of 0. With elements
  in it, the cap is their number.
- The cap stays with the array, so a function that takes a `T[max]` can ask for `maxLength`. `levain facts` shows which
  functions can change it.
- **It is a type of its own.** If each `T[]` could have a cap, each `append` could be an error. There is no silent
  change from one to the other: `array (max: limit)` and `appendAll` copy the elements.
- It can do all that a `T[]` can, except `reserve` and `shrinkToFit`, which `setMaxLength` replaces.

| Type | Length | Room |
|---|---|---|
| `T[SIZE]` | fixed when compiled | in the variable itself |
| `T[max]` | up to a cap that is set when the program runs | made at once |
| `T[]` | any | grows |

## 4. Classes

**Decided:**

- A file is one class, and nothing is inside another class. Every function is in a class.
- `public` is on each class, field and function. The rest can be used in the whole module.
- A function without an object is `static` and called with its class: `Math.max (a, b)`.
- Fields and functions of the same object are always written with `this.`, as in `this.balance` and
  `this.getBalance ()`. A call with nothing in front of it is one of the few built-in functions.
- **Each function of a class has its own name**, also if the parameters differ. So there is no overloading, and a class
  has one constructor at most. A name always says which function runs, and it is also what `levain query` takes.
  Other ways to make an object get names, such as `File.open`. An `override` has the name of what it replaces.
- For now, a `static` field has to be `const`. One that can change would be a global variable, such as a
  counter of objects. A field of a singleton takes its place, as described below.
- There is only `class`, and no `struct`. In C++ they differ in what is public by default, and here that is
  always written.

**Decided:**

- **There are no destructors.** Memory goes with its `@context`, and the rest is released as described below.
- `static const` makes a constant of a class, and it is written without the class inside of it.

### Making objects

**Decided:** a class can have a constructor, as in C++:

```
public class MyButton : Widget
{
    const String text

    public MyButton (const String text) : Widget (width: 100, height: 20)
    {
        this.text = text
    }
}
```

```
MyButton button = MyButton (text: "OK")
```

So the base class sets its own fields, also those that are private in another module.

**Decided:**

- There is no `new`, since an object is a value and not a pointer.
- **Each field is set exactly once before `this` is used for anything else.** Otherwise it is an error, so no
  half-finished object is ever seen.
- **In a constructor of a class with `virtual` functions, `this` is only used for its fields.** It cannot be passed
  on, and none of its functions can be called, also not through others. The class that inherits has not set its
  own fields yet. In C++ this calls the function of the wrong class.
- If a constructor throws an exception, the fields that are made already and have a `release ()` are released.
- A constructor can have contracts and throw exceptions: `File file = File ("data.txt")`.
- **A class without a constructor** is made with all of its fields by name: `Account (id: 1, balance: 100)`. A
  missing one is an error. Only code that can see all of the fields can do that.
- A static function such as `File.open` can make objects too, where a name says more.
- **A field gets its value in a statement of its own, outside of any `if` or loop.** So everybody sees from where the object is
  there. What depends on something is a variable first.
- After that, `this` is an ordinary object, and fields without `const` can change. Before that, they can only be read.
- A constructor has no `return`.
- If a base class has a constructor, each class that inherits from it has one.
- Not built: constructors of exceptions, of singletons of classes that have a field with `&`, and where releasing the class or its base class needs a function without a body.

### Releasing

**Decided:** if a class has the interface `Releasable`, in either of the two ways of section 9, its `release ()` is
called by itself at the end of the block that the object belongs to:

```
{
    File file = File.open ("data.txt")
    ...
}
```

`file` is released at the last brace, also after an exception, a `return` or a `break`. Several objects are released
in the reverse order, as in C++.

**Decided:** `release ()` can also be called by hand, and more than once. If the object is released already, it does
nothing. The class has its own flag for that, so an object can also be opened again.

**Decided:** the interface asks for the flag:

```
public interface Releasable
{
    const bool isReleased () const
        never throws

    void release ()
        never throws
        ensures this.isReleased ()
}
```

```
public class File : Releasable
{
    int32 handle

    @overrides
    public const bool isReleased () const
    {
        return this.handle < 0
    }

    @overrides
    public void release ()
    {
        if (not this.isReleased ())
        {
            System.close (this.handle)
            this.handle = -1
        }
    }

    public void reopen (const String path)
        requires this.isReleased ()
    {
        ...
    }
}
```

- **The end of the block always calls `release ()`**, whatever happened before, unless the object was handed
  over with `return`. So a file that was released and opened again is released too. The compiler has no flag of its
  own, which would miss that.
- A function that needs an open file has `requires not this.isReleased ()`, so using a released one is an error, or
  proved to be impossible.
- **Each object has one owner.** It cannot be copied, since each copy would release the same file, and its
  variable cannot get another object. It can be passed to a function, and stays with its owner.
- `return file` hands it over to the caller, who then releases it. That is how `File.open` works.
- A class with a `Releasable` field has to be `Releasable` too. After its own `release ()`, the fields are released.
- **If a class is `Releasable`, its base class has to be too**, and each interface after the `:` as well. Otherwise a
  `FileWidget` could be used as a `Widget`, which can be copied and is never released. So a GUI has a `Widget` that
  is `Releasable`. An interface can have others after a `:`, as in `interface Clickable : Releasable`.
- `copy` of such an object is an error. The same holds for each class that has one as a field.
- **An object is handed over to a field by its name**: `return Holder (file: file)`, or `Holder holder = Holder (file:
  file)` in the block of `file`. The name is gone then. `Holder (file: File.open (path))` is an error, since nobody
  would release the file if a later argument fails.
- The arrays of such an object are its own, as for a class with `virtual` functions, and a result needs a name.

#### A class that only contains such objects

**Decided:** only what holds something from outside, such as a file, has to say how it is released.
A class that only *contains* such objects gets both functions from the compiler:

```
public class Copier : Releasable
{
    const File source
    const File target
}
```

This is the same as if somebody had written:

```
    @overrides
    public const bool isReleased () const
    {
        return this.source.isReleased () and this.target.isReleased ()
    }

    @overrides
    public void release ()
    {
    }
```

The body is empty since the fields are released after it in any case, the last one first, as said above.

**The fields that count** are those that the object owns and whose class is `Releasable`, also the ones that it inherits. One
with `&` belongs to somebody else. It is not released today, and does not count here either. The same fields decide whether
there is a default, what `isReleased ()` says, and what is released.

- **`Releasable` is still written at the class**, or comes from its base class or an interface, in each way that works
  today. So everybody sees that its objects have one owner and are never copied. The message for a class without it says
  that nothing more is needed.
- **All ways out are covered as for a `release ()` that somebody wrote.** It runs after a `return`, an exception and an
  error, and if releasing one field has an error, the others are released all the same.
- **All checks are those of a function that somebody wrote.** If the class has an invariant that does not hold any more
  when a field is released, that is an error at the end of `release ()`, and it counts for `never errors`.
- **Whoever writes `release ()` can leave out `isReleased ()`**, for example to print something first. As in every `release
  ()`, that is only right if the object is not released yet, since it can run twice:

```
    @overrides
    public void release ()
    {
        if (not this.isReleased ())
        {
            print ("closing")
        }
    }
```

- The fields are released after `release ()`, also if it has an error. `this.isReleased ()` works there also after an error
  that has left the object in the middle of a change, as `ways-out.md` (https://github.com/coconut2015/levain/pull/53)
  says. So no `isReleased ()` can rely on the invariants of its class, as no `release ()` can. Other functions of the
  object do not work there.
- The other way round is a mistake: a class with an `isReleased ()` of its own has something else that has to be released, and
  only its own `release ()` can do that. That is so too if it inherits a default `release ()` and adds no field that counts.

**There is no default where it would hide that something stays open.** Then whatever is missing has to be written, as today:

| Class | What the message says |
|---|---|
| No field counts | write `release ()` and `isReleased ()`, since the compiler cannot know what has to be released |
| It has a `NativeHandle` ([unsafe.md](unsafe.md), not implemented yet), also an inherited one, and one of the two is missing | write both, since the compiler knows nothing about the handle. In a class below, those of the class with the handle count, if they still fit |
| It inherits a `release ()` that somebody wrote, and adds a field that counts | write `release ()`, since it replaces the one of the base class, and only a person knows what that did |

A number that stands for something open, such as a port, looks like each other number. The compiler cannot warn about it,
and `NativeHandle` is there for that.

**With inheritance:**

- Whether others can inherit from a class is decided by the functions that somebody wrote. If they can, a function that
  the compiler writes is `virtual`, and otherwise not. So a default never makes a class one that others can inherit
  from. What somebody wrote stays as it is. So a class below it that has to replace a function which is not `virtual` is
  a mistake, as today.
- **Each of the two is decided by itself.** If a class adds a field that counts, a function that the compiler wrote is
  replaced by a new one for all fields, and one that somebody wrote is not. So below a `release ()` that somebody wrote,
  the class has to write its own, as today, and can get a new `isReleased ()`. An `isReleased ()` that somebody wrote stays,
  as today.
- If it adds no such field, it keeps what it inherits.
- **In another module it works too**, also with fields that are not public there. The new function asks each field, and the
  fields of the base class are released after those of the class below, as today. A compiled library will only tell whether
  the compiler wrote the two, and not which fields it has. Then the new one asks the function of the base class.
- **A function without a body, as in `virtual void release () = 0`, stays one.** Whoever writes it wants each class below
  to say how it is released. So neither this class nor one below gets a default in its place, and somebody has to write
  it.
- An abstract class without such a line gets a default like any other, and an interface gets none.

**The prover knows as much as for a function that somebody wrote**, and nothing more. There is no contract with the names of
the fields, since those may not be public, and a field can have a class that others replace.

Both functions can be seen where the class and the interface can be seen. `levain query` shows that the compiler wrote them,
and coverage does not count them.

It changes no program that is right today.
- `release ()` cannot throw, since nobody could catch the exception. What can throw comes before, in a
  function that is called by hand, such as `file.close ()`.
- **It is not called `close ()`**, since that writes the rest and can throw in Java, as everybody knows it. So
  that name stays free for it. Before, the interface was `Closeable` with `close ()` and `isClosed ()`.

### Singletons

**Decided:** a class marked `@singleton` has one object in the whole program, and everybody gets it from `getInstance`. It
is made by the first call, and how that is set up is the work of the compiler:

```
@singleton
public class Global
{
    int64 requests

    public static Global& getInstance ()
    {
        return Global (requests: 0)
    }
}
```

The body runs once. Each later call gives the same object without running it.

**Decided: there is no other object of the class.**

- The mark belongs to the class and not to a function. The function always has the name `getInstance`, so whoever reads a
  call knows what it is.
- Only the `return` of `getInstance` can write `Global (...)`, and `copy` of the object is an error. Its fields can be
  copied.
- No array, `?`, field or result has the class as its type, since that would hold a second one. A field can refer to it, as
  in `Global& global`, and a parameter is the object itself. A variable can only name one that nobody can change.
- Nothing inherits from the class, since an object of the other class would be a second one. So what an object of the class
  can do is always known.
- **It has no other type under which it could be copied.** So it can have interfaces with `@implements`. A base class, or an
  interface after the `:`, has to be `Releasable`, since what is released is never copied.
- To share an object of another class, such as one from a library, a singleton has it as a field.

**Decided: it is global.** There is one object for the whole program, and not one for each thread, task or `@context`. If
several threads make the first call at once, one of them makes the object and the others wait for it.

**Decided: it always uses the global context**, which exists once and as long as the program, and never that of a
`@context` block around the call. What is stored in it later from inside a `@context` block has to be copied, as for
any variable outside of the block.

**Decided: it can change, but its memory stays** until the program ends. So `global.requests += 1` works, and the object
itself needs no counter of references. A text or an array in a field that gets another one is freed as everywhere else.

**Decided: nobody sees one that is not finished.** In Java, another thread can get an object before its fields are
written, since the writes can change their order. Here the compiler writes this code, so nobody can get it wrong:

- The object is published after the function has returned it, with a *release* write, and each call reads it with an
  *acquire* read. Who sees the object sees all that was written into it before.
- One thread makes it, and the others wait. Once it is there, a call needs no lock.
- An object gets all of its fields at once, so there is no constructor that could hand out one that is not finished.
- If making it throws an exception, nothing is published. The caller gets the exception, and the next call tries again.

**Decided: singletons are released when the program ends**, in the reverse order in which they were finished. So one that
used another while it was made is released before that one.

- First `main` ends, also with an exception, and all threads. Then the singletons are released, and at last the global
  context is released. So memory alone needs no `release ()`.
- The compiler adds a singleton that is `Releasable` to a list when it is finished, before others can see it. One that
  could not be made is never in it. The place in the list is there from the start, so this cannot fail.
- **Each library has its own list.** Those of the program are released first, and those of a library before the ones of
  the libraries that it uses. Levain calls a function of the library for that, and not a hook of the operating system.
  A C program calls it by itself. A library is still never unloaded, see [modules.md](modules.md).

**Whatever the `release ()` of a singleton uses is made before it.** Otherwise a `Log` that was first used after a
`Database` was made would be released first, and could not be used in `Database.release ()`. The compiler knows what a
`release ()` uses, also through other functions. So no singleton is made while the program ends.

It is an error if a `release ()` uses its own singleton, or two of them use each other. If making the `Log` can throw,
making the `Database` can throw too. There is one list for now, and one for each library comes with the libraries in
step 9.

**Decided:** the rules for using one:

- **It is a `static` function without parameters**, since only the first call would use them. Its result is a `Global&`,
  or a `const Global&` if nobody can change the object.
- **It is a hidden parameter of each function that uses it**, also through other functions. The compiler finds them, as
  it finds what a function changes. So `const int64 count = Global.getInstance ().requests` is a copy, and a name for a part
  of the object cannot be used after a call that changes it. Without this rule, two calls would give two names for one
  object that changes, and the proofs would be wrong.
- `levain facts` shows which functions use and which change it. That keeps a global variable visible in a review.
- **A singleton that needs itself while it is made** is an error when compiling, also through others.
- The prover knows nothing about the values that others left in it. The function has no `requires` or `ensures`, and
  contracts of others cannot use a singleton: a contract can be left out of a build, and then the object would be made
  at another moment.
- **One that can change cannot throw while it is made.** Its uses are parts of other statements, where nobody could
  catch the exception. A `const` one can: `const Settings settings = Settings.getInstance ()`.
- `copy` puts a text or an array into the global context when a singleton keeps it, also outside of `@context`.
- **Making one cannot change another one.** Any use can be the first, also in the middle of an expression, where nobody
  would expect a change of something else. It can look at others. A function of its own can fill a list of others.
- The object itself has a fixed place, so making it only allocates if the function does. One that does cannot be used
  where memory is not allowed, since any use can be the first.

**Decided:** a task can only use one that changes if it is locked, see [threads.md](threads.md). `requests += 1` reads,
adds and writes, so two threads can lose one of the additions. Texts and arrays have counters without locks, also those
of a singleton that nobody can change, so a task copies what it keeps of one. The compiler knows which functions change
a singleton, so it can reject what is not protected.

### Inheritance

**Decided:** a class can inherit from another one, but this is strongly discouraged. A field, an interface, a
template or an `enum` is nearly always clearer. It is right where the class of an object is only known when
the program runs, and others can add classes. The main example is a GUI, where each program adds widgets to
those of a library.

**Decided:** a class has one base class at most, as in Java. It can have any number of interfaces, which are in
section 9.

**Decided:** what a class inherits and implements is known in other modules only if it is public too, as with
annotations. If `Button` is public and `Widget` is not, others can use a `Button`, but do not know that it is a
`Widget`. The same holds for interfaces.

It also works the other way round. A program can have a `MyButton : Widget` that is not public, and pass it to
the GUI library as a `Widget`. The library calls its `draw`, but never learns that there is a `MyButton`.

**Decided:** it is written as in C++:

```
public class Widget
{
    int64 width
    int64 height

    public const int64 getWidth () const
    {
        return this.width
    }

    public virtual void draw (Canvas canvas) const = 0
        never throws
}
```

```
public class Label : Widget
{
    const String text

    public override void draw (Canvas canvas) const
    {
        canvas.drawText (this.text)
    }
}
```

```
for (const Widget widget in widgets)
{
    widget.draw (&canvas)
}
```

- **Only a class with a `virtual` function can be inherited from.** All other classes stay as
  fast as they are: each call has one target, and an array has the objects themselves.
  [exceptions.md](exceptions.md) proposes the one exception from this rule: exceptions, which are never copied, and only
  stored in a `Transaction` ([transaction.md](transaction.md)).
- If the base class is not public, its public functions still belong to `Button` for others, as if they were
  written there. So `button.getWidth ()` works, and nothing shows where it comes from.
- **`override` is mandatory**, and only a `virtual` function can be replaced.
- **An override keeps the contract of the base class.** It cannot require more, promise less, throw other
  exceptions or change more. Here `draw` of a `Label` is an error if `drawText` can throw.
- **For a virtual call, only the written contract counts.** What the compiler finds out about one body does
  not hold for the others, and other modules can add more. So without `never throws` or `throws only`, a virtual
  function counts as one that can throw any exception. The same holds for what it changes.
- What `Button` inherits from a class that is not public has to be written with public names only, also in its
  contracts.
- A `Label` can be passed where a `Widget` is expected. This is no conversion: it stays the same object.
- **An object is never cut off.** In C++, storing a `Label` in a `Widget` keeps only the part of the `Widget`.
  Here a variable or an array of a class with `virtual` functions holds whole objects of any size, each in
  its own piece of memory. `copy` copies the whole object.
- A function that returns a value and changes no argument only answers something. So it cannot print or change a
  singleton either, in any class, and a call of it can stand inside an expression.
- There is no cast from a `Widget` to a `Label`. What differs belongs in a virtual function.

`levain query inherits` lists each class that inherits, so that a reviewer can ask whether it has to.

### Names of arguments

**Decided:** as today. `Payment.pay (from: &ada, to: &bob, amount: 30)` uses the names of the
parameters, in their order, and nothing else can be there. They are needed when two parameters have the
same type, unless a variable has the name of its parameter.

**Decided:** the functions of `String` and of the number types need no names, as in `String.concat (a, b)` and
`int8.wrappingAdd (a, b)`. They are used like operators.

### Results

**Decided:** a result that is a plain value, such as a number, a `bool`, an enum or a `String`, is `const`, since
nobody can change it: `const int64 getBalance () const`. The first `const` is for the result, and the second one
for the object. Without the first one it is an error, also in a public function. The caller can still put the
value into a variable that changes, as in `int64 rest = account.getBalance ()`.

An `Account` that is new has no `const`, since it belongs to the caller, who can change it. A template writes `T`
without `const` for a new value, and that is right for `int64` too.

**Decided:** one way for each case.

| Case | Levain |
|---|---|
| Only changes something | `void add (const T item)` |
| There can be no answer, and that is normal | `const int64? find (...)` |
| It could not do its work | throws an exception |
| Several values | a class with names |

A result that is not used is an error, as today. `discard queue.removeFirst ()` says that this is meant.

## 5. Statements

```
if (amount > limit)
{
    ...
}
else if (amount == limit)
{
    ...
}
else
{
    ...
}

while (low < high)
    invariant 0 <= low
    invariant low <= high
{
    ...
}

for (const int64 value in values)
{
    ...
}

try
{
    Door.admit (17)
}
catch (const TooYoungException exception)
{
    ...
}
finally
{
    ...
}
```

**Decided: errors can be caught too**, since a service cannot quit because of one mistake:

```
catch (const Error error)
{
    print ("request failed:", error.getMessage ())
}
```

- `Error` is a class of the module `system`, with `getMessage ()`, `getFile ()` and `getLine ()`. It can also be memory that is used up.
- An error can come from anywhere. So the block of such a `try` cannot change what is outside of it: no variable, no
  parameter and not `this`. Otherwise somebody could go on with something half changed, and the prover would know
  nothing about it.
- It can change singletons, since these are for what stays. One whose invariant does not hold after the error cannot be
  used any more.
- Nobody can throw one. Who finds a mistake writes a `check`, and who expects something throws an exception.

**Decided: the parentheses are mandatory** for `if`, `while`, `for`, `switch` and `catch`. Without them it is
an error, also when the condition fits on one line. Inside of them a line can be broken anywhere, with
`and` and `or` at the start of the new line:

```
if (account.balance >= amount
    and account.isActive ()
    and not account.isLocked ())
{
    ...
}
```

Braces are mandatory too, as today, also around a single statement. Contracts have no parentheses. A long
one is split into several, or gets parentheses of its own.

**Decided: a loop that counts is the one of C++.** The ranges of today, `a..b`, are removed everywhere.

```
for (int64 i = 0; i < values.length; ++i)
{
    ...
}
```

It means the same as in C++: the condition is tested before each round, so a loop whose body appends to
`values` gets longer. Today the end is worked out once. As everywhere, `i++` is an error if it overflows.

**Decided: `for (const int64 value in values)`** goes through the elements. It has `in` where C++ and Java have
`:`, since that is clearer. A class needs the interface `Iterable` or `Iterator` for it, which is in section 9.

**Decided:** with `Account&`, the loop can change the elements, as in C++:

```
for (Account& account in accounts)
{
    account.deposit (5)
}
```

`account` is the element itself and no copy, also with `const Account account`. Inside of the loop, `accounts`
cannot change in any other way. With `Account&` nothing else can even read it, since that would be a second name.
It works for an array, and for a class with the interface `MutableIterable`, which is in section 9. It is an error
to write `Account account` without `const` and without `&`.

**Decided: `values.contains (value)`** tests whether a value is in an array, in code and in contracts. The
test of today, `value in values`, is removed: it looks as cheap as `a < b`, but can go through the whole
array. So `in` only means going through elements, in `for`, `forall` and `exists`. The prover knows what
`contains` means, so nothing that is proved today is lost.

**Decided: `values.append (5)`** replaces `append (&values, 5)`. As with `queue.add (5)`, the object before the
dot has no `&`. A `T[]` can grow, like `std::vector` in C++. A `const T[]` and a `T[SIZE]` cannot, so there it
is an error.

**Decided: a statement assigns once.** `=`, `+=`, `i++`, `++i` and the like are statements and have
no value, so there is no `a = b = 0`, no `if (a = b)` and no `values[i++] = x`. A reader never has to
work out which change comes first. The header of a `for` is the one place with two: its start and its step.

`++i` and `i++` are both fine and do exactly the same, since neither has a value. So are `--i` and `i--`.

**Decided: a statement has one effect.** A call that changes something, prints or can throw is a statement of
its own, or the whole right side of an assignment. This holds for methods too:

```
const int64 first = iter.next ()
const int64 second = iter.next ()
const int64 result = Math.max (a: first, b: second)
```

- `Math.max (a: iter.next (), b: iter.next ())` is an error. In C++ the compiler picks which one runs first.
- So each end of a line is a sequence point, and there is never more than one effect between two of them.
- The same call can stand after `return`.
- `values[0] = values.removeFirst ()` is an error, since the right side changes what the left side is in.
- Everything else in an expression is evaluated from left to right. That only shows if there is an error, as in `a[0]
  / b[0]`, or if memory runs out. Allocating is no effect, so `String.concat` can stand inside of others.
  Names of arguments make no difference, since they are in the order of the parameters.
- A method such as `accountAt`, which hands out an `Account&`, can be used inside of a statement, as long as
  its own body changes nothing, prints nothing and cannot throw.

**Decided:**

- `a > b ? a : b` is new. Both sides have the same type, and there is no `?:` inside of another one. It
  is mostly for contracts, which are one expression. It is for numbers, `bool` and text. An object or an array would be
  copied or shared, which has to be visible.

### What the prover knows about a loop

**Decided:** if a loop only ever adds to a variable, the prover knows that it is never below its value at
the start. If the loop only subtracts, it is never above it. This holds for `while` and `for`:

```
int64 i = 0
while (i < values.length)
{
    total += values[i]
    ++i
}
```

`i` starts at 0 and only goes up, and the condition was just tested. So `values[i]` is proved without an
`invariant`. Today this loop needs `invariant 0 <= i`, since the prover forgets everything about a variable
that the loop changes.

- It is safe because an overflow is an error: `i` cannot wrap around to a negative number.
- It is for integers only. Adding 1 to a large `float64` can leave it as it was, and NaN is not above anything.
- It is for steps that are fixed positive numbers, such as `++i` and `i += 2`. If anything else in the loop can
  change `i`, such as `i = j` or a call with `&i`, or if it goes both up and down, the prover assumes
  nothing. Then `values[i]` is checked at run time, or an `invariant` helps.
- An `invariant` is for what cannot be read off like this, such as that `best` is the largest value so far.

**Whether a loop ends** matters for contracts only, and never limits what can be written. A contract that is
proved is left out of the program. If it calls a function that could run forever, the program would hang
with the check and go on without it. So such a contract stays, as section 8 says.

This loop surely ends, since `i` gets closer to the end in each round, and the end stays where it is:

```
for (int64 i = 0; i < values.length; ++i)
{
    total += values[i]
}
```

These two may not:

```
for (int64 i = 0; i < values.length; ++i)
{
    values.append (0)
}

for (int64 i = 0; i < 10; ++i)
{
    --i
}
```

**Decided:** a `for` is known to end if all of this holds. Any other `for` is treated as every `while` is
today: it may run forever.

- `i` is an integer. It goes up by one with `<` or `<=`, or down by one with `>` or `>=`.
- Its body does not change `i`, or anything that the end is made of. An end such as `Memory.used ()`, which
  changes by itself, does not count.
- Everything in its body ends too.

It can still end with an error, as `i <= MAX` does when `i` goes over the highest number. So "no error" in
section 8 is a question of its own.

### switch

**Decided:** `switch` is the one of C++, with no rules of its own:

```
switch (color)
{
    case Color.RED:
        light.stop ()
        break
    case Color.GREEN:
    case Color.BLUE:
        light.go ()
        break
    default:
        break
}
```

- It works for integers and enums. A `case` is a literal, a constant that is one, or the value of an enum, and each comes
  only once.
- If each value of an enum has its `case`, the code after the `switch` is only reached by a `break`. So a function can
  return in each `case` without a `default`, and a new value of the enum makes it an error.
- Each part has a scope of its own. In C++ a variable of one `case` can be seen in the next, without its value.
- The last `case` needs a statement, as in C++.

## 6. Enums

**Decided:** an enum has a file of its own, like a class. Its values can have numbers, with the type of the
numbers as in the `enum class` of C++:

```
public enum HttpStatus : int32
{
    OK = 200
    NOT_FOUND = 404
}
```

```
const int32 code = int32 (HttpStatus.NOT_FOUND)
const HttpStatus? status = HttpStatus.fromNumber (code)
```

- The conversion is always written. `fromNumber` gives `null` if no value has the number.
- **Two values with the same number are an error**, and so is a number that does not fit the type, which has to be
  an integer. `fromNumber` takes exactly this type.
- Either all values have a number, or none. So a new value in the middle never changes the others.

Without numbers there is no conversion:

```
public enum Color
{
    RED
    GREEN
    BLUE
}
```

**Decided:** `Color.RED.index` is the position from 0, for the index of an array. It changes when a value is put
in front, so it is not for files.

For a fixed set of kinds, such as the nodes of a syntax tree, a class has an `enum` as a field. A contract
says which fields belong to which kind:

```
public const int64 getValue () const
    requires this.kind == NodeKind.NUMBER
{
    return this.value
}
```

## 7. Operators

**Decided:** operators cannot be defined for classes. With them, one short line could hide any amount of
work.

**Decided: an operator is always cheap.** The exception is `==` for text, which looks at each byte but
allocates nothing. Classes have no `==`.

**Decided: `<`, `<=`, `>` and `>=` are only for numbers.** Texts do not have them, not even byte by byte as in C++. Which
of two texts comes first depends on upper and lower case, the locale and more, so an operator would hide that choice.
A function with a name shows it.

**Decided: one comparison compares two values.** `0 <= x < 3`, which works today, is an error. It is written
`0 <= x and x < 3`. In C++ the short form is accepted, but compares the result of `0 <= x` with 3, so it is
always true. The same holds for `a == b == c`. The error says how to write it.

### Arithmetic

**Decided: nothing is promoted.** Both sides of an operator have the same type, and the result has it too. In
C++, everything smaller than an `int` becomes an `int`, and `x * 0.1` is a `double` for a `float x`, since `0.1`
is one. Here a calculation is done in the type that is written, and another type is always visible:

```
int32 sum = 0
for (int64 i = 0; i < a.length; ++i)
{
    sum += int32 (a[i]) * int32 (b[i])          // a and b are int8[]
}
```

Most of this table is so today. `a` and `b` are the two sides:

| Case | Levain | C++ |
|---|---|---|
| `int8`: 100 + 100, or 100 * 100 | error | 200 and 10000, as `int` |
| `int8.wrappingAdd (100, 100)` | -56 | a cast of the `int` |
| `int32 (a) * int32 (b)` for two `int8` | 10000 | the same |
| `uint8`: 0 - 1 | error | -1, as `int` |
| `int32` or `int64` that overflows | error | undefined |
| `uint32` or `uint64` that overflows | error | wraps around |
| `int8` + `int16`, or `int32` + `uint32` | error | converted. `-1 < 1u` is false |
| Integer division by 0 | error | undefined |
| `-7 / 2` and `-7 % 3` | -3 and -1 | the same |
| `int8`: -128 / -1 | error | 128, as `int` |
| `int8`: -128 % -1 | 0 | the same. For `int32` and `int64` it is undefined |
| `float32` + `float32` | `float32`, rounded once | the same on most platforms |
| `x * 0.1` for a `float32 x` | `float32`: the number fits its place | `double` |
| `float32` + `float64` | error | `double` |
| `1.0 / 0.0` and `0.0 / 0.0` | infinity and NaN | the same, if the platform follows IEEE 754 |
| `float32 (x)` for a `float64 x` | rounded to the nearest | the same |
| `float64 (x)` for an `int64 x` over 2^53 | rounded to the nearest | the same |
| `int64 (x)` for a `float64 x` | drops what is after the point: 2.75 is 2 | the same |
| `int8 (x)` for a `float64 x` of 300.0 | error | undefined |

- **Floating point gives the same result everywhere.** The compiler never does two steps in one, such as
  `a * b + c` with one rounding, and never changes the order of a sum. Both can be asked for: a function such as
  `float32.multiplyAdd (a, b, c)`, and SIMD types.

**Decided**, since calculations for AI need it:

- `int8.saturatingAdd (a, b)` and the like, which stop at the highest and lowest value: 127 for 100 + 100.
- `float16` and `bfloat16`, with the same rules. A `float16` has 5 bits for the exponent and 10 for the digits after the
  first, and a `bfloat16` has 8 and 7. A result is as if it were exact and then rounded once, on every processor. So
  the runtime calculates in `float64`, and does not depend on what a C++ compiler or a processor has.
- A literal that is too large for its floating point type is an error, as for integers. It is rounded once too.

### Bit operations

**Decided: bit operations work on all integers**, signed and unsigned: `a & b`, `a | b`, `a ^ b`, `~a`, `a << n`,
`a >> n`. Negative numbers are in two's complement.

**Decided:** their limits. `x` is an `int64` if nothing else is said, and `MIN` is its lowest value.

| Case | Result |
|---|---|
| Type of the result | always the type of `a`, also for small ones. C++ makes an `int` of them |
| `a & b` with two types | an error, since there are no implicit conversions |
| Type of `n` | any integer |
| `n` is 0 | `a` |
| `n` is negative, or the width of `a` or more, as in `x << 64` | an error. In C++ it is undefined |
| `a << n` | bits that do not fit are dropped, and it is no error: `x << 63` is `MIN` for 1 and for 3 |
| `uint8 (200) << 1` | 144, since it stays a `uint8`. In C++ it is 400 |
| `~uint8 (0)` | 255. In C++ it is -1 |
| `a >> n`, unsigned | filled with 0 |
| `a >> n`, signed | filled with the sign, so it rounds down: `-7 >> 1` is -4, but `-7 / 2` is -3 |
| `-1 >> 63` and `MIN >> 63` | -1 |
| `x & 15` | from 0 to 15, also if `x` is negative. The prover knows this |

- **Only the bit operations drop bits.** Arithmetic next to them is an error if it overflows, as everywhere. So
  `x & (-x)` is an error for `MIN`, since `-MIN` does not fit. `x & int64.wrappingSub (0, x)` works for each
  value.
- Mixed with other operators they need parentheses: `(a & b) == c`. In C++, `a & b == c` means
  `a & (b == c)`.
- `x &= y` and the like exist for all of them except `~`. Two shifts in a row need parentheses too.
- `&` in front of an argument is a mark, and between two values it is an operation. The parser can always tell.
- The prover knows simple facts, as for `x & 15`. What it does not know is checked at run time.

Functions that wrap around are `int64.wrappingAdd (a, b)` and so on, and `int8.truncate (x)` takes the
lowest bits. `int64 (x)` converts and checks, as today.

## 8. Contracts

As today: `requires`, `ensures`, `invariant`, `throws only`, `never throws`, `never errors`, `forall` and
`exists`.

**Decided:** `forall` and `exists` have the same form as `for`:

```
ensures forall (const int64 value in values) value <= result
ensures forall (int64 i = 1; i < values.length; ++i) values[i - 1] <= values[i]
```

When it counts, it is always from a start, with `<` or `<=`, and up by one. So the prover can
read it as `1 <= i and i < values.length`, and it always ends when it is checked at run time. There is no step
after the last element, so `i <= MAX` cannot overflow, unlike in a `for`.

**Decided:** the compiler finds out by itself what it can, such as that a result is never `null`, and
which fields a function changes.

**Decided:** a class can have invariants. They hold for each object, except while one of its functions
changes it:

```
class Prices
{
    String[] names
    int64[] prices

    invariant this.names.length == this.prices.length
}
```

- Each function of the class can rely on it at the start. It has to hold again when a function that changes the
  object ends, when an exception leaves it, before the whole object goes to somebody else, and for a new object.
  The prover looks at each of these places, and what it cannot prove is checked at run time.
- So an exception never leaves an object in the middle of a change. The compiler points at the `throw`.
- An error can, since it can come anywhere. An object whose invariant does not hold afterwards cannot be used any more:
  each call is an error. One whose invariant holds stays in use. `release ()` works for both, and does not rely on the
  invariant. So does `isReleased ()` of a `Releasable`. `ways-out.md`
  (https://github.com/coconut2015/levain/pull/53) has the rules for it.
- Only the functions of the class change what an invariant reads. One about the `length` of an array does not
  mind changes of the elements.
- It depends on nothing but the object. Otherwise somebody else could break it.
- It is for the class itself. Others do not see it, so it can speak of fields that are not public.

An `invariant` for a function, for variables that belong together, can follow when an example needs it.

**Decided:** `main` has no `requires`, since nobody in the program calls it and could make sure of that.

**Decided: a program starts with `static const int32 main (const String[] arguments)`**, and there is no shorter form.

- So everybody sees what goes in and comes out, and a test can call it with arguments of its own.
- What it returns is the exit code. There is no function that ends the program, since each `finally` and `release ()` has to run.
- The system keeps only 8 bits of an exit code. Another number than 0 to 255 is an error, as it would become another one without a word.
- The arguments do not contain the name of the program, as in Java.
- A `String` is UTF-8, and the system does not promise that for an argument. Each byte that is not becomes `U+FFFD`, so that the program still starts. `Program` of the library will have the bytes.

**Decided:** `changes only this.balance, other.balance` is a limit on that. It is never needed. It is built, with these rules:

- It names parameters that can change, fields of these, and singletons by their class, as in `changes only this, Log`. So a function that changes
  a singleton in secret cannot keep it.
- What is behind a lock, in a queue or an `Atomic` does not count, and neither does `print`. Others can change that at any time, so nobody could
  rely on it. So a stream can write into a log that tasks share.
- Callers of a function that others can replace know that nothing else changes. Each body is compared with the limits of all functions that it
  replaces and of its interfaces.

An `ensures` is about a normal return, and `ensures (throws X)` about an exception that leaves the function. A
`catch` knows what the function ensures for its exception. Otherwise what the function can have changed before that is taken
as changed. [ways-out.md](ways-out.md) has the details.

### When the compiler may leave out or repeat something

A program does the same with and without proofs. So an expression is only left out or evaluated once
more if all of this is known about it, and about everything that it calls:

- it cannot end with an error or an exception there
- it changes nothing and prints nothing
- it allocates nothing, since that counts for the limit of a context
- it ends

It is only evaluated once more if everything that it reads is still the same. `Memory.used ()` is different after
each allocation.

This holds for contracts that are proved, and for the checks of a library.
If one of the four is not known, the expression stays where it is and runs once.

## 9. Templates

**Decided:** generics are needed, and C++ templates are the way, for speed.

**Decided:**

```
template <T>
public class Queue
{
    T[] items

    public void add (const T item)
    {
        this.items.append (copy (item))
    }

    public const int64 size () const
    {
        return this.items.length
    }
}
```

```
template <T, const int64 SIZE>
public static T sum (const T[SIZE] values)
```

`T[SIZE]` is an array whose length is a part of its type. So its elements are in the variable itself, and
`SIZE` follows from the argument. The length of a `T[]` is only known when the program runs.

- Each type that is used gets its own code, as in C++.
- A parameter that is a type has a capital letter or a name such as `Key`. One that is a value is a
  constant, so it has two letters or more. `T1` would be a constant too, so two types are `First` and `Second`.
  The error for `T1` says so.
- A constant is an integer, a `bool` or the value of an `enum`. For now the compiler computes only integers, with
  `+`, `-`, `*`, `/` and `%`. Its argument is a literal or the name of a constant,
  so `Block<T, SIZE + 1>` needs a constant for the sum. Otherwise `a > b` could end a list of types.
- Types are written for classes, as in `Queue<int64>`. For a function they follow from its arguments.
- **Each type is proved by itself.** What holds for `int64` may not hold for `float64`, where a value
  can be NaN, and overflow is not the same for `int8`.
- If a type does not have what a template uses, the message is at the call: "'largest' needs '<', which
  'Account' does not have".
- Of a template that nobody uses, only the names of types are checked, as in C++.
- What depends on the type has one form: `T` without `const` for a new value, `const T&` for a part of an object, and
  `copy (item)`. For types that are always copied, all three are the value itself.
- Something without `const` has to change for one of the types, and not for all.

**Decided:** a template can ask for an interface, with the same `:` as a class:

```
template <K : Comparable<K>, V>
public class TreeMap
```

- Rust, Kotlin and Swift write it like that. The form of C++20, `template <Comparable K>`, would look like a constant of the type `Comparable`. `extends`
  of Java would be a second word for what `:` says at a class.
- **The error is at the use of the template**, and names the interface that is missing. A class has one only if it says so.
- **It is a promise of the type, and no limit for the template.** As in C++20, and not as in Rust, the template can still use something else that
  its types have, which is then checked for each type.
- It is one interface for each type. Several need a sign that the `,` cannot be, so this waits until a program needs it.
- **Integers, `char` and `String` have `Comparable`** without naming it, as functions in `system:Comparisons`. Floating point does not have it, since NaN has no
  place in an order. `compareTo` gives an `int64`, and the prover knows for numbers what it means.

**A container has to keep what it is given.** So a function can leave new memory, or an argument, in an object that it can
change. Both belong to the context that is the current one in the call. So the compiler infers which parameters
can get such memory, and at each call the object has to live in the current context. For a virtual function that is
assumed. An array is only kept if nobody else has it, since the proofs know nothing about names that share one after the
call.

### Functions as arguments

**Decided:**

```
template <T>
public static T largest (const T[] values, const bool (const T, const T) less)
```

```
const Account richest = Lists.largest (accounts,
    less: (const Account a, const Account b) => a.getBalance () < b.getBalance ())
```

`const bool (const T, const T) less` is a function `less` with two parameters and a `const bool` as its
result, as in `std::function<bool (T, T)>`.

A lambda is one expression and shows its types. It can use what is around it, but not change it. It
cannot be stored, so it is always known which function is called, and it can be inlined.

This is done, except in contracts. What follows from it:

- **A lambda is a function of its own**, and what it uses of the code around it are `const` parameters. So all rules for
  functions hold for it, and the proofs need none of their own. A function that takes one is a template: it has code for
  each lambda, and is checked and proved for each.
- What a lambda uses cannot be changed by the same call, also if it is only a number. Otherwise it would not be clear
  whether the lambda sees the old or the new value.
- Its body knows nothing about the values around it, since it is proved like a function.
- It cannot change a singleton, since that is around it too.
- It cannot throw an exception. The function that calls it could be in the middle of a change, such as sorting.
- `less (a, b)` has no names for its arguments, since the type has none.
- A `virtual` function takes no functions, since nobody knows which ones it would get.

### Interfaces

**Decided:** a class has an interface in one of two ways:

| | When the class is known | `Clickable item` as a variable, parameter or array | Cost |
|---|---|---|---|
| `@implements (Clickable)` | when compiling | no | none |
| `class Button : Widget, Clickable` | when the program runs | yes | a call through the interface is a virtual call |

**Decided:** an interface is a file of its own, with functions that have no body:

```
template <T>
public interface Iterator
{
    const bool hasNext () const
        never throws

    const T& next ()
        never throws
        requires this.hasNext ()
}
```

```
template <T>
public interface Iterable
{
    Iterator<T> getReadIterator () const
        never throws
}
```

```
@implements (Iterable<T>)
template <T>
public class Queue
{
    ...

    @overrides
    public QueueIterator<T> getReadIterator () const
    {
        return QueueIterator<T> (queue: this, position: 0)
    }
}
```

- **It is a promise that the compiler checks**, and nothing else. It changes nothing about how a function is called.
  So it costs nothing when the program runs, unlike inheritance, but for contracts that are not proved.
- **`@overrides` marks each function that comes from an interface** which the class names itself, as decided on 2027-01-01. Without it,
  nobody would see at the function that it has contracts of an interface too. If it is missing, or if there is no such interface, that is an
  error. It is not the word `override`, since that one also says that others can replace the function, which would make it `virtual`. A
  function that comes from an interface and a base class has both.
- Several are written as `@implements (Iterable<T>, Comparable<T>)`. If two of them have the same function, the
  class keeps the contracts of both. If one of them requires something, that is an error, since whoever only knows the
  other one does not know about it.
- If a function is missing or different, the error is at the class, not inside of a template that uses it.
- The contracts of the interface hold for each class that has it. The compiler copies them to the functions of the class,
  so callers know them, and they are proved or checked there.
- As for an override, the class can promise more, but not require anything itself.
- An inherited function does not have the contract, since its own class knows nothing about it. So there the class has to
  replace it, or the base class has to have the interface. If the interface only names it, it counts.
- If two interfaces after a `:` have a function with the same name, that is an error, unless both have it from the same one.
- All functions of an interface are as public as the interface, so they have no `public`.
- In an interface, another interface as a result stands for any class that has it: `QueueIterator<T>` for
  `Iterator<T>`.

With the second way, objects of several classes can be treated alike:

```
public class Button : Widget, Clickable
{
    ...
}
```

```
for (const Clickable item in items)
{
    print (item.getTooltip ())
}
```

- The base class comes first, if there is one, and then the interfaces.
- It includes what `@implements` does, so such a class works in templates too, at no cost. A call on a `Button`
  itself also stays direct.
- For a call through the interface, the rules of virtual functions in section 4 hold: the prover uses only the
  written contract, and an object is never cut off.
- If a class only has `@implements` and is used as a `Clickable`, the error says to write it after the `:`.
- An exception class cannot have one after the `:`, since an exception is only caught by its own class.
  With [exceptions.md](exceptions.md) one can also be caught by a base class. It stays so, since a program never keeps an
  exception, and a name with the type of an interface could be kept.
- If a function of an interface returns another interface, the result in such a class needs that one after its `:` too.

### Iterators

**Decided:** they are used as in Java:

```
QueueIterator<int64> iter = queue.getReadIterator ()
while (iter.hasNext ())
{
    const int64 value = iter.next ()
    ...
}
```

`for (const int64 value in queue)` does the same.

**Decided:** a class can have two of them. `getReadIterator ()` is for reading, and `getMutableIterator ()` is for
changing the elements.

**Decided:** an iterator refers to its container with a field:

```
@implements (Iterator<T>)
template <T>
public class QueueIterator
{
    const Queue<T>& queue
    int64 position

    @overrides
    public const bool hasNext () const
    {
        return this.position < this.queue.items.length
    }

    @overrides
    public const T& next ()
    {
        const int64 current = this.position
        ++this.position
        return this.queue.items[current]
    }
}
```

- **As long as `iter` or one of its elements is in use, `queue` cannot change**, by the rules in section 3. In C++
  a change is a bug that nobody sees, and in Java a `ConcurrentModificationException`. Here `queue.add (5)` inside
  of the loop above is an error of the compiler.
- `next ()` hands out a part of the queue for reading, so a large element is not copied. It refers to the queue
  and not to `iter`, which can move on.
- **An iterator can also hand out elements that can change.** It has a field without `const`, and `next ()` gives a
  `T&`:

```
@implements (MutableIterator<T>)
template <T>
public class MutableQueueIterator
{
    Queue<T>& queue
    int64 position

    @overrides
    public const bool hasNext () const
    {
        return this.position < this.queue.items.length
    }

    @overrides
    public T& next ()
    {
        const int64 current = this.position
        ++this.position
        return &this.queue.items[current]
    }
}
```

```
for (Account& account in queue)
{
    account.deposit (5)
}
```

- The queue has `getMutableIterator ()` for that, from the interface `MutableIterable`. It is not `const`, and it is what
  a `for` with `&` calls. `getReadIterator ()` stays as it is, so a `const` queue can still be read.
- Inside of this loop nothing else can use `queue`. Each element is gone at the end of its round, before the next one
  is handed out. So there are never two names, even if an iterator gives the same element twice.
- Such an iterator is used with `for`. By hand, `iter.next ().deposit (5)` would change two things in one statement,
  which section 5 does not allow.
- An array works in `for` directly, without an iterator. So it is proved as well as today.
- **`Iterator` and `Iterable` are in the module `system`**, and imported like other classes. A program in a single file can
  import from `system` too.
- The loop is the same as the `while` above. It takes a new iterator, or something that is `Iterable`. If it took a
  variable with an iterator, it would change it without a `&`.
- A loop over an `Iterable` can run forever, as far as the compiler knows. So it counts as a `while`.

### Special versions

A version for one type, for example with SIMD, has to be proved to do the same as the general one, or it
is an error. Adding `float64` in another order gives another result, so it cannot be proved. How this is
written is a design of its own.

## 10. Computed by the compiler

**Decided:**

- **A `static const` is computed by the compiler**, and can call functions. If that is not possible, it
  is an error. A function needs no mark for it.
- The result is exactly that of the running program, also for `float64`. If a check does not hold, the
  compiler reports it. There is a limit of steps, so that it ends.
- A `const` inside a function is an ordinary value that does not change.

`if const (SIZE <= 8)` decides when compiling, and only the branch that is taken is checked and proved.
The compiler lists branches that nothing has taken, since a mistake in them is not found. The platform
is asked in the same way, which replaces `@when`.

### Annotations

**Decided:** an annotation has a file of its own, and is exported if it is `public`.

**Processing them waits.** Nothing else depends on it, so all of the rest of this section, with CookCC, is only
a sketch. There are two ways, to be compared then:

1. **The compiler calls a processor.** The module file names it, and the compiler loads it and calls it for each
   class that has its annotations, as in Java:

   ```toml
   [dependencies]
   cookcc = { path = "../cookcc" }

   [processors]
   cookcc = "cookcc:Processor"
   ```

2. **The program calls a function when compiling**, as in the sketch below: `CookCC.buildTables (Calculator)`.

With the first, a class needs no line for it, and one processor can check a whole module. Then it has to be
clear what a processor may add to a program, since nobody reviews that, and that it can reach no files and no
network, since it is code from others that runs in each build.

**The tokens have a file of their own**, since nothing is inside another class. So `Token` is an enum in
`Token.lev`, and an annotation of the parser names it, as in `@Parser (tokens: Token)`.

**The sketch:**

```
@target (function)
public annotation Rule
{
    public const String pattern
}
```

The compiler has a value of the class `Class` for each class, with its fields and functions, and their
annotations. It exists only while compiling:

```
for const (const Function function in type.functions)
{
    ...
}
```

`for const` writes its body once for each, so a call of `function` is a direct call.

### No reflection when the program runs

**Decided, at least for now.** Classes, fields and annotations can only be read when compiling.

| What reflection would do | What it would break |
|---|---|
| Call a function by a name in a text | Which exceptions a call can throw, what it changes, and whether its `requires` holds would be unknown. The prover would have to give up at each such call, and `levain query callers` would miss it. |
| Change a field by its name | `const`, one owner for arrays that change, and the proofs, which treat objects as plain values |
| See what is private | `public`, and with it the promise that a private change checks no other module again |
| Keep names and types in the executable | A cost for programs that never use it |

`for const` covers what it is mostly used for: JSON, tables of a database, tests, and parsers. It cannot load
classes that nobody knew when compiling.

It can be looked at again when somebody needs such classes. A list that only names the public classes and
fields of the program, without calling or changing anything, would break none of the rules above.

### The goal: CookCC in Levain

This part is good enough when a parser generator like CookCC can be a module, and this works:

```
import cookcc:CookCC
import cookcc:Lex
import cookcc:ParseTables
import cookcc:Rule

public class Calculator
{
    @Lex ("[0-9]+")
    static const int64 number (const String text)
    {
        ...
    }

    @Rule ("expr '+' term")
    static const int64 add (const int64 left, const int64 right)
    {
        return left + right
    }

    static const ParseTables TABLES = CookCC.buildTables (Calculator)
}
```

- The tables are constants, and the parser is a template. No source is written that nobody reviews.
- `number` and `add` are private. CookCC sees them since `Calculator` itself hands over its class. A
  class of another module shows only what is public.
- A conflict in the grammar is an error at the `@Rule` that causes it.

## 11. Built-in functions

**Decided:** a short list belongs to no class: `print`, `copy`, `array`, `check`, `old` and
`visited`. The others belong to a type, such as `String.concat`, `values.append`, `values.reserve` and
`int64.wrappingAdd`. `memory_used ()` becomes `Memory.used ()`.

Annotations of the language are lower case: `@context (limit: 64MB)`, `@test`, `@singleton`, `@shared`, `@immutable`,
`@noAlloc`, `@unsafe ("reason")`, `@native`. `@unproven`, which exists now, goes away with it.

### The module `system`

**Decided: there is a module `system`**, and `print` and `String` are in it. So they have one clear home, and
`levain query` shows them like all other code. It has only what the language itself needs, such as arrays, `Iterator`, `Context` and `Math`.

**Decided: `String` and `print` need no `import`**, as with `java.lang`. Each text in quotes is a `String`, so the
compiler has to know it anyway. Everything else in `system` is imported like the classes of any other module.

**Decided: what most programs use is in a second module, `std`**: `HashMap` and the like, files, the network and more. It comes with the compiler for now, and will change without it one day ([library.md](library.md)).
No other module can have one of these two names. So an import shows who made something:

```
import system:Iterator
import std:collections/HashMap
import std:files/Files
import bank:transfer/Limits
```

- A program does not name `system` in its module file. It is built into the compiler, so both always have the same
  version. It does not name `std` either, until that has versions of its own. Only the files that a program needs are compiled.
- Its source is in `library/system/src/`, as in any module, but without a module file, since it is built into the compiler.
  It follows the same rules as all other modules. The one exception is `characterAt`, a function of `String` that only
  `system:Characters` can call. `text.chars ()` is built on it.
- Encryption, SSH and the like are modules of their own. A driver for a database or a GUI is a module like all others,
  also if it is made by the same people.

Proposed, and not decided:

- `copy`, `array`, `check`, `old` and `visited` stay a part of the language. They are no functions that somebody
  could write in Levain, since they work with any type or only have a meaning for the prover.

## Can it be parsed?

A prototype of this grammar for Bison has no conflicts. It has types first, `T[]`, `T[SIZE]`, `T?`,
`?:`, templates, `Queue<Queue<int64>>`, lambdas, both meanings of `&`, `switch`, `try`, classes as
arguments, annotations, enums, inheritance, interfaces, `for const`, and the `for` of C++, also in
`forall`. It works because the letters of a name tell types from values.

It does not have contracts such as `throws only` and `invariant`, or where a line can be broken. CookCC
has its own tables, so its parser has to show it again before any program is changed.

## Not designed yet

- Giving a `T[max]` or a `T[SIZE]` to a function that only reads a `const T[]` without writing more. For now
  `values.slice (from: 0, to: values.length)` does it, without a copy.
- Arrays of objects that have to be released, and `T?` for them
- What a GUI needs beyond inheritance: how an override calls the function that it replaces, whether there is
  `protected`, and how a widget refers to its parent, which is a case for the links in [contexts.md](contexts.md)
- Graphs, and objects that others also refer to. [contexts.md](contexts.md) has links for them
- Maps, sets, files and the rest of a standard library. [library.md](library.md) has the design.
- `int128` and `uint128`. **Decided:** they come later, as types of the compiler, with the same operators and rules as `int64`. They are
  numbers, of a fixed size and without memory of their own.
- `Decimal`, `BigInteger` and `BigDecimal`. **Decided:** they also come later, as code of the standard library, in
  this order.
  - `Decimal` has a fixed size: an `int128` and the number of decimal places, so about 38 digits. It allocates nothing
    and is meant for money. It comes after `int128`.
  - `BigInteger` is a whole number of any size, with its digits in an array.
  - `BigDecimal` has any number of digits: a `BigInteger` and the number of decimal places.
  - Rounding is always written, as in `Decimal.divide (a, b, places: 2, rounding: HalfEven)`.
  - **Decided: they have no operators**, and neither has any other class, such as a matrix. They are classes, and each step is a function with a name.
- Threads, and with them singletons that change and are used by several threads. They are decided, in
  [threads.md](threads.md), and not built.
- **Decided: all threads can use the global context at once**, for a singleton and for an array that grows in one. It is the
  `GeneralMemContext` of CookMem 2.0, which keeps free memory for each thread, so threads hardly wait for each other. It takes a few hundred
  kilobytes, and is only made at its first use. All other contexts belong to one thread.

  `main` has a context of its own, next to the global one, which needs less memory.

  Nothing protects the counters of texts and arrays in that context. A task writes `copy` for what it keeps.
- Calling C and C++, and assembly. It is decided, in [unsafe.md](unsafe.md), and not built.
- Building with measured branches, as GCC and Clang can do, in place of writing in the source how likely a branch
  is

## Steps

1. **The new form of what exists** (done): types first, `const`, `class`, methods, `static`, names,
   parentheses, text. One pull request, since each program is written again. A small tool does most of
   it, and the programs have to give the same output before and after.
2. **Facts in place of bodies** (done), which is step 2 of [modules.md](modules.md): what a function changes, also before
   an exception, and what its result refers to. The next step needs them, and modules only write them down.
3. **Passing without copies** (done), handing out a part of an object, and referring to one
4. **Freeing single objects** (done), by counting references. It builds on the rules of step 3 about what refers to what.
5. **`?:`, bit operations, arithmetic, `enum` and `switch`** (done), and what arrays can do, with `T[max]`. What takes a
   function comes with step 8.
6. **Modules**, steps 3 to 8 of [modules.md](modules.md). A program in a single file can have several classes until
   then and after.
7. **Inheritance** (done)
8. **Templates** (done for types and constants), `T[SIZE]` (done), lambdas (done), `sort` and the like (done),
   interfaces with `@implements` and after a `:` (done), loops through iterators (done), `char` and `text.chars ()`
   (done), `Releasable`, also for singletons, and with a default for what only contains such objects (done)
9. **Libraries**, steps 9 and 10 of [modules.md](modules.md), since they need the tables of virtual functions
10. **Constants computed by the compiler, and `if const`**
11. **Processing annotations**, with a design of its own, and the calculator as the test
