Errors and Faults
=================

An **error** is something that a program can expect, such as a missing file. A
**fault** is a mistake in the program, such as an index that is out of bounds.
Only errors can be caught.

Errors
------

An error is a class marked ``@error``, and ``fail`` raises it:

.. literalinclude:: ../../tests/docs/errors.lev
   :start-after: // [declare]
   :end-before: // [declare end]
   :dedent: 4

The compiler finds out which errors a function can raise, so nobody has to
write them down. A call that can fail is marked with ``try``, which passes the
error on, or stands in a ``try`` block:

.. literalinclude:: ../../tests/docs/errors.lev
   :start-after: // [handle]
   :end-before: // [handle end]
   :dedent: 4

``fails only`` and ``never fails`` are limits. When something else gets through,
the message shows its way:

.. code-block:: text

   example.lev:29:15: error: 'Errors.outer' can fail with 'Broken', through 'Errors.middle', 'Errors.inner'

``finally`` runs in any case, also after a fault. It can neither return nor let
an error escape, so only a fault of its own can take the place of an error. It
cannot change an array that the block returns either.

An error lives longer than the memory of the function that raised it. For now its
text therefore has to be a literal, also when it is set later, and it cannot hold
an array.

Faults
------

A fault writes where and why, runs the ``finally`` blocks and ends the program
with the exit code 1. A fault in a ``finally`` block does the same:

.. code-block:: text

   example.lev:8: fault: there is no such element: index 3, length 3
