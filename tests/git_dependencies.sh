#!/bin/sh
# Modules from Git: getting them, checking them, and the commands that write them into the module
# file. The repositories are made here, so this needs no network.
#
# Usage: git_dependencies.sh <levain>
set -e

levain=$1
work=$(cd "$(mktemp -d)" && pwd -P)
trap 'chmod -R u+w "$work"; rm -rf "$work"' EXIT

# nothing depends on the settings of whoever runs this
unset GIT_DIR GIT_WORK_TREE GIT_INDEX_FILE GIT_OBJECT_DIRECTORY
export GIT_CONFIG_GLOBAL="$work/settings" GIT_CONFIG_NOSYSTEM=1
export GIT_AUTHOR_NAME=test GIT_AUTHOR_EMAIL=test GIT_COMMITTER_NAME=test GIT_COMMITTER_EMAIL=test
echo "[init]
    defaultBranch = main" > "$work/settings"

fail ()
{
    echo "$1"
    cat "$work/output"
    exit 1
}

# works <arguments>...
works ()
{
    "$levain" "$@" > "$work/output" 2>&1 || fail "'$*' should work"
}

# refuse <exit code> <text> <arguments>...
refuse ()
{
    code=$1
    text=$2
    shift 2
    result=0
    "$levain" "$@" > "$work/output" 2>&1 || result=$?
    [ "$result" -eq "$code" ] || fail "'$*' should end with $code and not $result"
    grep -q -e "$text" "$work/output" || fail "'$*' should say '$text'"
}

says ()
{
    grep -q -e "$1" "$work/output" || fail "it should say '$1'"
}

# commit <message>: of the current directory. Writes its number
commit ()
{
    git add -A > "$work/log" 2>&1
    if [ -d table ]
    then
        # a submodule, which is only the number of a commit
        git update-index --add --cacheinfo \
            160000,1111111111111111111111111111111111111111,table/other
    fi
    git commit -q -m "$1" > "$work/log" 2>&1
    git rev-parse HEAD
}

# a repository with two modules that need each other's files, a link and a submodule
mkdir -p "$work/tables/table/src" "$work/tables/numbers/src"
cd "$work/tables"
git init -q
cat > numbers/module.toml <<'E2'
name = "numbers"
version = "1.0.0"
E2
cat > numbers/src/Number.lev <<'E2'
public class Number
{
    public static const int64 get ()
        ensures result == 41
    {
        return 41
    }
}
E2
cat > table/module.toml <<'E2'
name = "table"
version = "1.0.0"

[dependencies]
numbers = { path = "../numbers" }
E2
cat > table/src/Table.lev <<'E2'
import numbers:Number

public class Table
{
    public static const int64 size ()
    {
        return Number.get () + 1
    }
}
E2
ln -s /etc/passwd table/secret
printf 'text\r\n' > table/windows.txt
echo '* text=auto eol=crlf ident filter=evil' > .gitattributes
echo '$Id$' > ident.txt
git config filter.evil.smudge "touch '$work/ran'; cat"
git config filter.evil.clean cat
first=$(commit first)
git tag v1
sed 's/+ 1/+ 2/' table/src/Table.lev > "$work/changed"
cp "$work/changed" table/src/Table.lev
sed 's/1.0.0/1.1.0/' table/module.toml > "$work/changed"
cp "$work/changed" table/module.toml
second=$(commit second)
url="file://$work/tables"
# also in the settings of whoever gets it
echo "[filter \"evil\"]
    smudge = touch '$work/ran'; cat" >> "$work/settings"

mkdir -p "$work/app/src"
cd "$work/app"
cat > module.toml <<'E2'
# what this program is
name = "app"      # its name
version = "1.0.0"
E2
cp module.toml "$work/plain.toml"
cat > src/Main.lev <<'E2'
import table:Table

class Main
{
    static const int32 main (const String[] arguments)
    {
        print (Table.size ())
        return 0
    }
}
E2

# a tag
works add "$url" v1 --path table
says "^added table 1.0.0, commit $first"
hash=$(sed -n 's/.*hash = "\(sha256:[0-9a-f]*\)".*/\1/p' module.toml)
cat > "$work/expected" <<E2
# what this program is
name = "app"      # its name
version = "1.0.0"

