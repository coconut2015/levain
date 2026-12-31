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
                if (m_function->isSingleton)
                {
                    checkMaking ();
                }
                visit (m_function->node->lastChild);
                for (const Event& event : m_events)
                {
                    checkEvent (event);
                }
            }

        private:
            /** The branches around a piece of code: which 'if' or 'try', and which part of it. */
            typedef std::vector<std::pair<const Node*, int>> Branches;

            struct Use
            {
                int position;
                Branches branches;
            };

            /** A use or a change of a variable. */
            struct Event
            {
                const Node* node;
                Path path;
                int position;
                bool isChange;
                Branches branches;
                std::set<std::size_t> left; // the loops that have no other round after it
                bool isPutBack = false;     // by a 'transaction' that failed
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
            std::set<std::tuple<const SyntaxTree*, int, int>> m_reported;
            std::vector<Event> m_events;
            std::vector<Loop> m_loops;
            std::vector<Name> m_names;
            std::vector<References> m_returned;
            std::map<const Symbol*, std::vector<Use>> m_uses;
            Branches m_branches;
            std::vector<std::size_t> m_openLoops;
            std::set<std::size_t> m_left;
            std::vector<std::size_t> m_openSwitches; // how many loops were open before each
            std::vector<std::size_t> m_openTries;    // how many loops were open at each 'try'

            /**
             * Any use of a singleton can be the one that makes it, also in the middle of an
             * expression. So nobody would expect that it changes something else.
             */
            void
            checkMaking ()
            {
                for (const auto& change : m_function->facts.changes)
                {
                    if (change.first->maker != nullptr)
                    {
                        report (m_function->node,
                                "making this singleton changes '" + change.first->name +
                                    "', and its first use can be anywhere; change it in a function "
                                    "of its own");
                    }
                }
            }

            void
            report (const Node* node, const std::string& message)
            {
                while (node->lexeme.line == 0 && node->firstChild != nullptr)
                {
                    node = node->firstChild;
                }
                // one call can change several fields, and one mistake for it is enough
                std::tuple<const SyntaxTree*, int, int> place (node->tree, node->lexeme.line,
                                                               node->lexeme.column);
                if (m_reported.insert (place).second)
                {
                    m_program.diagnostics.push_back (diagnose (node, message));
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

            /** What a part of a new object refers to: the place that it shares its arrays with. */
            References
            findShared (const Node* value) const
            {
                value = valueOf (value);
                return getRoot (value) != nullptr && holdsSlices (value->type)
                           ? referTo (value, false)
                           : findReferences (value);
            }

            /** What an object refers to with its fields, and what it shares its arrays with. */
            References
            findReferences (const Node* value) const
            {
                value = valueOf (value);
                const Node* root = getRoot (value);
                if (root != nullptr)
                {
                    return getReferences (root->symbol);
                }
                References references;
                if (isPlain (value->type))
                {
                    return references; // a copy
                }
                if (value->kind == NodeKind::Member || value->kind == NodeKind::Index)
                {
                    return findReferences (value->firstChild); // a part of a new object
                }
                if (value->kind == NodeKind::Array)
                {
                    for (const Node* child = value->firstChild; child != nullptr;
                         child = child->next)
                    {
                        add (references, findShared (child));
                    }
                    return references;
                }
                if (value->kind != NodeKind::Call)
                {
                    return references;
                }
                const Node* argument = value->firstChild->next;
                if (value->symbol->kind == SymbolKind::Builtin)
                {
                    // all others make new arrays
                    bool isPart = isSliceCall (value) || holdsReferences (value->type);
                    return argument == nullptr || !isPart ? references : findReferences (argument);
                }
                bool isClass = value->symbol->kind == SymbolKind::Class;
                const Facts& facts = value->symbol->facts;
                bool canChange = holdsMutableReferences (value->type);
                for (const Symbol* parameter :
                     isClass ? value->symbol->fields : value->symbol->parameters)
                {
                    const Node* place = valueOf (argument);
                    if (isClass && parameter->isReference)
                    {
                        add (references, referTo (place, parameter->isMutable));
                    }
                    else if (isClass)
                    {
                        add (references, findShared (place));
                    }
                    bool isCopied = isPlain (parameter->type) && !parameter->isMutable;
                    if (!isClass && !isCopied && facts.resultOrigins.count (parameter) != 0)
                    {
                        add (references, getRoot (place) == nullptr
                                             ? findReferences (place)
                                             : referTo (place, parameter->isMutable && canChange));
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
                        run (node);
                        break;
                    case NodeKind::Member:
                        if (node->firstChild->kind == NodeKind::Name)
                        {
                            use (node->firstChild, getFirstField (node));
                            run (node->firstChild);
                            break;
                        }
                        visitChildren (node);
                        break;
                    case NodeKind::Let:
                        visit (node->lastChild);
                        handOver (node);
                        addName (node);
                        break;
                    case NodeKind::Assign:
                        visit (node->lastChild);
                        visit (node->firstChild);
                        change (node->firstChild);
                        break;
                    case NodeKind::Return:
                        visitChildren (node);
                        handOver (node);
                        checkReturn (node);
                        break;
                    case NodeKind::Call:
                        visitCall (node);
                        break;
                    case NodeKind::Block:
                        visitBlock (node);
                        break;
                    case NodeKind::If:
                        visitIf (node);
                        break;
                    case NodeKind::Switch:
                        visitSwitch (node);
                        break;
                    case NodeKind::Try:
                        visitTry (node);
                        break;
                    case NodeKind::Places:
                        visitChildren (node);
                        putBack (node);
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
            visitBlock (const Node* node)
            {
                std::set<std::size_t> left = m_left;
                addLeft (node);
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    checkStatement (child);
                    visit (child);
                }
                m_left = left;
            }

            /**
             * Finds the loops that end with a block, since its last statement is a 'break' or a
             * 'return'. Then nothing in the block comes before another round, unless a 'continue'
             * or a caught exception goes around the end of the block.
             */
            void
            addLeft (const Node* block)
            {
                const Node* last = block->lastChild;
                bool isReturn = last != nullptr && last->kind == NodeKind::Return;
                bool isBreak = last != nullptr && last->kind == NodeKind::Break;
                // a 'break' before the 'return' leaves less than that
                bool canBreak = isBreak || (isReturn && hasBreak (block));
                if (canBreak && !m_openSwitches.empty () &&
                    m_openSwitches.back () == m_openLoops.size ())
                {
                    return; // it only leaves the 'switch'
                }
                if ((!isReturn && !isBreak) || m_openLoops.empty () || hasContinue (block))
                {
                    return;
                }
                std::size_t caught = m_openTries.empty () ? 0 : m_openTries.back ();
                std::size_t first = canBreak ? std::max (caught, m_openLoops.size () - 1) : caught;
                for (std::size_t i = first; i < m_openLoops.size (); ++i)
                {
                    m_left.insert (m_openLoops[i]);
                }
            }

            static bool
            hasContinue (const Node* node)
            {
                if (node->kind == NodeKind::Continue)
                {
                    return true;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (hasContinue (child))
                    {
                        return true;
                    }
                }
                return false;
            }

            void
            visitLoop (const Node* first)
            {
                std::size_t number = m_loops.size ();
                m_openLoops.push_back (number);
                m_loops.push_back (Loop{++m_position, 0});
                for (const Node* node = first; node != nullptr; node = node->next)
                {
                    visit (node);
                }
                m_loops[number].end = ++m_position;
                m_openLoops.pop_back ();
            }

            void
            visitIf (const Node* node)
            {
                const Node* body = node->firstChild->next;
                visit (node->firstChild);
                m_branches.emplace_back (node, 0);
                visit (body);
                m_branches.back ().second = 1;
                if (body->next != nullptr)
                {
                    if (body->next->kind == NodeKind::If)
                    {
                        checkStatement (body->next);
                    }
                    visit (body->next);
                }
                m_branches.pop_back ();
            }

            void
            visitSwitch (const Node* node)
            {
                visit (node->firstChild);
                m_openSwitches.push_back (m_openLoops.size ());
                int number = 0;
                for (const Node* part = node->firstChild->next; part != nullptr; part = part->next)
                {
                    // a part that goes on into the next one is not an alternative to it
                    m_branches.emplace_back (node, number);
                    visit (part->lastChild);
                    m_branches.pop_back ();
                    number += leavesCase (part->lastChild);
                }
                m_openSwitches.pop_back ();
            }

            /** What refers to an object that goes to another owner refers to the old place. */
            void
            handOver (const Node* node)
            {
                for (const Node* name : getHandedOver (node))
                {
                    change (name);
                }
            }

            // a 'finally' block runs after the result is made and before the caller gets it
            void
            visitTry (const Node* node)
            {
                std::size_t returned = m_returned.size ();
                int number = 0;
                m_openTries.push_back (m_openLoops.size ());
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
                    // only one 'catch' runs, but all of them come after the block
                    bool isCatch = child->kind == NodeKind::Catch;
                    if (isCatch)
                    {
                        m_branches.emplace_back (node, ++number);
                    }
                    visit (child);
                    if (isCatch)
                    {
                        m_branches.pop_back ();
                    }
                    for (std::size_t i = first; i < last; ++i)
                    {
                        m_names[i].end = m_position;
                    }
                }
                m_openTries.pop_back ();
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
                m_names.push_back (Name{node->symbol,
                                        getRoot (values) != nullptr ? referTo (values, canChange)
                                                                    : findReferences (values),
                                        ++m_position, 0});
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
                m_uses[name->symbol].push_back (Use{m_position, m_branches});
                m_events.push_back (
                    Event{name, {name->symbol, field}, m_position, false, m_branches, m_left});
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
                m_events.push_back (Event{place, path, ++m_position, true, m_branches, m_left});
            }

            /** What a failed 'transaction' puts back can be in other memory afterwards. */
            void
            putBack (const Node* node)
            {
                Changes changes;
                collectOwnPutBack (node, true, changes);
                for (const auto& [variable, change] : changes)
                {
                    if (change.isWhole)
                    {
                        this->change (node, {variable, nullptr});
                        m_events.back ().isPutBack = true;
                    }
                    for (const auto& [field, extent] : change.fields)
                    {
                        (void)extent;
                        this->change (node, {variable, field});
                        m_events.back ().isPutBack = true;
                    }
                }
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
                    if (getChangedArray (node) != nullptr)
                    {
                        change (first);
                    }
                    return;
                }
                // all of them are still needed when the function runs
                for (const Node* child = first; child != nullptr; child = child->next)
                {
                    const Node* root = getRoot (valueOf (child));
                    bool isCopied = isPlain (valueOf (child)->type) && !valueOf (child)->isMarked;
                    if (root != nullptr && !isCopied)
                    {
                        m_uses[root->symbol].push_back (Use{++m_position, m_branches});
                    }
                }
                checkArguments (node);
                if (symbol->kind == SymbolKind::Function)
                {
                    checkSingletons (node);
                }
                run (node);
            }

            /** Adds what a call does, or making a singleton at the first use of its name. */
            void
            run (const Node* node)
            {
                if (const Symbol* called = getCalled (node))
                {
                    for (const Symbol* singleton : called->singletons)
                    {
                        m_events.push_back (Event{
                            node, {singleton, nullptr}, ++m_position, false, m_branches, m_left});
                    }
                }
                Changes changes;
                collectOwnChanges (node, changes);
                for (const auto& [variable, change] : changes)
                {
                    if (change.isWhole)
                    {
                        this->change (node, {variable, nullptr});
                    }
                    for (const auto& [field, extent] : change.fields)
                    {
                        (void)extent;
                        this->change (node, {variable, field});
                    }
                }
                putBack (node);
            }

            ////////////////////////////////////////////////////////////////////
            // Checks
            ////////////////////////////////////////////////////////////////////

            /** Finds the variables in a statement, and those of which it hands out a part. */
            static void
            findRoots (const Node* node, std::vector<const Node*>& names,
                       std::set<const Node*>& handedOut)
            {
                if (node->kind == NodeKind::Name && node->symbol != nullptr)
                {
                    names.push_back (node);
                }
                const Node* root = isHandedOut (node) ? getRoot (node) : nullptr;
                if (root != nullptr)
                {
                    handedOut.insert (root);
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    // these are statements of their own, or say something about the loop
                    if (child->kind != NodeKind::Block && child->kind != NodeKind::If &&
                        child->kind != NodeKind::Catch && child->kind != NodeKind::Finally &&
                        child->kind != NodeKind::Case && child->kind != NodeKind::Invariants)
                    {
                        findRoots (child, names, handedOut);
                    }
                }
            }

            /** Checks that nothing else in a statement uses what it hands out a part of. */
            void
            checkStatement (const Node* node)
            {
                std::vector<const Node*> names;
                std::set<const Node*> handedOut;
                findRoots (node, names, handedOut);
                for (const Node* name : names)
                {
                    for (const Node* root : handedOut)
                    {
                        if (name != root && name->symbol == root->symbol)
                        {
                            std::string variable = "'" + root->symbol->name + "'";
                            report (name, "a part of " + variable +
                                              " that can change is used in this statement, so "
                                              "nothing else in it can use " +
                                              variable);
                            return;
                        }
                    }
                }
            }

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
                        requireNoSlice (node, value, parameter);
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

            /** Checks that a function gets no part of a singleton that it finds by itself too. */
            void
            checkSingletons (const Node* call)
            {
                const Symbol* function = call->symbol;
                const Changes& changes = function->facts.changes;
                const Node* child = call->firstChild->next;
                for (const Symbol* parameter : function->parameters)
                {
                    const Node* value = valueOf (child);
                    child = child->next;
                    if (!parameter->isMutable && isPlain (value->type))
                    {
                        continue; // a copy
                    }
                    bool isPlace = getRoot (value) != nullptr;
                    for (const Reference& reference :
                         isPlace ? referTo (value, parameter->isMutable) : findReferences (value))
                    {
                        const Symbol* singleton = reference.path.variable;
                        bool canChange = changes.count (singleton) != 0;
                        if (function->singletons.count (singleton) != 0 &&
                            (canChange || reference.canChange))
                        {
                            report (value, "this is a part of '" + singleton->name + "', which '" +
                                               function->name + "' also " +
                                               (canChange ? "changes" : "uses") + " by itself");
                            return;
                        }
                    }
                }
            }

            /** Checks that no result keeps a part of an array, which does not keep the array. */
            void
            requireNoSlice (const Node* call, const Node* value, const Symbol* parameter)
            {
                if (holdsSlices (call->symbol->type) && findSlice (value) != nullptr &&
                    call->symbol->facts.resultOrigins.count (parameter) != 0)
                {
                    report (value, "the result of '" + call->symbol->name +
                                       "' can keep this part of an array, made with 'slice', which "
                                       "does not keep the array; use 'copy'");
                }
            }

            /** Checks that a result does not refer to an argument that is gone after the call. */
            void
            requireName (const Node* call, const Node* value, const Symbol* parameter)
            {
                if (holdsReferences (call->symbol->type) && isHandedOut (value) &&
                    call->symbol->facts.resultOrigins.count (parameter) != 0)
                {
                    report (value, "a part that a function hands out so that it can change is only "
                                   "used in this statement, but the result of '" +
                                       call->symbol->name + "' refers to it");
                    return;
                }
                bool isReferring =
                    call->symbol->isReference || holdsReferences (call->symbol->type);
                if (!isReferring || isPlain (parameter->type) ||
                    call->symbol->facts.resultOrigins.count (parameter) == 0)
                {
                    return;
                }
                if (getRoot (value) == nullptr || !isA (value->type, parameter->type))
                {
                    report (value,
                            "the result of '" + call->symbol->name +
                                "' refers to this "
                                "value, which is gone after this line; give it a name first");
                }
            }

            void
            checkReturn (const Node* node)
            {
                if (m_function->isReference && node->firstChild != nullptr)
                {
                    m_returned.push_back (referTo (node->firstChild, m_function->isMutable));
                    return;
                }
                if (node->firstChild == nullptr || !holdsReferences (m_function->type))
                {
                    return;
                }
                m_returned.push_back (findReferences (node->firstChild));
                for (const Reference& reference : m_returned.back ())
                {
                    const Symbol* variable = reference.path.variable;
                    if (variable->maker != nullptr)
                    {
                        report (node->firstChild, "this refers to the singleton '" +
                                                      variable->name +
                                                      "', which the caller would not see");
                        return;
                    }
                    // what another name stands for is in the list too
                    if (!variable->isParameter && variable->source == nullptr)
                    {
                        report (node->firstChild, "this refers to '" + variable->name +
                                                      "', which is gone when the function returns");
                        return;
                    }
                }
            }

            /** Whether two pieces of code are on different sides of an 'if'. */
            static bool
            areApart (const Branches& left, const Branches& right)
            {
                for (std::size_t i = 0; i < left.size () && i < right.size (); ++i)
                {
                    if (left[i] != right[i])
                    {
                        return left[i].first == right[i].first;
                    }
                }
                return false;
            }

            /** Whether a name can still be used after a position. */
            bool
            isNeeded (const Name& name, const Event& event) const
            {
                int position = event.position;
                if (name.end != 0)
                {
                    return position <= name.end;
                }
                auto uses = m_uses.find (name.symbol);
                if (uses == m_uses.end ())
                {
                    return false;
                }
                for (const auto& [use, itsBranches] : uses->second)
                {
                    if (use > position && !areApart (event.branches, itsBranches))
                    {
                        return true;
                    }
                    for (std::size_t i = 0; i < m_loops.size (); ++i)
                    {
                        const Loop& loop = m_loops[i];
                        // the next round comes to the use again
                        if (event.left.count (i) == 0 && name.position < loop.begin &&
                            loop.begin <= position && position <= loop.end && loop.begin <= use &&
                            use <= loop.end)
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
                            !reference.path.overlaps (event.path) || !isNeeded (name, event))
                        {
                            continue;
                        }
                        std::string what = describe (event.path);
                        // the iterator of a loop, which has a name that nobody can write
                        std::size_t end = name.symbol == nullptr ? std::string::npos
                                                                 : name.symbol->name.find ('_');
                        if (end != std::string::npos)
                        {
                            std::string loop = " here, since the loop with '" +
                                               name.symbol->name.substr (end + 1) + "' ";
                            report (event.node,
                                    what + (reference.canChange
                                                ? " cannot be used" + loop + "can change it"
                                                : " cannot change" + loop + "goes through it"));
                            continue;
                        }
                        std::string who =
                            name.symbol == nullptr ? "the result" : "'" + name.symbol->name + "'";
                        report (event.node,
                                reference.canChange
                                    ? what + " cannot be used here, since " + who +
                                          " can change it and is still needed"
                                    : what +
                                          (event.isPutBack ? " cannot be put back by a "
                                                             "'transaction' here, since "
                                                           : " cannot change here, since ") +
                                          who + " refers to it and is still needed");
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
            if (isInvariant (function) &&
                (function->facts.looksAround || function->facts.mayNotEnd))
            {
                program.diagnostics.push_back (diagnose (
                    function->node, function->facts.looksAround
                                        ? "an invariant can only depend on the object, and this "
                                          "depends on more"
                                        : "an invariant has to come to an end, and this one may "
                                          "need itself or run forever"));
            }
            ReferenceChecker (program, function).check ();
        }
    }
}
