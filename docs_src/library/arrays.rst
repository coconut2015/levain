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
     - ``count`` times the same value. It is an error if ``count`` is negative.
     - yes, unless it is empty
   * - ``values.length``
     - The number of elements, an ``int64``
     - no
   * - ``values[i]``
     - An element, from 0 on. It is an error if there is no such element.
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
     - Takes off the elements at the end until this many are left. It is an error if there are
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
   * - ``values.sort (less)``
     - Puts the elements in the order that ``less`` says. Equal ones can change places.
     - no
   * - ``values.removeIf (test)``
     - Takes out all elements for which ``test`` holds. The others keep their order.
     - no
   * - ``values.binarySearch (x, less: less)``
     - The index of the first element that is neither less nor greater than ``x``, or ``null``. The array has
       to be sorted by ``less``, and then this is much faster than ``indexOf``.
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
   * - ``values.slice (from: i, to: j)``
     - The elements from ``i`` up to the one before ``j``, for reading and without a copy
     - no
   * - ``values.contains (x)``
     - Whether an element is equal to ``x``. It goes through all of them. Only for
       elements that ``==`` can compare.
     - no
   * - ``copy (values)``
     - A new array with copies of all elements
     - yes, unless it is empty or only this statement has the array

A check for ``values[i]`` costs nothing when it is proved. The other functions are always
checked, and going outside of the array is an error. ``@noAlloc`` and ``never allocates``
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

Reading a part
--------------

``slice`` gives a part of an array without a copy, for a name, an argument or a loop:

.. literalinclude:: ../../tests/docs/arrays.lev
   :start-after: // [slice]
   :end-before: // [slice end]
   :dedent: 4

The array cannot change while the part is still used. A part does not keep the array, so
nothing that can last longer may have it: it cannot be returned, and cannot become a field or
an element. A function whose result can keep an argument does not take a part for it either.
``copy`` makes an array of its own from it.

Arrays with a cap
-----------------

A ``T[max]`` never gets longer than its cap, which can be any number:

.. literalinclude:: ../../tests/docs/arrays.lev
   :start-after: // [capped]
   :end-before: // [capped end]
   :dedent: 4

All of the room is made at once, so ``append`` and ``insert`` never allocate. Going over the
cap is an error, unless it is proved that it cannot happen, as with the ``if`` above.

.. list-table::
   :header-rows: 1
   :widths: 34 48 18

   * - Written as
     - Meaning
     - Allocates
   * - ``array (max: n)``
     - An empty array with room for ``n`` elements. ``[]`` has a cap of 0, and ``[a, b]``
       one of 2.
     - yes, unless ``n`` is 0
   * - ``values.maxLength``
     - The cap
     - no
   * - ``values.setMaxLength (n)``
     - Another cap. It is an error if the array is longer.
     - yes

It has all other functions of a ``T[]`` but ``capacity``, ``reserve`` and ``shrinkToFit``.
The two types never change into each other. A function that takes a ``const T[]`` can read a
``T[max]`` with ``values.slice (from: 0, to: values.length)``, and ``appendAll`` takes both.

Sorting and searching
---------------------

Some functions of arrays take a :doc:`lambda <../guide/lambdas>`:

.. literalinclude:: ../../tests/docs/arrays.lev
   :start-after: // [sort]
   :end-before: // [sort end]
   :dedent: 8

- ``less (a, b)`` says whether ``a`` has to be in front of ``b``. If neither is less than the other, they count as equal.
- ``sort`` works in place, and never calls ``less`` more often than about *n* log *n* times, up to a constant factor. The order of equal elements can change, so
  if it matters, ``less`` has to compare something else too.
- None of the three allocates anything itself, but a lambda can.
- If ``less`` contradicts itself, the order is not clear, but every element is still there. In C++, ``std::sort`` can then write
  outside the array.
- The prover knows how the length changes, but not that an array is sorted.
- ``sort`` and ``binarySearch`` also work for a ``T[max]`` and a ``T[SIZE]``, and ``removeIf`` for a ``T[max]``.

They are written in Levain, in the class ``Arrays`` of the module ``system``, which is built into the compiler. So no other
module can have the name ``system``. ``levain facts`` and ``levain query`` show them as ``system:Arrays.sort``.

Arrays with a fixed length
--------------------------

The length of a ``T[SIZE]`` is a part of its type, so it has to be known when compiling:

.. literalinclude:: ../../tests/docs/arrays.lev
   :start-after: // [fixed]
   :end-before: // [fixed end]
   :dedent: 4

- **It is in the variable or the object itself**, so making one never allocates, but making its elements can. A
  variable can have 65536 values in itself, with those of the objects and arrays inside.
- The compiler knows the length. So it can prove that ``a[2]`` exists here, and ``a[3]`` stops the program with an error.
- It is made with as many values as it has elements, as in ``[1, 2, 3]``, or with ``array (3, 0)``.
- The length is a number or the name of a constant, as in ``int64[8]`` and ``int64[Limits.SIZE]``. In a function that is
  a template, it can follow from the argument, as in ``addUp`` above.
- Another place for all of its elements needs ``copy``, as for an object, unless neither of the two can change.
- The elements can change, also with ``fill``, ``swap`` and ``reverse``, but nothing can be added or taken out.
- A function that takes a ``const T[]`` can read it with ``values.slice (from: 0, to: values.length)``.

Arrays inside arrays
--------------------

As in C++, the first brackets are those of the outer array, so they have the same order as in ``cells[row][column]``:

.. list-table::
   :header-rows: 1
   :widths: 30 70

   * - Written as
     - Meaning
   * - ``int64[2][3]``
     - 2 rows with 3 numbers each, as in ``[[1, 2, 3], [4, 5, 6]]``
   * - ``int64[][3]``
     - Any number of rows with 3 numbers each
   * - ``int64[2][]``
     - 2 arrays of any length
   * - ``int64[max][]``
     - An array with a cap, whose elements are arrays of any length

A ``?`` ends such a group: an ``int64[2]?[3]`` has 3 elements, and each is an ``int64[2]`` or ``null``.

The inner arrays change in their place, at any depth, and also in a field of an element, as in ``rows[i].cells``:

.. literalinclude:: ../../tests/docs/inner_arrays.lev
   :start-after: // [change]
   :end-before: // [change end]
   :dedent: 4

``array (rows, array (columns, 0))`` makes a new inner array for each row.

An array that can change has its inner arrays for itself. So what goes into it is new, or a ``copy``:

.. literalinclude:: ../../tests/docs/inner_arrays.lev
   :start-after: // [own]
   :end-before: // [own end]
   :dedent: 4

- Otherwise, a change of one row would also change the other one, as in Java or Python. Without ``copy``, it is an error.
- What is taken out, as with ``removeLast ()``, was only in there. So it can change without a ``copy``.
- ``fill`` and ``resize`` only work for elements without arrays that can change, since they put the same value into several places.
- One call can change two rows, as in ``Main.move (from: &table[i], to: &table[j])``. That ``i`` and ``j`` differ is proved, or checked when the program runs.
- In a ``@parallel`` loop over the rows, each round can change the elements of its row, but not its length.
