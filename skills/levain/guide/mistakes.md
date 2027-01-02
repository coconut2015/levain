# What is different in Levain

| You may write | In Levain |
|---|---|
| `x = 1;` | `x = 1`, one statement on each line, without `;` |
| `if (a) {` | The `{` goes on a line of its own. The braces are always there. |
| `f(x)` | `f (x)`, with a space before `(` |
| `!a`, `a && b`, `a \|\| b` | `not a`, `a and b`, `a or b` |
| `0 <= i < n` | `0 <= i and i < n` |
| `int x`, `long`, `double` | `int32`, `int64`, `float64` |
| `var x = 1`, `let x = 1` | `const int64 x = 1`, and `int64 x = 1` only if it changes |
| a parameter that never changes | It has to be `const`, as each variable and field that nothing changes |
| `field` in a method | `this.field` |
| `helper (x)` in the same class | `Main.helper (x)` for a `static` function, `this.helper (x)` for another one |
| a function outside of a class | Each function is in a class |
| two functions with the same name | Each one has its own name. Nothing is overloaded, not even operators. |
| `void main ()`, `int main (...)` | `static const int32 main (const String[] arguments)`, always, with `return 0` at the end |
| `exit (1)` | `return 1` in `main`. There is no way to end a program from elsewhere but an exception. |
| `new Point (1, 2)`, a constructor | `Point (x: 1, y: 2)`, with all fields. What needs more has a constructor: `Point (const int64 x)` in the class, see [types.md](types.md). |
| `move (1, 2)` with two parameters of one type | `move (x: 1, y: 2)`. Names are needed if two have the same type. |
| `f (total)` if `f` changes it | `f (&total)` |
| `b = a` for an object that can change | `b = copy (a)` |
| `a + b` for text | `String.concat (a, b)` |
| `"" + number` | `print` writes several values. There is no conversion to a text yet. |
| `int64 x = count` for an `int32` | `int64 (count)`. Nothing is converted silently. |
| `text.length` | `text.byteLength` or `text.charLength ()` |
| `null` for any type | Only for a `T?`, which is compared with `null` before it is used |
| `for (int i : values)` | `for (const int64 value in values)`, or `int64& value` to change the elements |
| `do { } while (c)` | `while (true)` with a `break` |
| `throws IOException` | Nothing. The compiler knows what a function throws. `throws only E` is a limit. |
| `f (g (x))` if `g` throws | `const int64 y = g (x)` first, since a call that throws is a statement or a whole value |
| `catch (Exception e)` | `catch (const Exception exception)`, with `import system:Exception` |
| `class FileMissing : Exception` | The name ends in `Exception` |
| `override` for an interface | `@overrides`. `override` is for a base class. |
| a call whose result nobody uses | An error. Give it a name, or use it. |
| `std::mutex`, `lock` | `synchronized (Account account in shared)` with a `SharedContext<Account>` |
| `async`, `await` | `start` and `get ()` in a `tasks` block. Any function can wait. |
| `delete`, `free` | Nothing. Memory is freed when nothing refers to it. |
| `unsafe`, a pointer | There is none |
