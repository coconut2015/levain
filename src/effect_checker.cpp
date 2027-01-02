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
#include "program.hpp"

#include <algorithm>

namespace levain
{
    namespace
    {
        bool
        isCallOf (const Node* node, SymbolKind kind)
        {
            return node->kind == NodeKind::Call && node->symbol != nullptr &&
                   node->symbol->kind == kind;
        }

        class EffectChecker
        {
        public:
            explicit EffectChecker (Program& program)
                : m_program (program)
            {
            }

            void
            check ()
            {
                for (Symbol* symbol : m_program.classes)
                {
                    if (isAnyException (symbol))
                    {
                        m_program.anyException = symbol;
                    }
                }
                if (m_program.anyException == nullptr)
                {
                    m_program.anyException = m_program.addSymbol (
                        SymbolKind::Class, std::string (SYSTEM_MODULE) + ":" + EXCEPTION_NAME,
                        nullptr);
                }
                for (Symbol* function : m_program.functions)
                {
                    if (function->isVirtual)
                    {
                        describeVirtual (function);
                    }
                }
                // functions can call each other in circles, so go on until nothing is new
                bool isNew = true;
                while (isNew)
                {
                    isNew = false;
                    for (Symbol* function : m_program.functions)
                    {
                        std::size_t count = function->singletons.size ();
                        addSingletons (function->node, function->singletons);
                        bool changes = function->changesSingletons ||
                                       (function->enclosing == nullptr && // that is a mistake
                                        findChange (function->node, isOfSingleton) != nullptr);
                        isNew = isNew || count != function->singletons.size () ||
                                changes != function->changesSingletons;
                        function->changesSingletons = changes;
                        isNew = addLocks (function, function->node) || isNew;
                        if (function->overridden != nullptr)
                        {
                            isNew = addTo (function->overridden, function) || isNew;
                        }
                        for (Symbol* other : function->callers)
                        {
                            isNew = addTo (other, function) || isNew;
                        }
                        if (function->isVirtual)
                        {
                            continue;
                        }
                        Exceptions exceptions;
                        if (function->enclosing == nullptr) // a lambda cannot have any
                        {
                            exceptions = collectExceptions (getBody (function));
                        }
                        // making a singleton can do more than its own code
                        bool allocates =
                            function->allocates || findAllocation (function->node) != nullptr;
                        bool prints = function->prints || doesPrint (function->node);
                        isNew = addAll (function->exceptions, exceptions) || isNew ||
                                allocates != function->allocates || prints != function->prints;
                        function->allocates = allocates;
                        function->prints = prints;
                        isNew = addUsedByRelease (function) || isNew;
                    }
                }
                findExceptionsNow ();
                for (Symbol* function : m_program.functions)
                {
                    checkLimits (function);
                    if (function->enclosing != nullptr)
                    {
                        Exceptions exceptions = collectExceptions (getBody (function));
                        if (!exceptions.empty ())
                        {
                            report (function->node, "wrong-lambda",
                                    "a lambda cannot throw, and this one can "
                                    "throw " +
                                        describe (*exceptions.begin ()));
                            continue;
                        }
                        if (const Node* change = findChange (function->node, isOfSingleton))
                        {
                            report (change, "wrong-lambda", "a lambda cannot change a singleton");
                            continue;
                        }
                    }
                    if (isInvariant (function))
                    {
                        for (const Node* node : getContracts (function))
                        {
                            requireNoAllocation (node->firstChild);
                        }
                    }
                    Node* body = getBody (function);
                    for (Node* node = body->firstChild; node != nullptr; node = node->next)
                    {
                        checkStatement (node);
                    }
                }
            }

        private:
            Program& m_program;

            void
            report (const Node* node, const char* name, const std::string& message)
            {
                m_program.diagnostics.push_back (diagnose (node, name, message));
            }

            static Node*
            getBody (Symbol* function)
            {
                return function->node->lastChild;
            }

            ////////////////////////////////////////////////////////////////////
            // Functions that others can replace
            ////////////////////////////////////////////////////////////////////

            static bool
            hasMark (const Symbol* function, std::string_view name)
            {
                for (const Node* mark = function->node->firstChild->firstChild; mark != nullptr;
                     mark = mark->next)
                {
                    if (mark->kind != NodeKind::Doc && mark->lexeme.text == name)
                    {
                        return true;
                    }
                }
                return function->overridden != nullptr && hasMark (function->overridden, name);
            }

            /** Adds one. For secrets, a wider one that is there already must not hide it. */
            bool
            add (Exceptions& exceptions, const Thrown& thrown, const std::string& way) const
            {
                return m_isNow && !thrown.isOpen ? exceptions.emplace (thrown, way).second
                                                 : addThrown (exceptions, thrown, way);
            }

