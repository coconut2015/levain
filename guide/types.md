# Types

| Type | Values |
|---|---|
| `int8` to `int64`, `uint8` to `uint64` | Integers. A result that does not fit is an error, in each build. |
| `float16`, `bfloat16`, `float32`, `float64` | Floating point numbers |
| `bool`, `char` | `char` is a character of Unicode, and not a number |
| `String` | Text in UTF-8 that never changes |
| `T[]` | An array that can grow |
| `T[max]` | An array with a cap. All of its room is made at once. |
| `T[8]` | An array with a fixed length, in the variable itself |
| `T?` | A `T` or `null` |

A literal is an `int64`, or a `float64` with a point, if nothing else is expected.

```levain
enum Color
{
    RED
    GREEN
}

class User
{
    const String name
    const int64 age
}

class Main
{
    static const bool isWarm (const Color color)
    {
        return color == Color.RED
    }

    static User? find (const User[] users, const String name)
    {
        for (const User user in users)
        {
            if (user.name == name)
            {
                return copy (user)
            }
        }
        return null
    }

    static void main ()
    {
        const int32 count = 500
        const int64 total = int64 (count)
        const int8 lowest = int8.truncate (count)
        const int64 wrapped = int64.wrappingAdd (total, 1)
        print (total, lowest, wrapped, 7 / 2, 7.0 / 2.0)

        int64[] values = [3, 1, 2]
        values.append (5)
        values.sort ((const int64 a, const int64 b) => a < b)
        const int64 last = values.removeLast ()
        print (values.length, values[0], last, values.contains (2))

        const User? found = Main.find ([User (name: "Ada", age: 36)], "Ada")
        if (found != null)
        {
            print (found.name, found.age)
        }

        const String text = String.concat ("caf", "é")
        print (text.byteLength, text.charLength (), text[0] == 'c')
        print (Main.isWarm (Color.GREEN), Color.GREEN.index)
    }
}
```

```output
500 -12 501 3 3.5
3 1 5 true
Ada 36
5 4 true
false 1
```

- Of integers, `wrappingAdd`, `wrappingSub` and `wrappingMul` wrap around. `saturatingAdd` and the like stop at the limit.
- Bit operations need parentheses next to others: `(a & b) == 0`.
- Arrays have `append`, `appendAll`, `insert`, `removeLast`, `removeAt`, `removeSwap`, `removeRange`, `removeIf`, `truncate`, `clear`, `resize`, `fill`,
  `swap`, `reverse`, `sort`, `indexOf`, `binarySearch`, `contains`, `slice`, `reserve`. What takes something out is a statement or a
  whole value.
- `values.slice (from: i, to: j)` reads a part without a copy.
- Before a field or a variable that can change is compared with `null`, give it a `const` name.
- `print` writes numbers, characters, texts and bools, but no arrays and objects.
