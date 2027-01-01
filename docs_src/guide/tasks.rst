Tasks
=====

A task is a call that runs at the same time as the code after it. ``start`` starts it, and ``get ()`` waits for its result:

.. literalinclude:: ../../tests/docs/tasks.lev
   :start-after: // [idea]
   :end-before: // [idea end]
   :dedent: 4

``Task`` belongs to the module ``system``, so a file that names it has ``import system:Task``. ``Task<void>`` is one without a result.

- **A task never outlives its** ``tasks`` **block.** The block waits for all of them, whichever way the program leaves it. So a
  task can use what is around the block without a copy.
- **Nothing changes while somebody else can see it.** Two tasks can read the same array. If one of them changes it, nobody
  else can use it until the end of that task. The compiler checks this, so there are no data races.
- Each task has a thread and a :doc:`context <memory>` of its own.

What a task gets
----------------

.. literalinclude:: ../../tests/docs/tasks.lev
   :start-after: // [lent]
   :end-before: // [lent end]
   :dedent: 8

- ``ada`` **is lent to the task** until ``deposit.get ()``. Before that line, ``print (ada.balance)`` is an error of the compiler.
- **A task without a name** has no ``get ()``, so ``alan`` is lent until the end of the block. It cannot have a result.
- What only is read can be read by everybody, but nobody can change it until the end of the task.
- Numbers are copied, so they are not lent.
- An object or a text has to live as long as the task. So it is declared outside of the block or directly in it, and not in a
  loop there. In a loop, give the task a ``copy``.

What a task cannot do
---------------------

The memory and the counters of a :doc:`context <memory>` belong to one task, and need no locks for that reason. That has two
results:

- **A task keeps a** ``copy`` **of what it was given.** To return ``account.owner`` counts one more name for the text:

  .. literalinclude:: ../../tests/docs/tasks.lev
     :start-after: // [copy]
     :end-before: // [copy end]
     :dedent: 4

  Whoever starts the task can also give it a copy, as in ``start Main.sort (copy (names))``.
- **It cannot loop over the** ``chars ()`` **of a lent text**, over a lent object with an :doc:`iterator <iterators>`, or call a
  ``virtual`` function of a lent object, since these can count one more name too. Give the task a copy for that.
- **It cannot make a lent array longer, or replace a text in a lent object.** Its elements and numbers can change. For
  all else, return something new, or give the task a ``Context``.

Also:

- It cannot use a :doc:`singleton <memory>` that can change. ``const`` ones are fine, also with a ``SharedContext`` in them.
- It cannot return something that has to be :doc:`released <releasing>`.
- It cannot throw if it has no name, see below.
- The limit of an ``@context`` block around it does not count what it needs.

A ``Context`` for a task
------------------------

A :doc:`Context <memory>` has memory and counters of its own. So a task can do everything with one that it was lent with ``&``, and it can return one
that it has made:

.. literalinclude:: ../../tests/docs/tasks_contexts.lev
   :start-after: // [contexts]
   :end-before: // [contexts end]
   :dedent: 4

Nothing is copied, however much is in it. So this is the way to build something large in several tasks. While the task has the context, nobody else can use it:

- **The block around the** ``start`` **cannot be an** ``@context`` **for it**, since others would take memory there at the same time.
- **Nobody has a** ``Link`` **of it in a variable.** Put what needs such links into a block of its own before the ``start``.
- **No other argument can be a part of it.** Use ``copy`` for a text of it, and let the task look for its links in the context.

The first and the last rule also hold for a function that starts such a task, and the compiler tells its callers.

An object with a ``Context`` in a field can be lent too, if the task only makes memory in that context. It cannot be the result of a task yet.

An object that several tasks change
-----------------------------------

A ``SharedContext`` has an object and a lock. Only a ``synchronized`` block reaches the object, and only one task at a time is in such a block:

.. literalinclude:: ../../tests/docs/shared_contexts.lev
   :start-after: // [lock]
   :end-before: // [lock end]
   :dedent: 4

