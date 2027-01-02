# The options of 'levain test', and what happens when somebody stops it.
# usage: test_command.sh <levain>
set -e
levain=$1
tests=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
export TMPDIR="$work"

fail ()
{
    echo "$1"
    cat "$work/output"
    exit 1
}

# runs tests that pass with some options, and compares all lines that say how a test ended
expect ()
{
    expected=$1
    shift
    "$levain" test --no-proof "$@" > "$work/output" 2>&1 || fail "the exit code should be 0"
    lines=$(grep -E "^(passed|FAILED|skipped)|tests passed|error: no test" "$work/output" |
            sed 's/:.*tests passed/ passed/; s/^[^ ]*safe: //' | cut -d: -f1-2 | tr '\n' ';')
    [ "$lines" = "$expected" ] || fail "got '$lines' and not '$expected'"
}

cd "$tests/test_modules/safe"
expect "passed safe:SafeTest.putAdds;safe passed;" --only SafeTest.putAdds
expect "passed safe:SafeTest.putAdds;safe passed;" --only safe:SafeTest.putAdds
expect "passed safe:SafeTest.putAdds;passed safe:SafeTest.putNeedsCoins;safe passed;" \
    --only putNeedsCoins --only putAdds
"$levain" test --no-proof --only SafeTest > "$work/output" 2>&1 && fail "one of them fails"
grep -q "safe: 2 of 3 tests passed" "$work/output" || fail "a class has all of its tests"
# a test directory, which is not in the names
"$levain" test --no-proof --only slow_test > "$work/output" 2>&1 && fail "one of them fails"
grep -q "safe: 2 of 3 tests passed" "$work/output" || fail "a directory has all of its tests"
"$levain" test --no-proof --only test/SafeTest.lev > "$work/output" 2>&1 && fail "one of them fails"
grep -q "safe: 2 of 3 tests passed" "$work/output" || fail "a file has all of its tests"
# from any directory, and with the whole path
for name in slow_test ../slow_test "$PWD/slow_test"
do
    (cd src && "$levain" test --no-proof --only "$name") > "$work/output" 2>&1 && fail "one of them fails"
    grep -q "safe: 2 of 3 tests passed" "$work/output" || fail "'$name' is a directory"
done
for name in Safe SafeTest.put put. slow lev ""
do
    "$levain" test --no-proof --only "$name" > "$work/output" 2>&1 && fail "'$name' is no test"
    grep -q "error: no test has the name '$name'" "$work/output" || fail "'$name' should be unknown"
done
# nothing runs if one of the names is wrong
"$levain" test --no-proof --only putAdds --only Wrong > "$work/output" 2>&1 && fail "wrong name"
grep -q "passed" "$work/output" && fail "nothing should run"

# the guide is in the compiler, and each topic in its list is there
for topic in $("$levain" guide | sed -n 's/^| \[\([a-z]*\)\].*/\1/p')
do
    "$levain" guide "$topic" > "$work/output" 2>&1 || fail "the guide has no '$topic'"
    "$levain" guide "$topic" | cmp - "$tests/../skills/levain/guide/$topic.md" || fail "'$topic' is another page"
done
grep -q "^# Getting the compiler" "$work/output" || fail "the last topic is 'install'"
"$levain" guide examples | cmp - "$tests/../skills/levain/examples/README.md" || fail "the guide has the list of examples"
for example in "$tests"/../skills/levain/examples/*.lev
do
    name=$(basename "$example")
    "$levain" guide "$name" | cmp - "$example" || fail "the guide has no '$name'"
    grep -q "^| \[$name\]($name) |" "$tests/../skills/levain/examples/README.md" || fail "'$name' is not in the list"
done
"$levain" guide nothing > "$work/output" 2>&1 && fail "there is no such topic"
grep -q "no topic 'nothing', but: overview mistakes" "$work/output" || fail "it lists the topics"
"$levain" guide tasks --json > "$work/output" 2>&1 && fail "the guide has no options"

# the order of tasks: a wrong number is no number, and there is only one of the two options
for options in "--schedules 0" "--schedules 2x" "--schedules 1000001" "--schedule -1" "--schedule" \
    "--schedule 1 --schedules 2"
do
    "$levain" test --no-proof $options > "$work/output" 2>&1 && fail "'$options' makes no sense"
    grep -q "^usage:" "$work/output" || fail "'$options' should show the usage"
done
orders=$tests/schedules/orders.lev
"$levain" test --no-proof "$orders" --schedules 50 --only losesMoney > "$work/output" 2>&1 && fail "it loses some"
number=$(sed -n "s/^to repeat that order: levain test .* --schedule \([0-9]*\) .*/\1/p" "$work/output")
[ -n "$number" ] || fail "the number of the order is missing"
# the line is a command that works, also with a path that needs quotes
mkdir "$work/it's here"
cp "$orders" "$work/it's here/"
"$levain" test --no-proof "$work/it's here/orders.lev" --schedules 50 --only losesMoney > "$work/output" 2>&1 &&
    fail "it loses some"
