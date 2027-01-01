# `Context` and `Link`: memory that moves, and objects that link to each other

**Status: decided. Steps 1 and 2 are built, and of step 3 links themselves, in variables and as results.** What the user has decided is at the end. The details can still change in the steps. The examples use
the syntax of [syntax.md](syntax.md), and names of the library that is still to come.

## The idea

In C++, a `std::vector<Customer*>` has many uses: the same customer is in a list and in a map, or objects point to each other. In Levain, each object that can change has one owner,
since proofs and tasks need that. So it can only be in one place.

**A `Context` is the one owner of many objects, and links within it say how long each of them stays.**

| | `@context { ... }` | `Context<Shop> shop` |
|---|---|---|
| Name | none | a variable, a field or an element |
| Its memory goes away | at the end of the block | with its owner |
| Can go to somebody else | no, `copy` copies out of it | yes, as a whole and without a copy |

So there are three ways to keep an object, and a program takes the first one that is enough:

1. In a variable, a field or an array, as today.
2. In a `Context` of its own, if it is large and goes to another owner or another task.
3. In a `Context` with links, if several places need the same object, or objects form a graph.

## 1. A context has a content

```
class Shop
{
    String title
    HashMap<String, Link<Customer>> byName
    Link<Customer>[] sorted
}

Context<Shop> shop = Context<Shop> (Shop ())
```

(`Shop ()` needs constructors, which are decided and not built.)

**The content is one object, and all that it has is in the memory of the context**: its maps and arrays, with their texts. So nobody has to tell a map to which context it
belongs. An array knows its context already today, and grows there. For a single map, the map is the content: `Context<HashMap<String, int64>>`.

- **The content owns all that it refers to, and so does each object that is added.** A class with a field such as `const Item& item`, also deeper inside, cannot be in a context: `copy` copies only the reference, and the context could go on longer than the item, or to another task. That is the rule for a `SharedContext` too.
- The first content is made in the memory of the context, as for a `SharedContext` in [threads.md](threads.md).
- `shop.getContent ()` reads it, and `shop.getMutableContent ()` changes it. Both give a part of `shop`, and not a copy.
- `Context<Shop> (Shop (), limit: 64MB)` sets a limit, as for `@context`. As for the context of a task, its memory does not count for the limit of an `@context` around it.
- `shop.getUsed ()` tells how many bytes it has.

## 2. What goes in and out: `copy`

**Decided: `copy` always copies to where the value goes**, and there is no `promote` any more. Before, `copy` went into the current context, and `promote` to where the value goes. There was no place where both were allowed
and did something different, so the compiler knew the right one anyway. A part of a `Context` is one more place:

| | Copies into |
|---|---|
| `outer = copy (text)` | the context of `outer`, however many blocks are in between |
| `names.all.append (copy (text))` | the context of `names` |
| `settings.title = copy (text)`, for a singleton | the global context |
| `shop.getMutableContent ().title = copy (text)` | `shop`. New |
| `outer = copy (shop.getContent ().title)` | the context of `outer`, also from a `Context`. New |

Where a value goes nowhere, as in an argument that is only read, the copy is in the current context.

**Nothing crosses the border of a `Context` without a `copy`, in both directions.** Between blocks, only the way out needs it, since the outer one stays longer. A `Context` can go at any time, or to another task. So:

- **Outside of its block, a text or an array of `shop` can be read in one statement**, such as `print (shop.getContent ().title)`. A variable, a field or a result that keeps it needs `copy`. Otherwise the variable
  would count a text that is gone, or that another task counts at the same moment. It is not enough that the variable is not used any more, since it stops counting only at the end of its block.
- If a function returns a text or an array of its argument, or an object that has one, the result belongs to the same context as the argument. The facts of today say which functions do that.
- A text from outside is copied in, also if it will stay for long.
- Two contexts are two places, also `shops[i]` and `shops[k]`, and `shop` before and after it has been replaced.

**What has to be built for a `Context`:**

- **Arguments of calls**, as in `shop.getMutableContent ().setTitle (copy (text))`. Between blocks this is built: the place is
  the context of the object in which the function keeps its argument.
