Templates
=========

A template is a class or a function that leaves a type open. As in C++, each type that is used gets its own
code, so a template is as fast as code that is written for the type.

.. literalinclude:: ../../tests/docs/templates.lev
   :language: text
   :start-after: // [class]
   :end-before: // [class end]

.. literalinclude:: ../../tests/docs/templates.lev
   :language: text
   :start-after: // [function]
   :end-before: // [function end]
   :dedent: 4

.. literalinclude:: ../../tests/docs/templates.lev
   :language: text
   :start-after: // [use]
   :end-before: // [use end]
   :dedent: 8

- The parameters are letters such as ``T`` or words such as ``Key``. Two of them are ``First`` and ``Second``, since
  ``T1`` would be the name of a constant.
- **For a class, the types are written**, as in ``Stack<String>``.
- **For a function, they follow from its arguments**, and are never written. So each of them has to be in the type of a
  parameter. A number that is written, such as ``3``, has whatever type the other arguments ask for.
- The functions of a template class can be templates themselves, unless they are ``virtual``. It has no ``main`` and no tests,
  since nobody says with which types these would run. An error is no template
  yet, and neither is an ``enum``.

Constants
---------

A template can also leave a value open, which is known when compiling:

.. literalinclude:: ../../tests/docs/templates.lev
   :start-after: // [constant]
   :end-before: // [constant end]

.. literalinclude:: ../../tests/docs/templates.lev
   :start-after: // [block]
   :end-before: // [block end]
   :dedent: 8

- It is an integer, a ``bool`` or the value of an ``enum``. Within the template it is a constant like any other.
- **Each value makes a type of its own**, so a ``Block<String, 4>`` is no ``Block<String, 5>``. Each is proved by
  itself, so the compiler knows here that the last element exists.
- The argument is a literal or the name of a constant, as in ``Block<String, Limits.SIZE>``. For ``SIZE + 1``, make a
  constant first. The compiler can compute integers with ``+``, ``-``, ``*``, ``/`` and ``%``. A ``bool`` or the
  value of an ``enum`` has to be a literal, also behind the name of a constant.
- For a function it follows from the arguments too, as in ``const Block<T, SIZE> block``.

What is checked
---------------

**A template is checked and proved for each type by itself.** What holds for ``int64`` may not hold for ``float64``,
where a value can be NaN, and a sum that fits into ``int64`` may not fit into ``int8``. What is not proved for some
types says so:

.. code-block:: text

   stack.lev:23:22: note: not proved: the result of '+' fits into int8
       (in 'Tools.add<int8>')

If a type does not have what the template needs, the message is where the types come from, and names the place in the
template too:

.. code-block:: text

   main.lev:54:22: error: 'Lists.isLess<Account>' does not work: '<' does not work for Account (lists.lev:33:22)

**Of a template that nobody uses, only the names of the types are checked.** So a library needs tests that use its
templates. ``levain test --coverage`` counts each line of a template once, for whatever types a test comes by.

Written once for all types
--------------------------

Some rules depend on the type, and a template can have only one form. So within a template:

- A result that is a new value is written as ``T``, without ``const``, also if the type is ``int64``.
- ``const T&`` is a value for types that are always copied, such as ``int64``.
- ``copy (item)`` is the value itself for these types.
- Something without ``const`` has to change for one of the types that are used, and not for all of them.

In other modules
----------------

The code of a public template belongs to what others see of a module, since the compiler needs it for their
types. It can still use what is not public in its own module. It can also use the types that somebody gives it, even if these are
not public, but no more of them than who gave them can. ``levain query callers`` finds the uses of a template with all of its types.
