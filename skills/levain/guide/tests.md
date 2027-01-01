# Tests

A test is a `static` function with `@test`. In a module they are below `test`, and can use everything in it.

```levain
import system:ContractError
import system:Exception

class TooLittleException : Exception
{
}

class Safe
{
    int64 coins

    void take (const int64 count)
        requires count > 0
    {
        if (count > this.coins)
        {
            throw TooLittleException ("not enough coins")
        }
        this.coins -= count
    }
}

class SafeTest
{
    @test
    static void takesCoins ()
    {
        Safe safe = Safe (coins: 5)
        safe.take (2)
        check (safe.coins == 3)
    }

    @test (throws: TooLittleException)
    static void takesTooMany ()
    {
        Safe safe = Safe (coins: 5)
        safe.take (6)
    }

    @test (errors: ContractError, limit: 5s)
    static void takesNothing ()
    {
        Safe safe = Safe (coins: 5)
        safe.take (0)
    }
}
```

```output
passed SafeTest.takesCoins
passed SafeTest.takesTooMany
passed SafeTest.takesNothing
example.lev: 3 of 3 tests passed
```

- `levain test file.lev` runs those of a single file, which needs no `main` for that.
- `check (a == b)` is an error if it is not true, and shows both values. It works in all code, not only in tests.
- A test that ends with an exception or an error fails, unless it says so.
- `proved` in place of `passed` means that it could only fail for want of memory.
- Each test runs in a process of its own, several at once.

| Option of `levain test` | |
|---|---|
| `--only SafeTest` | Only a test, a class, a directory or a file |
| `--no-proof` | Starts sooner, and checks everything at run time |
| `--schedules 100` | Runs each test with its tasks in 100 orders |
| `--schedule 3` | Repeats the order that failed |
| `--coverage` | Lists what no test reaches and no proof covers |
| `--covers Safe.take` | Which tests reach it |
| `--report results.xml` | For continuous integration |

`LEVAIN_TRACE=errors levain test` shows the calls that led to each error.
