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
   * - ``float16`` ``bfloat16`` ``float32`` ``float64``
     - Floating point numbers
   * - ``bool``
     - ``true`` and ``false``
   * - ``char``
     - A character of Unicode, such as ``'A'`` and ``'é'``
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

``int8 (count)`` is an *error* if the number does not fit, and so is any result that
is too large. An error stops the program with a message. ``int8.truncate`` keeps the
lowest bits instead, and ``int8.wrappingAdd (a, b)``, ``wrappingSub`` and
``wrappingMul`` wrap around. ``int8.saturatingAdd (a, b)``, ``saturatingSub`` and
``saturatingMul`` stop at the highest and the lowest value, so 100 + 100 is 127.

``int64.parse (text)`` reads a number, and so does each other integer type. It throws a ``NumberFormatException``
if the text is no number, or one that does not fit. ``int64.tryParse (text)`` gives ``null`` then, so its result is an ``int64?``:

.. literalinclude:: ../../tests/docs/number_parse.lev
   :start-after: // [parse]
   :end-before: // [parse end]
   :dedent: 4

- Use ``tryParse`` if wrong input is a part of the normal work, such as what somebody types.
- A number has digits, with a ``-`` or ``+`` in front of them or without. Nothing else is allowed, also no spaces.
  Types such as ``uint64`` allow no ``-``.

``float32.multiplyAdd (a, b, c)`` is ``a * b + c``, rounded only once. The compiler
never does that by itself.

``float16`` and ``bfloat16`` both have 16 bits. A ``float16`` has about three digits, and
goes up to 65504. A ``bfloat16`` has about two, and goes as far as a ``float32``. They calculate as the
larger ones do: each result is rounded once, and is the same on every processor. They save
memory, but are slower than ``float32``, so long calculations are better done in that.

A literal takes the type that is needed. Without one it is an ``int64``, or a
``float64`` if it has a point.

Characters
----------

A ``char`` is written with single quotes. ``'\n'``, ``'\t'``, ``'\''`` and ``'\\'`` need a backslash, and
``'\u{e9}'`` is the character with that number, an ``é``.

- **It is not a number.** ``uint32 (c)`` is its number, and ``char (x)`` is the character with a number. That is an error
  if there is none, as for the halves of a pair in UTF-16.
- ``==`` and ``!=`` compare two of them, and ``switch`` works too. ``<`` is only for numbers, as in
  ``uint32 (left) < uint32 (right)``.
- ``'A'`` is also a ``uint8`` where one is expected, as in ``text[0] == 'A'``. That does not work for ``'é'``, which has two
  bytes in UTF-8.
- What a reader sees as one letter can be several characters, such as an ``e`` with an accent after it.

Bits
----

``a & b``, ``a | b``, ``a ^ b``, ``~a``, ``a << n`` and ``a >> n`` work on all integers.
The result has the type of ``a``, and ``n`` can be any integer:

.. literalinclude:: ../../tests/docs/numbers.lev
   :start-after: // [bucket]
   :end-before: // [bucket end]
   :dedent: 4

- **Only these operators drop bits.** ``x << 63`` is no error, but ``x + 1`` is one if it does
  not fit.
- Shifting by a negative number, or by all the bits of the type or more, is an error.
- ``>>`` keeps the sign, so it rounds down: ``-7 >> 1`` is -4, and ``-7 / 2`` is -3.
- Next to other operators they need parentheses, as in ``(a & b) == 0``.
- The prover knows the result of a shift by a number, such as ``x >> 3``, and of ``&`` with a
  number whose lowest bits are all set, such as ``x & 15``. Of anything else it knows only the
  sign and the size.

One of two values
-----------------

``a ? b : c`` is ``b`` if ``a`` is true, and otherwise ``c``. Only that side is evaluated. It
is mostly for contracts, which are a single expression:

.. literalinclude:: ../../tests/docs/numbers.lev
   :start-after: // [larger]
   :end-before: // [larger end]
   :dedent: 4

Both sides have the same type: a number, a ``bool``, a ``char``, an enum or a text, or one of these that can be
``null``. There is no ``?:`` inside of another one.

Enums
-----

An ``enum`` is a type with a fixed list of values. They can have numbers, whose type is
after the ``:``, and then all of them have one:

.. literalinclude:: ../../tests/docs/enums.lev
   :start-after: // [enums]
   :end-before: // [enums end]

Nothing converts between an enum and a number silently. ``fromNumber`` is ``null`` if no
value has the number:

.. literalinclude:: ../../tests/docs/enums.lev
   :start-after: // [numbers]
   :end-before: // [numbers end]
   :dedent: 8

- ``Color.RED.index`` is the position in the list, starting with 0. It is for the index of an
  array, and not for files, since it changes when somebody adds a value in front.
- ``==`` and ``!=`` compare two values of the same enum. There is no order.
- ``print`` cannot write a value, only its ``index`` or its number.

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
