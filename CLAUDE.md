# Working on Levain

Levain is a language for code that AI writes. People review the key decisions and algorithms, not
every line. `README.md` says how to build and test it, and `docs_src/` describes the language as it
is now. This file has what they do not: the rules for changes, and where the language is going.

## Map

| File | What it does |
|---|---|
| `src/grammar.hpp` | Lexer and parser, as a class for cookcc-cpp. `src/levain_parser.hpp` is generated. |
| `src/constructors.cpp` | Makes a static function of each constructor, right after the parser |
| `src/module.cpp` | Module files, and the source files of a module |
| `src/git.cpp` | Gets modules from Git, and checks their hash |
| `library/system/` | The module `system`, written in Levain: `Iterator`, and `sort` and the like, `Integers` for `int64.parse`, and `Comparisons` for `compareTo` of numbers and texts. `src/system.cpp` has the sources. A new file goes into `CMakeLists.txt` too. |
| `src/style.cpp` | The spaces, after the parser |
| `src/type_checker.cpp` | Names, types, `const`, one owner for arrays that change, and the escape check |
| `src/public_checker.cpp` | What other modules can use, and what a public contract can speak of |
| `src/effect_checker.cpp` | Which exceptions a function can throw, `throws only`, `never` |
| `src/facts.cpp` | What callers know about a function besides its contract. Nothing after it looks into the body of a called function. |
| `src/broken_objects.cpp` | Which objects an earlier error can have left broken, and who can meet one, for `never errors` |
| `src/transaction_checker.cpp` | The first part of a `transaction` changes nothing from outside, also in what it calls |
| `src/reference_checker.cpp` | Nothing changes or goes away while another name still refers to it |
| `src/task_checker.cpp` | What a task calls counts, gets and frees nothing of others, and uses no singleton that can change |
| `src/borrow_finder.cpp` | Which names for texts do not have to count them. `findCounted` in `src/facts.cpp` needs that |
| `src/prover.cpp` | Turns checks into questions for Z3, a script for each class |
| `src/emitter.cpp` | Writes C++, as one file or as one for each few files of a module |
| `src/builder.cpp` | Runs the C++ compiler, and keeps the objects of modules by their hashes |
| `src/test_runner.cpp` | Runs the tests, several at once, and writes what comes out |
| `src/database.cpp` | What `levain query` knows, in SQLite, and its answers. Also the kept proofs |
| `src/trace.cpp` | Names and lines for the traces that a program writes as positions (`LEVAIN_TRACE`) |
| `skills/levain/` | How an agent works with Levain, and the pages of the guide. They are for agents without a compiler too, and `levain guide` shows the same. A change of the language goes in here too. `tests/guide.py` runs each program. An example in `examples/` needs a line in its `README.md`. A new page goes into `CMakeLists.txt` and the list in `overview.md`. |
| `src/coverage.cpp` | What the tests reach. The emitter chooses the places. |
| `src/messages.cpp` | How errors and the results of tests are written, for people and as JSON. Each error has a name such as `missing-const`, which `skills/levain/guide/messages.md` explains. |
| `docs_src/levain_lexer.py` | Colors for the documentation. A new word of the language goes in here too. |
| `runtime/levain_runtime.hpp` | What the generated C++ needs, on CookMem |
| `runtime/levain_trace.hpp` | Collects the calls that led to an error or an exception, and writes them. `lv::Origin` stays with a caught one |
| `runtime/levain_float.hpp` | `float16` and `bfloat16`, also for the literals in the compiler |

## Rules that must hold

- **A program does the same with and without proofs**, and in debug and release builds. A proof only
  removes a check that can never fail. Everything else is still checked at run time.
- **When in doubt, the prover says "not proved"** and the checker says no. A program that is rejected
  is an annoyance; a wrong proof is a bug that nobody sees.
- **A proof has to hold on every way out of a function**: a return, an exception and an error, and later also when a task
  is stopped. `design/ways-out.md` has what that means for contracts.
- **The prover treats arrays and objects as plain values.** That is right only because nothing changes while
  a second name for it is still used, which the type checker and the reference checker enforce. A new feature
  that allows it breaks the proofs.
- **Nothing outlives its `@context` block** without `copy`, which makes the copy where the value goes (`m_target`). Only what hands the copy on passes that place along (`handsOn`);
  a copy that only helps to calculate something stays in the current context. If it becomes an element of an array that somebody else has, only the array knows where (`Node::array`).