repeat=$(sed -n "s/^to repeat that order: levain //p" "$work/output")
eval "\"$levain\" $repeat" > "$work/output" 2>&1 && fail "the command repeats the order"
grep -q "^FAILED .* in order $number\$" "$work/output" || fail "the command is complete"
case $repeat in
    *" --no-proof --schedule $number --only SometimesTest.losesMoney") ;;
    *) fail "the command has the options" ;;
esac
"$levain" test --no-proof --release "$orders" --schedules 50 --only losesMoney > "$work/output" 2>&1 && fail "it loses some"
grep -q "^to repeat that order: .* --no-proof --release --schedule $number " "$work/output" || fail "it is the same build"
for run in 1 2 3
do
    "$levain" test --no-proof "$orders" --schedule "$number" --only losesMoney \
        --report "$work/report.xml" > "$work/output" 2>&1 && fail "order $number fails each time"
    grep -q "in order $number\"" "$work/report.xml" || fail "the report has the number"
done
"$levain" test --no-proof "$orders" --schedules 50 --only AlwaysTest > "$work/output" 2>&1 || fail "it passes"
grep -q "^passed AlwaysTest.keepsMoney in 50 orders" "$work/output" || fail "it says how many"
grep -q "^passed AlwaysTest.addsNumbers\$" "$work/output" || fail "it runs once"

# what later orders than the one that failed reach does not count, since it depends on timing whether they have run
cat > "$work/first.lev" << 'END'
import system:Atomic

class FirstTest
{
    static void add (const Atomic<int64> order, const int64 digit)
    {
        for (int64 i = 0; i < 3; ++i)
        {
            const int64 before = order.get ()
            order.set (before * 2 + digit)
        }
    }

    /// Slow only for the value that the first order has. So many later orders overtake it.
    static void look (const int64 number)
    {
        if (number != NUMBER)
        {
            print ("a later order")
            return
        }
        int64 sum = 0
        for (int64 i = 0; i < 100_000_000; ++i)
        {
            sum = (sum + i) % 1_000
        }
        print (sum)
    }

    @test
    static void isSlowInOneOrder ()
    {
        const Atomic<int64> order = Atomic<int64> (0)
        tasks
        {
            start FirstTest.add (order, 1)
            start FirstTest.add (order, 0)
        }
        const int64 number = order.get ()
        print ("number", number)
        FirstTest.look (number)
        check (number != NUMBER)
    }
}
END
# the value is only known when it ran
sed "s/!= NUMBER/== -1/" "$work/first.lev" > "$work/value.lev"
value=$("$levain" test --no-proof "$work/value.lev" --schedule 1 2>&1 | sed -n "s/^number //p")
[ -n "$value" ] || fail "the first order has a value"
sed "s/NUMBER/$value/" "$work/first.lev" > "$work/slow.lev"
"$levain" test --no-proof "$work/slow.lev" --schedules 100 --coverage-file "$work/many.info" > "$work/output" 2>&1 &&
    fail "the first order fails"
grep -q "^FAILED .* in order 1\$" "$work/output" || fail "the first one counts"
"$levain" test --no-proof "$work/slow.lev" --schedule 1 --coverage-file "$work/few.info" > /dev/null 2>&1 &&
    fail "it is the same order"
cmp "$work/many.info" "$work/few.info" || fail "later orders count"

