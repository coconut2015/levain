# Memory

Nothing is freed by hand, and there is no garbage collector. A text or an array is freed when nothing refers to it any more.

- **An object is a value with one owner that can change it.** Another one that can change is made with `copy (x)`.
- Two `const` names can share an object or an array without a copy. Texts are always shared.
- **An array that can change has its inner arrays for itself.** So `table.append (copy (row))`, and then `table[i][j] = 1` and `table[i].append (1)` change only
  that row. `array (rows, array (columns, 0))` makes a table.
- **`@immutable` in front of a class says that its objects never change.** All fields and functions in it are `const`. Then a `copy` in the same
  context only counts, however large its arrays are. Use it for what many places keep, such as a parsed file.
- **`&` at a call says that the function changes the variable**: `f (&total)`. The object in front of a dot needs none.
- `copy` is also needed where something goes to a place that lives longer, such as a `const` parameter that becomes a field.
- While something refers to a part of an object, such as the element of a loop, nothing else can change that object.

```levain
class Account
{
    const String owner
    int64 balance
}

class Bank
{
    Account[] accounts

    void add (const Account account)
    {
        this.accounts.append (copy (account))
    }

    /// The caller changes the account in the bank, and not a copy.
    Account& accountAt (const int64 index)
    {
        return &this.accounts[index]
    }

    const Account& viewAt (const int64 index) const
    {
        return this.accounts[index]
    }
}

class Main
{
    static void addBonus (Bank bank)
    {
        for (Account& account in bank.accounts)
        {
            account.balance += 1
        }
    }

    static const int64 count (const int64 rounds)
    {
        int64 bytes = 0
        for (int64 i = 0; i < rounds; ++i)
        {
            @context
            {
                const String text = String.concat ("round", "!")
                bytes += text.byteLength
            }
        }
        return bytes
    }

    static const int32 main (const String[] arguments)
    {
        Bank bank = Bank ([])
        bank.add (Account (owner: "Ada", balance: 10))
        Main.addBonus (&bank)
        bank.accountAt (0).balance += 5
        const Account first = bank.viewAt (0)
        print (first.owner, first.balance)
        print (Main.count (3))
        return 0
    }
}
```

```output
Ada 16
18
```

## Contexts

Memory belongs to a context. `@context` gives a block one of its own, and all of it is released at its end in one step. That is fast for
many small objects. What leaves the block needs a `copy`. `@context (limit: 64MB)` makes it an error to use more.

A `Context<T>` is an object with memory of its own. It can be a field, and can be given to somebody else without a copy. `Link<T>` is for
data with cycles, such as a graph, and only exists in one:

```levain
import system:Context

class Shop
{
    const String title
    String[] customers
}

class Main
{
    static Context<Shop> open (const String title)
    {
        Context<Shop> shop = Context<Shop> (Shop (title: copy (title), customers: []))
        shop.getMutableContent ().customers.append ("Ada")
        return shop
    }

    static const int32 main (const String[] arguments)
    {
        const Context<Shop> shop = Main.open ("Books")
        print (shop.getContent ().title, shop.getContent ().customers.length)
        return 0
    }
}
```

```output
Books 1
```
