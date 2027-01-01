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
#include "facts.hpp"

namespace levain
{
    namespace
    {
        bool
        isText (const Type* type)
        {
            return isPlain (type) && holdsPointers (type);
        }

        /** Goes through one function. */
        class BorrowFinder
        {
        public:
            void
            find (const Symbol* function)
            {
                Node* contracts = function->node->firstChild->next->next->next;
                visit (contracts->next);
            }

        private:
            std::map<const Symbol*, const Node*> m_values; // of each variable
            std::set<const Symbol*> m_elements;            // of loops which cannot change them

            void
            visit (Node* node)
            {
                for (Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (child->kind == NodeKind::Let)
                    {
                        m_values[child->symbol] = child->lastChild;
                        // the start of a loop comes before parts that are repeated
                        if (isText (child->symbol->type) && node->kind != NodeKind::Count &&
                            !child->symbol->isElement)
                        {
                            visitText (child);
                        }
                    }
                    else if (child->kind == NodeKind::For)
                    {
                        m_values[child->symbol] = child->firstChild->next;
                        if (!child->symbol->isMutable)
                        {
                            m_elements.insert (child->symbol);
                        }
                    }
                    visit (child);
                }
            }

            void
            visitText (Node* let)
            {
                Symbol* symbol = let->symbol;
                Node* last = nullptr; // the statement that uses it last
                for (Node* statement = let->next; statement != nullptr; statement = statement->next)
                {
                    if (countUses (statement, symbol) != 0)
                    {
                        last = statement;
                    }
                }
                symbol->isBorrowed = !symbol->isMutable && last != nullptr &&
                                     !isGivenToTask (let, nullptr, symbol) && canBorrow (let, last);
                if (symbol->isBorrowed)
                {
                    return;
                }
                if (last == nullptr || countUses (last, symbol) != 1)
                {
                    return;
                }
                bool isSimple = last->kind == NodeKind::Let || last->kind == NodeKind::Assign ||
                                last->kind == NodeKind::CallStatement ||
                                last->kind == NodeKind::Return;
                // a task that has started can still read it, unless it gets the text itself
                symbol->isHandedOver =
                    isSimple && !isGivenToTask (let, last, symbol) && handOver (last, symbol);
            }

            /** A task uses what it was given for longer than its line. Looks at all before 'end'.
             */
            static bool
            isGivenToTask (const Node* let, const Node* end, const Symbol* symbol)
            {
                for (const Node* statement = let->next; statement != end;
                     statement = statement->next)
                {
                    if (hasStart (statement, symbol))
                    {
                        return true;
                    }
                }
                return false;
            }

            static bool
            hasStart (const Node* node, const Symbol* symbol)
            {
                if (node->kind == NodeKind::Start && countUses (node, symbol) != 0)
                {
                    return true;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (hasStart (child, symbol))
                    {
                        return true;
                    }
                }
                return false;
            }

            ////////////////////////////////////////////////////////////////////
            // Borrowing
            ////////////////////////////////////////////////////////////////////

            /** Whether whoever has the text keeps it up to the end of the last statement that uses
             * it. */
            bool
            canBorrow (const Node* let, const Node* last) const
            {
                const Node* value = let->lastChild;
                if (isHandedOut (value) || value->type != let->symbol->type)
                {
                    return false;
                }
                const Node* root = getRoot (value);
                if (root == value && !root->symbol->isParameter &&
                    m_elements.count (root->symbol) == 0)
                {
                    return false; // the other name can hand over its text
                }
                while (root != nullptr)
                {
                    const Symbol* owner = root->symbol;
                    if (owner->kind != SymbolKind::Variable || holdsReferences (owner->type) ||
                        canChange (let->next, last, owner))
                    {
                        return false;
                    }
                    // a name for a part of something else, which can change after its last use
                    auto found = m_values.find (owner);
                    root = owner->isParameter || found == m_values.end () ? nullptr
                                                                          : getRoot (found->second);
                }
                return getRoot (value) != nullptr;
            }

            /** Whether a variable, or a part of it, can change from the first to the last
             * statement. */
            static bool
            canChange (const Node* first, const Node* last, const Symbol* symbol)
            {
                for (const Node* statement = first; statement != last->next;
                     statement = statement->next)
                {
                    Changes changes;
                    collectChanges (statement, changes);
                    if (changes.count (symbol) != 0 || canChangeLater (statement, symbol))
                    {
                        return true;
                    }
                }
                return false;
            }

            /** Whether something is made that can change the variable without its name. */
            static bool
            canChangeLater (const Node* node, const Symbol* symbol)
            {
                bool isOther = (node->kind == NodeKind::For && node->symbol->isMutable) ||
                               node->isMarked ||
                               (node->type != nullptr && holdsMutableReferences (node->type));
                if (isOther && countUses (node, symbol) != 0)
                {
                    return true;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (canChangeLater (child, symbol))
                    {
                        return true;
                    }
                }
                return false;
            }

            ////////////////////////////////////////////////////////////////////
            // Handing over
            ////////////////////////////////////////////////////////////////////

            static int
            countUses (const Node* node, const Symbol* symbol)
            {
                int count = node->kind == NodeKind::Name && node->symbol == symbol;
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    count += countUses (child, symbol);
                }
                return count;
            }

            /** Marks the only use of a variable if somebody keeps the text there. */
            static bool
            handOver (Node* node, const Symbol* symbol)
            {
                if (node->kind == NodeKind::ForAll || node->kind == NodeKind::Exists)
                {
                    return false; // it runs again for each element
                }
                int index = 0;
                for (Node* child = node->firstChild; child != nullptr; child = child->next, ++index)
                {
                    Node* value = child->kind == NodeKind::Argument ? child->firstChild : child;
                    if (value->kind != NodeKind::Name || value->symbol != symbol)
                    {
                        if (handOver (child, symbol))
                        {
                            return true;
                        }
                        continue;
                    }
                    bool isKept =
                        ((node->kind == NodeKind::Let || node->kind == NodeKind::Assign) &&
                         child == node->lastChild) ||
                        node->kind == NodeKind::Array ||
                        (node->kind == NodeKind::Call && index > 0 &&
                         (node->symbol->kind == SymbolKind::Class ||
                          (node->symbol->kind == SymbolKind::Builtin &&
                           (node->symbol->name == "append" || node->symbol->name == "insert") &&
                           child == node->lastChild)));
                    value->isLastUse = isKept;
                    // C++ moves what is returned by itself, or makes it in place
                    return isKept || node->kind == NodeKind::Return;
                }
                return false;
            }
        };
    }

    void
    findBorrows (Program& program)
    {
        for (const Symbol* function : program.functions)
        {
            BorrowFinder ().find (function);
        }
    }
}
