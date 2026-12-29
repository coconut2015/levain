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

#include <algorithm>

namespace levain
{
    namespace
    {
        /** A variable, or only one of its fields. */
        struct Path
        {
            const Symbol* variable;
            const Symbol* field;

            bool
            overlaps (const Path& other) const
            {
                return variable == other.variable &&
                       (field == nullptr || other.field == nullptr || field == other.field);
            }
        };

        /** What a name refers to. */
        struct Reference
        {
            Path path;
            bool canChange; // through the name, so that nobody else may even read it
        };

        typedef std::vector<Reference> References;

        /**
         * Checks that nothing changes or goes away while another name refers to it.
         *
         * It goes through a function once and gives each use of a variable a position, in the order
         * in which the code runs. A name is needed up to its last use, or up to the end of a loop
         * around that if it comes from outside the loop. Until then, nobody else may change what it
         * refers to.
         */
        class ReferenceChecker
        {
        public:
            ReferenceChecker (Program& program, const Symbol* function)
                : m_program (program)
                , m_function (function)
            {
            }

            void
            check ()
            {
                visit (m_function->node->lastChild);
                for (const Event& event : m_events)
                {
                    checkEvent (event);
                }
            }

        private:
            /** A use or a change of a variable. */
            struct Event
            {
                const Node* node;
                Path path;
                int position;
                bool isChange;
            };

            struct Loop
            {
                int begin;
                int end;
            };

            /** A variable that refers to others. */
            struct Name
            {
                const Symbol* symbol; // or nothing for what the function returns
                References references;
                int position;
                int end; // of its loop, or 0 if it is needed up to its last use
            };

            Program& m_program;
            const Symbol* m_function;
            int m_position = 0;
            std::set<std::pair<int, int>> m_reported;
            std::vector<Event> m_events;
            std::vector<Loop> m_loops;
            std::vector<Name> m_names;
            std::vector<References> m_returned;
            std::map<const Symbol*, std::vector<int>> m_uses;

            void
            report (const Node* node, const std::string& message)
            {
                while (node->lexeme.line == 0 && node->firstChild != nullptr)
                {
                    node = node->firstChild;
                }
                // one call can change several fields, and one mistake for it is enough
                std::pair<int, int> place (node->lexeme.line, node->lexeme.column);
                if (m_reported.insert (place).second)
                {
                    m_program.diagnostics.push_back (
                        Diagnostic{place.first, place.second, message});
                }
            }

            static std::string
            describe (const Path& path)
            {
                return "'" + path.variable->name +
                       (path.field == nullptr ? "" : "." + path.field->name) + "'";
            }

            ////////////////////////////////////////////////////////////////////
            // What values refer to
            ////////////////////////////////////////////////////////////////////

            References
            getReferences (const Symbol* symbol) const
            {
                for (const Name& name : m_names)
                {
                    if (name.symbol == symbol)
                    {
                        return name.references;
                    }
                }
                return {};
            }

            static void
            add (References& references, const References& more)
            {
                references.insert (references.end (), more.begin (), more.end ());
            }

            /** What a name for a place refers to: the place, and what its variable refers to. */
            References
            referTo (const Node* place, bool canChange) const
            {
                const Node* root = getRoot (place);
                if (root == nullptr)
                {
                    return {};
                }
                References references{{{root->symbol, getFirstField (place)}, canChange}};
                add (references, getReferences (root->symbol));
                return references;
            }

            /** What an object refers to with its fields. */
            References
            findReferences (const Node* value) const
            {
                value = valueOf (value);
                if (value->kind == NodeKind::TryCall)
                {
                    return findReferences (value->firstChild);
                }
                const Node* root = getRoot (value);
                if (root != nullptr)
                {
                    return getReferences (root->symbol);
                }
                if (value->kind != NodeKind::Call)
                {
                    return {};
                }
                References references;
                const Node* argument = value->firstChild->next;
                if (value->symbol->kind == SymbolKind::Builtin)
                {
                    return argument == nullptr ? references : findReferences (argument);
                }
                bool isClass = value->symbol->kind == SymbolKind::Class;
                const Facts& facts = value->symbol->facts;
                for (const Symbol* parameter :
                     isClass ? value->symbol->fields : value->symbol->parameters)
                {
                    const Node* place = valueOf (argument);
                    if (isClass && parameter->isReference)
                    {
                        add (references, referTo (place, parameter->isMutable));
                    }
                    if (!isClass && facts.resultOrigins.count (parameter) != 0)
                    {
                        add (references, getRoot (place) == nullptr
                                             ? findReferences (place)
                                             : referTo (place, parameter->isMutable));
                    }
                    argument = argument->next;
                }
                return references;
            }

            ////////////////////////////////////////////////////////////////////
            // Going through the code
            ////////////////////////////////////////////////////////////////////

            void
            visitChildren (const Node* node)
            {
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    visit (child);
                }
            }

