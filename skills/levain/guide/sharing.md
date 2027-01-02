# What several tasks share

| | For |
|---|---|
| `SharedContext<T>` | Anything that several tasks change. Each `synchronized` block has it alone. |
| `ReadWriteContext<T>` | The same, but blocks with `const` can read at once. For much reading that takes long. |
| `PublishedContext<T>` | Readers never wait, and get the last finished version. Each change copies all of it. |
| `MessageQueue<T>` | Handing things from one task to another |
| `Atomic<T>` | One number or `bool` |

These are always `const`, also as a parameter.

```levain
import system:Atomic
import system:MessageQueue
import system:SharedContext

class Job
{
    const int64 cost
}

class Statistics
{
    int64 cost
}

class Main
{
    static void work (const MessageQueue<Job> jobs, const SharedContext<Statistics> shared, const Atomic<int64> done)
    {
        for (const Job job in jobs)
        {
            synchronized (Statistics all in shared)
            {
                all.cost = int64.saturatingAdd (all.cost, job.cost)
            }
            done.add (1)
        }
    }

    static void waitFor (const SharedContext<Statistics> shared, const int64 cost)
    {
        synchronized (const Statistics all in shared)
            when all.cost >= cost
        {
            print ("enough")
        }
    }

    static const int32 main (const String[] arguments)
    {
        const MessageQueue<Job> jobs = MessageQueue<Job> (max: 10)
        const SharedContext<Statistics> shared = SharedContext<Statistics> (Statistics (cost: 0))
        const Atomic<int64> done = Atomic<int64> (0)
        tasks
        {
            for (int64 i = 0; i < 3; ++i)
            {
                start Main.work (jobs, shared, done)
            }
            start Main.waitFor (shared, 30)
            for (int64 i = 0; i < 5; ++i)
            {
                jobs.send (Job (cost: 10))
            }
            jobs.finish ()
        }
        const int64 count = done.get ()
        print (count)
        return 0
    }
}
```

```output
enough
5
```

- **Nothing waits in a `synchronized` block**: no other lock, no queue, no `get ()`. So keep it short, and do the rest before and after.
- Two objects at once: `synchronized (Account from in first, Account to in second)`. So no two blocks wait for each other.
- **`when c`** waits until `c` is true. Whoever changes the object wakes it, so there is nothing to signal.
- **Look and change in the same block.** What one block has read can be old in the next one.
- What leaves the block needs `copy`.
- A queue can have any type, also `MessageQueue<int64>`. `send` waits while `max` messages are in it. `send`, `finish` and the `for` throw
  nothing, but `receive ()` throws `QueueFinishedException`.
- `add` and `set` of an `Atomic` return nothing. `getAndAdd` returns the number from before.
- A `for` over a queue ends when it is finished and empty. `finish ()` belongs to who sends.
- `wait` takes the first message of several queues, with a `case` for each, and `case within Duration.seconds (5)` for a time limit.
- **`number.add (1)`** is one step. A `get ()` and then a `set (...)` are two, and loses changes.
- If an error leaves a block that changes something, the object is broken, and using it is an error from then on.
- If all tasks wait for each other, the program ends with an error that lists where.

Find mistakes that depend on timing with `levain test --schedules 100`.
