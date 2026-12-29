The Ideas Behind Levain
=======================

AI writes the code. People review some of it: the key decisions and algorithms, but
not every line. Each choice in the language follows from that. What nobody reads has
to be checked by the compiler, and what somebody does read has to be clear.

This page describes the goal. What is marked as *planned* does not work yet, and
:doc:`../reference/status` has the full list.

Familiar syntax
---------------

The syntax is mainly borrowed from C++ and Java, and some of it from Rust. Types,
``const``, ``&`` and the loops are those of C++, and the names are written as in
Java. As in Rust, the call of a function that can fail is marked with ``try``, and
an array that can change has only one name.

Nothing that only saves typing
------------------------------

Some features of other languages are made for people who write code by hand. AI
does not need them, and they hide from a reviewer what a line does. So Levain has
none of these:

- operators that a class defines for itself
- several functions with the same name in one class
- implicit conversions
- variables without a written type
- copies that cannot be seen

Annotations
-----------

Annotations say what a piece of code has to keep to, and the compiler checks it.
They stand on classes and functions, and also on **blocks and loops**:

.. code-block:: levain

   @context (limit: 8MB)
   {
       const int64[] squares = Squares.upTo (1000)
       print (squares.length)
   }

- ``@context`` gives a block its own memory, and ``@noAlloc`` forbids a function, a
  block or a loop to allocate any.
- *Planned:* ``@asm`` for a block of assembly inside a function.
- *Planned:* an annotation that marks a block as a critical section. It comes with
  threads, which are not designed yet.
- *Planned:* ``@implements (Clickable)`` checks that a class has all functions of an
  interface, without inheriting anything from it. The check is made when compiling,
  and costs nothing when the program runs.
- *Planned:* inheritance is possible too, for the cases that need it, such as the
  widgets of a user interface.

Closing without destructors
---------------------------

*Planned:* C++ releases files and locks in destructors (RAII). In Levain, a class
that is ``Closeable`` has a function ``close ()``, which is called by itself at the end
of the block that the object belongs to, also after an error. There are no
destructors: memory goes away with its context, all at once, and only what really
has to be closed costs anything.

Proofs
------

Nobody can review as fast as AI writes. So a person reviews what the important
functions promise, and the prover shows that the code keeps it, also where nobody
looked. What cannot be proved is
checked when the program runs. See :doc:`../guide/proofs`.

Performance
-----------

Levain is compiled to C++, and nothing should cost more than it does there.

- **Memory contexts are fine-grained.** A request, a file or one round of a loop can
  have its own, which is released in one step. See :doc:`../guide/memory`.
- **No counters for references.** The compiler knows when an array or a text has one
  owner, and frees it then. Whatever is shared stays until its context ends.
- **No locks that nobody needs.** A context belongs to one thread, so allocating
  memory does not have to be synchronized with others.
- **A check that is proved is not made** when the program runs.

Code as a database
------------------

*Planned:* the compiler keeps what it knows about a program in a database: each
class and function with its place in the source, its contract, who calls it, which
errors it can raise and what is not proved. AI asks it with ``levain query`` and gets
the exact place, in place of searching through text:

.. code-block:: text

   levain query callers bank:Account.withdraw