            void
            visit (const Node* node)
            {
                switch (node->kind)
                {
                    case NodeKind::Name:
                        use (node, nullptr);
                        break;
                    case NodeKind::Member:
                        if (node->firstChild->kind == NodeKind::Name)
                        {
                            use (node->firstChild, getFirstField (node));
                            break;
                        }
                        visitChildren (node);
                        break;
                    case NodeKind::Let:
                        visit (node->lastChild);
                        addName (node);
                        break;
                    case NodeKind::Assign:
                        visit (node->lastChild);
                        visit (node->firstChild);
                        change (node->firstChild);
                        break;
                    case NodeKind::Return:
                        visitChildren (node);
                        checkReturn (node);
                        break;
                    case NodeKind::Call:
                        visitCall (node);
                        break;
                    case NodeKind::Try:
                        visitTry (node);
                        break;
                    case NodeKind::For:
                        visitFor (node);
                        break;
                    case NodeKind::Count:
                    {
                        const Node* start = node->firstChild->next;
                        visit (start);
                        visitLoop (start->next);
                        break;
                    }
                    case NodeKind::While:
                        visitLoop (node->firstChild->next);
                        break;
                    default:
                        visitChildren (node);
                        break;
                }
            }

            void
            visitLoop (const Node* first)
            {
                std::size_t number = m_loops.size ();
                m_loops.push_back (Loop{++m_position, 0});
                for (const Node* node = first; node != nullptr; node = node->next)
                {
                    visit (node);
                }
                m_loops[number].end = ++m_position;
            }

            // a 'finally' block runs after the result is made and before the caller gets it
            void
            visitTry (const Node* node)
            {
                std::size_t returned = m_returned.size ();
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    std::size_t first = m_names.size ();
                    if (child->kind == NodeKind::Finally)
                    {
                        for (std::size_t i = returned; i < m_returned.size (); ++i)
                        {
                            m_names.push_back (Name{nullptr, m_returned[i], ++m_position, 0});
                        }
                    }
                    std::size_t last = m_names.size ();
                    visit (child);
                    for (std::size_t i = first; i < last; ++i)
                    {
                        m_names[i].end = m_position;
                    }
                }
            }

            void
            visitFor (const Node* node)
            {
                const Node* values = node->firstChild->next;
                bool canChange = node->symbol->isMutable;
                visit (values);
                if (canChange)
                {
                    change (values);
                }
                std::size_t number = m_names.size ();
                m_names.push_back (
                    Name{node->symbol, referTo (values, canChange), ++m_position, 0});
                visitLoop (values->next);
                m_names[number].end = m_position;
            }

            void
            use (const Node* name, const Symbol* field)
            {
                if (name->symbol == nullptr || name->symbol->kind != SymbolKind::Variable)
                {
                    return;
                }
                ++m_position;
                m_uses[name->symbol].push_back (m_position);
                m_events.push_back (Event{name, {name->symbol, field}, m_position, false});
            }

            void
            change (const Node* place)
            {
                const Node* root = getRoot (place);
                if (root != nullptr)
                {
                    change (place, {root->symbol, getFirstField (place)});
                }
            }

            void
            change (const Node* place, Path path)
            {
                m_events.push_back (Event{place, path, ++m_position, true});
            }

            void
            addName (const Node* node)
            {
                const Symbol* symbol = node->symbol;
                References references =
                    symbol->source != nullptr ? referTo (symbol->source, false) : References ();
                if (holdsReferences (symbol->type))
                {
                    add (references, findReferences (node->lastChild));
                }
                if (!references.empty ())
                {
                    m_names.push_back (Name{symbol, references, ++m_position, 0});
                }
            }

            void
            visitCall (const Node* node)
            {
                const Symbol* symbol = node->symbol;
                const Node* first = node->firstChild->next;
                for (const Node* child = first; child != nullptr; child = child->next)
                {
                    visit (child);
                }
                if (symbol->kind == SymbolKind::Builtin)
                {
                    if (symbol->name == "append")
                    {
                        change (first);
                    }
                    return;
                }
                // all of them are still needed when the function runs
                for (const Node* child = first; child != nullptr; child = child->next)
                {
                    const Node* root = getRoot (valueOf (child));
                    if (root != nullptr && !isPlain (valueOf (child)->type))
                    {
                        m_uses[root->symbol].push_back (++m_position);
                    }
                }
                checkArguments (node);
                Changes changes;
                collectOwnChanges (node, changes);
                for (const auto& [variable, change] : changes)
                {
                    if (change.isWhole)
                    {
                        this->change (node, {variable, nullptr});
                    }
                    for (const auto& [field, resizes] : change.fields)
                    {
                        (void)resizes;
                        this->change (node, {variable, field});
                    }
                }
            }

            ////////////////////////////////////////////////////////////////////
            // Checks
            ////////////////////////////////////////////////////////////////////

