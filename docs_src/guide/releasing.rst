Releasing
=========

Memory goes by itself. Everything else that somebody has to give back, such as a file or a connection, belongs to an object
of a class with the interface ``Releasable`` of the module ``system``:

.. literalinclude:: ../../tests/docs/releasing.lev
   :start-after: // [class]
   :end-before: // [class end]

**The compiler calls** ``release ()`` **at the end of the block that has the object**, the last one first:

.. literalinclude:: ../../tests/docs/releasing.lev
   :start-after: // [use]
   :end-before: // [use end]
   :dedent: 8

.. code-block:: text

   open first
   open second
   use first second
   close second
   close first

- It does so whatever happens: after an exception, an error, a ``return``, a ``break`` or a ``continue``.
- ``release ()`` and ``isReleased ()`` also run if an error has left the object in the middle of a change. So they know nothing
  from its :ref:`invariants <class-invariants>`. If they call another function of the object, that is an error then. A
  contract of ``isReleased ()`` can only use the fields. If the invariants hold again at the end of ``release ()``, the object is
  as good as any other.
- ``release ()`` can also be called by hand. **It is called at the end all the same, also if** ``isReleased ()`` **is true.** So it
  looks itself, and does nothing if the object is released already. An object that was opened again is released again.
- It cannot throw, since nobody could catch the exception. What can throw comes before, in a function that is called by hand. For a file,
  that is ``close ()``, which writes the rest first, as in Java.
- A variable that nothing else changes is ``const``, although releasing it changes the object.

One owner
---------

Two names for one file would release it twice, or use it after it is released. So **each object has one owner**:

- It cannot be copied. At the end of a :doc:`transaction <transactions>`, its name hands it over, as in ``file = opened``.
- Its variable cannot get another object, since nobody would release the first one.
- The result of a call needs a name. ``File.open (path).read ()`` is an error.
- A function can get it as an argument. It stays with its owner.
- ``return file`` **hands it over** to the caller, who then releases it.
- An array or a text of the object can also change when it is released. So ``return file.lines`` needs a ``copy`` for an
  array.

As a field
----------

A class that has such an object as a field has to be ``Releasable`` too:

.. literalinclude:: ../../tests/docs/releasing.lev
   :start-after: // [field]
   :end-before: // [field end]

- **The compiler writes** ``release ()`` **and** ``isReleased ()`` **for it**, if it only contains such objects. The first one is
  empty, and the second one says whether all of them are released. ``levain query show`` says that the compiler wrote them.
- **The fields are released after its own** ``release ()``, the last one first, also if somebody calls it by hand.
- Who writes ``release ()`` can still leave out ``isReleased ()``. The other way round is a mistake: a class that says itself when it
  is released has something else to release, and the compiler does not know what.
- A class that inherits from it and has another such field gets new ones for all fields. If a person wrote the inherited
  ``release ()``, the class has to write its own.
- A field with ``&`` belongs to somebody else, and does not count.
- Each object gets a name first, and is then handed over to the new one. If opening ``target`` fails, ``source`` is released.
  The name is gone after that.
- That works in a ``return``, or for a new variable in the same block.
- The class that it inherits from has to be ``Releasable`` too, and so has each interface after its ``:``. Otherwise the object
  could have a name under which nobody releases it.

Singletons
----------

A singleton that is ``Releasable`` is released when the program ends, also after an exception or an error. The one that was
finished last is released first:

.. literalinclude:: ../../tests/docs/releasing.lev
   :start-after: // [singleton]
   :end-before: // [singleton end]

**What its** ``release ()`` **uses is made before it.** If a database writes to a log when it is released, the log is made first
and released last, even if the program uses it only later. So no singleton is made while the program ends. If making the log can
throw, so can making the database, and two singletons whose ``release ()`` use each other are an error.

Not there yet
-------------

- An array of such objects, and one that can be ``null``.
- Files. The module ``system`` only has the interface so far.
