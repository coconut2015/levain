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

Each exception has a message, which ``getMessage ()`` returns, for whoever does not know the class. What a program needs goes
into fields of its own. ``Exception`` itself cannot be made, since it would not say what happened.

``getName ()`` returns the full name of its class: the module and the path, as in an ``import``. It is the one of the real
class, also where only an ``Exception`` is known. So a log can have ``bank:transfer/NoMoneyException``. An ``Error`` has it too, such as
``system:IndexError``. A class of a program without a module has only its own name.

**The name of an exception ends in** ``Exception``, and no other class, interface or enum has such a
name. Names that end in ``Error`` are only for errors, and a program has none of its own. So
everybody sees at a ``throw`` or a ``catch`` which of the two it is.

The compiler finds out which exceptions a function can throw, so nobody has to
write them down. A call that can throw looks like any other one. Its exception goes on to the caller, or to a ``catch``:

.. literalinclude:: ../../tests/docs/exceptions.lev
   :start-after: // [handle]
   :end-before: // [handle end]
   :dedent: 4

A call that can throw is a statement of its own, or the whole value after ``=`` or ``return``. In a larger expression, its result
gets a name on its own line first.

``throws only`` and ``never throws`` are limits. They are worth writing where an exception would be a surprise, since nothing at
a call shows that it can throw. When something else gets through,
the message of the compiler shows its way:

.. code-block:: text

   example.lev:29:15: error: 'ExceptionExample.outer' can throw 'BrokenException', through 'ExceptionExample.middle', 'ExceptionExample.inner' [not-allowed-exception]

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
kind has a class that inherits from ``Error``: ``CheckError``, ``ContractError``, ``IndexError``,
``ArithmeticError``, ``BrokenObjectError`` and ``OutOfMemoryError``. :ref:`This list <kinds-of-errors>` has what makes each.

A program cannot make one, and nothing in it inherits from one. Whoever finds a mistake writes a ``check``.

An exception and an error both leave a function on another way than its ``return``. :doc:`every-path` shows why each of
these ways needs the same care as a result that says that something went wrong.

An error can leave an object in the middle of a change. See :ref:`invariants of a class <class-invariants>`.

.. _never-errors:

``never errors`` promises that a function has none, and the compiler proves it.
Memory that is used up can still end it. An object that an earlier error has left in the
middle of a change counts too; see :ref:`below <broken-objects>`. So does an error that no ``catch`` gets since its
:doc:`task is being stopped <tasks>`: of a ``finally`` or a ``release ()`` around a place where the function waits, or of a task that it has
started. What others can replace may wait, so it has to say ``never errors`` itself.
The mistakes that the compiler finds are errors too, but they show before the
program runs, and also have a column.

.. _broken-objects:

What an earlier error has left
------------------------------

A program that catches errors goes on, and so can a singleton that was in the middle of a change. Then the next call on it
is an error too. ``never errors`` counts that, and says where the object can be broken:

.. code-block:: text

   part.lev:33:15: error: 'Main.refresh' could stop with an error: line 35, an earlier error in 'Part.spoil' can have
   left a 'Part' broken [broken-promise]

- **An object of a class without invariants is never broken**, nor one whose functions cannot have an error while they
  change what an invariant is about.
- **A function can expect that the objects that it gets are whole.** Whoever calls it is asked. So this is about singletons,
  what is in them, and what other functions take out of them.
- **A** ``finally`` **and a** ``release ()`` can also meet what the block before was changing.

The best answer is a function that cannot have an error in the middle: a ``requires`` for what it divides by, for example. A
``catch (const Error)`` around the call works too.

The way to an error
-------------------

The line of an error does not say how the program got there. The environment variable ``LEVAIN_TRACE`` asks for the calls:

.. code-block:: text

   $ LEVAIN_TRACE=errors levain run
   src/Statement.lev:31: error: there is no such element: index 7, length 2
       at bank:Statement.getLine (src/Statement.lev:31)
       at bank:Report.write (src/Report.lev:58)
       at bank:Main.main (src/Main.lev:12)

.. list-table::
   :header-rows: 1
   :widths: 40 60

   * - ``LEVAIN_TRACE``
     - What gets a trace
   * - not set
     - Nothing, and then it costs nothing
   * - ``errors``
     - Each error
   * - ``all``
     - Each error and each exception
   * - ``errors,bank:BankException``
     - Each error, and the exceptions of this class with all that inherit from it

It works in debug and release builds, with the same lines. In a release build, a call can be missing if it is the last
thing that a function does. ``levain run`` and ``levain test`` write the names. A program that runs without ``levain``
writes only positions, and ``levain trace`` finds the names for them later, also on another computer:

.. code-block:: text

   $ LEVAIN_TRACE=errors ./bank 2> log.txt
   $ levain trace < log.txt
   $ levain trace build/bank < log.txt     # if the program is somewhere else now

That needs the same build of the program, with what the C++ compiler wrote for debuggers. On Linux it is in the program. On
macOS it is next to it, in ``bank.dSYM``. A debug build of a module on macOS has it in ``build/objects``. For another build
the positions stay as they are. The names come from ``atos`` on macOS, and from ``addr2line`` on Linux.

An error or an exception that is caught writes nothing by itself. Whoever catches it can write it with ``printTrace ()``:

.. literalinclude:: ../../tests/docs/print_trace.lev
   :start-after: // [catch]
   :end-before: // [catch end]
   :dedent: 4

It writes the file, the line and the message to the error output, for an exception those of the ``throw``. The calls come
after them if ``LEVAIN_TRACE`` asks for them:

.. code-block:: text

   src/Statement.lev:31: error: there is no such element: index 7, length 2
       at bank:Statement.getLine (src/Statement.lev:31)
       at bank:Service.answer (src/Service.lev:17)

- An exception that was made but not thrown has no place, so only its message is written. A ``throw`` of a caught
  exception keeps the first place and its calls.
- **A program can write the calls, but not read them.** They depend on the build and on the setting, and a program does the
  same in all of them.
- It counts as printing. So a contract cannot call it, and neither can a function that a contract calls.

Catching errors
---------------

A service cannot quit because one request had a mistake. So a ``try`` block can also
catch errors, with the class ``Error`` of the module ``system``:

.. literalinclude:: ../../tests/docs/catching_errors.lev
   :start-after: // [catch]
   :end-before: // [catch end]
   :dedent: 4

Nothing is written then. ``getMessage ()``, ``getFile ()`` and ``getLine ()`` tell what was wrong, and where.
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
  object of the function. A :doc:`transaction <transactions>` in it can set variables from outside, and
  give arrays more room. The block can return a result, and all that it made itself is gone. So
  nobody sees something that is half changed.
- **Singletons are the only thing that it can change**, since they are for what stays from one
  request to the next. One with an :ref:`invariant <class-invariants>` that does not hold after
  the error cannot be used any more. Without an invariant, it stays as the error has left it.
- The ``finally`` blocks and each ``release ()`` run before the ``catch``. If one of them has an
  error too, that one takes the place of the first one, and goes to the ``catch`` for its kind. The first
  one is lost. If no ``catch`` is for its kind, its message is written all the same.
- It is only for errors. An exception goes on, unless it has a ``catch`` of its own.
- A stack that is too deep still ends the program.