            // what a function changes must not be reachable through another argument
            void
            checkArguments (const Node* node)
            {
                struct Argument
                {
                    const Node* node;
                    References references;
                    bool isPlace;
                };
                bool isClass = node->symbol->kind == SymbolKind::Class;
                std::vector<Argument> arguments;
                const Node* child = node->firstChild->next;
                for (const Symbol* parameter :
                     isClass ? node->symbol->fields : node->symbol->parameters)
                {
                    const Node* value = valueOf (child);
                    bool canChange = parameter->isMutable && (!isClass || parameter->isReference);
                    bool isPlace = getRoot (value) != nullptr;
                    if (canChange || !isPlain (value->type))
                    {
                        arguments.push_back (Argument{
                            value, isPlace ? referTo (value, canChange) : findReferences (value),
                            isPlace});
                    }
                    if (!isClass)
                    {
                        requireName (node, value, parameter);
                    }
                    child = child->next;
                }
                for (std::size_t i = 0; i < arguments.size (); ++i)
                {
                    for (std::size_t j = i + 1; j < arguments.size (); ++j)
                    {
                        const Argument& a = arguments[i];
                        const Argument& b = arguments[j];
                        for (std::size_t k = 0; k < a.references.size () * b.references.size ();
                             ++k)
                        {
                            std::size_t m = k / b.references.size ();
                            std::size_t n = k % b.references.size ();
                            const Reference& left = a.references[m];
                            const Reference& right = b.references[n];
                            // the checker of types compares the places that a function gets
                            bool areBothPlaces =
                                !isClass && a.isPlace && b.isPlace && m == 0 && n == 0;
                            if (!areBothPlaces && (left.canChange || right.canChange) &&
                                left.path.overlaps (right.path))
                            {
                                report (b.node, "this and another argument both refer to " +
                                                    describe (left.path) +
                                                    ", which can change here");
                                return;
                            }
                        }
                    }
                }
            }

            /** Checks that a result does not refer to an argument that is gone after the call. */
            void
            requireName (const Node* call, const Node* value, const Symbol* parameter)
            {
                bool isReferring =
                    call->symbol->isReference || holdsReferences (call->symbol->type);
                if (!isReferring || isPlain (parameter->type) ||
                    parameter->type->is (TypeKind::Slice) ||
                    call->symbol->facts.resultOrigins.count (parameter) == 0)
                {
                    return;
                }
                if (getRoot (value) == nullptr || value->type != parameter->type)
                {
                    report (value,
                            "the result of '" + call->symbol->name +
                                "' refers to this "
                                "object, which is gone after this line; give it a name first");
                }
            }

            void
            checkReturn (const Node* node)
            {
                if (node->firstChild == nullptr || !holdsReferences (m_function->type) ||
                    m_function->isReference)
                {
                    return;
                }
                m_returned.push_back (findReferences (node->firstChild));
                for (const Reference& reference : m_returned.back ())
                {
                    const Symbol* variable = reference.path.variable;
                    // what another name stands for is in the list too
                    if (!variable->isParameter && variable->source == nullptr)
                    {
                        report (node->firstChild, "this refers to '" + variable->name +
                                                      "', which is gone when the function returns");
                        return;
                    }
                }
            }

            /** Whether a name can still be used after a position. */
            bool
            isNeeded (const Name& name, int position) const
            {
                if (name.end != 0)
                {
                    return position <= name.end;
                }
                auto uses = m_uses.find (name.symbol);
                if (uses == m_uses.end ())
                {
                    return false;
                }
                for (int use : uses->second)
                {
                    if (use > position)
                    {
                        return true;
                    }
                    for (const Loop& loop : m_loops)
                    {
                        // the next round comes to the use again
                        if (name.position < loop.begin && loop.begin <= position &&
                            position <= loop.end && loop.begin <= use && use <= loop.end)
                        {
                            return true;
                        }
                    }
                }
                return false;
            }

            void
            checkEvent (const Event& event)
            {
                for (const Name& name : m_names)
                {
                    if (name.position > event.position || name.symbol == event.path.variable)
                    {
                        continue;
                    }
                    for (const Reference& reference : name.references)
                    {
                        if (!(event.isChange || reference.canChange) ||
                            !reference.path.overlaps (event.path) ||
                            !isNeeded (name, event.position))
                        {
                            continue;
                        }
                        std::string what = describe (event.path);
                        std::string who =
                            name.symbol == nullptr ? "the result" : "'" + name.symbol->name + "'";
                        report (event.node, reference.canChange
                                                ? what + " cannot be used here, since " + who +
                                                      " can change it and is still needed"
                                                : what + " cannot change here, since " + who +
                                                      " refers to it and is still needed");
                        return;
                    }
                }
            }
        };
    }

    void
    checkReferences (Program& program)
    {
        for (const Symbol* function : program.functions)
        {
            ReferenceChecker (program, function).check ();
        }
    }
}
