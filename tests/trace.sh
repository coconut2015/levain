#!/bin/sh
# The traces of errors and exceptions: what LEVAIN_TRACE asks for, and names and lines in both builds.
# usage: trace.sh <levain>
levain=$1
directory=$(mktemp -d) || exit 1
trap 'rm -rf "$directory"' EXIT
directory=$(cd "$directory" && pwd -P)
cd "$directory" || exit 1
unset LEVAIN_TRACE

fail ()
{
    echo "$1"
    echo "--- expected"
    echo "$2"
    echo "--- got"
    echo "$3"
    explain
    exit 1
}

# what the tool of the system says about the module in a release build, to see why names are missing
explain ()
{
    [ "$(uname)" = Linux ] && cd "$directory/shop" || return
    "$levain" build --release --no-proof -o "$directory/explained" >/dev/null 2>&1 || return
    echo "--- the tool"
    LEVAIN_TRACE=all "$directory/explained" 2>&1 | sed -n 's/^    at .* +\(0x[0-9a-f]*\)$/\1/p' |
        xargs addr2line -a -C -f -i -e "$directory/explained"
}

# expect <what> <text> <what it is>
expect ()
{
    [ "$2" = "$3" ] || fail "$1" "$2" "$3"
}

mkdir -p shop/src/store/room shop/test
cat > shop/module.toml <<'EOF'
name = "shop"
version = "1.0.0"
EOF
cat > shop/src/ShopException.lev <<'EOF'
import system:Exception

public class ShopException : Exception
{
}
EOF
cat > shop/src/EmptyException.lev <<'EOF'
import shop:ShopException

public class EmptyException : ShopException
{
}
EOF
cat > shop/src/Shelf.lev <<'EOF'
import shop:EmptyException

class Shelf
{
    template <T>
    static const T pick (const T[] values, const int64 index)
        requires index != 7
    {
        return values[index]
    }

    static void requireOne (const int64 count)
    {
        if (count == 0)
        {
            throw EmptyException ("nothing is there")
        }
    }

    static const int64 countBad (const int64[] values, const int64 by)
    {
        int64[] sorted = copy (values)
        sorted.sort ((const int64 a, const int64 b) =>
                     a / by < b / by)
        return sorted.length
    }
}
EOF
cat > shop/src/store/room/Box.lev <<'EOF'
class Box
{
    static const int64 get (const int64[] values)
    {
        return values[9]
    }
}
EOF
cat > shop/src/Main.lev <<'EOF'
import shop:Shelf

class Main
{
    static void show (const int64 index)
    {
        const String[] names = ["a", "b"]
        print (Shelf.pick (names, index))
    }

    static const int32 main (const String[] arguments)
    {
        Main.show (1)
        Shelf.requireOne (0)
        return 0
    }
}
EOF
cat > shop/test/ShelfTest.lev <<'EOF'
import shop:Main
import shop:Shelf
import shop:store/room/Box

class ShelfTest
{
    @test
    static void index ()
    {
        Main.show (2)
    }

    @test
    static void contract ()
    {
        Main.show (7)
    }

    @test
    static void inside ()
    {
        check (Box.get ([1]) == 1)
    }

    @test
    static void lambda ()
    {
        check (Shelf.countBad ([3, 1], 0) == 2)
    }

    @test
    static void exception ()
    {
        Shelf.requireOne (0)
    }
}
EOF
cd shop || exit 1

message="src/Main.lev: 'main' threw 'shop:EmptyException': nothing is there"
trace="
    at shop:Shelf.requireOne (src/Shelf.lev:16)
    at shop:Main.main (src/Main.lev:14)"
run ()
{
    LEVAIN_TRACE=$1 "$levain" run $2 2>&1 >/dev/null | grep -v ": proved "
}
for build in --debug --release
do
    for proof in --proof --no-proof
    do
        options="$build $proof"
        expect "no setting, $options" "$message" "$(run '' "$options")"
        expect "all, $options" "$message$trace" "$(run all "$options")"
    done
    expect "only errors, $build" "$message" "$(run errors "$build --no-proof")"
    expect "the class, $build" "$message$trace" "$(run errors,shop:EmptyException "$build --no-proof")"
    expect "a base class, $build" "$message$trace" "$(run shop:ShopException "$build --no-proof")"
    expect "a part of a name, $build" "$message" "$(run shop:Empty,Exception "$build --no-proof")"
    LEVAIN_TRACE=all "$levain" run $build --no-proof >/dev/null 2>&1
    expect "the exit code, $build" 1 $?

    output=$(LEVAIN_TRACE=errors "$levain" test $build --no-proof 2>&1)
    for lines in \
        "length 2
    at shop:Shelf.pick<String> (src/Shelf.lev:9)
    at shop:Main.show (src/Main.lev:8)
    at shop:ShelfTest.index (test/ShelfTest.lev:10)
