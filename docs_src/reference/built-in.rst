Built-in Functions and Annotations
==================================

Functions
---------

The functions of a type have pages of their own: :doc:`../library/string`,
:doc:`../library/arrays` and :doc:`../library/memory`.

.. list-table::
   :header-rows: 1
   :widths: 35 65

   * - Function
     - Meaning
   * - ``print (a, b, ...)``
     - Writes numbers, characters, text and bools with spaces between them, and a new line
   * - ``check (c)``
     - An error if ``c`` is false; see :doc:`../guide/tests`
   * - ``int64 (x)``, ``float32 (x)``, ``bfloat16 (x)``, ...
     - Converts a number. It is an error if an integer does not fit. What is after the point is
       dropped. For a floating point type, the result is rounded, and infinite if it is too large.
   * - ``char (x)``, ``uint32 (c)``
     - The character with a number, which is an error if there is none, and the number of a character
   * - ``int8.truncate (x)``, ...
     - The lowest bits of an integer
   * - ``int64.wrappingAdd (a, b)``, ...
     - ``a + b``, which wraps around. Also ``wrappingSub`` and ``wrappingMul``.
   * - ``int64.saturatingAdd (a, b)``, ...
     - ``a + b``, or the highest or lowest value if it does not fit. Also ``saturatingSub``
       and ``saturatingMul``.
   * - ``float64.multiplyAdd (a, b, c)``, ...
     - ``a * b + c``, rounded once
   * - ``HttpStatus.fromNumber (x)``, ...
     - The value of an enum with this number, or ``null``
   * - ``copy (x)``
     - A copy of a value and everything that it points to, in the context where it goes
   * - ``old (x)``
     - In ``ensures``: the value at the call
   * - ``visited (values)``
     - In ``invariant``: the elements that the loop has gone through

Annotations
-----------

.. list-table::
   :header-rows: 1
   :widths: 35 65

   * - Annotation
     - Goes on
   * - ``@context``, ``@context (limit: 64MB)``
     - A block that releases its memory at its end
   * - ``@test``, ``@test (throws: TooLittleException, limit: 10s)``
     - A ``static`` function that ``levain test`` runs
   * - ``@noAlloc``
     - A function, a block or a loop that must not allocate memory
   * - ``@parallel``
     - A loop through an array :ref:`whose rounds run at the same time <parallel-loops>`
   * - ``@singleton``
     - A class with one object in the whole program, which ``getInstance`` gives to everybody
   * - ``@shared``
     - A class or an interface whose objects :doc:`several tasks </guide/tasks>` can use at once
   * - ``@immutable``
     - A class or an interface whose objects :ref:`never change <immutable-classes>`, so that a ``copy`` in the same context only counts
   * - ``@implements (Sized)``
     - A class that has the functions of an :doc:`interface </guide/interfaces>`
   * - ``@overrides``
     - A function that its class has because of an interface. It has to be there.
   * - ``@unproven ("reason")``
     - A block. It only documents the reason for now.
