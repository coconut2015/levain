Iterators
=========

A ``for`` goes through the elements of an array. It can also go through an object of any class with the interface
``Iterable``:

.. literalinclude:: ../../tests/docs/iterators.lev
   :start-after: // [loop]
   :end-before: // [loop end]
   :dedent: 8

This is the same as:

.. literalinclude:: ../../tests/docs/iterators.lev
   :start-after: // [while]
   :end-before: // [while end]
   :dedent: 8

``Iterable`` and ``Iterator`` belong to the module ``system``. A file that names them imports them, also in a program with
a single file:

.. code-block:: levain

   import system:Iterable
   import system:Iterator

The container makes the iterator:

.. literalinclude:: ../../tests/docs/iterators.lev
   :start-after: // [queue]
   :end-before: // [queue end]

The iterator refers to the container with a field that has a ``&``, so nothing is copied:

.. literalinclude:: ../../tests/docs/iterators.lev
   :start-after: // [iterator]
   :end-before: // [iterator end]

- **Nothing can change the container while the loop goes on.** In C++ that is a bug that nobody sees, and in Java an
  exception. Here ``queue.add ("dry")`` in the loop is an error of the compiler. Reading it is fine, also with a second loop.
- **The elements are not copied.** ``next`` hands them out for reading, and they refer to the container, not to the
  iterator.
- A loop can also get the iterator itself, for a class that has several ways to go through it, as in
  ``for (const String task in queue.getReadIterator ())``. It has to be a new one, since the loop uses it up.
- The container needs a name, since the iterator refers to it.
- For a class that is both ``Iterable`` and an ``Iterator``, the loop gets a new iterator.
- For an array, there is no iterator. The prover knows that such a loop ends, and that each index exists. For all others it
  only knows what ``hasNext`` and ``next`` say.

Changing the elements
---------------------

With ``&``, the loop goes through the elements themselves, as for an array:

.. literalinclude:: ../../tests/docs/mutable_iterators.lev
   :start-after: // [loop]
   :end-before: // [loop end]
   :dedent: 8

For that, the class has the interface ``MutableIterable``. Its iterator can change the container, and hands out elements that
can change:

.. literalinclude:: ../../tests/docs/mutable_iterators.lev
   :start-after: // [get]
   :end-before: // [get end]
   :dedent: 4

.. literalinclude:: ../../tests/docs/mutable_iterators.lev
   :start-after: // [iterator]
   :end-before: // [iterator end]

- **Nothing else can use the container inside of this loop**, not even to read it. So an element never has two names.
- **Only such a loop calls** ``next``. By hand, ``iterator.next ().balance = 0`` would change two things in one statement.
- A class can be both ``Iterable`` and ``MutableIterable``. A loop without ``&`` uses the first, also for a ``const`` queue.
- After the loop, the prover knows nothing about the elements, and nothing else about the container.

The characters of a text
------------------------

``for (const char c in text.chars ())`` goes through a text in the same way. See :doc:`../library/string`.
