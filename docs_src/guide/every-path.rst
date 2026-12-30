Every Path Counts
=================

A call can end in three ways: with its result, with an **exception**, or with an **error**. :doc:`exceptions` shows how to
write them. This page is about what they mean for the code around them, and lists the errors.

An exception is a result code that nobody can forget
----------------------------------------------------

In C, a function that can fail returns a code, and each caller has to look at it:

.. code-block:: c

   int code = take (payer, amount);
   if (code != 0)
   {
       return code;
   }
   code = put (receiver, amount);
   if (code != 0)
   {
       return code;    /* and the payer? */
   }

With exceptions the same is shorter:

.. literalinclude:: ../../tests/docs/every_path.lev
   :start-after: // [wrong]
   :end-before: // [wrong end]
   :dedent: 4

**Both have the same paths.** The ``if`` and the ``return`` are gone from the text, but not from the program: each ``try`` is a
place where the function can end. So each one needs the same thought as an ``if (code != 0)``. If ``receiver`` is closed, the
second call throws, and the payer has already lost the money. In C, the question would be at the second ``return``. Here it is
at the second ``try``.

This is the same function with that path in mind. What can fail comes first, and what changes something comes last:

.. literalinclude:: ../../tests/docs/every_path.lev
   :start-after: // [right]
   :end-before: // [right end]
   :dedent: 4

The last call has no ``try``, since it cannot throw. It relies on what ``requireOpen`` ensures:

.. literalinclude:: ../../tests/docs/every_path.lev
   :start-after: // [open]
   :end-before: // [known end]
   :dedent: 4

An error is a path too
----------------------

An error can end a function at each place that has a check, and most of these places show nothing: ``a + b`` can be too large,
and ``values[i]`` may not be there. ``levain check`` lists those that it cannot prove. For the function above, it says:

.. code-block:: text

   every_path.lev:79:22: note: not proved: the result of '+' fits into int64

So one path is left: the money is taken, and then the sum is too large. A limit for the balance, checked before the first
change, would close it.

An error usually ends the program, and then nobody sees what is half done. But the ``finally`` blocks and each ``close ()``
still run, and what is outside of the program stays as it is: a file that is half written, or a message that is sent.

For each path, ask
------------------

These questions are the same for a result code, an exception and an error:

.. list-table::
   :header-rows: 1
   :widths: 40 60

   * - Question
     - What helps
   * - Is something half changed?
     - Do first what can fail, and change things afterwards. An :ref:`invariant <class-invariants>` has to hold when an
       exception leaves the object. If it does not hold after an error, nobody can use the object any more.
   * - Is everything closed?
     - The compiler calls ``close ()`` on each path. See :doc:`closing`.
   * - Does something have to be undone?
     - ``finally`` runs on each path.
   * - What does the caller know now?
     - ``ensures`` is only about a normal return. After an exception, the caller knows only what the function cannot have
       changed.
   * - Can the path be left out?
     - ``never throws`` and ``never errors`` make the compiler show that there is none.

**The compiler finds the paths, and people decide what is right on them.** It lists the exceptions of a function and where
they come from, and it proves or checks each contract on the way. That a payer should keep the money if something fails is
only known if somebody says so.

.. _kinds-of-errors:

The errors, and what makes them
-------------------------------

**Nobody throws an error. A check that fails makes it.** Some checks are written by somebody, and the compiler adds the
others where an operation can fail. If a check is proved, it is left out, and that path is gone.

.. list-table::
   :header-rows: 1
   :widths: 22 40 38

   * - Kind
     - What makes it
     - Message
   * - Check
     - ``check (...)``
     - ``this does not hold: check (n > 0)``
   * - Contract
     - A ``requires``, ``ensures`` or ``invariant`` that does not hold
     - ``this does not hold: requires n < 10``
   * - Index
     - ``values[i]`` or a character of a text that is not there
     - ``there is no such element: index 7, length 2``
   * -
     - ``values.slice (...)`` that goes too far
     - ``there are no such elements: from 1 to 7, length 2``
   * -
     - A ``T[max]`` that is full
     - ``the array has no room for this: length 1, largest length 1``
   * - Arithmetic
     - A result that is too large or too small
     - ``the result of '+' does not fit``
   * -
     - ``/`` or ``%`` with 0
     - ``division by zero``
   * -
     - A conversion such as ``int8 (300)``
     - ``the number does not fit into the type``
   * -
     - ``<<`` or ``>>`` with a number of bits that is negative or too large
     - ``there are not so many bits to shift``
   * - Broken object
     - A call on an object that an earlier error has left in the middle of a change
     - ``an error has left this object in the middle of a change: Box``
   * - Memory
     - A ``@context`` that has reached its limit
     - ``the context reached its limit``
   * -
     - A computer that has no memory left
     - ``out of memory``

The last two kinds are found by the runtime alone, and no condition in the program shows them.

A result or an exception?
-------------------------

What a program expects can also be a result, and both are fine. Whoever writes the function chooses, which is often an AI:

.. literalinclude:: ../../tests/docs/every_path.lev
   :start-after: // [returned]
   :end-before: // [returned end]
   :dedent: 4

.. list-table::
   :header-rows: 1
   :widths: 20 40 40

   * -
     - A result, such as an ``enum`` or a ``T?``
     - An exception
   * - Good if
     - the caller nearly always deals with it right there
     - it often has to go further up, or the function has another result
   * - Forgotten?
     - No. A result that is not used does not compile, and neither does a ``T?`` that nobody has compared with ``null``.
     - No. A call without ``try`` does not compile.
   * - What is known afterwards
     - What ``ensures`` says about each result
     - Only what the function cannot have changed

A result says more to the prover for now: here the caller knows that nothing was taken. Both have the same paths, and a
reviewer asks the same questions about them. An error is not a part of this choice, since only a check makes one.

Exception or error?
-------------------

**Can a program that has no mistakes get there?** Then it is an exception, and the caller has to say what happens. Otherwise
it is an error.

.. list-table::
   :header-rows: 1
   :widths: 40 60

   * - Situation
     - Write
   * - A file is not there, or an account has too little money
     - An exception, with ``throw``
   * - A value may be missing, and that is nothing special
     - A result with ``?``, such as ``const Account?``
   * - The caller has to make sure of something
     - ``requires``, which is an error if the caller did not
   * - Something has to be true in the middle of a function
     - ``check``, which is an error if it is not

.. note::

   Decided, but not built yet:

   - All exceptions inherit from a class ``Exception``, and their names end in ``Exception``.
   - Each kind of error has a class: ``CheckError``, ``ContractError``, ``IndexError``, ``ArithmeticError``,
     ``BrokenObjectError`` and ``OutOfMemoryError``. They inherit from ``Error``, and a ``catch`` can get them.
   - Only the library ``system`` can choose the kind of a check that it writes. It cannot throw an error either.

   `The design <https://github.com/coconut2015/levain/pull/55>`__ has the details.
