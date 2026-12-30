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
   * - ``invariant c``
     - On a loop: ``c`` is true before every round and after the last one.
   * - ``throws only E``
     - No exception but ``E`` leaves the function; see :doc:`exceptions`.
   * - ``never throws``
     - No exception leaves the function.
   * - ``never allocates``
     - The function, and what it calls, allocates no memory.
   * - ``never errors``
     - No check in the function, or in what it calls, can fail, if the caller keeps what it
       requires. This needs :doc:`proofs <proofs>`. Running out of memory or stack is not covered.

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
