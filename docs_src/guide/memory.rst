Memory
======

Levain has no garbage collector, and nothing to free by hand. A text or an array is
freed as soon as nothing refers to it any more. It belongs to a *context*, which can
also release everything in it in one step. This is
`CookMem <https://github.com/coconut2015/cookmem>`__, built into the language.

Freed on its own
----------------

.. literalinclude:: ../../tests/docs/memory.lev
   :start-after: // [freed]
   :end-before: // [freed end]
   :dedent: 4

Each round makes a label, which is freed at the end of the round. So the loop needs
memory for one label at a time, however many names there are.

- **Texts never change, so they are shared** and not copied. Each text counts how many
  variables, objects and arrays have it, and is freed with the last of them. Arrays with ``const``
  work the same way.
- **An array that can change** has only one owner. It is freed when its variable or
  field gets another one, and when its owner is gone.
- **Reading costs nothing.** A function that gets a text, and a loop that goes through an array, do
  not count, unless the function could replace that very text. A counter only changes
  when something keeps the text, such as a new name, an object or an array. Literals are
  never counted.
- **The compiler leaves out much of what is not needed.** A name such as
  ``const String name = item.name`` does not count if nothing changes ``item`` up to the last
  use of the name. If a name is used for the last time where its text is kept, as in
  ``names.append (name)``, it hands the text over. When the compiler cannot easily see
  this, for example because the last use is inside an ``if``, it counts.
- **No locks.** A context belongs to one :doc:`task <tasks>`, so its counters do too.

There are no cycles of objects in Levain, so nothing is left over.

.. _immutable-classes:

Objects that never change
-------------------------

With ``@immutable`` in front of it, an object of a class never changes, as a ``String`` never does:

.. literalinclude:: ../../tests/docs/immutable_classes.lev
   :start-after: // [immutable]
   :end-before: // [immutable end]

So several places can have the same one. A ``copy`` in the same context makes no new arrays, and only counts how many refer to
them. It costs the same for three words and for a million:

.. literalinclude:: ../../tests/docs/immutable_classes.lev
   :start-after: // [use]
   :end-before: // [use end]

In another context, a ``copy`` is a real one, since the memory of the first context can go away sooner. So each
:doc:`task <tasks>` has copies of its own, and no counter needs a lock.

The compiler checks the class:

- **Each field is** ``const``, and so is each function of an object, with ``const`` after its ``)``.
- **Nothing in a field can change**: no ``SharedContext``, ``Context``, ``Link`` or ``Atomic``, nothing ``Releasable``, and nothing that belongs to somebody else, with ``&``.
- **A class that inherits from an** ``@immutable`` **one, or implements such an interface, has to be it too**, since an object could change otherwise.
- In a template, it is checked for the types that are used.

A variable for such an object can still get another one, as ``newest`` does. Only the object itself stays as it is.

Use it for what many places keep and nobody changes, such as a parsed file, a configuration or a message. A class
without arrays gains nothing, since its numbers are copied as fast and its texts are shared anyway. What is often changed a little is better without it, since each change makes a new object.

Contexts
--------

A program starts with one context. ``@context`` gives a block one of its own, and
``copy`` copies a value out of it, with everything that it points to:

.. literalinclude:: ../../tests/docs/memory.lev
   :start-after: // [context]
   :end-before: // [context end]
   :dedent: 4

- Everything that the block allocates, also in functions that it calls, is
  released at its end at the latest.
- ``limit`` is the most memory that it can take, in ``KB``, ``MB`` or ``GB``. Going
  over it is an error. It also limits how long a text in the block can get, so
  leave it out if you do not know how much is needed.

Without ``copy``, the compiler finds the mistake:

.. code-block:: text

   example.lev:14:21: error: this value is released at the end of its context, before 'outer'; use 'copy' to keep it [lives-longer]

**A copy is always made where the value goes**, however many blocks are in between:

.. list-table::
   :header-rows: 1
   :widths: 50 50

   * - Code
     - Where the copy is
   * - ``outer = copy (text)``, ``names.append (copy (text))``
     - in the context of ``outer`` or ``names``
   * - ``return copy (text)``
     - in the context of the caller
   * - ``Settings.getInstance ().title = copy (text)``
     - in the global context, as all that a singleton keeps
   * - ``box.setTitle (copy (text))``, where ``setTitle`` keeps its argument
     - in the context of ``box``
   * - ``outer = Main.pick (left: outer, right: copy (text))``, where ``pick`` returns one of them
     - in the context of ``outer``
   * - ``Main.find (copy (text))``, which only reads it, and a new variable
     - in the current context

