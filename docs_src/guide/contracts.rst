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
     - ``c`` is true at every call. The caller has to make sure of it.
   * - ``ensures c``
     - ``c`` is true when the function returns. ``result`` is what it returns.
   * - ``invariant c``
     - On a loop: ``c`` is true before every round and after the last one.
   * - ``fails only E``
     - No error but ``E`` leaves the function; see :doc:`errors`.
   * - ``never fails``
     - No error leaves the function.
   * - ``never allocates``
     - The function, and what it calls, allocates no memory.
   * - ``never faults``
     - No check in the function, or in what it calls, can fail. This needs
       :doc:`proofs <proofs>`. Running out of memory or stack is not covered.

In conditions
-------------

.. code-block:: levain

   ensures  to.balance == old(to.balance) + amount
   ensures  forall i in 1..values.length: values[i - 1] <= values[i]
   requires exists user in users: user.id == wanted
   invariant forall v in visited(values): v <= best

- ``old(x)`` is the value of ``x`` when the function was called.
- ``forall`` and ``exists`` go through a slice or a range.
- ``visited(values)`` is the part of a slice that the ``for`` loop has already gone
  through.
- An invariant can use the variable of a loop over a range: it is the number of
  the next round.

A condition cannot print, change anything or fail.
