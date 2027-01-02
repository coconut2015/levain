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
#include "constructors.hpp"

#include "syntax_error.hpp"

#include <map>
#include <string>
#include <vector>

namespace levain
{
    namespace
    {
        /** Rewrites the constructor of one class. */
        class Rewriter
        {
        public:
            Rewriter (SyntaxTree& tree, const Node* owner, Node* function)
                : m_tree (tree)
                , m_owner (owner)
                , m_function (function)
                , m_name (owner->lexeme.text)
            {
            }

            void
            rewrite ()
            {
                for (const Node* member = m_owner->firstChild->next; member != nullptr;
                     member = member->next)
                {
                    if (member->kind == NodeKind::Field)
                    {
                        m_fields.push_back (member);
                    }
                }
                Node* result = m_function->firstChild->next->next;
                add (result, makeClassName (m_function));
                Node* contracts = result->next;
                for (Node* contract = contracts->firstChild; contract != nullptr;
                     contract = contract->next)
                {
                    rewriteContract (contract, contract->kind == NodeKind::Ensures);
                }
                rewriteBody (contracts->next);
            }

        private:
            SyntaxTree& m_tree;
            const Node* m_owner;
            Node* m_function;
            std::string m_name;
            std::vector<const Node*> m_fields;
            std::map<std::string_view, std::string_view> m_set; // the fields with a value
            bool m_hasBase = false;

            [[noreturn]] static void
            fail (const Node* node, const char* name, const std::string& message)
            {
                throw SyntaxError (node->lexeme.line, node->lexeme.column, name, message);
            }

            Node*
            make (const Node* place, NodeKind kind, std::string_view text,
                  std::initializer_list<Node*> children = {})
            {
                Node* node = m_tree.create (kind, place->lexeme);
                node->lexeme.text = text;
                for (Node* child : children)
                {
                    add (node, child);
                }
                return node;
            }

            static void
            add (Node* node, Node* child)
            {
                (node->firstChild == nullptr ? node->firstChild : node->lastChild->next) = child;
                node->lastChild = child;
            }

            /** A copy of a type. */
            Node*
            copyType (const Node* node)
            {
                Node* result = m_tree.create (node->kind, node->lexeme);
                *result = *node;
                result->firstChild = nullptr;
                result->lastChild = nullptr;
                result->next = nullptr;
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    add (result, copyType (child));
                }
                return result;
            }

            /** The class itself. A template has its own parameters as types. */
            Node*
            makeClassName (const Node* place)
            {
                Node* name = make (place, NodeKind::TypeName, m_owner->lexeme.text);
                for (const Node* line = m_owner->firstChild->firstChild; line != nullptr;
                     line = line->next)
                {
                    if (line->kind != NodeKind::Template)
                    {
                        continue;
                    }
                    for (const Node* parameter = line->firstChild; parameter != nullptr;
                         parameter = parameter->next)
                    {
                        const bool isType = parameter->kind == NodeKind::TypeName;
                        add (name, make (place, isType ? NodeKind::TypeName : NodeKind::Name,
                                         parameter->lexeme.text));
                    }
                }
                return name;
            }

            static bool
            isThis (const Node* node)
            {
                return node->kind == NodeKind::Name && node->lexeme.text == "this";
            }

            /** The object is the result, and it is only there at the end. */
            void
            rewriteContract (Node* node, bool isAtEnd)
            {
                if (isThis (node))
                {
                    if (!isAtEnd)
                    {
                        fail (node, "wrong-constructor",
                              "the object is only there when the constructor has ended, so only "
                              "'ensures' can use 'this'");
                    }
                    node->lexeme.text = "result";
                }
                for (Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    rewriteContract (child, isAtEnd);
                }
            }

            const Node*
            findField (std::string_view name) const
            {
                for (const Node* field : m_fields)
                {
                    if (field->lexeme.text == name)
                    {
                        return field;
                    }
                }
                return nullptr;
            }

            /** The field of this class that a statement gives its value, or nothing. */
            const Node*
            findTarget (const Node* statement) const
            {
                if (statement->kind != NodeKind::Assign || statement->lexeme.text != "=" ||
                    statement->firstChild->kind != NodeKind::Member ||
                    !isThis (statement->firstChild->firstChild))
                {
                    return nullptr;
                }
                return findField (statement->firstChild->lexeme.text);
            }

