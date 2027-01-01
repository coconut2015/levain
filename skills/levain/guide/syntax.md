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

    static void main ()
    {
        Counter counter = Counter.start ("visits")
        for (int64 i = 0; i < 4; ++i)
        {
            if (i % 2 == 0)
            {
                continue
            }
            counter.add (i)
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
    }
}
```

```output
visits 9 false
3
4
nine
```

- **A missing `const` is an error.** What nothing changes is `const`: variables, parameters, fields.
- A result that is a number, a `bool` or a text is `const` too. An object that the caller can change is not.
- An assignment and `++i` are statements without a value. They cannot be in a condition.
- `switch` goes on with the next `case` without `break`. It works for integers, characters and enums.
- `a ? b : c` exists for single values, but not one in another.
- A program starts with one `static void main ()`. `levain run file.lev` runs a single file.
