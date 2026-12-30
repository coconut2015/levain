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

Messages have the full name, as in ``shop:prices/Discount.apply``, and a fault says in which file
it is.
