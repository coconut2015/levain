# Threads

**Status: decided.** The first part of step 1 is built: `tasks`, `start` and `get ()`. Details of the syntax can still change. The decisions are at the
end. The examples use the syntax of [syntax.md](syntax.md).

It covers tasks, data that several of them share, waiting, and the known patterns: async, producer and consumer, one
writer with many readers, and others.

## The idea

**Nothing changes while somebody else can see it.** This rule holds in Levain already, and the proofs need it. Threads
must not break it, so each way to share something is one of these:

| | Who can see it | Who can change it |
|---|---|---|
| Read together | many tasks | nobody, as long as they run |
| Lent to one | one task | that task |
| Handed over | first one task, then another one | the one that has it |
| SharedContext | whoever has the lock | whoever has the lock |

There is no fifth way. So a data race is an error when compiling, and not something to find in production.

What follows for the language:

- **The programmer sees tasks, a monitor and queues.** The mutex, condition variables and waiting for I/O are inside the
  runtime.
- **No `async` and `await`.** A function that waits looks like any other.
- **The compiler infers facts, and people write limits**, as everywhere. That a function can wait is a fact. `never
  waits` is a limit.

## 1. Tasks

A task is a call that runs at the same time as the rest. It is started in a `tasks` block, and **the block ends only when
all of its tasks have ended**:

```
tasks
{
    const Task<int64> left = start Main.sum (firstHalf)
    const Task<int64> right = start Main.sum (secondHalf)
    print (left.get () + right.get ())
}
```

- `start` stands in front of a call. `get ()` waits for its end and gives the result.
- **Each task has one `get ()` or one `stop ()`**, and a second one is an error when compiling. The result is handed over
  with it, and who needs it twice gives it a name.
- A `Task` cannot leave its block. So no task is forgotten, and none runs on after the function that started it.
- A task can have `tasks` blocks of its own.
- What runs as long as the program is a task in a block of `main`.

**What a task can use** follows from the signature of the function:

- **A `const` argument is read together.** Nobody can change it until the task has ended.
- **An argument with `&` is lent.** Nobody else can even read it until then.
- A task has ended for these rules after its `get ()`, or at the end of the block.
- **What a task refers to is declared outside of the `tasks` block, or directly in it.** What is declared in a block
  inside of it, such as a loop, would be gone too early.
- **What is made in the arguments belongs to the task**, as in a message (section 3).

These are the rules for a field with `&` ([syntax.md](syntax.md), "Referring to something without a copy"). A `Task` refers
to the arguments, and the end of the block uses it once more.

**What the prover knows:** the `requires` of the function has to hold at the `start`. Since nobody changes the arguments
after that, it still holds when the task really begins. The `ensures` is known after `get ()`, and not after `stop ()` or the
end of the block alone.

Both hold only for a condition that depends on nothing but the arguments and the result. `Memory.used ()` is about the
context of the task, and not about that of the one who starts it. So such a `requires` or `ensures` is checked in the task,
and the one who starts it knows nothing from it.

**The way out of the block** has a fixed order, whatever the reason for it: first all tasks have ended, then what is declared
in the block is released, and then the memory goes. So a task can use a file that the block releases.

### Memory

**Each task has a context of its own**, so allocating needs no lock. When the task has ended, the context goes to the
one who started it, and lasts until the end of the `tasks` block. That of a task without a name is released at once, so a
server can start one for each request. So `get ()` copies nothing, and what has to stay for longer needs `copy`, as with
`@context`.

Two things are not safe from another thread, and the compiler has to reject them:

- **Counters.** Texts and arrays have counters without locks. A name that counts, for something that is read together,
  would change the counter from several threads. So a task that keeps such a text writes `copy (name)`. Reading does not
  count, and stays free. A function that keeps or returns what it was given gets a fact that says so. **Built:** `levain
  facts` says `counts texts or arrays of name`. A name such as `const String name = item.name` counts nothing if the compiler
  finds that `item` keeps the text for long enough, so a change of a function can also change this fact.
