Interfaces
==========

An interface says which functions a class has, and what they promise. It is a file of its own in a module, like a class:

.. literalinclude:: ../../tests/docs/interfaces.lev
   :start-after: // [interface]
   :end-before: // [interface end]

A class says with ``@implements`` that it has an interface:

.. literalinclude:: ../../tests/docs/interfaces.lev
   :start-after: // [class]
   :end-before: // [class end]

- **It is a promise that the compiler checks**, and nothing else. It changes nothing about how a function is called, so
  the only cost when the program runs is that of contracts that are not proved.
- **The contracts of the interface are those of the class too.** Here nobody can call ``add`` of ``Books`` with a
  negative count, and the prover shows that ``getSize`` never gets smaller. What it cannot prove is checked when the
  program runs, as for all contracts.
- The class can promise more, but its functions cannot require anything themselves.
- If a function is missing or different, the error is at the class. The parameters have the same names and types.
- ``@implements (Sized, Comparable<T>)`` is for several interfaces. An interface can be a template too.
- If two interfaces of a class have the same function, the contracts of both hold. It is an error if one of them requires
  something, since the other does not say so.
- After a ``:``, an interface can name others, whose functions it has too.
- If both are public, the functions have to be public in the class.
- A result that is an interface stands for any class that has it. So ``Iterator<T> getReadIterator () const`` in an interface
  can be ``QueueIterator<T> getReadIterator () const`` in a class.
- An inherited function counts too, but only if the interface says nothing about it besides its parameters and its result.
  Otherwise the class has to replace it, or the base class has to have the interface.
- An interface has no annotations. In place of ``@noAlloc``, it says ``never allocates``.

A template can use any class that has the functions it needs:

.. literalinclude:: ../../tests/docs/interfaces.lev
   :start-after: // [template]
   :end-before: // [template end]
   :dedent: 4

``levain query callers Sized`` lists the classes and interfaces that name an interface.

*Planned:* ``class Button : Widget, Clickable``, for a variable or an array with objects of several classes. A call through
such an interface depends on the object, as for :doc:`virtual functions <inheritance>`.
