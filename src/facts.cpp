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
#include <functional>
#include <set>
#include <sstream>

namespace levain
{
    namespace
    {
        bool
        isFunctionCall (const Node* node)
        {
            return node->kind == NodeKind::Call && node->symbol != nullptr &&
                   node->symbol->kind == SymbolKind::Function;
        }

        bool
        isBuiltinCall (const Node* node, std::string_view name)
        {
            return node->kind == NodeKind::Call && node->symbol != nullptr &&
                   node->symbol->kind == SymbolKind::Builtin && node->symbol->name == name;
        }

        const Node*
        getBody (const Symbol* function)
        {
            return function->node->lastChild;
        }

        ////////////////////////////////////////////////////////////////////////
        // Changes
        ////////////////////////////////////////////////////////////////////////

        void
        merge (Changes& changes, const Changes& more)
        {
            for (const auto& [symbol, change] : more)
            {
                changes[symbol].add (change);
            }
        }

        /**
         * Adds that a place, such as this.accounts[i].balance, gets a new value. The part that a
         * function hands out counts as changed by the call of that function.
         */
        void
        addPlace (const Node* place, Extent extent, Changes& changes)
        {
            const Node* root = getRoot (place);
            if (root == nullptr || isHandedOut (place))
            {
                return;
            }
            Change change;
            const Symbol* field = getFirstField (place);
            if (field != nullptr)
            {
                // the length of the field changes if it is the place itself
                bool isArray = field->type->is (TypeKind::Slice);
                change.fields[field] = place->firstChild != root ? Extent::Elements
                                       : isArray                 ? extent
                                                                 : Extent::Maximum;
            }
            else
            {
                change.isWhole = true;
                change.extent = place == root ? extent : Extent::Elements;
            }
            changes[root->symbol].add (change);
        }

        /** Adds what a call does to its arguments, going by what the function does to its own. */
        void
        addArguments (const Node* call, const Changes& inside, Changes& changes)
        {
            for (const auto& [symbol, change] : inside)
            {
                if (symbol->maker != nullptr)
                {
                    changes[symbol].add (change);
                }
            }
            if (call->kind == NodeKind::Name)
            {
                return; // a singleton, which is made without arguments
            }
            const Node* argument = call->firstChild->next;
            for (const Symbol* parameter : call->symbol->parameters)
            {
                auto found = inside.find (parameter);
                if (found != inside.end ())
                {
                    const Node* place = valueOf (argument);
                    if (place->kind == NodeKind::Name)
                    {
                        changes[place->symbol].add (found->second);
                    }
                    else
                    {
                        addPlace (place, found->second.extent, changes);
                    }
                }
                argument = argument->next;
            }
        }

        /** Whether a call in 'system' can change or free objects that links lead to. */
        bool
        changesLinked (const Node* node)
        {
            return isBuiltinCall (node, "memoryAdd") || isBuiltinCall (node, "memoryClean") ||
                   isBuiltinCall (node, "memoryGetMutable");
        }

        /** Adds what one node changes itself, without its children. */
        void
        addOwnChanges (const Node* node, Changes& changes)
        {
            if (node->kind == NodeKind::Assign)
            {
                addPlace (node->firstChild, Extent::Maximum, changes);
            }
            else if (node->kind == NodeKind::For &&
                     node->declaredType->kind == NodeKind::ReferenceType)
            {
                addPlace (node->firstChild->next, Extent::Elements, changes);
            }
            else if (getChangedArray (node) != nullptr)
            {
                addPlace (getChangedArray (node), getExtent (node), changes);
            }
            else if (const Symbol* called = getCalled (node))
            {
                addArguments (node, called->facts.changes, changes);
                addArguments (node, called->facts.handedOut, changes);
            }
            else if (changesLinked (node))
            {
                const Node* context = getRoot (valueOf (node->firstChild->next));
                changes[context->symbol].fields[context->type->symbol->linked] = Extent::Maximum;
            }
            else if (node->kind == NodeKind::Call && node->symbol != nullptr &&
                     node->symbol->kind == SymbolKind::Class)
            {
                // from now on, the new object can change what it refers to
                const Node* argument = node->firstChild->next;
                for (const Symbol* field : node->symbol->fields)
                {
                    if (field->isReference && field->isMutable)
                    {
                        addPlace (valueOf (argument), Extent::Maximum, changes);
                    }
                    argument = argument->next;
                }
            }
        }

        /** Goes through code in its order, and keeps what is changed whenever an exception leaves
         * it. */
        class ExceptionFinder
        {
        public:
            Changes atException;
            bool canThrow = false;

            void
            visit (const Node* node)
            {
                if (node->kind == NodeKind::For || node->kind == NodeKind::Count ||
                    node->kind == NodeKind::While)
                {
                    // an exception can come in a later round
                    collectChanges (node, m_changes);
                }
                if (node->kind == NodeKind::Try && node->lastChild->kind == NodeKind::Finally)
                {
                    visitWithFinally (node);
                    return;
                }
                visitChildren (node);
                if (node->kind == NodeKind::Throw)
                {
                    addException ();
                }
                const Symbol* called = getThrowing (node);
                if (called != nullptr && !called->exceptions.empty ())
                {
                    addException ();
                    if (node->kind != NodeKind::Get) // what a task changes counts from its start
                    {
                        addArguments (node, called->facts.changesBeforeException, atException);
                    }
                }
                addOwnChanges (node, m_changes);
            }

        private:
            Changes m_changes; // so far

            void
            visitChildren (const Node* node)
            {
                // the value comes before the place that it is assigned to, which cannot throw
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    visit (child);
                }
            }

            void
            addException ()
            {
                canThrow = true;
                merge (atException, m_changes);
            }

            // the 'finally' block runs after an exception too, and before anybody can see it
            void
            visitWithFinally (const Node* node)
            {
                bool couldThrow = canThrow;
                canThrow = false;
                visitChildren (node);
                if (canThrow)
                {
                    collectChanges (node->lastChild, atException);
                }
                canThrow = canThrow || couldThrow;
            }
        };

        ////////////////////////////////////////////////////////////////////////
        // What a result refers to
        ////////////////////////////////////////////////////////////////////////

        typedef std::set<const Symbol*> Symbols;

        /** Finds the parameters whose memory the result of a function can point into. */
        class ResultFinder
        {
        public:
            Symbols
            find (const Symbol* function)
            {
                if (!isTracked (function->type) && !function->isReference)
                {
                    return {};
                }
                m_isReference = function->isReference;
                follow (function);
                return m_result;
            }

        protected:
            /** Finds what each variable refers to. */
            void
            follow (const Symbol* function)
            {
                for (const Symbol* parameter : function->parameters)
                {
                    m_origins[parameter] = {parameter};
                }
                for (const Symbol* singleton : function->singletons)
                {
                    m_origins[singleton] = {singleton};
                }
                // a variable can get its value from one that is set further down
                do
                {
                    m_isNew = false;
                    visit (getBody (function));
                }
                while (m_isNew);
            }

            std::map<const Symbol*, Symbols> m_origins;
            std::map<const Symbol*, Symbols> m_targets; // what can change through a variable
            Symbols m_result;
            bool m_isNew = false;
            bool m_isReference = false;

