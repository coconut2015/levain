Functions as arguments
======================

A function can take another function, such as the order of the elements that it compares:

.. literalinclude:: ../../tests/docs/lambdas.lev
   :start-after: // [function]
   :end-before: // [function end]
   :dedent: 4

``const bool (const T, const T) less`` is a function ``less`` with two parameters and a ``const bool`` as its result, as in
``std::function<bool (T, T)>`` of C++. The argument for it is a **lambda**:

.. literalinclude:: ../../tests/docs/lambdas.lev
   :start-after: // [use]
   :end-before: // [use end]
   :dedent: 8

- A lambda is one expression, and shows the types of its parameters. For more than that, write a function with a name,
  and call it in the lambda.
- **It can use what is around it, but not change it.** Nor can the function that it is given to:

  .. literalinclude:: ../../tests/docs/lambdas.lev
     :start-after: // [around]
     :end-before: // [around end]
     :dedent: 8

- **It cannot be stored.** A parameter that is a function can only be called, or be handed on to another function.
  Its name cannot be ``copy``, ``print`` or another function without a type in front that the language has.
  Its own parameters have no names in a call.
- It cannot throw an exception, since the function that calls it could be in the middle of a change, such as sorting. Nor can it change a singleton.
- The types of a template can follow from it. Here ``U`` is what the lambda returns:

.. literalinclude:: ../../tests/docs/lambdas.lev
   :start-after: // [change]
   :end-before: // [change end]
   :dedent: 4

A lambda can call a function that was handed over, and so make another one of it:

.. literalinclude:: ../../tests/docs/lambdas.lev
   :start-after: // [hand on]
   :end-before: // [hand on end]
   :dedent: 4

What it costs
-------------

It is always known which lambda a call means. So a function gets its own code for each lambda, like a template for each
type, and the C++ compiler can put the lambda right into it. Nothing is allocated for a lambda, and nothing is called
through a pointer. This also means that a function which others can replace, with ``virtual``, cannot take one.

What is checked
---------------

**The function is checked and proved for each lambda by itself.** So the prover knows what ``less`` does, if that is as
simple as a comparison, and contracts can speak of it, as in ``requires isRight (value)``. If nobody calls a function that
takes others, only the names of the types in it are checked.

**Within a lambda, only its parameters and the types are known**, and nothing about the values around it. So
``values[index]`` in a lambda is checked when the program runs, also if ``index`` was checked before it.

Messages call the lambdas of ``Main.main`` ``Main.main.lambda1``, ``Main.main.lambda2`` and so on. So do
``levain query`` and ``levain test --coverage``, which also says which of them no test calls.

A lambda cannot be in a contract. ``forall`` and ``exists`` are there for that.