# a line can be named from any directory
(cd src && "$levain" test --no-proof --only putAdds --covers Safe.lev:22) > "$work/output" 2>&1 ||
    fail "it passes"
tail -2 "$work/output" | tr -d '\n' | grep -q "^Safe.lev:22: reached by    safe:SafeTest.putAdds\$" ||
    fail "the line is known"
# also one that has only a branch
"$levain" test --no-proof --only some --covers ../../coverage/places.lev:58 ../../coverage/places.lev \
    > "$work/output" 2>&1 || fail "it passes"
grep -q "places.lev:58: reached by" "$work/output" || fail "a 'case' is a place"
"$levain" test --no-proof --only putNeedsCoins --covers Safe.put > "$work/output" 2>&1
grep -q "^    safe:SafeTest.putNeedsCoins" "$work/output" || fail "a call that breaks a contract counts"
"$levain" test --no-proof --coverage --coverage-file "$work/safe.info" > "$work/output" 2>&1 && fail "some of them fail"
grep -q "the tests reach 4 of 5 statements, 0 of 0 branches and 3 of 4 functions" "$work/output" ||
    fail "only the module itself counts"
[ "$(grep "^SF\|^FN:" "$work/safe.info" | tr '\n' ' ')" = "SF:src/Main.lev FN:5,safe:Main.main \
SF:src/Safe.lev FN:7,safe:Safe.open FN:12,safe:Safe.total FN:17,safe:Safe.put " ] ||
    fail "the file should only have the module itself"

# only tests have these options
"$levain" run --no-proof --only x > "$work/output" 2>&1 && fail "'run' has no tests"
"$levain" check --report x > "$work/output" 2>&1 && fail "'check' has no results"
"$levain" test --report "" > "$work/output" 2>&1 && fail "this is no file"

# the report, also if a test writes what XML cannot have
cat > "$work/some.lev" <<'END'
class SomeTest
{
    @test
    static void right ()
    {
    }

    @test
    static void wrong ()
    {
        print ("<a & \"b\">")
        check (1 > 2)
    }

    @test (skip: "<later>")
    static void skipped ()
    {
    }
}
END
cd "$work"
"$levain" test --no-proof some.lev --report report.xml > output 2>&1 && fail "one of them fails"
sed 's/time="[0-9.]*"/time=""/' report.xml > report
diff - report > output <<'END' || fail "the report is different"
<?xml version="1.0" encoding="UTF-8"?>
<testsuites>
  <testsuite name="some.lev" tests="3" failures="1" errors="0" skipped="1" time="">
    <testcase classname="SomeTest" name="right" file="some.lev" line="4" time=""/>
    <testcase classname="SomeTest" name="wrong" file="some.lev" line="9" time="">
      <failure message="it ended with an error">&lt;a &amp; &quot;b&quot;&gt;&#10;some.lev:12: error: this does not hold: check (1 &gt; 2)&#10;    left:  1&#10;    right: 2&#10;</failure>
    </testcase>
    <testcase classname="SomeTest" name="skipped" file="some.lev" line="16" time="">
      <skipped message="&lt;later&gt;"/>
    </testcase>
  </testsuite>
</testsuites>
END
"$levain" test --no-proof some.lev --report missing/report.xml > output 2>&1 && fail "no directory"
grep -q "missing/report.xml: cannot write the report" output || fail "it should say so"

# what the tests reach, also in the format of LCOV
cat > choice.lev <<'END'
class Choice
{
    static const int64 choose (const bool isFirst)
    {
        if (isFirst)
        {
            return 1
        }
        return 2
    }

    static void unused ()
    {
    }

    @test
    static void first ()
    {
        check (Choice.choose (true) == 1)
    }

    @test
    static void again ()
    {
        check (Choice.choose (true) == 1)
    }

    @test
    static void empty ()
    {
    }
}
END
"$levain" test --no-proof choice.lev --coverage-file choice.info --covers Choice.choose \
    --covers ./choice.lev:7 --covers choice.lev:9 > output 2>&1 || fail "all of them pass"
sed 1,4d output | diff - /dev/fd/3 3<<'END' > different || fail "$(cat different)"
Choice.choose: reached by
    Choice.again
    Choice.first
