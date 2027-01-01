# Modules

A single file with several classes is a program. A larger one is a module: a directory with `module.toml`, and one class, interface or
enum in each file.

```text
shop/
  module.toml
  src/Main.lev
  src/prices/Discount.lev
  test/DiscountTest.lev
```

```toml
name = "shop"
version = "0.1.0"

[dependencies]
money = { path = "../money" }
```

- The full name of a class is its module and its path: `import shop:prices/Discount`. The code only says `Discount`.
- **Each class of another file needs an import**, also one from the same directory. Imports are sorted, and each one is used.
- `import shop:old/Discount as OldDiscount` is for two classes with one name.
- `system` is always there: `import system:Exception`.
- **Other modules only see what is `public`**: classes, functions, fields. For them, write getters and setters, and no public fields.
  A public contract can only speak of what is public.
- `levain add https://example.com/table v1.2` adds a module from Git, with its commit and hash. `levain add ../money` adds one on this
  computer. With `--for-tests`, only the tests have it.
- `levain check`, `run`, `build` and `test` without a file are about the module of the current directory. `levain build --release`
  makes it fast, with the same checks.

## Questions instead of reading files

| Command | Answer |
|---|---|
| `levain query show Shop.sell` | Its declaration, comment and facts, without the body |
| `levain query module money` | The same for all that is public in a module |
| `levain query callers Shop.sell` | Who calls, reads or changes it |
| `levain query impact Shop.sell` | The same, also through others |
| `levain query exceptions Shop.sell` | What it can throw, and the way |
| `levain query switches Color` | What each `switch` does with the values of an enum |
| `levain query unproved` | Each check that is not proved |
| `levain query catches` | Each `catch` that hides an error or an exception |

`--json` writes the answer as JSON. A part of a name is enough if there is only one that ends so.
