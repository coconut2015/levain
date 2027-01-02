#!/bin/sh
# What a program gets from the command line, and its exit code, with and without traces and proofs.
# usage: arguments.sh <levain>
levain=$1
directory=$(mktemp -d) || exit 1
trap 'rm -rf "$directory"' EXIT
cd "$directory" || exit 1
unset LEVAIN_TRACE

# expect <what> <text> <what it is>
expect ()
{
    [ "$2" = "$3" ] && return
    printf '%s\n--- expected\n%s\n--- got\n%s\n' "$1" "$2" "$3"
    exit 1
}

cat > show.lev <<'END'
class Main
{
    static const int32 main (const String[] arguments)
    {
        for (const String argument in arguments)
        {
            print (argument, argument.byteLength, argument.charLength ())
        }
        return int32 (arguments.length) * 100
    }
}
END

"$levain" build --no-proof -o show show.lev 2>/dev/null || exit 1
"$levain" build --release -o proved show.lev 2>/dev/null || exit 1
for program in ./show ./proved "$levain run --no-proof show.lev --"
do
    output=$($program 2>&1)
    expect "$program, nothing" "0 " "$? $output"
    output=$($program -x "a  'b'" '' -- 2>/dev/null)
    expect "$program, an exit code that is too large" "1 -x 2 2
a  'b' 6 6
 0 0
-- 2 2" "$? $output"
    output=$($program 2>&1 1 2 3 | tail -1)
    expect "$program, its message" "show.lev:3: error: the exit code of a program is a number from 0 to 255" "$output"
    output=$($program é 𝄞)
    expect "$program, UTF-8" "200 é 2 1
𝄞 4 1" "$? $output"
    # a byte alone, one without the next, and one that is too long
    output=$($program "$(printf 'a\377\303b')" "$(printf '\300\200')")
    expect "$program, no UTF-8" "200 a��b 8 4
�� 6 2" "$? $output"
done

# the same with traces, where levain starts the program in another way
output=$(LEVAIN_TRACE=errors "$levain" run --no-proof show.lev -- "it's" -o)
expect "with traces" "200 it's 4 4
-o 2 2" "$? $output"

"$levain" check show.lev -- x >/dev/null 2>&1 && expect "only run has arguments" 1 0
"$levain" -- run show.lev >/dev/null 2>&1 && expect "the command comes first" 1 0
exit 0
