# The questions of 'levain query', and when its database is made again.
# usage: query.sh <levain>
set -e
levain=$1
work=$(mktemp -d)
trap 'chmod -R u+w "$work"; rm -rf "$work"' EXIT
mkdir -p "$work/paint/src" "$work/paint/test" "$work/base/src"
cd "$work/paint"

fail ()
{
    echo "$1"
    cat "$work/output"
    exit 1
}

# asks something, and compares the whole answer with the input
expect ()
{
    "$levain" query "$@" > "$work/output" 2>&1 || fail "'$*' should have an answer"
    diff - "$work/output" > "$work/different" || fail "'$*' is different: $(cat "$work/different")"
}

# asks something that has no answer
refuse ()
{
    code=$1
    message=$2
    shift 2
    actual=0
    "$levain" query "$@" > "$work/output" 2>&1 || actual=$?
    [ "$actual" -eq "$code" ] || fail "'$*' should end with $code and not $actual"
    grep -q "$message" "$work/output" || fail "'$*' should say '$message'"
}

cat > ../base/module.toml <<'E2'
name = "base"
version = "0.2.0"
source = ["src"]
E2
cat > ../base/src/Names.lev <<'E2'
/// Names for people.
public class Names
{
    /// The one in front.
    public static const String FIRST = "first"

    static const int64 HIDDEN = 1

    public static const int64 getHidden ()
    {
        return Names.HIDDEN
    }
}
E2
cat > module.toml <<'E2'
name = "paint"
version = "1.0.0"
source = ["src"]
test = ["test"]

[dependencies]
base = { path = "../base" }
E2
cat > src/Color.lev <<'E2'
enum Color
{
    RED
    GREEN
    BLUE
}
E2
cat > src/Empty.lev <<'E2'
@error
class Empty
{
    const Color color
}
E2
sed -i.old '1i\
import paint:Color\

' src/Empty.lev
rm src/Empty.lev.old
cat > src/Can.lev <<'E2'
import paint:Color
import paint:Empty

/// Paint of one color.
/// It can run out.
class Can
{
    const Color color
    int64 level
    int64[] uses

    /// Takes some of it.
    void take (const int64 amount)
        requires amount > 0
        ensures this.level >= 0
    {
        if (amount > this.level)
        {
            fail Empty (color: this.color)
        }
        this.level -= amount
        this.uses[0] = amount
    }

    void refill (Can other)
    {
        this.level = other.level
        this.uses.append (1)
        this.drain (&other)
    }

    void drain (Can other)
    {
        this.level += 1
        other.level = 0
    }

    static void use (Can can)
    {
        try can.take (1)
    }
}
E2
cat > src/Main.lev <<'E2'
import base:Names
import paint:Can
import paint:Color
import paint:Empty

class Main
{
    static const String nameOf (const Color color)
    {
        switch (color)
        {
            case Color.RED:
            case Color.GREEN:
                return "bright"
            default:
                return Names.FIRST
        }
    }

    static void warn (const Color color)
    {
        switch (color)
        {
            case Color.RED:
                print ("careful")
        }
    }

    static void main ()
    {
        Can can = Can (color: Color.RED, level: 3, uses: [0])
        try
        {
            try Can.use (&can)
        }
        catch (const Empty error)
        {
            Main.warn (error.color)
        }
        print (Main.nameOf (can.color))
    }
}
E2
cat > test/CanTest.lev <<'E2'
import paint:Can
import paint:Color
import paint:Empty

class CanTest
{
    @test (fails: Empty)
    static void runsOut ()
    {
        Can can = Can (color: Color.BLUE, level: 0, uses: [0])
        try Can.use (&can)
    }
}
E2

expect show Can.take <<'E2'
src/Can.lev:13: function paint:Can.take
    /// Takes some of it.
    void take (const int64 amount)
        requires amount > 0
        ensures this.level >= 0
      - changes this.level, this.uses[...]
      - can fail with paint:Empty, after changing nothing
      - can stop with a fault: src/Can.lev:22, not proved: there is such an element
E2
expect show Empty <<'E2'
src/Empty.lev:4: error paint:Empty
    @error
    class Empty
src/Empty.lev:6: field paint:Empty.color
    const Color color
E2
expect show Color.RED <<'E2'
src/Color.lev:3: value paint:Color.RED
    RED
E2
# what is public in another module, and nothing else of it
expect module base <<'E2'
../base/module.toml: module base 0.2.0
../base/src/Names.lev:2: class base:Names
    /// Names for people.
    public class Names
../base/src/Names.lev:5: constant base:Names.FIRST
    /// The one in front.
    public static const String FIRST = "first"
../base/src/Names.lev:9: function base:Names.getHidden
    public static const int64 getHidden ()
      - changes nothing
E2
expect module <<'E2'
module.toml: module paint 1.0.0
    uses the module base
E2
expect callers Can.level <<'E2'
src/Can.lev:15: paint:Can.take reads paint:Can.level
src/Can.lev:17: paint:Can.take reads paint:Can.level
src/Can.lev:21: paint:Can.take changes paint:Can.level
src/Can.lev:27: paint:Can.refill changes paint:Can.level
src/Can.lev:27: paint:Can.refill reads paint:Can.level
src/Can.lev:34: paint:Can.drain changes paint:Can.level
src/Can.lev:35: paint:Can.drain changes paint:Can.level
E2
expect callers Can.uses <<'E2'
src/Can.lev:22: paint:Can.take changes paint:Can.uses
src/Can.lev:28: paint:Can.refill changes paint:Can.uses
E2
expect callers Empty <<'E2'
src/Can.lev:19: paint:Can.take makes paint:Empty
src/Main.lev:36: paint:Main.main catches paint:Empty
src/Main.lev:38: paint:Main.main reads paint:Empty.color
E2
expect callers Can.refill <<'E2'
nothing uses it
E2
expect impact Can.take <<'E2'
src/Can.lev:38: function paint:Can.use uses it
src/Main.lev:29: function paint:Main.main uses it through 1 other
test/CanTest.lev:8: test paint:CanTest.runsOut uses it through 1 other
E2
expect errors Can.use <<'E2'
paint:Empty comes from 'paint:Can.take'
E2
expect errors Main.main <<'E2'
it raises no errors
E2
expect switches Color <<'E2'
src/Main.lev:10: paint:Main.nameOf
    RED goes to line 12
    GREEN goes to line 13
    BLUE goes to 'default' in line 15
