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
cat > ../base/src/Counter.lev <<'E2'
public class Counter
{
    int64 secret

    public void add ()
        requires this.getSecret () < 100
    {
        this.secret += 1
    }

    public const int64 getSecret () const
    {
        return this.secret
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
cat > src/EmptyException.lev <<'E2'
import system:Exception

class EmptyException : Exception
{
    const Color color
}
E2
sed -i.old '1i\
import paint:Color\
' src/EmptyException.lev
rm src/EmptyException.lev.old
cat > src/Can.lev <<'E2'
import paint:Color
import paint:EmptyException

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
            throw EmptyException (message: "empty", color: this.color)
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
        can.take (1)
    }
}
E2
cat > src/Main.lev <<'E2'
import base:Names
import paint:Can
import paint:Color
import paint:EmptyException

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

    static const int32 main (const String[] arguments)
    {
        Can can = Can (color: Color.RED, level: 3, uses: [0])
        try
        {
            Can.use (&can)
        }
        catch (const EmptyException exception)
        {
            Main.warn (exception.color)
        }
        print (Main.nameOf (can.color))
        return 0
    }
}
E2
cat > test/CanTest.lev <<'E2'
import paint:Can
import paint:Color
import paint:EmptyException

class CanTest
{
    @test (throws: EmptyException)
    static void runsOut ()
    {
        Can can = Can (color: Color.BLUE, level: 0, uses: [0])
        Can.use (&can)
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
      - can throw paint:EmptyException, after changing nothing
      - can stop with an error: src/Can.lev:22, not proved: there is such an element
E2
expect show EmptyException <<'E2'
src/EmptyException.lev:5: exception paint:EmptyException
    class EmptyException : Exception
src/EmptyException.lev:7: field paint:EmptyException.color
    const Color color
E2
expect show Color.RED <<'E2'
src/Color.lev:3: value paint:Color.RED
    RED
E2
# what is public in another module, and nothing else of it, also not why Counter cannot be '@shared'
expect module base <<'E2'
../base/module.toml: module base 0.2.0
../base/src/Counter.lev:1: class base:Counter
    public class Counter
      - cannot be '@shared'
../base/src/Counter.lev:5: function base:Counter.add
    public void add ()
        requires this.getSecret () < 100
      - changes this.secret
../base/src/Counter.lev:11: function base:Counter.getSecret
    public const int64 getSecret () const
      - changes nothing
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
src/Main.lev:31: paint:Main.main sets paint:Can.level
test/CanTest.lev:10: paint:CanTest.runsOut sets paint:Can.level
E2
expect callers Can.uses <<'E2'
src/Can.lev:22: paint:Can.take changes paint:Can.uses
src/Can.lev:28: paint:Can.refill changes paint:Can.uses
src/Main.lev:31: paint:Main.main sets paint:Can.uses
test/CanTest.lev:10: paint:CanTest.runsOut sets paint:Can.uses
E2
expect callers EmptyException <<'E2'
src/Can.lev:19: paint:Can.take throws paint:EmptyException
src/Can.lev:19: paint:Can.take sets paint:EmptyException.color
src/Main.lev:36: paint:Main.main catches paint:EmptyException
src/Main.lev:38: paint:Main.main reads paint:EmptyException.color
test/CanTest.lev:7: paint:CanTest.runsOut names paint:EmptyException
E2
expect callers Can.refill <<'E2'
nothing uses it
E2
expect impact Can.take <<'E2'
src/Can.lev:38: function paint:Can.use uses it
src/Main.lev:29: function paint:Main.main uses it through 1 other
test/CanTest.lev:8: test paint:CanTest.runsOut uses it through 1 other
E2
expect exceptions Can.use <<'E2'
paint:EmptyException comes from 'paint:Can.take'
E2
expect exceptions Main.main <<'E2'
it throws no exceptions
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
expect exceptions Can.use --json <<'E2'
[
  {"exception": "paint:EmptyException", "way": "'paint:Can.take'", "file": "src/EmptyException.lev", "line": 5}
]
E2
expect exceptions Main.main --json <<'E2'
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
refuse 1 "'paint:Can' is no function" exceptions Can
refuse 1 "'paint:Can' is no enum" switches Can
refuse 1 "there is no module 'missing'" module missing
refuse 2 "usage" show
refuse 2 "usage" unproved Can
refuse 2 "usage" unproved --no-proof
refuse 2 "usage" everything Can
refuse 2 "usage" show ""
refuse 2 "usage" show Can --only Can
refuse 2 "usage" show Can --strict
refuse 2 "usage" show Can --release
refuse 2 "usage" show Can -o ""
code=0
"$levain" run --json > "$work/output" 2>&1 || code=$?
[ "$code" -eq 2 ] && grep -q "usage" "$work/output" || fail "'run' has no JSON"

# from another directory of the module, the paths begin there
(cd src && "$levain" query exceptions Can.use --json) > "$work/output" 2>&1 || fail "it has an answer"
grep -q '"file": "../src/EmptyException.lev"' "$work/output" || fail "the path should begin here"

# nothing is checked again as long as nothing changes, so no solver is needed
"$levain" query show Can > "$work/output" 2>&1 || fail "it should have an answer"
export LEVAIN_Z3="$work/missing"
expect exceptions Main.main <<'E2'
it throws no exceptions
E2
echo >> src/Main.lev
refuse 2 "proofs need the solver" exceptions Main.main
expect exceptions Main.main --no-proof <<'E2'
it throws no exceptions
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
refuse 1 "src/Can.lev:43:1: error" exceptions Can.use
grep -q "this is the answer from before" "$work/output" || fail "it should say that it is old"
grep -q "paint:EmptyException comes from 'paint:Can.take'" "$work/output" || fail "it should answer"
refuse 1 "nothing was proved" unproved
(cd src && "$levain" query show Can.take) > "$work/output" 2>&1 && fail "there is a mistake"
grep -q "^Can.lev:13: function paint:Can.take" "$work/output" || fail "the path should begin here"
chmod a-w build build/levain.db
refuse 1 "paint:EmptyException comes from 'paint:Can.take'" exceptions Can.use
chmod u+w build build/levain.db
# also if the module file is what is wrong
cp module.toml "$work/module.toml"
echo "bad = [" >> module.toml
refuse 1 "^module.toml: module paint 1.0.0" module
cp "$work/module.toml" module.toml
echo "mine" > "$work/mine"
cp build/levain.db "$work/levain.db"
cp "$work/mine" build/levain.db
refuse 1 "note: .*this is not a database of levain" exceptions Can.use
cp "$work/levain.db" build/levain.db
git -C "$work" init -q
git -C "$work" status --short --untracked-files=all paint > "$work/output"
grep -q "module.toml" "$work/output" && ! grep -q "levain.db" "$work/output" ||
    fail "the database does not belong into version control"
rm build/levain.db
refuse 1 "src/Can.lev:43:1: error" exceptions Can.use
grep -q "from before" "$work/output" && fail "there is no old answer"
cp "$work/Can.lev" src/Can.lev

# many at once, which replace the database of each other
processes=""
for i in 1 2 3 4 5 6
do
    (cd src && "$levain" query exceptions Can.use --no-proof) > "$work/output$i" 2>&1 &
    processes="$processes $!"
    "$levain" query show Color.RED --no-proof > "$work/other$i" 2>&1 &
    processes="$processes $!"
done
for process in $processes
do
    wait "$process" || fail "each should have an answer"
done
for i in 1 2 3 4 5 6
do
    [ "$(cat "$work/output$i")" = "paint:EmptyException comes from 'paint:Can.take'" ] ||
        { cat "$work/output$i"; exit 1; }
    [ "$(head -1 "$work/other$i")" = "src/Color.lev:3: value paint:Color.RED" ] ||
        { cat "$work/other$i"; exit 1; }
done

# the file of somebody else stays as it is
echo "mine" > build/levain.db
refuse 2 "this is not a database of levain" show Can
"$levain" check --no-proof > "$work/output" 2>&1 || fail "the program has no mistake"
grep -q "note: .*this is not a database of levain" "$work/output" || fail "it should say so"
[ "$(cat build/levain.db)" = "mine" ] || fail "it should not change"
rm build/levain.db
echo "mine" > build/levain.db-journal
"$levain" check --no-proof > "$work/output" 2>&1 || fail "the program has no mistake"
grep -q "levain.db-journal: this belongs to no database" "$work/output" || fail "it should say so"
[ "$(cat build/levain.db-journal)" = "mine" ] || fail "it should not change"
rm build/levain.db-journal
for name in levain.db levain.db-journal
do
    "$levain" build --no-proof -o "build/$name" > "$work/output" 2>&1 && fail "this is of the database"
    grep -q "write where to put" "$work/output" || fail "it should say so"
done
if command -v sqlite3 > "$work/output"
then
    sqlite3 build/levain.db "PRAGMA application_id = 12345"
    "$levain" check --no-proof > "$work/output" 2>&1 || fail "the program has no mistake"
    grep -q "it belongs to another program" "$work/output" || fail "it should say so"
    rm build/levain.db
    # one of another version of levain is made again
    sqlite3 build/levain.db "PRAGMA application_id = 0x4C65764E; CREATE TABLE facts_of_all (key TEXT)"
    expect exceptions Main.main --no-proof <<'E2'
it throws no exceptions
E2
fi

# what is not written as one would expect
mkdir -p "$work/odd/src"
cd "$work/odd"
cat > module.toml <<'E2'
name = "odd"
version = "1.0.0"
E2
cat > src/Kind.lev <<'E2'
enum Kind : int32
{
    ONE = 1
    TWO = 2
}
E2
cat > src/OopsException.lev <<'E2'
import system:Exception

class OopsException : Exception
{
}
E2
cat > src/Holder.lev <<'E2'
class Holder
{
    int64& value

    void add ()
    {
        this.value += 1
    }
}
E2
cat > src/Part.lev <<'E2'
class Part
{
    int64[] sizes
}
E2
printf '/// \377 is no text.\n' > src/Box.lev
cat >> src/Box.lev <<'E2'
class Box
{
    int64[] items
    int64 count
    Part part

    void inner ()
    {
        this.part.sizes[0] = 1
    }

    void addToAll ()
    { // each of them
        for (int64& item in this.items)
        {
            item += 1
        }
    }

    void hold ()
    {
        Holder holder = Holder (value: &this.count)
        holder.add ()
    }
}
E2
sed -i.old '1i\
import odd:Holder\
import odd:Part\

' src/Box.lev
rm src/Box.lev.old
cat > src/Main.lev <<'E2'
import odd:Kind
import odd:OopsException

class Main
{
    static const Kind FIRST = Kind.ONE

    static void again (const OopsException exception)
        throws only OopsException
    {
        throw OopsException ("again")
    }

    static void look (const Kind kind)
    {
        switch (kind)
        {
            case Main.FIRST:
                print (1)
        }
    }

    static const int32 main (const String[] arguments)
    {
        print (Kind.fromNumber (1) == null)
        return 0
    }
}
E2
expect switches Kind --no-proof <<'E2'
src/Main.lev:16: odd:Main.look
    ONE goes to line 18
    TWO has no case, so nothing happens
E2
expect callers Box.items --no-proof <<'E2'
src/Box.lev:18: odd:Box.addToAll changes odd:Box.items
E2
expect callers Box.count --no-proof <<'E2'
src/Box.lev:26: odd:Box.hold changes odd:Box.count
E2
expect callers Box.part --no-proof <<'E2'
src/Box.lev:13: odd:Box.inner changes odd:Box.part
E2
expect callers OopsException --no-proof <<'E2'
src/Main.lev:8: odd:Main.again names odd:OopsException
src/Main.lev:9: odd:Main.again names odd:OopsException
src/Main.lev:11: odd:Main.again throws odd:OopsException
E2
expect callers Kind --no-proof <<'E2'
src/Main.lev:6: odd:Main.FIRST names odd:Kind
src/Main.lev:6: odd:Main.FIRST reads odd:Kind.ONE
src/Main.lev:14: odd:Main.look names odd:Kind
src/Main.lev:25: odd:Main.main names odd:Kind
E2
expect impact Box --no-proof <<'E2'
src/Box.lev:11: function odd:Box.inner uses it
src/Box.lev:16: function odd:Box.addToAll uses it
src/Box.lev:24: function odd:Box.hold uses it
E2
"$levain" query show Box.addToAll --no-proof > "$work/output" 2>&1 || fail "it should have an answer"
grep -q "for" "$work/output" && fail "this is the body"
"$levain" query show Box --json --no-proof > "$work/output" 2>&1 || fail "it should have an answer"
grep -q '"comment": "\\ufffd is no text."' "$work/output" || fail "this would be no JSON"
cd "$work/paint"

# what inherits, and what is replaced
expect inherits --no-proof <<'E2'
src/EmptyException.lev:5: paint:EmptyException inherits from system:Exception
E2
mkdir -p "$work/shapes/src"
cd "$work/shapes"
cat > module.toml <<'E2'
name = "shapes"
version = "1.0.0"
source = ["src"]
E2
cat > src/Shape.lev <<'E2'
class Shape
{
    const int64 width

    virtual const int64 getArea () const = 0
        throws only BrokenException
        ensures result >= 0

    virtual void draw () const
    {
        print (this.width)
    }
}
E2
cat > src/BrokenException.lev <<'E2'
import system:Exception

class BrokenException : Exception
{
    const int64 code
}
E2
cat > src/Square.lev <<'E2'
import shapes:Shape

class Square : Shape
{
    override const int64 getArea () const
    {
        return this.width
    }
}
E2
cat > src/Main.lev <<'E2'
import shapes:Shape
import shapes:Square

class Main
{
    static void show (const Shape shape)
    {
        shape.draw ()
    }

    static const int32 main (const String[] arguments)
    {
        Main.show (Square (width: 1))
        return 0
    }
}
E2
sed '1i\
import shapes:BrokenException\

' src/Shape.lev > src/Shape.new
mv src/Shape.new src/Shape.lev
expect inherits --no-proof <<'E2'
src/BrokenException.lev:3: shapes:BrokenException inherits from system:Exception
src/Square.lev:3: shapes:Square inherits from shapes:Shape
E2
expect callers Shape.getArea --no-proof <<'E2'
src/Square.lev:5: shapes:Square.getArea replaces shapes:Shape.getArea
E2
expect show Shape.getArea --no-proof <<'E2'
src/Shape.lev:7: function shapes:Shape.getArea
    virtual const int64 getArea () const = 0
        throws only BrokenException
        ensures result >= 0
      - has no body, so other classes have to write it
      - changes nothing
      - can throw shapes:BrokenException, after changing nothing
      - allocates memory
      - depends on more than its arguments
      - may run forever
      - can wait, since it does not say 'never waits'
E2
expect exceptions Main.show --no-proof <<'E2'
shapes:BrokenException comes from 'shapes:Shape.draw'
E2
refuse 2 "usage" inherits Shape

# what a public class inherits from one that is not public belongs to it
cat > src/Hidden.lev <<'E2'
/// Others do not see this one.
class Hidden
{
    public virtual const int64 get () const
        never throws
    {
        return 1
    }

    public virtual const int64 other () const
        never throws
    {
        return 2
    }
}
E2
cat > src/Shown.lev <<'E2'
import shapes:Hidden

public class Shown : Hidden
{
    public override const int64 other () const
    {
        return 3
    }
}
E2
"$levain" query module shapes --no-proof > "$work/output" 2>&1 || fail "it should have an answer"
[ "$(grep -c "function shapes:Shown.get" "$work/output")" -eq 1 ] || fail "'get' is missing"
[ "$(grep -c "function shapes:Shown.other" "$work/output")" -eq 1 ] || fail "'other' is there once"
grep -q ": *Hidden" "$work/output" && fail "nobody can use 'Hidden'"
cd "$work/paint"

# a template is there as it is written, and with each of its types
mkdir -p "$work/lists/src"
cd "$work/lists"
printf 'name = "lists"\nversion = "1.0.0"\n' > module.toml
cat > src/Box.lev <<'E2'
/// Has one thing.
template <T>
public class Box
{
    public const T value

    public const bool isIt (const T value) const
    {
        return this.value == value
    }
}
E2
cat > src/Main.lev <<'E2'
import lists:Box

class Main
{
    static const int32 main (const String[] arguments)
    {
        print (Box<int64> (value: 1).isIt (2))
        print (Box<String> (value: "a").isIt ("b"))
        return 0
    }
}
E2
expect module lists --no-proof <<'E2'
module.toml: module lists 1.0.0
src/Box.lev:3: template class lists:Box
    /// Has one thing.
    template <T>
    public class Box
src/Box.lev:5: field lists:Box.value
    public const T value
src/Box.lev:7: function lists:Box.isIt
    public const bool isIt (const T value) const
E2
expect callers Box.isIt --no-proof <<'E2'
src/Main.lev:7: lists:Main.main calls lists:Box<int64>.isIt
src/Main.lev:8: lists:Main.main calls lists:Box<String>.isIt
E2
expect callers 'Box<String>.isIt' --no-proof <<'E2'
src/Main.lev:8: lists:Main.main calls lists:Box<String>.isIt
E2
expect show 'Box<String>.isIt' --no-proof <<'E2'
src/Box.lev:7: function lists:Box<String>.isIt
    public const bool isIt (const T value) const
      - changes nothing
      - is known in its module to be: return this.value == value
E2
expect impact Box --no-proof <<'E2'
src/Box.lev:7: function lists:Box<String>.isIt uses it
src/Box.lev:7: function lists:Box<int64>.isIt uses it
src/Main.lev:5: function lists:Main.main uses it
E2
cd "$work/paint"

# who has an interface, and what it asks for
cat > src/Sized.lev <<'E2'
/// Takes some space.
interface Sized
{
    const int64 getSize () const
        never throws
}
E2
cat > src/Box.lev <<'E2'
import paint:Sized

@implements (Sized)
class Box
{
    const int64 size

    @overrides
    const int64 getSize () const
    {
        return this.size
    }
}
E2
cat > src/Limited.lev <<'E2'
import paint:Sized

/// Has the function of another one too.
interface Limited : Sized
{
    const int64 getLimit () const
        ensures result >= this.getSize ()
        never throws
}
E2
cat > src/Crate.lev <<'E2'
import paint:Limited

@implements (Limited)
class Crate
{
    @overrides
    const int64 getSize () const
    {
        return 1
    }

    @overrides
    const int64 getLimit () const
    {
        return 2
    }
}
E2
expect show Limited <<'E2'
src/Limited.lev:4: interface paint:Limited
    /// Has the function of another one too.
    interface Limited : Sized
      - can be '@shared'
src/Limited.lev:6: function paint:Limited.getLimit
    const int64 getLimit () const
        ensures result >= this.getSize ()
        never throws
src/Sized.lev:4: function paint:Limited.getSize
    const int64 getSize () const
        never throws
E2
expect callers Crate.getSize <<'E2'
src/Crate.lev:3: paint:Crate.getLimit calls paint:Crate.getSize
E2
expect callers Sized <<'E2'
src/Box.lev:4: paint:Box implements paint:Sized
src/Limited.lev:4: paint:Limited implements paint:Sized
E2
expect show Sized.getSize <<'E2'
src/Sized.lev:4: function paint:Sized.getSize
    const int64 getSize () const
        never throws
      - has no body, so each class with this interface has to have it
E2
cat > src/Barrel.lev <<'E2'
import paint:Sized

/// Can be used where only the interface is known.
class Barrel : Sized
{
    @overrides
    const int64 getSize () const
    {
        return 3
    }

    static const int64 measure (const Sized sized)
        never throws
    {
        return sized.getSize ()
    }
}
E2
expect show Barrel.getSize <<'E2'
src/Barrel.lev:7: function paint:Barrel.getSize
    @overrides
    const int64 getSize () const
      - is also called through paint:Sized.getSize
      - changes nothing
      - is known in its module to be: return 3
E2
expect callers Barrel.getSize <<'E2'
nothing names it, but whoever calls 'paint:Sized.getSize' can get here
E2
expect impact Barrel.getSize <<'E2'
nothing names it, but whoever calls 'paint:Sized.getSize' can get here
E2
expect callers Sized.getSize <<'E2'
src/Barrel.lev:7: paint:Barrel.getSize implements paint:Sized.getSize
src/Barrel.lev:15: paint:Barrel.measure calls paint:Sized.getSize
E2
expect callers Sized <<'E2'
src/Barrel.lev:4: paint:Barrel implements paint:Sized
src/Barrel.lev:7: paint:Barrel.getSize implements paint:Sized.getSize
src/Barrel.lev:12: paint:Barrel.measure names paint:Sized
src/Barrel.lev:15: paint:Barrel.measure calls paint:Sized.getSize
src/Box.lev:4: paint:Box implements paint:Sized
src/Limited.lev:4: paint:Limited implements paint:Sized
E2
# others never see an interface that is not public, nor a base class, but what that one has
mkdir -p "$work/parents/src"
cd "$work/parents"
printf 'name = "parents"\nversion = "1.0.0"\n' > module.toml
printf 'public interface Open\n{\n    const int64 getSize () const\n        never throws\n}\n' > src/Open.lev
printf 'interface Closed\n{\n    const int64 getSize () const\n        never throws\n}\n' > src/Closed.lev
printf 'interface Last\n{\n}\n' > src/Last.lev
cat > src/Base.lev <<'E2'
import parents:Closed
import parents:Open

class Base : Closed, Open
{
    @overrides
    public virtual const int64 getSize () const
        never throws
    {
        return 1
    }
}
E2
cat > src/Heir.lev <<'E2'
import parents:Base
import parents:Last

public class Heir : Base, Last
{
    public override const int64 getSize () const
    {
        return 2
    }
}
E2
expect module parents --no-proof <<'E2'
module.toml: module parents 1.0.0
src/Heir.lev:4: class parents:Heir
    public class Heir : Open
src/Heir.lev:6: function parents:Heir.getSize
    public override const int64 getSize () const
      - can be replaced by other classes
      - changes nothing
      - allocates memory
      - depends on more than its arguments
      - may run forever
      - can wait, since it does not say 'never waits'
src/Open.lev:1: interface parents:Open
    public interface Open
      - can be '@shared'
src/Open.lev:3: function parents:Open.getSize
    const int64 getSize () const
        never throws
      - has no body, so each class with this interface has to have it
      - changes nothing
      - allocates memory
      - depends on more than its arguments
      - may run forever
      - can wait, since it does not say 'never waits'
E2
cd "$work/paint"

# it works without a place for the database
rm -rf build
chmod a-w .
expect exceptions Can.use --no-proof <<'E2'
paint:EmptyException comes from 'paint:Can.take'
E2
"$levain" check --no-proof > "$work/output" 2>&1 || fail "the program has no mistake"
chmod u+w .
[ "$(id -u)" -ne 0 ] && [ -e build ] && fail "nothing should be there"

# the invariants of a class, which can speak of what is not public
mkdir -p "$work/kept/src"
cd "$work/kept"
cat > module.toml <<'E2'
name = "kept"
version = "1.0.0"
source = ["src"]
E2
cat > src/Range.lev <<'E2'
public class Range
{
    int64 low
    int64 high

    /// It is never empty.
    invariant this.low < this.high

    /// There are no days before the first.
    invariant this.low >= 0

    public void set (const int64 low)
        requires low >= 0 and low < 100
    {
        this.low = low
        this.high = low + 1
    }
}
E2
expect show Range.invariant --no-proof <<'E2'
src/Range.lev:7: invariant kept:Range.invariant
    /// It is never empty.
    invariant this.low < this.high
    /// There are no days before the first.
    invariant this.low >= 0
      - changes nothing
E2
expect callers Range.high --no-proof <<'E2'
src/Range.lev:7: kept:Range.invariant reads kept:Range.high
src/Range.lev:16: kept:Range.set changes kept:Range.high
E2
# what the compiler writes for a class that only contains objects to release
cat > src/Door.lev <<'E2'
import system:Releasable

class Door : Releasable
{
    bool closed

    @overrides
    const bool isReleased () const
    {
        return this.closed
    }

    @overrides
    void release ()
    {
        this.closed = true
    }
}
E2
cat > src/House.lev <<'E2'
import kept:Door
import system:Releasable

class House : Releasable
{
    const Door door
}
E2
expect show House.isReleased --no-proof <<'E2'
src/House.lev:4: function kept:House.isReleased
    const bool isReleased () const // written by the compiler
      - is also called through system:Releasable.isReleased
      - changes nothing
E2
exit 0
