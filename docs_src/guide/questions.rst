Questions About a Module
========================

``levain query`` answers questions about the module of the current directory, so that nobody has to read
all of its files. It is made for AI, which has to know what a change touches, and it works for people too.

.. code-block:: text

   levain query show Account.transferTo      its declaration, comment and facts, without the body
   levain query module bank                  all of that for what is public in a module, or in this one
   levain query callers Account.balance      what calls, reads or changes it
   levain query impact Limits.half           what uses it, also through others
   levain query exceptions Main.main             each exception, and where it comes from
   levain query switches Kind                what each 'switch' over an enum does with its values
   levain query inherits                     each class that inherits from another one
   levain query unproved                     each check that is not proved
   levain query catches                      each 'catch' that hides an error or an exception

A name is a full one such as ``bank:transfer/Limits.half``, or the end of one. If several things have this
end, the answer lists them.

.. code-block:: text

   > levain query show Account.transferTo
   src/Account.lev:18: function bank:Account.transferTo
       void transferTo (Account to, const int64 amount)
           requires amount > 0
           throws only TooLittleException
         - changes this.balance, to.balance, bank:Totals.getInstance ().count
         - uses the singleton bank:Totals.getInstance ()
         - can throw bank:transfer/TooLittleException, after changing nothing
         - depends on more than its arguments
         - can stop with an error: src/Account.lev:24, not proved: the result of '-' fits into int64

- ``--json`` writes an array of objects instead, one for each part of the answer.
- ``callers`` tells for each line whether it ``calls``, ``reads``, ``changes``, ``makes``, ``throws``,
  ``catches`` or only ``names`` something, ``sets`` a field of a new object, ``inherits from`` a class or
  ``replaces`` a function. For a class or an enum,
  its parts count too.
- A template is there as it is written, as in ``Queue.add``, and with each of its types, as in
  ``'Queue<int64>.add'``. For the first, ``callers`` and ``impact`` list what uses it with any type.
- ``impact`` starts with what uses it directly. Tests are in the list, so it also tells which of them to run.
- Tests of the module and the modules that it depends on are included. ``module``
  lists what others can use, and ``show`` everything in the source, also what is private.
- The exit code is ``1`` if there is no such name, if it can mean several things, or if the question does
  not fit it, such as ``exceptions`` for a class.

If the source has mistakes, they are listed, and then comes the answer from before them. The exit code is
``1`` then.

What a catch hides
------------------

A ``catch`` for all is right where a service handles one request, and wrong where somebody only wants to be done. ``levain
query catches`` lists the places that a reviewer should look at:

.. code-block:: text

   > levain query catches
   src/Main.lev:21: bank:Main.wide catches bank:BankException, and so
       bank:FrozenException, which comes from 'bank:Account.take'
       bank:PoorException, which comes from 'bank:Account.take'
   src/Main.lev:86: bank:Main.errors catches system:Error and does not use it

- **An error that nobody uses**, not even with ``error.printTrace ()``. There was a mistake in the program, and nobody
  will know.
- **Exceptions that the ``catch`` does not name**, since they only inherit from its class. A new one lands there too.

It leaves out a ``catch`` for exceptions that only does something and then throws the same one again.

New values of an enum
---------------------

A ``switch`` does not have to have a part for each value. When an enum gets a new one, the next ``levain
check`` or ``query`` lists each ``switch`` over it once, and what that does with the new value:

.. code-block:: text

   bank:Kind has the new value JOINT. Look at each 'switch' over it:
   src/Report.lev:7: bank:Report.show
       JOINT has no case, so nothing happens

Where the answers come from
---------------------------

``levain check`` and ``levain query`` keep what they find out in ``build/levain.db``, a database of SQLite. As
long as no file changes, a question only compares the files and asks that. Otherwise everything is checked
again first, which also proves it. ``--no-proof`` is faster, but then the facts do not say what can stop with an
error, unless that was proved before and nothing changed since.

Another version of the solver is no change of a file, so run ``levain check`` after installing one.

The file can be removed at any time and does not belong into version control. Levain writes a ``.gitignore``
next to it, unless there is one.
