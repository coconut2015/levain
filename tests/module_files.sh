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

ln -s src/old bank/copy
printf 'source = ["src", "copy"]\n' >> bank/module.toml
(cd bank && says "'copy' is a link" "$levain" check --no-proof)
