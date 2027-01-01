# `Context` and `Link`: memory that moves, and objects that link to each other

**Status: a proposal.** Nothing here is built. The names `Context` and `SharedContext` are decided, and so is that `@context` without one stays as it is. The other decisions are at the end. The examples use
the syntax of [syntax.md](syntax.md), and names of the library that is still to come.

## The idea

In C++, a `std::vector<Customer*>` has many uses: the same customer is in a list and in a map, or objects point to each other. In Levain, each object that can change has one owner,
since proofs and tasks need that. So it can only be in one place.

**A `Context` is the one owner of many objects, and links are values that find them.**

| | `@context { ... }` | `Context<Shop> shop` |
|---|---|---|
| Name | none | a variable, a field or an element |
| Its memory goes away | at the end of the block | with its owner |
| Can go to somebody else | no, `promote` copies out of it | yes, as a whole and without a copy |

So there are three ways to keep an object, and a program takes the first one that is enough:

1. In a variable, a field or an array, as today.
2. In a `Context` of its own, if it is large and goes to another owner or another task.
3. In a `Context` with links, if several places need the same object, or objects form a graph.

## 1. A context has a content

```
class Shop
{
    HashMap<String, Link<Customer>> byName
    Link<Customer>[] sorted
}

Context<Shop> shop = Context<Shop> (Shop ())
```

**The content is one object, and all that it has is in the memory of the context**: its maps and arrays, with their texts. So nobody has to tell a map to which context it
belongs, and no map has a pointer to one. For a single map, the map is the content: `Context<HashMap<String, int64>>`.

- The first content is made in the memory of the context, as for a `SharedContext` in [threads.md](threads.md).
- `shop.getContent ()` reads it, and `shop.getMutableContent ()` changes it. Both give a part of `shop`, and not a copy.
- `Context<Shop> (Shop (), limit: 64MB)` sets a limit, as for `@context`. Its memory does not count for the context in which the variable is.
- `shop.getUsed ()` tells how many bytes it has.

## 2. Changing it: `@context (shop)`

```
@context (shop)
{
    shop.getMutableContent ().sorted.append (ada)
}
```

**The block makes `shop` the current context**, so all new memory comes from there. This is the rule of today: an object can only get new memory in the context where it lives.

- Without the block, it is an error of the compiler if something in `shop` could get new memory. The message says to write the block.
- What needs no memory needs no block, such as changing a number.
- A function can have the block itself. One without it says `keeps memory in shop`, and its callers need the block. The compiler finds that out, as today.
- **What comes from outside is copied in**, with `copy (name)`. Otherwise, a text in `shop` would be freed with somebody else's context. A literal needs no copy.
- **What goes out is copied too.** In the block `promote` does that, for the context around it. Outside of the block it is `copy`. Reading a text or passing it on copies nothing.
- At the end of the block, its variables are freed one by one, and `shop` stays.
- An `@context` without a name can be in it, for what is only needed for a short time. There, `promote` copies into `shop`.
- While the block runs, `shop` cannot be handed over or replaced.

If an exception leaves the block, `shop` stays as it is at that moment, as with any other object. Who wants all or nothing makes a new context and then replaces the old one:

```
Context<Shop> next = Main.readShop (path)
shop = next
```

The second line copies nothing and cannot fail. In a `transaction`, `complete` does the same.

## 3. Links

```
const Link<Customer> ada = shop.add (Customer (name: "Ada"))
shop.getMutable (ada).setCity ("Oslo")
print (shop.get (ada).getName ())
```

