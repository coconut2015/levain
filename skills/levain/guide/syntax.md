# Syntax

The style is a part of the language, and a mistake in it is an error: one statement on each line, 4 spaces, each brace on its own
line, `LikeThis` for classes, `likeThis` for functions and variables, `LIKE_THIS` for constants. Inside of parentheses, a line can
be broken anywhere.

```levain
/// What is written like this is the comment of what follows.
class Counter
{
    static const int64 MAX = 1_000

    const String name
    int64 value

    /// The 'const' at the end: it does not change the object.
    const bool isFull () const
    {
        return this.value >= MAX
    }

    void add (const int64 amount)
        requires amount >= 0 and amount <= MAX
        requires this.value <= MAX
    {
        this.value += amount
    }

    static Counter start (const String name)
    {
        return Counter (name: copy (name), value: 0)
    }
}

class Main
{
    /// Without 'const', it changes the variable of the caller.
    static void addFee (int64 amount)
    {
        amount += 5
    }

    static const int32 main (const String[] arguments)
    {
        Counter counter = Counter.start ("visits")
        for (int64 i = 0; i < 4; ++i)
        {
            if (i == 0)
            {
                continue
            }
            else if (i == 2)
            {
                print ("two")
            }
            else
            {
                counter.add (i)
            }
        }
        int64 total = counter.value
        Main.addFee (&total)
        while (total > 100)
        {
            total = total / 2
        }
        print (counter.name, total, counter.isFull ())
        for (const int64 number in [3, 4])
        {
            print (number)
        }
        switch (total)
        {
            case 9:
                print ("nine")
                break
            default:
                print ("another one")
        }
        return 0
    }
}
```

```output
two
visits 9 false
3
4
nine
```

- **A missing `const` is an error.** What nothing changes is `const`: variables, parameters, fields.
- A result that is a number, a `bool` or a text is `const` too. An object that the caller can change is not.
- An assignment and `++i` are statements without a value. They cannot be in a condition.
- `switch` goes on with the next `case` without `break`. It works for integers, characters and enums.
- `return` without a value ends a `void` function.
- Names are needed for the arguments whose type another parameter has too. Naming all of them is fine.
- A function that returns something needs a `return` at its end, also after a `while (true)`.
- A constant is a number, a `bool`, a `char`, a text or the value of an enum, and no array.
- A constant of the same class is written without the class, and one of another class with it: `Counter.MAX`.
- These words cannot be names: `and`, `as`, `break`, `case`, `catch`, `class`, `complete`, `const`, `continue`, `default`, `else`, `ensures`, `enum`,
  `exists`, `finally`, `for`, `forall`, `if`, `import`, `in`, `interface`, `invariant`, `never`, `not`, `only`, `or`, `override`, `public`, `requires`,
  `return`, `static`, `switch`, `synchronized`, `template`, `this`, `throw`, `throws`, `transaction`, `try`, `virtual`, `while`, and the types.
- There is no longest line. A blank line can be anywhere between statements and functions.
- `a ? b : c` exists for single values, but not one in another.
- A program starts with one `static const int32 main (const String[] arguments)`, also if it needs no arguments. It returns the exit code, 0 to 255, and `0` if all went well.
  The name of the program is not in `arguments`.
- `levain run file.lev` runs a single file, and `levain run file.lev -- a b` gives it arguments.
