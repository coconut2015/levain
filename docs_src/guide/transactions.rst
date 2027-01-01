Transactions: All or Nothing
============================

Some steps consist of many pieces: files are opened, texts are read, objects are built. If one of them fails, all of it
should be gone. If everything works, a few results stay. That is a ``transaction``:

.. literalinclude:: ../../tests/docs/transactions.lev
   :start-after: // [idea]
   :end-before: // [idea end]

- **The first part does the work, in memory of its own**, as in an ``@context`` block. What is outside is read-only.
- ``complete`` **says what stays.** It runs if the first part has worked, and only sets variables.
- **If anything fails, none of these variables is set**, also if it is the last ``copy``. All that was made is released and
  freed.
- ``transaction (adding)`` **declares** ``adding``, which says what became of it. The program goes on after the block in both cases.

Nothing has to be undone, since nothing outside has changed. The result is used after the block, with ordinary code. It is good
to leave little there that can fail: here the new orders are in the right memory already, and the array has its room.

What became of it
-----------------

The name in the parentheses is a ``const`` variable of the class ``Transaction`` from the module ``system``. Everything after the block can
use it, up to the end of the block around it. To give it to a function, import ``system:Transaction`` for its parameter.

.. list-table::
   :widths: 30 70

   * - ``isSuccessful ()``
     - All has worked, also each ``copy`` and each ``release ()``
   * - ``getException ()``
     - The exception that was the reason for a failure, or ``null``
   * - ``getError ()``
     - The error that was the reason for a failure, or ``null``: a mistake in the program, or no memory

After a success both are ``null``, and after a failure exactly one of them is not. What they return can be used after a test for
``null``, as in the example, and be given to functions, but not be stored or thrown again. ``getName ()`` tells which class it was. Whoever needs the
own fields of an exception catches it in the first part.

Who does not care does nothing with the ``Transaction``. The failure is dropped then, and nothing is written.

The first part
--------------

- **It cannot change anything from outside**: no variable, no parameter, not ``this`` and no singleton, also not in the functions
  that it calls or when something is released. To change an object, make a ``copy`` in the block.
- ``reserve`` **is the exception**, right in the block and not in a function that it calls. The elements and the length of the
  array stay the same. The room stays too, also after a failure.
- ``print`` is allowed, and what it wrote stays.
- ``return`` cannot leave it, and neither can ``break`` or ``continue``. ``throw`` gives up.

``complete``
------------

Each line sets one variable that the function has declared before the block:

- ``variable = copy (name)`` for texts, arrays and objects. It copies them to where the variable is.
- ``variable = name`` for a number, a ``bool``, a ``char`` or an ``enum``.

Calculations belong to the first part. First all values are made, which can fail, and then all variables are set, which
cannot.

**What has to be released is handed over**, such as a file that stays open after the block:

.. literalinclude:: ../../tests/docs/transactions.lev
   :start-after: // [releasing]
   :end-before: // [releasing end]
   :dedent: 4

It is handed over by its name, without ``copy``. After a success, ``file`` releases it at the end of its own block.
After a failure it is released with the rest. So it is released once, whatever happens. It has to be a variable of the first part that
releases it itself, it can only be handed over once, and nothing else in the block may still refer to it. ``file`` is declared without
a value, so that there is nothing else to release.

**A** ``Context`` **is handed over by its name too**, since it has memory of its own. See :ref:`memory-with-a-name`.

**In another transaction**, the variable has to be declared in the first part of the outer one. Otherwise it would be set although
the outer one can still fail.

Variables without a value
-------------------------

``const Order[] newOrders`` without a ``=`` has no value yet. Only one ``complete`` can set it. **It can only be used where**
``isSuccessful ()`` **is known to hold**: in the ``if``, or after an ``if (not adding.isSuccessful ())`` that leaves the function. The compiler
checks that, as it does for ``null``. In a loop, it is declared in the loop.

A variable that has a value already can be set too. It keeps the old one after a failure:

.. literalinclude:: ../../tests/docs/transactions.lev
   :start-after: // [loop]
   :end-before: // [loop end]
   :dedent: 8

In a ``try`` that catches errors, the first ``total = sum`` would be a mistake, since an error could stop the block halfway. Here
nothing is halfway.

What the compiler knows
-----------------------

- **After the block**, it knows about each variable what it knew about the value in the first part, if ``isSuccessful ()`` holds.
  Otherwise all is as before, but for the room of an array after ``reserve``.
- Nothing goes on to the caller. So a function with ``never throws`` or ``never errors`` can do in the block what can fail.
  For errors there is one exception: what fails while the :doc:`task is being stopped <tasks>` gets through.
- The result of a function with a ``transaction`` can depend on how much memory is left. So two equal calls need not give the same.