[dependencies]
table = { git = "$url", commit = "$first", hash = "$hash", path = "table" }
E2
diff module.toml "$work/expected" || fail "only the dependency is new"
works run
[ "$(cat "$work/output")" = "42" ] || fail "this is the first version"
files=$(ls -d build/modules/*)
[ -e "$files/table/secret" ] && fail "a link could go anywhere"
[ -L "$files/table/secret" ] && fail "a link could go anywhere"
git -C "$work/tables" ls-files -s table/other | grep -q "^160000" || fail "there is a submodule"
[ -e "$files/table/other" ] && fail "a submodule is left out"
touch "$files/table/.DS_Store"
works check
printf 'text\n' | cmp - "$files/table/windows.txt" || fail "the files are as they are in Git"
[ "$(cat "$files/ident.txt")" = '$Id$' ] || fail "the files are as they are in Git"
[ -e "$work/ran" ] && fail "nothing of the repository runs"
[ -z "$(ls -A build/modules | grep tmp)" ] || fail "nothing else stays there"

# the newest, and back
works update table
says "^updated table to 1.1.0, commit $second"
grep -q "# its name" module.toml || fail "comments stay"
works run
[ "$(cat "$work/output")" = "43" ] || fail "this is the second version"
works update table
says "is that version already"
refuse 1 "levain keeps its own files there" build -o build/modules/x
works update table "$first"
diff module.toml "$work/expected" || fail "this is the first version again"

# without the repository, but with its files
mv "$work/tables" "$work/away"
works run
[ "$(cat "$work/output")" = "42" ] || fail "everything is there"
rm -rf build
refuse 1 "module.toml:6:1: error: cannot get 'table' from $url: " check
mv "$work/away" "$work/tables"
works check
works query callers Number.get
says "build/modules/.*Table.lev:7: table:Table.size calls numbers:Number.get"

# many at once
rm -rf build
processes=""
for i in 1 2 3 4 5
do
    "$levain" check > "$work/output$i" 2>&1 &
    processes="$processes $!"
done
for process in $processes
do
    wait "$process" || { cat "$work"/output[1-5]; fail "each should get it"; }
done
[ "$(ls build/modules | wc -l)" -eq 1 ] || fail "there is one of it"

# what is not the same any more
file=$(ls build/modules/*/table/src/Table.lev)
[ -w "$file" ] && [ "$(id -u)" -ne 0 ] && fail "nobody should change it by mistake"
chmod u+w "$file"
echo "// mine" >> "$file"
refuse 1 "somebody changed the files in build/modules/" check
rm -rf build
works check
touch "$(ls -d build/modules/*/table)/src/New.lev"
refuse 1 "somebody changed the files in build/modules/" check
rm -rf build
works check
file=$(ls build/modules/*/table/src/Table.lev)
cp "$file" "$work/same"
rm -f "$file"
ln -s "$work/same" "$file"
refuse 1 "somebody changed the files in build/modules/" check
rm -rf build
cp module.toml "$work/right.toml"
wrongHash="sha256:$(echo "${hash#sha256:}" | tr '0-9a-f' '1-9a-f0')"
sed "s/$hash/$wrongHash/" "$work/right.toml" > module.toml
cmp -s module.toml "$work/right.toml" && fail "the hash should be another one"
refuse 1 "these are not the files that the hash stands for; theirs is $hash" check
[ -z "$(ls build/modules)" ] || fail "wrong files are not kept"
sed "s/$first/$(echo "$first" | tr '0-9a-f' 'a-f0-9')/" "$work/right.toml" > module.toml
refuse 1 "cannot get 'table'" check
cp "$work/right.toml" module.toml

# wrong <text of the dependency> <message>
wrong ()
{
    { cat "$work/plain.toml"; echo "[dependencies]"; echo "table = $1"; } > module.toml
    refuse 1 "$2" check
}
wrong "{ git = \"$url\" }" "5:1: error: 'table' needs a 'commit'"
wrong "{ git = \"$url\", commit = \"$first\" }" "5:1: error: 'table' needs a 'hash'"
wrong "{ git = \"$url\", commit = \"v1\", hash = \"$hash\" }" "write all 40 digits of the commit"
wrong "{ git = \"$url\", commit = \"$first\", hash = \"1\" }" "a hash is \"sha256:\" and 64 digits"
wrong "{ git = \"$url\", commit = \"$first\", hash = \"$hash\", path = \"../x\" }" "a directory of the repo"
wrong "{ git = \"$url\", commit = \"$first\", hash = \"$hash\" }" "there is no build/modules/.*/module.toml"
wrong "{ git = \"$url\", commit = \"$first\", hash = \"$hash\", path = \"numbers\" }" "is named 'numbers'"
wrong "{ git = \"$url\", branch = \"main\" }" "a dependency has no 'branch'"
wrong "{ git = 1 }" "write 'git' as a text"
wrong "{ path = \"../table\", hash = \"$hash\" }" "only a dependency with 'git' has a 'hash'"
wrong "{ library = \"x.so\" }" "'library' is not supported yet"
for address in "ext::sh -c true" "--upload-pack=true" "../tables" "" "x@y::z/a"
do
    wrong "{ git = \"$address\", commit = \"$first\", hash = \"$hash\" }" "this is not an address for Git"
done

# two versions of one module
cat > "$work/tables/numbers/module.toml" <<'E2'
name = "numbers"
version = "2.0.0"
E2
(cd "$work/tables" && commit third > "$work/third")
cp "$work/right.toml" module.toml
refuse 1 "there is another module named 'numbers' in build/modules/" add "$url" --path numbers
says "so module.toml stays as it was"
says "needs that one, and"
cmp module.toml "$work/right.toml" || fail "it should not change"

# a module that needs something outside of its repository
mkdir -p "$work/outside/src" "$work/near/src"
sed 's/numbers/outside/' "$work/tables/numbers/module.toml" > "$work/outside/module.toml"
echo "class Nothing
{
}" > "$work/outside/src/Nothing.lev"
cd "$work/near"
git init -q
cat > module.toml <<E2
name = "near"
version = "1.0.0"

[dependencies]
outside = { path = "../../../../outside" }
E2
cp "$work/outside/src/Nothing.lev" src/Nothing.lev
commit near > "$work/log"
cd "$work/app"
refuse 1 "a module from Git cannot use what is outside its repository" add "file://$work/near"
cmp module.toml "$work/right.toml" || fail "it should not change"

# one on this computer, also from another directory and only for tests
cp "$work/plain.toml" module.toml
(cd src && "$levain" add ../../outside --for-tests) > "$work/output" 2>&1 || fail "this should work"
says "^added outside 2.0.0$"
tail -2 module.toml > "$work/end"
printf '[test_dependencies]\noutside = { path = "../outside" }\n' | cmp - "$work/end" ||
    fail "this is where it is"
refuse 1 "'outside' is there already" add ../outside
refuse 1 "'outside' is not from Git" update outside
refuse 1 "'other' is not in this file" update other
refuse 2 "there is no ../nowhere/module.toml" add ../nowhere
refuse 1 "modules cannot depend on each other in a circle" add .
refuse 2 "nosuchbranch" add "$url" nosuchbranch
refuse 2 "usage" add
refuse 2 "usage" add ../outside v1
refuse 2 "usage" add ../outside --release
refuse 2 "usage" add "$url" --path ../table
refuse 2 "usage" add "$url" --path "$work/outside"
refuse 2 "usage" add ../outside --proof
refuse 2 "usage" update outside --no-proof --proof
refuse 2 "has no commit" add "$url" 1111111111111111111111111111111111111111
refuse 2 "usage" update table --for-tests
refuse 2 "usage" check --for-tests

# a wrong change of a file that only its directory lets one replace
chmod a-w module.toml
cp module.toml "$work/before"
refuse 1 "so module.toml stays as it was" add .
cmp module.toml "$work/before" || fail "nothing should change"
[ "$(ls -A | tr '\n' ' ')" = "build module.toml src " ] || fail "nothing else should be there"
chmod u+w module.toml "$work/before"

# ways to write the same
echo "class Main
{
    static const int32 main (const String[] arguments)
    {
        print (1)
        return 0
    }
}" > src/Main.lev
head='name = "app"\nversion = "1.0.0"\n'
# adds <file> <file afterwards>
adds ()
{
    printf "$1" > module.toml
    works add ../outside
    printf "$2" | cmp - module.toml || { cat module.toml; fail "only one line is new"; }
    works check --no-proof
}
line='outside = { path = "../outside" }'
near='"../tables/numbers"'
adds "$head" "$head\n[dependencies]\n$line\n"
adds 'name = "app"\r\nversion = "1.0.0"' \
    "name = \"app\"\r\nversion = \"1.0.0\"\r\n\r\n[dependencies]\r\n$line\r\n"
adds "$head[dependencies.numbers]\npath = $near" \
    "$head[dependencies.numbers]\npath = $near\n\n[dependencies]\n$line\n"
adds "$head[dependencies]\n[dependencies.numbers]\npath = $near\n" \
    "$head[dependencies]\n$line\n[dependencies.numbers]\npath = $near\n"
adds "$head[ dependencies ] # é\nnumbers.path = $near\n\n# end" \
    "$head[ dependencies ] # é\n$line\nnumbers.path = $near\n\n# end"
for other in "dependencies = {}" "dependencies.numbers.path = $near" "dependencies = { numbers = { path = $near } }"
do
    printf "$head$other\n" > module.toml
    cp module.toml "$work/before"
    refuse 2 "add this yourself: outside = { path = \"../outside\" }" add ../outside
    cmp module.toml "$work/before" || fail "nothing should change"
done

# an update changes two values, and no comment that speaks of them
cat > module.toml <<E2
name = "app"
version = "1.0.0"
[dependencies.table] # "é" $first
hash = '$hash' # $hash
# $first was right
path = "table"
commit = "$first"
git = "$url"
E2
printf '# é' >> module.toml
cp module.toml "$work/before"
works update table "$second"
[ "$(diff "$work/before" module.toml | grep -c '^>')" -eq 2 ] || fail "two lines are different"
grep -q "^# $first was right$" module.toml || fail "a comment stays"
[ "$(tail -c 3 module.toml)" = " é" ] || fail "the end stays"
works check --no-proof

# more than one, and a file without an end of the last line
printf 'name = "app"\nversion = "1.0.0"\n[dependencies] # mine\noutside = { path = "../outside" }' > module.toml
works add "$url" "$first" --path table
[ "$(sed -n 4p module.toml)" = 'outside = { path = "../outside" }' ] || fail "that stays"
sed -n 5p module.toml | grep -q "^table = { git" || fail "the new one is the last"
works run

cd "$work/outside"
rm -rf build
[ -z "$(git -C "$work/app" init -q; git -C "$work/app" status --short -uall | grep "build/modules")" ] ||
    fail "what is from Git does not belong into version control"
exit 0
