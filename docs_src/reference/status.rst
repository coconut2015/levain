Status
======

What works is described in the guide. This is what does not work yet.

**Parsed, but not supported:** lambdas, ``use``, ``@asm``, ``@parallel``, ``@simd``,
``@when``, ``@config`` and annotations of libraries. The compiler says so when it finds
one.

**Not there yet:** generics, modules, interfaces, tasks, files and a standard library.

**Limits of what is there:**

- Going over the limit of a context is a fault. It is meant to be an error that
  can be caught.
- An element of a slice can only change through a variable, as in
  ``values[i].name = x``, and not when it holds slices itself.
- A stack that is too deep crashes the program instead of ending it with a fault.
- The prover knows nothing about the values of floating point calculations, and
  little about text but its length.

**Where it runs:** Linux and macOS, with GCC or Clang.