- **A text or an array lives as long as something counts it.** Parameters, and the elements of a loop that do not
  change, are only C++ references to what somebody else counts, and so are the names that `src/borrow_finder.cpp`
  finds. So nothing may replace it while they are used. The `freed/` tests report whoever still uses freed memory.
- **`Facts::counted` and `Facts::refilled` say what the generated C++ does**, for tasks later: which counters it changes of what
  it was given, and for what it gets or frees memory. So whoever makes the emitter or the runtime copy a text or an array
  somewhere else changes `CountFinder` in `src/facts.cpp` too. When in doubt, it counts.
- **An array that can change has its inner arrays for itself**, also those in fields of its elements. `checkNewElement` and each assignment need a new value or a `copy` (`canChangeOthers`, `isFresh`), and
  `lv::fill` makes a copy for each element (`lv::duplicate`). So `rows[i].append (x)` changes nothing else. A new way to put something into an array has to keep that.
- **A constructor is a static function that returns the object** (`src/constructors.cpp`, right after the parser). Each field is a variable with a `_` at its end until all have a value, and then
  they are moved into the new object (`Node::isMovedOut`), which is the variable `this`. So nothing after that knows objects that are not finished. The part of the base class is an
  object of its own, whose fields are moved out (`takeFromBase`). Therefore functions without a body have one in C++, which nobody can call: `requireNoVirtual` and `requireRelease` see to that.
  If that part is `Releasable`, it is handed over as a whole (`getHandedOver`), since otherwise its `release` would run at the end of the constructor.
  If it changes what an invariant reads (`m_breaksNew`), each use of the whole `this` checks the invariants, as in other functions, and a lost object counts as broken for its `release` (`lv::markBroken`).
- **An object of a class with `virtual` functions has one owner that can change it**, and is never cut off. In C++ it
  is in an `lv::Box`, and a parameter is a reference to the object itself.
- **For a function that others can replace, only what is written counts.** Its facts say that it can do all that its
  parameters allow, and each body is compared with what the replaced ones say.
- **`changes only` limits `Facts::changes`** of a function that others can replace (`updateVirtual`), and `checkChanges` in `src/facts.cpp` compares each body with it. So whatever a caller could see changing has to be in
  these facts, or nobody may rely on it, as on what is behind a lock.
- **A template is only checked with its types.** `Program::templates` has the ones without, whose nodes mean nothing
  yet. Each instance has nodes of its own, and is in `classes` or `functions` like all others.
- **What a template asks for is checked when all interfaces are known** (`requireLimits`): of a class, before its members, and of a function, before its signature. The interface is the `declaredType` of the type
  in the `template` line. Numbers, `char` and `String` have `Comparable` without a class (`isComparable`), and their `compareTo` is a call of `system:Comparisons` (`inferComparison`).
- **A lambda is a function of its own** (`Symbol::enclosing`), and what it uses are parameters that cannot change
  (`Symbol::isCaptured`). A function that takes lambdas is an instance for each of them, so nothing after the type
  checker knows lambdas.
- **Only the type checker knows `@implements`.** Each function of the class gets copies of the contracts that its interface
  has (`checkInterfaces`), and they are its own from then on. The functions of the interface itself are only in the C++ if
  values have it as their type (`Symbol::isUsed`). Then `Symbol::entries` says where each class goes on, and calls
  through the interface follow the rule above.
- **A loop through an iterator is the `while` that somebody could write** (`checkIteratorLoop`). The type checker
  rewrites it, so nothing after it knows such loops. The iterator has a name with `_`, which no program can have. With
  `&`, the name of the element is the element itself (`Symbol::isElement`), and only there can `next` move on and hand
  out a part (`Symbol::isStep`).
- **Releasing is a `try` with a `finally` that nobody wrote** (`checkRest`), around the rest of the block, and in `release ()` around
  its body for the fields. The variable is a `Symbol::isOwner`: it can be `const` and still changes at the end. An object has one
  owner, and `getHandedOver` says where it gets another one. Only there the emitter turns the releasing off. A class that only
  contains such objects gets `release` and `isReleased` as nodes that nobody wrote (`addReleasing`, `Node::isAdded`), and nothing after
  that treats them in another way, but for coverage, `levain query` and what is public.
- **An invariant of a class is a function that nobody wrote** (`Symbol::invariant`, called `invariant`). The prover assumes it
  when a function of the object starts, so it has to be proved or checked wherever the function ends, throws, or uses the
  whole `this` (`Node::isWholeObject`), and for new objects. Only the functions of the class can change what it reads
  (`requireOwnChange`). After an error, `isBroken` in the object says that nobody can rely on it any more (`lv::keep`).