Keeping something for the caller
--------------------------------

A function can keep one of its arguments in an object that it can change:

.. code-block:: levain

   void setTitle (const String title)
   {
       this.title = title
   }

The compiler finds out which functions do this, also through others, and ``levain facts`` says
``keeps title in this``. The argument has to stay as long as the object, so a call in an ``@context`` block needs a copy, which goes to
the context of the object:

.. code-block:: levain

   @context
   {
       const String title = String.concat ("Dr. ", name)
       box.setTitle (copy (title))
   }

Without ``copy``, this is an error:

.. code-block:: text

   example.lev:65:23: error: 'Box.setTitle' keeps this in 'box', which is there for longer; use 'copy' [lives-longer]

If a function keeps the argument in several objects, or also returns it, the copy is in the context that stays for longest.

A function can also keep what it makes itself:

.. code-block:: levain

   void setDoctor (const String name)
   {
       this.title = String.concat ("Dr. ", name)
   }

The new text belongs to the current context, so the object has to live there too, and no ``copy`` in the call helps. ``levain facts`` says
``makes memory for this``. In an ``@context`` block, such a call for an object from outside is an error:

.. code-block:: text

   example.lev:66:13: error: 'Box.setDoctor' can keep memory of this context in 'box', which is there for longer; call it after the '@context' block [lives-longer]

**An array knows its own context.** So a copy that becomes an element of it goes there, and such a function can be called in any
block, for any object:

.. code-block:: levain

   void add (const String name)
   {
       this.names.append (copy (name))
   }

That holds for ``append``, ``insert`` and the like, and for ``this.names[i] = copy (name)``, if no function is called to find the
array. For a field without an array, as in
``this.title = copy (title)``, the function does not know where the object is, so the copy is in the current context, and counts as new
memory. It is better to keep the argument as it is, and to leave the ``copy`` to those callers that need it.

A virtual function counts as one that makes memory, since nobody knows who replaces it. An array of somebody else is not
kept but with ``copy``, since they could still change it.

``levain facts`` also says for what a function ``gets or frees memory``, as for ``this`` here, and of what it ``counts texts or
arrays``. That is every function that keeps or returns a text or an array that it was given, without ``copy``. Nothing depends
on these two yet. They are for functions that run at the same time.

.. _memory-with-a-name:

Memory with a name
------------------

A ``Context<Shop>`` from ``system`` is memory of its own for one object, its content, and all that this has:

.. literalinclude:: ../../tests/docs/context.lev
   :start-after: // [use]
   :end-before: // [use end]
   :dedent: 4

It goes away as a whole with its variable. Until then, objects can come and go in it, and nothing else gets mixed in. A
small one takes about 2 KB.

- ``getContent ()`` gives the content for reading, and ``getMutableContent ()`` for changing it. Neither copies anything.
- **Nothing goes in or out without** ``copy``, since the context can go away sooner than what is outside. The copy is made where the value goes, so in the
  context for ``shop.getMutableContent ().customers.append (copy (name))``, and outside of it for ``title = copy (shop.getContent ().title)``. That also holds
  between two contexts.
- **A text in it can be used within one statement** without ``copy``, and a loop can go through its arrays. A name for an object in it,
  such as ``const Shop content = shop.getContent ()``, is fine too, as long as nothing of it is kept.
- **Functions need to know nothing about it.** ``Main.print (shop.getContent ())`` works with any function for a ``Shop``. If one keeps
  an argument, as ``setTitle`` does above, the call needs a ``copy``.
- What is written as the content is made in the context, also in functions that are called there.

Without ``copy``, the compiler finds the mistake, also through other functions:

.. code-block:: text

   example.lev:31:43: error: this does not belong to 'shop'; use 'copy' to put it there [lives-longer]
   example.lev:32:30: error: this belongs to a 'Context', which can go away sooner; use 'copy' to keep it [lives-longer]

A function that makes memory itself, such as ``setDoctor`` above, would put it into the current context. ``@context (shop)`` makes ``shop`` the
current one for a block:

.. literalinclude:: ../../tests/docs/context.lev
   :start-after: // [block]
   :end-before: // [block end]
   :dedent: 4

- All that is made in the block belongs to ``shop``, so it goes in without ``copy``. What is from outside still needs one, and so does what goes out.
- A variable that can change could also have something from outside. So a text or an array in one needs a ``copy`` too. If it is already in ``shop``, that
  only counts one more name for a text.
- Its variables end before ``shop``, so they can have parts of it, such as ``const String title = shop.getContent ().title``. They are freed one by one,
  and ``shop`` stays.
