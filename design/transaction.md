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

- **`reserve` is allowed for an array from outside**, since its elements and its length stay the same. Only the spare room grows, and stays if the
  transaction fails. For all else it is a change as before: `capacity` can be another number, the function needs memory in the context
  of the array, and no other name may refer to an element.
- Nothing from outside can be closed or handed over.
- **The rule also holds for each `close ()` that nobody wrote**, at the end of the block or after a failure. An object whose `close ()` changes a
  singleton, or something that it refers to outside, cannot be made in the block. For a function that others can replace, all that its
  parameters allow counts, as always.
- **`print` is allowed**, and what it wrote stays. A singleton that is used for the first time is made, and stays too. Making one cannot change
  another one, which is a rule already.
- **`return`, and a `break` or `continue` that leaves the block, are mistakes.** They would be neither a success nor a failure. `throw` gives up.

## `success`

Each line sets one variable from outside of the block, and nothing else. On the right is only a name from the first part:

- `variable = promote (name)` for what is in the memory of the block. It is copied to where the variable is.
- `variable = name` for a number, a `bool`, a `char` or an `enum`.

Calculations belong to the first part. So nothing in `success` can fail but getting memory. The
values are made in the order of the lines, and an error has the line of its `promote`.

**What can be set** is a local variable of the same function. A parameter, a field, the element of a loop or of an array, and a singleton cannot. So
`this.config = promote (config)` is a mistake, and is written after the block. The usual rules for an assignment stay: a variable with a value
must not be `const`, and nobody may still refer to what it has.

**In an outer transaction**, the variable has to be declared in the first part of that one. Otherwise it would be set although the outer one can still fail.

**It works in two steps**, so that it is all or nothing without undoing anything:

1. All values are made, and none is set. This can fail, if there is no memory. Then it is a failure of the transaction, and the values that are done
   already are freed.
2. All variables are set. That only moves the values, so it cannot fail.

Each variable can be set once.

**A `Closeable` is handed over**, since it cannot be copied. `file = promote (opened)` is the only place where `promote` takes one:

- `opened` is a variable of the first part that has to close the object, and can be handed over once.
- `file` has no value before, so nothing has to be closed for it.
- What the object has in the memory of the block, such as its name, is copied, for its real class. It cannot have a field with `&`, as for each
  `promote`, since what that refers to would be gone.
- **`opened` stays the owner until all variables are set.** Up to then, the copies are only memory: if anything fails, they are freed and never
  closed, and `opened` is closed as always. Setting the variables changes the owner, which cannot fail.
- **Nothing else may still refer to `opened`** when `success` begins. A `close ()` at the end of the block counts as a use. So if another object of
  the block has a field `File& file` for it and is closed at the end, handing `opened` over is a mistake: that `close ()` could close the file
  after its copy was made.

## Variables without a value

`const Config newConfig` without a `=` is new. Only a `success` can set such a variable.

- **It can only be used where it has a value for certain**, on each way there. So in a `catch` around the transaction, using it is a mistake.
- **It can only be set where it has none for certain.** So a transaction in a loop cannot set one that is declared outside of the loop, since
  the second round would set it again. In the loop, it is declared there.
- In C++ it is empty memory. The object begins when it is set, and only then it is freed and closed at the end.

A variable that has a value already can be set too. After a failure it still has the old one.

## Order

1. The first part runs. Its inner blocks end as always, with their `finally` and `close ()`.
2. The values of `success` are made.
3. What the first part has declared is closed, but for what is handed over.
4. The variables are set.
5. The memory of the block is released.

If a value in step 2 cannot be made, all is closed in the usual order, the last one declared first.

If a `close ()` in step 3 fails, the transaction has failed and no variable is set. The rest is still closed in the usual order, and after that what was to be
handed over, also the last one declared first. Nothing refers to those any more, so they can wait. Each object is closed once, and the last error goes on, as today.

**After step 4 the transaction is done, and stays done.** If something fails after it, the variables keep their new values.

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

**So a `catch` finds the old or the new value.** If more follows the transaction in the same `try`, that can fail as well, when `total` is set already. The prover
forgets each variable that a `success` in the `try` can set. It keeps the old value in the `catch` only if the transaction is all that is in the `try`.

**A `finally` also runs after a success**, so there each such variable is always forgotten, unless the new value is the old one. Today the prover relies on the block changing nothing, so this rule in `CLAUDE.md` and [syntax.md](syntax.md) changes when it is built.

## What the compiler needs

- **Prover:** after the block, each variable has the value of its name in the first part. A `catch` and a `finally` as said above. After a `reserve`, the
  length and the elements are known as before, and the capacity is not.
- **Type checker:** the forms above, and for each variable without a value whether it has one, has none, or both can be.
- **Facts:** what the block changes, and whether a function closes something that it was given. `reserve` stays a change there, also through calls, since the
  reference checker needs it. A fact of its own says that a function only reserves, and only the check of the first part looks at it.
- **C++:** the `@context` block that exists, with the two steps before its end.

## Left out

- **Changing objects from outside in the block, and undoing it.** It needs a copy of everything that could change, or something for each kind of change that
  takes it back. The earlier design did the first. Its rules were long: what can be put back, who still refers to it, and what is closed.
- **Reserving memory in a context.** Memory is only reserved for arrays, which know how many places they need. For the rest, `promote` tries it.
- **More than setting variables in `success`.** It would need undoing again.
- **Setting a variable that has a `Closeable`.** The old one would have to be closed, which can fail.

## Tests

- `run/`: a failure in the first part, in each `promote`, and in a `close ()`. Files that are closed, and one that is handed over. One transaction in another one.
- `wrong/`: each rule above, also with a change in a called function, by a `close ()`, and past an outer transaction. A name for an
  element that is used after a called function reserved, and handing over a file that another object still closes.
- `prove/`: what is known after the block and in a `catch`. What must not be proved: the old value in a `catch`
  if something follows the transaction, the old value in a `finally`, and the old capacity after `reserve`.
- The sanitizer, since values move from one memory to another.

## Steps

1. Variables without a value, and the block with `success`
2. Handing over a `Closeable`
