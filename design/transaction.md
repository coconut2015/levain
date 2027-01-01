# All or nothing

**Status: decided, and built.** It replaces an earlier design, in which the block changed objects from outside and put
copies back after a failure. It comes before the steps of [threads.md](threads.md).

## The idea

Some steps consist of many pieces: files are opened, texts are read, objects are built. If one of them fails, all of it should be
gone. If everything works, a few results stay.

```
const Config newConfig
const String[] newNames

transaction (loading)
{
    const Config config = Config.read (path)
    const String[] names = Names.read (path)
    this.names.reserve (this.names.length + names.length)
}
complete
{
    newConfig = promote (config)
    newNames = promote (names)
}

if (loading.isSuccessful ())
{
    this.config = newConfig
    this.names.appendAll (newNames)
}
else
{
    print ("not loaded")
}
```

- **The first part does the work, in memory of its own**, as in an `@context` block. Everything from outside is read-only.
- **`complete` says what stays.** It runs if the first part has worked, and only sets variables.
- **If anything fails, in either part, none of these variables is set.** All that was made is released and freed.
- **`transaction (loading)` declares `loading`**, a `const Transaction` that says whether it worked, and why not. The program goes on after the block in both cases.

**Nothing has to be undone**, since nothing outside has changed. What is done with the results afterwards is ordinary code. It can be
written so that little is left that could fail: here the config is in the right memory already, and the array has its room.

## What became of it

`Transaction` is a class of the module `system`. Only a `transaction` block can make one. It declares the variable too:

| | |
|---|---|
| `isSuccessful ()` | All has worked, also each `promote` and each `release ()` |
| `getException ()` | The exception that was the reason, or `null`. Its type is `Exception?` |
| `getError ()` | The error that was the reason, or `null`: a mistake in the program, or no memory. Its type is `Error?` |

```
if (loading.getException () != null)
{
    print ("not loaded:", loading.getException ().getName (), loading.getException ().getMessage ())
}
else if (loading.getError () != null)
{
    loading.getError ().printTrace ()
}
```

- After a success both are `null`, and after a failure exactly one is not. The prover knows that.
- **The test counts for the field itself**, since nobody can change it. Today it only counts for variables, so this is new, and only for these two fields.
- **The whole object is kept, with its real class.** An exception has only numbers and fixed texts, so it needs no memory of the block. An error keeps its texts
  itself, also today. So nothing here can fail.
- **It is the only place that keeps an exception or an error.** The `Transaction` owns it, and it lives as long as that. They still have no other name: the fields can be
  read and given to functions as a `const` argument, and not be stored, returned or thrown again.
- `getName ()` tells which class it was ([exceptions.md](exceptions.md)). The own fields of a class, such as how much money is missing, are only in a
  `catch` for that class. So who needs them catches that exception in the first part.
- **A variable of `complete` that had no value can only be used where `isSuccessful ()` is known**: in the `if`, or after an `if (not loading.isSuccessful ())` that
  leaves the function or the round of a loop. The type checker decides that by the form of the code, as for `null`.
- **Who does not care whether it worked does nothing with it.** That is no mistake, also not as a variable that nobody uses. The failure is then dropped, and nothing
  is printed.
- It is always `const`, belongs to one block, and is never copied. Its name is known after the block, up to the end of the block around that.
- **Nobody declares it apart from its block.** At first it was `const Transaction loading`, and then `transaction (loading)`. That gave a `const` variable a value without the `&` that
  marks a change everywhere else, and needed a line that says nothing.

**Each `transaction` has one.** So whoever reads the block sees that it can fail, and where the answer is. Who wants the caller to know throws an
exception of its own:

```
if (not loading.isSuccessful ())
{
    throw NotLoadedException (message: "the configuration could not be read")
}
```

**A task that is stopped** ([threads.md](threads.md)) is neither a success nor a failure, and goes on through each `transaction`:

- No variable is set, and the `Transaction` neither. So what runs on that way, such as a `finally` around the block, cannot use them.
- An error on that way ends the task, and is not caught by a `transaction` or a `catch` around it ([threads.md](threads.md), "Stopping").

## The first part

**What comes from outside is read-only**: variables, parameters, `this` and singletons, also in the functions that the block calls. The compiler
knows what a function changes, so it finds that too. Who wants to change an object makes a `copy` in the block.

