Modules
=======

A small program is one file. A larger one is a **module**: a directory with a module file, and
one class or enum in each file.

.. code-block:: text

   shop/
     module.toml
     src/
       Main.lev
       prices/
         Discount.lev

The module file
---------------

.. literalinclude:: ../../tests/modules/shop/module.toml
   :language: toml

- ``name`` is written like a variable, and ``version`` is three numbers. Both are needed.
- ``source`` lists the directories with source. Everything below them belongs to the module.
  Without it, that is ``src``.
- ``test`` lists those with tests, or is ``test``. Nothing looks into them yet.

``levain check``, ``run`` and ``build`` without the name of a file are about the module that the
current directory is in. A file of a module cannot be checked alone.

Names and imports
-----------------

**The full name of a class is its module, a colon, and its path below the source directory.** An
``import`` has the full name, and the code uses the name of the class:

.. literalinclude:: ../../tests/modules/shop/src/Main.lev

.. literalinclude:: ../../tests/modules/shop/src/prices/Discount.lev

- **A file is one class or enum with the same name.** Directories are named like variables.
- Imports are at the top, sorted, and each one is used. A file needs them for all classes but its
  own, also for those in the same directory.
- ``import shop:old/Discount as OldDiscount`` gives a class another name in this file, for two
  classes with the same one.
- Files can import each other in a circle. The constants of two files can use each other too, as
  long as none needs itself.
- Two names cannot differ only in capitals, since some computers do not tell such files apart.

Using other modules
-------------------

The module file names the modules that a module uses, and where they are:

.. literalinclude:: ../../tests/modules/vaults/module.toml
   :language: toml

- The name is the one that the other module has in its own file.
- **A module can only import from those that it names itself**, not from those that they use.
  If a function of ``bank`` takes or returns a class of ``money``, whoever calls it has to depend on
  ``money`` too.
- Modules cannot depend on each other in a circle, and two modules in a program cannot have the
  same name.
- ``levain check`` checks the other modules too. Only the ``main`` of the module that you are in
  is the program.

What is public
--------------

**Another module can only use what is** ``public``. That is written on each class, field, function
and constant. Everything else can be used in the whole module, and nowhere else.

.. literalinclude:: ../../tests/dependencies/money/src/Vault.lev
   :start-after: /// What is public
   :end-before: public void take

- An object can only be made by others if all fields of its class are public. Here they need
  ``Vault.open``.
- The values of a public enum are public.
- **What is public only speaks of what is public**: its types, the errors it can fail with, and
  its contracts. So a contract says ``this.total ()`` and not ``this.coins``. This also holds in a
  single file.
- Something public in a class that is not public is an error, since nobody could reach it.

Inside its module, the prover knows what a function returns if it does nothing else and that is
simple, such as a field or a comparison. So it knows that ``total ()`` is ``this.coins`` when it
proves ``put``. This is not so for a function with ``requires``. Other modules only know the contracts.

Messages have the full name, as in ``shop:prices/Discount.apply``, and a fault says in which file
it is.
