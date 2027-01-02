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
#include "messages.hpp"

#include <algorithm>
#include <cstdio>
#include <ostream>

namespace levain
{
    namespace
    {
        /** The values of an object, in the order in which they are added. */
        class Object
        {
        public:
            Object&
            add (const char* name, const std::string& text)
            {
                return addValue (name, quoteJson (text));
            }

            /** Adds something that is JSON already, such as a number. */
            Object&
            addValue (const char* name, const std::string& value)
            {
                m_text += (m_text.empty () ? "" : ", ") + quoteJson (name) + ": " + value;
                return *this;
            }

            std::string
            getText () const
            {
                return "{" + m_text + "}";
            }

        private:
            std::string m_text;
        };

        /** A list of objects, each on a line of its own. */
        std::string
        toList (const std::vector<std::string>& lines)
        {
            std::string result;
            for (const std::string& line : lines)
            {
                result += (result.empty () ? "\n    " : ",\n    ") + line;
            }
            return "[" + result + (lines.empty () ? "]" : "\n  ]");
        }

        Object
        toObject (const Diagnostic& diagnostic)
        {
            Object result;
            if (diagnostic.line != 0)
            {
                result.add ("file", diagnostic.path)
                    .addValue ("line", std::to_string (diagnostic.line))
                    .addValue ("column", std::to_string (diagnostic.column));
            }
            result.add ("name", diagnostic.name).add ("text", diagnostic.message);
            if (!diagnostic.example.empty ())
            {
                result.add ("example", diagnostic.example);
            }
            return result;
        }

        Object
        toObject (const Test& test, const std::string& command)
        {
            const Symbol* function = test.function;
            const bool isSkipped = !function->skipReason.empty ();
            char seconds[40];
            std::snprintf (seconds, sizeof seconds, "%.3f", test.seconds);
            Object result;
            result.add ("name", function->name)
                .add ("file", function->node->tree->getPath ())
                .addValue ("line", std::to_string (function->node->lexeme.line))
                .add ("result", isSkipped                ? "skipped"
                                : !test.failure.empty () ? "failed"
                                : test.isProved          ? "proved"
                                                         : "passed")
                .addValue ("seconds", seconds);
            if (isSkipped)
            {
                result.add ("text", function->skipReason);
            }
            else if (!test.failure.empty ())
            {
                result.add ("text", test.failure).add ("output", test.output);
                if (test.schedule)
                {
                    result.add ("repeat", command + " --schedule " +
                                              std::to_string (*test.schedule) + " --only " +
                                              function->name);
                }
            }
            return result;
        }

        std::string
        toList (const std::vector<Diagnostic>& diagnostics)
        {
            std::vector<std::string> lines;
            for (const Diagnostic& diagnostic : diagnostics)
            {
                lines.push_back (toObject (diagnostic).getText ());
            }
            return toList (lines);
        }
    }

    std::string
    quoteJson (const std::string& text)
    {
        std::string result = "\"";
        for (std::size_t i = 0; i < text.size ();)
        {
            char c = text[i];
            std::size_t length = getLength (text, i);
            if (c == '"' || c == '\\')
            {
                result += std::string ("\\") + c;
            }
            else if (c == '\n')
            {
                result += "\\n";
            }
            else if (length == 0)
            {
                result += "\\ufffd"; // no character of UTF-8
            }
            else if ((unsigned char)c < 32)
            {
                const char* digits = "0123456789abcdef";
                result += std::string ("\\u00") + digits[c >> 4] + digits[c & 15];
            }
            else
            {
                result += text.substr (i, length);
            }
            i += std::max (length, std::size_t (1));
        }
        return result + "\"";
    }

    std::string
    describe (const Diagnostic& diagnostic)
    {
        return diagnostic.message + (diagnostic.example.empty ()
                                         ? ""
                                         : "\n    it could fail with " + diagnostic.example);
    }

    void
    write (std::ostream& out, const Diagnostic& diagnostic, bool isError)
    {
        out << diagnostic.path;
        if (diagnostic.line != 0)
        {
            out << ':' << diagnostic.line << ':' << diagnostic.column;
        }
        std::string message = describe (diagnostic);
        if (isError)
        {
            message.insert (std::min (message.find ('\n'), message.size ()),
                            std::string (" [") + diagnostic.name + "]");
        }
        out << (isError ? ": error: " : ": note: ") << message << '\n';
    }

    void
    addTests (Results& results, const std::vector<Test>& tests, const std::string& command)
    {
        results.tests.emplace ();
        for (const Test& test : tests)
        {
            results.tests->push_back (toObject (test, command).getText ());
        }
    }

    void
    writeJson (std::ostream& out, const Results& results)
    {
        out << "{\n  \"errors\": " << toList (results.errors)
            << ",\n  \"notes\": " << toList (results.notes);
        if (results.unproved)
        {
            out << ",\n  \"unproved\": " << toList (*results.unproved);
        }
        if (results.proved)
        {
            out << ",\n  \"proved\": " << *results.proved << ",\n  \"checks\": " << results.checks;
        }
        if (results.tests)
        {
            out << ",\n  \"tests\": " << toList (*results.tests);
        }
        out << "\n}\n";
    }
}