- **The prover follows an exception from each call to each `catch` and out of the function** (`followExceptions`), with what
  the call can have changed before it and what it ensures for it (`NodeKind::EnsuresThrown`). A place that it could not follow
  is in `m_notFollowed`, and then all that the block changes is forgotten. The program checks an `ensures (throws X)` outside
  of all `try` blocks, after the invariants.
- **`release` and `isReleased` also run for a broken object** (`worksIfBroken`), so they do not know its invariants. Whatever
  they call that relies on them is checked there, since nobody checked it before.
- **`never errors` counts broken objects** (`BrokenObjects`). A function expects what it gets to be whole (`Facts::needed`), so
  a broken object comes from a singleton, from a function that hands one out (`Facts::handsOutBroken`), or from the block
  before a `finally`. A new way to get an object, such as a queue, has to be a source there.
- **A block that catches errors changes nothing from outside** but singletons (`requireInside`), since an error can stop it
  halfway. So what held before the block still holds after it. How much memory is left decides about some errors, so the
  result of such a function depends on more than its arguments. A `transaction` in the block is the exception: it can set variables
  from outside and give arrays more room, so the prover forgets these in the `catch`.
- **A `transaction` is a `try` around an `@context` block that nobody wrote** (`checkTransaction`), so nothing but
  `src/transaction_checker.cpp` knows it. `transaction (t)` declares `t` in the block around it
  (`declareTransaction`), as a `Let` in front of the statement. The block ends with the values for `complete`, which go to hidden variables around the
  `try`. An `if (t.isSuccessful ())` after it moves them, which cannot fail. A variable without a value (`isLater`) is an
  `lv::Later` in C++, and can only be used where it is in `m_present`.
- **`complete` moves a `Context` to its hidden variable**, and from there to its own (`checkKept`, `emitCompletion`). It has its own memory, so nothing is copied, and nobody
  has to release it.
- **`complete` hands a `Releasable` over in two steps** (`NodeKind::HandOver`): when all values are made, the copies get the duty to
  release, and at the end of the block the variables get it. Neither can fail. Whether something without a value from the start has
  to be released, only the program knows (`NodeKind::MustRelease`), so the prover must not believe that it is released.
- **Each check knows its kind of error**: in C++ as the class that it throws (`lv::IndexError`), and in the prover with
  `getKind`, for `never errors` after a `catch` for one kind. Both have to say the same. A new check needs one of them.
  Only code in `system` can name one, at a `requires` or a `check` (`Node::error`). `levain_for_tests` is the compiler with
  the classes of `tests/system` in that module, for tests of what only `system` can do.
- **A `return` cleans up before C++ returns** (`emitResult`), so an error in a `finally` or a `release ()` still finds the
  result, which is then freed, and released if somebody has to. C++ would lose it.
- **An exception has one name, and only its exact class is ever copied.** `throw` takes a new object, or the one of the
  innermost `catch` (`Node::isRethrown`, a `throw;` in C++), so nothing cuts off a part. What a function can throw is a
  set of `Thrown`: exact ones, and open ones that stand for all that inherit from a class, also later.
  `exceptionsNow` is what the program can throw as it is, and only for finding exceptions that are not public.
- **A `tasks` block is a `try` around an `@context` block that nobody wrote** (`isTasks`), whose `finally` waits for the tasks
  (`NodeKind::Join`). What is released in the block waits before that too, with a `Join` that is added (`Node::isAdded`) and
  tells of no errors.
- **`tasks within limit` is a `try` around the `tasks` block that nobody wrote** (`checkLimit`, `isLimited`). When the time is over, the block ends with a `TimeoutError`, which only this `catch` can name,
  and which makes the `TimeoutException`. So all rules for a block that catches errors hold. Only the thread of the block looks at the time, where it waits (`Waiter::findTarget`), and it stops its tasks as after a failure.
- **Nothing locks for a task.** So the reference checker keeps others away from what a task changes until its `get ()`, and
  `src/task_checker.cpp` needs `Facts::counted` and `Facts::refilled` to be complete. Whoever starts a task makes and frees its
  arguments. Only the global context can be used by several threads at once (`GlobalContext`, with the
  `GeneralMemContext` of CookMem), and it is made at its first use.
- **A task can use the memory and counters of a `Context` that it was lent for changes** (`checkContext` in `src/task_checker.cpp`), since all of these are in the context.
  `Facts::outside` says what a function also counts or gets elsewhere. Meanwhile, nobody makes memory there and nobody has a part of it that counts there, which only callers can see (`Facts::lent`, `requireNoPart`).
