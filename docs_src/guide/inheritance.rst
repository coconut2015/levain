Inheritance
===========

A class can inherit from another one. Think twice before using it: a field, or an ``enum`` with a ``switch``, is
nearly always clearer. Inheritance is right where the class of an object is only known when the program runs,
and others can add classes. The main example is a user interface, where each program adds widgets to those of
a library.

.. literalinclude:: ../../tests/docs/inheritance.lev

- A class has one base class at most. It has all of its fields, which come first when an object is made, and all
  of its functions. No name can be used twice.
- ``virtual`` marks a function that others can replace. **Only a class with a virtual function can be inherited
  from.** All other classes stay as fast as they are.
- ``= 0`` in place of a body means that others have to write the function. Nobody can make an object before all are
  written.
- ``override`` marks a function that replaces one, and has to be there. The parameters and the result stay the same.
  For a function of an :doc:`interface <interfaces>`, the mark is ``@overrides``.
- An object can be passed, stored and returned wherever its base class is expected. It stays the same object, and
  nothing is cut off. There is no way back from a ``Shape`` to a ``Square``: what differs belongs in a virtual
  function.

Contracts
---------

An override does whatever the function that it replaces promises. So it cannot have a ``requires`` of its own, but it
can promise more with ``ensures``. The prover tries to prove for each override what the replaced function
ensures. What it cannot prove is checked when the program runs.

**For a virtual function, only what is written counts**, since nobody knows who will replace it:

- Without ``never throws`` or ``throws only``, it can throw any exception, and so can each function that calls it.
- It can change everything that its parameters allow, unless it says :ref:`changes only <changes-only>`.
- Its result is unknown but for what it ``ensures``, and two calls can return different values.
- It can stop with an error, unless it says ``never errors``.

A virtual function that returns a value and changes no argument only answers something. So it cannot print or change a
singleton, whoever writes it.

Who has an object
-----------------

Each object of such a class has its own piece of memory, and an array of them holds references to these.
Two names that can change never share one, so writing ``copy`` is needed more often than for plain classes:

.. code-block:: levain

   shapes.append (copy (square))    // the whole square, not only the part that is a Shape

A parameter or the element of a loop can be of any class that inherits, so it cannot be replaced as a whole.
Changing its fields is fine.

In other modules
----------------

A class can inherit from one of another module if that is public and no singleton, and replace its public functions. If a public class
inherits from one that is not public, its public functions still belong to the class for others, and
``levain query module`` lists them there. Others cannot use the name of the base class.