- **The memory of others.** What was lent belongs to the context of somebody else. A task can change its numbers and
  elements, but not make an array longer or replace a text, since that would get memory there or give some back. It
  returns a new one instead. **Built:** `gets or frees memory of account`.

The other way is to make all counters atomic. That is simple, but each program would pay for it, also one without
threads. A check of the owner at each count is between the two. **Measured** in seconds, on an Apple M6 with `--release` and
without proofs, always with one thread:

| Program | Counters as they are | Atomic | Check of the owner |
|---|---|---|---|
| Keeps another name for a text, a billion times, and does nothing else | 0.57 | 1.42 | 0.74 |
| Sorts records with texts | 0.20 | 0.21 | 0.24 |
| Makes and reads small objects with texts | 0.21 | 0.27 | 0.22 |
| Objects of classes with `virtual` functions | 0.11 | 0.12 | 0.12 |

So neither is free: atomic counters cost up to a third in a program that does something, and the check up to a fifth. The
counters stay as they are, and a task writes `copy`. It was not measured on x86.

### Exceptions and errors

- **An exception of a task comes out of `get ()`**, so `const int64 sum = left.get ()`. If a task can throw, each way
  through the block that ends normally has to call its `get ()` or `stop ()`. Otherwise the exception would be lost without
  anybody saying so.
- **A task without a name cannot throw**, since nobody could get the exception. Such a worker catches its exceptions itself.
- **An exception that leaves the block** stops the other tasks first and waits for them.
- **An error in a task stops the one who started it**, as soon as that waits for anything but this task, and then the other
  tasks of the block. At the end of the block the error goes on. No `catch` in the block gets it on the way, since it is not an error of what
  the block waits for. At its own `get ()` the error comes out as any other, and if a `catch` in the block gets it there, the
  other tasks go on. So they are only asked once the one who started them waits, and not by the task itself. A service catches it in the task of each request, so one bad request does not end the others.
  This needs errors that can be caught.
- An object in the middle of a change is handled as after any error: nobody can use it if its invariant does not hold.

### Stopping

**A task is asked to stop, and never killed.**

- **The normal end of a block only waits** for its tasks, and stops none. So workers finish what is in their queue.
- An exception, an error or the end of a time limit asks all tasks of the block to stop, and then waits for them.
- `task.stop ()` asks one, and does not wait. It says that nobody wants the result any more, so there is no `get ()`
  afterwards, and an exception of this task is dropped. An error is not. A task that has ended already is not changed by it.
- It stops at the next place where it waits, also if that would be over at once. A long calculation asks `Task.isStopped ()` itself. That
  is also true if another task of a block around it has failed, and in a `finally`.
- **The tasks of a block are asked at its end, and not when a `finally` in it starts.** A `get ()` in the `finally` ends as it would without stopping, so it needs a whole result. If the task knew earlier, it could end with
  half of one, and nobody would notice. A task that only ends when it is asked needs a `stop ()` there, since a `get ()` of it waits forever in the normal case too.
- **The end of a `tasks` block is such a place too.** A task that is asked there, or at a `release ()` of the block, asks its own tasks,
  waits for them, releases what is open, and stops after that.
- Stopping runs each `finally` and `release ()`, as an error does. It cannot be caught, and nothing is printed.
- **A task only stops where it waits outside of each `finally` and `release ()`**, also outside of those of its callers. In them, a wait ends as it would without stopping,
  whether the task is asked to stop then or is stopping already. It goes on after them, up to the next such place. What a `release ()` ensures belongs to it, and `isReleased ()` is protected too. So nothing is released halfway, or twice, and being
  asked alone stops nothing. A `release ()` that can wait for long has to have a time limit itself.
