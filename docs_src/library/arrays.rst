Arrays
======

``T[]`` is an array of any length. Its elements stand next to each other in memory.
Without ``const``, elements can change and it can grow. Then it has only one owner,
so a second name for it needs ``copy``. Arrays with ``const`` are shared without a copy.

.. list-table::
   :header-rows: 1
   :widths: 34 48 18

   * - Written as
     - Meaning
     - Allocates
   * - ``[a, b, c]``
     - An array with these elements
     - yes, unless it is empty
   * - ``array (count, value)``
     - ``count`` times the same value. It is a fault if ``count`` is negative.
     - yes, unless it is empty
   * - ``values.length``
     - The number of elements, an ``int64``
     - no
   * - ``values[i]``
     - An element, from 0 on. It is a fault if there is no such element.
     - no
   * - ``values[i] = x``
     - Changes an element. The array must not be ``const``.
     - no
   * - ``values.append (x)``
     - Adds an element at the end. The array must not be ``const``.
     - only to grow
   * - ``values.contains (x)``
     - Whether an element is equal to ``x``. It goes through all of them. Only for
       elements that ``==`` can compare.
     - no
   * - ``copy (values)``
     - A new array with copies of all elements
     - yes, unless it is empty or only this statement has the array

A check for an index costs nothing when it is proved.

Making and changing
-------------------

.. literalinclude:: ../../tests/docs/arrays.lev
   :start-after: // [make]
   :end-before: // [make end]
   :dedent: 4

Growing
-------

.. literalinclude:: ../../tests/docs/arrays.lev
   :start-after: // [append]
   :end-before: // [append end]
   :dedent: 4

``append`` first makes room for 8 elements, and for twice as many each time the array is
full. So adding many elements moves each of them only a few times.

Copying
-------

.. literalinclude:: ../../tests/docs/arrays.lev
   :start-after: // [copy]
   :end-before: // [copy end]
   :dedent: 4

*Planned:* inserting, removing, sorting, searching, ``reserve``, and arrays with a
largest length, ``T[max]``.
