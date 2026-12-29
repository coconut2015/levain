Arrays
======

``T[]`` is an array of any length. Its elements stand next to each other in memory.
Without ``const``, elements can change and it can grow. Then it has only one owner,
so a second name for it needs ``copy``. Arrays with ``const`` are shared without a copy.

Arrays inside of an array can be shared too, also between two elements after ``fill``. So what
``removeLast``, ``removeAt`` and ``removeSwap`` give back needs a ``const`` name if there are
arrays in it, and ``copy`` makes one of its own that can change.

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
   * - ``values.appendAll (others)``
     - Adds copies of all elements of another array
     - only to grow
   * - ``values.insert (index: i, value: x)``
     - Adds an element in front of the one at ``i``, or at the end if ``i`` is the length
     - only to grow
   * - ``values.removeLast ()``
     - Takes off the last element and gives it back
     - no
   * - ``values.removeAt (i)``
     - Takes out an element and gives it back. Those after it move up.
     - no
   * - ``values.removeSwap (i)``
     - The same, but the last element takes its place. It is fast, and changes the order.
     - no
   * - ``values.removeRange (from: i, to: j)``
     - Takes out the elements from ``i`` up to the one before ``j``
     - no
   * - ``values.truncate (length)``
     - Takes off the elements at the end until this many are left. It is a fault if there are
       fewer already.
     - no
   * - ``values.clear ()``
     - Takes out all elements
     - no
   * - ``values.resize (length: n, value: x)``
     - Takes off elements at the end, or adds ``x`` until there are ``n``
     - only to grow
   * - ``values.fill (x)``
     - Sets all elements to the same value
     - no
   * - ``values.swap (i, j)``
     - Exchanges two elements
     - no
   * - ``values.reverse ()``
     - Turns the order around
     - no
   * - ``values.capacity``
     - How many elements there is room for. Equal arrays can have different room, so the
       prover only knows that it is not less than the length.
     - no
   * - ``values.reserve (count)``
     - Makes room for ``count`` elements in total. It is only about speed.
     - only to grow
   * - ``values.shrinkToFit ()``
     - Gives back the room that is not used
     - yes
   * - ``values.indexOf (x)``
     - The first index of an element that is equal to ``x``, or ``null``
     - no
   * - ``values.contains (x)``
     - Whether an element is equal to ``x``. It goes through all of them. Only for
       elements that ``==`` can compare.
     - no
   * - ``copy (values)``
     - A new array with copies of all elements
     - yes, unless it is empty or only this statement has the array

A check for ``values[i]`` costs nothing when it is proved. The other functions are always
checked, and going outside of the array is a fault. ``@noAlloc`` and ``never allocates``
allow none of those that allocate, also not if there is room.

Taking out an element changes the array, so it is a statement, or all of what a name gets:
``const int64 last = values.removeLast ()``.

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

Inserting and removing
----------------------

.. literalinclude:: ../../tests/docs/arrays.lev
   :start-after: // [change]
   :end-before: // [change end]
   :dedent: 4

The prover knows the new length and the new elements after each of these functions.

Copying
-------

.. literalinclude:: ../../tests/docs/arrays.lev
   :start-after: // [copy]
   :end-before: // [copy end]
   :dedent: 4

*Planned:* sorting, reading a part without a copy, changing an array inside an array, and
arrays with a largest length, ``T[max]``.
