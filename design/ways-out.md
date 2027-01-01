# Every way out of a function

**Status:** built, but for what comes with threads. It builds on errors that can be caught and on the classes of
[exceptions.md](exceptions.md), and comes before the steps of [threads.md](threads.md). The examples use the syntax of
[syntax.md](syntax.md). "Today" is the compiler with errors that can be caught,
https://github.com/coconut2015/levain/pull/52.

## The rule

**A proof has to hold on every way out of a function.** There are four:

| Way out | What it is | What a proof can say about it |
|---|---|---|
| Return | the normal end | `ensures` |
| Exception | something expected, by `throw` | `ensures (throws X)`, which is new |
| Error | a mistake, from anywhere | that there is none: `never errors` |
| Stopping | a task is asked to stop, as in [threads.md](threads.md) | nothing. It is only possible where a function waits |

- The invariants of a class hold after a return and after an exception. After an error, or when a task is stopped, an
  object whose invariant does not hold is **broken**, and each later call of its functions is an error. Only `release ()`
  and `isReleased ()` can still be called, see [below](#releasing-a-broken-object). `release ()` then neither expects the
  invariant nor promises it, and nobody learns anything from its return. If the invariants hold at its end, the object
  is whole again.
- A `finally` or `release ()` runs on all four, and can itself end with an error. That error takes the place of whatever
  was on its way, also when a task is stopped: the task then ends with an error, as in [threads.md](threads.md).
- Whoever changes the prover, or leaves out a check because of a proof, has to look at all four.

This is written down since it went wrong three times while errors became something to catch:

- A function was proved to have no errors, so the compiler left out what marks its object as broken. But an object that an
  *earlier* error had broken could still stop it.
- The same happened again through `release ()`, which also runs on a broken object.
- `never errors` was accepted for a function that catches errors, although an exception went past that `catch` and left the
  object with an invariant that did not hold.

What the prover knows already:

| Way out | Today | Missing |
|---|---|---|
| Exception | invariants and `ensures (throws X)` are proved or checked at each place where one can leave, and a `catch` knows them | nothing |
| Error | a `catch` knows nothing about what the block can have changed | nothing. An error can come from anywhere |
| `finally` | has to be right after any part of the block | what it did is forgotten afterwards |
| Broken objects | `never errors` counts them, see the first part below | nothing |

## 1. `never errors` counts broken objects

**Built**, but for the sources that come with threads. "Today" is the time before.

```
@singleton
class Part
{
    int64 a
    int64 b

    invariant this.a <= this.b

    void spoil (const int64 divisor)
    {
        this.a = 100
        this.b = 100 + 100 / divisor    // an error here leaves the object broken
    }

    void touch ()
    {
        this.a = 1
        this.b = 2
    }

    static Part& getInstance ()
    {
        return Part (a: 0, b: 0)
    }
}

class Main
{
    static void refresh ()
        never errors                    // accepted today, although it can stop with an error
    {
        Part.getInstance ().touch ()
    }
}
```

If somebody caught the error of `spoil` before, `refresh` stops with an error. The guide says that this can happen. But a
promise with a footnote is not worth much, and here the compiler can know better.

**Proposed: a call on an object that can be broken is a possible error**, like a division that can be by zero.

### When an object can be broken

**A function that is called can expect the objects to be whole that it needs whole.** That is a fact which the compiler
infers: its own object, and the classes whose functions it calls, also through other functions. So `touch` still never
errors. If it gets a broken object, that is the mistake of whoever calls it, as with a `requires`. At run time it is
checked where it is today, when a function of the object is called.

- **Each function of an object needs it whole**, also one that only returns a field. Only `release ()` and `isReleased ()`
  of a `Releasable` do not.
- Reading a field from outside, such as `part.a`, needs nothing whole. So a broken object can still be looked at, for a
  message.
- The fact goes into what other modules know about a function, like the others.

Two facts decide about the caller:

1. **Whether a class can be broken at all.** It can if it has an invariant, and one of its functions that change what
   the invariant reads can have an error, allocates memory or waits. It also can if such a function needs another object
   whole that can be broken: with a broken argument it stops in the middle of its change, although it has no error by
   itself. That includes `release ()`: it can be called on a broken object, but it can also break one. A class for which
   this is never so stays whole whatever happens, and many small classes are like that.
2. **Whether the function can meet such an object.** An error that nobody has caught ends the function anyway. A block
   that catches errors can change nothing outside of it but singletons. So a broken object can only come from a
   singleton that the function uses, also through other functions, or from whoever called it.

**So a call is a possible error if it needs an object of a class that can be broken to be whole, and a singleton that the
function uses is of this class or can contain an object of it.** This looks only at types:

- **The singleton itself** is easy. Nobody has a copy of it, no field or array has one, and nothing inherits from its
  class. So each call on it goes to this one object.
- **What it contains** can be copied, or handed to a function as an argument. A copy of a broken object is broken too,
  and has the same type, so it needs no rule of its own. This says no too often in one case: for a new object of such a
  class, in a function that also uses the singleton. That is an annoyance, and no wrong proof.
- **It can also be handed on.** So whether a function can hand out a broken object is one more fact about it. It can if
  what it hands out can contain an object of a class that can be broken, and it uses such a singleton or calls a
  function that hands out one. What it hands out is its result, all that it can change, and the exceptions that it
  throws. For whoever calls it, all of that can be broken. The fact goes to other modules with the rest.

More details:

- A class counts together with those that inherit from it, and an interface with all classes that have it. For a function
  that others can replace, what is written counts, as everywhere. So it can need all that its parameters contain whole.
- **What such a function hands out can be broken.** Another module can replace it with one that uses a singleton of its
  own. So it always can hand out a broken object, if there is a class for it in its result, in what it can change or in
  its exceptions. That goes for interfaces, and for what a compiled library calls back.
- Both facts depend on `never errors`, and `never errors` on them. The compiler starts with no errors and goes on until
  nothing is new, as it does for errors today.
- **A `finally` and a `release ()` can meet each object that the block before can have changed**, if that block can have
  an error or wait. No singleton is needed for that: a local `part.spoil (0)` breaks it, and `part.touch ()` in the
  `finally` is then an error too. So it counts as one there.
- **A contract that is proved still runs if it calls a function of an object that can be broken.** The prover knows what the
  function answers, and not that it stops. It is built already, since a program would do something else with proofs.
- In `release ()` and `isReleased ()` the object itself can be broken. So neither ever says that it needs its own object
  whole, and a call there that needs `this` whole, also through other functions, is a possible error, if the class can
  be broken. For a call of `isReleased ()`, the rules are [below](#releasing-a-broken-object).
- With threads there are more sources: an object that was lent to a task which was stopped or had an error, what is in a
  `SharedContext`, and what comes out of a queue or a task. Also, a `finally` can then run since the task was stopped in the
  middle of a change, which is no error. So there each object counts that the block can have changed, if it can wait.
  Whoever gets an object from one of these can hand it out broken, as from a singleton. They are added with the steps
  that bring them.
- **Who gets a lock checks first that the object is whole**, before `when` and before anything relies on the invariants.
  That goes for readers and for writers. If it is broken, that is an error at the `synchronized` block, and a possible one for `never
  errors`.

### Releasing a broken object

**Built:** `isReleased ()` of a `Releasable` can be called on a broken object, as `release ()` can. These are the rules:

- That the object is broken is no error when `isReleased ()` starts, and nothing checks the invariants before the call,
  neither in the prover nor at run time.
- Its body cannot rely on the invariants, in no class.
- The object is as broken afterwards as before.
- Errors from its body and its contracts still count, for `never errors` too, and can take the place of the first error.
  One comes if it calls another function of the object, since that one needs it whole.

- Its contract can only use the fields of the object. Another function there would rely on the invariants in the middle of
  a change, where nothing checks them.
- If it is inherited from a class that does not know all invariants of the object, and calls other functions of it, the
  invariants are checked before a call of it in the middle of a change. So that is as it was.

Before, only `release ()` could. But the interface has `ensures this.isReleased ()`, which is checked at its end. So after an
error in the middle of a change, the object was released, and then this check was an error of its own. That one took the
place of the first, and whoever caught it read `an error has left this object in the middle of a change` in place of
what went wrong.

### What to do about it

The message names the class and the function that can break it:

```
error: 'Main.refresh' could stop with an error: an earlier error in 'Part.spoil' can have left a 'Part' broken
```

- **Make the function safe that breaks it.** With `requires divisor > 0`, `spoil` has no error any more, and the invariant
  is proved at its end. With the division before the first change nothing would be left half changed either, but that does
  not count at first, since the compiler does not look at the order.
- **Catch it.** This never errors, today as well:

```
static const bool tryRefresh ()
    never errors
{
    try
    {
        Part.getInstance ().touch ()
        return true
    }
    catch (const Error)
    {
    }
    return false
}
```

### What stays

- **Memory that is used up is still not counted.** Nearly every function allocates, so nearly none could promise anything.
  `never allocates` is the limit for that. But it counts as something that can break a class, since the error can be
  caught and the program goes on.
- **What follows from it within the same call is not counted either.** If memory is used up in the middle of a change, a
  `finally` of the same function can meet the broken object, and its error takes the place of the first one. So the
  exact promise is: *a call of this function has no error, unless memory is used up during the call.* If it is, another
  kind of error can come out in the end, also past a `catch (const OutOfMemoryError)`. So whoever has to go on in any
  case catches `Error`. A caller with `never errors` promises no more than that either.
- **A stack that is too deep** ends the program, and cannot be caught.
- **The compiler does not trust `never errors` more than now.** It leaves out what marks an object as broken only if the
  function also allocates nothing, needs no other object to be whole, and does not wait, since a task can be stopped
  there in the middle of a change. All three are needed, next to the proof. Its caller can have made the mistake, and
  that is only found inside.
- Counting broken objects changes nothing in what a program does. Only more programs are rejected, and only with `never
  errors`. What is built for `isReleased ()` is a change: that call has no error of its own any more, so the first one
  arrives, unless something else goes wrong while releasing.

## 2. What holds after an exception

```
class NoMoneyException : Exception
{
    const int64 missing
}

class Account
{
    int64 balance

    invariant this.balance >= 0

    void take (const int64 amount)
        requires amount > 0
        throws only NoMoneyException
        ensures this.balance == old (this.balance) - amount
        ensures (throws NoMoneyException) this.balance == old (this.balance)
    {
        if (this.balance < amount)
        {
            throw NoMoneyException (message: "not enough money", missing: amount - this.balance)
        }
        this.balance -= amount
    }
}
```

An `ensures` is only about a normal return. Before, whoever catches `NoMoneyException` knows nothing about the balance,
not even in this simple function, and a person who reads the contract does not know it either.

**Built: `ensures (throws X) condition` holds when the exception `X` leaves the function.**

| Written | Holds after |
|---|---|
| `ensures condition` | a normal return, as today |
| `ensures (throws NoMoneyException) condition` | this exception |
| `ensures (throws NoMoneyException, ClosedException) condition` | either of them |
| `ensures (throws) condition` | every exception, also one that is added later |

**A class stands for all that inherit from it**, as in a `catch` and in `throws only`. So `ensures (throws
BankException)` holds for a `NoMoneyException` too, and `ensures (throws)` is the same as `ensures (throws Exception)`.
If several fit, all of them hold.

The last one is for the promise that matters most, that a function does all or nothing:

```
static void transfer (Account payer, Account receiver, const int64 amount)
    requires amount > 0
    throws only NoMoneyException, ClosedException
    ensures (throws) payer.balance == old (payer.balance) and receiver.balance == old (receiver.balance)
{
    payer.take (amount)
    receiver.put (amount)           // throws ClosedException: the payer has lost the money
}
```

The compiler says that this is not proved, and points at the second call. So it is checked at run time, and with `never
errors` the program is rejected. A failed check is an error, and does not bring the money back. This is a mistake that
people overlook easily, since each line is right by itself.

### Rules

- **It is about the moment when the exception leaves**, after each `finally` and `release ()`. So a `finally` can restore what
  it promises.
- **Every place counts where the exception can leave**: each `throw`, and each call that passes one on.
- **What is not proved is checked at run time**, as for `ensures`. If it does not hold, that is an error, and the error
  takes the place of the exception. So it is also a possible error for `never errors`.
- **It is checked where the function ends**, outside of all its `try` blocks and after its invariants. So no `catch` in the
  function can take this error, and one around the call can.
- **For each exception that leaves, all promises count whose class can fit.** If a call can throw any `BankException`,
  and only a `NoMoneyException` has a promise, that promise is still proved or checked there. At run time, the class
  that the exception really has decides which of them are checked. Those that a `catch` before has taken do not count.
- `old (x)` works as in `ensures`. It is computed when the function starts, whatever happens later. So an error in it,
  as in `old (1 / x)`, is a possible error of each call, also if no exception comes. `result` cannot be used, since
  there is none.
- The exception itself has no name there. That can follow if an example needs it.
- **It is a mistake if neither an exception with a name nor one that inherits from it can leave the function**, as for a
  `catch` of something that nobody throws. That is so where it is written, and only for a function with a body. It is no
  mistake for an instance of a template, or for a class that gets it from its interface. A function without a body, or
  one that others can replace, can name what its `throws only` allows, or any exception if it has none. That is so too
  if it has a body, since what is written counts for it.
- **`ensures (throws)`, or `ensures (throws Exception)`, is never a mistake**, also if nothing is thrown now. It is a
  promise for later, and most useful in an interface.
- **A function that replaces another one keeps it**, for all exceptions that it can throw and that inherit from the one
  in the promise, as it keeps `ensures`.
- **It says nothing about errors.** After one, only a block that catches errors goes on, and it has changed nothing outside
  but singletons.
- It is a part of the contract, so other modules see it, and it cannot speak of what they cannot see.
- With threads, it is also known when `get ()` throws the exception of a task, with the same limits as an `ensures` after a
  normal end: nothing that depends on the task itself, such as `Memory.used ()`, is known to whoever calls `get ()`.

### What a `catch` knows

Before, the prover forgot all that the block can have changed before an exception. **Built:** it looks at each place
in the block where the exception can come from. There it forgets only what this one call can have changed, and adds what
the called function ensures for the exception. A `catch` then knows what holds for all of these places.

**Which promises count for a call** depends on what it can throw that gets to this `catch`. That is a list of entries, as in
[exceptions.md](exceptions.md), without those that a `catch` before it takes:

- For an entry with an exact class, all promises for this class and for those that it inherits from.
- For an open entry, such as "any `BankException`", only the promises for `BankException` and for those that it inherits
  from. What is promised for a `NoMoneyException` does not count, also if no other class exists yet. Another module can
  have one.
- If the `catch` is for a narrower class than the entry, the entry is as narrow as the `catch`. So a
  `catch (const NoMoneyException exception)` gets both promises.
- If several entries fit, only what holds for each of them.

```
try
{
    mine.take (7)
}
catch (const NoMoneyException exception)
{
    check (mine.balance == 5)           // proved, if it was 5 before
}
```

- What a `finally` on the way changes is forgotten, as today.
- If the prover does not understand something in the block, it does all as today.
- For a `catch` of errors nothing changes.
- The promises of the function itself use the same: a function that only passes an exception on can promise what the called
  one does.
- If there are more than 20 places for one `catch`, it does all as before, since that only costs time.

## Left out

- **Something that holds after an error.** `ensures (errors)` would have to hold at every place, between any two lines.
  That is what `never errors`, invariants and the rule for blocks that catch errors are for.
- **Changes that are taken back by themselves.** It would need a copy of all that a function changes. Whoever wants it
  makes the copy, and `ensures (throws)` proves that it was right.
- **Knowing what a `finally` did.** It would prove more, and is no hole. Until then, a promise that only a `finally` keeps
  is checked at run time. It can follow when an example needs it.

## Tests

- `prove/`: programs where the promise is wrong on just one way out, which must not be proved: an exception from the second
  of two calls, one from inside a loop, and one after a `finally` that changes something.
- `wrong/`: `never errors` with a singleton that can be broken, directly, in a field, through another function, through an
  interface, for a copy, and with a `release ()` that breaks it.
- `run/`: the same checks with and without proofs, and an `ensures (throws)` that does not hold.
- Random programs that throw, catch and break objects. Each `never errors` that the compiler accepts is watched while they
  run.

## Steps

Each one is a pull request of its own:

0. `isReleased ()` for a broken object. Done
1. `never errors` counts broken objects. Done, but for threads
2. `ensures (throws X)`, checked and proved where it is written. Done
3. What a `catch` knows. Done

Then the threads.

## To decide

1. **`never errors` counts broken objects, but not memory that is used up.** Recommended. The other way is to leave the
   footnote in the guide.
2. **The form `ensures (throws X)`.** Recommended, since it is close to `ensures` and reads aloud. The others were
   `ensures condition if throws X`, where the important word comes last, and a new word such as `restores`.
3. **`ensures (throws)` for all exceptions.** Recommended, since a list would miss an exception that is added later.
