# Tasks

A `tasks` block starts tasks, and ends when all of them have ended. So none is ever left behind:

```levain
import system:Duration
import system:Exception
import system:Task
import system:TimeoutException

class EmptyException : Exception
{
}

class Account
{
    int64 balance

    void deposit (const int64 amount)
    {
        this.balance = int64.saturatingAdd (this.balance, amount)
    }
}

class Main
{
    static const int64 add (const int64[] values)
    {
        if (values.length == 0)
        {
            throw EmptyException ("nothing to add")
        }
        int64 sum = 0
        for (const int64 value in values)
        {
            sum = int64.wrappingAdd (sum, value)
        }
        return sum
    }

    static const int64 addBoth (const int64[] left, const int64[] right)
    {
        tasks
        {
            const Task<int64> first = start Main.add (left)
            const Task<int64> second = start Main.add (right)
            const int64 sum = first.get ()
            const int64 other = second.get ()
            return int64.wrappingAdd (sum, other)
        }
    }

    static void count ()
    {
        int64 rounds = 0
        while (not Task.isStopped ())
        {
            rounds = int64.wrappingAdd (rounds, 1)
        }
    }

    static const bool countInTime ()
    {
        try
        {
            tasks within Duration.milliseconds (20)
            {
                start Main.count ()
            }
            return true
        }
        catch (const TimeoutException exception)
        {
            return false
        }
    }

    static const int32 main (const String[] arguments)
    {
        try
        {
            const int64 sum = Main.addBoth (left: [1, 2], right: [3])
            print (sum)
        }
        catch (const EmptyException exception)
        {
            print (exception.getMessage ())
        }

        Account account = Account (balance: 1)
        tasks
        {
            const Task<void> deposit = start account.deposit (4)
            deposit.get ()
            print (account.balance)
        }

        int64[] numbers = [1, 2, 3]
        @parallel
        for (int64& number in numbers)
        {
            number = number * 10
        }
        print (numbers[0], numbers[2], Main.countInTime ())
        return 0
    }
}
```

```output
6
5
10 30 false
```

- `start` needs a call. A `Task<T>` is a name for it, and `get ()` waits and hands out the result **once**.
- **The exceptions of a task come out of its `get ()`.** A task that can throw needs one on each way through the block.
- If a task ends with an error, the others are stopped, and the block ends with that error.
- `stop ()` only asks. The task stops where it waits, or asks `Task.isStopped ()`.
- What a task changes, nobody else can use until its `get ()`. Several tasks can read the same.
- What a task returns needs `copy` if it is a part of its arguments.
- **`@parallel`** is for a loop through an array whose rounds only change their own element.
- The compiler refuses each data race. To change something together, see [sharing](sharing.md).
