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
      <failure message="it ended with a fault">&lt;a &amp; &quot;b&quot;&gt;&#10;some.lev:12: fault: this does not hold: check (1 &gt; 2)&#10;    left:  1&#10;    right: 2&#10;</failure>
    </testcase>
    <testcase classname="SomeTest" name="skipped" file="some.lev" line="16" time="">
      <skipped message="&lt;later&gt;"/>
    </testcase>
  </testsuite>
</testsuites>
END
"$levain" test --no-proof some.lev --report missing/report.xml > output 2>&1 && fail "no directory"
grep -q "missing/report.xml: cannot write the report" output || fail "it should say so"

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
