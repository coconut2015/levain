# What is not a plain file at one place in a module: module_files.sh <levain>
set -e
levain=$1
place=$(mktemp -d)
trap 'rm -rf "$place"' EXIT
cd "$place"

mkdir -p bank/src/old bank/src/.scratch
printf 'name = "bank"\nversion = "0.3.0"\n' > bank/module.toml
printf 'class Main\n{\n}\n' > bank/src/Main.lev
printf 'class Example\n{\n}\n' > bank/src/.scratch/Example.lev

# requires that a command says something
says ()
{
    text=$1
    shift
    output=$("$@" 2>&1 || true)
    case $output in
        *"$text"*) ;;
        *) echo "expected '$text' and got: $output"; exit 1 ;;
    esac
}

# a hidden file is not a part of the module, so it stands for itself
"$levain" check --no-proof bank/src/.scratch/Example.lev
(cd bank && "$levain" check --no-proof)

# a link to a file of a module, and a link into one
ln -s bank/src/Main.lev Main.lev
says "is a part of the module 'bank'" "$levain" check --no-proof Main.lev
ln -s bank/src/old inside
(cd inside && "$levain" check --no-proof)

ln -s ../Main.lev bank/src/old/Main.lev
(cd bank && says "src/old/Main.lev:1:1: error: this is a link" "$levain" check --no-proof)
rm bank/src/old/Main.lev

mkfifo bank/src/Extra.lev
(cd bank && says "src/Extra.lev:1:1: error: this is not a file" "$levain" check --no-proof)
rm bank/src/Extra.lev

# a file next to a module, whatever is wrong with that one
mkdir broken
printf 'not valid = = =\n' > broken/module.toml
printf 'class Alone\n{\n}\n' > broken/Alone.lev
"$levain" check --no-proof broken/Alone.lev

# only some computers find a directory with other capitals
mkdir -p capitals/src
printf 'name = "bank"\nversion = "0.3.0"\nsource = ["Src"]\n' > capitals/module.toml
if [ -d capitals/Src ]
then
    (cd capitals && says "'Src' has other capitals" "$levain" check --no-proof)
else
    (cd capitals && says "there is no directory 'Src'" "$levain" check --no-proof)
fi

ln -s src/old bank/copy
printf 'source = ["src", "copy"]\n' >> bank/module.toml
(cd bank && says "'copy' is a link" "$levain" check --no-proof)

# '..' after a link starts where the link leads, and not where it is
mkdir -p links/app/src links/app/money/src links/vendor/sub links/vendor/money/src
printf 'class Main\n{\n}\n' > links/app/src/Main.lev
printf 'name = "app"\nversion = "1.0.0"\n[dependencies]\nmoney = { path = "link/../money" }\n' \
    > links/app/module.toml
printf 'name = "wrong"\nversion = "1.0.0"\n' > links/app/money/module.toml
printf 'name = "money"\nversion = "1.0.0"\n' > links/vendor/money/module.toml
printf 'public class Coin\n{\n}\n' > links/vendor/money/src/Coin.lev
ln -s ../vendor/sub links/app/link
(cd links/app && "$levain" check --no-proof)