- It needs a ``Context`` that can change. An ``@context`` without a name can be in it, for what is only needed for a short time.
- It is also the cheap way for larger results, which are made where they stay.

``Context<Shop> (Shop (...), limit: 64MB)`` sets a limit. Going over it is an error, as for ``@context``, and does not count for the contexts around it.
``shop.getUsed ()`` tells how many bytes it has taken. A :doc:`task <tasks>` that can only read ``shop`` cannot ask for that. One task can have it for changes.

The content is an object of a class that is not ``Releasable`` and has no ``virtual`` functions.

A ``Context`` has one name at a time, and is handed over without copying anything, however much is in it. A function can return it, and it can take
the place of another one:

.. literalinclude:: ../../tests/docs/context.lev
   :start-after: // [move]
   :end-before: // [move end]
   :dedent: 4

- After ``shop = next``, the old content is gone with all its memory, and so is the name ``next``. If ``readShop`` throws, ``shop`` is still what it was.
- It is handed over in the block where its name is, and not in its own ``@context (shop)``.
- ``SharedContext.from (shop)``, and the same for a ``ReadWriteContext`` or a ``PublishedContext``, hands it over to an object that several :doc:`tasks <tasks>` can use.
- Nothing may still refer to what was in it: no other name, no loop, no task. A function that can replace ``shop`` cannot get a text of it as another
  argument either, only a ``copy``.

An object can have one in a field, such as a server that reads its data again from time to time:

.. literalinclude:: ../../tests/docs/context.lev
   :start-after: // [field]
   :end-before: // [field end]

- **Such an object has one name at a time too.** It is not copied, and ``return`` and ``=`` hand it over with all its contexts.
- A new object can get a context that has a name, as in ``return Server (shop: shop, updates: 0)``. Then the name is gone.
- Each field is a context of its own. ``@context (this.shop)`` takes memory in it, and a ``copy`` is needed from one to the other. The other fields, such as
  a text, are where the object is, as always.
- What ``getShop ()`` hands out is in a context, but a caller does not know in which one. They can read it and change a number in it. A text or an array is
  put into it by a function of the object.

**In a** :doc:`transaction <transactions>`, ``complete`` takes over what the first part has made, by its name and without ``copy``. If the first part fails, all
is as it was:

.. literalinclude:: ../../tests/docs/context.lev
   :start-after: // [complete]
   :end-before: // [complete end]
   :dedent: 4

``complete`` sets variables of the function, so ``next`` goes into the field after that. An object with a ``Context`` can be handed over like this if it has
no text and no array next to it, since those are in the memory of the block.

It cannot be in an array, a ``?``, a singleton, another ``Context`` or an exception yet, and not in a class that is ``Releasable``, inherits from
another one or has others that inherit from it. No field and no result can refer to one with ``&``.

Objects that link to each other
-------------------------------

Besides its content, a ``Context`` can have any number of objects, of any class. They are found with a ``Link`` from ``system``, which can be in as many
places of the context as needed. So the same customer can be in a list and be the best one, and two of them can lead to each other:

.. literalinclude:: ../../tests/docs/links.lev
   :start-after: // [classes]
   :end-before: // [classes end]

.. literalinclude:: ../../tests/docs/links.lev
   :start-after: // [use]
   :end-before: // [use end]
   :dedent: 4

- ``add (object)`` puts an object into the context and gives the first link to it. What is written there is made in the context, and an object that is
  there already needs a ``copy``.
- ``get (link)`` gives the object for reading, and ``getMutable (link)`` for changing it. So everybody sees which context is read or changed.
- **Links count.** An object stays as long as there is a link to it. The next ``add`` or ``getMutable`` frees all that have none any more.
- **Objects in a circle keep each other**, as the two above, until the context goes away with all of them. To free them sooner, set one of the
  links to ``null``.
- ``==`` tells whether two links lead to the same object. They have no order.

**A link stays in its context.** In the block of an ``@context (shop)``, variables, arrays and objects can have links of ``shop``. Outside of it, only variables
for links and arrays of them can, such as a list of what is still to visit:

.. literalinclude:: ../../tests/docs/links.lev
   :start-after: // [walk]
   :end-before: // [walk end]
   :dedent: 4

They count too, so the context has to be there for longer. Such a variable is declared after the context, and until the block of the variable ends, nobody can replace
``shop`` or hand it over. Only ``return shop`` is fine. If that gets in the way, put what needs the links into a block or a function of its own.

