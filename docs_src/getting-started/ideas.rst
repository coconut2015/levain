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
Java. As in Rust, an array that can change has only one name.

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
  data that several :doc:`tasks <../guide/tasks>` change.
- ``@implements (Clickable)`` says that a class has all functions of an interface; see below.
- Inheritance is possible too, for the cases that need it, such as the widgets of a user interface.
  ``levain query inherits`` lists each class that does it, so that a reviewer can ask whether it has to.

Interfaces are written down
---------------------------

A template in C++ works with every type that happens to fit. What such a type needs is often said nowhere: it follows from what
the template does inside. Whoever writes a class for it has to read that code, or to guess, and learns of a mistake from a
message about the inside of the template.

In Levain, this is an interface with a name, in a file of its own. It lists each function with its contract and its documentation. A
class says that it keeps to it:

.. code-block:: levain

   @implements (Iterator<int64>)
   class Countdown

- **The compiler checks the class itself**, where it is written, and not where a template uses it. It says which function is missing,
  and each one that is there because of the interface is marked with ``@overrides``.
- **The contracts count too.** What the interface promises is proved or checked for each class.
- **It costs nothing when the program runs**, but for contracts that are not proved. Nothing is inherited, and a template calls the
  functions of the class directly.
- *Planned:* a template says which interface its ``T`` needs. Until then, only its documentation can.

See :doc:`../guide/interfaces`.

No private or protected
-----------------------

There is only ``public``, and it is about the module and not about the class. Without it, a name can
be used in the whole module and nowhere else.

- **Inside a module, there is nobody to hide from.** Other languages hide the fields of a class because
  nobody can keep track of who uses them. The compiler knows every use in the module, and so does AI with
  ``levain query``. A field can change together with all code that uses it. So how the classes of a module
  work together is up to AI.
  The same goes for getters and setters: within a module, a field is enough.
- **What is public uses getters and setters**, such as ``getMessage ()``, since a field that others use can
  never change again. In a release build, the C++ compiler sees the whole program at once, so such a small function usually
  costs nothing. A public field is possible, but needs a reason.
- **What leaves the module is a promise.** Others come to depend on it, and they cannot be changed
  together with it. AI can propose what is ``public``, but this is one of the decisions that people should
  review.
- **Rules about values belong into contracts.** Elsewhere, fields are also hidden to protect a rule, such
  as that a balance is never negative. Hiding only makes the places fewer that can break it. A contract
  says what the rule is, where everybody can read it: ``requires`` for who calls a function, ``ensures`` for
  what it promises. It is proved, or checked when the program runs.

No reflection
-------------

A running program cannot look at its own classes, or call a function by a name that it has as a text. At
least for now, since each reason below is one that Levain is built on:

- **Every call has to be known.** The prover, the exceptions that a function can throw and ``levain query``
  all depend on knowing who calls what. A call by name could be a call of anything.
- **The rules have to hold everywhere.** With reflection, code could change what is ``const`` and reach
  what is not ``public``.
- **It costs something in each program.** The names and types of all classes would have to be in the
  executable, and the C++ compiler could leave nothing out.
- **AI does not need it.** Much of what reflection does in Java is to save writing code that is always
  the same. AI writes that code, and everybody can read it.

*Planned:* a library such as one for JSON can go through the fields of a class and their annotations
**when compiling**. What comes out are normal calls, which are checked and proved like all others.

What this gives up is loading classes that nobody knew when the program was compiled, and asking for
their functions. Whoever needs plugins like that would have to agree on an interface first.

All or nothing
--------------

A function can end with an exception, when something expected goes wrong, or with an error, when somebody made a mistake. So each call
can be the last one that runs, and whatever was half done stays behind. In other languages, somebody has to think of that at each line, and
to undo what was done so far. That is easy to get wrong, and hard to see in a review.

A ``transaction`` is the answer to that. Either all of the block works and its results are set, or no variable outside of it has
a new value:

.. code-block:: levain

   transaction (counting)
   {
       const int64 newFirst = Main.count (left)
       const int64 newSecond = Main.count (right)
   }
   complete
   {
       first = newFirst
       second = newSecond
   }
   print (counting.isSuccessful (), first, second)

The first part only reads what is outside, which the compiler checks. So if the second ``count`` throws, nothing has to be undone: ``first``
and ``second`` are as before. ``complete`` sets both of them or none. A reviewer only has to look at ``complete`` to see which values can change.

What has left the program cannot be taken back, such as a line that ``print`` wrote, and an array keeps the room that ``reserve`` gave
it. See :doc:`../guide/transactions`.

Releasing without destructors
-----------------------------

C++ releases files and locks in destructors (RAII). In Levain, a class
that is ``Releasable`` has a function ``release ()``, which is called by itself at the end
of the block that the object belongs to, also after an exception. There are no
destructors: memory goes away with its context, all at once, and only what really
has to be released costs anything. See :doc:`../guide/releasing`.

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
- **References are counted only where something is kept.** Passing a text to a function or
  reading it from an array does not count.
- **No locks that nobody needs.** A context belongs to one task, so allocating
  memory does not have to be synchronized with others.
- **A check that is proved is not made** when the program runs.

Code as a database
------------------

AI can already search through source code, and finds texts, names and comments that way.
What it cannot find by searching is what somebody has to work out first, by reading and
combining many places. That is invaluable, and it is what code as a database strives to
provide. The compiler works it out anyway:

- **what is proved**: the contracts and checks that hold whenever they are reached, and
  each one that is not proved,
- **call graphs**: who calls a function, also through others,
- **uses**: who reads, changes, makes or only names something, and on which line,
- **exceptions**: which ones a function can throw, and the way each one takes,
- **facts** that nobody wrote down: what a function changes, whether it allocates, whether
  it can stop with an error, and which singletons it uses,
- **each** ``switch`` **over an enum**, and what it does with each value,
- **impact**: what a change of a contract touches.

*Planned:* which tests reach a function, and whether each call is proved to keep what is
required.

All of this is in a database next to the program, which nobody has to maintain:
``levain query`` brings it up to date before it answers, or says that it cannot because of
a mistake in the source. AI gets the exact place:

.. code-block:: sh

   levain query callers bank:Account.withdraw
