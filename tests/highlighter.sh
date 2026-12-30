#!/bin/sh
# Checks that the documentation has a color for each word of the language.
# usage: highlighter.sh <directory of the sources>
grammar="$1/src/grammar.hpp"
lexer="$1/docs_src/levain_lexer.py"
words=$({
    sed -n 's/.*cookcc::lex ("\([a-z]*\)", token = .*/\1/p' "$grammar"
    grep -B1 'token = BASIC' "$grammar" | grep -o '"[a-z0-9]*"' | tr -d '"'
} | sort -u)
if [ "$(echo "$words" | wc -l)" -lt 50 ]
then
    echo "too few words found in $grammar"
    exit 1
fi
missing=0
for word in $words
do
    if ! grep -q "'$word'" "$lexer"
    then
        echo "'$word' is missing in $lexer"
        missing=1
    fi
done
exit $missing
