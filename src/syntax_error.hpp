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
#pragma once

#include <stdexcept>
#include <string>

namespace levain
{
    /** Source text that is not Levain. */
    class SyntaxError : public std::runtime_error
    {
    public:
        SyntaxError (int line, int column, const char* name, const std::string& message)
            : std::runtime_error (message)
            , m_line (line)
            , m_column (column)
            , m_name (name)
        {
        }

        int
        getLine () const
        {
            return m_line;
        }

        int
        getColumn () const
        {
            return m_column;
        }

        /** What kind of mistake it is, as in a Diagnostic. */
        const char*
        getName () const
        {
            return m_name;
        }

    private:
        int m_line;
        int m_column;
        const char* m_name;
    };
}
