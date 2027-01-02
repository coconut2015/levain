# Contracts

They stand between the signature and the body. What is proved costs nothing, and the rest is checked when the program runs.

| Clause | Meaning |
|---|---|
| `requires c` | True at each call. The caller has to make sure of it. |
| `ensures c` | True when the function returns. `result` is what it returns, `old (x)` what `x` was at the call. |
| `ensures (throws E) c` | True when the exception `E` leaves it. `(throws)` is for all. |
| `invariant c` | On a loop: true before each round and after the last one. In a class: true for each object between its functions. |
| `never throws`, `throws only A, B` | Limits for the exceptions |
| `changes only this.x, b, Log` | It changes nothing else that a caller can see: parameters, fields of these, and singletons by their class. What is behind a lock does not count. Write it for functions that others can replace, as in interfaces. |
| `never errors` | No check in it can fail. This has to be proved. |
| `never allocates`, `never waits` | It gets no memory. It waits for no task and no lock. |

```levain
class Search
{
    static const int64 findLargest (const int64[] values)
        requires values.length > 0
        ensures values.contains (result)
        ensures forall (const int64 value in values) value <= result
        never errors
    {
        int64 best = values[0]
        for (const int64 value in values)
            invariant values.contains (best)
            invariant forall (const int64 seen in visited (values)) seen <= best
        {
            if (value > best)
            {
                best = value
            }
        }
        return best
    }

    static const int64 addSmall (const int64[] values)
        requires values.length <= 1_000
        requires forall (const int64 value in values) value >= 0 and value <= 1_000
        never errors
    {
        int64 sum = 0
        for (int64 i = 0; i < values.length; ++i)
            invariant sum >= 0 and sum <= i * 1_000
        {
            sum += values[i]
        }
        return sum
    }

    static const int32 main (const String[] arguments)
    {
        print (Search.findLargest ([3, 41, 7]), Search.addSmall ([1, 2, 3]))
        return 0
    }
}
```

```output
41 6
```

## If something is not proved

`levain check` names each check, and `levain query unproved` lists them. In this order:

1. **A loop forgets what it changes.** Say in an `invariant` what stays true. After the last round, `i` is already past the end, so
   `i <= count` holds and `i < count` does not.
2. **A call is only known by its contract.** Add an `ensures` to what is called.
3. **Nobody knows the arguments.** Add a `requires`, and the callers have to keep it.
4. **A number could get too large.** Limit it with a `requires`, or use `wrappingAdd` if that is what you mean.
5. Otherwise leave it. It is checked at run time, which is right too. Products of two variables are often hard to prove.

- A condition cannot change anything, print, or throw.
- `forall (int64 i = 1; i < n; ++i) c` and `exists (const T x in values) c` have the header of a `for`.
- Only the functions of a class change the fields that its `invariant` reads. It is checked for each new object, when such a function
  ends, and when an exception leaves one.
- For a loop that counts up from 0, `i >= 0` needs no `invariant`.
- What locks, queues and an `Atomic` have cannot be in a contract, since others can change it.