- **Nobody can forget the lock**, since there is no other way to the object.
- ``const`` **in front of the type means that the block only reads.** For now, the others wait all the same.
- **Nothing gets in or out without a** ``copy``, as for each ``Context``. What the block makes is in the memory of the ``SharedContext``.
- ``synchronized (Context<Account> context in shared)`` gives the whole ``Context``, for objects with a ``Link``.
- **A** ``SharedContext`` **is always** ``const``, although what is in it changes. So several tasks can have it, and a ``const`` object can have one
  in a field. A function that changes what it locks is called on a line of its own.
- Between two ``synchronized`` blocks, others can change the object. So the prover forgets what it knew, and no contract can use a function with a ``synchronized`` block.
- A :doc:`transaction <transactions>` can read one and not change it, since nobody would undo that.

**Nothing can wait in a** ``synchronized`` **block**: no ``get ()``, no ``tasks``, no other ``synchronized`` block, and no function that could do that. So locks are short, and no two tasks can
wait for each other. ``levain facts`` shows which functions can wait, and for what. A ``virtual`` function or one of an interface counts as one that can
wait, unless it says ``never waits``. The first call of a singleton can wait too, since another task may be making it. So it comes before the block:
``const Settings settings = Settings.getInstance ()``.

**An error in a block that can change the object leaves it broken.** Each later ``synchronized`` block is an error then, since nobody knows how far the change came.
An exception leaves it as it is, with its invariants checked. So a function with a ``synchronized`` block cannot promise :ref:`never errors <never-errors>` yet.

Waiting for something
~~~~~~~~~~~~~~~~~~~~~

With ``when``, the block only starts when a condition holds:

.. literalinclude:: ../../tests/docs/shared_contexts.lev
   :start-after: // [when]
   :end-before: // [when end]
   :dedent: 4

- **Nobody has to wake the task up.** While it waits, others have the lock. It looks again whenever somebody has changed the object.
- **The condition is known in the block**, also for proofs.
- It follows the rules of an ``invariant``: it changes nothing, prints nothing and cannot throw. It has to look at the object, since only that can change
  while the task waits.
- **A task can be stopped there**, as at a ``get ()``. It also ends with an error if somebody leaves the object broken.
- If nobody ever makes the condition true, the task waits forever, or until it is stopped.

``when`` is a name everywhere else.

Two objects at once
~~~~~~~~~~~~~~~~~~~

Who needs two objects takes both with one ``synchronized`` block. More than two work too:

.. literalinclude:: ../../tests/docs/shared_contexts.lev
   :start-after: // [two]
   :end-before: // [two end]
   :dedent: 4

- **The order does not matter.** The program always takes them in the same order, so two tasks that transfer in opposite directions never wait for each other forever.
- **Each object is locked once.** If two of them are the same one, that is an error.
- With ``const`` in front of a type, that object is only read, and an error in the block does not leave it broken.
- ``when`` can look at any of them, and the task looks again when one of them has changed.
- **Nothing goes from one to the other without a** ``copy``. What the block makes is in the memory of the task, since there can only be one current context. For a function that
  makes memory for one of them, lock the whole ``Context`` and say which one is meant, with ``@context (from)`` around the call.

From a ``Context`` that is ready
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

One task can prepare a :doc:`Context <memory>`, without any lock, and then share it with others:

.. literalinclude:: ../../tests/docs/shared_contexts_from.lev
   :start-after: // [from]
   :end-before: // [from end]
   :dedent: 8

Nothing is copied, however much is in it, and links in it still work. The name ``shop`` is gone after that, and nobody else may still have a part of
it, so only a ``synchronized`` block reaches it from then on. A limit of the ``Context`` stays. The other direction does not exist, since others can still have ``shared``.

Something that all tasks can reach
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

A :doc:`singleton <memory>` with a ``SharedContext`` is the way to something that all tasks can reach:

.. code-block:: levain

   synchronized (Statistics all in Shared.getInstance ().statistics)
   {
       all.countRequest ()
   }

