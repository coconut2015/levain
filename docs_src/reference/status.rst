Status
======

What works is described in the guide. This is what does not work yet.

**Parsed, but not supported:** ``@asm``, ``@simd``,
``@when``, ``@config`` and annotations of libraries. The compiler says so when it finds
one.

**Not there yet:** constructors, critical sections, ``StringBuilder``, files and a standard library.

**Limits of what is there:**

- A module can use others by their path or from Git, but not as a compiled library.
- A ``PublishedContext`` cannot have a ``Link`` in it. See :doc:`../guide/tasks`.
- ``levain query`` does not know which tests reach a place; ``levain test --covers`` does.
- A ``Context<T>`` can be in a field of an object, but not in an array, a ``?``, another ``Context``, or a class with others above or below it. In a singleton, it has to be a ``SharedContext``, a ``ReadWriteContext``, a ``PublishedContext``, a ``MessageQueue`` or an ``Atomic``.
- A ``MessageQueue`` cannot hand over something ``Releasable``, or an object of a class with ``virtual`` functions. An object with a ``Link`` goes in its ``Context``.
- A function cannot return an array of links.
- The prover only knows whether two links are the same, and not which context one belongs to, so each use of one is checked when the program runs.
- Going over the limit of a context is an error like all others. It is meant to be an exception,
  so that a program can tell it apart.
- An element of an array can only change through a variable or a field,
  as in ``values[i].name = x`` and ``this.values[i] = x``, and not when it holds arrays itself, unless its class
  has ``virtual`` functions.
- A lambda cannot be in a contract.
- An object with the interface ``Releasable`` cannot be in an array, and cannot be ``null``. See :doc:`../guide/releasing`.
- There is no function yet that says which of two texts comes first. ``<`` is only for numbers, since the order of texts
  depends on upper and lower case, the locale and more.
- A ``T[SIZE]`` cannot have objects of classes with ``virtual`` functions.
- A ``T[]`` that a function returns has to be copied before it can change, or be kept for the caller.
- An override cannot call the function that it replaces, and a class with ``virtual`` functions cannot have
  a field with ``&``, or one of its own type outside an array. The same holds for a class with an interface after its ``:``,
  so an iterator that refers to a container has ``@implements (Iterator<T>)``.
- ``for (T& element in elements)`` does not work for elements that hold arrays, neither for an array nor for an iterator.
- A function that hands out a part that can change cannot do anything else, such as
  counting its calls.
- A stack that is too deep crashes the program instead of ending it with an error.
- The prover knows nothing about the values of floating point calculations, and
  little about text but its length.

**Where it runs:** Linux and macOS, with GCC or Clang.
