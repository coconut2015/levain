# Inheritance, interfaces, templates, lambdas

```levain
class Shape
{
    const String name

    virtual const int64 getArea () const
        never throws
    {
        return 0
    }
}

class Square : Shape
{
    const int64 side

    override const int64 getArea () const
    {
        return this.side * this.side
    }
}

interface Sized
{
    const int64 getSize () const
        ensures result > 0
        never throws
}

class Book : Sized
{
    const int64 pages

    invariant this.pages > 0

    @overrides
    const int64 getSize () const
    {
        return this.pages
    }
}

class Lists
{
    template <T>
    static const int64 findFirst (const T[] values, const bool (const T) test)
    {
        for (int64 i = 0; i < values.length; ++i)
        {
            if (test (values[i]))
            {
                return i
            }
        }
        return -1
    }
}

class Main
{
    static const int64 measure (const Shape shape)
    {
        return shape.getArea ()
    }

    static const int64 getTwice (const Sized sized)
    {
        return int64.saturatingMul (sized.getSize (), 2)
    }

    static const int32 main (const String[] arguments)
    {
        print (Main.measure (Square (name: "small", side: 3)))
        print (Main.getTwice (Book (pages: 120)))
        const int64 limit = 5
        print (Lists.findFirst ([2, 4, 6], (const int64 value) => value > limit))
        return 0
    }
}
```

```output
9
240
2
```

- A function can only be replaced if it is `virtual`. The new one has `override`, and keeps the contracts.
- **`class Book : Sized`** makes each `Book` a `Sized`. `@implements (Sized)` before the class only promises the functions and their
  contracts, and costs nothing. Both mark the functions with `@overrides`.
- Callers of a function that can be replaced only know what is written at it. Without
  `never throws` it can throw anything, and its calls are statements. So write that and its `ensures`.
- `template <T>` is on a line of its own. The types come from the arguments, or are written as in `Box<int64> (1)`.
- **A template can ask for an interface**: `template <K : Comparable<K>, V>`. Then only types that have it can be used, with `:` or `@implements`.
  It is one interface for each type.
- **`Comparable<T>`** of `system` has `const int64 compareTo (const T other) const`, which is less than 0 if this one comes first. All integers,
  `char` and `String` have it already, so `name.compareTo (other) < 0` works everywhere. Texts are in the order of their bytes.
- **An array of an interface or a base class has different objects**: `const Shape[] shapes = [Square (...), Strip (...)]`. `T` can be such
  a type too. Only what is after the `:` of a class counts for that, and not `@implements`.
- A function that returns an element of a `const T[]` returns `copy (values[i])`, or its index.
- The contracts of the interface hold for the class, and are not repeated there.
- A parameter for a lambda has the type `const bool (const T, const T)`: the result, and the parameters without names. The lambda writes
  the types of its parameters.
- A lambda is one expression. It can use the variables around it, but not change them.
- A class that implements `Iterable<T>` of `system` can be in `for (const T value in object)`. It has
  `getReadIterator ()`, whose `Iterator<T>` has `hasNext ()` and `next ()`.
- There is no `instanceof`. Use a `virtual` function, or an `enum` with a `switch`.
