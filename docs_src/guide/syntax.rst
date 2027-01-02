Syntax
======

The syntax of Levain is mainly borrowed from C++ and Java, and some of it from Rust.
Its style rules belong to the
language, so all code looks the same. Anything else is an error that says how to
write it:

- One statement stands on each line, without a ``;``.
- An opening brace goes on its own line, and each block is indented by 4 spaces.
- There is a space before ``(``, after ``,`` and on both sides of an operator with
  two sides.
- Classes are written ``LikeThis``, functions and variables ``likeThis``, and
  constants ``LIKE_THIS``.
- An assignment is a statement. It has no value, so it cannot be part of a
  condition. The same holds for ``++i`` and ``i++``, which do the same.
- ``and``, ``or`` and ``not`` are words.

.. code-block:: text

   example.lev:5:15: error: unexpected '=', expecting ')'; an assignment is a statement and has no value [wrong-syntax]

Inside parentheses and brackets a line can be broken anywhere.

Classes
-------

Every function belongs to a class:

.. code-block:: levain

   class Account
   {
       static const int64 MAX_BALANCE = 1_000_000

       const uint64 id
       int64 balance

       const int64 getBalance () const
       {
           return this.balance
       }

       void deposit (const int64 amount)
           requires amount > 0
           requires this.balance <= MAX_BALANCE - amount
       {
           this.balance += amount
       }

       static Account open (const uint64 id)
       {
           return Account (id: id, balance: 0)
       }
   }

- An object is made with all of its fields, as in ``Account (id: 1, balance: 100)``, unless its class has a
  :ref:`constructor <constructors>`.
- Its own fields and functions are always written with ``this.``.
- A ``static`` function has no object, and is called with its class:
  ``Account.open (1)``. A constant is ``static const``, and is written without the
  class inside of it.
- Each function of a class has its own name.
- ``public`` goes in front of what :doc:`other modules <modules>` can use. A missing ``const`` is no
  error there.
- A program starts with the ``static const int32 main (const String[] arguments)`` of one of its classes,
  and this is the only form of it. The arguments come from the command line, without the name of the program. What it
  returns is the exit code, from 0 to 255: ``0`` if all went well. Another number is an error.
- An argument is a text, so it is UTF-8. Each byte of it that is not becomes ``U+FFFD``.

.. _constructors:

Constructors
------------

A class can have one constructor. It has the name of the class, and no type in front of it:

.. literalinclude:: ../../tests/docs/constructors.lev
   :start-after: // [class]
   :end-before: // [class end]

.. literalinclude:: ../../tests/docs/constructors.lev
   :start-after: // [use]
   :end-before: // [use end]
   :dedent: 8

- **Each field gets its value once**, in a statement of its own outside of any other block. Use ``a ? b : c`` or a variable if it depends on
  something. The field can be read after that, but nothing of it can change before all fields have a value.
- **The object is there when all fields have a value.** From then on, ``this`` can be used as in any other function, and fields without ``const`` can
  change. So nobody ever sees an object that is not finished.
- If the class has an ``invariant``, it has to hold wherever the constructor gives the whole object to somebody, and at its end. In between, the
  fields can change one after the other.
- It can have contracts and throw exceptions. ``ensures`` can use ``this``, and ``requires`` cannot, since there is no object yet.
- If it throws an exception, the fields that have a value already are released if they have to be.
- There is no ``return`` in it.
- With the value of the last field, all fields move into the object. So a name for a part of one, such as what a getter returns, is not used after that. Get it again.
- If a class has a constructor, there is no other way to make its objects. Other ways get names, as ``static`` functions that call it.
- Exceptions, singletons and classes with a field with ``&`` cannot have one yet. Neither can a class if releasing it, or its base class, needs a
  function without a body.

A class with a base class makes that part first, with its constructor or with all of its fields:

.. literalinclude:: ../../tests/docs/constructors.lev
   :start-after: // [base]
   :end-before: // [base end]

- If the base class has a constructor, each class that inherits from it needs one too.
- In the constructor of a class that others can inherit from, ``this`` is only there for its fields, and
  ``ensures`` cannot give the new object to what is ``virtual``. A class that inherits from it
  has not set its own fields yet, so none of its functions could work.

What can change
---------------

What is not ``const`` can change:

.. code-block:: levain

   const int64 limit = 10
   int32 count = 0
   count += 1

If nothing ever changes a variable, a field or a parameter, it has to be
``const``. A name is never used for two things at once.

The ``const`` after the ``)`` of a function is for its object: ``getBalance`` cannot
change the account. The one in front is for the result. It is mandatory for
numbers, bools and text, which nobody can change.

A parameter without ``const`` changes the variable of the caller, also if it is a
number. The call shows it with ``&``:

.. code-block:: levain

   static void addFee (int64 amount)
   {
       amount += 5
   }

.. code-block:: levain

   Fees.addFee (&total)

``&`` is not a pointer. Leaving it out is an error, and so is writing it where
nothing changes. The object in front of the dot has none: ``ada.deposit (5)``
changes ``ada``.

Copies
------

An object is a value, and two variables never share one that can change. So a
copy is written if either of the two can change:

.. code-block:: levain

   Account other = copy (ada)

Two ``const`` variables can share an object without it. :doc:`references` shows how a
function hands out a part of an object without a copy.

Names of arguments
------------------

A call names the arguments when two parameters have the same type, because they
are easy to mix up:

.. code-block:: levain

   Bank.transfer (from: &ada, to: &bob, amount: 30)

A variable that already has the name of the parameter needs no name.

Loops and conditions
--------------------

.. code-block:: levain

   for (int64 i = 0; i < 10; ++i)
   {
       if (i % 2 == 0)
       {
           continue
       }
       print (i)
   }

   for (const int64 value in values)
   {
       print (value)
   }

   while (low < high)
   {
       ++low
   }

The parentheses and the braces are mandatory. A ``for`` that counts is the one of
C++: the condition is tested before each round, and ``continue`` goes on with the
step. A ``for`` with ``in`` goes through an array, or through an object that is
:doc:`Iterable <iterators>`. It cannot change meanwhile.
``for (Account& account in accounts)`` can change the elements.

A comparison compares two values: write ``0 <= i and i < 10``, and not
``0 <= i < 10``.

``switch`` is the one of C++, for integers, characters and enums:

.. literalinclude:: ../../tests/docs/enums.lev
   :start-after: // [switch]
   :end-before: // [switch end]
   :dedent: 4

- ``break`` leaves the ``switch``. **Without it, the program goes on with the next** ``case``.
- ``default`` is for all other values. Without it, nothing happens for them.
- The ``case`` for each value of an enum is enough for a function to return in all of them, as
  above. If the enum gets another value, this function is an error until it has a ``case`` too.
- A variable of one ``case`` does not exist in the next one.