            bool
            addAll (Exceptions& exceptions, const Exceptions& more) const
            {
                bool isNew = false;
                for (const auto& [thrown, way] : more)
                {
                    isNew = add (exceptions, thrown, way) || isNew;
                }
                return isNew;
            }

            /** Whether another module can use a class, or a class that inherits from it. */
            bool
            isKnownOutside (const Symbol* base) const
            {
                return std::any_of (m_program.classes.begin (), m_program.classes.end (),
                                    [&] (const Symbol* symbol)
                                    { return symbol->node->isPublic && isA (symbol, base); });
            }

            /** Whether another module can replace a function, also in a class that inherits it. */
            bool
            isReplaceableOutside (const Symbol* function) const
            {
                return function->isVirtual &&
                       (function->node->isPublic || function->owner->isInterface) &&
                       isKnownOutside (function->owner);
            }

            /**
             * Finds what each function can throw in the program as it is. An open entry is for what
             * another module can throw, which is never a secret. That is only for secrets:
             * what others know about a function that somebody can replace is what is written.
             */
            void
            findExceptionsNow ()
            {
                m_isNow = true;
                for (Symbol* function : m_program.functions)
                {
                    if (isReplaceableOutside (function))
                    {
                        function->exceptionsNow = function->exceptions; // others can replace it
                    }
                }
                bool isNew = true;
                while (isNew)
                {
                    isNew = false;
                    for (Symbol* function : m_program.functions)
                    {
                        if (function->enclosing == nullptr)
                        {
                            isNew = addAll (function->exceptionsNow,
                                            collectExceptions (getBody (function))) ||
                                    isNew;
                        }
                        if (function->overridden != nullptr)
                        {
                            isNew = addFrom (function, function->overridden) || isNew;
                        }
                        for (Symbol* other : function->callers)
                        {
                            isNew = addFrom (function, other) || isNew;
                        }
                        if (const Symbol* release = getRelease (function))
                        {
                            // making it makes those first, as in addUsedByRelease
                            for (const Symbol* singleton : release->singletons)
                            {
                                isNew = addFrom (singleton->maker, function) || isNew;
                            }
                        }
                    }
                }
                m_isNow = false;
            }

            /** Whoever calls the other function can also get what this one throws. */
            bool
            addFrom (const Symbol* function, Symbol* other) const
            {
                bool isNew = false;
                for (const auto& [thrown, way] : function->exceptionsNow)
                {
                    isNew = add (other->exceptionsNow, thrown,
                                 "'" + function->name + "'" + (way.empty () ? "" : ", " + way)) ||
                            isNew;
                }
                return isNew;
            }

            /** Whether what is written does not count at the moment. */
            bool m_isNow = false;

            /**
             * Nobody knows all that can replace a function, so only what is written counts for its
             * callers. Each body is compared with it.
             */
            void
            describeVirtual (Symbol* function)
            {
                function->allocates =
                    !isLimited (function, "allocates") && !hasMark (function, "noAlloc");
                function->prints = !isQuestion (function) && !function->handsOut ();
                // each limit counts, also those of what it replaces and of its interfaces
                std::optional<std::set<Symbol*>> allowed;
                for (const Symbol* writer = function; writer != nullptr;
                     writer = writer->overridden)
                {
                    addLimit (allowed, getAllowed (writer, true));
                }
                for (Symbol* exception :
                     allowed ? *allowed : std::set<Symbol*>{m_program.anyException})
                {
                    function->exceptions.emplace (Thrown{exception, true, {}}, "");
                }
            }

            /** Leaves only what another limit allows too. */
            static void
            addLimit (std::optional<std::set<Symbol*>>& allowed,
                      const std::optional<std::set<Symbol*>>& limit)
            {
                if (!allowed || !limit)
                {
                    allowed = allowed ? allowed : limit;
                    return;
                }
                std::set<Symbol*> both;
                for (Symbol* left : *allowed)
                {
                    for (Symbol* right : *limit)
                    {
                        // what both allow is the one that inherits from the other
                        if (isA (left, right) || isA (right, left))
                        {
                            both.insert (isA (left, right) ? left : right);
                        }
                    }
                }
                allowed = std::move (both);
            }

            /**
             * The exceptions that all limits of a function allow, or nothing if it has none. Those
             * that it got from its interfaces are copies, and not always asked for.
             */
            static std::optional<std::set<Symbol*>>
            getAllowed (const Symbol* function, bool withInterfaces)
            {
                std::optional<std::set<Symbol*>> allowed;
                for (const Node* node = function->node->firstChild->next->next->next->firstChild;
                     node != nullptr; node = node->next)
                {
                    bool isNever = node->kind == NodeKind::Never && node->lexeme.text == "throws";
                    if ((!isNever && node->kind != NodeKind::ThrowsOnly) ||
                        (!withInterfaces && node->instance != function->node->instance))
                    {
                        continue;
                    }
                    std::set<Symbol*> exceptions;
                    for (const Node* exception = isNever ? nullptr : node->firstChild;
                         exception != nullptr; exception = exception->next)
                    {
                        exceptions.insert (exception->symbol);
                    }
                    addLimit (allowed, exceptions);
                }
                return allowed;
            }

