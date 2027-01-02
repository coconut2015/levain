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
        typedef std::set<const Symbol*> Symbols;

        /**
         * Checks that the first part of a 'transaction' changes nothing from outside. The type
         * checker has found the variables, so this looks for what called functions do: with
         * singletons, and through what an object refers to.
         */
        class TransactionChecker
        {
        public:
            explicit TransactionChecker (Program& program)
                : m_program (program)
            {
            }

            void
            visit (const Node* node)
            {
                if (isTransaction (node))
                {
                    const Node* part = node->firstChild->firstChild;
                    while (part->kind == NodeKind::Try && part->isAdded)
                    {
                        part = part->firstChild->firstChild; // around it, the copies are released
                    }
                    Symbols own;
                    addDeclared (part, own);
                    check (part, own);
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    visit (child);
                }
            }

        private:
            Program& m_program;
            std::set<const Node*> m_reported;

            /** The type checker makes a 'try' of a 'transaction', which nobody wrote. */
            static bool
            isTransaction (const Node* node)
            {
                return node->kind == NodeKind::Try && node->isAdded &&
                       node->lastChild->kind == NodeKind::Catch && !isLimited (node);
            }

            static void
            addDeclared (const Node* node, Symbols& declared)
            {
                bool isDeclaring = node->kind == NodeKind::Let || node->kind == NodeKind::For ||
                                   node->kind == NodeKind::Catch;
                if (isDeclaring && node->symbol != nullptr)
                {
                    declared.insert (node->symbol);
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    addDeclared (child, declared);
                }
            }

            void
            check (const Node* node, const Symbols& own)
            {
                // room for more elements changes neither the elements nor the length, and the
                // value that is kept goes to a variable that nobody wrote
                bool isAllowed = (node->kind == NodeKind::Call && node->symbol != nullptr &&
                                  node->symbol->kind == SymbolKind::Builtin &&
                                  node->symbol->name == "reserve") ||
                                 (node->kind == NodeKind::Assign && node->isAdded);
                if (!isAllowed)
                {
                    Changes changes;
                    collectOwnChanges (node, changes);
                    for (const auto& [variable, change] : changes)
                    {
                        (void)change;
                        if (own.count (variable) == 0 && m_reported.insert (node).second)
                        {
                            report (node, variable);
                        }
                    }
                }
                const Symbol* called = getCalled (node);
                // what a 'wait' takes out after it is a part of it
                const bool takes = usesShared (node) && node->symbol->name != "memoryTake" &&
                                   node->symbol->name != "atomicGet";
                if (((called != nullptr && called->changesLocked) || changesLocked (node) ||
                     takes) &&
                    m_reported.insert (node).second)
                {
                    m_program.diagnostics.push_back (diagnose (
                        node, "wrong-transaction",
                        (called == nullptr ? "this" : "'" + called->name + "'") +
                            " can change what tasks share, such as a 'SharedContext' or a "
                            "'MessageQueue', and a 'transaction' only reads what is outside, since "
                            "nobody would undo it after a "
                            "failure"));
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    check (child, own);
                }
            }

            void
            report (const Node* node, const Symbol* variable)
            {
                const Symbol* called = getCalled (node);
                std::string what = variable->maker != nullptr
                                       ? "the singleton '" + variable->type->name + "'"
                                       : "'" + variable->name + "'";
                m_program.diagnostics.push_back (
                    diagnose (node, "wrong-transaction",
                              (called == nullptr ? "this" : "'" + called->name + "'") +
                                  " can change " + what +
                                  ", and a 'transaction' only reads what is outside, since "
                                  "nobody would undo it after a failure"));
            }
        };
    }

    void
    checkTransactions (Program& program)
    {
        TransactionChecker checker (program);
        for (const Symbol* function : program.functions)
        {
            checker.visit (function->node);
        }
    }
}
