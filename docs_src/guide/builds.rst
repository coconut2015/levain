Two Kinds of Modes
==================

Proofs and optimization are separate choices, and any two can be combined:

.. list-table::
   :header-rows: 1
   :widths: 24 38 38

   * -
     - ``--debug`` (default)
     - ``--release``
   * - ``--no-proof``
     - Trying something out: the shortest wait
     - Measuring something before it is proved
   * - ``--proof`` (default)
     - Everyday work
     - What you ship

- ``--no-proof`` does not start the prover, and does not need Z3. Every check is made
  when the program runs.
- ``--proof`` removes the checks that are proved.
- ``--strict`` accepts only a program where everything is proved.
- ``--debug`` compiles fast, and a debugger such as ``gdb`` or ``lldb`` shows the lines
  of the ``.lev`` file.
- ``--release`` optimizes.

**The program does the same in all of them.** In particular, ``--release`` never
drops a check that is not proved. ``never faults`` is the one promise that only
proofs can keep, so ``--no-proof`` says that it is not checked.