            /**
             * What the 'release' of a singleton uses is made before it, so none is made while the
             * program ends. Then making this one does all that making those does.
             */
            static bool
            addUsedByRelease (Symbol* function)
            {
                const Symbol* release = getRelease (function);
                if (release == nullptr)
                {
                    return false;
                }
                std::size_t count = function->singletons.size ();
                function->singletons.insert (release->singletons.begin (),
                                             release->singletons.end ());
                bool isNew = count != function->singletons.size ();
                for (const Symbol* singleton : release->singletons)
                {
                    const Symbol* maker = singleton->maker;
                    for (const auto& [exception, way] : maker->exceptions)
                    {
                        isNew = addThrown (function->exceptions, exception,
                                           "'" + maker->name + "'" +
                                               (way.empty () ? "" : ", " + way)) ||
                                isNew;
                    }
                    isNew = isNew || (maker->allocates && !function->allocates) ||
                            (maker->prints && !function->prints) ||
                            (maker->changesSingletons && !function->changesSingletons);
                    isNew = addLocksOf (function, maker) || isNew;
                    function->changesSingletons =
                        function->changesSingletons || maker->changesSingletons;
                    function->allocates = function->allocates || maker->allocates;
                    function->prints = function->prints || maker->prints;
                }
                return isNew;
            }

            /** What releases a singleton when the program ends, or nothing. */
            static const Symbol*
            getRelease (const Symbol* maker)
            {
                return maker->isSingleton && maker->type->is (TypeKind::Class)
                           ? maker->type->symbol->release
                           : nullptr;
            }

            /** Whoever calls a function that is replaced, or one of an interface, comes here too.
             */
            static bool
            addTo (Symbol* other, const Symbol* function)
            {
                std::size_t count = other->singletons.size ();
                other->singletons.insert (function->singletons.begin (),
                                          function->singletons.end ());
                bool isNew = count != other->singletons.size () ||
                             (function->changesSingletons && !other->changesSingletons);
                other->changesSingletons = other->changesSingletons || function->changesSingletons;
                return addLocksOf (other, function) || isNew;
            }

            static bool
            addLocksOf (Symbol* other, const Symbol* function)
            {
                const bool isNew = (function->locks && !other->locks) ||
                                   (function->changesLocked && !other->changesLocked);
                other->locks = other->locks || function->locks;
                other->changesLocked = other->changesLocked || function->changesLocked;
                return isNew;
            }

            /** What a function looks into with a 'synchronized' block, also through what it calls.
             */
            static bool
            addLocks (Symbol* function, const Node* node)
            {
                bool isNew = false;
                if (!getLocks (node).empty ())
                {
                    const bool changes = changesLocked (node);
                    isNew = !function->locks || (changes && !function->changesLocked);
                    function->locks = true;
                    function->changesLocked = function->changesLocked || changes;
                }
                if (usesShared (node))
                {
                    const bool changes = node->symbol->name != "atomicGet";
                    isNew = isNew || !function->locks || (changes && !function->changesLocked);
                    function->locks = true;
                    function->changesLocked = function->changesLocked || changes;
                }
                if (const Symbol* called = getCalled (node))
                {
                    isNew = addLocksOf (function, called) || isNew;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    isNew = addLocks (function, child) || isNew;
                }
                return isNew;
            }

            /** What holds for a SharedContext can change at any time, so nobody can promise it. */
            void
            checkContract (const Node* node)
            {
                const Symbol* called = getCalled (node);
                if (called != nullptr && called->locks)
                {
                    report (node, "wrong-contract",
                            "'" + called->name +
                                "' looks into what tasks share, such as a 'SharedContext' or "
                                "an 'Atomic', and others can change that at any time, so no "
                                "contract can use it");
                    return;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    checkContract (child);
                }
            }

            /** Whether some code can throw an exception, going by all that it can throw. */
            bool
            canThrow (const Exceptions& exceptions, const Symbol* exception) const
            {
                return std::any_of (exceptions.begin (), exceptions.end (), [&] (const auto& entry)
                                    { return getCaught (entry.first, exception).has_value (); });
            }

