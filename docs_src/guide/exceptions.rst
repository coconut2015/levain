Exceptions and Errors
=====================

An **exception** is something that a program can expect, such as a missing file.
An **error** is a mistake in the program, such as an index that is out of bounds.
Only exceptions can be caught. The words are those of Java.

:doc:`every-path` lists all errors, and says what both mean for the code around them.

Exceptions
----------

An exception is a class marked ``@exception``, and ``throw`` throws it:

.. literalinclude:: ../../tests/docs/exceptions.lev
   :start-after: // [declare]
   :end-before: // [declare end]

The compiler finds out which exceptions a function can throw, so nobody has to
write them down. A call that can throw is marked with ``try``, which passes the
exception on, or stands in a ``try`` block:

.. literalinclude:: ../../tests/docs/exceptions.lev
   :start-after: // [handle]
   :end-before: // [handle end]
   :dedent: 4

``throws only`` and ``never throws`` are limits. When something else gets through,
the message of the compiler shows its way:

.. code-block:: text

   example.lev:29:15: error: 'Exceptions.outer' can throw 'Broken', through 'Exceptions.middle', 'Exceptions.inner'

``finally`` runs in any case, also after an error. It can neither return nor let
an exception escape, so only an error of its own can take the place of an
exception. It cannot change an array that the block returns either.

An exception lives longer than the memory of the function that threw it. For now its
text therefore has to be a literal, also when it is set later, and it cannot hold
an array.

Errors
------

An error writes where and why, runs the ``finally`` blocks and ends the program
with the exit code 1. An error in a ``finally`` block does the same:

.. code-block:: text

   example.lev:8: error: there is no such element: index 3, length 3

An error can leave an object in the middle of a change. See :ref:`invariants of a class <class-invariants>`.

``never errors`` promises that a function has none, and the compiler proves it.
The mistakes that the compiler finds are errors too, but they show before the
program runs, and also have a column.
