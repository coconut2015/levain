Types and Values
================

.. list-table::
   :header-rows: 1
   :widths: 30 70

   * - Type
     - Values
   * - ``int8`` ``int16`` ``int32`` ``int64``
     - Signed integers
   * - ``uint8`` ``uint16`` ``uint32`` ``uint64``
     - Unsigned integers
   * - ``float32`` ``float64``
     - Floating point numbers
   * - ``bool``
     - ``true`` and ``false``
   * - ``String``
     - Text that never changes. ``text.byteLength`` is its length in UTF-8, and
       ``text[i]`` one of its bytes, a ``uint8``.
   * - ``T[]``
     - An array: elements next to each other, with a ``.length``
   * - ``T?``
     - A ``T``, or ``null``

Numbers
-------

Nothing is converted silently:

.. code-block:: levain

   const int32 count = 500
   const int64 total = int64 (count)
   const int8 small = int8.truncate (count)

``int8 (count)`` is a *fault* if the number does not fit, and so is any result that
is too large. A fault stops the program with a message. ``int8.truncate`` keeps the
lowest bits instead, and ``int8.wrappingAdd (a, b)``, ``wrappingSub`` and
``wrappingMul`` wrap around.

A literal takes the type that is needed. Without one it is an ``int64``, or a
``float64`` if it has a point.

Values that can be missing
--------------------------

Only a value whose type ends with ``?`` can be ``null``, and it has to be compared
with ``null`` before it is used. So ``null`` never crashes a program:

.. literalinclude:: ../../tests/docs/optional.lev
   :start-after: // [find]
   :end-before: // [find end]
   :dedent: 4

This works for names that never change. Give a field or a variable that
can change a ``const`` name first.

Arrays
------

.. code-block:: levain

   int64[] values = [3, 1, 2]
   values[0] = 5
   values.append (4)
   print (values.length, values.contains (4))

An array that can change belongs to one variable. Another name for its elements is
an error, and ``copy (values)`` makes an array of its own. So no change ever
surprises code somewhere else.

``contains`` looks at one element after the other, so it takes longer for a longer
array.

Text
----

``String.concat (a, b)`` joins two texts. There is no ``a + b`` for text, since an
operator never allocates memory. A ``String`` never changes, so it is shared
without ``copy``.
