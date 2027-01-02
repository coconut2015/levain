"""Colors for Levain. tests/highlighter.py checks that each word of the compiler has one."""

from pygments.lexer import RegexLexer, bygroups, include, words
from pygments.token import Comment, Keyword, Name, Number, Operator, Punctuation, String, Text

CONTRACT_WORDS = (
    'requires', 'ensures', 'invariant', 'throws', 'only', 'never', 'forall', 'exists',
)

WORDS = (
    'import', 'as', 'class', 'interface', 'public', 'static', 'virtual', 'override', 'template', 'const',
    'this', 'enum', 'switch', 'case', 'default', 'return', 'break', 'continue', 'if', 'else',
    'for', 'while', 'in', 'try', 'transaction', 'complete', 'synchronized', 'catch', 'finally', 'throw', 'and', 'or', 'not',
)

VALUES = ('true', 'false', 'null')

TYPES = (
    'void', 'bool', 'char', 'String', 'int8', 'int16', 'int32', 'int64', 'uint8', 'uint16', 'uint32',
    'uint64', 'float16', 'bfloat16', 'float32', 'float64',
)


class LevainLexer(RegexLexer):
    """Colors for Levain."""

    name = 'Levain'
    aliases = ['levain']
    filenames = ['*.lev']

    tokens = {
        'root': [
            # only in front of a condition on a line of its own, and a name everywhere else
            (r'(\n\s*)(when)(?=[ ]+(?!(and|or|in)\b|-=)[\w("\'-])', bygroups(Text, Keyword)),
            (r'\s+', Text),
            (r'///.*', String.Doc),
            (r'//.*', Comment.Single),
            (r'@[ \t]*asm\b', Name.Decorator, 'before-assembly'),
            (r'@[ \t]*\w+', Name.Decorator),
            (r'@', Punctuation),
            (r'"(\\.|[^"\\\n])*"', String),
            (r"'(\\.|[^'\\\n])*'", String.Char),
            (r'(import)([ \t]+)([\w:/]+)', bygroups(Keyword, Text, Name.Namespace)),
            (words(CONTRACT_WORDS, prefix=r'\b', suffix=r'\b'), Keyword.Declaration),
            # these are names everywhere else
            (r'\b(changes)([ \t]+)(only)\b', bygroups(Keyword.Declaration, Text, Keyword.Declaration)),
            (r'\btasks\b(?=([ \t]*(//[^\n]*)?\n)+[ \t]*\{)', Keyword),
            (r'\bwait\b(?=([ \t]*(//[^\n]*)?\n)+[ \t]*\{)', Keyword),
            (r'\b(case)([ \t]+)(within)(?=[ \t]+[\w(])', bygroups(Keyword, Text, Keyword)),
            (r'\b(tasks)([ \t]+)(within)(?=[ \t(])', bygroups(Keyword, Text, Keyword)),
            (r'\bstart\b(?=[ ]+[a-zA-Z])(?![ ]+(and|or)\b)', Keyword),
            (words(WORDS, prefix=r'\b', suffix=r'\b'), Keyword),
            (words(VALUES, prefix=r'\b', suffix=r'\b'), Keyword.Constant),
            (words(TYPES, prefix=r'\b', suffix=r'\b'), Keyword.Type),
            (r'\d+(KB|MB|GB|ms|s)\b', Number),
            (r'0x[0-9a-fA-F_]+|\d[\d_]*(\.\d[\d_]*)?', Number),
            # as in the compiler, the letters tell types and constants from other names
            (r'[A-Z][A-Z0-9_]+\b', Name.Constant),
            (r'[A-Z]\w*', Name.Class),
            (r'[a-z]\w*(?=[ \t]*\()', Name.Function),
            (r'\w+', Name),
            # one at a time, so that '++//' ends with a comment
            (r'<<=|>>=|=>|\+\+|--|<<|>>|[-+*/%=<>!&|^]=|[-+*/%=<>!&|^~]', Operator),
            (r'[\[\](){}:;,.?]', Punctuation),
        ],
        # from '@asm' to the brace on a line of its own
        'before-assembly': [
            (r'\{[ \t]*\n', Punctuation, ('#pop', 'assembly')),
            include('root'),
        ],
        'assembly': [
            (r'[ \t]*\}', Punctuation, '#pop'),
            (r'.*\n', Text),
            (r'.+', Text),
        ],
    }
