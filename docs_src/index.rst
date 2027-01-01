Levain Programming Language
===========================

Levain is a programming language for code that AI writes. Its initial goal is to
compete with Rust, C and C++ for system programming.

#. **The spec says what the code has to do.** A person writes it, or AI derives
   it from another spec. Much of it becomes contracts in the code, such as the
   ``ensures`` below.
#. **AI writes the code**, and much of that needs no help from people.
#. **The compiler checks the code against its contracts.** It proves as much as
   it can, and the program checks the rest while it runs.
#. **People review what matters most**: the contracts, the key decisions and the
   important algorithms, and not every line.

This function has such contracts:

.. literalinclude:: ../tests/docs/first.lev
   :start-after: // [largest]
   :end-before: // [largest end]
   :dedent: 4

``levain check`` proves all of this function: the result is one of the values,
none is larger, and no index is ever out of bounds.

**What a function promises comes first.**
   The contract is above the body, so a reviewer can start, and often end,
   there.

**Nothing is hidden.**
   There are no implicit conversions and no silent overflow, and only a value
   marked with ``?`` can be ``null``. One statement stands on each line.

**Memory without a garbage collector.**
   A text or an array is freed as soon as nothing refers to it, and a context
   releases everything in it at once. A value that would outlive its memory is a compile error. `CookMem
   <https://github.com/coconut2015/cookmem>`__ is built in.

**Prove, or try quickly.**
   ``--no-proof`` skips the proofs for a quick try. The program does the same
   either way.

AI starts with `SKILL.md <https://github.com/coconut2015/levain/blob/main/skills/levain/SKILL.md>`__, which
needs no compiler.

:doc:`getting-started/ideas` explains why the language is the way it is.

Status
------

This is version |version|, the very beginning. Small programs work, and much is
missing: see :doc:`reference/status`.

Levain is licensed under the `Apache License 2.0
<https://www.apache.org/licenses/LICENSE-2.0>`__.

.. toctree::
   :maxdepth: 2
   :caption: Getting Started
   :hidden:

   getting-started/installation
   getting-started/first-program
   getting-started/ideas

.. toctree::
   :maxdepth: 2
   :caption: Guide
   :hidden:

   guide/syntax
   guide/types
   guide/references
   guide/interfaces
   guide/inheritance
   guide/iterators
   guide/releasing
   guide/templates
   guide/lambdas
   guide/contracts
   guide/proofs
   guide/exceptions
   guide/every-path
   guide/transactions
   guide/memory
   guide/tasks
   guide/modules
   guide/tests
   guide/questions
   guide/builds

.. toctree::
   :maxdepth: 2
   :caption: Library
   :hidden:

   library/string
   library/arrays
   library/memory

.. toctree::
   :maxdepth: 2
   :caption: Reference
   :hidden:

   reference/command-line
   reference/built-in
   reference/status

.. toctree::
   :maxdepth: 1
   :caption: Project
   :hidden:

   GitHub repository <https://github.com/coconut2015/levain>
