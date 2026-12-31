# All or nothing

**Status: built**, but for tasks. The examples use the syntax of [syntax.md](syntax.md). It comes before the
steps of [threads.md](threads.md).

## The problem

```
payer.take (amount)
receiver.put (amount)               // throws: the payer has lost the money
```

If a block fails, the language already cleans up what belongs to it: its memory is freed, and what it opened is closed.
But **what it has changed outside stays changed**. `ensures (throws)` finds such a mistake
([ways-out.md](ways-out.md)), and does not repair it.

By hand, it takes two copies of each object today:

```
Account payerCopy = copy (payer)
Account receiverCopy = copy (receiver)
payerCopy.take (amount)
receiverCopy.put (amount)
payer = copy (payerCopy)
receiver = copy (receiverCopy)      // if memory is used up here, the payer has lost the money
```

It is long, the last line can still go wrong, and it does not work at all for an object of a class that others can inherit
from, since such an object cannot be replaced.

## The idea

```
transaction (payer, receiver)
{
    payer.take (amount)
    receiver.put (amount)
}
```

**Either the whole block happens, or what is in the parentheses is as it was before.**

| How the block ends | What happens |
|---|---|
| At its end, or with `return`, `break` or `continue` | The changes stay |
| With an exception | They are undone, and the exception goes on |
| With an error | They are undone, and the error goes on |
| Its task is stopped, with [threads.md](threads.md) | They are undone |

- **The parentheses say what is copied.** So there is no hidden copy, and whoever reads the code sees what can change.
- **Changing anything else from outside is a mistake** that the compiler finds, also if a called function does it.
- An exception that is caught inside the block does not end it, so it undoes nothing.

## How it works

**The block works with the objects themselves. A copy of each is made before the block starts, and put back if it fails.**

1. The copies are made. If memory is used up here, nothing has changed yet.
2. The block runs.
3. If it fails, its variables are closed and each `finally` in it has run. Then the copies are put back.
4. Otherwise the copies are freed.

**Putting back cannot fail.** It moves the copy to its place and needs no memory.

- **The copy has the same capacity**, for each array in it, also for an empty one. `copy` does not keep it, so this is a copy of its
  own kind. Otherwise, `values.capacity` would be another one afterwards, and an `append` could need memory that it did not
  need before.
- **An object is put back field by field, into its place.** So it stays where it is, and `this` stays right. A field with `const &`
  keeps what it refers to, which cannot change.
- **For a name of a class that others inherit from**, a function of the real class does that, also for the fields that only the real
  class has. The compiler writes it for each such class, next to the one that copies it. That works for a parameter whose class is
  an interface too. The real class must be the same as before. So a variable that is in the parentheses cannot get another object
  in the block: `shape = Rectangle (...)` is a mistake there. A function that gets the object cannot do that anyway.
- **For a field that has an object of such a class itself, and for each `T?`**, what was kept goes back as a whole, and what is there is freed. So it does not
  matter whether the block, or a function that it calls, has put an object of another class there, or `null`, or something where
  `null` was.

The other way is to change the copies and to put them in place at the end. For whoever writes the block both are the same,
but it is worse here:

| | The block changes the objects | The block changes copies |
|---|---|---|
| A function of the object, called in the block | sees what the block has done so far | sees the old state, if only one field is in the parentheses |
| Only one field in the parentheses | works | does not, for the same reason |
| An object with an open file | its other fields can be in the parentheses | cannot be used |
| `return account.item` as a reference | stays right | would refer to the copy |

[threads.md](threads.md) has the second way for `Published`, since other tasks still read the old version. No other task can see
what a `transaction` changes, so it does not need that.

## Rules

### What can be in the parentheses

- **A name, or a field of a name**: a variable, a parameter, `this`, the element of a loop, `this.count`, `account.balance`.
  Also a field of a singleton, such as `Registry.getInstance ().last`, but not a whole one, since it cannot be copied.
- There is no `&`, since the list always means that they change.
- **No field of a `T?`**, such as `found.count` for an `Account? found`, since the block could make it `null`. The whole `found` is fine.
- **Nothing deeper**, such as `bank.accounts[i].balance`. What a called function changes is known down to the first field, so the
  compiler could not say whether a call fits. An element gets a name in a loop, or as the parameter of a function:

```
for (Account& account in this.accounts)
{
    transaction (account)
    {
        account.addInterest ()
    }
}
```

- **A number costs nothing**, so `transaction (account, count)` is fine for a counter. It has to be there too, if the block
  changes it.
- The same place twice is a mistake, and so is a name together with one of its fields.
- **What the block never changes is a mistake** in the parentheses, since the copy would be for nothing. For a call, what
  the function can change counts, whether it does so or not.
- What is `const` cannot be there, since it never changes.

**What cannot be there, since a copy would not bring it back:**

- An object that is `Closeable`, or that contains one. Its other fields can be there: `transaction (this.lines, this.count)`.
- **A field that `isClosed ()` reads**, also through other functions. Putting it back would make a closed file look open, or a file
  that was opened again look closed. So the block cannot call what opens an object again
  and says so in such a field. If others inherit from a `Closeable` class, none of its fields can be there, since their `isClosed ()` could read it.
- An object with a field with `&` that can change. The copy has the same reference, so what is behind it would stay
  changed. That one has to be in the parentheses itself, where it has a name, and the block changes it through this name.
  A change through the object that refers to it is a mistake.

For a class that others inherit from, the class itself says enough: they cannot add a field with `&`, and can only be `Closeable`
if it is.

### What the block can change

- What is in the parentheses, and what it declares itself.
- **In an inner `transaction`, the lists of all outer ones count too.** What it changes has to be in each of them, also if a called
  function has the inner one. For a variable, only the lists of those count that it is outside of: what the outer block has declared
  does not have to be in the list of the outer one. Its own list can name more than that, such as the whole object, if the block does not change the
  rest.
- **Closing something from outside is a mistake**, and so is handing it over. `close ()` does not have to change a field, and can
  fail before it does. So that a function closes something is a fact of its own, `closes file`, which goes up through all calls. A
  function that others can replace can close each parameter that can change and has something to close.
- **A singleton counts like all else from outside.**
- **One that is used for the first time in the block is made there, and stays.** If its `getInstance` reads something that the
  block has changed, it keeps what it has read. That is the one way in which something of a failed block can stay in the program.
  Whoever minds uses the singleton once before the block.
- **`print` is allowed.** What it has written stays. A message about what went wrong is often needed just there.
- For what comes later: sending to a queue, changing what is in a `Locked`, and writing to a file or the network cannot be
  undone. A program can need them in the block, so each step that brings one has to decide.

**A function that is called counts with what it can change**, a fact that the compiler knows already. For `this.add (3)` with
`transaction (this.count)`, `add` can change `this.count` and nothing else. A function that others can replace counts with
all that its parameters allow.

So a change in `add` can make the block wrong, also if `add` is in another module. The message then names the function and the
field. With `transaction (this)` that cannot happen, for a larger copy.

### Memory

**The copy lives where the original lives**, since it can take its place.

- If it needs memory, the rule is that of `append`: the original has to be in the current context. That is so if there are
  texts or arrays in it, or an object of a class that others inherit from. **In an `@context` block, a `transaction` for an
  array from outside is a mistake.** The other way round works: a `transaction` with an `@context` block in it.
- **This is a fact about the function**, as for `append`: `keeps memory in values`. So a call from an `@context` block with an
  array from outside is a mistake too, also if the block only changes a number in it.
- For a field of a singleton that is named in the parentheses, the copy is made in the memory of the singletons. If a function gets
  it as an argument and has the `transaction`, the rule for arguments counts, and such a call is a mistake as today.
- The copy counts as memory that the function gets, for `never allocates` and for all that depends on whether memory can be used up.
  It also counts texts, and frees memory of what is in the parentheses, for the facts about tasks.

### References

**After a failure, a text or an array is another one with the same content**, and the one before is freed. So whoever refers to a
part of it would refer to freed memory:

```
const String name = account.owner
Bank.pay (&account)                 // has a transaction for the account, and changes only its balance
print (name)                        // the owner can have been put back
```

- So these parts of what is in the parentheses **count as replaced**, for names that refer to something in them: each text, each
  array, each `T?`, and each **field** with an object of a class that others inherit from. A field with `const &` is none of them,
  since it only refers to something, and stays as it is. In the block's own function that is so
  at its start, and for a caller at the call.