- **What a task does counts at its `start` for the prover**, since nobody can look before its end. But what it ensures is only
  true after `get ()` (`m_ensured`), since it can end with an error.
- **The exceptions of a task come out of its `get ()`**, and not of the call at its `start`. So whoever asks what a piece of code can throw
  uses `getThrowing`, and not `getCalled`. The reference checker makes sure that no way through the block loses one (`requireGets`).
- **A stop is an `lv::Stop` that only the runtime catches**, at the end of the task, or of the `tasks` block in which another task has
  failed. It can come from each place that waits (`canWait`, `Facts::waits`), so a new way to wait has to be known there, and has to
  use `lv::Waiter`. It is an error for all that the program leaves halfway: `lv::keep`, and `BrokenObjects`. What
  a user wrote in a `finally`, and each `release ()` with what it ensures, and each `isReleased ()`, is `lv::Protected` if it can wait.
- **An error while a task stops gets past each `catch`** that the stop would have passed (`lv::isPassedByStop`), so `never errors`
  counts it (`findErrorInStop`, `Facts::errorsInStop`).
- **`lv::Awake` counts the threads that can go on by themselves**, to notice when all tasks wait for each other. Who waits without a time limit in
  `lv::Waiter::waitUntil` is not counted, and whoever wakes it counts it again in the same step. Time limits that cannot end the wait do not count (`canStop`). So a new way to wait has to go through `waitUntil`,
  and a thread that waits for something else, such as I/O or for who makes a singleton, stays counted. Before each statement that can wait, the emitter notes its line (`lv::waitsAt`), and a function
  that can wait gives its caller the old one back (`lv::WaitingCall`). A `tasks` block knows its own, for the waits at its end.
- **`lv::Turns` chooses the order of tasks for `levain test --schedules`.** Only who has the turn runs, so nobody may give it away with a mutex of the runtime. Each new step that other threads can see needs a
  `Turns::pass ()` in front of it, before it locks anything, and each new lock that is held while the program runs has to be a `TurnMutex` or use `Turns::waitFor`. The time comes from `Turns::now ()`. Nothing may depend on an address, or the same number gives another order.
- **A `@parallel` loop is an ordinary `for` for the prover and the reference checker** (`isParallel`). That is right since no round sees what another one does: `requireInside` and the reference checker keep
  rounds away from what is outside and from other elements, and `checkRounds` from counters, memory, singletons and waiting (`findRoundFacts`). After an exception, other rounds can have run too, so nobody
  may rely on other elements then, which the prover forgets anyway. Only the emitter and `lv::runRounds` know that each part is a task. The loop waits, so it is in `canWaitItself`.
- **A `synchronized` block is a block with a `Context` that nobody wrote** (`checkLock`), and an `@context` block for it. So all rules for a `Context` hold for what is in a `SharedContext`, and nothing else has to know it.
  The variable has an unknown value (`NodeKind::Locked`), since others can have changed it. In C++ it is a reference into the `SharedContext`, which is always `const` in Levain and never in C++. `Locked` counts as a place that can wait,
  and `requireNoWait` in `src/task_checker.cpp` keeps all such places out of the block. So each new way to wait has to be in `canWait`. `never waits` is checked with the same function, and is all that a `virtual` one is known for. What others see of a lock is in `Symbol::locks` and `Symbol::changesLocked`,
  which go through calls and replaced functions. A `when` is a small block of its own between `Locked` and the `@context` block (`NodeKind::When`), which can only read, and which the prover
  takes as a fact. With several objects, there is a `Locked` for each, and no `@context` block. `lv::take` locks them by their addresses, and nothing else may take a second lock. A stop can come from there, and nothing is broken by it, so the emitter writes it outside of the `try` of the change.
- **New memory only goes into an object of the current context.** `Symbol::getsNewMemory` says which parameters can get some, and
  `Symbol::kept` which other arguments stay in them. `returned` and `returnsNewMemory` say the same for the result. All four are only known when all functions are checked
  (`findPlaces`). Then a `copy` in an argument gets its place (`findContext`), and each call is checked. Before that, `regionOf` takes each
  result for new, and only reports what stays wrong in any case (`canLiveLonger`). When in doubt, it is new memory.
