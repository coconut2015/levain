# Builds a module again after changes, and looks at which objects are new.
# usage: incremental.sh <levain>
set -e
levain=$1
tests=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'chmod -R u+w "$work"; rm -rf "$work"' EXIT
mkdir "$work/modules"
cp -R "$tests/modules/vaults" "$work/modules/vaults"
cp -R "$tests/dependencies" "$work/dependencies"
cd "$work/modules/vaults"
rm -rf build
money=../../dependencies/money/src

fail ()
{
    echo "$1"
    ls build/objects
    exit 1
}

# builds, and compares the objects that are new, without their hashes, with those that should be
expect ()
{
    ls build/objects/*.o > before 2>/dev/null || true
    "$levain" build --no-proof -o program
    ls build/objects/*.o > after
    new=$(comm -13 before after | sed 's:.*/::; s:-.*::' | tr '\n' ' ')
    [ "$new" = "$1" ] || fail "new objects: '$new', and not '$1'"
}

# what the program writes has a line with this
writes ()
{
    ./program > output 2>&1 || true
    grep -q "$1" output || fail "the program does not write '$1'"
}

change ()
{
    sed "$2" "$1" > changed
    ! cmp -s changed "$1" || fail "nothing changes in $1"
    mv changed "$1"
}

expect "logging_Log money_Coins program vaults_Limits "
writes "^lines 3"
expect ""
[ -f build/.gitignore ] || fail "git would see the objects"

# a time is no change, and neither is a comment
touch src/Main.lev $money/Vault.lev
change $money/Vault.lev 's:^/// What is public.*:/// Something else:'
expect ""

# the body of a function in one group
change src/Main.lev 's/"lines"/"Lines"/'
expect "vaults_Limits "
writes "^Lines 3"

# and back, which is there already
change src/Main.lev 's/"Lines"/"lines"/'
expect ""
writes "^lines 3"

# the size of an object matters to everybody who uses it, but not to 'logging'
change $money/Vault.lev 's/^    int64 coins$/    const int64 more\
    int64 coins/'
change $money/Vault.lev 's/coins: 0/more: 4, coins: 0/'
expect "money_Coins vaults_Limits "
writes "^7 20 1000 false"

# other options of the compiler are other objects
CXX="${CXX:-c++} -DSOMETHING" "$levain" build --no-proof -o program
[ "$(ls build/objects/logging_Log-*.o | wc -l)" -eq 2 ] || fail "the options do not matter"

# several builds at once
rm -r build
for i in 1 2 3 4
do
    "$levain" build --no-proof -o "program$i" &
done
wait
for i in 1 2 3 4
do
    "./program$i" > output 2>&1 || true
    grep -q "^lines 3" output || fail "program $i is not right"
done
[ -z "$(ls build/objects | grep tmp)" ] || fail "something is left behind"

# a runtime that is damaged only costs time
for file in build/objects/runtime-*.hpp.*
do
    echo damaged > "$file"
done
rm build/objects/*.o
expect "logging_Log money_Coins program vaults_Limits "
writes "^lines 3"

# old versions are removed, but the last 8 stay
for i in 1 2 3 4 5 6 7 8 9
do
    touch -t "20200101000$i" "build/objects/logging_Log-$i.o"
done
touch -t 202001010000 build/objects/logging_Log-0.o.1.tmp
change src/Main.lev 's/"lines"/"Lines"/'
expect "vaults_Limits "
[ "$(ls build/objects/logging_Log-*.o | wc -l)" -eq 8 ] || fail "8 versions should stay"
[ ! -f build/objects/logging_Log-1.o ] || fail "the oldest one is still there"
[ -z "$(ls build/objects | grep tmp)" ] || fail "an old temporary file is still there"

# the tests share the objects of the program
mkdir test
printf 'class MainTest\n{\n    @test\n    static void test ()\n    {\n        check (true)\n    }\n}\n' \
    > test/MainTest.lev
"$levain" test --no-proof | grep -q "1 of 1 tests passed"
rm -r test

# a release build needs no objects, and neither does a directory that cannot change
rm -r build
"$levain" build --no-proof --release -o program
writes "^Lines 3"
[ ! -d build ] || fail "a release build has no objects"
chmod a-w .
if [ ! -w . ]
then
    "$levain" build --no-proof -o ../program
    [ ! -d build ] || fail "the directory could change"
fi
chmod u+w .
mkdir vaults
if "$levain" build --no-proof 2> output
then
    fail "a directory is no executable"
fi
grep -q "vaults: error: this is a directory" output || fail "$(cat output)"
