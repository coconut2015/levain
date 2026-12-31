All or Nothing
==============

Often several changes belong together: if one of them fails, none of them should stay. A block with ``transaction`` does that:

.. literalinclude:: ../../tests/docs/transactions.lev
   :start-after: // [buy]
   :end-before: // [buy end]
   :dedent: 4

**If an exception or an error leaves the block, everything in the parentheses is as it was before.** The exception then goes on
as usual. A ``return``, a ``break`` and a ``continue`` are no failures, so the changes stay.

Without the block, a customer without money for the second item would have paid for the first one. The prover knows what the
block does, so the ``ensures`` is proved here.

What is in the parentheses
--------------------------

**All from outside that the block changes.** If one is missing, the compiler says so, also if a function changes it that the
block calls. So nobody has to look for what is undone and what is not. The variables of the block itself do not belong there,
since they are gone anyway. Something that the block never changes is a mistake too.

- It is a name, or a field of a name: ``total``, ``this``, ``this.balance``, ``account.items`` or
  ``Registry.getInstance ().count``. An element of an array gets a name with a loop, or as the parameter of a function.
- There is no ``&``, since all of it changes.
- What is ``const`` cannot be there.

**Some things cannot be brought back**, so the compiler does not take them:

- An object that is ``Closeable``. Its other fields can be there, but none that ``isClosed ()`` looks at. The block
  also cannot close something from outside, or hand it over.
- An object with a field with ``&`` that can change. What it refers to needs a name of its own.
- A whole singleton. Its fields can be there.

What is outside of the program stays as it is. ``print`` is allowed, and what it wrote is not taken back.

Catching errors
---------------

A block that catches errors cannot change anything from outside, since an error could stop it halfway. With a ``transaction``
in it, nothing stays halfway, so there it can:

.. literalinclude:: ../../tests/docs/transactions.lev
   :start-after: // [errors]
   :end-before: // [errors end]
   :dedent: 4

The ``transaction`` has to be inside of the ``try``. Otherwise the error would be caught before anything is undone.
An object with an :ref:`invariant <class-invariants>` that an error has left in the middle of a change is whole again, if it was
before the block.

What happens when it fails
--------------------------

1. Each ``finally`` in the block runs, and what the block has made is closed.
2. What is in the parentheses is put back.
3. Then come each ``finally``, ``close ()`` and ``catch`` around the block.

So what a ``finally`` in the block changes is undone too, and one around the block finds the old values. If something fails after
the end of the block, its changes stay. A ``transaction`` can be in another one, also in a function that the block calls. If the
outer one fails, it undoes what the inner one has done.

What it costs
-------------

**The block starts with a copy of what is in the parentheses**, with all texts and arrays in it. So for a large object with one
number that changes, write the number: ``transaction (this.count)``. Numbers cost nothing.

- Putting back needs no memory, so it cannot fail. Making the copy can, before anything has changed.
- The copy is in the memory of the current context. So in an ``@context`` block, there can be no ``transaction`` for
  an array from outside of it. The other way round works.
- After a failure, a text or an array is another one with the same content. So the compiler does not allow that another name
  still refers to it. ``levain facts`` shows this as ``can replace``.
