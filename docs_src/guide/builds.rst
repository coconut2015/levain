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

Only what changed
-----------------

A debug build of a module compiles only what is different since the last one. ``build``, ``run`` and
``test`` share this:

- The objects are in ``build/objects`` next to ``module.toml``. **Deleting** ``build`` **loses time and
  nothing else.** The objects have a ``.gitignore``, so Git does not see them.
- Some files of the module share an object. It is made again if its C++ changes, or the C++ compiler, its
  options or any header. ``levain`` asks the compiler for these, which takes about 0.06 seconds. So a new
  comment compiles nothing, and neither does a file that was only touched.
- Several files are compiled at once.
- Objects that nobody used for a day go away, but for the last few of each file.

Proofs are kept too, for every command and both kinds of builds, in ``build/levain.db``:

- The questions about the functions of a class are asked again only if they are different. That is so if
  one of these functions changes, or the contract of a function that they call, or the fields of a class that
  they use. A comment proves nothing again, and neither does a change back to what was there before.
- With another version of Z3, everything is proved again. Only ``levain query`` does not start Z3 to find that out,
  so run ``levain check`` after installing one.
- What cannot be proved is kept as well, so the same mistake is reported at once.
- Each question has a limit of steps, so a slow computer proves the same as a fast one. There is a limit of a
  minute too, for the rare steps that take long, and a question that ends that way is asked again.
- Proofs that nobody used for 30 days go away.

A program that is a single file keeps nothing.

A release build is one C++ file, so that any function can become a part of its caller. So is a program
that is a single file.
