# Exceptions and errors

- **An exception** is expected, such as a missing file. Its class inherits from `Exception`, and its name ends so.
- **An error** is a mistake in the program, such as an index that is too large. Only the checks of the language and of `system` make them.
  An error ends the program, or the task, unless a `catch (const Error error)` keeps it going.

```levain
import system:Error
import system:Exception
import system:Releasable

class WrongLineException : Exception
{
    const int64 number
}

class File : Releasable
{
    const String name
    bool isDone

    @overrides
    const bool isReleased () const
    {
        return this.isDone
    }

    @overrides
    void release ()
    {
        this.isDone = true
        print ("released", this.name)
    }
}

class Reader
{
    static const int64 parse (const String line, const int64 number)
    {
        if (line.byteLength < 3)
        {
            throw WrongLineException (message: "a line is too short", number: number)
        }
        return line.byteLength
    }

    static const int64 readAll (const String[] lines)
        throws only WrongLineException
    {
        const File file = File (name: "input", isDone: false)
        int64 sum = 0
        for (int64 i = 0; i < lines.length; ++i)
        {
            const int64 length = Reader.parse (lines[i], i)
            sum += length
        }
        print ("read", file.name)
        return sum
    }

    static void tryToRead (const String[] lines)
    {
        try
        {
            const int64 sum = Reader.readAll (lines)
            print (sum)
        }
        catch (const WrongLineException exception)
        {
            print (exception.getMessage (), exception.number)
        }
        catch (const Error error)
        {
            print ("a bug:", error.getMessage ())
        }
    }

    static const int32 main (const String[] arguments)
    {
        Reader.tryToRead (["one", "three"])
        Reader.tryToRead (["one", "-"])
        return 0
    }
}
```

```output
read input
released input
8
released input
a line is too short 1
```

- A call that can throw is a statement, or the whole value after `=` or `return`.
- Nobody declares exceptions. `levain query exceptions Reader.readAll` lists them, with the way of each.
- The first field of each exception is its `message`. With fields of its own, all are named: `WrongLineException (message: "...", number: 3)`.
- A `try` that only catches exceptions can change what is outside of it.
- `throw` takes a new object, or the one of the `catch` around it.
- **A `Releasable` is released at the end of its block** on every way out. Nobody calls `release ()` for that.
- A block that catches errors changes nothing from outside of it, since an error can stop it halfway.

## All or nothing

A `transaction` changes nothing outside of it. Only if all of it worked, `complete` hands its values to variables of the function, and
that cannot fail. So there is no half of a change:

```levain
import system:Exception

class NegativeException : Exception
{
}

class Main
{
    static const int64 check (const int64 value)
    {
        if (value < 0)
        {
            throw NegativeException ("negative")
        }
        return value
    }

    static const bool addAll (const int64[] values, int64 total)
    {
        const int64 newTotal
        transaction (adding)
        {
            int64 sum = total
            for (const int64 value in values)
            {
                const int64 checked = Main.check (value)
                sum += checked
            }
        }
        complete
        {
            newTotal = sum
        }
        if (adding.isSuccessful ())
        {
            total = newTotal
        }
        return adding.isSuccessful ()
    }

    static const int32 main (const String[] arguments)
    {
        int64 total = 10
        const bool isAdded = Main.addAll ([1, 2], &total)
        const bool isAddedToo = Main.addAll ([5, -1], &total)
        print (isAdded, isAddedToo, total)
        return 0
    }
}
```

```output
true false 13
```

`adding.getException ()` and `adding.getError ()` say why it failed, or are `null`.