Many readers
~~~~~~~~~~~~

In a ``SharedContext``, only one task at a time reads the object. That is right for short blocks. If many tasks read for long, take a ``ReadWriteContext``, with the same ``synchronized`` block:

.. literalinclude:: ../../tests/docs/read_write_contexts.lev
   :start-after: // [read]
   :end-before: // [read end]
   :dedent: 4

- **With** ``const``, **a block waits only for one that changes the object.** Without it, the block has the object alone.
- **Nobody waits forever.** A task that waits to change the object goes before new readers, and after it, all readers that wait go on. Those who change it go in the order in which they came.
- **A block that only reads counts nothing in the object**, since others read it at the same time. So a function that gets a part of the object and keeps a name for it
  needs a ``copy``, and the compiler says where.
- Everything else is as for a ``SharedContext``, also ``when``, several objects at once, and ``ReadWriteContext.from (shop)``.

Readers that never wait
~~~~~~~~~~~~~~~~~~~~~~~

For what nearly everybody only reads, such as settings, there is the ``PublishedContext``. Who changes it changes a copy, and the end of the block publishes that one:

.. literalinclude:: ../../tests/docs/published_contexts.lev
   :start-after: // [publish]
   :end-before: // [publish end]
   :dedent: 4

- **A reader gets the last version that is finished**, also while another task is in the middle of a change. It keeps that one until its block ends, and the next block can get a newer one.
  So a function that only reads one can promise ``never waits``, and can be called in another ``synchronized`` block, or in a ``@parallel`` loop.
- **After an exception or an error in the block, the copy is gone**, and the version from before stays. In the other two kinds, what an exception leaves halfway stays as it is.
- Those who change it wait for each other, and can have a ``when``. A reader has none, since it never waits.
- With several objects in one block, each is published by itself. So a reader of two can get a new version of one and an old version of the other.
- **Each change copies the whole object**, and needs memory for that. It cannot have links, since those of a copy would still lead to the old version.
- As in a ``ReadWriteContext``, a block that only reads counts nothing in the object, and no ``when`` does, since there is no copy before it holds.

Which one to take:

.. list-table::
   :header-rows: 1
   :widths: 25 25 25 25

   * - Type
     - Who reads waits for
     - Who changes it waits for
     - Good for
   * - ``SharedContext``
     - everybody
     - everybody
     - Short blocks. The normal choice.
   * - ``ReadWriteContext``
     - who changes it
     - everybody
     - Long reading, and few changes
   * - ``PublishedContext``
     - nobody
     - others who change it
     - Settings and tables that everybody reads

Single numbers
~~~~~~~~~~~~~~

For a counter or a flag, an ``Atomic`` is enough, which needs no lock. It is for whole numbers and ``bool``:

.. literalinclude:: ../../tests/docs/atomic_numbers.lev
   :start-after: // [count]
   :end-before: // [count end]
   :dedent: 4

.. list-table::
   :header-rows: 1
   :widths: 40 60

   * - Function
     - What it does
   * - ``get ()``, ``set (value)``
     - Reads it, or sets it
   * - ``add (number)``
     - Adds a number. If the sum does not fit into the type, it is an error, and nothing changes.
   * - ``getAndAdd (number)``
     - The same, and gives the number from before, so that each task gets another one
   * - ``compareAndSet (expected: 1, value: 2)``
     - Sets it only if it still has the expected value, and says whether it did

Each of these is one step, and all tasks see all changes in the same order. **Two steps after each other are not one**, since another task can come in
between. So take a ``SharedContext`` if two numbers have to fit together.

As for a ``SharedContext``, no contract can look into it, and a :doc:`transaction <transactions>` can read it but not change it.

A class that several tasks can use
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

``@shared`` in front of a class promises that several tasks can use the same object at once. The compiler checks it:

.. literalinclude:: ../../tests/docs/shared_classes.lev
   :start-after: // [shared]
   :end-before: // [shared end]

