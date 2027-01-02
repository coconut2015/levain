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

#include "node.hpp"

#include <cookmem.h>
#include <deque>
#include <string>
#include <type_traits>
#include <vector>

namespace levain
{
    static_assert (std::is_trivially_destructible<Node>::value,
                   "a tree releases its nodes without calling destructors");

    /** The source text of a file and its syntax tree, which points into the text. */
    class SyntaxTree
    {
    public:
        /**
         * @param   path
         *          the file, for messages
         * @param   name
         *          its full name, such as bank:transfer/Limits, or nothing if it is in no module
         */
        SyntaxTree (std::string source, std::string path, std::string name = "")
            : m_source (std::move (source))
            , m_path (std::move (path))
            , m_name (std::move (name))
        {
            // every statement ends with a new line, also the last one
            if (m_source.empty () || m_source.back () != '\n')
            {
                m_source += '\n';
            }
        }

        SyntaxTree (const SyntaxTree&) = delete;
        SyntaxTree& operator= (const SyntaxTree&) = delete;

        std::string_view
        getSource () const
        {
            return m_source;
        }

        /** Where a line starts in the source. Lines count from 1. */
        std::size_t
        getLineStart (int line) const
        {
            if (m_lineStarts.empty ())
            {
                m_lineStarts.push_back (0);
                for (std::size_t i = 0; i < m_source.size (); ++i)
                {
                    if (m_source[i] == '\n')
                    {
                        m_lineStarts.push_back (i + 1);
                    }
                }
            }
            return m_lineStarts[std::size_t (line) - 1];
        }

        const std::string&
        getPath () const
        {
            return m_path;
        }

        const std::string&
        getName () const
        {
            return m_name;
        }

        /** The module that it is in, or nothing. */
        std::string
        getModule () const
        {
            return m_name.substr (0, m_name.find (':'));
        }

        /** Whether it is below a test directory. Other files cannot use it. */
        bool
        isTest () const
        {
            return m_isTest;
        }

        void
        setTest (bool isTest)
        {
            m_isTest = isTest;
        }

        const Node*
        getRoot () const
        {
            return m_root;
        }

        void
        setRoot (Node* root)
        {
            m_root = root;
        }

        Node*
        create (NodeKind kind, Lexeme lexeme)
        {
            Node* node = m_context.create<Node> (Node{kind, lexeme});
            node->tree = this;
            return node;
        }

        /** Keeps a name that is not in the source for as long as the nodes. */
        std::string_view
        keepName (std::string name)
        {
            return m_names.emplace_back (std::move (name));
        }

    private:
        std::string m_source;
        std::string m_path;
        std::string m_name;
        bool m_isTest = false;
        mutable std::vector<std::size_t> m_lineStarts; // found when somebody asks
        cookmem::CachedMemContext<> m_context;
        Node* m_root = nullptr;
        std::deque<std::string> m_names;
    };
}
