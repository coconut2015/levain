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

#include "program.hpp"
#include "system_sources.hpp"

namespace levain
{
    namespace
    {
        bool
        calls (const Node* node, bool (*isFunction) (std::string_view))
        {
            if (node->kind == NodeKind::Member && isFunction (node->lexeme.text))
            {
                return true; // it can still be a function of a class with the same name
            }
            for (const Node* child = node->firstChild; child != nullptr; child = child->next)
            {
                if (calls (child, isFunction))
                {
                    return true;
                }
            }
            return false;
        }

        /** Whether some code has a node of this kind. */
        template <class Check>
        bool
        has (const Node* node, Check check)
        {
            if (check (node))
            {
                return true;
            }
            for (const Node* child = node->firstChild; child != nullptr; child = child->next)
            {
                if (has (child, check))
                {
                    return true;
                }
            }
            return false;
        }
    }

    bool
    isSystemClass (std::string_view name)
    {
        return SYSTEM_SOURCES.count (name) != 0;
    }

    std::string_view
    getSystemSource (std::string_view name)
    {
        return SYSTEM_SOURCES.at (name);
    }

    std::vector<std::string>
    getSystemClasses (const SyntaxTree& tree)
    {
        std::vector<std::string> names;
        if (calls (tree.getRoot (), isSystemArrayFunction))
        {
            names.push_back ("Arrays");
        }
        if (calls (tree.getRoot (), isSystemTextFunction))
        {
            names.push_back ("Characters");
        }
        if (calls (tree.getRoot (), isSystemNumberFunction))
        {
            names.push_back ("Integers");
        }
        if (calls (tree.getRoot (), [] (std::string_view name) { return name == "compareTo"; }))
        {
            names.push_back ("Comparisons");
        }
        // these use classes that the file does not have to name
        if (has (tree.getRoot (),
                 [] (const Node* node) { return node->kind == NodeKind::Transaction; }))
        {
            names.push_back (TRANSACTION_NAME);
        }
        if (has (tree.getRoot (), [] (const Node* node)
                 { return node->kind == NodeKind::Tasks && node->firstChild != node->lastChild; }))
        {
            names.push_back (DURATION_NAME);
            names.push_back (TIMEOUT_ERROR_NAME);
            names.push_back (TIMEOUT_EXCEPTION_NAME);
        }
        if (has (tree.getRoot (), [] (const Node* node)
                 { return node->kind == NodeKind::Wait && isLimit (node->lastChild); }))
        {
            names.push_back (DURATION_NAME);
        }
        std::string start = std::string (SYSTEM_MODULE) + ":";
        for (const Node* node = tree.getRoot ()->firstChild;
             node != nullptr && node->kind == NodeKind::Import; node = node->next)
        {
            std::string_view name = node->lexeme.text;
            if (name.compare (0, start.size (), start) == 0 &&
                isSystemClass (name.substr (start.size ())))
            {
                names.emplace_back (name.substr (start.size ()));
            }
        }
        return names;
    }

    bool
    isSystemArrayFunction (std::string_view name)
    {
        return name == "sort" || name == "removeIf" || name == "binarySearch";
    }

    bool
    isSystemTextFunction (std::string_view name)
    {
        return name == "chars" || name == "charLength";
    }

    bool
    isSystemNumberFunction (std::string_view name)
    {
        return name == "parse" || name == "tryParse";
    }
}
