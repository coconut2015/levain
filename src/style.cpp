/*
 * Copyright (c) 2026, Heng Yuan
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
#include "style.hpp"

#include "syntax_error.hpp"

#include <algorithm>
#include <cctype>
#include <set>
#include <string>
#include <vector>

namespace levain
{
    namespace
    {
        /** Goes through the words and symbols of a file, and looks at what is between them. */
        class StyleChecker
        {
        public:
            explicit StyleChecker (std::string_view source)
                : m_source (source)
            {
            }

            void
            check ()
            {
                std::size_t begin = 0;
                while (begin < m_source.size ())
                {
                    std::size_t end = m_source.find ('\n', begin);
                    checkLine (m_source.substr (begin, end - begin));
                    begin = end + 1;
                    ++m_line;
                }
            }

        private:
            std::string_view m_source;
            int m_line = 1;
            int m_blocks = 0;   // the open braces
            int m_brackets = 0; // the open parentheses and brackets
            std::vector<bool> m_switches; // for each open brace, whether it is one of a 'switch'
            bool m_beforeSwitch = false;
            bool m_inHeader = false;
            int m_angles = 0; // the '<' after templates that are still open
            bool m_lastEndsTypes = false; // whether it is the '>' of one
            bool m_isArrayType = false; // after the '[' of a type, as in 'int64[max]'
            bool m_isAfterLock = false; // in the line after a 'lock (...)'
            bool m_isCondition = false; // whether the last word is the 'when' of one, and no name
            bool m_beforeAssembly = false;
            bool m_inAssembly = false;
            std::string_view m_last;   // the word or symbol before
            bool m_lastOpensTypes = false; // whether it is the '<' of a template
            bool m_lastIsUnary = false; // whether it belongs to the value after it
            bool m_lastIsType = false;  // whether it ends a type
            bool m_lastIsChoice = false; // whether it is the '?' or the ':' of 'a ? b : c'
            std::vector<int> m_questions{0}; // '?' without a ':' so far, in each pair of brackets
            bool m_lastEndsHeader = false; // whether it is the ')' of a forall or exists
            std::vector<bool> m_headers;   // for each open bracket, whether it is such a header

            [[noreturn]] void
            fail (std::size_t position, const char* name, const std::string& message) const
            {
                throw SyntaxError (m_line, int (position) + 1, name, message);
            }

            void
            checkLine (std::string_view line)
            {
                if (!line.empty () && line.back () == '\r')
                {
                    line.remove_suffix (1);
                }
                std::size_t first = line.find_first_not_of (' ');
                if (first == std::string_view::npos)
                {
                    return;
                }
                if (line[first] == '\t')
                {
                    fail (first, "wrong-style", "use 4 spaces and no tab");
                }
                if (m_inAssembly && line[first] != '}')
                {
                    return;
                }
                m_inAssembly = false;
                if (m_brackets == 0)
                {
                    m_last = std::string_view (); // a statement does not go on in the next line
                    m_angles = 0;
                    m_lastEndsTypes = false;
                    m_inHeader = false;
                    m_lastIsUnary = false;
                }
                bool isComment = line.substr (first, 2) == "//" && line.substr (first, 3) != "///";
                if (m_brackets == 0 && !isComment)
                {
                    std::string_view word = line.substr (first, findEnd (line, first) - first);
                    m_isCondition = m_isAfterLock && word == "when" && startsValue (line, first + 4);
                    // its 'case' lines are those of a 'switch'
                    m_beforeSwitch =
                        m_beforeSwitch || (word == "wait" && isAlone (line, first + 4));
                    m_isAfterLock = word == "synchronized";
                    checkIndentation (line, first);
                }
                if (m_blocks == 0 && line.substr (first, 7) == "import ")
                {
                    checkImport (line); // a full name has no spaces, although it has a ':'
                    return;
                }
                std::size_t end = first;
                bool isFirst = true;
                while (true)
                {
                    std::size_t begin = line.find_first_not_of (' ', end);
                    if (begin == std::string_view::npos)
                    {
                        return;
                    }
                    if (line[begin] == '\t')
                    {
                        fail (begin, "wrong-style", "use a space and no tab");
                    }
                    if (line.substr (begin, 2) == "//")
                    {
                        return;
                    }
                    std::size_t next = findEnd (line, begin);
                    std::string_view word = line.substr (begin, next - begin);
                    checkGap (word, begin, begin - end, isFirst);
                    isFirst = false;
                    end = next;
                }
            }

            /** Whether nothing but a comment follows in the line. */
            static bool
            isAlone (std::string_view line, std::size_t end)
            {
                const std::size_t next = line.find_first_not_of (' ', end);
                return next == std::string_view::npos || line.substr (next, 2) == "//";
            }

            /** Whether a condition can come next, and not the rest of a statement. */
            static bool
            startsValue (std::string_view line, std::size_t end)
            {
                const std::size_t next = line.find_first_not_of (' ', end);
                if (next == std::string_view::npos)
                {
                    return true; // the parser says what is missing
                }
                const std::string_view word = line.substr (next, findEnd (line, next) - next);
                return isLetter (word[0]) || word[0] == '"' || word[0] == '\'' || word == "(" ||
                       word == "-" || word == "~";
            }

            void
            checkImport (std::string_view line) const
            {
                std::size_t end = std::min (line.find ("//"), line.size ());
                end = line.find_last_not_of (' ', end - 1) + 1;
                std::size_t tab = line.find ('\t');
                std::size_t spaces = line.find ("  ");
                if (tab < end)
                {
                    fail (tab, "wrong-style", "use a space and no tab");
                }
                if (spaces < end)
                {
                    fail (spaces, "wrong-style", "one space between the words of an import");
                }
            }

            void
            checkIndentation (std::string_view line, std::size_t first)
            {
                static const std::set<std::string_view> CONTRACTS = {"requires", "ensures", "throws",
                                                                     "never", "invariant"};
                std::string_view word = line.substr (first, findEnd (line, first) - first);
                // what belongs to a 'case' is one step further in than the 'case' itself
                int depth = m_blocks + int (std::count (m_switches.begin (), m_switches.end (), true));
                bool isInSwitch = !m_switches.empty () && m_switches.back ();
                if (word == "}")
                {
                    depth -= isInSwitch ? 2 : 1;
                }
                else if (isInSwitch && (word == "case" || word == "default"))
                {
                    --depth;
                }
                else if (m_isCondition ||
                         line.compare (first, 13, "changes only ") == 0 || // else it is a name
                         (CONTRACTS.count (word) != 0 && !(word == "invariant" && m_blocks == 1)))
                {
                    ++depth;
                }
                if (first != std::size_t (depth) * 4)
                {
                    fail (first, "wrong-style",
                          "this line starts after " + std::to_string (first) +
                              (first == 1 ? " space" : " spaces") + ", and not after " +
                              std::to_string (depth * 4));
                }
            }

            static bool
            isLetter (char c)
            {
                return std::isalnum (static_cast<unsigned char> (c)) || c == '_';
            }

            static std::size_t
            findEnd (std::string_view line, std::size_t begin)
            {
                std::size_t end = begin + 1;
                if (line[begin] == '"' || line[begin] == '\'')
                {
                    while (end < line.size () && line[end] != line[begin])
                    {
                        end += line[end] == '\\' ? 2 : 1;
                    }
                    return end + 1;
                }
                if (isLetter (line[begin]))
                {
                    bool isNumber = std::isdigit (static_cast<unsigned char> (line[begin]));
                    while (end < line.size () &&
                           (isLetter (line[end]) || (isNumber && line[end] == '.')))
                    {
                        ++end;
                    }
                    return end;
                }
                static const std::set<std::string_view> LONG = {"++", "--", "==", "!=", "<=", ">=",
                                                                "+=", "-=", "*=", "/=", "%=", "=>",
                                                                "&=", "|=", "^=", "<<", ">>"};
                std::string_view three = line.substr (begin, 3);
                if (three == "<<=" || three == ">>=")
                {
                    return begin + 3;
                }
                return LONG.count (line.substr (begin, 2)) != 0 ? begin + 2 : end;
            }

            /** Whether a value ends with a word, so that an operator after it has two sides. */
            bool
            endsValue (std::string_view word) const
            {
                static const std::set<std::string_view> WORDS = {
                    "return",  "requires", "ensures", "invariant", "in",  "and", "or",
                    "not",     "if",       "while",   "for",       "try", "throw", "transaction",
                    "case",    "switch"};
                if (word.empty () || (word == "when" && m_isCondition))
                {
                    return false;
                }
                return (word == ")" && !m_lastEndsHeader) || word == "]" || word == "++" ||
                       word == "--" ||
                       word[0] == '"' || word[0] == '\'' || (isLetter (word[0]) && WORDS.count (word) == 0);
            }

            static bool
            isType (std::string_view word)
            {
                static const std::set<std::string_view> BASIC = {
                    "bool", "char",   "int8",   "int16",  "int32",   "int64",  "uint8",
                    "uint16", "uint32", "uint64", "float16", "bfloat16", "float32", "float64"};
                if (word.empty ())
                {
                    return false;
                }
                bool hasSmall = word.size () == 1;
                for (char c : word)
                {
                    hasSmall = hasSmall || std::islower (static_cast<unsigned char> (c));
                }
                return BASIC.count (word) != 0 ||
                       (std::isupper (static_cast<unsigned char> (word[0])) && hasSmall);
            }

            void
            checkGap (std::string_view word, std::size_t position, std::size_t spaces, bool isFirst)
            {
                static const std::set<std::string_view> BINARY = {
                    "+", "-", "*", "/", "%", "=", "==", "!=", "<", ">",
                    "<=", ">=", "+=", "-=", "*=", "/=", "%=", "=>", "&", "|", "^",
                    "<<", ">>", "&=", "|=", "^=", "<<=", ">>="};
                bool isStep = word == "++" || word == "--";
                // a type never stands before a comparison, so this is a template
                bool opensTypes = word == "<" && !isFirst &&
                                  (m_last == "template" || (m_lastIsType && isType (m_last)));
                bool closesTypes = (word == ">" && m_angles > 0) || (word == ">>" && m_angles > 1);
                bool isReference = word == "&" && !isFirst && m_lastIsType;
                // the '?' of a type that can be null belongs to it, and that of 'a ? b : c' does not
                bool isQuestion = word == "?" && (isFirst || !m_lastIsType);
                bool isChoiceEnd = word == ":" && m_questions.back () > 0;
                // what a constructor gives to its base class
                bool isBaseCall = word == ":" && m_last == ")" && m_blocks == 1 && m_brackets == 0;
                bool isChoice = isQuestion || isChoiceEnd || isBaseCall ||
                                (word == ":" &&
                                 (m_inHeader || m_angles > 0)); // also template <K : Hashable<K>>
                bool isUnary = (word == "&" && !isReference && !endsValue (m_last)) ||
                               word == "@" || word == "~" ||
                               (word == "-" && !endsValue (m_last)) ||
                               (isStep && !endsValue (m_last));
                bool isLastBinary =
                    (BINARY.count (m_last) != 0 || m_lastIsChoice) && !m_lastIsUnary &&
                    m_last != "&" && !m_lastEndsTypes;
                isLastBinary = isLastBinary || (m_last == "&" && !m_lastIsUnary && !m_lastIsType);
                std::string name (word);
                std::string last (m_last);
                if (isFirst)
                {
                    // the new line takes the place of the space
                }
                else if (last == "(" || last == "[")
                {
                    // the operator of an annotation, as in @parallel (reduce: +), needs nothing
                    require (spaces == 0, position, "no space after '" + last + "'");
                }
                else if (m_last == "template")
                {
                    require (spaces == 1, position, "one space before '" + name + "'");
                }
                else if (opensTypes || closesTypes)
                {
                    require (spaces == 0, position, "no space before '" + name + "' here");
                }
                else if (last == "<" && m_lastOpensTypes)
                {
                    require (spaces == 0, position, "no space after '<' here");
                }
                else if (isChoice)
                {
                    require (spaces == 1, position, "one space before '" + name + "' here");
                }
                else if (word == ")" || word == "]" || word == "," || word == ":" || word == ";" ||
                         word == "?" || isReference)
                {
                    require (spaces == 0, position, "no space before '" + name + "'");
                }
                else if (word == "." || last == ".")
                {
                    require (spaces == 0, position, "no space around '.'");
                }
                else if (m_lastIsUnary)
                {
                    require (spaces == 0, position, "no space after '" + last + "' here");
                }
                else if (last == "," || last == ":" || last == ";")
                {
                    require (spaces == 1, position, "one space after '" + last + "'");
                }
                else if (last == "requires" || last == "ensures" ||
                         (last == "when" && m_isCondition))
                {
                    // conditions can stand below each other
                    require (spaces == 1 || (last == "ensures" && spaces == 2), position,
                             "one space after '" + last + "'");
                }
                else if (word == "[" && last != "&" && !isLastBinary &&
                         (endsValue (m_last) || last == "?" || m_lastEndsTypes))
                {
                    require (spaces == 0, position, "no space before '['");
                }
                else if (word == "(")
                {
                    require (spaces == 1, position, "one space before '('");
                }
                else if (isStep && !isUnary)
                {
                    require (spaces == 0, position, "no space before '" + name + "' here");
                }
                else if (!isUnary && !isReference && BINARY.count (word) != 0)
                {
                    require (spaces == 1, position, "one space before '" + name + "'");
                }
                else if (isLastBinary)
                {
                    require (spaces == 1, position, "one space after '" + last + "'");
                }
                else
                {
                    require (spaces == 1, position, "one space here");
                }
                m_angles += opensTypes ? 1 : closesTypes ? -int (word.size ()) : 0;
                bool endsType = isReference || closesTypes || (word == "?" && !isQuestion) ||
                                (word == "]" ? m_last == "[" || m_isArrayType
                                             : isType (word));
                m_isArrayType = word == "[" ? m_lastIsType : m_isArrayType && word != "]";
                m_questions.back () += isQuestion ? 1 : isChoiceEnd ? -1 : 0;
                remember (word, isUnary);
                m_lastIsType = endsType;
                m_lastIsChoice = isChoice;
                m_lastOpensTypes = opensTypes;
                m_lastEndsTypes = closesTypes;
            }

            void
            require (bool isRight, std::size_t position, const std::string& style) const
            {
                if (!isRight)
                {
                    fail (position, "wrong-style", "write " + style);
                }
            }

            void
            remember (std::string_view word, bool isUnary)
            {
                bool endsHeader = false;
                if (word == "(" || word == "[")
                {
                    m_headers.push_back (word == "(" && (m_last == "forall" || m_last == "exists"));
                    m_questions.push_back (0);
                    ++m_brackets;
                }
                else if (word == ")" || word == "]")
                {
                    endsHeader = m_headers.back ();
                    m_headers.pop_back ();
                    m_questions.pop_back ();
                    --m_brackets;
                }
                else if (word == "{")
                {
                    ++m_blocks;
                    m_switches.push_back (m_beforeSwitch);
                    m_beforeSwitch = false;
                    m_inAssembly = m_beforeAssembly;
                    m_beforeAssembly = false;
                }
                else if (word == "}")
                {
                    --m_blocks;
                    if (!m_switches.empty ())
                    {
                        m_switches.pop_back ();
                    }
                }
                else if (word == "switch")
                {
                    m_beforeSwitch = true;
                }
                else if (word == "enum" || word == "class" || word == "interface")
                {
                    m_inHeader = true;
                }
                else if (word == "asm" && m_last == "@")
                {
                    m_beforeAssembly = true;
                }
                m_isCondition = m_isCondition && m_last.empty (); // only the first word
                m_last = word;
                m_lastEndsHeader = endsHeader;
                m_lastIsUnary = isUnary;
            }
        };
    }

    void
    checkStyle (std::string_view source)
    {
        StyleChecker (source).check ();
    }
}
