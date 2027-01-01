Tests
=====

A test is a ``static`` function with ``@test``. ``levain test`` runs all of them:

.. literalinclude:: ../../tests/test_modules/safe/test/SafeTest.lev

.. code-block:: text

   passed safe:SafeTest.putAdds
   passed safe:SafeTest.putNeedsCoins
   full 1000
   test/SafeTest.lev:28: error: this does not hold: check (safe.total () < 1000)
       left:  1000
       right: 1000
   FAILED safe:SafeTest.isWrong: it ended with an error

- **A test fails if it ends with an error or an exception,** unless it says that it has to. So it needs no ``catch``.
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

   * - ``@test (errors: true)``
     - It has to end with an error, such as a call that breaks a ``requires``. An exception does not count.
   * - ``@test (errors: IndexError)``
     - It has to end with an error of this kind.
   * - ``@test (throws: TooLittleException)``
     - It has to end with this exception. That the test can throw it at all is checked when compiling.
   * - ``@test (limit: 10s)``
     - It fails if it takes longer, also in ``ms``. Without it, the limit is 60 seconds.
   * - ``@test (skip: "the reason")``
     - It does not run, but it is still compiled. The result lists it with the reason.

They can stand together, as in ``@test (throws: TooLittleException, limit: 500ms)``.

.. literalinclude:: ../../tests/test_files/features.lev
   :lines: 26-30

Running some of them
--------------------

.. code-block:: sh

   levain test --only SafeTest.putAdds
   levain test --only SafeTest --only VaultTest
   levain test --report results.xml

- ``--only`` takes the name of a test, a class or a directory, or a path such as ``slow_test``,
  from the current directory or from the one of the module. A part of a
  word does not count, and a name that fits nothing is an error, so a typing mistake never looks like
  success.
- ``--report`` also writes the results as the XML of JUnit, which most tools for continuous integration
  can read.

Tasks in many orders
--------------------

A mistake that depends on timing hardly ever shows up in a test, and then nobody can repeat it. So
``--schedules`` runs each test with its tasks in many orders, and each of them has a number:

.. code-block:: sh

   levain test --schedules 100
   levain test --schedule 3 --only SometimesTest.losesMoney

The first line uses the orders from 1 to 100. If a test fails in one of them, the result has its number, and the
second line repeats exactly that one. This test adds 1 in two tasks, and passes nearly always without an order:

.. literalinclude:: ../../tests/schedules/orders.lev
   :language: levain
   :start-at: /// Another task can change
   :end-before: static void count

.. literalinclude:: ../../tests/schedules/orders.expected
   :language: text
   :lines: 2-5

- **Each order has to end as the test says**, also with ``throws`` and ``errors``. Each is a run of its own, with the
  whole time limit of the test.
- Only one task runs at a time. Another one can go on before each step that others can see: a ``synchronized`` block, a
  message, an ``Atomic``, the start or end of a wait, ``stop ()``, and the end of a task.
- **Time is a part of the order.** When all tasks wait, it goes on at once to the first time limit, so nobody waits for a
  ``within`` of an hour. A calculation takes no time, however long it is, so it never goes over a ``within``.
- The same numbers give the same orders in each run, until the code changes. More of them find more: 100
  orders are a start, and no proof that there is no mistake.
- A test that never waits has only one order, and runs once.

What the tests reach
--------------------

``levain test --coverage`` lists each place that no test comes by, so that nobody has to look for it. With
the file and the line, it is made for AI that writes the missing tests:

.. literalinclude:: ../../tests/coverage/places.expected
   :language: text
   :lines: 9-

- A place is a function, one or more statements, or a branch without any, such as an ``if`` without
  ``else`` that was never false, or a value of ``?:``.
- A function is reached if a test calls it, also if that breaks a ``requires``. A part of a ``switch`` is
  reached from its ``case`` or from the part before it.
- A ``catch`` is a place too, also if it is empty.
- **What is proved is marked**, since a proof holds for each value and a test only for some. So what is
  neither reached nor marked needs a test most. A function that never errors can still do something
  else than somebody wanted, unless an ``ensures`` says what that is.
- Reaching a place does not mean that a test checks what it does.
- A test counts for all that it reached, also if it failed or did not end. Tests, contracts and other
  modules are not in the list.

After a change, only some of the tests matter. ``--covers`` lists those that come by at a function, a class
or a line:

.. code-block:: sh

   levain test --covers Safe.put --covers src/Safe.lev:20

``--coverage-file coverage.info`` writes the format of LCOV, which editors and other tools show next to the
source. Its numbers are how many tests came by, and not how often. The paths are written
as in the list above.

``check``
---------

``check (c)`` is an error if ``c`` is false. If ``c`` compares two numbers, texts or ``bool``, both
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
