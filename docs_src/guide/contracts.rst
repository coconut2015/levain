Contracts
=========

A contract says what is true before and after a function, between the signature
and the body.

.. list-table::
   :header-rows: 1
   :widths: 30 70

   * - Clause
     - Meaning
   * - ``requires c``
     - ``c`` is true at every call. The caller has to make sure of it. Where that is proved, the
       call does not check it.
   * - ``ensures c``
     - ``c`` is true when the function returns. ``result`` is what it returns.
   * - ``ensures (throws E) c``
     - ``c`` is true when an exception ``E``, or one that inherits from it, leaves the function. ``(throws)`` is for
       every exception; see :ref:`below <ensures-thrown>`.
   * - ``invariant c``
     - On a loop: ``c`` is true before every round and after the last one. In a class: ``c`` is true
       for each object, except while one of its functions changes it; see :ref:`below <class-invariants>`.
   * - ``throws only E``
     - No exception but ``E`` leaves the function; see :doc:`exceptions`.
   * - ``changes only this.x, b``
     - Nothing else changes that a caller can see; see :ref:`below <changes-only>`.
   * - ``never throws``
     - No exception leaves the function.
   * - ``never allocates``
     - The function, and what it calls, allocates no memory.
   * - ``never waits``
     - The function, and what it calls, never waits for a task or a lock. So it can be called in a ``synchronized`` block, also if
       others can replace it; see :doc:`tasks`.
   * - ``never errors``
     - No check in the function, or in what it calls, can fail, if the caller keeps what it
       requires, and its objects are not :ref:`broken <broken-objects>`. This needs :doc:`proofs <proofs>`. Running out of
       memory or stack is not covered.

.. _changes-only:

What a function changes
-----------------------

The compiler finds out by itself what a function changes, so nobody has to write it. ``changes only`` is a limit: if the function, or what it
calls, changes anything else, that is an error. It is worth writing where a change would be a surprise, and for functions that others can
:doc:`replace <inheritance>`, since callers only know of these what is written.

.. code-block:: levain

   void pay (const int64 amount, Account other)
       changes only this.balance, other.balance, Log

- It names parameters that can change, fields of these, and singletons by their class. All that is in them can change too.
- What only the function itself has does not count, and neither does ``print``.
- What is in a ``SharedContext``, a ``MessageQueue`` or an ``Atomic`` does not count either. Others can change that at any time, so no caller relies
  on it.
- An override can allow less than the function that it replaces, and not more. That also holds for fields that only its own class has.

In conditions
-------------

.. code-block:: levain

   ensures  to.balance == old (to.balance) + amount
   ensures  forall (int64 i = 1; i < values.length; ++i) values[i - 1] <= values[i]
   requires exists (const User user in users) user.id == wanted
   invariant forall (const int64 v in visited (values)) v <= best

- ``old (x)`` is the value of ``x`` when the function was called. It is always evaluated then, also
  if it is in the part of an ``and``, ``or`` or ``?:`` that is not needed. So
  ``x == 0 or old (1 / x) == 1`` is an error if ``x`` is 0.
- ``forall`` and ``exists`` have the header of a ``for``. When they count, it is
  always up by one, with ``<`` or ``<=``.
- ``visited (values)`` is the part of an array that the ``for`` loop has already gone
  through.
- An invariant can use the variable of a loop that counts. It is tested before the
  condition of the loop, so after the last round the variable is already past the
  end: ``invariant i <= count`` holds, and ``invariant i < count`` does not.

A condition cannot print, change anything or throw.

.. _ensures-thrown:

What holds after an exception
-----------------------------

``ensures`` is about a normal return. With ``(throws E)`` it is about the way of an exception:

.. literalinclude:: ../../tests/prove/ensures_thrown.lev
   :start-at: void take
   :end-before: void put
   :dedent: 4

``ensures (throws)`` without a name is for all exceptions, also those that come later. It is the promise that a function does
all or nothing:

.. literalinclude:: ../../tests/prove/ensures_thrown.lev
   :start-at: static void transfer
   :end-before: static const int32 main
   :dedent: 4

Each line is right by itself, but if the second call throws, the payer has lost the money. The compiler points at it:

.. code-block:: text

   ensures_thrown.lev:65:9: note: not proved: ensures (throws) payer.balance == old (payer.balance), if this throws

- It holds when the exception leaves the function, after each ``finally``. An exception that the function catches itself does
  not count.
- If several fit, all of them hold.
- What is not proved is checked when the program runs. If it does not hold, that is an error in place of the exception.
- ``old (x)`` works as in ``ensures``. There is no ``result``.
- A function that replaces another one, or has it from an interface, keeps the promise too.
- It says nothing about errors.

A ``catch`` knows it too. The compiler looks at each call in the block that can throw this exception: what holds before it,
what the call can have changed, and what it ensures for the exception. If there are several, only what holds for all of them
is known.

.. _class-invariants:

Invariants of a class
---------------------

.. literalinclude:: ../../tests/docs/invariants.lev
   :language: levain
   :lines: 6-34

Each function of the class knows this when it starts, so ``this.prices[i]`` in ``find`` is proved without a check. In
return, the invariant has to hold again

- when a function that changes the object ends,
- when an exception leaves it. If the ``throw`` in ``add`` came after the first ``append``, the compiler would point at it,
- before it hands the whole object to somebody else, as with ``this.find (name)`` or ``Main.show (this)``,
- for each new object.

What is not proved is checked when the program runs, and is an error if it does not hold.

The rules for it:

- Only the functions of the class can change the fields that an invariant reads. Nobody else does it, not even with
  ``&`` or a reference. If it only reads the ``length`` of an array, others can still change its elements.
- It can only depend on the object: on its fields, and on what they contain. It cannot use a singleton, or a field that
  refers to somebody else's object with ``&``. It cannot allocate memory, and it has to come to an end.
- A class that inherits keeps the invariants of the other class and can add its own. Those cannot read an inherited field
  that can change, since the functions of the other class do not know them.
- An invariant is not part of what other modules see, so it can speak of fields that are not public.

An error can come at any place, also in the middle of a change. If the invariant does not hold then, each later call of
a function of the object is an error too, as in a ``finally`` block. Only ``release ()`` and ``isReleased ()`` of a
``Releasable`` still work, and do not know the invariant. An object whose invariant holds stays in use.
