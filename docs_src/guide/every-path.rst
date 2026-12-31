Every Path Counts
=================

A call can end in three ways: with its result, with an **exception**, or with an **error**. :doc:`exceptions` shows how to
write them. This page is about what they mean for the code around them, and lists the errors.

An exception has the same paths as a result code
------------------------------------------------

In C, a function that can fail returns a code, and each caller has to look at it:

.. code-block:: c

   int code = take (payer, amount);
   if (code != 0)
   {
       return code;
   }
   code = put (receiver, amount);
   if (code != 0)
   {
       return code;    /* and the payer? */
   }

With exceptions the same is shorter:

.. literalinclude:: ../../tests/docs/every_path.lev
   :start-after: // [wrong]
   :end-before: // [wrong end]
   :dedent: 4

**Both have the same paths.** The ``if`` and the ``return`` are gone from the text, but not from the program: each call that
can throw is a place where the function can end. So each one needs the same thought as an ``if (code != 0)``. If ``receiver`` is closed, the
second call throws, and the payer has already lost the money. In C, the question would be at the second ``return``. Here it is
at the second call, and nothing in the line shows it. ``levain query exceptions`` lists where each exception comes from.

This is the function with that path in mind. All that can fail comes first, in the same order as before, and what changes
something comes last:

.. literalinclude:: ../../tests/docs/every_path.lev
   :start-after: // [right]
   :end-before: // [right end]
   :dedent: 4

The last two calls cannot throw. They rely on what the first two ensure:

.. literalinclude:: ../../tests/docs/every_path.lev
   :start-after: // [room]
   :end-before: // [room end]
   :dedent: 4

The order is a decision too. If ``requireRoom`` came first, somebody without money would learn that the other account is
closed.

An error is a path too
----------------------

An error can end a function at each place that has a check, and most of these places show nothing: ``a + b`` can be too large,
and ``values[i]`` may not be there. Without ``requireRoom``, the money could be taken before the sum turns out to be too large.
``levain check`` lists the checks that it cannot prove. Here there are none left. With ``never errors`` in the contract, the
compiler makes sure that it stays so.

``never errors`` is about the checks in the code. Memory that is used up can still end the function, also between the two
changes. It is also only shown with proofs: ``--no-proof`` says that it did not look.

An error usually ends the program, and then nobody sees what is half done. But the ``finally`` blocks and each ``close ()``
still run, and what is outside of the program stays as it is: a file that is half written, or a message that is sent.

For each path, ask
------------------

These questions are the same for a result code, an exception and an error:

.. list-table::
   :header-rows: 1
   :widths: 40 60

   * - Question
     - What helps
   * - Is something half changed?
     - Do first what can fail, and change things afterwards. An :ref:`invariant <class-invariants>` has to hold when an
       exception leaves the object. If an error has left it in the middle of a change, its functions cannot be called any
       more. Its fields can still be read, and ``isClosed ()`` and ``close ()`` still run, so they have to cope with
       such an object.
   * - Is everything closed?
     - The compiler calls ``close ()`` on each path. See :doc:`closing`.
   * - Does something have to be undone?
     - A ``transaction`` block undoes all of its changes if it fails. See :doc:`transactions`. For what is outside of the
       program, there is ``finally``. It runs on each path, also when all went well or nothing had changed yet. So it has to
       know what was done, and undoing can fail too.
   * - What does the caller know now?
     - ``ensures`` is only about a normal return, and :ref:`ensures (throws E) <ensures-thrown>` about an exception. The
       compiler proves or checks both, and uses them after the call and after a ``catch``.
   * - Can the path be left out?
     - ``never throws`` makes the compiler show that no exception gets out, and ``never errors`` that no check can fail.
       Neither says anything about memory.

**The compiler finds the paths, and people decide what is right on them.** It lists the exceptions of a function and where
they come from, and it proves or checks each contract on the way. That a payer should keep the money if something fails is
only known if somebody says so.

.. _kinds-of-errors:

The errors, and what makes them
-------------------------------

**Nobody throws an error. A check that fails makes it.** Some checks are written by somebody, and the compiler adds the
others where an operation can fail. If a check is proved, it cannot fail, and that path is gone. The compiler then leaves it
out where that changes nothing else. Each kind has a class in the module ``system`` that inherits from ``Error``, and a
``catch`` can be for one of them.

