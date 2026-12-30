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
#include "system.hpp"

#include "system_sources.hpp"

namespace levain
{
    namespace
    {
        bool
        callsArrays (const Node* node)
        {
            if (node->kind == NodeKind::Member && isSystemArrayFunction (node->lexeme.text))
            {
                return true; // it can still be a function of a class with the same name
            }
            for (const Node* child = node->firstChild; child != nullptr; child = child->next)
            {
                if (callsArrays (child))
                {
                    return true;
                }
            }
            return false;
        }
    }

    bool
    needsArrays (const SyntaxTree& tree)
    {
        return callsArrays (tree.getRoot ());
    }

    std::string_view
    getArraysSource ()
    {
        return ARRAYS_SOURCE;
    }

    bool
    isSystemArrayFunction (std::string_view name)
    {
        return name == "sort" || name == "removeIf" || name == "binarySearch";
    }
}