./choice.lev:7: reached by
    Choice.again
    Choice.first
choice.lev:9: no test comes by here
END
diff - choice.info > different <<'END' || fail "$(cat different)"
TN:
SF:choice.lev
FN:3,Choice.choose
FNDA:2,Choice.choose
FN:12,Choice.unused
FNDA:0,Choice.unused
FNF:2
FNH:1
BRDA:5,0,0,2
BRDA:5,0,1,0
BRF:2
BRH:1
DA:5,2
DA:7,2
DA:9,0
LF:3
LH:2
end_of_record
END
for place in Choice.missing choice.lev:8 choice.lev:999 other.lev:7 choice.lev:7x Choice.first ""
do
    "$levain" test --no-proof choice.lev --covers "$place" > output 2>&1 && fail "'$place' is nothing"
    grep -q "there is no function or statement at '$place'" output || fail "'$place' is unknown"
done
"$levain" run --no-proof choice.lev --coverage > output 2>&1 && fail "'run' has no tests"
"$levain" test --no-proof choice.lev --report same --coverage-file ./same > output 2>&1 &&
    fail "one would replace the other"
grep -q "same: error: two results" output || fail "it should say so"
"$levain" test --no-proof choice.lev --coverage-file "" > output 2>&1 && fail "this is no file"

# several run at once, and the results still have the order of the tests
{
    echo "class SlowTest"
    echo "{"
    for i in 1 2 3 4
    do
        printf '    @test (limit: %d00ms)\n    static void slow%d ()\n    {\n' $((9 - i)) "$i"
        printf '        int64 n = 1\n        while (n != 0)\n        {\n            n = n %% 7 + 1\n        }\n    }\n'
    done
    echo "}"
} > slow.lev
"$levain" test --no-proof slow.lev > output 2>&1 && fail "all of them are too slow"
[ "$(grep -o 'slow[1-4]: it took longer than [0-9]*ms' output | cut -c5 | tr -d '\n')" = 1234 ] ||
    fail "the order is wrong"

# whoever stops it stops the tests too, and nothing is left behind
sed 's/limit: [0-9]*ms/limit: 50s/' slow.lev > endless.lev
started ()
{
    tries=0
    until [ "$(pgrep -f "$work/levain-.*/tests [0-9]\$" | tee children | wc -l)" -ge "$1" ]
    do
        tries=$((tries + 1))
        [ "$tries" -lt 300 ] || fail "$1 tests should run at once"
        sleep 0.1
    done
}
ended ()
{
    for process in $(cat children)
    do
        ! kill -0 "$process" 2> /dev/null || fail "a test still runs"
    done
    [ -z "$(ls | grep '^levain-')" ] || fail "a temporary directory is left"
}
cores=$(getconf _NPROCESSORS_ONLN)
"$levain" test --no-proof endless.lev > output 2>&1 &
levain_process=$!
started $((cores < 4 ? cores : 4))
kill -TERM "$levain_process"
code=0
wait "$levain_process" || code=$?
[ "$code" -eq 143 ] || fail "the exit code is $code and not 143"
grep -q "stopped before all tests were done" output || fail "it should say that it was stopped"
ended

# nobody reads the results any more
{
    printf 'class PipedTest\n{\n    @test\n    static void quick ()\n    {\n    }\n\n'
    sed 1,2d endless.lev
} > piped.lev
mkfifo pipe
"$levain" test --no-proof piped.lev > pipe 2>&1 &
levain_process=$!
exec 3< pipe
started 1
exec 3<&-
code=0
# the first result comes while the others still run, and nobody is there
wait "$levain_process" || code=$?
[ "$code" -ne 0 ] || fail "the results went nowhere"
ended
# also if only the last lines have no reader
sed '/^    static void quick/,/^    }/!d' piped.lev | {
    printf 'class LastTest\n{\n    @test\n'
    cat
    printf '}\n'
} > last.lev
"$levain" test --no-proof last.lev > pipe 2>&1 &
levain_process=$!
exec 3< pipe
exec 3<&-
code=0
wait "$levain_process" || code=$?
[ "$code" -eq 141 ] || fail "the exit code is $code and not 141"
