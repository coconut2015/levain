Memory
======

.. list-table::
   :header-rows: 1
   :widths: 34 48 18

   * - Written as
     - Meaning
     - Allocates
   * - ``Memory.used ()``
     - The size of the current context in bytes, an ``int64``. It also counts memory that was
       freed and is kept for later.
     - no
   * - ``copy (x)``
     - A copy of a value and everything that it points to, in the current context
     - for arrays, and for texts of another context
   * - ``promote (x)``
     - The same in the context around the ``@context`` block
     - for arrays, and for texts of another context

.. literalinclude:: ../../tests/docs/memory_used.lev
   :start-after: // [used]
   :end-before: // [used end]
   :dedent: 4

Each array is freed at the end of its round, so a thousand of them need no more
memory than one. :doc:`../guide/memory` explains when memory is freed and what
``@context`` is for.
