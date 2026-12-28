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
#include <string>
#include <type_traits>

namespace levain
{
    static_assert (std::is_trivially_destructible<Node>::value,
                   "a tree releases its nodes without calling destructors");

    /** The source text of a file and its syntax tree, which points into the text. */
    class SyntaxTree
    {
    public:
        explicit SyntaxTree (std::string source)
            : m_source (std::move (source))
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
            return m_context.create<Node> (Node{kind, lexeme});
        }

    private:
        std::string m_source;
        cookmem::CachedMemContext<> m_context;
        Node* m_root = nullptr;
    };
}