- If the function can return the argument, as in `title = Main.pick (left: a, right: copy (b))`, the place is the one where the result goes. If it does neither, it is the current context.
- If a function can keep an argument in two objects of different contexts, or keeps it and also returns it, the blocks of `@context` have an answer: the context that stays for longest. This is built. If one of them is a `Context`, there is no single place, and the call is an error.
- **For a parameter, it is the current context.** In `static void rename (Shop content, const String title)`, nobody knows in which context `content` is. So its callers need the block of the next section.
- **An array knows its context**, also in a function. So `this.names.append (copy (name))` copies to there, and the callers need no block.

## 3. Making memory inside: `@context (shop)`

```
@context (shop)
{
    shop.getMutableContent ().byName.put (key: copy (name), value: ada)
}
```

**The block makes `shop` the current context.** It is for functions that make new memory themselves, such as `put`. They take it from the current context, and the object has to live there. That is the rule of today.

- Without the block, such a call is an error of the compiler, whose message says to write the block.
- **Changing a number, `append` for an array of numbers or links, and an assignment with `copy` need no block.**
- Two facts have taken the place of `keeps memory in shop` (built, as `keeps name in shop` and `makes memory for shop`): that a function keeps an argument there, for which a copy as the argument is enough, and that it makes new memory for it, which needs the block. An array that grows is not new memory in this sense, since it grows in its own context, also in a function. A virtual function counts as one that makes some.
- A function that makes memory for parts of two contexts cannot be called, since only one is the current one.
- It is also the cheap way: the result of a function is made inside at once. Without the block it is made outside and then copied.
- At the end of the block, its variables are freed one by one, and `shop` stays.
- **The block needs a context that can change**, also if nothing in `shop` is changed in it, since it takes memory there. So a task with a `const` loan cannot have such a block, and no function can for a `const` parameter.
- An `@context` without a name can be in it, for what is only needed for a short time. In a block for another context, nothing in `shop` can get new memory by such functions.
- **While the block runs, `shop` can change, but nobody can replace, hand over or free it**, also no function that is called in it. **It cannot be lent to a task for changes either**, since both would take memory and count texts
  there without a lock. That holds for the callers of a function too, if the block is there. To lend it as `const` is fine, but the task cannot call a function that reads how much
  memory it uses, such as `getUsed ()`, since the block changes that. It does not matter whether the loan or the block was there first.
  As built, a task that only changes numbers in `shop` can have it in the block, since no task takes memory there or counts texts, with or without a block.

If an exception leaves the block, `shop` stays as it is at that moment, as with any other object. Who wants all or nothing makes a new context and then replaces the old one:

```
Context<Shop> next = Main.readShop (path)
shop = next
```

The second line copies nothing and cannot fail. After an error in the middle of a change, the content or an object in it can be broken, as everywhere. So `getContent ()` and `get (link)` can hand out a broken object, which counts for `never errors`.

## 4. Links

```
@context (shop)
{
    const Link<Customer> ada = shop.add (Customer (name: "Ada", points: 0))
    shop.getMutableContent ().sorted.append (ada)
    shop.getMutable (ada).addPoints (10)
}
```

- **`add` puts an object into the context**, and gives a link to it. A new object is made there, so nothing is copied. An existing one needs `copy`. `add` makes new memory, and therefore needs the block.
- **Links count.** An object stays as long as there is a link to it, and is freed with the last one, as a text is. So there is no `remove`, and no link whose object is gone.
- **`get (link)` and `getMutable (link)`** give the object itself, and need no block. A link alone gives nothing, so the compiler always sees which context is read or changed.
- **A link only leads to an object of the context that it is in.**
- It can be copied, compared with `==`, be the key in a map, and be in as many places of its context as needed. It has 8 bytes, as a pointer, since it is one.
- Objects of different classes and sizes can be in one context, and link to each other. In front of each is a header that always looks the same: how many links there are, which context it is in, and what frees an object of this class.
- **Objects stay where they are**, also when others come and go.

A graph, such as an NFA for a regular expression:

```
class State
{
    bool isEnd
    Link<State>[] next
}

static void connect (Context<Nfa> nfa, const Link<State> from, const Link<State> to)
    requires nfa.contains (from) and nfa.contains (to)
{
    nfa.getMutable (from).next.append (copy (to))
}
```

The `copy` only counts the link once more, and checks that it belongs to `nfa`. It stands there since the compiler knows nothing about a link that is an argument, and everything
else that goes into a context from somewhere unknown needs one too. What the `requires` says could make it unnecessary later.

