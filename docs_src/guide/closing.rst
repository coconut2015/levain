Closing
=======

Memory goes by itself. Everything else that somebody has to give back, such as a file or a connection, belongs to an object
of a class with the interface ``Closeable`` of the module ``system``:

.. literalinclude:: ../../tests/docs/closing.lev
   :start-after: // [class]
   :end-before: // [class end]

**The compiler calls** ``close ()`` **at the end of the block that has the object**, the last one first:

.. literalinclude:: ../../tests/docs/closing.lev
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
- ``close ()`` and ``isClosed ()`` also run if an error has left the object in the middle of a change. So they know nothing
  from its :ref:`invariants <class-invariants>`. If they call another function of the object, that is an error then. A
  contract of ``isClosed ()`` can only use the fields. If the invariants hold again at the end of ``close ()``, the object is
  as good as any other.
- ``close ()`` can also be called by hand. It is called at the end all the same, so it does nothing if the object is closed
  already. An object that was opened again is closed again.
- It cannot throw, since nobody could catch the exception. What can throw comes before, as in ``file.flush ()``.
- A variable that nothing else changes is ``const``, although closing it changes the object.

One owner
---------

Two names for one file would close it twice, or use it after it is closed. So **each object has one owner**:

- It cannot be copied, neither with ``copy`` nor with ``promote``. Only a :doc:`transaction <transactions>` hands it over with
  ``promote``.
- Its variable cannot get another object, since nobody would close the first one.
- The result of a call needs a name. ``File.open (path).read ()`` is an error.
- A function can get it as an argument. It stays with its owner.
- ``return file`` **hands it over** to the caller, who then closes it.
- An array or a text of the object can also change when it is closed. So ``return file.lines`` needs a ``copy`` for an
  array.

As a field
----------

A class that has such an object as a field has to be ``Closeable`` too:

.. literalinclude:: ../../tests/docs/closing.lev
   :start-after: // [field]
   :end-before: // [field end]

- **The compiler writes** ``close ()`` **and** ``isClosed ()`` **for it**, if it only contains such objects. The first one is
  empty, and the second one says whether all of them are closed. ``levain query show`` says that the compiler wrote them.
- **The fields are closed after its own** ``close ()``, the last one first, also if somebody calls it by hand.
- Who writes ``close ()`` can still leave out ``isClosed ()``. The other way round is a mistake: a class that says itself when it
  is closed has something else to close, and the compiler does not know what.
- A class that inherits from it and has another such field gets new ones for all fields. If a person wrote the inherited
  ``close ()``, the class has to write its own.
- A field with ``&`` belongs to somebody else, and does not count.
- Each object gets a name first, and is then handed over to the new one. If opening ``target`` fails, ``source`` is closed.
  The name is gone after that.
- That works in a ``return``, or for a new variable in the same block.
- The class that it inherits from has to be ``Closeable`` too, and so has each interface after its ``:``. Otherwise the object
  could have a name under which nobody closes it.

Singletons
----------

A singleton that is ``Closeable`` is closed when the program ends, also after an exception or an error. The one that was
finished last is closed first:

.. literalinclude:: ../../tests/docs/closing.lev
   :start-after: // [singleton]
   :end-before: // [singleton end]

**What its** ``close ()`` **uses is made before it.** If a database writes to a log when it is closed, the log is made first
and closed last, even if the program uses it only later. So no singleton is made while the program ends. If making the log can
throw, so can making the database, and two singletons whose ``close ()`` use each other are an error.

Not there yet
-------------

- An array of such objects, and one that can be ``null``.
- Files. The module ``system`` only has the interface so far.
