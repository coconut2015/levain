Status
======

What works is described in the guide. This is what does not work yet.

**Parsed, but not supported:** lambdas, ``@asm``, ``@parallel``, ``@simd``,
``@when``, ``@config`` and annotations of libraries. The compiler says so when it finds
one.

**Not there yet:** constructors, inheritance, ``@implements``, ``Closeable``,
critical sections, the database with ``levain query``, ``enum`` and ``switch``, ``?:``, bit
operations, ``char`` and ``StringBuilder``, generics, modules, interfaces, tasks, files and a standard library.

**Limits of what is there:**

- Going over the limit of a context is a fault. It is meant to be an error that
  can be caught.
- An element of an array can only change through a variable or a field,
  as in ``values[i].name = x`` and ``this.values[i] = x``, and not when it holds arrays itself.
- Texts in objects and arrays, and texts with a second name, are only released at the
  end of a context. See :doc:`../guide/memory`.
- A function that hands out a part that can change cannot do anything else, such as
  counting its calls.
- A stack that is too deep crashes the program instead of ending it with a fault.
- The prover knows nothing about the values of floating point calculations, and
  little about text but its length.

**Where it runs:** Linux and macOS, with GCC or Clang.