- **An error in a `finally` or `release ()` takes the place of the stop, and ends the task.** Nothing that the stop would have passed can catch it: no `catch`, and no
  `transaction`. The runtime remembers that the task is being stopped, also if another error follows. The one who started the task gets
  the error, as any error of a task.
- **For `never errors`**, such an error leaves the function, whatever is around it. So the compiler has a fact for it: an error that a function can end with while it stops.
  It comes from a `finally` or `release ()` around a place where the task can stop, also through calls, interfaces and libraries. No `catch` and no `transaction` takes it away.
  The end of a `tasks` block is such a `finally`, so an error of its tasks counts too. A function that starts a task which can have an
  error can therefore not promise `never errors`, whoever catches the error.
- It is not an exception. Otherwise each function that waits could throw one, and a `catch` could stop it from stopping.
- **It leaves objects as an error does.** One that was lent and is in the middle of a change cannot be used any more if its
  invariant does not hold. Nothing waits with a lock, so what is in a `SharedContext` is never left like that by stopping.

### Parallel loops

```
@parallel
for (Account& account in accounts)
{
    account.addInterest ()
}
```

**Built.**

- A round can change its own element, with the same limits as for what is lent. All around it is read together, as in a
  lambda. So a sum is not a loop of this kind, but a function of the library.
- A round cannot `break`, or wait for another one.
- If several rounds throw, the exception of the first one in the array comes out, as without `@parallel`. Each part of the array goes on until its first
  exception, whatever the others do. So what is in the array after that does not depend on timing. An error in any part comes out before all exceptions.
- A loop has no `invariant`, and waits for its rounds. So it cannot be in a `synchronized` block, or in a round of another one.
- **The array is divided the same way on each computer**, also for the functions of the library. So a sum of floating point
  numbers does not depend on how many processors there are.

## 2. Data that several tasks share

**Built:** `SharedContext` with a `synchronized` block for one or several objects, for changing or only reading, `when`, and singletons with one. `never waits` limits a function, and `SharedContext.from` takes over a `Context`. `@shared` is checked at classes and interfaces. `Atomic` is for single numbers. `ReadWriteContext` lets several read at once. In a `PublishedContext`, readers never wait.

The model is the **monitor**: a lock and the data that it protects are one object. The data can only be reached with the
lock, so nobody can forget it.

```
const SharedContext<Account> shared = SharedContext<Account> (Account (balance: 0))
```

```
synchronized (Account account in shared)
    when account.balance >= amount
{
    account.withdraw (amount)
}
```

- **`when` waits until the condition holds.** It takes the place of `wait` and `notify`: the runtime looks again whenever
  somebody has changed the object. A forgotten `notify`, or an `if` that had to be a `while`, cannot happen. The
  condition follows the rules of an invariant. Besides the object, it can only use what nobody changes while it waits,
  such as `amount` here. Otherwise it could become true and nobody would look.
- **`const` makes it a reader**: `synchronized (const Account account in shared)`.
- **Nothing gets out of the block** but by `copy`. The object cannot have other names outside.
- What is in a `SharedContext` has a context of its own, which the lock protects too. The block of a writer makes its memory there, if it has only one object, and `copy` goes in and out, as [contexts.md](contexts.md) says. It is only made when something needs memory, so a single number in one stays small.
- **A reader puts nothing there**, since several of them can be in the block at once. For it, the object is read together:
  what it makes is in its own context, a `copy` to there is an error, and what it keeps needs one.
- **The object owns all that it refers to.** A class with a field such as `const Item& item` cannot be in one, since `copy`
  copies only the reference, and the item could be gone first. The same holds for the types of messages.

**The invariants of the class are the contract of the monitor.** Whoever gets the lock can rely on them, and they hold
again when the block ends. The prover knows the invariants and the `when` at the start of the block, and nothing else
about the object. An exception that leaves the block has to leave the object whole too. If an error leaves it in the
middle of a change, the next one who uses it gets an error, and no wrong data.

