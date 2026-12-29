Installation
============

There is no release yet, so Levain is built from its source, on Linux or macOS.

What it needs
-------------

To build ``levain``:

- CMake 3.20 or later, and GCC or Clang with C++17
- Java 8 or later
- `cookcc-cpp <https://github.com/coconut2015/cookcc-cpp>`__, installed, which
  generates the lexer and the parser
- a jar of `CookCC <https://github.com/coconut2015/cookcc>`__ 1.0, such as
  ``tool/cookcc-latest.jar`` in its repository

To use it:

- GCC 10 or Clang 12, or later, since Levain compiles programs through C++
- `Z3 <https://github.com/Z3Prover/z3>`__ for the proofs: ``brew install z3``,
  ``apt install z3`` or ``pip install z3-solver``. Without it, use
  ``--no-proof``.

Build
-----

.. code-block:: sh

   cmake -S . -B build -DCMAKE_PREFIX_PATH=<cookcc-cpp> -DCOOKCC_JAR=<jar>
   cmake --build build
   ctest --test-dir build
   cmake --install build --prefix <dir>

CMake downloads CookMem. ``-DCOOKMEM_DIR=<checkout>`` uses a local copy instead.
The headers that compiled programs need are installed with ``levain``, in
``include/levain``.
