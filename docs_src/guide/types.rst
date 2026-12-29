Types and Values
================

.. list-table::
   :header-rows: 1
   :widths: 30 70

   * - Type
     - Values
   * - ``i8`` ``i16`` ``i32`` ``i64``
     - Signed integers
   * - ``u8`` ``u16`` ``u32`` ``u64``
     - Unsigned integers
   * - ``f32`` ``f64``
     - Floating point numbers
   * - ``bool``
     - ``true`` and ``false``
   * - ``str``
     - Text that never changes. ``.length`` is in bytes.
   * - ``[T]``
     - A slice: elements next to each other, with a ``.length``
   * - ``T?``
     - A ``T``, or ``none``

Numbers
-------

Nothing is converted silently:

.. code-block:: levain

   let count: i32 = 500
   let total: i64 = i64(count)
   let small: i8 = truncate_i8(count)

``i8(count)`` is a *fault* if the number does not fit, and so is any result that
is too large. A fault stops the program with a message. ``truncate_i8`` keeps the
lowest bits instead, and ``wrapping_add``, ``wrapping_sub`` and ``wrapping_mul``
wrap around.

A literal takes the type that is needed. Without one it is an ``i64``, or an
``f64`` if it has a point.

Values that can be missing
--------------------------

There is no null. Only a value whose type ends with ``?`` can be missing, and it
has to be compared with ``none`` before it is used:

.. literalinclude:: ../../tests/docs/optional.lev
   :start-after: // [find]
   :end-before: // [find end]

This works for names that never change. Give a field or a ``let mut`` variable a
name with ``let`` first.

Slices
------

.. code-block:: levain

   let mut values = [3, 1, 2]
   values[0] = 5
   append(mut values, 4)

A slice that can change belongs to one variable. Another name for its elements is
an error, and ``copy(values)`` makes a slice of its own. So no change ever
surprises code somewhere else.
