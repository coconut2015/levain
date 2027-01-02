Parts and References
====================

An object is a value, and a second one is only made where the program says
``copy``. Everything else works without a copy:

- A parameter with ``const`` is passed without one, however large the object is.
- The element of a ``for`` is the one in the array.
- A function can hand out a part of its object, and an object can refer to
  another one. Both are written with ``&`` after the type, as in C++.

Handing out a part
------------------

.. literalinclude:: ../../tests/docs/references.lev
   :start-after: // [bank]
   :end-before: // [bank end]

``Account&`` is a part that the caller can change, and ``const Account&`` one to
read. Without ``&``, the result is a new object that belongs to the caller.

.. literalinclude:: ../../tests/docs/references.lev
   :start-after: // [use]
   :end-before: // [use end]
   :dedent: 8

- A part that can change is only used in the statement that calls the function, and
  nothing else in it can use ``bank``. To keep it, write ``copy``.
- A part to read can have a name. While ``first`` is still used, ``bank`` cannot
  change.
- Only a part of ``this`` can be handed out.
- A function that hands out a part that can change does only that: it cannot
  change anything itself, print or throw.

``for (Account& account in this.accounts)`` changes the elements themselves.
During the loop, nothing else can use the array.

Referring to an object
----------------------

A field with ``&`` refers to an object of somebody else:

.. literalinclude:: ../../tests/docs/references.lev
   :start-after: // [report]
   :end-before: // [report end]

With ``const``, the object is only read, and there can be many reports for one
bank. Without it, the field can change the object, which is made with ``&`` then:
``Editor (bank: &bank)``. While the editor is still used, nobody else can change the
bank or even read it.

An object with such a field is a local variable, a parameter or a result. It cannot
be a part of another object or an array, nor a value that can be ``null``, and nothing
can be assigned to it later. So it is
always clear what it refers to.

What the compiler checks
------------------------

A reference is never wrong when the program runs, since the compiler knows what
each name refers to:

.. code-block:: text

   example.lev:9:14: error: 'bank.accounts' cannot change here, since 'first' refers to it and is still needed [still-used]

- Nothing changes while another name for it is still used.
- Nothing refers to an object that is gone. An object without a name is gone after
  the line, so ``Bank.load ().viewAt (0)`` is an error, and so is a result that
  refers to a local variable.
- A change that nobody can see is an error: ``Account.open ().deposit (5)`` changes an
  account that is gone after the line. It is fine if the function returns
  something, as in ``Parser (text).parse ()``.