- **Each field is** ``const``. So it is a value that nobody can ever change, or something like a ``SharedContext``, which has a lock.
- A field that refers to somebody else's object is an error, but for a singleton that cannot change. So is something ``Releasable``.
- **It is only a limit, as** ``never throws`` **is, and adds no lock.** ``levain facts`` shows for each class whether it could have it. With ``@shared``, a change that breaks this
  is found in the class itself.
- A class that others inherit from, and an interface, need it before an object of theirs can be in such a class. Then all that inherit from it or implement it need it too, since an
  object could break the promise otherwise.
- In a template, it is checked for the types that are used.

``get ()``
----------

Each task has at most one ``get ()``, since the result is handed over there. So it cannot be in a loop if
the task was started before that loop.

The memory of a result stays until the end of the block, so nothing is copied. So do the arguments of that task, since the result
can have parts of them. A long loop that gets texts, arrays or objects from its tasks has a ``tasks`` block in each round. For numbers, and for tasks without a result, that is not needed.

What a task ``ensures`` is known after its ``get ()``, as after a call. Without a ``get ()``, nobody knows it, also not after the block.

Handing data from task to task
------------------------------

A ``MessageQueue`` takes messages from some tasks and gives each to one other task, in the order in which they were sent. Here four workers share the
lines of a text:

.. literalinclude:: ../../tests/docs/message_queues.lev
   :start-after: // [pool]
   :end-before: // [pool end]
   :dedent: 4

Each worker has a loop over the queue. It waits while the queue is empty, and ends when the queue is finished and empty:

.. literalinclude:: ../../tests/docs/message_queues.lev
   :start-after: // [worker]
   :end-before: // [worker end]
   :dedent: 4

- **There is always a maximum**, so a fast sender cannot fill the memory: ``send`` waits while the queue is full.
- **Each message has memory of its own**, which goes from one task to the other and is freed after the round of the loop. What is there already needs a
  ``copy``, as in ``send (copy (job))``. A new object such as ``Job (copy (line))`` is made there, and only the line is copied.
- **A** ``Context`` **goes as it is**, without a copy, through a ``MessageQueue<Context<Shop>>``. ``shops.send (shop)`` hands it over, as a ``return`` does, and
  the name is gone. Whoever receives it has it alone: ``Context<Shop> shop = shops.receive ()``.
- ``receive ()`` gives one message, as a copy. If the queue is finished and empty, it throws a ``QueueFinishedException``.
- **After** ``finish ()``, **a** ``send`` **is an error**, also for a task that waits in one. So call it when all senders are done, for example after
  their ``tasks`` block.
- **A task can be stopped** while it waits in ``send``, ``receive`` or a loop. Its message is freed then, or stays in the queue for others.
- A ``MessageQueue`` is always ``const``, as a ``SharedContext`` is, and has one name.
- As with a ``SharedContext``, no contract can speak of what is in a queue, a :doc:`transaction <transactions>` cannot use one, and nothing in a ``synchronized``
  block can wait for one.
- If nobody sends any more and nobody calls ``finish ()``, the receivers wait forever, or until they are stopped.

Take a queue if data moves from one task to another, and a ``SharedContext`` if several need the same data.

Waiting for several queues
--------------------------

``wait`` takes a message from whatever queue has one first, and does what its ``case`` says:

.. literalinclude:: ../../tests/docs/wait.lev
   :start-after: // [wait]
   :end-before: // [wait end]
   :dedent: 4

- **One** ``case`` **runs, for one message.** If several queues have one, the first ``case`` in the source is taken. So put first what matters most, such as
  an order to stop.
- **A** ``case`` **ends by itself**, and does not go on with the next one as in a ``switch``. So ``break`` in it is an error, since it could also mean the loop
  around it. ``return`` and ``continue`` are fine.
- ``case within`` comes last, and runs if nothing has come in that time. With ``Duration.seconds (0)``, nothing waits at all. As the only ``case``, it
  just waits for the time.