FAILED" \
        "length 1
    at shop:store/room/Box.get (src/store/room/Box.lev:5)
    at shop:ShelfTest.inside (test/ShelfTest.lev:22)
FAILED" \
        "requires index != 7
    at shop:Shelf.pick<String> (src/Shelf.lev:7)
    at shop:Main.show (src/Main.lev:8)
    at shop:ShelfTest.contract (test/ShelfTest.lev:16)
FAILED"
    do
        case "$output" in
            *"$lines"*) ;;
            *) fail "levain test $build" "$lines" "$output" ;;
        esac
    done
    # through the library, and a function that is a lambda; both have the name of where they are
    echo "$output" | grep -q "at system:Arrays.sort.*system/Arrays.lev:" &&
        echo "$output" | grep -q "at shop:Shelf.countBad (src/Shelf.lev:2[2-4])" ||
        fail "sorting with a lambda $build" "calls in system:Arrays" "$output"
    # what C++ puts into a function is no call
    [ "$(echo "$output" | grep "^    at" | uniq -d)" = "" ] || fail "calls that are there twice $build" "" "$output"
    case "$output" in
        *LEVAIN_TRACE*) fail "a hint although there is a setting" "" "$output" ;;
    esac
done
"$levain" test --no-proof 2>&1 | grep -q "^LEVAIN_TRACE=errors shows the calls" ||
    fail "levain test without the setting" "a hint" "nothing"

# a program that is built writes positions, and 'levain trace' names them
cd "$directory" || exit 1
cat > index.lev <<'EOF'
class Main
{
    static const int64 get (const int64[] values, const int64 index)
    {
        return values[index]
    }

    static const int32 main (const String[] arguments)
    {
        const int64[] values = [1, 2]
        print (Main.get (values, 5))
        return 0
    }
}
EOF
named="index.lev:5: error: there is no such element: index 5, length 2
    at Main.get (index.lev:5)
    at Main.main (index.lev:11)
and more"
for build in --debug --release
do
    rm -rf program program.* moved
    "$levain" build $build --no-proof index.lev -o program >/dev/null 2>&1 || exit 1
    raw=$(LEVAIN_TRACE=errors ./program 2>&1; echo "and more")
    case "$raw" in
        *"    at $directory/program "*" +0x"*) ;;
        *) fail "positions $build" "    at $directory/program ... +0x..." "$raw" ;;
    esac
    expect "levain trace $build" "$named" "$(echo "$raw" | "$levain" trace)"
    mkdir moved && mv program* moved
    expect "a program that is gone, $build" "$raw" "$(echo "$raw" | "$levain" trace)"
    if [ $build = --release ]
    then
        expect "a program that was moved" "$named" "$(echo "$raw" | "$levain" trace moved/program)"
        # the positions of another build are wrong, so nobody gets names for them
        echo 'class Main
{
    static const int32 main (const String[] arguments)
    {
        print (1)
        return 0
    }
}' > other.lev
        "$levain" build $build --no-proof other.lev -o other >/dev/null 2>&1 || exit 1
        # nothing for a debugger, but the same build
        cp moved/program stripped
        if strip stripped 2>/dev/null && [ ! -d stripped.dSYM ] && [ "$(uname)" = Linux ]
        then
            expect "a program without names" "$raw" "$(echo "$raw" | "$levain" trace stripped)"
        fi
        # an executable is replaced at once, and nothing else stays
        expect "the files of a release build" "$(ls -d moved/program moved/program.cpp moved/program.dSYM 2>/dev/null)" \
            "$(ls -d moved/program*)"
        expect "another build" "$raw" "$(echo "$raw" | "$levain" trace other)"
    fi
    [ "$(./moved/program 2>&1)" = "index.lev:5: error: there is no such element: index 5, length 2" ] ||
        fail "no setting $build" "no trace" "$(./moved/program 2>&1)"
