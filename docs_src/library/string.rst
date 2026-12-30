String
======

A ``String`` is a text in UTF-8 that never changes. So it can be shared: giving it to a
function, or storing it in an object or an array, copies no bytes. The bytes are
freed with the last name that has the text. See :doc:`../guide/memory`.

.. list-table::
   :header-rows: 1
   :widths: 34 48 18

   * - Written as
     - Meaning
     - Allocates
   * - ``text.byteLength``
     - The number of bytes, an ``int64``. ``"é"`` has two.
     - no
   * - ``text[i]``
     - One byte, a ``uint8``. It is an error if there is no such byte.
     - no
   * - ``text.chars ()``
     - An iterator over the characters
     - no
   * - ``text.charLength ()``
     - The number of characters. It goes through the whole text. ``"é"`` has one.
     - no
   * - ``a == b``, ``a != b``
     - Compares the bytes
     - no
   * - ``String.concat (a, b)``
     - A new text with both
     - yes, unless both are empty
   * - ``copy (text)``, ``promote (text)``
     - The same text in the current or the outer context
     - only if it is in another one

There is no ``a + b`` for text, since an operator never allocates memory. There is no ``a < b`` either, since
the order of texts depends on upper and lower case, the locale and more.

Joining
-------

.. literalinclude:: ../../tests/docs/strings.lev
   :start-after: // [join]
   :end-before: // [join end]
   :dedent: 4

The prover knows how long the result is. The text in the middle is freed at once.

Going through the bytes
-----------------------

.. literalinclude:: ../../tests/docs/strings.lev
   :start-after: // [bytes]
   :end-before: // [bytes end]
   :dedent: 4

Going through the characters
----------------------------

A ``char`` is a character of Unicode, and has 32 bits. In UTF-8 it takes one to four bytes:

.. literalinclude:: ../../tests/docs/strings.lev
   :start-after: // [chars]
   :end-before: // [chars end]
   :dedent: 4

``text.chars ()`` is only the text and a position in it. It reads one character after the other, and converts
nothing in advance. :doc:`../guide/types` has more about ``char``.

*Planned:* ``StringBuilder`` for a text of many parts.