A function can return a link of a context that it was given, also of one in a field: with ``return this.shop.getContent ().sorted[0]`` in a function
``getFirst``, what ``office.getFirst ()`` gives is a link of ``office.shop``, with the same rules. It cannot return an array of links. No field of an object outside can have a link. There, keep
a name or a number, and look for the object again.

**A link only works with its own context.** With another one, ``get`` is an error, and never gives somebody else's object. ``contains (link)`` tells
whether it belongs there. Most mistakes of this kind are found by the compiler. In a function, it does not know where a link belongs that is an argument:

.. literalinclude:: ../../tests/docs/links.lev
   :start-after: // [function]
   :end-before: // [function end]
   :dedent: 4

The ``copy`` says that the link goes into ``shop``. It only counts one more, and it is an error if it is a link of another context. The object is not copied. An object
that is copied to another context cannot have links.

**An object can change next to others**, and also in a loop over links from the content:

.. literalinclude:: ../../tests/docs/links.lev
   :start-after: // [two]
   :end-before: // [two end]
   :dedent: 4

If a function gets two objects and changes one of them, they must not be the same one. That is proved, as here with the ``if``, or checked when the
program runs. In such a statement, ``shop`` can only be used for its content and for objects with a link, and not as a whole. In the loop, nothing can be added to ``shop``,
and its content stays as it is. A loop over the links *in an object*, as in ``shop.get (ada).friends``, keeps all objects as they are. Copy the links into an array first there.

While a name refers to an object, as in ``const Customer first = shop.get (ada)``, no object can be changed or added. So use a link and not a name for what
stays while others change.

A link leads to an object of a class that is not ``Releasable`` and has no ``virtual`` functions. It cannot be in a singleton, in something ``Releasable``, in an exception,
or in a class that inherits from another one. Several tasks can read through links at the same time. None of them can keep one or add an object.

When to use one
---------------

A context pays off when much is temporary and little is kept: one request or one
file. What its variables still have at its end is released at once and not piece by piece.
It also sets a limit. For a few texts in a loop it is not needed, since they are freed
anyway, and each ``copy`` costs something.

Arrays that grow
----------------

.. literalinclude:: ../../tests/docs/memory.lev
   :start-after: // [append]
   :end-before: // [append end]
   :dedent: 4

``append`` makes the array longer, in place when the memory after it is free.
Moving it is safe, since an array that can change has no other name.

What allocates
--------------

Array literals, ``array``, ``append``, ``copy`` and
``String.concat``. ``copy`` allocates nothing for an object without text
and arrays, and shares a text that is in the right context already. ``never allocates`` on a function, or ``@noAlloc`` on a function, a block or a
loop, makes any of these an error. ``Memory.used ()`` is the size of the current
context in bytes.

Singletons
----------

``@singleton`` marks a class that has one object in the whole program. Everybody gets it from ``getInstance``:

.. literalinclude:: ../../tests/docs/singletons.lev
   :start-after: // [class]
   :end-before: // [class end]

The first call runs ``getInstance``. All others give the same object, without running it:

.. literalinclude:: ../../tests/docs/singletons.lev
   :start-after: // [use]
   :end-before: // [use end]
   :dedent: 4

The object is in a global context, also if the first call is inside of an ``@context``
block, and stays until the program ends. A text or an array that is stored in it later has to be
copied there with ``copy``.

- ``getInstance`` is ``static``, has no parameters, and has a ``&`` after the type of its result,
  which is the class itself. With ``const`` in front, nobody can change the object.
- There is no other object of the class. Only the ``return`` of ``getInstance`` makes one, it cannot
  be copied, and no class can inherit from it. It cannot be in an array, a ``?`` or a field either, but
  a field can refer to it, as in ``Statistics& statistics``.
- It can have interfaces with ``@implements``. A base class, or an interface after the ``:``, has to be
  ``Releasable``, since the object could be copied under any other name.
- To share an object of another class, a singleton has it as a field.
- It works like a variable that every function can use, with the same rules. So nothing can
  change it while another name for a part of it is still used. ``levain facts`` shows
  which functions use it and what they change.
- If making it throws, the caller gets the exception, and the next call tries again. Such a
  singleton has to be ``const``.
- One that is ``Releasable`` is released when the program ends. See :doc:`releasing`.
- Singletons that need each other while they are made are an error. Making one can look at
  another one, but cannot change it.
- A contract cannot use one, and the prover knows nothing about the values in it at the start of a
  function.

Several :doc:`tasks <tasks>` that make the first call at once get the same finished object. A task cannot use one that can
change, but a ``const`` one can have a :doc:`SharedContext <tasks>`.
