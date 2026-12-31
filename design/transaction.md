# All or nothing

**Status: proposed.** Nothing here is built. The examples use the syntax of [syntax.md](syntax.md). It comes before the
steps of [threads.md](threads.md).

## The problem

```
try payer.take (amount)
try receiver.put (amount)           // throws: the payer has lost the money
```

If a block fails, the language already cleans up what belongs to it: its memory is freed, and what it opened is closed.
But **what it has changed outside stays changed**. `ensures (throws)` finds such a mistake
([ways-out.md](ways-out.md)), and does not repair it.

By hand, it takes two copies of each object today:

```
Account payerCopy = copy (payer)
Account receiverCopy = copy (receiver)
try payerCopy.take (amount)
try receiverCopy.put (amount)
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
- **There is no `try` in front of the calls in it.** Elsewhere, `try` shows where a function can be left halfway. Here nothing
  is left halfway, so it does not matter which call fails.
- **Changing anything else from outside is a mistake** that the compiler finds, also if a called function does it.
- An exception that is caught inside the block does not end it, so it undoes nothing.

## How it works

**The block works with the objects themselves. A copy of each is made before the block starts, and put back if it fails.**

1. The copies are made. If memory is used up here, nothing has changed yet.
2. The block runs.
3. If it fails, its variables are closed and each `finally` in it has run. Then the copies are put back.
4. Otherwise the copies are freed.

**Putting back cannot fail.** It moves the copy to its place and needs no memory.

The other way is to change the copies and to put them in place at the end. For whoever writes the block both are the same,
but it is worse here:

| | The block changes the objects | The block changes copies |
|---|---|---|
| A function of the object, called in the block | sees what the block has done so far | sees the old state, if only one field is in the parentheses |
| One field or one element in the parentheses | works | does not, for the same reason |
| An object with an open file | its other fields can be in the parentheses | cannot be used |
| `return account.item` as a reference | stays right | would refer to the copy |

[threads.md](threads.md) has the second way for `Published`, since other tasks still read the old version. Nobody else can see
what a `transaction` changes, so it does not need that.

## Rules

### What can be in the parentheses

- **All that a call could change with `&`**: a variable, a parameter, `this`, a field, an element, or a part of a singleton,
  such as `Registry.getInstance ().last`. There is no `&`, since the list always means that they change.
- **A number costs nothing**, so `transaction (account, count)` is fine for a counter. It has to be there too, if the block
  changes it.
- An index is computed once, before the copies are made. In the block, the compiler has to see that a changed element is one of
  those in the parentheses. So for `accounts[i]`, `i` has to be `const` or a number.
- **Two elements can turn out to be the same one.** That does no harm, since both copies have the same value.
- The same place twice is a mistake, and so is a place together with a part of it.
- **What the block never changes is a mistake** in the parentheses, since the copy would be for nothing. For a call, what
  the function can change counts, whether it does so or not.
- What is `const` cannot be there, since it never changes.

**What cannot be there, since a copy would not bring it back:**

- An object that is `Closeable`, or that contains one. Its other fields can be there: `transaction (this.lines, this.count)`.
- An object with a field with `&` that can change. The copy has the same reference, so what is behind it would stay
  changed. That one has to be in the parentheses itself, where it has a name.

### What the block can change

- What is in the parentheses, and what it declares itself.
- **Closing or handing over something from outside is a change** and cannot be undone. So neither is possible in the block.
- **A singleton counts like all else from outside.** It can be made in the block if this is its first use, and it stays then.
- **`print` is allowed.** What it has written stays. A message about what went wrong is often needed just there.
- For what comes later: sending to a queue, changing what is in a `Locked`, and writing to a file or the network cannot be
  undone. A program can need them in the block, so each step that brings one has to decide.

**A function that is called counts with what it can change**, a fact that the compiler knows already. For `this.add (3)` with
`transaction (this.count)`, `add` can change `this.count` and nothing else. A function that others can replace counts with
all that its parameters allow.

So a change in `add` can make the block wrong, also if `add` is in another module. The message then names the function and the
field. With `transaction (this)` that cannot happen, for a larger copy.

### Exceptions in the block

- **A call that can throw has no `try` in front of it**, and one there is a mistake, so that there is only one form. All else
  stays: the call is a statement of its own, or the whole value after `=` or `return`.
- **In a `try` block inside of the `transaction`, it is as elsewhere.** There an exception can be caught without undoing
  anything, so it matters again which call has thrown it.
- **The word `transaction` is what shows that the function can be left here.** Which exceptions these are is a fact, as for
  each function, and `throws only` limits them.

### Memory

The copy belongs to the same context as what it is a copy of, since it takes its place. So the rule is that of `append`: if
there are texts or arrays in it, it has to live in the current context. **In an `@context` block, a `transaction` for an array
from outside is a mistake.** The other way round works: a `transaction` with an `@context` block in it.

If the block replaces a text or an array, the old one is still needed until its end. So no name may refer to a part of what is
in the parentheses across the block, as if the block changed all of it.

### Order

- **The copies are put back last**, after each `finally` and `close ()` in the block. So what these change is undone too, and
  an error in them undoes everything.
- A `finally` or a `catch` around the block sees everything as it was before.
- `return` first computes its value. If that fails, everything is undone.
- **One in another one works by itself.** If the outer one fails, it also undoes what the inner one has finished. The same
  holds for one in a called function.

### Invariants

- The block can start while an invariant does not hold, in the middle of a function of the object. After a failure, that is
  so again, and the checks at the end of this function are the same as today.
- That an object is broken is part of what is put back. **So an error in the block breaks none of the objects in the
  parentheses.** It would be broken again only if it was before.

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

- In a block that catches errors, what is from outside can change in a `transaction` that has it in the parentheses.
- If the error comes after the `transaction` but in the same `try`, its changes stay, since it was finished. So the `catch`
  only knows that `account` is as before if the `transaction` is the last statement of the `try`.

This is what a service needs: a bad request changes nothing, and the next one finds everything whole.

## What the prover knows

- **When the block starts and while it runs**: the same as without `transaction`.
- **After an exception that leaves it**: what is in the parentheses is as it was at the start of the block. Nothing else from
  outside has changed. So a `catch` around it still knows all that was known before the block.
- **`ensures (throws) account.balance == old (account.balance)`** is then proved without looking at what the block does, if
  nothing else changes the account.
- After an error the same holds, for a `catch` that catches it.

The prover treats objects as plain values. So putting one back is taking the value that it had, and needs nothing new.

**`never errors`** gets better as well: a function that changes an object only in a `transaction` cannot break it.

A proof cannot remove the copy, even if nothing in the block can fail: memory can be used up everywhere. If nothing in the block
allocates, throws, waits or has a possible error, the copy is for nothing, but the program would do something else with and
without proofs if it was left out, since making it can use up the memory. So it stays.

## What it costs

- **A copy of all that is in the parentheses**, each time. Texts are not copied, only counted. For an array of 1,000 objects of
  32 bytes, the copy takes about 0.4 µs, and for a million 0.5 ms (a C++ program on an Apple M6).
- So a `transaction` for a large array in a loop is slow. Then it is better to put only the elements in the parentheses, or to do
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

- `run/`: each way to leave the block, and an error in a `close ()` and in a `finally` in it. An element, a field, a singleton,
  a class that others inherit from, an array that grew, one in another one, and in a loop.
- `wrong/`: each rule above, a `try` that is not needed, also with a change by a called function, by one in another module and by one that others can
  replace.
- `prove/`: what must not be proved: something changed before the block, a `transaction` that is finished before the error
  comes, and a `finally` around it that changes something.
- **A comparison:** random programs with a `transaction` are compared with the same programs where each object is written out
  before the block and after a failure.
- The sanitizer runs with all of them, since putting back frees what the block has made.

## Steps

1. The statement, its rules, and what the program does. The prover forgets what is in the parentheses after a failure.
2. The prover knows that nothing has changed, and that nothing in the parentheses is broken.
3. Blocks that catch errors can have one.

## To decide

1. **The word `transaction`.** Recommended, since everybody knows it from databases. `atomic` would be confused with
   `Atomic` for threads.
2. **A list in parentheses, and a mistake for each change that is not in it.** Recommended. The copy is visible, and a
   forgotten object is found when compiling.
3. **No `try` in front of calls in the block.** Decided. The word `transaction` shows that an exception can leave there. The
   other way is `try transaction (payer, receiver)` if one can. It says more, for one more word.
4. **`print` is allowed in the block**, although it cannot be undone. Recommended, since messages about failures are needed there.
5. **Blocks that catch errors can change something from outside in a `transaction`.** Recommended. It is the main use in a
   service.
