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

    static const int32 main (const String[] arguments)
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
        return 0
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
- **To read an integer: `int64.parse (text)`** throws `NumberFormatException` if the text is no number of that type, and
  `int64.tryParse (text)` is an `int64?`, which is `null` then. Each integer type has both. Spaces, `_` and `0x` are not allowed, and no `-` for `uint64` and the like.
  There is none for `float64` yet.
- Bit operations need parentheses next to others: `(a & b) == 0`.
- Before a field or a variable that can change is compared with `null`, give it a `const` name.
- `print` writes numbers, characters, texts and bools, but no arrays and objects.

## Constructors

```levain
class Table
{
    const int64 columns
    int64[] cells

    Table (const int64 rows, const int64 columns)
        requires rows > 0 and rows < 1000
        requires columns > 0 and columns < 1000
        ensures this.columns == columns
    {
        this.columns = columns
        this.cells = array (rows * columns, 0)
        this.cells[0] = 1
    }
}

class Main
{
    static const int32 main (const String[] arguments)
    {
        const Table table = Table (rows: 2, columns: 3)
        print (table.columns, table.cells.length, table.cells[0])
        return 0
    }
}
```

```output
3 6 1
```

- Each field gets its value once, in a statement outside of any other block. After the last one, `this` is the whole object, and only then it can change.
  So an array that a loop fills comes last.
- When the last field gets its value, all fields move into the object. So do not use names for parts of them after that; get them again.
- There is no `return`, and no second constructor. Other ways to make an object are `static` functions with a name.
- A class with a base class calls its constructor: `Square (const int64 side) : Shape (name: "square")`. Then `this` is only for fields if others can
  inherit from the class.
- A class without a constructor is made with all of its fields by name.

## Arrays and the bytes of a text

```levain
class Item
{
    const String name
    int64 count

    void take (const int64 number)
    {
        this.count -= number
    }
}

class Stock
{
    Item[] items

    void take (const int64 index, const int64 number)
    {
        this.items[index].take (number)
    }
}

class Main
{
    /// 'text[i]' is a byte, a 'uint8', and 'i' counts bytes. ' ' is one too, where a byte is expected.
    static const int64 countSpaces (const String text)
    {
        int64 count = 0
        for (int64 i = 0; i < text.byteLength; ++i)
        {
            if (text[i] == ' ')
            {
                ++count
            }
        }
        return count
    }

    /// For all characters, and not only those of ASCII.
    static const int64 countAccents (const String text)
    {
        int64 count = 0
        for (const char c in text.chars ())
        {
            if (c == 'é')
            {
                ++count
            }
        }
        return count
    }

    static int64[] makeNumbers (const int64 length)
        requires length >= 0
    {
        int64[] numbers = array (length, 0)
        for (int64 i = 0; i < length; ++i)
            invariant numbers.length == length
        {
            numbers[i] = i * i
        }
        return numbers
    }

    static void clearAll (int64[] numbers)
    {
        numbers.fill (0)
    }

    static const int32 main (const String[] arguments)
    {
        Stock stock = Stock ([Item (name: "pear", count: 5)])
        stock.take (index: 0, number: 2)
        print (stock.items[0].count)
        print (Main.countSpaces ("a b c"), Main.countAccents ("été"))
        int64[] numbers = copy (Main.makeNumbers (4))
        print (numbers[3])
        Main.clearAll (&numbers)
        print (numbers[3], numbers.length)
        return 0
    }
}
```

```output
3
2 2
9
0 4
```

- **An array has one name that can change it.** So `copy` is needed for a second one, also if it becomes a field: `Row (cells: copy (cells))`.
- **What a function returns needs it too, if it has an array and will change**: `copy (Main.makeNumbers (4))`. It costs nothing if nobody else
  has the array. A `const` name needs none.
- A new object goes into an array without it: `items.append (Item (...))`. One with a name needs it: `items.append (copy (item))`.
- `==` compares numbers, texts, characters, bools, enums and links, but no arrays and objects.

| Function | |
|---|---|
| `array (count, value)` | A new array with `count` times the same |
| `append (x)`, `appendAll (others)` | Adds at the end |
| `insert (index: i, value: x)` | Adds in front of `i` |
| `removeLast ()`, `removeAt (i)` | Takes one out, and returns it |
| `removeSwap (i)` | The same, and the last one takes its place. It is fast. |
| `removeRange (from: i, to: j)`, `truncate (length)`, `clear ()` | Takes out several. `j` is not included. |
| `removeIf (test)` | Takes out all for which the lambda is true |
| `resize (length: n, value: x)`, `fill (x)` | Makes it longer or shorter, or sets all |
| `swap (i, j)`, `reverse ()`, `sort (less)` | Another order |
| `contains (x)`, `indexOf (x)` | Whether, and where it is, or `null` |
| `binarySearch (x, less: less)` | The same in a sorted array, and fast |
| `slice (from: i, to: j)` | A part to read, without a copy |
| `reserve (count)`, `capacity` | Room for so many, for speed |

What removes and returns something is a statement or a whole value.