            /** Checks that a question does nothing that its callers would have to know. */
            void
            checkQuestion (const Symbol* function)
            {
                std::string what = "'" + function->name +
                                   "' returns a value and changes no argument, so its callers "
                                   "count on it to do nothing else, and it cannot ";
                if (doesPrint (function->node))
                {
                    report (function->node, "broken-promise", what + "print");
                }
                if (function->changesSingletons)
                {
                    const Node* change = findChange (function->node, isOfSingleton);
                    if (change != nullptr)
                    {
                        report (change, "broken-promise", what + "change a singleton");
                    }
                }
            }

            ////////////////////////////////////////////////////////////////////
            // What a piece of code does
            ////////////////////////////////////////////////////////////////////

            Exceptions
            collectExceptions (const Node* node)
            {
                Exceptions exceptions;
                if (node->kind == NodeKind::Try)
                {
                    return collectTryExceptions (node);
                }
                if (node->kind == NodeKind::Throw && node->isRethrown)
                {
                    const Symbol* caught = node->firstChild->symbol;
                    addAll (exceptions, m_isNow ? caught->exceptionsNow : caught->exceptions);
                }
                else if (node->kind == NodeKind::Throw)
                {
                    add (exceptions, Thrown{node->firstChild->type->symbol, false, {}}, "");
                }
                if (const Symbol* called = getThrowing (node))
                {
                    for (const auto& [exception, way] :
                         m_isNow ? called->exceptionsNow : called->exceptions)
                    {
                        add (exceptions, exception,
                             "'" + called->name + "'" + (way.empty () ? "" : ", " + way));
                    }
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    addAll (exceptions, collectExceptions (child));
                }
                return exceptions;
            }

            Exceptions
            collectTryExceptions (const Node* node)
            {
                Exceptions exceptions = collectExceptions (node->firstChild);
                Exceptions others;
                for (const Node* child = node->firstChild->next; child != nullptr;
                     child = child->next)
                {
                    if (child->kind == NodeKind::Catch)
                    {
                        Exceptions caught = takeCaught (exceptions, child->firstChild->symbol);
                        if (m_isNow && caught.empty () && !catchesErrors (child))
                        {
                            continue; // it never runs
                        }
                        if (!m_isNow)
                        {
                            m_program.caught[child] = caught;
                        }
                        if (child->symbol != nullptr)
                        {
                            (m_isNow ? child->symbol->exceptionsNow : child->symbol->exceptions) =
                                std::move (caught);
                        }
                    }
                    addAll (others, collectExceptions (child));
                }
                addAll (exceptions, others);
                return exceptions;
            }

            /** Takes away what a 'catch' gets, and returns it. */
            Exceptions
            takeCaught (Exceptions& exceptions, const Symbol* handler) const
            {
                Exceptions caught;
                Exceptions rest;
                for (const auto& [thrown, way] : exceptions)
                {
                    std::optional<Thrown> own = getCaught (thrown, handler);
                    if (own && !(m_isNow && own->isOpen && !isKnownOutside (own->symbol)))
                    {
                        add (caught, *own, way);
                    }
                    if (std::optional<Thrown> other = getUncaught (thrown, handler))
                    {
                        add (rest, *other, way);
                    }
                }
                exceptions = std::move (rest);
                return caught;
            }

            bool
            doesPrint (const Node* node)
            {
                if ((isCallOf (node, SymbolKind::Builtin) &&
                     (node->symbol->name == "print" || node->symbol->name == "writeTrace")) ||
                    (getCalled (node) != nullptr && getCalled (node)->prints))
                {
                    return true;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (doesPrint (child))
                    {
                        return true;
                    }
                }
                return false;
            }

            /** Adds the singletons that a piece of code uses, and those that making them uses. */
            static void
            addSingletons (const Node* node, std::set<const Symbol*, ByName>& singletons)
            {
                if (const Symbol* called = getCalled (node))
                {
                    singletons.insert (called->singletons.begin (), called->singletons.end ());
                    if (node->kind == NodeKind::Name)
                    {
                        singletons.insert (node->symbol);
                    }
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    addSingletons (child, singletons);
                }
            }

            static bool
            isOfSingleton (const Node* place)
            {
                const Node* root = getRoot (place);
                return root != nullptr && root->symbol->maker != nullptr;
            }

            ////////////////////////////////////////////////////////////////////
            // Limits
            ////////////////////////////////////////////////////////////////////

            static std::string
            describe (const std::pair<const Thrown, std::string>& exception)
            {
                return exception.first.describe () +
                       (exception.second.empty () ? "" : ", through " + exception.second);
            }

            typedef bool (*Test) (const Node* place);