- **`add` puts an object into the context**, and gives a link to it. A new object is made there, so nothing is copied. An existing one needs `copy`. `add` needs new memory, and therefore the block.
- **`get (link)` and `getMutable (link)`** give the object itself.
- **A link is a small value**, as `int64` is. It can be copied, compared with `==`, be the key in a map, and be in as many places as needed. It has 16 bytes, where a pointer has 8.
- **Objects stay where they are**, also when others are added or removed. So finding one is a look into a table, and then a pointer.
- An object in the context can have links to others, also in a circle. There is nothing to free one by one, so circles are no problem.
- Objects of different classes can be in one context, and link to each other.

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
    @context (nfa)
    {
        nfa.getMutable (from).next.append (to)
    }
}
```

### Removing, and wrong links

`shop.remove (ada)` frees the object and all that it has. Links to it can still exist, and **using one is an error, and never somebody else's data**:

- Each place in the table has a number, which changes when its object is removed. A link has the number from when it was made.
- A link also knows its context. So one for another context is found in the same way.
- **Both are one contract**: `get`, `getMutable` and `remove` have `requires this.contains (link)`, and `add` ensures it for its result. So the prover can leave out the check where it can follow the links. All others
  stay, also in release builds.
- `contains (link)` is how a program asks.

There is no link that keeps its object alive. That would be a second owner, and circles would never be freed.

### Two at a time

```
shop.getMutable (ada).transferTo (other: &shop.getMutable (bob), amount: 30)
```

Both are parts of `shop`. As for two elements of one array today, the program checks that they are not the same, if the prover does not know it.

**The content and the objects with links are two separate parts.** So this works, although `shop` changes while its list is read:

```
for (const Link<Customer> customer in shop.getContent ().sorted)
{
    shop.getMutable (customer).addInterest ()
}
```

Going through the links of one object while another one changes does not, since it could be the same object. There, the links are copied first. They are only numbers, so that costs little.

## 4. Moving it

**A `Context` has one owner, and its name hands it over**, as for a `Closeable` in [syntax.md](syntax.md): with `return shop`, to a field, to an array, or to a task. The name is gone then. Nothing is copied, however large it is, and all
links stay right.

This needs one rule: **nobody outside can have a text or an array of `shop` when it goes.** Their counters have no locks, so two tasks would change the same counter. Section 2 takes care of that, since everything is
copied in and out. What only reads, without keeping anything, is over before.

A `Context` cannot be copied at first. The links in the copy would still belong to the first one, so `copy` would have to change each of them.

## 5. Several tasks

**There is one kind for one task, and one for several, and the type says which one it is:**

| | `Context<Shop>` | `SharedContext<Shop>` and the others of its kind |
|---|---|---|
| Who can use it | one task at a time. It can move to another one | several tasks |
| Getting memory, and counting | without locks, so it is fast | the same, while a task has the lock |
| Reaching what is in it | directly | only in a `lock` block |

`ReadWriteContext` and `PublishedContext` are of this kind too, for many readers. Nobody can take the wrong kind by mistake: a task that changes a `Context` keeps all others away from it, and the compiler checks that.

**The lock is for the data, and not only for the memory.** CookMem also has a context from which several threads can get memory at the same time, the `GeneralMemContext`. Levain uses it for the global context. As a type for programs it would promise too much:
getting memory would be safe, but two tasks could still change the same customer at once. So a lock for the data is needed anyway, and then the one for the memory is not.

A class that has such types as its fields can promise with `@shared` that several tasks can use it, see [threads.md](threads.md).

If one lock is too slow for many tasks, the data is divided: several `SharedContext`, each with a part of the customers. Each has its own memory, so the tasks do not meet there either.

**How a context gets to others:**

| | How |
|---|---|
| One task after the other | The context is handed over, to the task or through a `MessageQueue<Context<Shop>>` |
| Several that only read | It is lent to them as `const`, as any object is. Reading changes no counter |
| Several that also change it | It goes into a `SharedContext` |

**What [threads.md](threads.md) says about memory becomes one thing.** There, what is in a `SharedContext` has a context of its own, and so has each message. Both are a `Context` then. So a `SharedContext` can take one over, without a copy:

```
const SharedContext<Shop> shared = SharedContext<Shop> (shop)
```

```
lock (Context<Shop> shop in shared)
{
    shop.getMutable (ada).addInterest ()
}
```

- A `lock` block is an `@context (shop)` too. So memory for the object is taken and freed only by the one who has the lock.
- `lock (Shop content in shared)` is for the usual case, a content without links.
- A reader gets a `const` one and puts nothing into it, as decided there.

**That is also how memory gets to all tasks.** A context that is handed to a `SharedContext` in a singleton stays as long as the program, and every task can reach it. So nobody has to copy large data into the global
context, and `promote` needs no second form for that.

## 6. What the prover knows

- A `Context` is a plain value for it, as an array is: the content, and a table of objects by their links.
- After `getMutable (ada)` has changed one, the others are the same as before. That holds only for links that are not equal to `ada`.
- **An invariant of a class cannot look through a link**, since the other object can change alone. What holds for several objects is in the contracts of functions that get the context.
- At first it only follows links in simple cases. Everything else is checked when the program runs.

## 7. What it costs

- **A context is for many objects, or for large ones.** It takes at least some kilobytes, so nobody makes one for each customer.
- Each use of a link is a look into the table and two comparisons, where the prover cannot leave them out.
- **Functions of `Shop` cannot follow its links**, since they only see the content. Such functions are `static` and get the `Context<Shop>`, as `connect` does.
- A link to an object that was removed is found when it is used, and not when it is compiled. Lifetimes as in Rust would not find it either: programs use indexes for graphs there, which find even less, as an old index can give another object.

## What was left out

- **A context as an argument for each map and list**, as with the allocators of C++. Each would have to keep it, and one that is forgotten puts memory into the wrong place.
- **A pool for one class.** Customers and orders that link to each other would be in two, and each function would need both.
- **Pointers that can be shared and changed.** Nothing could be proved about an object any more while anybody else has a pointer to it, and tasks would need a lock for each.
- **Objects with a counter and a check at run time who is changing them**, as `Rc<RefCell<T>>` in Rust. A mistake is only found when it happens, and circles are never freed.

## Steps

1. **`Context` with a content**, `@context (shop)`, handing over, and the checks for what is copied in and out. It comes before `SharedContext`, which is made from it.
2. **`Link`**, with `add`, `get`, `getMutable`, `remove` and `contains`.
3. **`SharedContext` and messages** with a `Context` in them, in steps 2 and 3 of [threads.md](threads.md).
4. **What the prover knows** about links.

A content with maps of lists also needs arrays in arrays that change in place. Step 1 works without that.

The class `SharedContext` of the runtime, which is the global context, gets another name.

Before step 1, it has to be measured how much memory a small context takes, and checked that a context of CookMem can be freed by another thread than the one that made it.

## To decide

1. **A context has one content**, and everything in it belongs to the context (section 1). The other way is to give a context to each container.
2. **A wrong link is an error when it is used** (section 3), found by a number in each link, so a link has 16 bytes. With 8 bytes, a link for another context could be taken for a right one.
3. **Removing one object is possible** (section 3). Without that, a link could only be wrong by its context. But a server that runs for months needs it.
4. **`SharedContext` and messages are built from `Context`** (section 5), and `lock (Context<Shop> shop in shared)` gives the links too.
5. **No type for memory that several tasks use without a lock for the data** (section 5). The global context stays the only one, and programs do not see it. The other way is a third type, where getting memory needs no `lock` block.
6. **No copy of a whole context at first** (section 4). A `PublishedContext` copies what it has, so it cannot have links until then.
7. **`Context` is built before `SharedContext`** (Steps).

**Decided already:** the names are `Context`, and `SharedContext` for the kind for several tasks, with `ReadWriteContext` and `PublishedContext` for many readers. `@context` without a name ends with its block, as today.

## Open

- Whether a `Link<Square>` can be used as a `Link<Shape>`, if `Square` inherits from `Shape`.
- Whether a `Closeable` can be in a context. All of them would have to be closed when it goes away, and the order is not clear.
- Going through all objects of one class without a list of them.