done

# what is caught writes nothing by itself, and with 'printTrace ()' as much as the setting asks for
cd "$directory" || exit 1
cat > caught.lev <<'EOF'
import system:Error
import system:Exception

class OddException : Exception
{
}

class Main
{
    static void fail (const int64 number)
    {
        if (number == 1)
        {
            throw OddException ("odd")
        }
        check (number == 2)
    }

    static void run (const int64 number)
    {
        try
        {
            Main.fail (number)
        }
        catch (const OddException exception)
        {
            exception.printTrace ()
        }
        catch (const Error error)
        {
            error.printTrace ()
        }
    }

    static const int32 main (const String[] arguments)
    {
        Main.run (1)
        Main.run (3)
        return 0
    }
}
EOF
odd="caught.lev:14: OddException: odd"
oddTrace="
    at Main.fail (caught.lev:14)
    at Main.run (caught.lev:23)
    at Main.main (caught.lev:37)"
wrong="
caught.lev:16: error: this does not hold: check (number == 2)
    left:  3
    right: 2"
wrongTrace="
    at Main.fail (caught.lev:16)
    at Main.run (caught.lev:23)
    at Main.main (caught.lev:38)"
runCaught ()
{
    LEVAIN_TRACE=$1 "$levain" run $2 --no-proof caught.lev 2>&1
}
for build in --debug --release
do
    expect "caught, no setting $build" "$odd$wrong" "$(runCaught '' $build)"
    expect "caught, errors $build" "$odd$wrong$wrongTrace" "$(runCaught errors $build)"
    expect "caught, the class $build" "$odd$oddTrace$wrong" "$(runCaught OddException $build)"
    expect "caught, all $build" "$odd$oddTrace$wrong$wrongTrace" "$(runCaught all $build)"
done

if [ "$(uname)" = Darwin ]
then
    # what belongs to debuggers is replaced only with the program, and nothing else goes away
    rm -rf program program.*
    "$levain" build --release --no-proof index.lev -o program >/dev/null 2>&1 || exit 1
    raw=$(LEVAIN_TRACE=errors ./program 2>&1; echo "and more")
    printf '#!/bin/sh\n"%s" "$@"\nexit 1\n' "${CXX:-c++}" > failing
    chmod +x failing
    CXX=$directory/failing "$levain" build --release --no-proof other.lev -o program >/dev/null 2>&1 &&
        fail "a compiler that fails" "an error" "nothing"
    expect "after a build that failed" "$named" "$(echo "$raw" | "$levain" trace)"
    echo mine > program.dSYM/notes
    "$levain" build --release --no-proof other.lev -o program >/dev/null 2>&1 || exit 1
    "$levain" build --release --no-proof index.lev -o program >/dev/null 2>&1 || exit 1
    raw=$(LEVAIN_TRACE=errors ./program 2>&1; echo "and more")
    expect "after two more builds" "$named" "$(echo "$raw" | "$levain" trace)"
    expect "a file of somebody else" mine "$(cat program.dSYM/notes)"
    rm -rf program.dSYM && mkdir program.dSYM && echo mine > program.dSYM/notes
    "$levain" build --release --no-proof index.lev -o program >/dev/null 2>&1 || exit 1
    expect "a directory of somebody else" "notes mine" "$(ls program.dSYM) $(cat program.dSYM/notes)"
    # a link can lead to what belongs to another program with the same name
    mkdir -p elsewhere/real.dSYM/Contents/Resources/DWARF
    echo mine > elsewhere/real.dSYM/Contents/Resources/DWARF/program
    for link in program.dSYM program.dSYM/Contents program.dSYM/Contents/Resources/DWARF
    do
        rm -rf program.dSYM && mkdir -p "$(dirname $link)"
        ln -s "$directory/elsewhere/real.dSYM${link#program.dSYM}" $link
        "$levain" build --release --no-proof index.lev -o program >/dev/null 2>&1 || exit 1
        expect "a link at $link" mine "$(cat elsewhere/real.dSYM/Contents/Resources/DWARF/program)"
    done
    expect "nothing temporary" "" "$(ls | grep tmp)"
fi
