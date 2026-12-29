A First Program
===============

Save this as ``first.lev``:

.. literalinclude:: ../../tests/docs/first.lev

Run it:

.. code-block:: console

   $ levain run first.lev
   the largest is 41

Then look at what is proved:

.. code-block:: console

   $ levain check first.lev
   first.lev: proved 6 of 6 checks

Break it
--------

Change ``if (value > best)`` to ``if (value < best)`` and check it again:

.. code-block:: console

   $ levain check first.lev
   first.lev:13:13: note: not proved: this 'invariant' holds
       it could fail with best = 5, value = 9, values.length = 3
   first.lev: proved 5 of 6 checks; the program makes the other 1 when it runs

The numbers of the example can be others. The program still runs, but it makes this check itself, and stops there:

.. code-block:: console

   $ levain run first.lev
   first.lev:13: fault: this does not hold: invariant forall (const int64 v in visited (values)) v <= best

Next, read about the :doc:`syntax <../guide/syntax>`, or go straight to
:doc:`contracts <../guide/contracts>`.
