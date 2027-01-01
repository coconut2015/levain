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
#include "broken_objects.hpp"

#include <algorithm>

namespace levain
{
    namespace
    {
        typedef BrokenObjects::Classes Classes;

        /** The class that has the mark for a broken object, or nothing if there is no invariant. */
        const Symbol*
        getHighest (const Symbol* symbol)
        {
            const Symbol* highest = nullptr;
            for (; symbol != nullptr; symbol = symbol->base)
            {
                highest = symbol->invariant != nullptr ? symbol : highest;
            }
            return highest;
        }

        bool
        add (const Classes& more, Classes& classes)
        {
            std::size_t count = classes.size ();
            classes.insert (more.begin (), more.end ());
            return count != classes.size ();
        }

        /** Whether a value of one class or interface can be an object of another class. */
        bool
        canBe (const Symbol* symbol, const Symbol* other)
        {
            for (; other != nullptr; other = other->base)
            {
                if (other == symbol || (symbol->isInterface && hasInterface (other, symbol)))
                {
                    return true;
                }
            }
            return false;
        }

        /** The functions that one node runs, also the invariants that nobody calls. */
        std::vector<const Symbol*>
        getAllCalled (const Node* node)
        {
            std::vector<const Symbol*> functions;
            bool isNew = node->kind == NodeKind::Call && node->symbol != nullptr &&
                         node->symbol->kind == SymbolKind::Class;
            if (isNew || node->isWholeObject)
            {
                functions = getInvariants (isNew ? node->symbol : node->type->symbol);
            }
            if (const Symbol* called = getCalled (node))
            {
                functions.push_back (called);
            }
            return functions;
        }

        /** Whether the block of a 'try' keeps it to itself that an object is broken. */
        bool
        keepsBroken (const Node* statement)
        {
            const Node* part = keepsErrors (statement) ? statement->firstChild : nullptr;
            for (; part != nullptr; part = part->next)
            {
                if (catchesErrors (part) &&
                    (getErrorKinds (part->firstChild->symbol) & BROKEN_OBJECT_ERROR) != 0)
                {
                    return true;
                }
            }
            return false;
        }

        /**
         * Calls something for each function that a piece of code runs itself, or only for those
         * whose errors about broken objects get out of it.
         */
        template <class Visitor>
        void
        visitCalled (const Node* code, bool isOnlyUncaught, const Visitor& visitor)
        {
            for (const Symbol* called : getAllCalled (code))
            {
                visitor (called);
            }
            const Node* child = code->firstChild;
            if (isOnlyUncaught && keepsBroken (code) && !canWait (child))
            {
                child = child->next; // after the block
            }
            for (; child != nullptr; child = child->next)
            {
                visitCalled (child, isOnlyUncaught, visitor);
            }
        }

        template <class Visitor>
        void
        visitCalled (const Symbol* function, bool isOnlyUncaught, const Visitor& visitor)
        {
            visitCalled (function->node, isOnlyUncaught, visitor);
            for (const Node* contract : getContracts (function))
            {
                // also of the functions that this one replaces
                visitCalled (contract, isOnlyUncaught, visitor);
            }
            if (canBreakInvariant (function))
            {
                for (const Symbol* invariant : getInvariants (function->owner))
                {
                    visitor (invariant);
                }
            }
        }

        /**
         * The fields of the own object that some code looks at.
         *
         * @return  false if it also uses the whole object, and so perhaps all of them
         */
        bool
        collectFields (const Node* code, std::set<std::string_view>& fields)
        {
            for (const Node* child = code->firstChild; child != nullptr; child = child->next)
            {
                if (child->kind == NodeKind::Name && child->symbol != nullptr &&
                    child->symbol->name == "this")
                {
                    if (code->kind != NodeKind::Member)
                    {
                        return false;
                    }
                    fields.insert (code->lexeme.text);
                }
                if (!collectFields (child, fields))
                {
                    return false;
                }
            }
            return true;
        }
    }