- **What is in a `Context<T>` belongs to it alone**, since it can go away at any time. It is a class of `system`, but its memory and its border are the compiler's:
  `findHome` finds the context that a place is in, whose values have `INSIDE_REGION`. `Symbol::comesFrom` says which arguments and contexts something can have a part of, also
  if it is new otherwise, which `kept` and `returned` do not. So a new way to put one value into another has to go through `requireOutlives` or `addSources`. What is made in an `@context (shop)`
  belongs to `shop` (`newAt`), and the block counts as memory that is taken there (`getNamedContext`), for tasks. In C++ it is an
  `lv::NamedMemory` next to the content, and the `freed/` tests stop if something of it is left at its end. `return` and `=` hand it over
  (`requireNewContext`, `getHandedOver`), and so does a new object for its fields (`giveContext`). An object with one in a field follows the same rules
  (`holdsContext`), and each field is a context of its own (`symbolOf`). For what a function hands out, nobody knows in which one it is
  (`findInside`, `requireKnownHome`). Whatever can replace one is in `Facts::replaced`, since a text of the old one must not be used then.
- **`SharedContext.from (shop)` is a new object that takes a `Context` as its field** (`inferShared`), as each object with one in a field. So all rules for handing one over hold, and nothing else knows it.
- **A message is a `Context<Message<T>>`**, which `send` gets as a new one (`wrapMessage`) and moves into the queue. If `T` is a `Context` itself, it is that one (`getMessageOfContext`), and `send (shop)` hands it over (`getSent`).
  A loop over a queue is a `while` with a `waitForMessage ()` that nobody wrote (`checkQueueLoop`). That one takes the message out, and the thread keeps it until the next line gets it with `memoryTake`, so nothing may come between these two.
  What comes out can be a copy of a broken object, so `BrokenObjects` has it as a source (`isSharedCall`). `send` and `waitForMessage` wait in `lv::Mailbox`, and who is stopped there after it was woken wakes the next one.
  For transactions, contracts and conditions, a queue counts as something that is locked and changed (`Symbol::changesLocked`).
- **A `ReadWriteContext<T>` is a `SharedContext<T>` for all but two places** (`isSharedType` holds for both): its lock is an `lv::ReadWriteMonitor`, which readers have together, and `checkReading` in
  `src/task_checker.cpp` makes sure that no reading block, and no `when` of one, counts something in it (`findBlockFacts`, as for the rounds of a `@parallel` loop).
- **Who reads a `PublishedContext<T>` has a version and no lock** (`isVersion`, `lv::Version`), so that `Locked` does not wait (`canWaitItself`), and the emitter takes the version after all locks and the `when`. Who changes it has an
  `lv::PublishingLock`, which makes the copy after the `when`, and publishes it in its destructor if no exception leaves the block. So nobody ever meets a broken one, which the prover knows. `checkReading` holds for its readers too, and for each `when`, which looks at the version of the others.
- **An `Atomic<T>` counts as a queue that nobody waits for** (`isSharedCall`), so transactions, contracts and conditions treat it as one. Only `atomicGet` changes nothing. Its number is an `lv::Atomic` next to the field, which has
  the value from the start, and the prover knows nothing about it.
- **A `wait` is an `if` for each `case`** (`checkWait`), behind a call that waits and says which one it is (`memoryWaitFirst`), so nothing after the type checker knows it. `lv::Mailbox::waitForFirst` stands in the line of
  each queue at once, and wakes the next one there if it was woken for a message that it does not take.
- **`@shared` only limits a class** (`requireShared`, and `getUnshared` in `src/program.cpp` for the reason). Nothing else relies on it yet. A new type with a lock of its own has to be known there.
- **A `copy` of an `@immutable` object shares its arrays if they are in the same context** (`requireImmutable`, `getChanging` in `src/program.cpp`, `lv::share`, `shareTo` for plain objects in it, and `lv::countObject` for one in a box). That is right since nothing in it
  can change, and since a class below it has to be `@immutable` too. Everywhere else, a `copy` of an array has elements of its own. For `CountFinder`, such a copy counts as one of a text does (`holdsTexts`). A new type that can
  change although it is `const` has to be known in `getChanging`.