            void
            rewriteBody (Node* body)
            {
                Node* statement = body->firstChild;
                body->firstChild = nullptr;
                body->lastChild = nullptr;
                if (Node* call = m_function->declaredType)
                {
                    m_hasBase = true;
                    m_function->declaredType = nullptr;
                    rewriteUse (call);
                    call->isBase = true;
                    Node* base = make (call, NodeKind::Let, BASE_NAME,
                                       {copyType (call->firstChild), call});
                    base->isAdded = true;
                    base->isPartOfNew = true;
                    add (body, base);
                }
                bool isMade = false;
                while (true)
                {
                    if (!isMade && m_set.size () == m_fields.size ())
                    {
                        makeObject (body, statement == nullptr ? m_function : statement);
                        isMade = true;
                    }
                    if (statement == nullptr)
                    {
                        break;
                    }
                    Node* next = statement->next;
                    statement->next = nullptr;
                    requireNoReturn (statement);
                    add (body, isMade ? statement : rewriteStatement (statement));
                    statement = next;
                }
                if (!isMade)
                {
                    std::string missing;
                    for (const Node* field : m_fields)
                    {
                        if (m_set.count (field->lexeme.text) == 0)
                        {
                            missing += (missing.empty () ? "'" : ", '") +
                                       std::string (field->lexeme.text) + "'";
                        }
                    }
                    fail (m_function, "wrong-constructor",
                          "the constructor gives no value to " + missing +
                              "; each field gets one, outside of any other block");
                }
                Node* end = make (m_function, NodeKind::Return, "",
                                  {make (m_function, NodeKind::Name, "this")});
                end->isAdded = true;
                add (body, end);
            }

            void
            requireNoReturn (const Node* node)
            {
                if (node->kind == NodeKind::Return)
                {
                    fail (node, "wrong-constructor",
                          "a constructor returns its object at its end, and nowhere else");
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    requireNoReturn (child);
                }
            }

            /** A statement while there is no object yet. */
            Node*
            rewriteStatement (Node* statement)
            {
                const Node* field = findTarget (statement);
                if (field == nullptr)
                {
                    rewriteUse (statement);
                    return statement;
                }
                std::string_view name = field->lexeme.text;
                if (m_set.count (name) != 0)
                {
                    fail (statement->firstChild, "wrong-constructor",
                          "'this." + std::string (name) +
                              "' has a value already, and can only change when all fields have one");
                }
                Node* value = statement->lastChild;
                rewriteUse (value);
                std::string_view variable = m_tree.keepName (std::string (name) + "_");
                m_set[name] = variable;
                Node* let = make (statement->firstChild, NodeKind::Let, variable,
                                  {copyType (field->firstChild->next)});
                add (let, value);
                let->isConst = field->isConst;
                let->isPartOfNew = true;
                return let;
            }

            /** What an expression or a statement uses of the object is the variable for it. */
            void
            rewriteUse (Node* node)
            {
                if (node->kind == NodeKind::Member && isThis (node->firstChild))
                {
                    std::string_view name = node->lexeme.text;
                    auto found = m_set.find (name);
                    if (found != m_set.end ())
                    {
                        node->kind = NodeKind::Name;
                        node->lexeme.text = found->second;
                        node->firstChild = nullptr;
                        node->lastChild = nullptr;
                        return;
                    }
                    if (findField (name) != nullptr)
                    {
                        fail (node, "wrong-constructor",
                              "'this." + std::string (name) +
                                  "' has no value here yet; each field gets one in a statement of "
                                  "its own, outside of any other block");
                    }
                    if (m_hasBase)
                    {
                        node->firstChild->lexeme.text = BASE_NAME; // a field that is inherited
                        return;
                    }
                }
                if (isThis (node))
                {
                    fail (node, "wrong-constructor",
                          "there is no object yet, since not all of its fields have a value");
                }
                if (node->kind == NodeKind::Call && node->firstChild->kind == NodeKind::Member &&
                    isThis (node->firstChild->firstChild))
                {
                    fail (node->firstChild->firstChild, "wrong-constructor",
                          "no function of the object can run before all of its fields have a value");
                }
                for (Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    rewriteUse (child);
                }
            }

            /** The variable 'this', which takes over what the others have. */
            void
            makeObject (Node* body, const Node* place)
            {
                Node* call = make (place, NodeKind::Call, "", {makeClassName (place)});
                call->isWhole = true;
                if (m_hasBase)
                {
                    // the type checker knows which fields are in it
                    add (call, make (place, NodeKind::Name, BASE_NAME));
                }
                for (const Node* field : m_fields)
                {
                    Node* value = make (place, NodeKind::Name, m_set.at (field->lexeme.text));
                    value->isMovedOut = true;
                    add (call, make (place, NodeKind::Argument, field->lexeme.text, {value}));
                }
                Node* object =
                    make (place, NodeKind::Let, "this", {makeClassName (place), call});
                object->isAdded = true;
                add (body, object);
            }
        };
    }

    void
    rewriteConstructors (SyntaxTree& tree)
    {
        for (Node* owner = const_cast<Node*> (tree.getRoot ())->firstChild; owner != nullptr;
             owner = owner->next)
        {
            if (owner->kind != NodeKind::Class)
            {
                continue;
            }
            for (Node* member = owner->firstChild->next; member != nullptr; member = member->next)
            {
                if (member->isConstructor)
                {
                    Rewriter (tree, owner, member).rewrite ();
                }
            }
        }
    }
}
