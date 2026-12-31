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
         * Checks that a 'transaction' can undo all that its block does: that the block only changes
         * what is in the parentheses, and closes nothing from outside. It also checks that nothing
         * is put back of which 'isClosed' speaks.
         */
        class TransactionChecker
        {
        public:
            TransactionChecker (Program& program, const Symbol* function)
                : m_program (program)
                , m_function (function)
            {
            }

            void
            check ()
            {
                visit (m_function->node->lastChild);
            }

        private:
            /** A 'transaction', or a block whose errors are caught. */
            struct Around
            {
                const Node* node;
                Symbols own; // what is declared in it
            };

            Program& m_program;
            const Symbol* m_function;
            std::vector<Around> m_around; // the innermost one is the last one
            std::set<std::tuple<const SyntaxTree*, int, int>> m_reported;

            void
            report (const Node* node, const std::string& message)
            {
                while (node->lexeme.line == 0 && node->firstChild != nullptr)
                {
                    node = node->firstChild;
                }
                std::tuple<const SyntaxTree*, int, int> place (node->tree, node->lexeme.line,
                                                               node->lexeme.column);
                if (m_reported.insert (place).second)
                {
                    m_program.diagnostics.push_back (diagnose (node, message));
                }
            }

            static std::string
            describe (const Symbol* variable, const Symbol* field)
            {
                return "'" + variable->name + (field == nullptr ? "" : "." + field->name) + "'";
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

            static bool
            isTransaction (const Around& around)
            {
                return around.node->kind == NodeKind::Transaction;
            }

            /** The place in the parentheses that has a variable, or a field of it. */
            static const Node*
            findListed (const Node* transaction, const Symbol* variable, const Symbol* field)
            {
                for (const Node* place = transaction->firstChild->firstChild; place != nullptr;
                     place = place->next)
                {
                    if (getRoot (place)->symbol == variable &&
                        (place->kind == NodeKind::Name ||
                         (field != nullptr && getFirstField (place) == field)))
                    {
                        return place;
                    }
                }
                return nullptr;
            }

            void
            visit (const Node* node)
            {
                checkOwn (node);
                if (node->kind == NodeKind::Transaction)
                {
                    Around around{node, {}};
                    addDeclared (node->lastChild, around.own);
                    m_around.push_back (around);
                    visit (node->lastChild);
                    m_around.pop_back ();
                    visit (node->firstChild);
                    requireChanges (node);
                    return;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    bool isCatching = keepsErrors (node) && child == node->firstChild;
                    if (isCatching)
                    {
                        Around around{node, {}};
                        addDeclared (child, around.own);
                        m_around.push_back (around);
                    }
                    visit (child);
                    if (isCatching)
                    {
                        m_around.pop_back ();
                    }
                }
            }

            ////////////////////////////////////////////////////////////////////
            // What a block does
            ////////////////////////////////////////////////////////////////////

            void
            checkOwn (const Node* node)
            {
                checkPutBack (node);
                if (m_around.empty ())
                {
                    return;
                }
                Changes changes;
                collectOwnChanges (node, changes);
                for (const auto& [variable, change] : changes)
                {
                    if (change.isWhole)
                    {
                        requireListed (node, variable, nullptr);
                    }
                    for (const auto& [field, extent] : change.fields)
                    {
                        (void)extent;
                        requireListed (node, variable, field);
                    }
                }
                for (const Symbol* closed : findClosed (node))
                {
                    requireOwn (node, closed, "closed");
                }
                for (const Node* name : getHandedOver (node))
                {
                    requireOwn (name, name->symbol, "handed over");
                }
            }

            void
            requireListed (const Node* node, const Symbol* variable, const Symbol* field)
            {
                // what is around a list knows nothing about the errors that are caught inside of it
                bool isCaught = false;
                for (auto around = m_around.rbegin (); around != m_around.rend (); ++around)
                {
                    if (around->own.count (variable) != 0)
                    {
                        return;
                    }
                    if (!isTransaction (*around))
                    {
                        isCaught = true;
                        continue;
                    }
                    const Symbol* called = getCalled (node);
                    std::string what = (called == nullptr ? "" : "'" + called->name + "' can change ") +
                                       describe (variable, field);
                    if (isCaught && variable->maker != nullptr)
                    {
                        report (node, what + (called == nullptr ? " cannot change here" : "") +
                                          ", but this block catches errors, so the 'transaction' "
                                          "around it would not undo half of a change");
                        return;
                    }
                    if (findListed (around->node, variable, field) == nullptr)
                    {
                        report (node, what + (called == nullptr ? " changes here, but" : ", which") +
                                          " is not in the parentheses of the 'transaction', so "
                                          "nobody would undo that");
                        return;
                    }
                    isCaught = false;
                }
            }

            /** Whether an object can refer to something that is not declared in a block. */
            static bool
            refersOutside (const Symbol* symbol, const Symbols& own)
            {
                if (own.count (symbol) == 0)
                {
                    return true;
                }
                bool isOther = symbol->source != nullptr || holdsReferences (symbol->type);
                return isOther && refersOutside (symbol->node, symbol, own);
            }

            static bool
            refersOutside (const Node* node, const Symbol* symbol, const Symbols& own)
            {
                if (node->kind == NodeKind::Block)
                {
                    return false; // of a loop
                }
                if (node->kind == NodeKind::Name && node->symbol != nullptr &&
                    node->symbol->kind == SymbolKind::Variable && node->symbol != symbol &&
                    refersOutside (node->symbol, own))
                {
                    return true;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (refersOutside (child, symbol, own))
                    {
                        return true;
                    }
                }
                return false;
            }

            void
            requireOwn (const Node* node, const Symbol* variable, const std::string& what)
            {
                for (const Around& around : m_around)
                {
                    if (isTransaction (around) && refersOutside (variable, around.own))
                    {
                        report (node, "'" + variable->name + "' comes from outside of the "
                                                             "'transaction' and is " +
                                          what + " here, which nobody could undo");
                        return;
                    }
                }
            }

            /** Checks that the block changes each place in the parentheses. */
            void
            requireChanges (const Node* transaction)
            {
                Changes changes;
                collectChanges (transaction->lastChild, changes);
                for (const Node* place = transaction->firstChild->firstChild; place != nullptr;
                     place = place->next)
                {
                    auto found = changes.find (getRoot (place)->symbol);
                    if (found == changes.end () ||
                        (place->kind == NodeKind::Member && !found->second.isWhole &&
                         found->second.fields.count (getFirstField (place)) == 0))
                    {
                        report (place, "the block never changes this, so there is nothing to undo");
                    }
                }
            }

            ////////////////////////////////////////////////////////////////////
            // What is put back
            ////////////////////////////////////////////////////////////////////

            /** Checks that nothing is put back that says whether something is closed. */
            void
            checkPutBack (const Node* node)
            {
                if (node->kind == NodeKind::Places)
                {
                    for (const Node* place = node->firstChild; place != nullptr;
                         place = place->next)
                    {
                        requireNoClosing (place, place, "");
                    }
                    return;
                }
                const Symbol* called = getCalled (node);
                if (called == nullptr || node->kind != NodeKind::Call)
                {
                    return;
                }
                const Node* argument = node->firstChild->next;
                for (const Symbol* parameter : called->parameters)
                {
                    // the code that knows an object with 'isClosed' is checked itself
                    if (called->facts.putBack.count (parameter) != 0 &&
                        !holdsCloseable (parameter->type))
                    {
                        requireNoClosing (argument, valueOf (argument), called->name);
                    }
                    argument = argument->next;
                }
            }

            void
            requireNoClosing (const Node* node, const Node* place, const std::string& called)
            {
                for (; place != nullptr && place->kind != NodeKind::Name; place = getOuter (place))
                {
                    if (place->kind != NodeKind::Member ||
                        !place->firstChild->type->is (TypeKind::Class))
                    {
                        continue;
                    }
                    const Symbol* symbol = place->firstChild->type->symbol;
                    const Symbol* field = symbol->findField (place->lexeme.text);
                    if (isCloseable (symbol->type) && isReadByClosed (symbol, field))
                    {
                        report (node, "'isClosed' of '" + symbol->name + "' can depend on '" +
                                          field->name + "', so " +
                                          (called.empty () ? "a 'transaction'"
                                                           : "the 'transaction' in '" + called + "'") +
                                          " cannot put it back");
                        return;
                    }
                }
                if (place == nullptr)
                {
                    return;
                }
                if (place->symbol->source != nullptr)
                {
                    requireNoClosing (node, place->symbol->source, called);
                }
                else if (!place->symbol->isParameter && holdsReferences (place->symbol->type))
                {
                    const Node* value = valueOf (place->symbol->node->lastChild);
                    for (const Node* child = value->firstChild; child != nullptr;
                         child = child->next)
                    {
                        requireNoClosing (node, valueOf (child), called);
                    }
                }
            }

            static bool
            isReadByClosed (const Symbol* symbol, const Symbol* field)
            {
                for (; symbol != nullptr; symbol = symbol->base)
                {
                    auto found = symbol->members.find ("isClosed");
                    if (found != symbol->members.end ())
                    {
                        // others can write another one that looks at more
                        return found->second->isVirtual ||
                               found->second->facts.closedBy.count (field) != 0;
                    }
                }
                return true;
            }
        };
    }

    void
    checkTransactions (Program& program)
    {
        for (const Symbol* function : program.functions)
        {
            TransactionChecker (program, function).check ();
        }
    }
}