- **`reserve` is allowed for an array from outside**, right in the block and not in a function that it calls, since its elements and its length stay the same. Only the spare room grows, and stays if the
  transaction fails. For all else it is a change as before: `capacity` can be another number, the function needs memory in the context
  of the array, and no other name may refer to an element.
- Nothing from outside can be released or handed over.
- **The rule also holds for each `release ()` that nobody wrote**, at the end of the block or after a failure. An object whose `release ()` changes a
  singleton, or something that it refers to outside, cannot be made in the block. For a function that others can replace, all that its
  parameters allow counts, as always.
- **`print` is allowed**, and what it wrote stays. A singleton that is used for the first time is made, and stays too. Making one cannot change
  another one, which is a rule already.
- **`return`, and a `break` or `continue` that leaves the block, are mistakes.** They would be neither a success nor a failure. `throw` gives up.

## `complete`

Each line sets one variable from outside of the block, and nothing else. On the right is only a name from the first part:

- `variable = promote (name)` for what is in the memory of the block. It is copied to where the variable is.
- `variable = name` for a number, a `bool`, a `char` or an `enum`.

Calculations belong to the first part. So nothing in `complete` can fail but getting memory. The
values are made in the order of the lines, and an error has the line of its `promote`.

**What can be set** is a local variable of the same function. A parameter, a field, the element of a loop or of an array, and a singleton cannot. So
`this.config = promote (config)` is a mistake, and is written after the block. The usual rules for an assignment stay: a variable with a value
must not be `const`, and nobody may still refer to what it has.

**In an outer transaction**, the variable has to be declared in the first part of that one, as the `Transaction` of the inner one is anyway. Otherwise it would be set although the outer one can still fail.

**It works in two steps**, so that it is all or nothing without undoing anything:

1. All values are made, and none is set. This can fail, if there is no memory. Then it is a failure of the transaction, and the values that are done
   already are freed.
2. All variables are set. That only moves the values, so it cannot fail.

Each variable can be set once.

**A `Releasable` is handed over**, since it cannot be copied. `file = promote (opened)` is the only place where `promote` takes one:

- `opened` is a variable of the first part that has to release the object, and can be handed over once.
- `file` has no value before, so nothing has to be released for it.
- What the object has in the memory of the block, such as its name, is copied, for its real class. It cannot have a field with `&`, as for each
  `promote`, since what that refers to would be gone.
- **`opened` stays the owner until all values are made.** Up to then, the copies are only memory: if anything fails, they are freed and never
  released, and `opened` is released as always. Then each copy gets the duty to release, which cannot fail. If a `release ()` in the block
  fails after that, the copies are released in place of the originals. Nobody can tell the difference, since nothing refers to those any more.
- **Nothing else may still refer to `opened`** when `complete` begins. A `release ()` at the end of the block counts as a use. So if another object of
  the block has a field `File& file` for it and is released at the end, handing `opened` over is a mistake: that `release ()` could release the file
  after its copy was made.

## Variables without a value

`const Config newConfig` without a `=` is new. Only a `complete` can set such a variable.

- **It can only be used where it has a value for certain**, on each way there: where
  `isSuccessful ()` is known. After an `if`, a `switch` or a `try`, that is what all ways that
  come there have in common, and what a `finally` adds.
- **It can only be set where it has none for certain.** So a transaction in a loop cannot set one that is declared outside of the loop, since
  the second round would set it again. In the loop, it is declared there.
- **A `Transaction` has a value wherever its name is known**, after a success and after a failure. A `finally` around the block cannot name it, so nobody can ask for it after
  something before the block has failed, or the task was stopped. Only in its own block it has none yet.
- In C++ it is empty memory. The object begins when it is set, and only then it is freed and released at the end.

A variable that has a value already can be set too. After a failure it still has the one from right before `complete`. For an array that is the
same one, but a `reserve` in the first part can have given it more room.

## Order

1. The first part runs. Its inner blocks end as always, with their `finally` and `release ()`.
2. The values of `complete` are made.
3. What the first part has declared is released, but for what is handed over.
4. The variables are set, and the `Transaction` says that it worked.
5. The memory of the block is released.

After a failure, the `Transaction` gets the last one, when all is released and before the memory is released.

If a value in step 2 cannot be made, all is released in the usual order, the last one declared first.

