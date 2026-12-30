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
#include "node.hpp"

namespace levain
{
    std::string_view
    getKindName (NodeKind kind)
    {
        static constexpr std::string_view NAMES[] = {
#define LEVAIN_KIND(name) #name,
            LEVAIN_NODE_KINDS (LEVAIN_KIND)
#undef LEVAIN_KIND
        };
        return NAMES[static_cast<int> (kind)];
    }

    void
    print (std::ostream& out, const Node* node, int depth)
    {
        for (int i = 0; i < depth; ++i)
        {
            out << "  ";
        }
        out << getKindName (node->kind);
        if (!node->lexeme.text.empty ())
        {
            out << ' ' << node->lexeme.text;
        }
        if (node->isMarked)
        {
            out << " (&)";
        }
        out << (node->isPublic ? " public" : "") << (node->isStatic ? " static" : "")
            << (node->isOverride  ? " override"
                : node->isVirtual ? " virtual"
                                  : "")
            << (node->isConst ? " const" : "") << (!node->isAbstract                 ? ""
                                                : node->kind == NodeKind::Class ? " interface"
                                                                                : " = 0")
            << '\n';
        if (node->declaredType != nullptr)
        {
            print (out, node->declaredType, depth + 1);
        }
        for (const Node* child = node->firstChild; child != nullptr; child = child->next)
        {
            print (out, child, depth + 1);
        }
    }

    bool
    isBitOperator (std::string_view op)
    {
        return op == "&" || op == "|" || op == "^" || op == "<<" || op == ">>";
    }

    std::string_view
    getOperator (const Node* assignment)
    {
        std::string_view text = assignment->lexeme.text;
        return text.substr (0, text.size () - 1);
    }
}
