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
  all else, return something new.

Also:

- It cannot use a :doc:`singleton <memory>` that can change. ``const`` ones are fine.
- It cannot return something that has to be :doc:`closed <closing>`.
- It cannot throw if it has no name, see below.
- The limit of an ``@context`` block around it does not count what it needs.

``get ()``
----------

Each task has at most one ``get ()``, since the result is handed over there. So it cannot be in a loop if
the task was started before that loop.

The memory of a result stays until the end of the block, so nothing is copied. So do the arguments of that task, since the result
can have parts of them. A long loop that gets texts, arrays or objects from its tasks has a ``tasks`` block in each round. For numbers, and for tasks without a result, that is not needed.

What a task ``ensures`` is known after its ``get ()``, as after a call. Without a ``get ()``, nobody knows it, also not after the block.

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
- If another exception leaves the block first, the block waits for all tasks, and only that exception goes on.
- A ``catch`` in the block goes on there. So if it can get something else before the ``get ()`` of a task that was started in its ``try``,
  that is a mistake too. Put the whole ``tasks`` block into the ``try`` instead.
- As with each call that can throw, the ``get ()`` is a statement of its own, or a whole value.

Errors
------

**An error in a task comes out where somebody waits for it**: at its ``get ()``, or at the end of the block. There a ``catch`` can
get it, as :doc:`usual <exceptions>`. A ``catch`` around the ``start`` does not.

If several tasks end with an error and nobody has called ``get ()``, the first one that was started counts. If no ``catch`` gets it,
the messages of the others are written too, also those of tasks in tasks. The other tasks are not stopped yet, so the block waits for their normal end.