- **A queue that is finished and empty is left out.** If all are, and there is no ``case within``, the ``wait`` throws ``QueueFinishedException``.

Exceptions
----------

**An exception of a task comes out of its** ``get ()``, as if the call was made there:

.. literalinclude:: ../../tests/docs/tasks.lev
   :start-after: // [throw]
   :end-before: // [throw end]
   :dedent: 4

After that, the task has ended too, so ``account`` can be used again.

- **No exception gets lost.** If a task can throw, each way through the block that ends normally has to call its ``get ()``, also one with
  a ``return``, ``break`` or ``continue``. Otherwise the compiler says where it is missing. In a ``switch``, call it before or after, and
  not in each ``case``.
- A ``get ()`` in a ``finally`` does not count for a ``return`` in its ``try``, so call it before the ``return``.
- **A task without a name cannot throw**, since nobody could call its ``get ()``. It catches its exceptions itself.
- If another exception leaves the block first, the block stops all tasks and waits for them, and only that exception goes on.
- A ``catch`` in the block goes on there. So if it can get something else before the ``get ()`` of a task that was started in its ``try``,
  that is a mistake too. Put the whole ``tasks`` block into the ``try`` instead.
- As with each call that can throw, the ``get ()`` is a statement of its own, or a whole value.

Errors
------

**An error in a task comes out where somebody waits for it**: at its ``get ()``, or at the end of the block. There a ``catch`` can
get it, as :doc:`usual <exceptions>`. A ``catch`` around the ``start`` does not.

If several tasks end with an error and nobody has called ``get ()``, the first one that was started counts. If no ``catch`` gets it,
the messages of the others are written too, also those of tasks in tasks.

**An error in a task ends the whole block**, unless a ``catch`` gets it at the ``get ()`` of that task and goes on. So as soon as the block waits for
anything else, it stops the other tasks, and the error comes out at its end. No ``catch`` in the block gets it on the way there. The
``get ()`` of another task is something else too, even if that one has failed as well.

.. _parallel-loops:

Loops whose rounds run at the same time
---------------------------------------

With ``@parallel``, the rounds of a loop through an array are divided among several tasks:

.. literalinclude:: ../../tests/docs/parallel_loops.lev
   :start-after: // [interest]
   :end-before: // [interest end]
   :dedent: 4

The line after the loop runs when all rounds are done. Nothing that one round does can be seen by another one, and the compiler makes sure of that:

- **A round changes its own element and nothing else from outside.** It can read what is around the loop, but not the other elements. So a sum is not a loop of this kind.
- It can change numbers in its element, but not its texts and arrays, since their memory belongs to all. What a round makes for itself is gone at its end.
- It cannot ``break`` or ``return``, and the loop has no ``invariant``, since the rounds have no order. ``continue`` works.
- It cannot wait for something, so there is no ``synchronized`` block but to read a ``PublishedContext``, no ``tasks`` block and no other ``@parallel`` loop in it, also not in what it calls. It cannot ``start`` a task
  in a block around the loop either.

The loop itself waits for its rounds. So it cannot be in a ``synchronized`` block, or in a function that ``never waits``.

The array is divided into at most 16 parts, and the same parts on each computer. **Each part goes on until its first exception**, and the other parts are
not stopped by it. Of several exceptions, the one of the first part comes out of the loop. So the exception and the array after it are always the same. An
error in any part comes out before all exceptions.

Each part is a task, which takes some time to start. So this is worth it for much work, and not for adding up a few numbers.

When all tasks wait
-------------------

Tasks can wait for each other through queues, a ``when`` or ``get ()``, and the compiler cannot find that. But if none of them can go on any more, the
program notices it at once. It ends, and says where each one waits:

.. code-block:: text

   work.lev:50: error: all tasks wait for each other, so none of them can go on
       work.lev:50: 'main' waits for the result of a task
       work.lev:15: the task that was started at work.lev:46 waits for a message
       work.lev:34: the task that was started at work.lev:48 waits for room in a queue

