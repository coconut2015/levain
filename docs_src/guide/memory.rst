Memory
======

Levain has no garbage collector, and nothing to free by hand. The compiler frees
what it knows nobody uses any more. Everything else belongs to a *context*, which
releases all that is left in one step. This is
`CookMem <https://github.com/coconut2015/cookmem>`__, built into the language.

Freed on its own
----------------

.. literalinclude:: ../../tests/docs/memory.lev
   :start-after: // [freed]
   :end-before: // [freed end]
   :dedent: 4

Each round makes a label, which is freed at the end of the round. So the loop needs
memory for one label at a time, however many names there are.

- **An array that can change** has only one owner. It is freed when its variable or
  field gets another one, and at the end of the block that its variable is in.
- **A text or an array that is new**, and that no second name, object or array got,
  is freed at the same moments. Without a name, as in the middle of
  ``String.concat (String.concat (a, b), c)``, it is freed after the statement or at the
  end of the block.
- **A result** takes its memory along. The caller frees it if every ``return`` gives back
  something new, for which ``levain facts`` says *result is new*.

If the compiler cannot tell whether a second name is left, it keeps the memory until
the end of the context. This never depends on a proof. These stay until then:

- a text that is stored in an object or an array, or that has a second name
- an array of an object that is itself an element of an array
- a ``const`` array of an object, since it can be shared
- what a function gives back if it can also be a literal or one of its arguments, or a variable
  that once had a text which was not new, as in ``String line = prefix``

Contexts
--------

A program starts with one context. ``@context`` gives a block one of its own, and
``promote`` copies a value out of it, with everything that it points to:

.. literalinclude:: ../../tests/docs/memory.lev
   :start-after: // [context]
   :end-before: // [context end]
   :dedent: 4

- Everything that the block allocates, also in functions that it calls, is
  released at its end at the latest.
- ``limit`` is the most memory that it can take, in ``KB``, ``MB`` or ``GB``. Going
  over it is a fault. It also limits how long a text in the block can get, so
  leave it out if you do not know how much is needed.

Without ``promote``, the compiler finds the mistake:

.. code-block:: text

   example.lev:14:21: error: this value is released at the end of its context, before 'outer'; use 'promote' to keep it

When to use one
---------------

A context pays off when much is temporary and little is kept: one request or one
file, with objects and texts that refer to each other. It also sets a limit. For a few
texts in a loop it is not needed, since they are freed anyway, and each ``promote`` is
a copy.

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
