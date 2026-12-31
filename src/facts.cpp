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

        /** Whether a value has something for which memory can be freed when it is put back. */
        bool
        isReplacedType (const Type* type)
        {
            return holdsPointers (type) || canBeOpen (type) || type->is (TypeKind::Optional);
        }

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
                if (node->kind == NodeKind::Transaction)
                {
                    visitTransaction (node);
                    return;
                }
                visitChildren (node);
                if (node->kind == NodeKind::Throw)
                {
                    addException ();
                }
                const Symbol* called = getCalled (node);
                if (called != nullptr && !called->exceptions.empty ())
                {
                    addException ();
                    addArguments (node, called->facts.changesBeforeException, atException);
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

            // all that the block can change is put back before anybody can see it
            void
            visitTransaction (const Node* node)
            {
                ExceptionFinder inside;
                inside.visit (node->lastChild);
                if (inside.canThrow)
                {
                    addException ();
                }
                collectChanges (node->lastChild, m_changes);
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
                    isSliceCall (node) || isReferring || takesOut (node))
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
                        }
                    }
                }
            }

        private:
            /** Whether a value has no other place, so C++ moves it. What is in it is counted
             * already. */
            static bool
            isNew (const Node* value)
            {
                return value->kind == NodeKind::Array || value->kind == NodeKind::Conditional ||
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

            /** Something that a value refers to is counted, also if the value itself is new. */
            void
            countInside (const Node* value)
            {
                if (!holdsPointers (value->type) && !holdsReferences (value->type))
                {
                    return; // a number has no counter
                }
                Symbols more = originsOfPlace (value);
                counted.insert (more.begin (), more.end ());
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
                if (symbol->isParameter || symbol->maker != nullptr)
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

            /** Whoever has a place gets the memory for it. */
            void
            refill (const Node* place)
            {
                Symbols more = ownersOf (place);
                refilled.insert (more.begin (), more.end ());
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
                        break;
                    case NodeKind::Return:
                        if (!function->isReference)
                        {
                            count (node->firstChild);
                        }
                        break;
                    case NodeKind::Array:
                        countAll (node->firstChild);
                        break;
                    case NodeKind::Conditional:
                        countAll (node->firstChild->next);
                        break;
                    case NodeKind::Call:
                    case NodeKind::Name:
                        findInCall (node);
                        break;
                    case NodeKind::Places:
                        // the copy counts texts, and takes the place of what is there
                        for (const Node* place = node->firstChild; place != nullptr;
                             place = place->next)
                        {
                            if (holdsPointers (place->type))
                            {
                                countInside (place);
                                refill (place);
                            }
                        }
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
                    if (called->facts.counted.count (parameter) != 0)
                    {
                        countInside (value);
                    }
                    if ((canChange && isPlain (parameter->type)) || value->type != parameter->type)
                    {
                        count (value);
                    }
                    if (called->facts.refilled.count (parameter) != 0)
                    {
                        refill (value);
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

    void
    collectOwnPutBack (const Node* node, bool isReplaced, Changes& changes)
    {
        const Symbol* called = getCalled (node);
        if (called != nullptr)
        {
            const Facts& facts = called->facts;
            addArguments (node, isReplaced ? facts.replaced : facts.putBack, changes);
        }
        if (node->kind != NodeKind::Places)
        {
            return;
        }
        for (const Node* place = node->firstChild; place != nullptr; place = place->next)
        {
            const Type* type = place->type;
            bool isObject = place->kind == NodeKind::Name && type->is (TypeKind::Class);
            // what others add to a class can have texts and arrays that nobody sees here
            if (!isReplaced || (!isObject && isReplacedType (type)) || (isObject && isOpen (type)))
            {
                addPlace (place, Extent::Maximum, changes);
            }
            else if (isObject)
            {
                for (const Symbol* field : type->symbol->fields)
                {
                    if (!field->isReference && isReplacedType (field->type))
                    {
                        changes[place->symbol].fields[field] = Extent::Maximum;
                    }
                }
            }
        }
    }

    void
    collectPutBack (const Node* code, bool isReplaced, Changes& changes)
    {
        collectOwnPutBack (code, isReplaced, changes);
        for (const Node* child = code->firstChild; child != nullptr; child = child->next)
        {
            collectPutBack (child, isReplaced, changes);
        }
    }

    std::set<const Symbol*>
    findClosed (const Node* node)
    {
        std::set<const Symbol*> closed;
        const Symbol* called = getCalled (node);
        if (called == nullptr)
        {
            return closed;
        }
        for (const Symbol* symbol : called->facts.closed)
        {
            if (symbol->maker != nullptr)
            {
                closed.insert (symbol);
            }
        }
        if (node->kind == NodeKind::Name)
        {
            return closed;
        }
        const Node* argument = node->firstChild->next;
        for (const Symbol* parameter : called->parameters)
        {
            const Node* root = getRoot (valueOf (argument));
            if (root != nullptr && called->facts.closed.count (parameter) != 0)
            {
                closed.insert (root->symbol);
            }
            argument = argument->next;
        }
        return closed;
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
        if (code->kind == NodeKind::While ||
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
    looksAround (const Node* code)
    {
        // equal arrays can have different room for more elements
        bool isCapacity = code->kind == NodeKind::Member && code->lexeme.text == "capacity" &&
                          code->firstChild->type->is (TypeKind::Slice);
        bool isSingleton = code->kind == NodeKind::Name && getCalled (code) != nullptr;
        // how much memory is left decides about some errors
        if (isCapacity || isSingleton || catchesErrors (code) ||
            isBuiltinCall (code, "memoryUsed") ||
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

        /** Finds the variables from outside of a function that some code in it closes. */
        class CloseFinder : private ResultFinder
        {
        public:
            Symbols closed;

            void
            find (const Symbol* function)
            {
                follow (function);
                visitCalls (getBody (function));
            }

        private:
            void
            visitCalls (const Node* node)
            {
                for (const Symbol* symbol : findClosed (node))
                {
                    if (symbol->maker != nullptr)
                    {
                        closed.insert (symbol);
                    }
                    // also what an object refers to, or a loop goes through
                    for (const Symbol* origin : m_origins[symbol])
                    {
                        if (holdsCloseable (origin->type) || holdsReferences (origin->type))
                        {
                            closed.insert (origin);
                        }
                    }
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    visitCalls (child);
                }
            }
        };

        /**
         * Adds the fields of its object that a function reads, also in others that get the object.
         */
        void
        addRead (const Symbol* function, const Node* node, Symbols& read, Symbols& seen)
        {
            const Symbol* object = function->parameters[0];
            const Node* first = node->firstChild;
            if (node->kind == NodeKind::Member && first->kind == NodeKind::Name &&
                first->symbol == object)
            {
                read.insert (object->type->symbol->findField (node->lexeme.text));
                return;
            }
            const Symbol* called = getCalled (node);
            bool isOwnCall = called != nullptr && node->kind == NodeKind::Call &&
                             !called->isVirtual && !called->parameters.empty () &&
                             called->parameters[0]->type == object->type;
            for (const Node* child = first; child != nullptr; child = child->next)
            {
                if (called != nullptr && node->kind == NodeKind::Call && child == first)
                {
                    continue; // the name of the function
                }
                const Node* value = valueOf (child);
                bool isObject = value->kind == NodeKind::Name && value->symbol == object;
                if (!isObject)
                {
                    addRead (function, child, read, seen);
                }
                else if (isOwnCall && child == first->next)
                {
                    if (seen.insert (called).second)
                    {
                        addRead (called, getBody (called), read, seen);
                    }
                }
                else
                {
                    const std::vector<Symbol*>& fields = object->type->symbol->fields;
                    read.insert (fields.begin (), fields.end ());
                }
            }
        }

        /** Finds what a function can close, and what it can put back. */
        bool
        updateOutside (Symbol* function)
        {
            Facts& facts = function->facts;
            bool isNew = false;
            Symbols closed = facts.closed;
            Changes putBack;
            Changes replaced;
            if (function->isVirtual)
            {
                Change all;
                all.isWhole = true;
                all.extent = Extent::Maximum;
                for (const Symbol* parameter : function->parameters)
                {
                    if (!parameter->isMutable)
                    {
                        continue;
                    }
                    putBack[parameter] = all;
                    replaced[parameter] = all;
                    if (holdsCloseable (parameter->type) ||
                        holdsMutableReferences (parameter->type))
                    {
                        closed.insert (parameter);
                    }
                }
                for (const Symbol* singleton : function->singletons)
                {
                    if (!function->changesSingletons || !singleton->isMutable)
                    {
                        continue;
                    }
                    putBack[singleton] = all;
                    replaced[singleton] = all;
                    if (holdsCloseable (singleton->type))
                    {
                        closed.insert (singleton);
                    }
                }
            }
            else
            {
                collectPutBack (getBody (function), false, putBack);
                collectPutBack (getBody (function), true, replaced);
                CloseFinder finder;
                finder.find (function);
                closed.insert (finder.closed.begin (), finder.closed.end ());
            }
            bool isOne = function->owner != nullptr && function->enclosing == nullptr &&
                         !function->node->isStatic && isCloseable (function->owner->type);
            if (isOne && function->node->lexeme.text == CLOSE_NAME)
            {
                closed.insert (function->parameters[0]);
            }
            if (isOne && function->node->lexeme.text == "isClosed" && !function->isAbstract)
            {
                facts.closedBy.clear ();
                Symbols seen{function};
                addRead (function, getBody (function), facts.closedBy, seen);
            }
            isNew = closed.size () != facts.closed.size ();
            facts.closed = closed;
            isNew = addParameters (function, putBack, facts.putBack) || isNew;
            return addParameters (function, replaced, facts.replaced) || isNew;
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
         * 'requires' it only returns something for some arguments, so nothing is said about it.
         */
        const Node*
        findValue (const Symbol* function)
        {
            const Node* statement = getBody (function)->firstChild;
            if (statement == nullptr || statement->next != nullptr ||
                statement->kind != NodeKind::Return || statement->firstChild == nullptr ||
                function->handsOut () || function->isSingleton || hasRequires (function))
            {
                return nullptr;
            }
            const Node* value = statement->firstChild;
            return value->type == function->type && isSimple (value) && !looksAround (value)
                       ? value
                       : nullptr;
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
            }
            return text.empty () ? "nothing" : text;
        }
    }

    void
    findFacts (Program& program)
    {
        markCircles (program);
        // functions can call each other in circles, so go on until nothing is new
        bool isNew = true;
        while (isNew)
        {
            isNew = false;
            for (Symbol* function : program.functions)
            {
                isNew = updateFacts (function) || isNew;
                isNew = updateOutside (function) || isNew;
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
            if (parameter->keepsMemory && !function->isVirtual)
            {
                out << "keeps memory in " << parameter->name << '\n';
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
        if (!facts.closed.empty ())
        {
            Changes closed;
            for (const Symbol* symbol : facts.closed)
            {
                closed[symbol].isWhole = true;
            }
            out << "can close " << describe (function, closed) << '\n';
        }
        if (!facts.putBack.empty () && !function->isVirtual)
        {
            out << "can put back " << describe (function, facts.putBack) << '\n';
        }
        if (!facts.replaced.empty () && !function->isVirtual)
        {
            out << "can replace " << describe (function, facts.replaced) << '\n';
        }
        if (!facts.closedBy.empty ())
        {
            Changes read;
            for (const Symbol* field : facts.closedBy)
            {
                read[function->parameters[0]].fields[field] = Extent::Length;
            }
            out << "looks at " << describe (function, read) << '\n';
        }
        out << (function->allocates ? "allocates memory\n" : "")
            << (function->prints ? "prints\n" : "")
            << (facts.looksAround ? "depends on more than its arguments\n" : "")
            << (facts.mayNotEnd ? "may run forever\n" : "");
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
                    if (variable->isMutable)
                    {
                        function->facts.refilled.insert (variable);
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
                        finder.refilled.size () != facts.refilled.size ();
                facts.counted = finder.counted;
                facts.refilled = finder.refilled;
            }
        }
    }

    void
    printFacts (std::ostream& out, const Program& program, bool hasProofs)
    {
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