            /** Whether a value of the type can be a part of something else, or use its memory. */
            static bool
            isTracked (const Type* type)
            {
                return !isPlain (type) || holdsPointers (type);
            }

            void
            add (Symbols& symbols, const Symbols& more)
            {
                std::size_t size = symbols.size ();
                symbols.insert (more.begin (), more.end ());
                m_isNew = m_isNew || symbols.size () != size;
            }

            void
            visit (const Node* node)
            {
                switch (node->kind)
                {
                    case NodeKind::Let:
                        add (m_origins[node->symbol], originsOf (node->lastChild));
                        if (holdsMutableReferences (node->symbol->type))
                        {
                            addNames (node->lastChild, m_targets[node->symbol]);
                        }
                        break;
                    case NodeKind::Assign:
                        addTo (node->firstChild, node->lastChild);
                        break;
                    case NodeKind::For:
                        add (m_origins[node->symbol], originsOf (node->firstChild->next));
                        if (node->symbol->isMutable)
                        {
                            addNames (node->firstChild->next, m_targets[node->symbol]);
                        }
                        break;
                    case NodeKind::Return:
                        if (node->firstChild != nullptr)
                        {
                            add (m_result, m_isReference ? originsOfPlace (node->firstChild)
                                                         : originsOf (node->firstChild));
                        }
                        break;
                    default:
                        if (const Node* values = getChangedArray (node))
                        {
                            for (const Node* value = values->next; value != nullptr;
                                 value = value->next)
                            {
                                addTo (values, value);
                            }
                        }
                        break;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    visit (child);
                }
            }

            void
            addTo (const Node* place, const Node* value)
            {
                const Node* root = getRoot (place);
                if (root != nullptr)
                {
                    Symbols reached;
                    addTo (root->symbol, originsOf (value), reached);
                }
            }

            /** The same for a variable, and for what it is an element of or refers to. */
            void
            addTo (const Symbol* variable, const Symbols& origins, Symbols& reached)
            {
                if (!reached.insert (variable).second)
                {
                    return;
                }
                add (m_origins[variable], origins);
                for (const Symbol* target : m_targets[variable])
                {
                    addTo (target, origins, reached);
                }
            }

            /** Adds all variables in an expression. */
            static void
            addNames (const Node* node, Symbols& names)
            {
                if (node->kind == NodeKind::Name && node->symbol != nullptr)
                {
                    names.insert (node->symbol);
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    addNames (child, names);
                }
            }

            Symbols
            originsOf (const Node* node)
            {
                node = valueOf (node);
                if (node->type == nullptr || !isTracked (node->type))
                {
                    return {};
                }
                switch (node->kind)
                {
                    case NodeKind::Name:
                        return m_origins[node->symbol];
                    case NodeKind::Member:
                    case NodeKind::Index:
                        return originsOf (node->firstChild);
                    case NodeKind::Array:
                        return originsOfAll (node->firstChild);
                    case NodeKind::Conditional:
                        return originsOfAll (node->firstChild->next);
                    case NodeKind::Call:
                        return originsOfCall (node);
                    default:
                        return {}; // a literal
                }
            }

            /**
             * What a reference to a place refers to. Then a number matters too, which is a copy
             * everywhere else.
             */
            Symbols
            originsOfPlace (const Node* node)
            {
                const Node* root = getRoot (valueOf (node));
                return root == nullptr ? originsOf (node) : m_origins[root->symbol];
            }

            Symbols
            originsOfAll (const Node* first)
            {
                Symbols all;
                for (const Node* node = first; node != nullptr; node = node->next)
                {
                    Symbols more = originsOf (node);
                    all.insert (more.begin (), more.end ());
                }
                return all;
            }

            Symbols
            originsOfCall (const Node* node)
            {
                const Node* argument = node->firstChild->next;
                // a copy still refers to what the object referred to
                bool isReferring = isBuiltinCall (node, "copy") && holdsReferences (node->type);
                Symbols all;
                if (node->symbol->kind == SymbolKind::Class)
                {
                    for (const Symbol* field : node->symbol->fields)
                    {
                        Symbols more =
                            field->isReference ? originsOfPlace (argument) : originsOf (argument);
                        all.insert (more.begin (), more.end ());
                        argument = argument->next;
                    }
                    return all;
                }
                if (isBuiltinCall (node, "array") || isBuiltinCall (node, "visited") ||
                    isSliceCall (node) || isReferring || takesOut (node) || isLinkCall (node))
                {
                    return originsOfAll (argument);
                }
                if (isFunctionCall (node))
                {
                    for (const Symbol* singleton : node->symbol->singletons)
                    {
                        if (node->symbol->facts.resultOrigins.count (singleton) != 0)
                        {
                            all.insert (singleton);
                        }
                    }
                    for (const Symbol* parameter : node->symbol->parameters)
                    {
                        if (node->symbol->facts.resultOrigins.count (parameter) != 0)
                        {
                            Symbols more = parameter->isMutable ? originsOfPlace (argument)
                                                                : originsOf (argument);
                            all.insert (more.begin (), more.end ());
                        }
                        argument = argument->next;
                    }
                }
                return all; // the other built-in functions make something new
            }
        };

        ////////////////////////////////////////////////////////////////////////
        // What a function counts, and whose memory it needs
        ////////////////////////////////////////////////////////////////////////

        /**
         * Finds where a function copies a text or an array that it was given, which only counts it,
         * and where it needs memory for something that it was given. When in doubt, it does.
         */
        class CountFinder : private ResultFinder
        {
        public:
            Symbols counted;
            Symbols refilled;
            Symbols outside;
            Symbols lent;
            Symbols replaced;

            void
            find (const Symbol* function)
            {
                follow (function);
                findIn (function->node, function);
                if (canBreakInvariant (function) || isInvariant (function))
                {
                    for (const Symbol* invariant : getInvariants (function->owner))
                    {
                        if (!invariant->facts.counted.empty ())
                        {
                            counted.insert (function->parameters[0]);
                            outside.insert (function->parameters[0]);
                        }
                    }
                }
            }

            /** The same for the block of a loop, as if it got all that is around it. */
            void
            findInBlock (const Symbol* function, const Node* body)
            {
                Symbols inside;
                addDeclared (body, inside);
                addOuter (body, inside);
                for (const Symbol* singleton : function->singletons)
                {
                    m_origins[singleton] = {singleton};
                }
                do
                {
                    m_isNew = false;
                    visit (body);
                } while (m_isNew);
                findIn (body, function);
            }

        private:
            Symbols m_outer; // of a block: what was declared before it

            static void
            addDeclared (const Node* node, Symbols& declared)
            {
                if (node->kind != NodeKind::Name && node->symbol != nullptr &&
                    node->symbol->node == node)
                {
                    declared.insert (node->symbol);
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    addDeclared (child, declared);
                }
            }

            void
            addOuter (const Node* node, const Symbols& inside)
            {
                if (node->kind == NodeKind::Name && node->symbol != nullptr &&
                    node->symbol->kind == SymbolKind::Variable && inside.count (node->symbol) == 0)
                {
                    m_outer.insert (node->symbol);
                    m_origins[node->symbol] = {node->symbol};
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    addOuter (child, inside);
                }
            }