    BrokenObjects::BrokenObjects (Program& program)
        : m_program (program)
    {
        if (std::none_of (program.classes.begin (), program.classes.end (),
                          [] (const Symbol* symbol) { return symbol->invariant != nullptr; }))
        {
            return;
        }
        std::map<const Symbol*, Classes> expected;
        for (Symbol* function : program.functions)
        {
            expected[function] = findExpected (function);
            if (function->isVirtual)
            {
                // whoever replaces it can need all that it gets
                function->facts.needed = expected[function];
            }
            else if (checksWhole (function))
            {
                function->facts.needed.insert (getHighest (function->owner));
            }
        }
        // functions can call each other in circles, so go on until nothing is new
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
                const Classes& known = expected[function];
                visitCalled (function, true,
                             [&] (const Symbol* called)
                             {
                                 for (const Symbol* symbol : Classes (called->facts.needed))
                                 {
                                     // what it does not get from its caller is its own matter
                                     isNew = (known.count (symbol) != 0 &&
                                              function->facts.needed.insert (symbol).second) ||
                                             isNew;
                                 }
                             });
            }
        }
    }

    /** The classes whose objects a function can get from its caller, and expect to be whole. */
    Classes
    BrokenObjects::findExpected (const Symbol* function)
    {
        Classes classes;
        for (const Symbol* parameter : function->parameters)
        {
            if (parameter == function->parameters[0] && worksIfBroken (function))
            {
                addInside (function->owner, classes); // not the object itself
            }
            else if (parameter->type != nullptr)
            {
                addContained (parameter->type, classes);
            }
        }
        return classes;
    }

    /** All classes that an object can be of if only one class or interface is known. */
    std::vector<const Symbol*>
    BrokenObjects::getKinds (const Symbol* symbol) const
    {
        std::vector<const Symbol*> kinds;
        for (const Symbol* other : m_program.classes)
        {
            if (!other->isInterface && canBe (symbol, other))
            {
                kinds.push_back (other);
            }
        }
        return kinds;
    }

    /** The classes of the objects that an object of a class or interface can have, and its own. */
    const Classes&
    BrokenObjects::getContained (const Symbol* symbol)
    {
        auto [found, isNew] = m_contained.try_emplace (symbol);
        if (!isNew)
        {
            return found->second;
        }
        // classes can contain each other, so this goes through all of them by itself
        Classes& classes = found->second;
        std::set<const Symbol*> seen;
        std::vector<const Symbol*> open = {symbol};
        while (!open.empty ())
        {
            const Symbol* next = open.back ();
            open.pop_back ();
            if (!seen.insert (next).second)
            {
                continue;
            }
            for (const Symbol* kind : getKinds (next))
            {
                if (const Symbol* highest = getHighest (kind))
                {
                    classes.insert (highest);
                }
                if (isContextType (kind->type))
                {
                    for (const Symbol* linked : m_program.getLinked ())
                    {
                        open.push_back (linked);
                    }
                }
                for (const Symbol* field : kind->fields)
                {
                    const Type* type = field->type;
                    while (type != nullptr && type->element != nullptr)
                    {
                        type = type->element;
                    }
                    if (type != nullptr && type->is (TypeKind::Class))
                    {
                        open.push_back (type->symbol);
                    }
                }
            }
        }
        return classes;
    }

    void
    BrokenObjects::addContained (const Type* type, Classes& classes)
    {
        while (type != nullptr && type->element != nullptr)
        {
            type = type->element;
        }
        if (type != nullptr && type->is (TypeKind::Class))
        {
            add (getContained (type->symbol), classes);
        }
    }

    /** The same as for a class, but without the object itself. */
    void
    BrokenObjects::addInside (const Symbol* symbol, Classes& classes)
    {
        for (const Symbol* kind : getKinds (symbol))
        {
            for (const Symbol* field : kind->fields)
            {
                addContained (field->type, classes);
            }
        }
    }

    Classes
    BrokenObjects::findSources (const Symbol* function)
    {
        Classes sources;
        if (m_broken.empty ())
        {
            return sources;
        }
        for (const Symbol* singleton : function->singletons)
        {
            addContained (singleton->type, sources);
        }
        if (worksIfBroken (function))
        {
            for (const Symbol* kind : getKinds (function->owner))
            {
                if (const Symbol* highest = getHighest (kind))
                {
                    sources.insert (highest);
                }
            }
        }
        visitCalled (function, false, [&] (const Symbol* called)
                     { add (called->facts.handsOutBroken, sources); });
        addLent (function->node, sources);
        return sources;
    }

    /**
     * What a task can leave broken, for which the program goes on, since it was only stopped. And
     * what comes out of a queue, which can be a copy of a broken object.
     */
    void
    BrokenObjects::addLent (const Node* code, Classes& sources)
    {
        if (code->kind == NodeKind::Start && code->firstChild->symbol->facts.waits)
        {
            for (const Symbol* parameter : code->firstChild->symbol->parameters)
            {
                if (parameter->isMutable)
                {
                    addContained (parameter->type, sources);
                }
            }
        }
        if (isSharedCall (code))
        {
            addContained (code->type, sources);
        }
        for (const Node* child = code->firstChild; child != nullptr; child = child->next)
        {
            addLent (child, sources);
        }
    }

    void
    BrokenObjects::addChanged (const Node* code, Classes& sources)
    {
        Changes changes;
        collectChanges (code, changes);
        for (const auto& [variable, change] : changes)
        {
            addContained (variable->type, sources);
        }
    }

    const Symbol*
    BrokenObjects::findBroken (const Classes& needed, const Classes& sources) const
    {
        for (const Symbol* symbol : needed)
        {
            if (sources.count (symbol) != 0 && m_broken.count (symbol) != 0)
            {
                return symbol;
            }
        }
        return nullptr;
    }

    const Symbol*
    BrokenObjects::findNeeded (const Node* node, const Classes& sources) const
    {
        for (const Symbol* called : getAllCalled (node))
        {
            if (const Symbol* found = findBroken (called->facts.needed, sources))
            {
                return found;
            }
        }
        return nullptr;
    }

    const Symbol*
    BrokenObjects::findNeededAtEnd (const Symbol* function, const Classes& sources) const
    {
        if (canBreakInvariant (function))
        {
            for (const Symbol* invariant : getInvariants (function->owner))
            {
                if (const Symbol* found = findBroken (invariant->facts.needed, sources))
                {
                    return found;
                }
            }
        }
        return nullptr;
    }

    bool
    BrokenObjects::canHaveError (const Symbol* function) const
    {
        const auto& errors = function->facts.errorsByKind;
        return function->allocates ||
               std::any_of (errors.begin (), errors.end (),
                            [] (const auto& error) { return !error.second.empty (); });
    }

    /** Whether an error can end a function while the invariants of its object do not hold. */
    bool
    BrokenObjects::canBreak (const Symbol* function, const Symbol* highest)
    {
        bool isStopped = canHaveError (function) || function->facts.waits;
        for (const Symbol* symbol : function->facts.needed)
        {
            // with a broken argument it stops too, but with a broken object it does not start
            isStopped = isStopped || (symbol != highest && m_broken.count (symbol) != 0);
        }
        if (!isStopped)
        {
            return false;
        }
        std::set<std::string_view> fields;
        for (const Symbol* kind : getKinds (highest))
        {
            for (const Symbol* invariant : getInvariants (kind))
            {
                for (const Symbol* symbol : invariant->facts.needed)
                {
                    if (symbol != highest && m_broken.count (symbol) != 0)
                    {
                        return true; // a broken part is enough
                    }
                }
                for (const Node* contract : getContracts (invariant))
                {
                    if (!collectFields (contract, fields))
                    {
                        return true;
                    }
                }
            }
        }
        auto found = function->facts.changes.find (function->parameters[0]);
        if (found == function->facts.changes.end ())
        {
            return false;
        }
        return found->second.isWhole ||
               std::any_of (found->second.fields.begin (), found->second.fields.end (),
                            [&] (const auto& field)
                            { return fields.count (field.first->name) != 0; });
    }

    bool
    BrokenObjects::update ()
    {
        bool isNew = false;
        for (Symbol* function : m_program.functions)
        {
            const Symbol* highest =
                canBreakInvariant (function) ? getHighest (function->owner) : nullptr;
            if (highest != nullptr && m_broken.count (highest) == 0 && canBreak (function, highest))
            {
                m_broken[highest] = function;
                isNew = true;
            }
        }
        if (m_broken.empty ())
        {
            return isNew;
        }
        for (Symbol* function : m_program.functions)
        {
            Classes out;
            addContained (function->type, out);
            // whoever calls it also uses its singletons, so those are not handed out
            for (const Changes* changes : {&function->facts.changes, &function->facts.handedOut})
            {
                for (const auto& [variable, change] : *changes)
                {
                    if (variable->maker == nullptr)
                    {
                        addContained (variable->type, out);
                    }
                }
            }
            for (const auto& [exception, way] : function->exceptions)
            {
                add (getContained (exception.symbol), out);
            }
            // whoever replaces a function can use singletons of its own
            Classes sources = function->isVirtual ? out : findSources (function);
            for (const Symbol* symbol : out)
            {
                if (m_broken.count (symbol) != 0 && sources.count (symbol) != 0)
                {
                    isNew = function->facts.handsOutBroken.insert (symbol).second || isNew;
                }
            }
        }
        return isNew;
    }

    void
    BrokenObjects::finish ()
    {
        for (Symbol* function : m_program.functions)
        {
            Classes& needed = function->facts.needed;
            for (auto symbol = needed.begin (); symbol != needed.end ();)
            {
                symbol = m_broken.count (*symbol) == 0 ? needed.erase (symbol) : std::next (symbol);
            }
        }
    }

    std::string
    BrokenObjects::describe (const Symbol* symbol) const
    {
        const Symbol* function = m_broken.at (symbol);
        return "an earlier error in '" + function->name + "' can have left a '" +
               function->owner->name + "' broken";
    }
}