**The word is `synchronized`, as in Java.** It was `lock` at first, which sounds like a mutex that somebody takes and gives back. C# uses `lock`
for the same.

### One statement, three types

The same `synchronized` block works for one at a time, for one writer with many readers, and for readers that never wait. Only the type
says which one it is, so a program can change it later in one place, if the class can be copied where `PublishedContext` needs it:

| Type | A reader (`const`) | A writer | Good for |
|---|---|---|---|
| `SharedContext<T>` | waits for everybody | waits for everybody | Short changes. The normal choice. |
| `ReadWriteContext<T>` | waits only for a writer | waits for everybody | Long reading, few changes |
| `PublishedContext<T>` | never waits, and sees the last finished version | waits for other writers, and changes a copy | Settings and tables that everybody reads |

- **Built:** in a `ReadWriteContext`, a writer that waits goes before new readers, and after it all readers that wait go on. So everybody gets a turn.
- Readers at the same time must not count texts, since counters are plain numbers. So the compiler checks a reading block as a round of a `@parallel` loop.
- **Built:** in a `PublishedContext`, the end of a writing block publishes the copy at once. After an exception or an error the copy is
  thrown away, and readers never notice. An old version is freed when its last reader is done.
- `when` with a `PublishedContext` is only for writers. A reader never waits, so it can also be in another `synchronized` block and in a function that `never waits`.
- A block that changes two of them publishes each by itself. A reader of both can get one new and one old version.
- **A `PublishedContext` needs a class that can be copied.** So it cannot have a `Releasable` or an object with one in it, and an old
  version never has anything to release. For now it cannot have a `Link` either, also not in an array or an object in it, since the links of a copy would still be for the old version
  (decision 7 in `design/contexts.md`).

### No waiting with a lock

**In a `synchronized` block, nothing can wait**: no `get ()`, no queue, no reading from a file or the network, and no other
`synchronized` block. The compiler knows which functions can wait, also through others. That keeps locks short, and two tasks can never
wait for each other's lock. `print` is allowed, although it writes to a file.

**A call that gives a singleton can wait**, since another task may be making it at that moment. So it comes before the
block: `const Settings settings = Settings.getInstance ()`. In `synchronized (Statistics all in Shared.getInstance ().statistics)` it runs
before the lock is taken, so that is fine.

Who needs two objects takes both at once:

```
synchronized (Account from in first, Account to in second)
{
    from.transferTo (&to, amount)
}
```

The runtime always takes them in the same order, whatever the order here. If both are the same object, it is an error, as
`ada.transferTo (&ada, 30)` is.

### `const`, and what the prover may not know

A `SharedContext` is `const` and is read together like all else, although what is in it changes. The same holds for
`ReadWriteContext`, `PublishedContext`, `MessageQueue` and `Atomic`, and for nothing else. So:

- No contract can look into one, and no invariant of the object around it.
- Two `synchronized` blocks for the same object have nothing to do with each other. The prover forgets everything in between.

### Singletons

This answers the open question of [syntax.md](syntax.md), "Singletons". **A task can use a singleton that nobody can
change, or one of the types above:**

```
@singleton
public class Shared
{
    public const SharedContext<Statistics> statistics

    public static const Shared& getInstance ()
    {
        return Shared (statistics: SharedContext<Statistics> (Statistics (requests: 0)))
    }
}
```

The compiler knows which functions change a singleton, so using another one in a task is an error. Programs without tasks
stay as they are.

### `@shared`: a class for several tasks

**Decided: `@shared` promises that several tasks can use the same object at once**, and the compiler checks it:

```
@shared
public class Statistics
{
    const String name
    const Atomic<int64> requests
    const SharedContext<HashMap<String, int64>> errors
}
```