### When an object is freed

- **At the next `add` or `getMutable` after the last link is gone.** This is built like that, and not at the end of the statement, since both are known to change the objects, and nobody uses one then. So until then, a name for an object stays right, and a function of an object can cut the last link to this same object and go on to its end.
- What the object had goes with it, also the links in it. Objects that lose their last link by that are freed one after the other, and not one within the other, so a long list does not use up the stack.
- The counters need no lock, since only one task at a time changes a context.

**Objects in a circle keep each other.** If two customers link to each other, they stay until the context goes, and then all goes at once. So nothing leaks for longer than that. For a graph that is built, used and dropped this is all that is needed. In a
context that lives for months, the program cuts the circle first:

```
shop.getMutable (ada).partner = null
```

So a field can be a `Link<Customer>?`, which has no object at first or any more.

**If a link is forgotten**, such as one in a second list, its object stays too. That is the price: with a `remove`, it would have been an error at the next use.

### Links in variables

A variable outside of the context can have a link, as `ada` above, and so can an array in a variable, for example the states that are still to visit. Both count, so they have rules:

- **The context has to outlive them.** So they are declared after it, and until their block ends, nobody can replace it, hand it over, or send it to another task. Otherwise a counter would change in memory that is gone, or that another
  task is using. Only `return shop` is fine, since they end right then and in the same task.
- **No field of an object outside can have one**, and neither can another context, a message or a singleton. Who wants to find a customer again later keeps the name or the number, and looks it up.
- It is the same in a `synchronized` block: no link gets out of it.
- While a task has the context for changes, all others also leave their links to it alone. For now, there can be no variable with one at the `start`, which is stricter.
- **Tasks that only read, several at a time, cannot keep a link**, also not in a variable, since that counts. They can use one where it is, as in `shop.get (shop.getContent ().sorted[i])`, and go through an array of them. So several tasks at once cannot
  walk through a graph with a list of what is still to visit. A single one can, if the context is lent for changes.

**A link of another context is an error**, and never somebody else's data. The object is there, since the link keeps it, and its header says where it belongs. So one comparison is enough:

- `get` and `getMutable` have `requires this.contains (link)`, and `add` ensures it for its result. Once it holds for a link, it always does. So the prover can often leave out the check. All others stay, also in release builds.
- A link that goes into a context is checked too, as `to` in the example. If the compiler knows its context, it needs no `copy` and no check, as in `shop.getMutable (ada).setPartner (bob)`.
- A `copy` of an object with links checks all of them. So it only works within its context.
- No program can see the address. A link has no order, so it cannot be sorted or be in a `TreeMap`. As a key of a `HashMap` it is fine, since the order of that does not depend on the hash.

### Two at a time

```
shop.getMutable (ada).giveTo (other: &shop.getMutable (bob), points: 30)
```

Two parts of one object cannot be used like that, if one of them changes. Only two elements of an array can, where the program checks that they are not the same one. **Links have the same exception**, since the objects are as separate as elements:

```
for (const Link<Customer> customer in shop.getContent ().sorted)
{
    shop.getMutable (customer).addPoints (1)
}
```

It holds only within these limits:

- In a statement with `getMutable (link)`, `shop` can only be used for its content, and for objects with other links. That the links differ is proved, or checked when the program runs, also for a `get` next to a `getMutable`. Only whole objects and arrays need that: a number, a text or a link of another object is a copy, so it can even come from the same one.
- **The whole `shop` cannot be used there**: not as an argument, not in a lambda that is passed along, and not by a called function that reaches it through a singleton.
- `add`, `@context (shop)` and handing over are changes of all of it. So they cannot be in a loop over one of its arrays, or while a part of it is used.
- A name for a part, such as `const Customer first = shop.get (ada)`, keeps others away from all of `shop` up to its last use, as today. Only parts without a name have the exception.
- Going through the links of one object while another one changes is an error, since it could be the same object. There, the links are copied into a variable first, which also keeps their objects.

## 5. Moving it

**A `Context` has one owner, and its name hands it over**, as for a `Releasable` in [syntax.md](syntax.md): with `return shop`, or to a field. The name is gone then. Nothing is copied, however large it is, and all
links stay right. So this is a second way out of an `@context` block, next to `copy`.

