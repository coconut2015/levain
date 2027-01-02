"""Checks the colors of the documentation.

Each word that the lexer of the compiler knows has to get the right kind of color, and each valid
program in the tests has to get colors with nothing left over.

usage: highlighter.py <directory of the sources>
"""

import pathlib
import re
import sys

NOT_CHECKED = 77  # how a test says that it did not run

root = pathlib.Path(sys.argv[1])
sys.dont_write_bytecode = True
sys.path.insert(0, str(root / 'docs_src'))
try:
    import pygments  # noqa: F401
except ImportError:
    try:
        # pip has a Pygments of its own
        import pip._vendor.pygments.lexer
        for module in [name for name in sys.modules if name.startswith('pip._vendor.pygments')]:
            sys.modules[module[len('pip._vendor.'):]] = sys.modules[module]
    except ImportError:
        print('Pygments is not installed')
        sys.exit(NOT_CHECKED)

from pygments.token import Error, Keyword, Name  # noqa: E402

from levain_lexer import LevainLexer  # noqa: E402

KINDS = {
    'BASIC': Keyword.Type, 'VOID': Keyword.Type, 'ASM': Name.Decorator,
    'TRUE': Keyword.Constant, 'FALSE': Keyword.Constant, 'NULL_VALUE': Keyword.Constant,
}
for contract in ('REQUIRES', 'ENSURES', 'INVARIANT', 'THROWS', 'ONLY', 'NEVER', 'FORALL', 'EXISTS'):
    KINDS[contract] = Keyword.Declaration

# words that are names everywhere else, with what has to come after them
PLACES = {'tasks': '\n{', 'wait': '\n{', 'start': ' Main.run ()'}


def find_words():
    """The words in the rules of the compiler that make a token.

    The others, such as 'let' and 'interface', are only there for a message.
    """
    grammar = (root / 'src/grammar.hpp').read_text(encoding='utf-8')
    result = {'String': Keyword.Type}  # a type like others for the lexer of the compiler
    for rule in re.findall(r'cookcc::lex \((.*?)\)\]\]', grammar, re.DOTALL):
        token = re.search(r',\s*token = (\w+)', rule)
        if token is not None:
            for word in re.findall(r'"(@?[a-z]\w*)"', rule[:token.start()].split('"/')[0] + '"'):
                result[word] = KINDS.get(token.group(1), Keyword)
    return result


mistakes = []
lexer = LevainLexer()
words = find_words()
for name in ('import', 'template', 'bool', 'float64', '@asm', 'in'):
    if name not in words:
        mistakes.append(f"'{name}' was not found in src/grammar.hpp")
for word, kind in sorted(words.items()):
    tokens = [token for token in lexer.get_tokens(word + PLACES.get(word, '')) if token[1].strip()]
    if tokens[:1 if word in PLACES else None] != [(kind, word)]:
        mistakes.append(f"'{word}' should be {kind}, and it is {tokens}")
for path in sorted((root / 'tests').rglob('*.lev')):
    if 'reject' not in path.parts:
        source = path.read_text(encoding='utf-8')
        for position, kind, text in lexer.get_tokens_unprocessed(source):
            if kind is Error:
                line = source.count('\n', 0, position) + 1
                mistakes.append(f'{path}:{line}: no color for {text!r}')
EXAMPLES = {
    '@asm (arch: "x86_64")\n{\n    add $1   ; not Levain\n}\nreturn': [Name.Decorator, Keyword],
    'i++// not': [],
    'start = tasks (start)': [],
    'changes only this': [Keyword.Declaration, Keyword.Declaration, Keyword],
    'changes = changes + 1': [],
    'tasks within limit\n{': [Keyword, Keyword],
    'case within limit:': [Keyword, Keyword],
    'case within:': [Keyword],
    'wait // one\n\n    // two\n    {': [Keyword],
    'tasks\n// one\n{': [Keyword],
    'wait\n// one\nwait = 1': [],
    'wait = 1': [],
    'within = tasks + within': [],
    'print  (x)': [],
    'synchronized (Account account in shared)\n    when account.balance > 0\n{': [Keyword, Name.Class, Keyword, Keyword],
    'synchronized (Account account in shared) // for a while\n    when (when > 0)\n{': [Keyword, Name.Class, Keyword, Keyword],
    'lock = 1\n    when = 2': [],
    'lock = 1\n    when -= 2': [],
}
for source, expected in EXAMPLES.items():
    kinds = [kind for kind, _ in lexer.get_tokens(source)]
    found = [kind for kind in kinds if kind in (Error, Name.Decorator, Keyword, Keyword.Declaration, Name.Class)]
    if found != expected:
        mistakes.append(f'{source!r} gets {kinds}')
for mistake in mistakes:
    print(mistake)
print(f'{len(words)} words')
sys.exit(1 if mistakes else 0)