            /** Whether a value has no other place, so C++ moves it. What is in it is counted
             * already. */
            static bool
            isNew (const Node* value)
            {
                return value->kind == NodeKind::Array || value->kind == NodeKind::Conditional ||
                       value->kind == NodeKind::Get ||
                       (value->kind == NodeKind::Call && !value->symbol->isReference &&
                        !isBuiltinCall (value, "old"));
            }

            void
            count (const Node* value)
            {
                if (value != nullptr && value->type != nullptr && holdsPointers (value->type) &&
                    !isNew (value))
                {
                    countInside (value);
                }
            }

            /**
             * Something that a value refers to is counted, also if the value itself is new. It can
             * be known that this is only in a Context that the value has.
             */
            void
            countInside (const Node* value, bool isOnlyInContext = false)
            {
                if (!holdsPointers (value->type) && !holdsReferences (value->type))
                {
                    return; // a number has no counter
                }
                Symbols more = originsOfPlace (value);
                counted.insert (more.begin (), more.end ());
                addOutside (value, more, isOnlyInContext);
            }

            void
            addOutside (const Node* place, const Symbols& owners, bool isOnlyInContext)
            {
                if (!isOnlyInContext && !isInContext (place))
                {
                    outside.insert (owners.begin (), owners.end ());
                }
            }

            void
            countAll (const Node* first)
            {
                for (const Node* node = first; node != nullptr; node = node->next)
                {
                    count (valueOf (node));
                }
            }

            /** What a place is a part of, of all that the function was given. */
            Symbols
            ownersOf (const Node* place)
            {
                place = valueOf (place);
                while (place->kind == NodeKind::Member || place->kind == NodeKind::Index)
                {
                    place = place->firstChild;
                }
                if (place->kind != NodeKind::Name)
                {
                    return originsOfPlace (place); // what a function hands out
                }
                const Symbol* symbol = place->symbol;
                if (symbol->isParameter || symbol->maker != nullptr || m_outer.count (symbol) != 0)
                {
                    return {symbol};
                }
                if (holdsMutableReferences (symbol->type))
                {
                    return m_origins[symbol];
                }
                if (symbol->node->kind == NodeKind::For)
                {
                    return ownersOf (symbol->node->firstChild->next);
                }
                return symbol->isElement ? ownersOf (symbol->node->lastChild) : Symbols ();
            }

            /**
             * Whether a copy can share something: texts, and the arrays of '@immutable' objects.
             * Other arrays are made anew.
             */
            static bool
            holdsTexts (const Type* type)
            {
                std::set<const Type*> seen; // an object can have an array of its own class
                std::vector<const Type*> open = {type};
                while (!open.empty ())
                {
                    const Type* next = open.back ();
                    open.pop_back ();
                    if (next == nullptr || !seen.insert (next).second)
                    {
                        continue;
                    }
                    if (next->is (TypeKind::Str) || next->is (TypeKind::Link) ||
                        (next->is (TypeKind::Class) &&
                         (next->symbol->isOpen ||
                          (isImmutable (next->symbol) && holdsPointers (next)))))
                    {
                        return true; // what inherits from an open class can add a text
                    }
                    if (next->is (TypeKind::Class))
                    {
                        for (const Symbol* field : next->symbol->fields)
                        {
                            open.push_back (field->type);
                        }
                    }
                    open.push_back (next->element);
                }
                return false;
            }

            void
            replace (const Node* place)
            {
                const Node* root = getRoot (place); // it can have a context in a field
                if (root != nullptr && root->symbol->isParameter)
                {
                    replaced.insert (root->symbol);
                }
            }

            /** Whoever has a place gets the memory for it, or a Context in it does. */
            void
            refill (const Node* place, bool isOnlyInContext = false)
            {
                Symbols more = ownersOf (place);
                refilled.insert (more.begin (), more.end ());
                addOutside (place, more, isOnlyInContext);
            }

            /** A task uses a Context that it was lent for changes, and not only numbers in it. */
            void
            lend (const Node* call)
            {
                const Facts& facts = call->symbol->facts;
                const Node* argument = call->firstChild->next;
                for (const Symbol* parameter : call->symbol->parameters)
                {
                    const Node* root = getRoot (valueOf (argument));
                    argument = argument->next;
                    if (root != nullptr && root->symbol->isParameter && parameter->isMutable &&
                        holdsContext (parameter->type) &&
                        (facts.counted.count (parameter) != 0 ||
                         facts.refilled.count (parameter) != 0))
                    {
                        lent.insert (root->symbol);
                    }
                }
            }

            void
            findIn (const Node* node, const Symbol* function)
            {
                switch (node->kind)
                {
                    case NodeKind::Let:
                        if (!isReferenceInCpp (node))
                        {
                            count (node->lastChild);
                        }
                        break;
                    case NodeKind::Assign:
                        count (node->lastChild);
                        if (holdsPointers (node->firstChild->type))
                        {
                            refill (node->firstChild);
                        }
                        if (holdsContext (node->firstChild->type))
                        {
                            replace (node->firstChild);
                        }
                        break;
                    case NodeKind::Return:
                        if (!function->isReference)
                        {
                            count (node->firstChild);
                        }
                        break;
                    case NodeKind::Annotation:
                        if (const Node* context = getNamedContext (node))
                        {
                            refill (context); // the block takes and frees memory there
                        }
                        break;
                    case NodeKind::Array:
                        countAll (node->firstChild);
                        break;
                    case NodeKind::Conditional:
                        countAll (node->firstChild->next);
                        break;
                    case NodeKind::Start:
                        lend (node->firstChild);
                        break;
                    case NodeKind::Call:
                    case NodeKind::Name:
                        findInCall (node);
                        break;
                    default:
                        break;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    findIn (child, function);
                }
            }

            void
            findInCall (const Node* node)
            {
                const Symbol* called = getCalled (node);
                for (const Symbol* singleton :
                     called == nullptr ? std::set<const Symbol*, ByName> () : called->singletons)
                {
                    if (called->facts.counted.count (singleton) != 0)
                    {
                        counted.insert (singleton);
                    }
                    if (called->facts.refilled.count (singleton) != 0)
                    {
                        refilled.insert (singleton);
                    }
                }
                if (node->kind == NodeKind::Name || node->symbol == nullptr)
                {
                    return;
                }
                const Node* first = node->firstChild->next;
                if (node->symbol->kind == SymbolKind::Class)
                {
                    countFields (node->symbol, first);
                }
                else if (const Node* values = getChangedArray (node))
                {
                    const std::string& name = node->symbol->name;
                    bool isMoving = name == "swap" || name == "reverse";
                    if (name != "appendAll")
                    {
                        countAll (values->next);
                    }
                    else if (holdsPointers (values->type->element))
                    {
                        countInside (valueOf (values->next)); // each element is copied
                    }
                    if (!isMoving && (name != "fill" || holdsPointers (values->type->element)))
                    {
                        refill (values);
                    }
                }
                else if (isBuiltinCall (node, "array") || isBuiltinCall (node, "old"))
                {
                    countAll (first);
                }
                else if (isBuiltinCall (node, "copy") &&
                         (node->isCounting || (node->array != nullptr && holdsTexts (node->type) &&
                                               !isInContext (node->array))))
                {
                    // A text can be in the context of the array. If that is a Context<T>, whoever
                    // gives both to a task is told (requireNoPart).
                    countInside (valueOf (first));
                }
                else if (isBuiltinCall (node, "memoryUsed") && first != nullptr)
                {
                    refill (first); // whoever takes memory there changes the number
                }
                else if (isBuiltinCall (node, "memoryAdd"))
                {
                    refill (first);
                    countInside (valueOf (first->next)); // the object goes there as it is
                }
                else if (isBuiltinCall (node, "memoryClean"))
                {
                    refill (first);
                }
                else if (called != nullptr)
                {
                    findInArguments (called, first);
                }
            }

