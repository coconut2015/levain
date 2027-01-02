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
- **Each function that the class has because of the interface is marked with** ``@overrides``, on the line before it. So
  whoever reads it knows that the interface says something about it too. The mark is an error if no interface that the class names
  has such a function, for example after the interface has given it another name.
- **The contracts of the interface are those of the class too.** Here nobody can call ``add`` of ``Books`` with a
  negative count, and the prover shows that ``getSize`` never gets smaller. What it cannot prove is checked when the
  program runs, as for all contracts.
- The class can promise more, but its functions cannot require anything themselves.
- If a function is missing or different, the error is at the class. The parameters have the same names and types.
- ``@implements (Sized, Comparable<T>)`` is for several interfaces. An interface can be a template too.
- **A template can ask for a type that has an interface**, as in ``template <T : Sized>``. See :ref:`asks-for-interface`.
- If two interfaces of a class have the same function, the contracts of both hold. It is an error if one of them requires
  something, since the other does not say so.
- After a ``:``, an interface can name others, whose functions it has too.
- If both are public, the functions have to be public in the class.
- A result that is an interface stands for any class that has it. So ``Iterator<T> getReadIterator () const`` in an interface
  can be ``QueueIterator<T> getReadIterator () const`` in a class.
- An inherited function counts too, but only if the interface says nothing about it besides its parameters and its result.
  Otherwise the class has to replace it, or the base class has to have the interface.
- An interface has no annotations but ``@shared`` and ``@immutable``. In place of ``@noAlloc``, it says ``never allocates``, and also ``never waits`` if it is called in a ``synchronized`` block.

A template can use any class that has the functions it needs:

.. literalinclude:: ../../tests/docs/interfaces.lev
   :start-after: // [template]
   :end-before: // [template end]
   :dedent: 4

``levain query callers Sized`` lists the classes and interfaces that name an interface.

Objects of several classes
--------------------------

With ``@implements``, the class of each object is known when compiling. A class that has the interface after its ``:`` can
also be used where only the interface is known: as a variable, a parameter, a field, a result, or an element of an array.

.. literalinclude:: ../../tests/docs/interface_objects.lev

- It includes everything that ``@implements`` does. A class can have its base class there too, which comes first, as in
  ``class Button : Widget, Clickable``.
- ``@overrides`` is for functions of an interface, and ``override`` for those of a base class, which others can replace again. A function
  that is in both has both: ``@overrides``, and ``override`` on the next line. If only the base class names the interface, ``override`` is enough.
- A call through the interface depends on the object, so it costs as much as one of a
  :doc:`virtual function <inheritance>`. A call on a ``Button`` itself stays direct.
- What the page about :doc:`inheritance` says about contracts and about who has an object is true here as well. For a
  call through the interface, only what the interface says is known.
- The object stays what it is, and nothing is cut off. There is no way back from a ``Clickable`` to a ``Button``.
- ``levain query callers Button.click`` does not know which objects are behind a ``Clickable``. It says that whoever calls
  ``Clickable.click`` can get there.
- **Use** ``@implements`` **where it is enough.** With ``:``, each object has its own piece of memory, and an array holds
  references to them.
