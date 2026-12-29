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
     - One byte, a ``uint8``. It is a fault if there is no such byte.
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

There is no ``a + b`` for text, since an operator never allocates memory. ``a < b`` does not
exist either yet.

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

*Planned:* ``char``, ``text.chars ()`` to go through the characters, and ``StringBuilder``
for a text of many parts.
