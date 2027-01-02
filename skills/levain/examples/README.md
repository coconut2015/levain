# Examples

Each file is a whole program. `levain run <file>` runs it, or `levain test <file>` if it only has tests. The tests of Levain run all of them.
The compiler has them too: `levain guide calculator.lev` shows one.

| Program | Read it for |
|---|---|
| [stock.lev](stock.lev) | A class with contracts, an exception with fields, a value that can be missing |
| [matrix.lev](matrix.lev) | An `invariant` that ties fields together, and contracts for indexes |
| [binary_search.lev](binary_search.lev) | A loop that is proved completely, with `never errors` |
| [calculator.lev](calculator.lev) | A parser: going through a text, and wrong input as an exception. All of it is proved |
| [word_lengths.lev](word_lengths.lev) | Counting in an array that grows, and tests |
| [number_text.lev](number_text.lev) | A number to a text, which the library does not have yet |
| [states.lev](states.lev) | An `enum` with a `switch`, rules for what can follow, and a promise for the way of an exception |
| [shapes.lev](shapes.lev) | An interface, an array with different objects, a template with a lambda |
| [sorted_table.lev](sorted_table.lev) | A template that asks for an interface, `template <K : Comparable<K>, V>`, and a class with an order of its own |
| [graph.lev](graph.lev) | Objects that lead to each other in a circle, with `Context` and `Link` |
| [workers.lev](workers.lev) | Several tasks that take their work from a queue |
| [cache.lev](cache.lev) | An object that tasks share, with the work outside of the `synchronized` block |