            /** A field with '&' counts nothing, unless an invariant looks through it and does. */
            void
            countFields (const Symbol* structure, const Node* argument)
            {
                bool isCounted = false;
                for (const Symbol* invariant : getInvariants (structure))
                {
                    isCounted = isCounted || !invariant->facts.counted.empty ();
                }
                for (const Symbol* field : structure->fields)
                {
                    if (isCounted)
                    {
                        countInside (valueOf (argument));
                    }
                    else if (!field->isReference)
                    {
                        count (valueOf (argument));
                    }
                    argument = argument->next;
                }
            }

            void
            findInArguments (const Symbol* called, const Node* argument)
            {
                bool canChange = canReplaceTexts (called);
                for (const Symbol* parameter : called->parameters)
                {
                    const Node* value = valueOf (argument);
                    // a text is counted if the function could replace it where it comes from, and
                    // so is what becomes a 'T?' only here
                    const bool isOnlyInContext = holdsContext (parameter->type) &&
                                                 (isContextType (parameter->type) ||
                                                  called->facts.outside.count (parameter) == 0);
                    if (called->facts.counted.count (parameter) != 0)
                    {
                        countInside (value, isOnlyInContext);
                    }
                    if ((canChange && isPlain (parameter->type)) || value->type != parameter->type)
                    {
                        count (value);
                    }
                    if (called->facts.refilled.count (parameter) != 0)
                    {
                        refill (value, isOnlyInContext);
                    }
                    if (called->facts.lent.count (parameter) != 0 && getRoot (value) != nullptr &&
                        getRoot (value)->symbol->isParameter)
                    {
                        lent.insert (getRoot (value)->symbol);
                    }
                    if (called->facts.replaced.count (parameter) != 0)
                    {
                        replace (value);
                    }
                    argument = argument->next;
                }
            }
        };

        ////////////////////////////////////////////////////////////////////////
        // Loops
        ////////////////////////////////////////////////////////////////////////

        /** Whether an expression has the same value in each round of a loop. */
        bool
        isFixed (const Node* node, const Changes& changes)
        {
            switch (node->kind)
            {
                case NodeKind::Number:
                case NodeKind::Character:
                    return true;
                case NodeKind::Name:
                    return changes.count (node->symbol) == 0;
                case NodeKind::Member:
                {
                    const Node* object = node->firstChild;
                    if (node->lexeme.text == "capacity" && object->type->is (TypeKind::Slice))
                    {
                        return false;
                    }
                    if (levain::isFixed (object->type))
                    {
                        return true; // the length is a part of the type
                    }
                    // what has to change for this number to be another one
                    Extent extent =
                        node->lexeme.text == "maxLength" ? Extent::Maximum : Extent::Length;
                    if (object->type->is (TypeKind::Slice) && object->kind == NodeKind::Member &&
                        object->firstChild->kind == NodeKind::Name &&
                        object->firstChild->type->is (TypeKind::Class))
                    {
                        auto outer = changes.find (object->firstChild->symbol);
                        const Symbol* field =
                            object->firstChild->type->symbol->findField (object->lexeme.text);
                        if (outer == changes.end ())
                        {
                            return true;
                        }
                        auto part = outer->second.fields.find (field);
                        return !outer->second.isWhole &&
                               (part == outer->second.fields.end () || part->second < extent);
                    }
                    auto found = object->kind == NodeKind::Name ? changes.find (object->symbol)
                                                                : changes.end ();
                    if (found == changes.end ())
                    {
                        return isFixed (object, changes);
                    }
                    if (object->type->is (TypeKind::Slice))
                    {
                        // the length stays the same when only elements change
                        return found->second.extent < extent;
                    }
                    return object->type->is (TypeKind::Class) && !found->second.isWhole &&
                           found->second.fields.count (
                               object->type->symbol->findField (node->lexeme.text)) == 0;
                }
                case NodeKind::Unary:
                case NodeKind::Binary:
                case NodeKind::Compare:
                case NodeKind::Conditional:
                    for (const Node* child = node->firstChild; child != nullptr;
                         child = child->next)
                    {
                        if (!isFixed (child, changes))
                        {
                            return false;
                        }
                    }
                    return true;
                default:
                    return false; // such as a call, which could look at something else
            }
        }

