# Sphinx configuration for the Levain documentation, set up like that of CookCC.
#
# Build from the repository root with
#   sphinx-build -W --keep-going -b html docs_src build/docs
#
# Copyright (c) 2026, Heng Yuan
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

import pathlib
import re

from pygments.lexer import RegexLexer, words
from pygments.token import Comment, Keyword, Name, Number, Operator, Punctuation, String, Text

project = 'Levain'
copyright = '2026, Heng Yuan'
author = 'Heng Yuan'

# the version in CMakeLists.txt
_cmake = pathlib.Path(__file__).parent.parent / 'CMakeLists.txt'
version = re.search(r'project \(levain VERSION ([0-9.]+)',
                    _cmake.read_text(encoding='utf-8')).group(1)
release = version

extensions = ['sphinx.ext.extlinks', 'sphinx.ext.githubpages']
source_suffix = {'.rst': 'restructuredtext'}
root_doc = 'index'
language = 'en'
exclude_patterns = ['_build', 'Thumbs.db', '.DS_Store']
highlight_language = 'levain'

extlinks = {
    'source': ('https://github.com/coconut2015/levain/blob/main/%s', None),
}

html_theme = 'sphinx_rtd_theme'
html_title = 'Levain %s documentation' % release
html_static_path = ['_static']
html_css_files = ['theme_overrides.css']
html_theme_options = {
    'navigation_depth': 3,
    'collapse_navigation': False,
}
html_context = {
    'display_github': True,
    'github_user': 'coconut2015',
    'github_repo': 'levain',
    'github_version': 'main',
    'conf_py_path': '/docs_src/',
}
html_show_sourcelink = False
html_copy_source = False


class LevainLexer(RegexLexer):
    """Colors for Levain."""

    name = 'Levain'
    aliases = ['levain']

    tokens = {
        'root': [
            (r'\s+', Text),
            (r'///.*', String.Doc),
            (r'//.*', Comment.Single),
            (r'@\w+', Name.Decorator),
            (r'"(\\.|[^"\\\n])*"', String),
            (words(('requires', 'ensures', 'invariant', 'fails', 'only', 'never', 'forall',
                    'exists'), suffix=r'\b'), Keyword.Declaration),
            (words(('class', 'public', 'static', 'const', 'this', 'return', 'break', 'continue',
                    'if', 'else', 'for', 'while', 'in', 'try', 'catch', 'finally', 'fail', 'and',
                    'or', 'not', 'enum', 'switch', 'case', 'default'), suffix=r'\b'), Keyword),
            (words(('true', 'false', 'null'), suffix=r'\b'), Keyword.Constant),
            (words(('void', 'bool', 'String', 'int8', 'int16', 'int32', 'int64', 'uint8',
                    'uint16', 'uint32', 'uint64', 'float16', 'bfloat16', 'float32', 'float64'), suffix=r'\b'), Keyword.Type),
            (r'\d+(KB|MB|GB)\b', Number),
            (r'0x[0-9a-fA-F_]+|\d[\d_]*(\.\d[\d_]*)?', Number),
            (r'\w+', Name),
            (r'[-+*/%=<>!&|^~]+', Operator),
            (r'[\[\](){}:;,.?]', Punctuation),
        ],
    }


def setup(app):
    app.add_lexer('levain', LevainLexer)