- It is safe because of section 2: nobody outside has a text or an array of `shop` when it goes. The same holds for links, see section 4.
- For the checks, handing it over or replacing it is a change of all of it.
- Arrays have a pointer to their context. So that one stays at its address, and only the pointer to it goes to the new owner.
- Arrays of contexts come with arrays of what is `Releasable`, which are not designed yet, see [rust.md](rust.md).
- **It cannot be copied at first.** The links in the copy would still lead to the objects of the first one, so `copy` would have to change each of them.

## 6. Several tasks

**There is one kind for one task, and one for several, and the type says which one it is:**

| | `Context<Shop>` | `SharedContext<Shop>` and the others of its kind |
|---|---|---|
| Who can use it | one task at a time. It can move to another one | several tasks |
| Getting memory, and counting | without locks, so it is fast | the same, while a task has the lock |
| Reaching what is in it | directly | only in a `synchronized` block |

`ReadWriteContext` and `PublishedContext` are of this kind too, for many readers. Nobody can take the wrong kind by mistake: a task that changes a `Context` keeps all others away from it, and the compiler checks that.

**The lock is for the data, and not only for the memory.** CookMem also has a context from which several threads can get memory at the same time, the `GeneralMemContext`. Levain uses it for the global context. As a type for programs it would promise too much:
getting memory would be safe, but two tasks could still change the same customer at once. So a lock for the data is needed anyway, and then the one for the memory is not.

A class that has such types as its fields can promise with `@shared` that several tasks can use it, see [threads.md](threads.md).

If one lock is too slow for many tasks, the data is divided: several `SharedContext`, each with a part of the customers. Each has its own memory, so the tasks do not meet there either.

**How a context gets to others:**

| | How |
|---|---|
| A task changes it, and others do not use it | It is lent with `&`, as any object is. The whole context can be lent for changes, and the task can make memory in it. A part of it cannot. **Built**, and so is returning one from a task |
| Several tasks only read it | It is lent as `const`. What a task keeps of it needs `copy`, as today |
| It goes from one task to the next | Through a `MessageQueue<Context<Shop>>` |
| Several tasks change it | It goes into a `SharedContext` |

**What [threads.md](threads.md) says about memory becomes one thing.** There, what is in a `SharedContext` has a context of its own, and so has each message. Both are a `Context` then. So a `SharedContext` can take one over, without a copy:

```
const SharedContext<Shop> shared = SharedContext.from (shop)
```

```
synchronized (Context<Shop> shop in shared)
{
    const Link<Customer> ada = shop.getContent ().byName.get (name)
    shop.getMutable (ada).addPoints (10)
}
```

- `synchronized (Shop content in shared)` is for the usual case, a content without links.
- **The block of a writer is an `@context` for what it has locked.** So `put` works in it, and memory is taken and freed only by the one who has the lock. What goes in or out follows section 2.
- **With two objects in one `synchronized` block, the current context stays that of the task**, since there can only be one. A change of numbers and an assignment with `copy` work as always. For a function that makes memory, the block says which one is meant:
  `@context (from)` around it, for a `Context<Shop> from`.
- A reader has its own current context, gets a `const` object, and puts nothing into it. So a `copy` to there is an error.

**That is also how memory gets to all tasks.** A context that is handed to a `SharedContext` in a singleton stays as long as the program, and every task can reach it. So nobody has to copy large data into the global
context.

## 7. What the prover knows

- `add` ensures that what was there before is still there, with the new one. Nothing says that a link was not there before.
- A `Context` is a plain value for it, as an array is: the content, and the objects by their links. When an object is freed makes no difference to it, since nothing leads there any more.
- After `getMutable (ada)` has changed one, the others are the same as before. That holds only for links that are not equal to `ada`.
- **An invariant of a class cannot look through a link**, since the other object can change alone. What holds for several objects is in the contracts of functions that get the context.
- At first it only follows links in simple cases. Everything else is checked when the program runs.

## 8. What it costs

- **A context is for many objects, or for large ones.** A small one takes about 2 KB, and making and freeing it about 0.05 µs in a program, with pieces of 1 KB from `malloc`. With the settings of `@context`, it was 33 KB and 4 µs.
- Each use of a link is a comparison, where the prover cannot leave it out, and then a pointer. Each copy of a link changes a counter. Each object has a header of about 24 bytes.
- **Functions of `Shop` cannot follow its links**, since they only see the content. Such functions are `static` and get the `Context<Shop>`, as `connect` does.
- Circles stay until somebody cuts them or the context goes. In Rust, those of `Rc` stay for as long as the program runs.