If a `release ()` in step 3 fails, the transaction has failed and no variable is set. The rest is still released in the usual order, and after that what was to be
handed over, also the last one declared first. Nothing refers to those any more, so they can wait. Each object is released once, and the `Transaction` gets the last error.

**A task can only stop in step 1.** Later nothing waits but a `release ()`, and that is never interrupted ([threads.md](threads.md), "Stopping"). So who is asked to stop in step 2 or 3 ends the
transaction as usual, and stops at the next place where it waits. After a stop in step 1, all that is open is released as after a failure.

**After step 4 the transaction is done, and stays done.** If something fails after it, the variables keep their new values.

## Catching errors

A `transaction` catches exceptions and errors. The block of a `try` that catches errors cannot change variables from outside, since an error
could stop it halfway. The `catch` itself can. In a `transaction` that cannot happen, since `complete` sets all of them or none:

```
int64 total = 0
for (const String line in lines)
{
    transaction (adding)
    {
        const Order order = Order.parse (line)
        const int64 sum = total + order.total ()
    }
    complete
    {
        total = sum
    }
    if (not adding.isSuccessful ())
    {
        print ("order left out:", line)
    }
}
```

**What a function with a `transaction` returns depends on more than its arguments**, since how much memory is left can decide about the result. So two equal
calls need not give the same, as for each function that catches errors (`Facts::looksAround`).

**`never throws` and `never errors`** count what fails outside of the block, and for `never errors`
also what can fail in it while the task is stopped, in the block or in what it calls.

**A `transaction` in a `try` that catches errors** can set variables from outside of that `try`. If something fails after it in the `try`, they are set already. So in the `catch`,
the prover forgets each variable that a `complete` in the `try` can set.

**A `finally` also runs after a success**, so there each such variable is always forgotten. So is what a `catch`
or a `release ()` on the way there can have changed, as before. The prover now relies on a block that catches errors changing nothing, so this rule in `CLAUDE.md` and [syntax.md](syntax.md) changes when it is built. [exceptions.md](exceptions.md) has it already.

## What the compiler needs

- **Prover:** after a success, each variable has the value of its name in the first part. After a failure, all is as before, but for the capacity of what was
  reserved. Both ways go on after
  the block, and `isSuccessful ()` tells them apart, as do `getException ()` and `getError ()`. A `catch` and a `finally` as said above. After a `reserve`, the
  length is known as before, and the capacity is not: after a success, after a failure, in a `catch` and in a `finally`. The elements are only known
  after a success for now, since a `reserve` counts as a change of them.
- **Type checker:** the forms above, and for each variable without a value whether it has one, has none, or both can be.
- **Facts:** `looksAround` for a `transaction`, also for all callers and if the function is `never errors`. What the block changes, and whether a function releases something that it was given. `reserve` stays a change there, since the
  reference checker needs it. Only the check of the first part leaves it out, for calls that are right in the block.
- **C++:** the `@context` block that exists, with the two steps before its end.

## Left out

- **Changing objects from outside in the block, and undoing it.** It needs a copy of everything that could change, or something for each kind of change that
  takes it back. The earlier design did the first. Its rules were long: what can be put back, who still refers to it, and what is released.
- **Reserving memory in a context.** Memory is only reserved for arrays, which know how many places they need. For the rest, `promote` tries it.
- **A `transaction` without a `Transaction`**, which would pass the failure on. One form is enough, and with it everybody sees that the block can fail.
- **More than setting variables in `complete`.** It would need undoing again.
- **Setting a variable that has a `Releasable`.** The old one would have to be released, which can fail.

## Tests

- `run/`: a `Transaction` that nobody asks, a failure in the first part, in each `promote`, and in a `release ()`. Files that are released, and one that is handed over. One transaction in another one.
- `wrong/`: each rule above, also with a change in a called function, by a `release ()`, and past an outer transaction. A name for an
  element that is used after a `reserve`, and handing over a file that another object still releases.
  Using a variable without asking, using `getException ()` or `getError ()` without a test, and storing one.
- `prove/`: what is known after the block and in a `catch`. What must not be proved: the old value in a `catch`
  around the transaction, the old value in a `finally`, the old capacity after `reserve`, also after a
  failure, and that two equal calls with a `transaction` give the same.
- The sanitizer, since values move from one memory to another.

## Steps

1. `getName ()` for `Exception` and `Error`
2. Variables without a value, `Transaction`, and the block with `complete`
3. Handing over a `Releasable`
