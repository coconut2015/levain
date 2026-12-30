Exceptions and Errors
=====================

An **exception** is something that a program can expect, such as a missing file.
An **error** is a mistake in the program, such as an index that is out of bounds.
The words are those of Java.

:doc:`every-path` lists all errors, and says what both mean for the code around them.

Exceptions
----------

An exception is a class that inherits from ``Exception`` of the module ``system``, and ``throw``
throws it:

.. literalinclude:: ../../tests/docs/exceptions.lev
   :start-after: // [declare]
   :end-before: // [declare end]

Each exception has a ``message``, for whoever does not know the class. What a program needs goes
into fields of its own. ``Exception`` itself cannot be made, since it would not say what happened.

**The name of an exception ends in** ``Exception``, and no other class, interface or enum has such a
name. Names that end in ``Error`` are only for errors, and a program has none of its own. So
everybody sees at a ``throw`` or a ``catch`` which of the two it is.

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

   example.lev:29:15: error: 'Exceptions.outer' can throw 'BrokenException', through 'Exceptions.middle', 'Exceptions.inner'

An exception that nobody catches ends the program with the exit code 1, and writes its class and its
message:

.. code-block:: text

   example.lev: 'main' threw 'TooYoungException': too young

An exception can inherit from another one. A ``catch`` gets those of its class and of all that inherit
from it, and the first one that fits gets it:

.. literalinclude:: ../../tests/docs/exception_levels.lev
   :start-after: // [levels]
   :end-before: // [levels end]
   :dedent: 4

- The narrower class comes first. One that can never get anything is a mistake.
- ``catch (const Exception exception)`` gets all exceptions, and no errors.
- ``throws only BankException`` allows all that inherit from it. A ``throws only Exception`` would
  say nothing, so it is a mistake.
- In a ``catch``, ``throw exception`` throws the same object again. It has to be the one of the
  innermost ``catch``.
- An exception has one name and one place. It can be an argument for a ``const`` parameter, but no
  variable, field, array or result can have another one, and ``copy`` does not work. So nobody can
  lose the part that a wider class does not show.
- An exception that is not public cannot leave its module, also if the class that it inherits
  from is public.

``finally`` runs in any case, also after an error. It can neither return nor let
an exception escape, so only an error of its own can take the place of an
exception. It cannot change an array that the block returns either.

An exception lives longer than the memory of the function that threw it. For now its
text therefore has to be a literal, and it cannot hold an array.

Errors
------

An error writes where and why, runs the ``finally`` blocks and ends the program
with the exit code 1, unless somebody catches it. An error in a ``finally`` block does the same:

.. code-block:: text

   example.lev:8: error: there is no such element: index 3, length 3

**No code throws an error. A check that fails makes it.** Some checks are written, such as a ``requires``. The
compiler adds the others, such as the one for ``values[i]``, unless it is proved that they cannot fail. Each
kind has a class in the module ``system`` that inherits from ``Error``:

.. list-table::
   :header-rows: 1
   :widths: 26 74

   * - Class
     - Made by
   * - ``CheckError``
     - ``check (...)``
   * - ``ContractError``
     - A ``requires``, ``ensures`` or ``invariant`` that does not hold, the same element for two parameters
       that change, and a text that is not UTF-8
   * - ``IndexError``
     - An index, a range or a length that an array or a text cannot have. That includes ``removeLast``
       without elements, a negative length, and a ``T[max]`` that is full.
   * - ``ArithmeticError``
     - A result that does not fit, a division by zero, too many bits to shift, and a conversion to a type
       that does not have this value
   * - ``BrokenObjectError``
     - A call on an object that an earlier error has left in the middle of a change
   * - ``OutOfMemoryError``
     - A context that has reached its limit, or a computer without memory

A program cannot make one, and nothing in it inherits from one. Whoever finds a mistake writes a ``check``.

An exception and an error both leave a function on another way than its ``return``. **Each of these ways needs the
same care as a result that says that something went wrong**: what is changed halfway, what has to be closed, and what
the caller believes afterwards. A result is still a good way to say it, such as a ``T?`` for something that may be
missing. Whoever writes the function decides.

An error can leave an object in the middle of a change. See :ref:`invariants of a class <class-invariants>`.

``never errors`` promises that a function has none, and the compiler proves it.
It is about the code of the function. An object that an earlier error has left in the
middle of a change, or memory that is used up, can still end it.
The mistakes that the compiler finds are errors too, but they show before the
program runs, and also have a column.

Catching errors
---------------

A service cannot quit because one request had a mistake. So a ``try`` block can also
catch errors, with the class ``Error`` of the module ``system``:

.. literalinclude:: ../../tests/docs/catching_errors.lev
   :start-after: // [catch]
   :end-before: // [catch end]
   :dedent: 4

Nothing is written then. The error has a ``message``, a ``file`` and a ``line``.
Without a name, as in ``catch (const Error)``, it needs no memory. If the memory of the
current context is used up, the message is only its first part, without the values. Of a text in a comparison that does
not hold, it has at most the first 1000 bytes.

A ``catch`` can also be for one kind. The first one that fits gets the error, and the others go on:

.. literalinclude:: ../../tests/docs/error_kinds.lev
   :start-after: // [kinds]
   :end-before: // [kinds end]
   :dedent: 4

After ``catch (const IndexError)``, a function with ``never errors`` still has to be without the other kinds.
Like an exception, an error can only be the argument for a ``const`` parameter. Its texts can be kept.

An error can stop the block anywhere. So these rules hold for each kind:

- **The block cannot change anything from outside**: no variable, no parameter and not the
  object of the function. It can return a result, and all that it made itself is gone. So
  nobody sees something that is half changed.
- **Singletons are the only thing that it can change**, since they are for what stays from one
  request to the next. One with an :ref:`invariant <class-invariants>` that does not hold after
  the error cannot be used any more. Without an invariant, it stays as the error has left it.
- The ``finally`` blocks and each ``close ()`` run before the ``catch``. If one of them has an
  error too, that one takes the place of the first one, and goes to the ``catch`` for its kind. The first
  one is lost. If no ``catch`` is for its kind, its message is written all the same.
- It is only for errors. An exception goes on, unless it has a ``catch`` of its own.
- A stack that is too deep still ends the program.