            /** The first thing that changes a singleton, or a place that passes the test. */
            static const Node*
            findChange (const Node* node, Test isMeant)
            {
                if (getCalled (node) != nullptr && getCalled (node)->changesSingletons)
                {
                    return node;
                }
                const Node* place = node->kind == NodeKind::Assign ? node->firstChild : nullptr;
                if (getChangedArray (node) != nullptr)
                {
                    place = getChangedArray (node);
                }
                if (node->kind == NodeKind::For &&
                    node->declaredType->kind == NodeKind::ReferenceType)
                {
                    place = node->firstChild->next;
                }
                if (place != nullptr && isMeant (place))
                {
                    return node;
                }
                bool isFunction = isCallOf (node, SymbolKind::Function);
                if (isFunction || isCallOf (node, SymbolKind::Class))
                {
                    const Node* argument = node->firstChild->next;
                    for (const Symbol* parameter :
                         isFunction ? node->symbol->parameters : node->symbol->fields)
                    {
                        bool changes =
                            parameter->isMutable &&
                            (isFunction ? !node->symbol->handsOut () : parameter->isReference);
                        if (changes && isMeant (valueOf (argument)))
                        {
                            return node;
                        }
                        argument = argument->next;
                    }
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    const Node* found = findChange (child, isMeant);
                    if (found != nullptr)
                    {
                        return found;
                    }
                }
                return nullptr;
            }

            static bool
            isOfParameter (const Node* place)
            {
                const Node* root = getRoot (place);
                return root != nullptr &&
                       (root->symbol->isParameter ||
                        (root->symbol->source != nullptr && isOfParameter (root->symbol->source)));
            }

            // its call is a part of a statement that changes something else
            void
            checkHandsOut (Symbol* function)
            {
                const Node* change =
                    function->isStep ? nullptr : findChange (getBody (function), isOfParameter);
                std::string what = "'" + function->name +
                                   "' hands out a part that can change, so it "
                                   "cannot ";
                if (change != nullptr)
                {
                    report (change, "broken-promise", what + "change anything itself");
                }
                if (!function->exceptions.empty ())
                {
                    bool isAny =
                        std::any_of (function->exceptions.begin (), function->exceptions.end (),
                                     [&] (const auto& entry)
                                     { return entry.first.symbol == m_program.anyException; });
                    report (function->node, "broken-promise",
                            what +
                                (isAny ? "throw; write 'never throws'" : "throw; use 'requires'"));
                }
                if (function->prints || doesPrint (function->node))
                {
                    report (function->node, "broken-promise", what + "print");
                }
            }

            void
            checkSingleton (const Symbol* function)
            {
                const Symbol* release = getRelease (function);
                if (release != nullptr && release->singletons.count (function->singleton) != 0)
                {
                    report (function->node, "wrong-singleton",
                            "'" + release->name + "' uses '" + function->name +
                                "' again, which it releases when the program ends");
                }
                else if (function->singletons.count (function->singleton) != 0)
                {
                    report (function->node, "wrong-singleton",
                            "'" + function->name + "' needs its own result while it makes it");
                }
                if (function->singleton->isMutable && !function->exceptions.empty ())
                {
                    report (function->node, "wrong-singleton",
                            "making this singleton can throw " +
                                describe (*function->exceptions.begin ()) +
                                ", so it has to be 'const'");
                }
            }

            void
            checkLimits (Symbol* function)
            {
                if (function->handsOut ())
                {
                    checkHandsOut (function);
                }
                if (function->isSingleton)
                {
                    checkSingleton (function);
                }
                if (isQuestion (function))
                {
                    checkQuestion (function);
                }
                // what the body does, and not what those that replace it could do
                Exceptions exceptions = function->isVirtual ? collectExceptions (getBody (function))
                                                            : function->exceptions;
                if (function->overridden != nullptr)
                {
                    checkExceptionsOfReplaced (function);
                }
                const Node* expected = function->expectedException;
                if (expected != nullptr && !canThrow (function->exceptions, expected->symbol))
                {
                    report (expected, "never-thrown",
                            "'" + function->name + "' can never throw '" + expected->symbol->name +
                                "'");
                }
                for (const Node* contract : getContracts (function))
                {
                    checkContract (contract);
                }
                for (Node* contract : getContracts (function))
                {
                    // what is wrong with the contract of another function is a mistake there
                    bool isOwn = isIn (function->node, contract);
                    const Node* node = isOwn ? contract : function->node;
                    std::string end = isOwn ? "" : getReplaced (function, contract);
                    if (contract->kind == NodeKind::ThrowsOnly)
                    {
                        std::set<Symbol*> allowed;
                        for (Node* exception = contract->firstChild; exception != nullptr;
                             exception = exception->next)
                        {
                            allowed.insert (exception->symbol);
                        }
                        for (const auto& exception : exceptions)
                        {
                            if (!isAllowed (exception.first, allowed))
                            {
                                report (node, "not-allowed-exception",
                                        "'" + function->name + "' can also throw " +
                                            describe (exception) + end);
                            }
                        }
                    }
                    else if (contract->kind == NodeKind::Never && contract->lexeme.text == "throws")
                    {
                        for (const auto& exception : exceptions)
                        {
                            report (node, "not-allowed-exception",
                                    "'" + function->name + "' can throw " + describe (exception) +
                                        end);
                        }
                    }
                    else if (contract->kind == NodeKind::Never &&
                             contract->lexeme.text != "allocates")
                    {
                        // the prover checks 'never errors', and the task checker 'never waits'
                    }
                    else if (contract->kind == NodeKind::Never)
                    {
                        requireNoAllocation (function->node);
                    }
                    else if (isOwn && contract->kind != NodeKind::ChangesOnly)
                    {
                        if (contract->kind == NodeKind::EnsuresThrown)
                        {
                            requireThrown (function, contract);
                        }
                        checkCondition (contract->firstChild);
                    }
                }
                if (hasMark (function, "noAlloc"))
                {
                    requireNoAllocation (function->node);
                }
            }

