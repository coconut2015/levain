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

expect "logging_Log money_Coins program system_Exception vaults_Limits "
writes "^lines 3"
expect ""
[ -f build/objects/.gitignore ] || fail "git would see the objects"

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
before=${CXX:-}
compiler=${CXX:-c++}
CXX="$compiler -DSOMETHING" "$levain" build --no-proof -o program
[ "$(ls build/objects/logging_Log-*.o | wc -l)" -eq 2 ] || fail "the options do not matter"

# so are other headers and options that only the compiler finds
all="logging_Log money_Coins program system_Exception vaults_Limits "
echo '#define FIRST 1' > config.hpp
echo '-DFIRST_OPTION' > options
printf '#!/bin/sh\nexec %s $EXTRA_FLAGS "$@"\n' "$compiler" > wrapper
chmod +x wrapper
export CXX="$PWD/wrapper -include $PWD/config.hpp @$PWD/options"
expect "$all"
expect ""
echo '#define FIRST 2' > config.hpp
expect "$all"
echo '-DSECOND_OPTION' > options
expect "$all"
export EXTRA_FLAGS=-DEXTRA
expect "$all"
expect ""
unset EXTRA_FLAGS
# and a runtime that comes before that of levain
mkdir other
cp "$(dirname "$levain")/include/levain/levain_runtime.hpp" other/
export CXX="$compiler -I$PWD/other"
expect "$all"
echo '#define SOMETHING_ELSE' >> other/levain_runtime.hpp
expect "$all"
export CXX="$PWD/wrapper -include $PWD/config.hpp @$PWD/options"
# what does not compile must not work because of old objects
echo '#error changed' > config.hpp
if "$levain" build --no-proof -o program 2> output
then
    fail "an old object is used"
fi
export CXX="$before"
expect ""

# where levain runs does not matter
(cd src && "$levain" build --no-proof -o ../program)
expect ""

# several builds at once
processes=
rm -r build
for i in 1 2 3 4
do
    "$levain" build --no-proof -o "program$i" &
    processes="$processes $!"
done
for process in $processes
do
    wait "$process" || fail "a build failed next to others"
done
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
expect "logging_Log money_Coins program system_Exception vaults_Limits "
writes "^lines 3"

# a damaged object is made again
for file in build/objects/vaults_Limits-*.o build/objects/vaults_Limits-*.cpp
do
    : > "$file"
done
rm program
expect ""
writes "^lines 3"

# old versions are removed, but the last 8 stay, and so does what is used and what is not from levain
used=$(ls build/objects/logging_Log-*.o)
touch -t 201901010000 "$used"
name=build/objects/logging_Log-0123456789abcdef0123456789abcde
for i in 1 2 3 4 5 6 7 8 9
do
    touch -t "20200101000$i" "$name$i.o" "build/objects/report-$i.txt"
done
touch -t 202001010000 "${name}0.o.1.tmp" build/objects/notes.tmp
change src/Main.lev 's/"lines"/"Lines"/'
expect "vaults_Limits "
[ "$(ls build/objects/logging_Log-*.o | wc -l)" -eq 8 ] || fail "8 versions should stay"
[ ! -f "${name}1.o" ] || fail "the oldest one is still there"
[ -f "$used" ] || fail "an object that is used was removed"
[ ! -f "${name}0.o.1.tmp" ] || fail "an old temporary file is still there"
[ -f build/objects/notes.tmp ] && [ -f build/objects/report-1.txt ] || fail "files of others were removed"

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
mkdir -p build/objects
chmod a-x build/objects
"$levain" build --no-proof -o program
writes "^Lines 3"
chmod a+x build/objects

# several builds of one executable
rm program
processes=
for i in 1 2 3 4
do
    "$levain" build --no-proof -o program &
    processes="$processes $!"
done
for process in $processes
do
    wait "$process" || fail "a build failed next to others"
done
writes "^Lines 3"

# names that look like options
for name in -example @example "it's one"
do
    "$levain" build --no-proof -o "$name"
    "$levain" build --no-proof --release -o "$name"
    [ -x "./$name" ] || fail "$name is missing"
done

# the names of files are only so long
long=$(printf 'a%.0s' 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30)
long=$long$long
mkdir -p "src/$long/$long/$long/$long"
printf 'public class Far\n{\n    public static void go ()\n    {\n        print ("far")\n    }\n}\n' \
    > "src/$long/$long/$long/$long/Far.lev"
"$levain" build --no-proof -o program
rm -r "src/$long"

# where the objects are is no place for the executable
rm -r build
for options in --debug --release
do
    for place in build build/ build/objects ./src/../build
    do
        if "$levain" build --no-proof $options -o "$place" 2> output
        then
            fail "the executable is where the objects should be"
        fi
        grep -q "$place: error: levain keeps its own files there" output || fail "$(cat output)"
    done
done
mkdir vaults
if "$levain" build --no-proof 2> output
then
    fail "a directory is no executable"
fi
grep -q "vaults: error: this is a directory" output || fail "$(cat output)"
