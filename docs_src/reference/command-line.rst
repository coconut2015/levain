Command Line
============

.. code-block:: text

   levain <command> [<file.lev>] [options]

Without a file, the command is about the module that the current directory is in; see
:doc:`../guide/modules`.

.. list-table::
   :header-rows: 1
   :widths: 20 80

   * - Command
     - What it does
   * - ``check``
     - Looks for mistakes, and lists the checks that are not proved
   * - ``run``
     - Builds the program in a temporary directory and runs it
   * - ``test``
     - Runs the functions with ``@test``; see :doc:`../guide/tests`
   * - ``build``
     - Makes an executable. The C++ is next to it, or in ``build/objects`` for a debug build of a
       module
   * - ``emit``
     - Prints the program as C++
   * - ``facts``
     - Prints what the callers of each function know about it besides its contract:
       what it changes, what it can throw, and what its result refers to
   * - ``guide [<topic>]``
     - Explains the language in a few lines, or one topic such as ``guide tasks``. It is made for AI. The same
       pages are files in the repository, next to ``skills/levain/SKILL.md``, for who has no compiler yet
   * - ``query <question> [<name>]``
     - Answers a question about the module; see :doc:`../guide/questions`
   * - ``add <address> [<version>]``, ``add <directory>``
     - Writes another module into the module file, from Git or on this computer; see
       :doc:`../guide/modules`
   * - ``update <name> [<version>]``
     - Changes to another version of a module from Git, or to the newest
   * - ``parse``
     - Prints the syntax tree of a file

.. list-table::
   :header-rows: 1
   :widths: 20 80

   * - Option
     - Meaning
   * - ``--proof``
     - Proves what can be proved (default)
   * - ``--no-proof``
     - Proves nothing
   * - ``--strict``
     - Makes it an error if something is not proved
   * - ``--debug``
     - Compiles fast, for a debugger (default)
   * - ``--release``
     - Makes the program fast
   * - ``-o <file>``
     - Where ``build`` puts the executable. Without it, that is the current directory, with the
       name of the file or the module
   * - ``--only <name>``
     - Runs only a test, or those of a class or a directory. It can be there several times
   * - ``--report <file>``
     - Writes the results of ``test`` as JUnit XML
   * - ``--schedules <count>``
     - Runs each test with its tasks in so many orders, such as ``--schedules 100``
   * - ``--schedule <number>``
     - Runs the tests in the order with this number, to repeat one that failed
   * - ``--coverage``
     - Lists what no test reaches
   * - ``--covers <place>``
     - Lists the tests that reach a function, a class or a line such as ``src/Safe.lev:20``. It can be
       there several times
   * - ``--coverage-file <file>``
     - Writes what the tests reach in the format of LCOV
   * - ``--json``
     - Writes the answer of ``query`` as JSON
   * - ``--path <directory>``
     - Where a module is in the repository, for ``add``
   * - ``--for-tests``
     - Only the tests can use what ``add`` writes
   * - ``--version``
     - Prints the version

See :doc:`../guide/builds` for how they fit together.

Environment
-----------

``CXX``
   The C++ compiler, GCC or Clang. Without it, Levain uses the one that built it.

``LEVAIN_Z3``
   The command that starts Z3. The default is ``z3``.

Exit codes
----------

``0`` is success and ``1`` a mistake in the program. ``2`` means that something else went
wrong, such as a file that is missing, or for ``add`` and ``update`` a repository that cannot be reached. If a
build cannot get a module, that is a mistake in the module file, so it is ``1``. ``run`` returns the exit code of the program,
which is ``1`` after an error. ``test`` returns ``1`` if a test failed or there is none,
and ``query`` if there is nothing with the name.
