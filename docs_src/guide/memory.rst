Memory
======

Levain has no garbage collector and nothing to free by hand. Memory belongs to a
*context*, and everything in it is released at once, at the end of the context.
This is `CookMem <https://github.com/coconut2015/cookmem>`__, built into the
language.

Contexts
--------

A program starts with one context. ``@context`` gives a block one of its own:

.. literalinclude:: ../../tests/docs/memory.lev
   :start-after: // [context]
   :end-before: // [context end]
   :dedent: 4

- Everything that the block allocates, also in functions that it calls, is
  released at its end.
- ``limit`` is the most memory that it can take, in ``KB``, ``MB`` or ``GB``. Going
  over it is a fault.
- ``promote`` copies a value, with everything that it points to, to where it is
  going.

Without ``promote``, the compiler finds the mistake:

.. code-block:: text

   example.lev:14:21: error: this value is released at the end of its context, before 'outer'; use 'promote' to keep it

So use a context for work with many temporary values: one request, one file, one
round of a long loop.

Arrays that grow
----------------

.. literalinclude:: ../../tests/docs/memory.lev
   :start-after: // [append]
   :end-before: // [append end]
   :dedent: 4

``append`` makes the array longer, in place when the memory after it is free.
Moving it is safe, since an array that can change has no other name.

What allocates
--------------

Array literals, ``array``, ``append``, ``copy``, ``promote`` and
``String.concat``. ``copy`` and ``promote`` allocate nothing for an object without text
and arrays. ``never allocates`` on a function, or ``@noAlloc`` on a function, a block or a
loop, makes any of these an error. ``Memory.used ()`` is the size of the current
context in bytes.