- **An object that is there by its name is not replaced**, whatever its class is, and neither are its other fields. (If others
  inherit from its class, it can have texts and arrays that nobody sees here. So then all in it counts as replaced.) They are put back
  in their place. So with `transaction (account)`, a name for a part of `account.items` is a mistake, and one for `account` or
  `account.balance` is not.
- It is a fact of its own, next to what a function changes: `can replace account.items`. The reference checker and the search for
  names that do not count use it. The prover does not, since the content is the same.
- **What a function can put back at all is a fact too**, `can put back account`, also for numbers. A call is a mistake if it can put
  back a field that `isClosed ()` reads, such as `Helper.set (&this.open)` with a `transaction (open)` in `set`. If others inherit from the `Closeable` class, that
  goes for each of its fields here too, also through several functions.
- **A function that others can replace** counts with all that its parameters allow, as for what it changes. It can put back, and
  replace, each part of each argument that it can change, also if no `transaction` is known. The same goes for each singleton
  that it can change, as in its other facts. One thing it cannot put back: what
  `isClosed ()` of such an argument or singleton reads, or any of its fields if others inherit from its class. The rule above holds for all code that knows this argument as `Closeable`, and a class can
  only be `Closeable` if all that it inherits from is. So the caller can rely on it without knowing who replaces the function.
- It goes up through all calls, as what a function changes does.

### Order

When the block is left, whatever the reason:

1. The value of a `return` is computed.
2. Each `finally` in the block runs, and what the block has declared is closed, from the inside to the outside.
3. **If all of this went well, the block is finished.** Its changes stay from here on. If anything failed, the copies are put
   back.
4. Then come each `finally`, `close ()` and `catch` around the block.

What follows from it:

- What a `finally` or a `close ()` in the block changes is undone too. If one of them fails, everything is.
- **If something around the block fails after it was finished, its changes stay.** Only the block itself is all or nothing.
- If a `return` has a new object that must be closed, and a `finally` in the block fails, nobody gets the object. It is closed as
  today, before the copies are put back. Which error goes on is also as today: the last one.
- `break` and `continue` that leave the block are a normal end.
- **One in another one works by itself.** If the outer one fails, it also undoes what the inner one has finished. The same
  holds for one in a called function.
- An inner one with `account` in an outer one with `account.balance` is fine, if it changes only the balance. The object is put
  back into its place, so the outer one still finds the balance there. For a caller, `can replace` does not name the balance.
- **What is in the parentheses is in use until the end of the block**, as by a name that refers to it. So nothing in the block can
  replace an array that contains it. If `item` is an element of `account.items`, an inner `transaction (account)` is a mistake,
  since putting back the account frees the array with the item. The fact `can replace account.items` says so for calls, also if the
  function changes only a number.

### Invariants and broken objects

- The block can start while an invariant does not hold, in the middle of a function of the object. After a failure, that is
  so again, and the checks at the end of this function are the same as today.
- **Whether an object is broken is put back too**, to what it was before the block. That goes for each object in the parentheses,
  and for **the object of a field that is there**: for `account.balance`, the account. A function of it that fails in the block can
  have marked it as broken, although only the balance has changed.
- An object that was broken before stays broken.
- In a `finally` in the block, the objects can still be broken, since they are put back later.

## Catching errors

Today, a block that catches errors cannot change anything from outside, since an error could stop it halfway. In a
`transaction`, nothing stays halfway. So **this becomes possible**:

```
try
{
    transaction (account)
    {
        account.add (order.total ())
    }
}
catch (const Error error)
{
    print ("order left out:", error.message)
}
```

- **The `transaction` has to be inside of the `try` that catches the error**, so that the error leaves it first. The other way
  round is still a mistake: there the error would be caught before anything is undone, and the half of a change would stay.
- If several `try` blocks catch errors, each one around the change needs one between itself and the change.
- **A `transaction` that is finished stays finished**, if the error comes later in the same `try`. So the `catch` finds each of
  them done completely or not at all, and never halfway.
- Outside of a `transaction`, a block that catches errors can still change singletons without one, as today. **In a `transaction` it
  cannot**, since the half of a change would stay without the block failing. That is about the code in
  the block itself. **A called function that catches an error in it has ended normally**, so nothing is undone, and what it has left in a
  singleton stays, as it does without a `transaction`. Only what leaves the block is all or nothing.