- **Each field has to be `const`**, also those that it inherits, and one of these: a value that nobody can ever change, one of the types above, or an object that only has such parts. What is in a `const` field can never change, so its class can have fields without `const`. Anything else is an error at that field.
  Without `const`, one task could replace a `SharedContext` while another one has its lock.
- A field that refers to somebody else's object, such as `const Item& item`, is an error, since its owner can change it later. Only a singleton that is shareable itself can be referred to.
- A `Releasable` cannot be `@shared`, since `release ()` changes it.
- **A class or an interface from which others inherit can only be shared if it has `@shared`**, which then holds for all of them. Without it, nobody knows what a class that inherits from it adds. So the compiler only
  finds out by itself about classes that nothing can inherit from.
- **What a task keeps of it needs `copy`**, as for all that is read together. The counters of texts have no locks.
- **It is a limit, as `never throws` is, and not needed.** The compiler knows for each class whether tasks can share it, and `levain facts` shows it. The annotation keeps it that way, so a
  change that breaks it is found in the class, and not where somebody starts a task.
- A class that inherits from such a class has to be `@shared` too, and so does one that implements a `@shared` interface. Otherwise an object could break what its type promises.
- In a template, it is checked for each instance, since it depends on the types.
- **It makes nothing shareable, and adds no lock.** `SharedContext` and the others do that, and their name says how. So it only stands at a class or an interface, and never at a variable.

### Single numbers

**Built.** `Atomic<int64>`, and the same for the other integers and `bool`, is for counters and flags: `add`, `getAndAdd`, `get`, `set` and
`compareAndSet`. `getAndAdd` gives each task another number, and a sum that does not fit is an error, as everywhere. All tasks see all changes in the same order. The weaker orders of C++ are left out, since hardly anybody
gets them right.

## 3. Handing data over

```
const MessageQueue<Job> jobs = MessageQueue<Job> (max: 100)
```

- `send` waits while the queue is full, and `receive` while it is empty. **There is always a maximum**, so a fast sender
  cannot fill the memory.
- Several tasks can send and receive. Each message goes to one of them, in the order in which they were sent.
- `finish ()` says that nothing more comes. A loop over the queue ends when it is finished and empty:

```
for (const Job job in jobs)
{
    job.run ()
}
```

- **A message has memory of its own**, which goes from one task to the other. An object is sent with `send (copy (job))`. A
  new one is made in the memory of the message, so `send (Job (id: 3))` copies nothing. What it keeps from outside is copied,
  as in `send (Job (copy (line)))`. The same holds for the first object of a `SharedContext`.

- **A `Releasable` and a `Context` are handed over by their name**, as to a field: `send (file)`, `send (shop)`. Nothing is copied. The name is gone from the call on, and the object belongs to `send` while that waits for room. If `send`
  ends with an exception or a stop, it releases or frees the object. What is still in a queue at its end is released or freed there.

**After `finish ()`:**

- What is in the queue can still be received. After that, `receive ()` throws `QueueFinishedException`, also for those that
  were waiting already. The loop catches it, and is the normal way.
- `send` is an error, also for those that were waiting for a place. Whoever calls `finish ()` has to know that all senders are
  done, for example since their `tasks` block has ended.
- A second `finish ()` does nothing.

**Which one to take:** a queue if data moves from one task to another one, a `SharedContext` if several need the same data.

## 4. Waiting

**A function that waits looks like any other one**: `const String line = file.readLine ()`. In languages with `async`,
there are two kinds of functions, and the second kind spreads to all callers. Here it is a fact:

- `levain facts` and `levain query` show which functions can wait, and through what.
- `never waits` is a limit for a function, like `never allocates`.

To wait for whatever comes first:

```
wait
{
    case const Job job in jobs:
        job.run ()
    case within Duration.seconds (5):
        print ("nothing to do")
}
```

(Done. Each `case` ends by itself, so a `break` in it is refused, since it could also mean the loop around the `wait`.)