- **Errors of tasks that have failed come first**, since they can be the reason: who waits for a message may wait for the one that such a task did not
  send any more. An error that is still on its way to a ``catch`` is not shown.
- **No** ``catch`` **gets this, and no** ``finally`` **runs**, since these could wait too. ``never errors`` says nothing about it, so such a function can still wait
  forever.
- **A wait with a time limit ends by itself**, so there is nothing to notice before that.
- As long as one task can go on, nothing is reported, even if all others wait for each other. A task that
  waits since another one makes the same singleton counts as one that can go on. So if making a singleton waits forever, this is only noticed while no second task needs it.
- A test that ends so has always failed, also with ``errors: true``.

Stopping
--------

``stop ()`` asks a task to stop, when nobody wants its result any more:

.. literalinclude:: ../../tests/docs/tasks.lev
   :start-after: // [stop]
   :end-before: // [stop end]
   :dedent: 4

**A task is asked, and never killed.** It stops at the next place where it waits: at a ``get ()``, at a ``when``, or at the end of a ``tasks`` block. A
long calculation that waits for nothing asks ``Task.isStopped ()`` from time to time, and ends by itself.

- ``stop ()`` **does not wait.** So what the task was lent can only be used after the block. It takes the place of ``get ()``: each task has one
  of them.
- **An exception of the task is dropped** after ``stop ()``, and an error is not.
- **The tasks of a task stop with it**, as soon as it waits for them.
- If the block ends normally, it only waits. An exception or an error that leaves it stops all of its tasks.

On its way out, a task that stops runs each ``finally``, and releases what is open. **No** ``catch`` **gets a stop**, and no :doc:`transaction
<transactions>` counts it as a failure, since it is neither an exception nor an error.

- **In a** ``finally`` **or a** ``release ()`` **nothing is stopped.** What waits there waits for the end, so nothing is released halfway.
  The same holds for what a ``release ()`` ensures, and for ``isReleased ()``.
- **The other tasks of the block are only asked at its end**, and not yet in its ``finally``. So a ``get ()`` there always gives a whole result, and never
  that of a task that has ended early. For a task that only ends when it is stopped, call ``stop ()`` there. Its ``get ()`` would wait forever, also if nothing else is
  stopped.
- **If one of them ends with an error, that takes the place of the stop.** No ``catch`` of the task gets it, and it comes out where
  somebody waits for the task. The same holds for an error of another task that the stopped one has started.
- So a function with :ref:`never errors <never-errors>` can have no such error, even with a ``catch`` around it.
- An object in the middle of a change can be :ref:`broken <broken-objects>` after that, as after an error.

Time limits
-----------

``tasks within`` gives a block a time limit. When its time is over, its tasks are stopped, and the block throws ``TimeoutException``:

.. literalinclude:: ../../tests/docs/time_limits.lev
   :start-after: // [limit]
   :end-before: // [limit end]
   :dedent: 4

A ``Duration`` is made with ``Duration.seconds (5)``, ``milliseconds``, ``minutes`` and the like. ``Duration`` and ``TimeoutException`` only need an
``import`` where a file names them.

- **The time is only looked at where something waits**, as for ``stop ()``. So a block can take longer than its limit if it calculates, or if a
  ``finally`` or a ``release ()`` waits. A block that never waits after its time is over ends normally, since its result is there.
- **The limit holds for the block itself too**, and not only for its tasks. So it can have no task at all, and be around a single ``receive ()``.
- **The block cannot change anything from outside**, but for singletons and what tasks share, since it can stop halfway. A result leaves it with ``return``.
- **An error of a task comes out instead** of the ``TimeoutException``, since it says more.
- **In a block within another one, the first limit counts.** If it is the outer one, no ``catch`` between the two blocks gets anything.

A task that serves somebody
---------------------------

A server starts a task without a name for each request, and nobody waits for it. Such a task is best a :doc:`transaction
<transactions>` as a whole, whose ``complete`` can be empty. Then an exception or an error ends this request, and not the server. Use ``try``
if the code knows what to do about one certain exception.
