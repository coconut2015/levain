#!/bin/sh
# What was proved is not proved again, unless something changed that it depends on.
#
# Usage: kept_proofs.sh <levain>
set -e

levain=$1
work="$(mktemp -d)/with space"
mkdir "$work"
trap 'chmod -R u+w "$work"; rm -rf "$(dirname "$work")"' EXIT
real=${LEVAIN_Z3:-z3}

fail ()
{
    echo "$1"
    cat "$work/output"
    exit 1
}

# a solver that counts the classes that it is asked about
cat > "$work/solver" <<E2
#!/bin/sh
if [ "\$1" = "--version" ]
then
    cat "$work/version"
    exit 0
fi
grep "^(reset)" "\$2" >> "$work/asked"
exec $real "\$@"
E2
chmod +x "$work/solver"
echo "one" > "$work/version"
export LEVAIN_Z3="'$work/solver'"

# asks <count> <what happened>: the check has to ask about so many classes
asks ()
{
    : > "$work/asked"
    "$levain" check > "$work/output" 2>&1 || fail "$2: there is no mistake"
    count=$(grep -c reset "$work/asked" || true)
    [ "$count" -eq "$1" ] || fail "$2: it asked about $count classes and not $1"
}

# says <text>: the last check has to say so
says ()
{
    grep -q "$1" "$work/output" || fail "it should say '$1'"
}

# change <file> <old> <new>
change ()
{
    grep -q "$2" "src/$1.lev" || fail "'$2' is not in $1"
    sed "s|$2|$3|" "src/$1.lev" > "$work/changed"
    cp "$work/changed" "src/$1.lev"
}

mkdir -p "$work/shop/src"
cd "$work/shop"
cat > module.toml <<'E2'
name = "shop"
version = "1.0.0"
E2
cat > src/Price.lev <<'E2'
class Price
{
    const int64 cents

    static const int64 half (const int64 cents)
        requires cents >= 0
        ensures result <= cents
    {
        return cents / 2
    }
}
E2
cat > src/Cart.lev <<'E2'
import shop:Price

class Cart
{
    static const int64 total (const Price[] prices)
    {
        int64 sum = 0
        for (const Price price in prices)
        {
            sum = sum + price.cents
        }
        return sum
    }
}
E2
cat > src/Other.lev <<'E2'
class Other
{
    const int64 number

    static const int64 next (const int64 n)
        requires n < 100
    {
        return n + 1
    }
}
E2
cat > src/Main.lev <<'E2'
import shop:Cart
import shop:Price

class Main
{
    static const int32 main (const String[] arguments)
    {
        print (Price.half (10))
        print (Cart.total ([]))
        return 0
    }
}
E2
echo "oops" > src/Wrong.lev
"$levain" check > "$work/output" 2>&1 && fail "there is a mistake"
[ -e build ] && fail "nothing is known yet, so there is nothing to keep"
rm src/Wrong.lev
asks 4 "the first check"
says "src/Cart.lev:10:"
says "it could fail with price.cents = "
cp "$work/output" "$work/first"
asks 0 "nothing changed"
cmp "$work/first" "$work/output" || fail "the kept answers are different"
"$levain" run > "$work/output" 2>&1 || fail "the program has no mistake"
[ -s "$work/asked" ] && fail "'run' can use what 'check' proved"

{ printf '/// It counts.\n'; cat src/Other.lev; } > "$work/changed"
cp "$work/changed" src/Other.lev
asks 0 "a comment, and other lines"
change Other "return n + 1" "return n + 2"
asks 1 "a change in one class"
change Other "return n + 2" "return n + 1"
asks 0 "back to what was proved before"
change Other "int64 number" "int32 number"
asks 0 "a class that no question speaks of"
change Price "int64 cents$" "int32 cents"
change Cart "price.cents" "int64 (price.cents)"
asks 1 "a class that a question of another class speaks of"

# a change of a contract is a change for those who call the function
change Price "cents >= 0" "cents >= 11"
asks 2 "a contract"
says "src/Main.lev:8:"
change Price "cents >= 11" "cents >= 0"
asks 0 "the contract from before"
grep -q "src/Main.lev:8:" "$work/output" && fail "that is proved again"