- **A `Link<T>` is a counted pointer of one context** (`TypeKind::Link`), and behaves as a text nearly everywhere. But its counter is always in its context, so a `copy` of one only counts, and checks
  that it is for the same context (`copiesLinks` in the prover, `copyTo` in the runtime). Outside of the block of its context, only a variable
  for nothing but links has one (`canHaveLinks`, `describeInside`), if it is declared after the context. `Symbol::comesFrom` says of which contexts, and until its block ends, nobody replaces or hands these over (`requireNoLinks` in
  `src/task_checker.cpp`). An array in it has memory outside, so a `copy` for it only counts the links, without a check (`Node::isCounting`). A function can return a link of a context in a field of a parameter, and
  each caller looks for that field in its argument (`addContextsOfFields`), so it knows the place. An object without links is freed at the
  next `memoryClean`, `memoryAdd` or `memoryGetMutable`, and nowhere else. All three count as a change of `Symbol::linked`, which stands for all objects that links lead to, next to the field `content`.
  So whoever frees or changes one somewhere else has to say so in `changesLinked`. In a statement and in a loop, these objects are
  apart from the content (`findContextPart`, `isApart`), and from each other if their links differ: `findLinkPairs` has what the prover or the program compares. The values of these objects are unknown to the prover at each `get`. Which
  classes a holder of links can hand out is found by type (`findLinked`).
- The parser uses `ecs` tables: the compressed ones of CookCC 1.0 make parsers from cookcc-cpp loop
  forever.

## Decisions about the language

- C and C++ are the model, with the names of Java and a little from Rust.
  `docs_src/getting-started/ideas.rst` has the ideas behind the language. `design/syntax.md` has all decisions.
- One statement on each line, also in examples. Opening braces go on their own line. Indent by 4
  spaces, never with tabs. The compiler enforces the style.
- What is not `const` can change, and a call marks it with `&`. A missing `const` is an error.
- The compiler infers facts, and people write limits. So exceptions are never declared, but `throws only`
  enforces them.
- **What other modules read or set goes through getters and setters**, such as `getMessage ()`, and not through public fields, above all where
  that costs nothing. A public field needs a reason. Within a module AI decides, and a field is fine.
- Tedious to write is fine, since AI writes it. Tedious to read is not.
- No implicit conversions, not even safe ones. No hidden copies. `null` only for a `T?`. No preprocessor.
- A call that can throw looks like any other one. It is a statement of its own, or a whole value.
- Exceptions are expected. Errors are mistakes and end the task, unless a `catch (const Error error)` keeps it going.
- An exception inherits from `Exception`, and only its name ends in that. Names that end in `Error` are for errors.
- A function of an interface is marked with `@overrides` (`checkMarks`), and one of a base class with `override`, which also makes it `virtual`.
- Lambdas are one expression. Longer ones are named local functions.
- A program starts with `static const int32 main (const String[] arguments)`. There is no shorter form, also in examples.

## Tests

Every change to the language needs programs in `tests/`: one that works in `run/`, and one for each new
mistake in `wrong/`. A change to the prover also needs programs in `prove/` that it must *not* prove.
Look at the difference after `LEVAIN_UPDATE_GOLDEN=1`; do not just accept it.

## Next

The steps at the end of `design/syntax.md`, and those of `design/modules.md` within them. The first
five are done: the new form of what exists, facts in place of bodies, passing without copies, freeing
single objects with counted references, and `?:`, bit operations, `enum`, `switch` and what arrays can do.
Singletons are done too, and so are `float16` and
`bfloat16`. So are modules with `import`, `public` and dependencies with `path`, tests with `@test`, `check` and
`levain test`, also with coverage, debug builds that compile only what changed, the database with `levain
query`, kept proofs, dependencies from Git, inheritance, templates with types, constants and interfaces that they ask for, `T[SIZE]`, lambdas,
what arrays can do with them, interfaces with `@implements` or after the `:` of a class, loops through
iterators, `char` with `text.chars ()`, `Releasable`, and `transaction`. Of tasks, `tasks`, `start`, `get ()` and `stop ()` are done, and
so are the locks, queues, `Atomic` and tests with chosen orders. Cheap tasks wait for files and the network (`design/threads.md`). The first three steps of `design/agents.md` are done: the guide, its examples, and messages with names and as JSON. `@immutable` is done too. Next is step 9 of
`design/syntax.md`: libraries.

After them:

1. Proved specialization (`specialize sum<int32>` with `proves same_as sum`)
2. Going over a context limit as an exception that can be caught
3. Configurations of a module (`design/modules.md`) in place of `@config` and `@when`, and `@asm`. All three are parsed
   but not supported

`design/contexts.md` has `Context` and `Link`, for cyclic data and for memory that moves. Its decisions are made and listed at its end, such as that links count, and that `Context` is built before `SharedContext`, which takes the place of `Locked`. What is still open is below them. `design/rust.md` compares Levain with the main features of Rust, which are the goal, and lists
what else is missing.
