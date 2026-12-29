Built-in Functions and Annotations
==================================

Functions
---------

.. list-table::
   :header-rows: 1
   :widths: 35 65

   * - Function
     - Meaning
   * - ``print(a, b, ...)``
     - Writes numbers, text and bools with spaces between them, and a new line
   * - ``i64(x)``, ``f32(x)``, ...
     - Converts a number. It is a fault if it does not fit.
   * - ``truncate_i8(x)``, ...
     - The lowest bits of an integer
   * - ``wrapping_add(a, b)``
     - ``a + b``, which wraps around. Also ``wrapping_sub`` and ``wrapping_mul``.
   * - ``array(count, value)``
     - A slice with ``count`` times the same value
   * - ``append(mut slice, value)``
     - Makes a slice longer. The slice has to be a ``mut`` variable.
   * - ``copy(x)``
     - A copy of a value and everything that it points to
   * - ``promote(x)``
     - A copy that outlives the ``@context`` block around it
   * - ``memory_used()``
     - The size of the current context in bytes
   * - ``old(x)``
     - In ``ensures``: the value at the call
   * - ``visited(slice)``
     - In ``invariant``: the elements that the loop has gone through

Annotations
-----------

.. list-table::
   :header-rows: 1
   :widths: 35 65

   * - Annotation
     - Goes on
   * - ``@error``
     - A struct that can be raised with ``fail``
   * - ``@context``, ``@context(limit: 64MB)``
     - A block that releases its memory at its end
   * - ``@no_alloc``
     - A function, a block or a loop that must not allocate memory
   * - ``@unproven("reason")``
     - A block. It only documents the reason for now.