This is what a service needs: a bad request changes nothing, and the next one finds everything whole.

## What the prover knows

- **When the block starts and while it runs**: the same as without `transaction`.
- **When an exception leaves the block**: what is in the parentheses has the value that it had at the start of this block. That
  is what the program does, so the prover does the same at each place where an exception can come from, before it goes on with what
  is around the block. With two blocks in a row, a failure of the second one leads back to what the first one has left.
- **From there it follows the exception as today**, through each `finally`, `close ()` and `catch` around the block. So what these
  change counts, and so do exceptions that come after the block.
- `ensures (throws) account.balance == old (account.balance)` is then proved without looking at what the block does, if on each
  way out nothing outside of the block has changed the account.
- **After an error**, the prover does not know where it came from. It forgets all that the `try` block can have
  changed, as today, also in singletons and in each `transaction`. There is one exception: if the block of the `try` is one
  `transaction` and nothing else, what is in its parentheses is as before.

The prover treats objects as plain values. So putting one back is taking the value that it had, and needs nothing new.

**`never errors` stays as strict as it is.** That a function changes an object only in a `transaction` is not enough to say that
it cannot break it: with two blocks in a row, an error between them can leave an invariant that does not hold. An error in the
block is still an error too. Later, the compiler could count a block of which it knows that nothing comes after it.

A proof cannot remove the copy, even if nothing in the block can fail: memory can be used up everywhere. If nothing in the block
allocates, throws, waits or has a possible error, the copy is for nothing, but the program would do something else with and
without proofs if it was left out, since making it can use up the memory. So it stays.

## What it costs

- **A copy of all that is in the parentheses**, each time. Texts are not copied, only counted. For an array of 1,000 objects of
  32 bytes, the copy takes about 0.4 µs, and for a million 0.5 ms (a C++ program on an Apple M6).
- So a `transaction` for a large array in a loop is slow. Then it is better to have one for each element, or to do
  first what can fail.
- Code without a `transaction` costs the same as before.

**Later**, the runtime could note single changes in place of a copy. That is cheaper for a few changes in a large array, and
each change costs more. How it is done is not visible in a program, but for the memory that it needs.

## Left out

- **Undoing what is outside of the program.** For a file or a message, somebody has to say what the opposite is. A database has
  transactions of its own, and its library can offer them as something `Closeable` that takes back what nobody confirmed.
- **A list that the compiler fills in.** It would be shorter, and the copy would be hidden.
- **Undoing on purpose**, without an exception. `throw` does it.
- **A `catch` directly after the block.** It would save one pair of braces, and would be a second form of `try`.
- **For a whole function**, as an annotation. A block around the body does the same.

## Tests

- `run/`: each way to leave the block, and an error in a `close ()` and in a `finally` in it. The element of a loop, a field, a singleton, an object that is broken
  before or in the block, the capacity of an array, a class that others inherit from, an array that grew, one in another one, and in a loop.
- `wrong/`: each rule above, also with a change by a called function, by one in another module and by one that others can
  replace.
- `prove/`: what must not be proved: something changed before the block, two in a row, one that is finished before the error
  comes, one in a loop, and a `finally` or `close ()` around it that changes something or fails.
- **A comparison:** random programs with a `transaction` are compared with the same programs where each object is written out
  before the block and after a failure.
- The sanitizer runs with all of them, since putting back frees what the block has made.

## Steps

Done: the statement with its rules and facts, what the prover knows about it, and blocks that catch errors.

Later: tasks. What is stopped puts its copies back too, and each new way to change something outside of the program has to decide
whether it can be in the block.

## Decisions

All four are as recommended here.

1. **The word `transaction`.** Recommended, since everybody knows it from databases. `atomic` would be confused with
   `Atomic` for threads.
2. **A list in parentheses, and a mistake for each change that is not in it.** Recommended. The copy is visible, and a
   forgotten object is found when compiling.
3. **`print` is allowed in the block**, although it cannot be undone. Recommended, since messages about failures are needed there.
4. **Blocks that catch errors can change something from outside in a `transaction`.** Recommended. It is the main use in a
   service.