            /** Checks that there are the exceptions that an 'ensures (throws ...)' is about. */
            void
            requireThrown (const Symbol* function, const Node* contract)
            {
                if (contract->instance != nullptr || contract->firstChild->next == nullptr)
                {
                    return; // others can throw it, or it is about all, also later
                }
                for (const Node* exception = contract->lastChild->firstChild; exception != nullptr;
                     exception = exception->next)
                {
                    if (exception->symbol != nullptr && !isAnyException (exception->symbol) &&
                        !canThrow (function->exceptions, exception->symbol))
                    {
                        report (exception, "never-thrown",
                                "'" + function->name + "' can never throw '" +
                                    exception->symbol->name + "'");
                    }
                }
            }

            static bool
            isIn (const Node* function, const Node* contract)
            {
                const Node* contracts = function->firstChild->next->next->next;
                for (const Node* node = contracts->firstChild; node != nullptr; node = node->next)
                {
                    if (node == contract)
                    {
                        return true;
                    }
                }
                return false;
            }

            /** Names the function that a contract is from, for the end of a message. */
            static std::string
            getReplaced (const Symbol* function, const Node* contract)
            {
                while (!isIn (function->node, contract))
                {
                    function = function->overridden;
                }
                return ", and '" + function->name + "' says '" + Program::getSourceLine (contract) +
                       "'";
            }

            /** Whether a limit names the class of an exception, or one that it inherits from. */
            static bool
            isAllowed (const Thrown& thrown, const std::set<Symbol*>& allowed)
            {
                return std::any_of (allowed.begin (), allowed.end (), [&] (const Symbol* symbol)
                                    { return isA (thrown.symbol, symbol); });
            }

            /** What a function says itself about its exceptions cannot be more than what it
             * replaces.
             */
            void
            checkExceptionsOfReplaced (const Symbol* function)
            {
                const Symbol* other = function->overridden;
                std::set<Symbol*> allowed;
                for (const auto& exception : other->exceptions)
                {
                    allowed.insert (exception.first.symbol);
                }
                std::optional<std::set<Symbol*>> own = getAllowed (function, false);
                for (Symbol* symbol : own ? *own : std::set<Symbol*> ())
                {
                    const std::pair<const Thrown, std::string> exception{{symbol, true, {}}, ""};
                    if (!isAllowed (exception.first, allowed))
                    {
                        report (function->node, "wrong-override",
                                "'" + other->name + "' never throws " + describe (exception) +
                                    ", and this replaces it");
                    }
                }
            }

            void
            checkMarks (const Node* owner, const Node* annotations)
            {
                for (const Node* mark = annotations->firstChild; mark != nullptr;
                     mark = mark->next)
                {
                    if (mark->lexeme.text == "noAlloc")
                    {
                        requireNoAllocation (owner);
                    }
                }
            }

            void
            requireNoAllocation (const Node* node)
            {
                const Node* found = findAllocation (node);
                if (found != nullptr)
                {
                    std::string what = getCalled (found) != nullptr
                                           ? "'" + getCalled (found)->name + "' allocates memory"
                                           : "this allocates memory";
                    report (found, "broken-promise", what + ", which is not allowed here");
                }
            }

            ////////////////////////////////////////////////////////////////////
            // Statements
            ////////////////////////////////////////////////////////////////////

            // a condition can be left out of a build, so it must not do anything
            void
            checkCondition (const Node* node)
            {
                if (getChangedArray (node) != nullptr)
                {
                    report (node, "wrong-contract", "a contract cannot change anything");
                    return;
                }
                bool isSingleton = node->kind == NodeKind::Name && getCalled (node) != nullptr;
                if (isSingleton ||
                    (getCalled (node) != nullptr && !node->symbol->singletons.empty ()))
                {
                    report (node, "wrong-contract",
                            isSingleton ? "a contract cannot use a singleton"
                                        : "a contract cannot call '" + node->symbol->name +
                                              "', which uses a singleton");
                    return;
                }
                if (isCallOf (node, SymbolKind::Function) &&
                    (node->symbol->changesArguments () || node->symbol->handsOut () ||
                     !node->symbol->exceptions.empty ()))
                {
                    report (node, "wrong-contract",
                            "a contract cannot call '" + node->symbol->name +
                                "', which can change something or throw");
                    return;
                }
                if (doesPrint (node))
                {
                    report (node, "wrong-contract", "a contract cannot print");
                    return;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    checkCondition (child);
                }
            }