src/Main.lev:22: paint:Main.warn
    RED goes to line 24
    GREEN has no case, so nothing happens
    BLUE has no case, so nothing happens
E2
"$levain" query unproved > "$work/output" 2>&1 || fail "it should have an answer"
grep -q "^src/Can.lev:22:[0-9]*: not proved: there is such an element" "$work/output" ||
    fail "this is not proved"

# JSON
expect errors Can.use --json <<'E2'
[
  {"error": "paint:Empty", "way": "'paint:Can.take'", "file": "src/Empty.lev", "line": 4}
]
E2
expect errors Main.main --json <<'E2'
[]
E2
expect show Names.FIRST --json <<'E2'
[
  {"name": "base:Names.FIRST", "kind": "constant", "file": "../base/src/Names.lev", "line": 5, "isPublic": true, "comment": "The one in front.", "source": "public static const String FIRST = \"first\"", "facts": []}
]
E2

# names and questions that do not make sense
refuse 1 "there is nothing named 'Cans'" show Cans
refuse 1 "there is nothing named 'an.take'" show an.take
refuse 1 "'paint:Can' is no function" errors Can
refuse 1 "'paint:Can' is no enum" switches Can
refuse 1 "there is no module 'missing'" module missing
refuse 2 "usage" show
refuse 2 "usage" unproved Can
refuse 2 "usage" unproved --no-proof
refuse 2 "usage" everything Can
refuse 2 "usage" show ""
refuse 2 "usage" show Can --only Can
refuse 2 "usage" show Can --strict
"$levain" check --json > "$work/output" 2>&1 && fail "'check' has no JSON"

# from another directory of the module, the paths begin there
(cd src && "$levain" query errors Can.use --json) > "$work/output" 2>&1 || fail "it has an answer"
grep -q '"file": "../src/Empty.lev"' "$work/output" || fail "the path should begin here"

# nothing is checked again as long as nothing changes, so no solver is needed
"$levain" query show Can > "$work/output" 2>&1 || fail "it should have an answer"
export LEVAIN_Z3=missing
expect errors Main.main <<'E2'
it raises no errors
E2
echo >> src/Main.lev
refuse 2 "proofs need the solver" errors Main.main
expect errors Main.main --no-proof <<'E2'
it raises no errors
E2
# what was made without proofs does not tell what is proved
refuse 2 "proofs need the solver" show Can.take
unset LEVAIN_Z3

# a new value has to be looked at, once
sed -i.old 's/    BLUE/    BLUE\
    WHITE/' src/Color.lev
rm src/Color.lev.old
"$levain" check --no-proof > "$work/output" 2>&1 || fail "this is no mistake"
diff - "$work/output" <<'E2' || fail "each switch should be listed"
paint:Color has the new value WHITE. Look at each 'switch' over it:
src/Main.lev:10: paint:Main.nameOf
    WHITE goes to 'default' in line 15
src/Main.lev:22: paint:Main.warn
    WHITE has no case, so nothing happens
E2
"$levain" check --no-proof > "$work/output" 2>&1 || fail "this is no mistake"
[ -s "$work/output" ] && fail "it was said already"

# with a mistake, the last answer that was right, which says so
cp src/Can.lev "$work/Can.lev"
echo "oops" >> src/Can.lev
refuse 1 "src/Can.lev:43:1: error" errors Can.use
grep -q "this is the answer from before" "$work/output" || fail "it should say that it is old"
grep -q "paint:Empty comes from 'paint:Can.take'" "$work/output" || fail "it should answer"
rm build/levain.db
refuse 1 "src/Can.lev:43:1: error" errors Can.use
grep -q "from before" "$work/output" && fail "there is no old answer"
cp "$work/Can.lev" src/Can.lev

# many at once
for i in 1 2 3 4 5 6 7 8
do
    "$levain" query errors Can.use --no-proof > "$work/output$i" 2>&1 &
done
wait
for i in 1 2 3 4 5 6 7 8
do
    [ "$(cat "$work/output$i")" = "paint:Empty comes from 'paint:Can.take'" ] ||
        { cat "$work/output$i"; exit 1; }
done

# the file of somebody else stays as it is
echo "mine" > build/levain.db
refuse 2 "this is not a database of levain" show Can
"$levain" check --no-proof > "$work/output" 2>&1 || fail "the program has no mistake"
grep -q "note: .*this is not a database of levain" "$work/output" || fail "it should say so"
[ "$(cat build/levain.db)" = "mine" ] || fail "it should not change"
rm build/levain.db
"$levain" build --no-proof -o build/levain.db > "$work/output" 2>&1 && fail "the database is there"
grep -q "write where to put" "$work/output" || fail "it should say so"

# it works without a place for the database
rm -rf build
chmod a-w .
expect errors Can.use --no-proof <<'E2'
paint:Empty comes from 'paint:Can.take'
E2
"$levain" check --no-proof > "$work/output" 2>&1 || fail "the program has no mistake"
chmod u+w .
[ -e build ] && fail "nothing should be there"
exit 0