.. list-table::
   :header-rows: 1
   :widths: 24 40 36

   * - Class
     - What makes it
     - Message
   * - ``CheckError``
     - ``check (...)``
     - ``this does not hold: check (n > 0)``
   * - ``ContractError``
     - A ``requires``, ``ensures`` or ``invariant`` that does not hold
     - ``this does not hold: requires n < 10``
   * -
     - One element for two parameters that change
     - ``the same element is changed through two parameters``
   * - ``IndexError``
     - ``values[i]`` that is not there
     - ``there is no such element: index 7, length 2``
   * -
     - ``text[i]`` that is not there
     - ``there is no such byte``, with the index and the length
   * -
     - A range that goes too far, as in ``values.slice (...)`` or ``values.removeRange (...)``
     - ``there are no such elements: from 1 to 7, length 2``
   * -
     - A ``T[max]`` that is full
     - ``the array has no room for this: length 1, largest length 1``
   * -
     - ``removeLast ()`` of an array without elements
     - ``the array is empty``
   * -
     - A negative length, as in ``array (...)`` or ``reserve (...)``
     - ``an array cannot have a negative length``
   * -
     - ``truncate (...)`` to more than there is, or to a negative length
     - ``'truncate' cannot make an array longer or negative``
   * -
     - ``setMaxLength (...)`` with less than the length
     - ``'setMaxLength' cannot make an array shorter``
   * - ``ArithmeticError``
     - ``+``, ``-`` or ``*`` of integers with a result that is too large or too small
     - ``the result of '+' does not fit``
   * -
     - ``/`` or ``%`` of integers with 0
     - ``division by zero``
   * -
     - A conversion such as ``int8 (300)``
     - ``the number does not fit into the type``
   * -
     - ``<<`` or ``>>`` with a number of bits that is negative or too large
     - ``there are not so many bits to shift``
   * -
     - ``char (n)`` with a number that no character has
     - ``there is no character with this number``
   * - ``BrokenObjectError``
     - A call on an object that an earlier error has left in the middle of a change
     - ``an error has left this object in the middle of a change: Box``
   * - ``OutOfMemoryError``
     - A ``@context`` that has reached its limit
     - ``the context reached its limit``
   * -
     - A computer that has no memory left
     - ``out of memory``

The last two kinds are found by the runtime alone, and no condition in the program shows them. Calculations with floating
point numbers make no errors: ``1.0 / 0.0`` is infinite. The runtime also has a check for texts that are not UTF-8, which
no program should ever see.

A result or an exception?
-------------------------

What a program expects can also be a result, and both are fine. Whoever writes the function chooses, which is often an AI:

.. literalinclude:: ../../tests/docs/every_path.lev
   :start-after: // [returned]
   :end-before: // [returned end]
   :dedent: 4

.. list-table::
   :header-rows: 1
   :widths: 20 40 40

   * -
     - A result, such as an ``enum`` or a ``T?``
     - An exception
   * - Good if
     - the caller nearly always deals with it right there
     - it often has to go further up, or the function has another result
   * - Can it be overlooked?
     - The result has to go somewhere, and a ``T?`` has to be compared with ``null`` before its value is used. But nobody has to
       look at it. ``const Payment payment = account.tryToTake (7)`` compiles, and so does ignoring ``payment``.
     - Without a ``catch``, it ends the function. ``throws only`` and ``never throws`` limit which ones can get out.
   * - What is known afterwards
     - What ``ensures`` says about each result
     - What the function cannot have changed before it threw

So a result is easier to ignore, and going on after a payment that failed is the mistake to look for. Both have the same
paths, and a reviewer asks the same questions about them. An error is not a part of this choice, since only a check makes
one.

Exception or error?
-------------------

**Can a program that has no mistakes get there?** Then it is an exception, and the caller has to say what happens. Otherwise
it is an error. Memory that is used up is the one error that needs no mistake.

.. list-table::
   :header-rows: 1
   :widths: 40 60

   * - Situation
     - Write
   * - A file is not there, or an account has too little money
     - An exception, with ``throw``
   * - A value may be missing, and that is nothing special
     - A result with ``?``, such as ``const Account?``
   * - The caller has to make sure of something
     - ``requires``, which is an error if the caller did not
   * - Something has to be true in the middle of a function
     - ``check``, which is an error if it is not

Code in the library ``system`` cannot throw an error either. It can only name the kind of a ``requires`` or a ``check``,
``IndexError`` or ``ArithmeticError``, so that its classes fail in the same way as an array:

.. code-block:: text

   requires (errors IndexError) index >= 0 and index < this.count
   check (bytes.length % 2 == 0, errors: IndexError)

No other module can do that, so an ``IndexError`` means the same everywhere.
