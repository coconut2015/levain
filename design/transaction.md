# All or nothing

**Status: proposed.** Nothing here is built. It replaces an earlier design, in which the block changed objects from outside and put
copies back after a failure. It comes before the steps of [threads.md](threads.md).

## The idea

Some steps consist of many pieces: files are opened, texts are read, objects are built. If one of them fails, all of it should be
gone. If everything works, a few results stay.

```
const Config newConfig
const String[] newNames

transaction
{
    const Config config = Config.read (path)
    const String[] names = Names.read (path)
    this.names.reserve (this.names.length + names.length)
}
success
{
    newConfig = promote (config)
    newNames = promote (names)
}

this.config = newConfig
this.names.appendAll (newNames)
```

- **The first part does the work, in memory of its own**, as in an `@context` block. Everything from outside is read-only.
- **`success` says what stays.** It runs if the first part has worked, and only sets variables.
- **If anything fails, in either part, no variable is set.** All that was made is closed and freed, and the exception or the error goes on.

**Nothing has to be undone**, since nothing outside has changed. What is done with the results afterwards is ordinary code. It can be
written so that little is left that could fail: here the config is in the right memory already, and the array has its room.

## The first part

**What comes from outside is read-only**: variables, parameters, `this` and singletons, also in the functions that the block calls. The compiler
knows what a function changes, so it finds that too. Who wants to change an object makes a `copy` in the block.

- **`reserve` counts as reading**, if nothing else changes. The elements and the length stay the same, and only the spare room grows. If the
  transaction fails, the array keeps the room. For names that refer to an element it is a change as before, since the array can move.
- Nothing from outside can be closed or handed over.
- **`print` is allowed**, and what it wrote stays. A singleton that is used for the first time is made, and stays too.
- **`return`, and a `break` or `continue` that leaves the block, are mistakes.** They would be neither a success nor a failure. `throw` gives up.

## `success`

Each line sets one variable from outside of the block, and nothing else:

- `variable = promote (value)` for what is in the memory of the block. It is copied to where the variable is.
- `variable = value` for a number, a `bool`, a `char` or an `enum`.

It sees the variables of the first part. No fields, no elements and no calls that change something: `this.config = promote (config)` is a mistake, and is
written after the block.

**It works in two steps**, so that it is all or nothing without undoing anything:

1. All values are made, and none is set. This can fail, if there is no memory. Then it is a failure of the transaction, and the values that are done
   already are freed.
2. All variables are set. That only moves the values, so it cannot fail.

Each variable can be set once. A value never sees what another line sets.

**A `Closeable` is handed over**, since it cannot be copied. After `file = promote (opened)`, the variable has the open file, and has to close it. What the object
has in the memory of the block, such as its name, is copied.

## Variables without a value

`const Config newConfig` without a `=` is new. Only a `success` can set such a variable, and it can only be used where that has happened for
certain. So in a `catch` around the transaction, using it is a mistake.

A variable that has a value already can be set too. After a failure it still has the old one.

## Order

1. The first part runs. Its `finally` blocks run where they are, as always.
2. The values of `success` are made.
3. What the first part has declared is closed, but for what is handed over.
4. The variables are set.
5. The memory of the block is released.

If a `close ()` in step 3 fails, the transaction has failed, and no variable is set. A file that was to be handed over is then closed as well.

## Catching errors

A block that catches errors cannot change variables from outside, since an error could stop it halfway. **A `success` can set them there**, since it sets
all of them or none:

```
int64 total = 0
try
{
    transaction
    {
        const Order order = Order.parse (line)
        const int64 sum = order.total ()
    }
    success
    {
        total = sum
    }
}
catch (const Error error)
{
    print ("order left out:", error.message)
}
```

## What the compiler needs

- **Prover:** little. After the block, each variable has the value of its line. After a failure, all is as before.
- **Type checker:** the forms above, and which variables have a value where.
- **Facts:** what the block changes, as for all code, and whether a function closes something that it was given.
- **C++:** the `@context` block that exists, with the two steps before its end.

## Left out

- **Changing objects from outside in the block, and undoing it.** It needs a copy of everything that could change, or something for each kind of change that
  takes it back. The earlier design did the first. Its rules were long: what can be put back, who still refers to it, and what is closed.
- **Reserving memory in a context.** Memory is only reserved for arrays, which know how many places they need. For the rest, `promote` tries it.
- **More than setting variables in `success`.** It would need undoing again.

## Tests

- `run/`: a failure in the first part, in each `promote`, and in a `close ()`. Files that are closed, and one that is handed over. One transaction in another one.
- `wrong/`: each rule above, also with a change in a called function.
- `prove/`: what is known after the block and in a `catch`, and what must not be proved there.
- The sanitizer, since values move from one memory to another.

## Steps

1. Variables without a value, and the block with `success`
2. Handing over a `Closeable`