            void
            checkBlock (const Node* first)
            {
                for (const Node* node = first; node != nullptr; node = node->next)
                {
                    checkStatement (node);
                }
            }

            void
            checkStatement (const Node* node)
            {
                switch (node->kind)
                {
                    case NodeKind::Let:
                    case NodeKind::CallStatement:
                    case NodeKind::Throw:
                        checkValue (node->lastChild);
                        break;
                    case NodeKind::Return:
                        if (node->firstChild != nullptr)
                        {
                            checkValue (node->firstChild);
                        }
                        break;
                    case NodeKind::Assign:
                        checkPart (node->firstChild);
                        checkValue (node->lastChild);
                        break;
                    case NodeKind::If:
                    {
                        const Node* body = node->firstChild->next;
                        checkPart (node->firstChild);
                        checkBlock (body->firstChild);
                        if (body->next != nullptr && body->next->kind == NodeKind::If)
                        {
                            checkStatement (body->next);
                        }
                        else if (body->next != nullptr)
                        {
                            checkBlock (body->next->firstChild);
                        }
                        break;
                    }
                    case NodeKind::Switch:
                        checkPart (node->firstChild);
                        for (const Node* part = node->firstChild->next; part != nullptr;
                             part = part->next)
                        {
                            checkBlock (part->lastChild->firstChild);
                        }
                        break;
                    case NodeKind::For:
                    case NodeKind::While:
                    {
                        const Node* values = node->firstChild->next;
                        checkMarks (node, node->firstChild);
                        checkPart (values);
                        for (const Node* invariant = values->next->firstChild;
                             invariant != nullptr; invariant = invariant->next)
                        {
                            checkContract (invariant);
                            checkCondition (invariant->firstChild);
                        }
                        checkBlock (node->lastChild->firstChild);
                        break;
                    }
                    case NodeKind::Count:
                    {
                        const Node* start = node->firstChild->next;
                        const Node* condition = start->next;
                        const Node* step = condition->next;
                        checkMarks (node, node->firstChild);
                        checkStatement (start);
                        checkPart (condition);
                        checkStatement (step);
                        for (const Node* invariant = step->next->firstChild; invariant != nullptr;
                             invariant = invariant->next)
                        {
                            checkContract (invariant);
                            checkCondition (invariant->firstChild);
                        }
                        checkBlock (node->lastChild->firstChild);
                        break;
                    }
                    case NodeKind::When: // it looks again and again
                        checkContract (node);
                        checkCondition (node->firstChild);
                        break;
                    case NodeKind::Block:
                        checkMarks (node, node->firstChild);
                        checkBlock (node->firstChild->next);
                        break;
                    case NodeKind::Try:
                        checkTry (node);
                        break;
                    default:
                        break;
                }
            }

            void
            checkTry (const Node* node)
            {
                Exceptions exceptions = collectExceptions (node->firstChild);
                const Exceptions all = exceptions;
                checkBlock (node->firstChild->firstChild);
                for (const Node* child = node->firstChild->next; child != nullptr;
                     child = child->next)
                {
                    if (child->kind == NodeKind::Finally)
                    {
                        for (const auto& exception : collectExceptions (child))
                        {
                            report (child, "wrong-jump",
                                    "a 'finally' block cannot let an exception escape, and "
                                    "this can throw " +
                                        describe (exception));
                        }
                        checkBlock (child->firstChild->firstChild);
                        continue;
                    }
                    const Node* exception = child->firstChild;
                    if (!catchesErrors (child) && !canThrow (exceptions, exception->symbol) &&
                        node->instance == nullptr && // it can be there for other types
                        !child->isAdded)
                    {
                        report (exception, "never-thrown",
                                canThrow (all, exception->symbol)
                                    ? "each exception that '" + exception->symbol->name +
                                          "' could get here is already caught above"
                                    : "nothing in this 'try' block throws '" +
                                          exception->symbol->name + "'");
                    }
                    Exceptions caught = takeCaught (exceptions, exception->symbol);
                    if (child->symbol != nullptr)
                    {
                        child->symbol->exceptions = std::move (caught); // the prover needs it
                    }
                    checkBlock (exception->next->firstChild);
                }
            }

