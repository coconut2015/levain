Proofs
======

Every contract, index and calculation that could go wrong is a *check*. The
compiler asks the solver Z3 whether a check can fail:

- If it cannot, the check is **proved**, and the program does not make it.
- Otherwise the program makes the check when it runs, and stops with an error if it
  fails.

So a proof only ever makes a program faster. It never changes what it does. That
is why a proved contract stays in the program if it allocates memory, or if it
calls a function that may never return, such as one with a ``while`` loop or one that
calls itself: the memory counts
for the limit of a context, and without the call the program would go on.

.. code-block:: console

   $ levain check average.lev
   average.lev:8:17: note: not proved: the result of '+' fits into int64
       it could fail with sum = 9223372036854775807, value = 1, values.length = 1
   average.lev:10:20: note: not proved: '/' does not divide by zero or overflow
       it could fail with sum = 0, values.length = 0
   average.lev: proved 0 of 2 checks; the program makes the other 2 when it runs

The second note is a mistake in the function: it has no answer for an empty
array. ``requires values.length > 0`` fixes it.

An example shows one state that fits everything the prover knows. It may be one
that cannot really happen, which means that the prover needs to be told more.

Helping the prover
------------------

**Loops need invariants.** The prover forgets what a loop changes, and knows only
its invariants afterwards. This one makes the whole search provable:

.. literalinclude:: ../../tests/prove/sort.lev
   :start-at: static const int64? find
   :end-before: static const int32 main
   :dedent: 4

**Loops that count need fewer.** The variable of a ``for`` that only goes up never
goes below its start. If the loop goes up by one to an end that stays the same,
it never goes past that end either. So ``values[i]`` is proved without an
invariant here:

.. code-block:: levain

   for (int64 i = 0; i < values.length; ++i)
   {
       print (values[i])
   }

**Calls need contracts.** The prover does not look into a function that is called.
It knows what ``ensures`` says, and a few facts that the compiler finds out by
itself, such as which fields the function changes, also before an exception.
``levain facts`` shows them:

.. code-block:: text

   Account.transferTo
       changes this.balance, other.balance
       can throw TooLittleException, after changing nothing

So ``this.id`` is still the same after a call, and after a ``catch`` the balances are
too. Everything else that a caller relies on belongs into ``ensures``.

``--strict`` makes everything that is not proved an error. The programs in
:source:`tests/prove` show more, such as a sorting function that is proved
completely.

What a proof relies on
----------------------

A proof is as good as the parts that it trusts: the prover of Levain and Z3, the
C++ compiler, and the contract. A contract that leaves something out is proved
all the same, so read it with care.