        const Node*
        findEnd (const Node* condition, const Symbol* variable, char op, const Changes& changes)
        {
            if (condition->kind == NodeKind::Binary && condition->lexeme.text == "and")
            {
                const Node* found = findEnd (condition->firstChild, variable, op, changes);
                return found != nullptr ? found
                                        : findEnd (condition->lastChild, variable, op, changes);
            }
            bool isEnd = condition->kind == NodeKind::Compare && condition->lexeme.text[0] == op &&
                         condition->firstChild->kind == NodeKind::Name &&
                         condition->firstChild->symbol == variable &&
                         isFixed (condition->lastChild, changes);
            return isEnd ? condition : nullptr;
        }
    }

    bool
    Change::add (const Change& other)
    {
        bool isNew = (other.isWhole && !isWhole) || other.extent > extent;
        isWhole = isWhole || other.isWhole;
        extent = std::max (extent, other.extent);
        for (const auto& [field, more] : other.fields)
        {
            auto [found, isAdded] = fields.emplace (field, more);
            isNew = isNew || isAdded || more > found->second;
            found->second = std::max (found->second, more);
        }
        return isNew;
    }

    void
    collectOwnChanges (const Node* node, Changes& changes)
    {
        addOwnChanges (node, changes);
    }

    void
    collectChanges (const Node* code, Changes& changes)
    {
        addOwnChanges (code, changes);
        for (const Node* child = code->firstChild; child != nullptr; child = child->next)
        {
            collectChanges (child, changes);
        }
    }

    Changes
    findChangesBeforeException (const Node* code)
    {
        ExceptionFinder finder;
        finder.visit (code);
        return finder.atException;
    }

    const Node*
    findEnd (const Node* loop)
    {
        const Node* start = loop->firstChild->next;
        const Node* condition = start->next;
        const Node* step = condition->next;
        const Node* by = step->lastChild;
        char direction = step->lexeme.text[0];
        if (!start->symbol->type->is (TypeKind::Int) || step->lexeme.text == "=" ||
            (direction != '+' && direction != '-') || by->kind != NodeKind::Number ||
            by->lexeme.text != "1")
        {
            return nullptr;
        }
        Changes changes;
        collectChanges (loop->lastChild, changes);
        if (changes.count (start->symbol) != 0)
        {
            return nullptr;
        }
        changes[start->symbol].isWhole = true;
        return findEnd (condition, start->symbol, direction == '+' ? '<' : '>', changes);
    }

    bool
    mayNotEnd (const Node* code)
    {
        if (code->kind == NodeKind::While || code->kind == NodeKind::When ||
            (code->kind == NodeKind::Count && findEnd (code) == nullptr) ||
            (getCalled (code) != nullptr && getCalled (code)->facts.mayNotEnd))
        {
            return true;
        }
        for (const Node* child = code->firstChild; child != nullptr; child = child->next)
        {
            if (mayNotEnd (child))
            {
                return true;
            }
        }
        return false;
    }

    bool
    needsWhole (const Node* code, bool isOwnWhole)
    {
        const Symbol* called = getCalled (code);
        if (called != nullptr)
        {
            bool isOwn = isOwnWhole && isFunctionCall (code) && !called->node->isStatic &&
                         code->firstChild->next != nullptr &&
                         code->firstChild->next->kind == NodeKind::Name &&
                         code->firstChild->next->symbol != nullptr &&
                         code->firstChild->next->symbol->name == "this";
            if (called->facts.needsWhole || (checksWhole (called) && !isOwn))
            {
                return true;
            }
        }
        for (const Node* child = code->firstChild; child != nullptr; child = child->next)
        {
            if (needsWhole (child, isOwnWhole))
            {
                return true;
            }
        }
        return false;
    }

    bool
    canWaitItself (const Node* code)
    {
        if (code->kind == NodeKind::Get || code->kind == NodeKind::Join ||
            (code->kind == NodeKind::Locked && !isVersion (code)) || isParallel (code) ||
            (isSharedCall (code) &&
             (code->symbol->name == "memorySend" || code->symbol->name == "memoryWait" ||
              code->symbol->name == "memoryWaitFirst")))
        {
            return true;
        }
        const Symbol* called = getCalled (code);
        bool isNew = code->kind == NodeKind::Call && code->symbol != nullptr &&
                     code->symbol->kind == SymbolKind::Class;
        if (called != nullptr && !code->isStarted && called->facts.waits)
        {
            return true;
        }
        if (isNew || code->isWholeObject)
        {
            for (const Symbol* invariant :
                 getInvariants (isNew ? code->symbol : code->type->symbol))
            {
                if (invariant->facts.waits)
                {
                    return true;
                }
            }
        }
        return false;
    }

    bool
    canWait (const Node* code)
    {
        if (canWaitItself (code))
        {
            return true;
        }
        for (const Node* child = code->firstChild; child != nullptr; child = child->next)
        {
            if (canWait (child))
            {
                return true;
            }
        }
        return false;
    }

    bool
    looksAround (const Node* code)
    {
        // equal arrays can have different room for more elements
        bool isCapacity = code->kind == NodeKind::Member && code->lexeme.text == "capacity" &&
                          code->firstChild->type->is (TypeKind::Slice);
        bool isSingleton = code->kind == NodeKind::Name && getCalled (code) != nullptr;
        // how much memory is left decides about some errors, and only the real class of an
        // exception has its name
        if (isCapacity || isSingleton || code->kind == NodeKind::Locked || catchesErrors (code) ||
            isBuiltinCall (code, "readName") || isBuiltinCall (code, "memoryUsed") ||
            isBuiltinCall (code, "isStopped") || isLinkCall (code) || isSharedCall (code) ||
            (isFunctionCall (code) && code->symbol->facts.looksAround))
        {
            return true;
        }
        for (const Node* child = code->firstChild; child != nullptr; child = child->next)
        {
            if (looksAround (child))
            {
                return true;
            }
        }
        return false;
    }

    namespace
    {
        void
        collectCalls (const Node* node, Symbols& functions)
        {
            if (const Symbol* called = getCalled (node))
            {
                functions.insert (called);
            }
            bool isNew = node->kind == NodeKind::Call && node->symbol != nullptr &&
                         node->symbol->kind == SymbolKind::Class;
            if (isNew || node->isWholeObject)
            {
                for (const Symbol* invariant :
                     getInvariants (isNew ? node->symbol : node->type->symbol))
                {
                    functions.insert (invariant);
                }
            }
            for (const Node* child = node->firstChild; child != nullptr; child = child->next)
            {
                collectCalls (child, functions);
            }
        }

        /** Marks the functions that can come back to themselves, which may go on forever. */
        void
        markCircles (Program& program)
        {
            std::map<const Symbol*, Symbols> calls;
            for (const Symbol* function : program.functions)
            {
                collectCalls (function->node, calls[function]);
                if (canBreakInvariant (function))
                {
                    for (const Symbol* invariant : getInvariants (function->owner))
                    {
                        calls[function].insert (invariant);
                    }
                }
            }
            for (Symbol* function : program.functions)
            {
                Symbols reached;
                std::vector<const Symbol*> open (calls[function].begin (), calls[function].end ());
                while (!open.empty ())
                {
                    const Symbol* next = open.back ();
                    open.pop_back ();
                    if (reached.insert (next).second)
                    {
                        open.insert (open.end (), calls[next].begin (), calls[next].end ());
                    }
                }
                function->facts.mayNotEnd = reached.count (function) != 0;
            }
        }

        /** What a function gets from outside: its parameters, and the singletons that it uses. */
        std::vector<const Symbol*>
        getOuterVariables (const Symbol* function)
        {
            std::vector<const Symbol*> variables (function->parameters.begin (),
                                                  function->parameters.end ());
            variables.insert (variables.end (), function->singletons.begin (),
                              function->singletons.end ());
            return variables;
        }

        /** Keeps what is about the parameters, since nobody else sees the variables of a function. */
        bool
        addParameters (const Symbol* function, const Changes& found, Changes& changes)
        {
            bool isNew = false;
            for (const Symbol* parameter : getOuterVariables (function))
            {
                auto change = found.find (parameter);
                if (change != found.end ())
                {
                    isNew = changes.count (parameter) == 0 || isNew;
                    isNew = changes[parameter].add (change->second) || isNew;
                }
            }
            return isNew;
        }

        /** Adds the parts that a function with '&' at its result hands out. */
        void
        addHandedOut (const Node* node, Changes& changes)
        {
            if (node->kind == NodeKind::Return)
            {
                const Node* place = node->firstChild;
                addPlace (place, Extent::Maximum, changes);
                // a part of what another function hands out
                collectChanges (place, changes);
            }
            for (const Node* child = node->firstChild; child != nullptr; child = child->next)
            {
                addHandedOut (child, changes);
            }
        }

        /** What the caller of a function can change through its result. */
        Changes
        findHandedOut (const Symbol* function)
        {
            Changes changes;
            if (function->handsOut ())
            {
                addHandedOut (getBody (function), changes);
            }
            else if (function->type != nullptr && holdsMutableReferences (function->type))
            {
                for (const Symbol* parameter : function->facts.resultOrigins)
                {
                    if (parameter->isMutable)
                    {
                        changes[parameter].isWhole = true;
                        changes[parameter].extent = Extent::Maximum;
                    }
                }
            }
            return changes;
        }

        /**
         * Whether a value only looks at parameters and constants. Nothing in it can end with an
         * error or call something, so what the prover knows about it holds wherever the function is
         * called.
         */
        bool
        isSimple (const Node* node)
        {
            const Symbol* symbol = node->symbol;
            std::string_view text = node->lexeme.text;
            switch (node->kind)
            {
                case NodeKind::Name:
                    return symbol != nullptr && symbol->maker == nullptr &&
                           (symbol->isParameter || symbol->kind == SymbolKind::EnumValue ||
                            // making the constant could end with an error too
                            (symbol->kind == SymbolKind::Constant &&
                             (!symbol->number.empty () || isSimple (symbol->node->lastChild))));
                case NodeKind::Number:
                case NodeKind::Character:
                case NodeKind::String:
                case NodeKind::True:
                case NodeKind::False:
                case NodeKind::None:
                    return true;
                case NodeKind::Binary:
                    if (text != "and" && text != "or")
                    {
                        return false;
                    }
                    break;
                case NodeKind::Unary:
                    if (text != "not")
                    {
                        return false;
                    }
                    break;
                case NodeKind::Member:
                case NodeKind::Compare:
                case NodeKind::Conditional:
                    break;
                default:
                    return false;
            }
            for (const Node* child = node->firstChild; child != nullptr; child = child->next)
            {
                if (!isSimple (child))
                {
                    return false;
                }
            }
            return true;
        }

        bool
        hasRequires (const Symbol* function)
        {
            const Node* contracts = function->node->firstChild->next->next->next;
            for (const Node* node = contracts->firstChild; node != nullptr; node = node->next)
            {
                if (node->kind == NodeKind::Requires)
                {
                    return true;
                }
            }
            return false;
        }

        /**
         * The value that a function returns if it does nothing else, and that is simple. With a
         * 'requires' it only returns something for some arguments, so nothing is said about it. If
         * it hands out a part that can change, this is what the caller finds there at first.
         */
        const Node*
        findValue (const Symbol* function)
        {
            const Node* statement = getBody (function)->firstChild;
            if (statement == nullptr || statement->next != nullptr ||
                statement->kind != NodeKind::Return || statement->firstChild == nullptr ||
                function->isSingleton || hasRequires (function))
            {
                return nullptr;
            }
            const Node* value = statement->firstChild;
            return value->type == function->type && isSimple (value) && !looksAround (value)
                       ? value
                       : nullptr;
        }

        std::vector<const Node*>
        getOwnContracts (const Symbol* function)
        {
            std::vector<const Node*> contracts;
            const Node* list = function->node->firstChild->next->next->next;
            for (const Node* node = list->firstChild; node != nullptr; node = node->next)
            {
                contracts.push_back (node);
            }
            return contracts;
        }

        /** Only what two of them have both. */
        Changes
        limit (const Changes& changes, const Changes& allowed)
        {
            Changes both;
            for (const auto& [variable, change] : changes)
            {
                auto found = allowed.find (variable);
                if (found == allowed.end ())
                {
                    continue;
                }
                const Change& other = found->second;
                if (change.isWhole || other.isWhole)
                {
                    both[variable] = change.isWhole ? other : change;
                    continue;
                }
                Change part;
                for (const auto& [field, extent] : change.fields)
                {
                    if (other.fields.count (field) != 0)
                    {
                        part.fields.emplace (field, extent);
                    }
                }
                if (!part.fields.empty ())
                {
                    both[variable] = part;
                }
            }
            return both;
        }

        /**
         * What a 'changes only' allows a function, which has it itself or from a function that it
         * replaces.
         */
        Changes
        getAllowed (const Symbol* function, const Symbol* writer, const Node* contract)
        {
            Changes allowed;
            for (const Node* place = contract->firstChild; place != nullptr; place = place->next)
            {
                if (place->kind == NodeKind::TypeName)
                {
                    for (const Symbol* singleton : function->singletons)
                    {
                        if (singleton->type == place->type)
                        {
                            allowed[singleton].isWhole = true;
                            allowed[singleton].extent = Extent::Maximum;
                        }
                    }
                    continue;
                }
                const bool isField = place->kind == NodeKind::Member;
                const Symbol* named = isField ? place->firstChild->symbol : place->symbol;
                auto found =
                    std::find (writer->parameters.begin (), writer->parameters.end (), named);
                const Symbol* parameter =
                    function->parameters[std::size_t (found - writer->parameters.begin ())];
                if (isField)
                {
                    const Symbol* field = parameter->type->symbol->findField (place->lexeme.text);
                    allowed[parameter].fields[field] = Extent::Maximum;
                    continue;
                }
                allowed[parameter].isWhole = true;
                allowed[parameter].extent = Extent::Maximum;
            }
            return allowed;
        }

        /** A change that a limit does not allow. */
        struct Excess
        {
            const Symbol* variable = nullptr;
            const Symbol* field = nullptr; // or all of it
        };

        /** The first change that is not allowed, or one without a variable. */
        Excess
        findExcess (const Symbol* function, const Changes& changes, const Changes& allowed)
        {
            for (const Symbol* variable : getOuterVariables (function))
            {
                auto change = changes.find (variable);
                auto limit = allowed.find (variable);
                if (change == changes.end () || (limit != allowed.end () && limit->second.isWhole))
                {
                    continue;
                }
                if (change->second.isWhole)
                {
                    return {variable, nullptr};
                }
                for (const auto& [field, extent] : change->second.fields)
                {
                    (void)extent;
                    if (limit == allowed.end () || limit->second.fields.count (field) == 0)
                    {
                        return {variable, field};
                    }
                }
            }
            return {};
        }

        std::string
        describe (const Excess& excess)
        {
            const Symbol* variable = excess.variable;
            if (variable->maker != nullptr)
            {
                return "the singleton '" + variable->type->name + "'";
            }
            if (excess.field != nullptr && excess.field == variable->type->symbol->linked)
            {
                return "what links of '" + variable->name + "' lead to";
            }
            return "'" + variable->name +
                   (excess.field == nullptr ? "" : "." + excess.field->name) + "'";
        }

        /** The smallest piece of code that changes what is not allowed. */
        const Node*
        findExcessive (const Symbol* function, const Node* code, const Excess& excess)
        {
            for (const Node* child = code->firstChild; child != nullptr; child = child->next)
            {
                Changes changes;
                collectChanges (child, changes);
                auto change = changes.find (excess.variable);
                if (change != changes.end () &&
                    (excess.field == nullptr ? change->second.isWhole
                                             : change->second.fields.count (excess.field) != 0))
                {
                    return findExcessive (function, child, excess);
                }
            }
            return code;
        }

        /** Compares what a function does with each 'changes only' that is about it. */
        void
        checkChanges (Program& program, const Symbol* function)
        {
            if (function->isAbstract || function->enclosing != nullptr)
            {
                return;
            }
            for (const Symbol* writer = function; writer != nullptr; writer = writer->overridden)
            {
                for (const Node* contract : getOwnContracts (writer))
                {
                    if (contract->kind != NodeKind::ChangesOnly)
                    {
                        continue;
                    }
                    Changes allowed = getAllowed (function, writer, contract);
                    Changes changes;
                    collectChanges (getBody (function), changes);
                    const Instance* instance = contract->instance;
                    const std::string name = instance == writer->node->instance
                                                 ? writer->name
                                                 : instance->source->name; // of an interface
                    while (true)
                    {
                        const Excess excess = findExcess (function, changes, allowed);
                        if (excess.variable == nullptr)
                        {
                            break;
                        }
                        program.diagnostics.push_back (
                            diagnose (findExcessive (function, getBody (function), excess),
                                      "not-allowed-change",
                                      "this changes " + describe (excess) + ", and '" + name +
                                          "' says '" + Program::getSourceLine (contract) + "'"));
                        // look for the others too
                        Change& next = allowed[excess.variable];
                        if (excess.field == nullptr || excess.variable->maker != nullptr)
                        {
                            next.isWhole = true;
                        }
                        else
                        {
                            next.fields[excess.field] = Extent::Maximum;
                        }
                    }
                }
            }
        }

        /**
         * What callers have to expect of a function that others can replace. Whoever does so can do
         * all that the parameters allow, and nobody knows them all.
         */
        bool
        updateVirtual (Symbol* function)
        {
            Facts& facts = function->facts;
            Change all;
            all.isWhole = true;
            all.extent = Extent::Maximum;
            Changes changes;
            for (const Symbol* parameter : function->parameters)
            {
                if (parameter->isMutable)
                {
                    changes[parameter] = all;
                }
            }
            if (function->handsOut ())
            {
                facts.handedOut = changes; // it only hands out a part, and changes nothing itself
                changes.clear ();
            }
            else if (holdsMutableReferences (function->type))
            {
                facts.handedOut = changes;
            }
            for (const Symbol* singleton : function->singletons)
            {
                if (function->changesSingletons && singleton->isMutable)
                {
                    changes[singleton] = all;
                }
            }
            for (const Symbol* writer = function; writer != nullptr; writer = writer->overridden)
            {
                for (const Node* contract : getOwnContracts (writer))
                {
                    if (contract->kind == NodeKind::ChangesOnly)
                    {
                        changes = limit (changes, getAllowed (function, writer, contract));
                    }
                }
            }
            facts.changes = changes;
            facts.changesBeforeException = function->exceptions.empty () ? Changes () : changes;
            // a new object that others can inherit from shares nothing
            bool isNewObject = canBeOpen (function->type) && !function->isReference;
            if (!isNewObject && (function->isReference || !isPlain (function->type) ||
                                 holdsPointers (function->type)))
            {
                for (const Symbol* variable : getOuterVariables (function))
                {
                    facts.resultOrigins.insert (variable);
                }
            }
            bool isNew = !facts.looksAround;
            facts.looksAround = true;
            facts.waits = !isLimited (function, "waits");
            facts.needsWhole = true;
            facts.mayNotEnd = true;
            return isNew;
        }

        bool
        updateFacts (Symbol* function)
        {
            if (function->isVirtual)
            {
                return updateVirtual (function);
            }
            Facts& facts = function->facts;
            facts.value = findValue (function);
            Changes changes;
            collectChanges (getBody (function), changes);
            bool isNew = addParameters (function, changes, facts.changes);
            isNew = addParameters (function, findChangesBeforeException (getBody (function)),
                                   facts.changesBeforeException) ||
                    isNew;

            Symbols origins = ResultFinder ().find (function);
            isNew = isNew || origins.size () != facts.resultOrigins.size ();
            facts.resultOrigins = origins;
            isNew = addParameters (function, findHandedOut (function), facts.handedOut) || isNew;

            if (!facts.looksAround && looksAround (function->node))
            {
                facts.looksAround = true;
                isNew = true;
            }
            if (!facts.waits && canWait (function))
            {
                facts.waits = true;
                isNew = true;
            }
            if (!facts.needsWhole && needsWhole (function->node, checksWhole (function)))
            {
                facts.needsWhole = true;
                isNew = true;
            }
            return isNew;
        }

        std::string
        describe (const Symbol* function, const Changes& changes)
        {
            std::string text;
            auto add = [&] (const std::string& name)
            { text += (text.empty () ? "" : ", ") + name; };
            for (const Symbol* parameter : getOuterVariables (function))
            {
                auto found = changes.find (parameter);
                if (found == changes.end ())
                {
                    continue;
                }
                const Change& change = found->second;
                auto addArray = [&] (const std::string& name, const Type* type, Extent extent)
                {
                    bool isArray = type->is (TypeKind::Slice);
                    add (name + (isArray && extent == Extent::Elements ? "[...]" : ""));
                    if (type->isCapped && extent == Extent::Maximum)
                    {
                        add (name + ".maxLength");
                    }
                };
                if (change.isWhole)
                {
                    addArray (parameter->name, parameter->type, change.extent);
                    continue;
                }
                for (const Symbol* field : parameter->type->symbol->fields)
                {
                    auto part = change.fields.find (field);
                    if (part != change.fields.end ())
                    {
                        addArray (parameter->name + "." + field->name, field->type, part->second);
                    }
                }
                const Symbol* linked = parameter->type->symbol->linked;
                if (linked != nullptr && change.fields.count (linked) != 0)
                {
                    add ("what links of " + parameter->name + " lead to");
                }
            }
            return text.empty () ? "nothing" : text;
        }
    }

    void
    findFacts (Program& program)
    {
        markCircles (program);
        for (Symbol* symbol : program.classes)
        {
            if (isContextType (symbol->type))
            {
                symbol->linked = program.addSymbol (SymbolKind::Variable, "linked", symbol->node);
            }
        }
        // functions can call each other in circles, so go on until nothing is new
        bool isNew = true;
        while (isNew)
        {
            isNew = false;
            for (Symbol* function : program.functions)
            {
                isNew = updateFacts (function) || isNew;
            }
        }
        // whether a loop has an end depends on what the calls in it change
        isNew = true;
        while (isNew)
        {
            isNew = false;
            for (Symbol* function : program.functions)
            {
                if (!function->facts.mayNotEnd && mayNotEnd (function->node))
                {
                    function->facts.mayNotEnd = true;
                    isNew = true;
                }
            }
        }
        for (const Symbol* function : program.functions)
        {
            checkChanges (program, function);
        }
    }

    bool
    canWait (const Symbol* function)
    {
        if (canBreakInvariant (function))
        {
            for (const Symbol* invariant : getInvariants (function->owner))
            {
                if (invariant->facts.waits)
                {
                    return true;
                }
            }
        }
        return canWait (function->node);
    }

    /** Says what a function can wait for, if it can wait. */
    static std::string
    describeWaiting (const Symbol* function)
    {
        if (function->isVirtual)
        {
            return function->facts.waits ? "can wait, since it does not say 'never waits'\n" : "";
        }
        std::set<std::string> reasons;
        std::function<void (const Node*)> add = [&] (const Node* node)
        {
            if (node->kind == NodeKind::Locked)
            {
                if (canWaitItself (node))
                {
                    reasons.insert ("for a lock");
                }
            }
            else if (node->kind == NodeKind::Get || node->kind == NodeKind::Join)
            {
                reasons.insert ("for a task");
            }
            else if (isSharedCall (node))
            {
                if (canWaitItself (node))
                {
                    reasons.insert (usesShared (node) ? "for another task that uses the queue"
                                                      : "for some time");
                }
            }
            else if (canWaitItself (node))
            {
                const Symbol* called = getCalled (node);
                reasons.insert (called != nullptr && called->facts.waits ? "in " + called->name
                                                                         : "in an invariant");
            }
            for (const Node* child = node->firstChild; child != nullptr; child = child->next)
            {
                add (child);
            }
        };
        add (function->node);
        if (reasons.empty () && function->facts.waits)
        {
            reasons.insert ("in an invariant");
        }
        for (const Symbol* singleton : function->singletons)
        {
            reasons.insert ("until another task has made " + singleton->type->name);
        }
        std::string text;
        for (const std::string& reason : reasons)
        {
            text += (text.empty () ? "can wait " : ", ") + reason;
        }
        return text.empty () ? text : text + '\n';
    }

    std::string
    describeFacts (const Symbol* function, bool hasProofs, bool isForOthers)
    {
        std::ostringstream out;
        const Facts& facts = function->facts;
        if (function->overridden != nullptr)
        {
            out << "replaces " << function->overridden->name << '\n';
        }
        for (const Symbol* other : function->callers)
        {
            out << "is also called through " << other->name << '\n';
        }
        if (function->owner != nullptr && function->owner->isInterface)
        {
            out << "has no body, so each class with this interface has to have it\n";
            if (!function->owner->isUsed)
            {
                return out.str (); // nobody calls it without knowing the class
            }
        }
        else if (function->isVirtual)
        {
            out << (function->isAbstract ? "has no body, so other classes have to write it\n"
                                         : "can be replaced by other classes\n");
        }
        out << "changes " << describe (function, facts.changes) << '\n';
        for (const Symbol* singleton : function->singletons)
        {
            out << "uses the singleton " << singleton->name << '\n';
        }
        for (const Symbol* parameter : function->parameters)
        {
            if (function->isVirtual)
            {
                continue;
            }
            if (parameter->getsNewMemory)
            {
                out << "makes memory for " << parameter->name << '\n';
            }
            bool isFirst = true;
            for (const Symbol* other : function->parameters)
            {
                if (parameter->kept.count (other) != 0)
                {
                    out << (isFirst ? "keeps " : ", ") << other->name;
                    isFirst = false;
                }
            }
            if (!isFirst)
            {
                out << " in " << parameter->name << '\n';
            }
        }
        auto addVariables = [&] (const char* text, const Symbols& variables)
        {
            bool isFirst = true;
            for (const Symbol* variable : getOuterVariables (function))
            {
                if (variables.count (variable) != 0 && !function->isVirtual)
                {
                    out << (isFirst ? text : ", ") << variable->name;
                    isFirst = false;
                }
            }
            out << (isFirst ? "" : "\n");
        };
        addVariables ("counts texts or arrays of ", facts.counted);
        addVariables ("gets or frees memory of ", facts.refilled);
        addVariables ("lets a task get or free memory of ", facts.lent);
        addVariables ("can replace ", facts.replaced);
        if (!facts.handedOut.empty ())
        {
            out << "lets the caller change " << describe (function, facts.handedOut) << '\n';
        }
        if (!function->exceptions.empty ())
        {
            std::set<std::string> names;
            for (const auto& exception : function->exceptions)
            {
                std::string name = exception.first.describe ();
                name.erase (std::remove (name.begin (), name.end (), '\''), name.end ());
                names.insert (name);
            }
            out << "can throw";
            for (const std::string& name : names)
            {
                out << (name == *names.begin () ? " " : ", ") << name;
            }
            out << ", after changing " << describe (function, facts.changesBeforeException) << '\n';
        }
        if (holdsPointers (function->type) || function->isReference ||
            holdsReferences (function->type))
        {
            out << "result refers to ";
            bool isFirst = true;
            for (const Symbol* parameter : getOuterVariables (function))
            {
                if (facts.resultOrigins.count (parameter) != 0)
                {
                    out << (isFirst ? "" : ", ") << parameter->name;
                    isFirst = false;
                }
            }
            out << (isFirst ? "nothing else" : "") << '\n';
        }
        out << (function->allocates ? "allocates memory\n" : "")
            << (function->prints ? "prints\n" : "")
            << (facts.looksAround ? "depends on more than its arguments\n" : "")
            << (facts.mayNotEnd ? "may run forever\n" : "") << describeWaiting (function);
        if (facts.value != nullptr && !isForOthers)
        {
            out << (function->enclosing != nullptr
                        ? "is known to be: " + Program::getLambdaText (function)
                        : "is known in its module to be: " + Program::getSourceLine (facts.value))
                << '\n';
        }
        auto addClasses = [&] (const char* text, const std::set<const Symbol*, ByName>& classes)
        {
            for (const Symbol* symbol : classes)
            {
                out << (symbol == *classes.begin () ? text : ", ") << symbol->name;
            }
            out << (classes.empty () ? "" : "\n");
        };
        if (hasProofs)
        {
            addClasses ("expects no broken ", facts.needed);
            addClasses ("can hand out a broken ", facts.handsOutBroken);
        }
        if (hasProofs && !facts.error.empty ())
        {
            out << "can stop with an error: " << facts.error << '\n';
        }
        return out.str ();
    }

    BlockFacts
    findBlockFacts (const Symbol* function, const Node* block)
    {
        CountFinder finder;
        finder.findInBlock (function, block);
        return {finder.counted, finder.refilled};
    }

    void
    findCounted (Program& program)
    {
        for (Symbol* function : program.functions)
        {
            for (const Symbol* variable : getOuterVariables (function))
            {
                // nobody knows what those do that replace it
                if (function->isVirtual && holdsPointers (variable->type))
                {
                    function->facts.counted.insert (variable);
                    function->facts.outside.insert (variable);
                    if (variable->isMutable)
                    {
                        function->facts.refilled.insert (variable);
                        if (holdsContext (variable->type))
                        {
                            function->facts.lent.insert (variable);
                            function->facts.replaced.insert (variable);
                        }
                    }
                }
            }
        }
        bool isNew = true;
        while (isNew)
        {
            isNew = false;
            for (Symbol* function : program.functions)
            {
                if (function->isVirtual)
                {
                    continue;
                }
                CountFinder finder;
                finder.find (function);
                Facts& facts = function->facts;
                isNew = isNew || finder.counted.size () != facts.counted.size () ||
                        finder.refilled.size () != facts.refilled.size () ||
                        finder.outside.size () != facts.outside.size () ||
                        finder.lent.size () != facts.lent.size () ||
                        finder.replaced.size () != facts.replaced.size ();
                facts.counted = finder.counted;
                facts.refilled = finder.refilled;
                facts.outside = finder.outside;
                facts.lent = finder.lent;
                facts.replaced = finder.replaced;
            }
        }
    }

    std::string
    describeClass (const Symbol* symbol, bool isForOthers)
    {
        if (symbol->isException || (symbol->fields.empty () && !symbol->isInterface))
        {
            return ""; // nobody needs an object of it
        }
        const std::string reason = getUnshared (symbol);
        if (isForOthers && !reason.empty ())
        {
            return "cannot be '@shared'\n"; // the reason can be something private
        }
        return reason.empty () ? "can be '@shared'\n"
                               : "cannot be '@shared', since " + reason + '\n';
    }

    void
    printFacts (std::ostream& out, const Program& program, bool hasProofs)
    {
        for (const Symbol* symbol : program.classes)
        {
            const std::string fact = describeClass (symbol);
            if (!fact.empty () && symbol->node->tree->getModule () == program.getModule ())
            {
                out << symbol->name << "\n    " << fact;
            }
        }
        for (const Symbol* function : program.functions)
        {
            out << function->name << '\n';
            std::istringstream facts (describeFacts (function, hasProofs));
            for (std::string fact; std::getline (facts, fact);)
            {
                out << "    " << fact << '\n';
            }
        }
    }
}