# a mistake that comes back is found again without the solver
change Other "return n + 1" "return n + 9223372036854775807"
asks 1 "a mistake"
says "src/Other.lev:"
asks 0 "the same mistake"
says "src/Other.lev:"
"$levain" check --strict > "$work/output" 2>&1 && fail "it is not proved"
# whoever changes the answer in the file does not change what is true
if command -v sqlite3 > "$work/output"
then
    sqlite3 build/levain.db "UPDATE proofs SET answer = replace (answer, 'unproved ', 'proved')"
    sqlite3 build/levain.db "UPDATE proofs SET answer = 'proved' || char (10)"
    "$levain" check --strict > "$work/output" 2>&1 && fail "this is still not proved"
    says "src/Other.lev:"
    # the answers of two questions change places
    sqlite3 build/levain.db "UPDATE proofs SET (answer, hash) = (SELECT answer, hash FROM proofs p
        WHERE p.question != proofs.question AND p.answer LIKE 'proved%' LIMIT 1)"
    "$levain" check --strict > "$work/output" 2>&1 && fail "this is still not proved"
    says "src/Other.lev:"
else
    echo "sqlite3 is not here, so damaged databases are not tested"
fi
change Other "return n + 9223372036854775807" "return n + 1"
"$levain" check > "$work/output" 2>&1 || fail "there is no mistake"

echo "two" > "$work/version"
asks 4 "another version of the solver"

# what is damaged is asked again, and not believed
if command -v sqlite3 > "$work/output"
then
    sqlite3 build/levain.db "UPDATE proofs SET answer = 'proved' || char (10) || 'maybe'"
    asks 4 "damaged answers"
    sqlite3 build/levain.db "UPDATE proofs SET answer = ''"
    asks 4 "no answers"
    sqlite3 build/levain.db "DROP TABLE proofs"
    asks 4 "no table"
    asks 0 "the table is there again"
    # what nobody used for long goes away, and what is used stays
    sqlite3 build/levain.db "UPDATE proofs SET lastDay = lastDay - 31"
    asks 0 "old answers that are used"
    [ "$(sqlite3 build/levain.db 'SELECT count (*) FROM proofs')" -eq 4 ] ||
        fail "only four are used"
fi

# a directory that cannot change
if [ "$(id -u)" -ne 0 ]
then
    chmod a-w build build/levain.db
    asks 0 "answers that can only be read"
    change Other "return n + 1" "return n + 3"
    asks 1 "a change that cannot be kept"
    asks 1 "it was not kept"
    chmod u+w build build/levain.db
fi

# without proofs nothing is asked, and nothing is lost
: > "$work/asked"
"$levain" check --no-proof > "$work/output" 2>&1 || fail "there is no mistake"
[ -s "$work/asked" ] && fail "this needs no solver"
change Other "return n + [13]" "return n + 1"
asks 0 "after a check without proofs"

# many at once, which all keep the same
rm build/levain.db
processes=""
for i in 1 2 3 4 5 6
do
    "$levain" check > "$work/output$i" 2>&1 &
    processes="$processes $!"
done
for process in $processes
do
    wait "$process" || fail "there is no mistake"
done
for i in 1 2 3 4 5 6
do
    cmp "$work/output1" "$work/output$i" || fail "all should say the same"
done
asks 0 "after many at once"

# a solver that says something else is not believed
# answers <text for printf> <message>
answers ()
{
    cat > "$work/liar" <<E2
#!/bin/sh
[ "\$1" = "--version" ] || printf '$1'
E2
    chmod +x "$work/liar"
    LEVAIN_Z3="'$work/liar'" "$levain" check one.lev > "$work/output" 2>&1 &&
        fail "'$1' is no answer"
    says "$2"
}
cd "$work"
cat > one.lev <<'E2'
class One
{
    static const int64 next (const int64 n)
    {
        return n + 1
    }
}
E2
answers '#\n@\nunsat\nsat\n' "something unexpected: sat"
answers '#\n@\nunsat\nunsat\n' "something unexpected: unsat"
answers '#\n@\n' "did not answer all questions"
answers '#\n' "did not answer all questions"
answers '#\n@\nunsat\n@\nunsat\n' "did not answer all questions"
answers '#\n@\nunsat\n#\n@\nunsat\n' "something unexpected: #"
answers '#\n@\n(error "x")\nunsat\n' "reports a mistake"
answers '#\n@\nunsat\n(error "x")\n' "reports a mistake"
answers 'unsat\n' "does not understand"
answers '' "did not answer all questions"

# a program in one file has no place to keep anything
cat > one.lev <<'E2'
class One
{
    static const int32 main (const String[] arguments)
    {
        const int64[] a = [1]
        print (a[0])
        return 0
    }
}
E2
"$levain" check one.lev > "$work/output" 2>&1 || fail "there is no mistake"
[ -e build ] && fail "nothing should be there"
exit 0
