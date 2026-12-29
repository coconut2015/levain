Syntax
======

Levain looks like Java, C++ and Rust, and uses words where they use symbols.
Its style rules are part of the grammar, so all code looks the same:

- One statement stands on each line, without a ``;``.
- An opening brace goes on its own line.
- An assignment is a statement. It has no value, so it cannot be part of a
  condition.
- There is no ``++``. Write ``i += 1``.
- ``and``, ``or`` and ``not`` are words.

.. code-block:: text

   example.lev:3:10: error: unexpected '=', expecting a new line; an assignment is a statement and has no value

Inside parentheses and brackets a line can be broken anywhere.

Functions
---------

.. code-block:: levain

   /// Moves money between two accounts.
   fn transfer(from: mut Account, to: mut Account, amount: i64)
       requires amount <= from.balance
   {
       from.balance -= amount
       to.balance += amount
   }

A function changes only the parameters marked ``mut``. A call names the
arguments when two parameters have the same type, because they are easy to mix
up:

.. code-block:: levain

   transfer(from: &ada, to: &bob, amount: 30)

``&`` in the call shows which arguments it can change, so nobody has to look up
the function. It is not a pointer. Leaving it out is an error, and so is writing it where nothing
changes. A variable that already has the name of the parameter needs no name.

Variables
---------

.. code-block:: levain

   let limit = 10
   let mut count: i32 = 0
   count += 1

``let`` makes a variable that never changes, and ``let mut`` one that can. A name
is never used for two things at once.

Structs
-------

.. code-block:: levain

   struct Account
   {
       id: u64
       balance: i64
   }

   let ada = Account(id: 1, balance: 100)

A struct is a value: assigning it copies it.

Loops and conditions
--------------------

.. code-block:: levain

   for i in 0..10
   {
       if i % 2 == 0
       {
           continue
       }
       print(i)
   }

   while low < high
   {
       low += 1
   }

``0..10`` does not contain 10. ``for`` also goes through a slice. Comparisons can
be chained, as in ``0 <= i < 10``.