            // a whole value: here a call can throw or change its arguments
            void
            checkValue (const Node* node)
            {
                if (node->kind == NodeKind::Start)
                {
                    checkValue (node->firstChild);
                    return;
                }
                if (node->kind == NodeKind::Get)
                {
                    return; // it can throw here
                }
                const Symbol* called = getCalled (node);
                int effects = called != nullptr && hasEffect (node, called);
                effects += getChangedArray (node) != nullptr;
                if (node->kind == NodeKind::Call)
                {
                    for (const Node* child = node->firstChild->next; child != nullptr;
                         child = child->next)
                    {
                        effects += checkParts (child);
                    }
                }
                else if (called == nullptr)
                {
                    effects += checkParts (node);
                }
                requireOneEffect (node, effects);
            }

            static bool
            hasEffect (const Node* node, const Symbol* called)
            {
                return called->prints || called->changesSingletons || called->changesLocked ||
                       (node->kind == NodeKind::Call && called->changesArguments ());
            }

            void
            checkPart (const Node* node)
            {
                requireOneEffect (node, checkParts (node));
            }

            void
            requireOneEffect (const Node* node, int effects)
            {
                if (effects > 1)
                {
                    report (node, "separate-line",
                            "more than one call here prints or changes something; give each "
                            "its own line");
                }
            }

            // a part of a value; returns how many of its calls print
            int
            checkParts (const Node* node)
            {
                int effects = 0;
                if (getChangedArray (node) != nullptr)
                {
                    report (node, "separate-line",
                            "'" + node->symbol->name +
                                "' changes the array, so give its "
                                "result a name on its own line first");
                }
                if (node->kind == NodeKind::Get && !getThrowing (node)->exceptions.empty ())
                {
                    report (node, "separate-line",
                            "'" + node->symbol->name +
                                ".get ()' can throw, so give its result a name on its own "
                                "line first");
                }
                if (const Symbol* function = getCalled (node))
                {
                    // also if it only makes a singleton
                    bool changes =
                        function->changesLocked ||
                        (node->kind == NodeKind::Call &&
                         (function->changesArguments () || function->changesSingletons));
                    if (!function->exceptions.empty () || changes)
                    {
                        report (node, "separate-line",
                                "'" + function->name + "' can " +
                                    (function->exceptions.empty ()
                                         ? function->changesArguments () ? "change its arguments"
                                           : function->changesSingletons
                                               ? "change a singleton"
                                               : "change what other tasks share"
                                         : "throw") +
                                    ", so give its result a name on its own line first");
                    }
                    effects = hasEffect (node, function);
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    effects += checkParts (child);
                }
                return effects;
            }
        };
    }

    const Node*
    findAllocation (const Node* node)
    {
        // a T[SIZE] is in the variable itself
        bool isInside = node->type != nullptr && isFixed (node->type);
        bool allocates =
            (node->kind == NodeKind::Array && node->firstChild != nullptr && !isInside) ||
            node->kind == NodeKind::Start || isParallel (node) || // each task has memory of its own
            (node->kind == NodeKind::Locked && isPublishedType (node->firstChild->type) &&
             !isVersion (node)); // and the block that changes it gets a copy
        if (isCallOf (node, SymbolKind::Builtin))
        {
            const std::string& name = node->symbol->name;
            // all the room of a T[max] is there from the start
            const Node* values = getChangedArray (node);
            bool isCapped = values != nullptr && values->type->isCapped;
            allocates =
                name == "memorySend" || (name == "copy" && holdsPointers (node->type)) ||
                name == "memoryAdd" ||
                (name == "array" && (!isInside || hasChangingSlices (node->type->element))) ||
                name == "concat" || name == "setMaxLength" || name == "reserve" ||
                name == "shrinkToFit" ||
                (!isCapped &&
                 (name == "append" || name == "appendAll" || name == "insert" || name == "resize"));
        }
        if (isCallOf (node, SymbolKind::Class))
        {
            // it is in an lv::Box, or has memory of its own
            allocates =
                node->symbol->isOpen || isContextType (node->type) || isQueueType (node->type);
        }
        if (getCalled (node) != nullptr)
        {
            allocates = getCalled (node)->allocates;
        }
        if (node->kind == NodeKind::Get)
        {
            // what the task runs out of comes out here
            allocates = getCalled (node->symbol->node->lastChild->firstChild)->allocates;
        }
        if (allocates || (catchesErrors (node) && node->symbol != nullptr)) // for the message
        {
            return node;
        }
        for (const Node* child = node->firstChild; child != nullptr; child = child->next)
        {
            const Node* found = findAllocation (child);
            if (found != nullptr)
            {
                return found;
            }
        }
        return nullptr;
    }

    void
    checkEffects (Program& program)
    {
        EffectChecker (program).check ();
    }
}