## What was left out

- **A context as an argument for each map and list**, as with the allocators of C++. Each would have to keep it, and one that is forgotten puts memory into the wrong place.
- **A pool for one class.** Customers and orders that link to each other would be in two, and each function would need both.
- **Pointers that can be shared and changed.** Nothing could be proved about an object any more while anybody else has a pointer to it, and tasks would need a lock for each.
- **A check at run time who is changing an object**, as `Rc<RefCell<T>>` in Rust. Such a mistake is only found when it happens. Here the context says who can change what is in it, and the compiler checks that.
- **`remove`, and links that do not count.** This was the first proposal: a link was a place in a table and a number, and using one whose object was removed was an error. It needed 16 bytes, a look into the table for each use, and care by the program.
- **`WeakLink`**, a second kind that does not count, for circles. It would need the same table, for something that is rarely needed.

## Steps

1. **Done: `copy` in arguments and for arrays**, and the two facts of section 3. That helps without a `Context` too.
2. **Done: `Context` with a content**, `@context (shop)`, handing over, and the checks for what is copied in and out. All rules in `CLAUDE.md` about contexts and broken objects are changed with it. It comes before `SharedContext`, which is made from it. It was built in this order: the content with the checks, the block with `getUsed ()` and the limit, returning and replacing, fields of objects, which have one owner then, and `complete`. An object with a context and a text next to it cannot go through `complete`, since the text is in the memory of the block.
3. **Done: `Link`**, with `add`, `get`, `getMutable` and `contains`, and `Link<T>?`, in four parts:
   - **Done: the link itself.** A variable with a link is in an `@context (shop)` block for its context. A name for an object keeps others away from all objects of the context, but not from its content.
   - **Done: links in variables and arrays** outside of such a block (section 4). A function cannot return an array of them.
   - **Done: a link as a result for what is in a field**, as in `this.shop`. The caller knows of which context it is.
   - **Done: two objects at a time**, and loops over links that change what they lead to (section 4).
4. **`SharedContext` and messages** with a `Context` in them, in steps 2 and 3 of [threads.md](threads.md). **Done before that:** a task can have a `Context` for changes, and return one.
5. **What the prover knows** about links.

A content with maps of lists also needs arrays in arrays that change in place. The steps work without that.

The class `SharedContext` of the runtime, which is the global context, gets another name.

Before step 2, it was measured how much memory a small context takes (section 8), and checked that a context of CookMem can be freed by a thread that did not make it.

## Decided

1. **A context has one content**, and everything in it belongs to the context (section 1). Containers get no context as an argument.
2. **Nothing crosses the border of a `Context` without a `copy`** (section 2), until a real program shows that it gets in the way. So some texts are copied that would stay long enough.
3. **Links count** (section 4). An object is freed with the last link to it, and a link only leads to an object of its own context. Using one with another context is an error.
4. **There is no `remove`, and no `WeakLink`.** Circles stay until somebody cuts them or the context goes.
5. **`SharedContext` and messages are built from `Context`**, and `synchronized (Context<Shop> shop in shared)` gives the links too (section 6). The block of a writer makes its memory there.
6. **No type for memory that several tasks use without a lock for the data** (section 6). The global context stays the only one, and programs do not see it.
7. **No copy of a whole context at first** (section 5). A `PublishedContext` copies what it has, so it cannot have links until then.
8. **`Context` is built before `SharedContext`** (Steps).

Before that: there is only `copy`, and no `promote`. The names are `Context`, and `SharedContext` for the kind for several tasks, with `ReadWriteContext` and `PublishedContext` for many readers. `@context` without a name ends with its block, as today.

## Open

- A function that frees all to which no link leads from the content, circles too, and only when it is called. And a list of such objects in debug builds, to find links that were forgotten.
- Whether a `Link<Square>` can be used as a `Link<Shape>`, if `Square` inherits from `Shape`.
- Whether a `Releasable` can be in a context. With its last link it could be released. But when the context goes away, all of them would have to be, and the order is not clear.
- Going through all objects of one class without a list of them.