If several are ready, the first one in the source is taken. A queue that is finished and empty is left out. If all of them are,
and there is no `within`, the `wait` throws `QueueFinishedException`. A time limit for a whole block is `tasks within
Duration.seconds (5)`. When the time is over, its tasks are stopped, and the block throws `TimeoutException`. (Done. It can stop
halfway, so it changes nothing from outside, and a result leaves it with `return`.)

**How the runtime waits** is not visible in a program, so it can change:

1. At first, each task is a thread of the operating system. That is simple, works with every debugger, and is enough for
   hundreds of tasks.
2. Later, a task that waits for I/O is put aside, and `epoll` or `kqueue` wakes it. Then a hundred thousand connections
   need only a few threads. Programs stay the same.

**What the compiler cannot find:** tasks that wait for each other through queues or `get ()`. When all tasks of a program
wait, and none of them for I/O or a time, the runtime notices it and ends with an error that lists where each one waits.

## 5. The known patterns

| Pattern | In Levain |
|---|---|
| Fork and join | A `tasks` block |
| Async and futures | `start` and `get ()` |
| Data parallel, map | `@parallel` in front of a `for` |
| Producer and consumer, pipeline | `MessageQueue`, one between two steps |
| Pool of workers | Some tasks with a loop over the same `MessageQueue` |
| Actor | A task with an object of its own and a `MessageQueue` |
| Mutual exclusion, monitor | `SharedContext` |
| Condition variable | `when` |
| One writer or many readers | `ReadWriteContext` |
| One writer, readers never wait (copy on write, RCU) | `PublishedContext` |
| Semaphore | A number in a `SharedContext`, with `when free.count > 0` |
| Barrier, latch | The end of a `tasks` block |
| Made once | `@singleton` |
| Counter, flag | `Atomic` |
| Time limit, cancellation | `within`, `stop ()` |
| First answer wins | The tasks send to one `MessageQueue`. After the first `receive ()`, `stop ()` for all |

A pool of workers with a shared result:

```
const MessageQueue<Job> jobs = MessageQueue<Job> (max: 100)
const SharedContext<Statistics> statistics = SharedContext<Statistics> (Statistics (done: 0))
tasks
{
    for (int64 i = 0; i < 4; i++)
    {
        start Worker.run (jobs, statistics)
    }
    for (const String line in lines)
    {
        jobs.send (Job (copy (line)))
    }
    jobs.finish ()
}
```

```
static void run (const MessageQueue<Job> jobs, const SharedContext<Statistics> statistics)
{
    for (const Job job in jobs)
    {
        job.run ()
        synchronized (Statistics all in statistics)
        {
            all.done++
        }
    }
}
```

## 6. Tests

A mistake that depends on timing is hard to repeat. So `levain test` can choose the order in which tasks go on by a number:

- `levain test --schedules 100` runs each test with tasks in 100 different orders. If one fails, it prints the number.
- `levain test --schedule 4711` repeats exactly that one.
- **Each order has to end as the test says**, also with `throws` and `errors`. Each one is a run of its own, so none sees what
  another one left behind.
- Tasks that all wait for each other are always a failure, and never the error that `@test (errors: true)` expects.

Data races are impossible in Levain, but the order of locks and messages can still be wrong for what a program wants.

## 7. What changes in the compiler and runtime

- **Reference checker:** `Task` as a name for its arguments, until `get ()` or the end of the block.
- **Type checker:** one `get ()` or `stop ()` for each task, and types that own all they refer to.
- **Facts:** whether a function can wait, which locks it takes, whether it counts what it was given, and whether it gets or
  gives back memory of an argument.
- **Prover:** a `synchronized` block starts with an object of which only the invariants and `when` are known.
- **Runtime:** threads, the current context for each thread, and a global context that all threads can use at once: the
  `GeneralMemContext` of CookMem 2.0. A `print` writes its line at once.
- **Our own tests** run with the thread sanitizer.

