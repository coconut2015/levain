Tests
=====

A test is a ``static`` function with ``@test``. ``levain test`` runs all of them:

.. literalinclude:: ../../tests/test_modules/safe/test/SafeTest.lev

.. code-block:: text

   passed safe:SafeTest.putAdds
   passed safe:SafeTest.putNeedsCoins
   full 1000
   test/SafeTest.lev:28: fault: this does not hold: check (safe.total () < 1000)
       left:  1000
       right: 1000
   FAILED safe:SafeTest.isWrong: it ended with a fault

- **A test fails if it ends with a fault or an error.** So it can use ``try`` without a ``catch``.
- **Several tests run at once**, each in a process of its own. The results have the order of the tests.
- Each test runs in a process of its own. So they have singletons of their own, and the others run
  all the same if one fails or crashes.
- ``proved`` in place of ``passed`` means that everything the test checks is proved, so it could only
  fail for want of memory.
- What a test prints is only shown if it fails.
- What is not proved in a test is not listed, and ``--strict`` allows it. The same goes for modules that
  only the tests use.
- Nothing else can call a test.

What a test can say
-------------------

.. list-table::
   :widths: 35 65

   * - ``@test (faults: true)``
     - It has to end with a fault, such as a call that breaks a ``requires``. An error does not count.
   * - ``@test (fails: TooLittle)``
     - It has to end with this error. That the test can raise it at all is checked when compiling.
   * - ``@test (limit: 10s)``
     - It fails if it takes longer, also in ``ms``. Without it, the limit is 60 seconds.
   * - ``@test (skip: "the reason")``
     - It does not run, but it is still compiled. The result lists it with the reason.

They can stand together, as in ``@test (fails: TooLittle, limit: 500ms)``.

.. literalinclude:: ../../tests/test_files/features.lev
   :lines: 26-30

Running some of them
--------------------

.. code-block:: text

   levain test --only SafeTest.putAdds
   levain test --only SafeTest --only VaultTest
   levain test --report results.xml

- ``--only`` takes the name of a test, a class or a directory, or a path such as ``slow_test``,
  from the current directory or from the one of the module. A part of a
  word does not count, and a name that fits nothing is an error, so a typing mistake never looks like
  success.
- ``--report`` also writes the results as the XML of JUnit, which most tools for continuous integration
  can read.

``check``
---------

``check (c)`` is a fault if ``c`` is false. If ``c`` compares two numbers, texts or ``bool``, both
values are written. It is there for all code, not only for tests. The prover tries to prove it, and
knows afterwards that it holds.

In contrast to a contract, it is part of what the program does: it always runs, also if it is proved,
and what it calls can print. As in all code, a call that changes something goes on its own line.

Tests of a module
-----------------

The tests of a module are below its test directories. That is ``test``, unless ``module.toml`` has a
list:

.. literalinclude:: ../../tests/test_modules/safe/module.toml
   :language: toml

- **They can use everything in the module**, also what is not public. They have names and imports like
  the source, as in ``import safe:helpers/Examples``.
- The source cannot use anything from them, and neither can another module.
- ``test_dependencies`` are modules that only the tests can use.
- ``levain check`` looks at the tests too. ``run`` and ``build`` leave them out, so a mistake in a test
  does not keep the program from running.
- A field that only a test changes still has to be ``const``. In a single file it does not, since the
  tests are always there.

A single file can have tests next to its other code, also if it has a ``main``. ``levain test
first.lev`` runs them.