**For a function that others can replace, only what is written counts.** So it can wait and can count what it is given,
unless its contract says otherwise. `never waits` covers the first. The second needs a limit too, or a `copy` in front of
each such call. That is open.

## Left out

- **Threads without a block, and killing one.** Nobody would know when they end and what they still use.
- **`async` and `await`,** as said above.
- **A bare mutex, and `wait` and `notify`.** `SharedContext` and `when` do the same, and cannot be used wrongly.
- **Locks that the same task can take twice.** The second one would see the object in the middle of a change.
- **Variables for each thread.** They are parameters that nobody sees.
- **Weaker orders for `Atomic`.**

## Steps

They come after class invariants and errors that can be caught, since `synchronized` and the errors of tasks need them, after
[transaction.md](transaction.md), and before the standard library.

Each step that brings a new way to wait also makes it a place where a task can stop.

1. `tasks`, `start`, `get ()` and `stop ()` with threads of the operating system, contexts for tasks, and the checks for
   counters and memory. **Built.** What the first part decides:
   - `tasks` and `start` are only words where nothing else can be meant, and names elsewhere. `Task` comes from `system`.
   - The memory of a task without a name is released at a later `start` or at the end of the block, since whoever has started
     it frees its arguments. A few that have ended can wait for that. Of one that failed, the error stays.
   - A task cannot return something that has to be released.
   - A task that can throw needs a `get ()` on each way through the block that ends normally. In a `switch`, one in each `case` is not enough yet, and one in a `finally` does not count for a `return` in its `try`. The
     compiler finds the ways as it finds those on which a lent object is free again.
   - A `catch` in a `tasks` block cannot be around the `get ()` of a task that changes something from outside.
2. `SharedContext` with `synchronized` and `when`, `never waits`, singletons, and `@shared`
3. `MessageQueue`, `wait`, time limits, and noticing when all tasks wait. **Built:** all of it, for what a
   `Context` can have without links, and for a `Context` itself. When all tasks wait, the program ends without a `catch` or a `finally`, since both could wait again. A `Releasable` as a message comes with files: it can have texts in the memory of the sender, which can be gone before somebody receives it, so it is open how it gets memory of its own.
4. `@parallel`. **Built**, with at most 16 parts, each of which is a task. Cheaper tasks (step 7) make it worth it for shorter loops too.
5. `Atomic`, `ReadWriteContext` and `PublishedContext` (**built**)
6. Tests with chosen orders. **Built.** One thread runs at a time, and hands its turn on before each step that others can see.
   A third of the numbers gives each step to anybody, a third lets a task go on for a while, and a third
   has ranks, so that one task can be far behind the others. Time is a number, which goes on when all wait. `--schedules 100` uses the numbers 1 to 100, so each run finds the same.
7. Cheap tasks with `epoll` and `kqueue`, together with files and the network

## Decisions

1. **No `async` and `await`.** That a function can wait is only a fact, which `never waits` limits.
2. **No waiting with a lock, not even for another lock.** It is strict, and rules out deadlocks between locks. Two objects
   need one `synchronized` block for both.
3. **A task writes `copy` for a text that it keeps**, so that counters stay fast. Atomic counters and a check of the owner
   were measured, and both cost something that can be noticed (section 1, "Memory").
4. **One statement for three types.** With `PublishedContext`, a writer changes a copy that the block makes. Elsewhere a copy is
   always written, so this is an exception from the rule.
5. **Stopping cannot be caught.** A task that has to clean up uses `finally` or `release ()`.
6. **The names:** `tasks`, `start`, `synchronized`, `when`, `wait`, `within`, `SharedContext`, `ReadWriteContext`, `PublishedContext`, `MessageQueue`.

Still open:

- the limit that says that a function which others can replace does not keep what it is given
- how a `Releasable` that is made in a loop, such as a connection, is handed over to a new task. Until then it goes through a
  `MessageQueue` to a worker.
