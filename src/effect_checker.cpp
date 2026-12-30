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

namespace levain
{
    namespace
    {
        typedef std::map<Symbol*, std::string> Errors;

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
                m_program.anyError = m_program.addSymbol (SymbolKind::Class, "any error", nullptr);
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
                        Errors errors;
                        if (function->enclosing == nullptr) // a lambda cannot have any
                        {
                            errors = collectErrors (getBody (function));
                        }
                        // making a singleton can do more than its own code
                        bool allocates =
                            function->allocates || findAllocation (function->node) != nullptr;
                        bool prints = function->prints || doesPrint (function->node);
                        std::size_t known = function->errors.size ();
                        function->errors.insert (errors.begin (), errors.end ());
                        isNew = isNew || known != function->errors.size () ||
                                allocates != function->allocates || prints != function->prints;
                        function->allocates = allocates;
                        function->prints = prints;
                        isNew = addUsedByClose (function) || isNew;
                    }
                }
                for (Symbol* function : m_program.functions)
                {
                    checkLimits (function);
                    if (function->enclosing != nullptr)
                    {
                        Errors errors = collectErrors (getBody (function));
                        if (!errors.empty ())
                        {
                            report (function->node, "a lambda cannot fail, and this one can "
                                                    "fail with " +
                                                        describe (*errors.begin ()));
                            continue;
                        }
                        if (const Node* change = findChange (function->node, isOfSingleton))
                        {
                            report (change, "a lambda cannot change a singleton");
                            continue;
                        }
                    }
                    Node* body = getBody (function);
                    for (Node* node = body->firstChild; node != nullptr; node = node->next)
                    {
                        checkStatement (node, false);
                    }
                }
            }

        private:
            Program& m_program;

            void
            report (const Node* node, const std::string& message)
            {
                m_program.diagnostics.push_back (diagnose (node, message));
            }

            static Node*
            getBody (Symbol* function)
            {
                return function->node->lastChild;
            }

            ////////////////////////////////////////////////////////////////////
            // Functions that others can replace
            ////////////////////////////////////////////////////////////////////

            /** Whether a function, or one that it replaces, says 'never fails' or the like. */
            static bool
            isLimited (const Symbol* function, std::string_view what)
            {
                for (const Node* node : getContracts (function))
                {
                    if (node->kind == NodeKind::Never && node->lexeme.text == what)
                    {
                        return true;
                    }
                }
                return false;
            }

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
                // what a function says itself can be less than what it replaces
                for (const Symbol* writer = function; writer != nullptr;
                     writer = writer->overridden)
                {
                    if (std::optional<std::set<Symbol*>> allowed = getAllowed (writer))
                    {
                        for (Symbol* error : *allowed)
                        {
                            function->errors[error] = "";
                        }
                        return;
                    }
                }
                function->errors[m_program.anyError] = "";
            }

            /** The errors that all limits of a function allow, or nothing if it has none. */
            static std::optional<std::set<Symbol*>>
            getAllowed (const Symbol* function)
            {
                std::optional<std::set<Symbol*>> allowed;
                for (const Node* node = function->node->firstChild->next->next->next->firstChild;
                     node != nullptr; node = node->next)
                {
                    bool isNever = node->kind == NodeKind::Never && node->lexeme.text == "fails";
                    if (!isNever && node->kind != NodeKind::FailsOnly)
                    {
                        continue;
                    }
                    std::set<Symbol*> errors;
                    for (const Node* error = isNever ? nullptr : node->firstChild; error != nullptr;
                         error = error->next)
                    {
                        if (!allowed || allowed->count (error->symbol) != 0)
                        {
                            errors.insert (error->symbol);
                        }
                    }
                    allowed = std::move (errors);
                }
                return allowed;
            }

            /**
             * What the 'close' of a singleton uses is made before it, so none is made while the
             * program ends. Then making this one does all that making those does.
             */
            static bool
            addUsedByClose (Symbol* function)
            {
                const Symbol* close = getClose (function);
                if (close == nullptr)
                {
                    return false;
                }
                std::size_t count = function->singletons.size ();
                function->singletons.insert (close->singletons.begin (), close->singletons.end ());
                bool isNew = count != function->singletons.size ();
                for (const Symbol* singleton : close->singletons)
                {
                    const Symbol* maker = singleton->maker;
                    for (const auto& [error, way] : maker->errors)
                    {
                        isNew = function->errors
                                    .emplace (error, "'" + maker->name + "'" +
                                                         (way.empty () ? "" : ", " + way))
                                    .second ||
                                isNew;
                    }
                    isNew = isNew || (maker->allocates && !function->allocates) ||
                            (maker->prints && !function->prints) ||
                            (maker->changesSingletons && !function->changesSingletons);
                    function->changesSingletons =
                        function->changesSingletons || maker->changesSingletons;
                    function->allocates = function->allocates || maker->allocates;
                    function->prints = function->prints || maker->prints;
                }
                return isNew;
            }

            /** What closes a singleton when the program ends, or nothing. */
            static const Symbol*
            getClose (const Symbol* maker)
            {
                return maker->isSingleton && maker->type->is (TypeKind::Class)
                           ? maker->type->symbol->close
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
                return isNew;
            }

            /** Whether some code can fail with an error, going by all that it can fail with. */
            bool
            canFailWith (const Errors& errors, Symbol* error) const
            {
                return errors.count (error) != 0 || errors.count (m_program.anyError) != 0;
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
                    report (function->node, what + "print");
                }
                if (function->changesSingletons)
                {
                    const Node* change = findChange (function->node, isOfSingleton);
                    if (change != nullptr)
                    {
                        report (change, what + "change a singleton");
                    }
                }
            }

            ////////////////////////////////////////////////////////////////////
            // What a piece of code does
            ////////////////////////////////////////////////////////////////////

            Errors
            collectErrors (const Node* node)
            {
                Errors errors;
                if (node->kind == NodeKind::Try)
                {
                    return collectTryErrors (node);
                }
                if (node->kind == NodeKind::Fail)
                {
                    errors[node->firstChild->type->symbol] = "";
                }
                if (const Symbol* called = getCalled (node))
                {
                    for (const auto& [error, way] : called->errors)
                    {
                        errors[error] = "'" + called->name + "'" + (way.empty () ? "" : ", " + way);
                    }
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    Errors more = collectErrors (child);
                    errors.insert (more.begin (), more.end ());
                }
                return errors;
            }

            Errors
            collectTryErrors (const Node* node)
            {
                Errors errors = collectErrors (node->firstChild);
                Errors others;
                for (const Node* child = node->firstChild->next; child != nullptr;
                     child = child->next)
                {
                    if (child->kind == NodeKind::Catch)
                    {
                        errors.erase (child->firstChild->symbol);
                    }
                    Errors more = collectErrors (child);
                    others.insert (more.begin (), more.end ());
                }
                errors.insert (others.begin (), others.end ());
                return errors;
            }

            bool
            doesPrint (const Node* node)
            {
                if ((isCallOf (node, SymbolKind::Builtin) && node->symbol->name == "print") ||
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
            describe (const std::pair<Symbol* const, std::string>& error)
            {
                bool isAny = error.first->node == nullptr;
                return (isAny ? "any error" : "'" + error.first->name + "'") +
                       (error.second.empty () ? "" : ", through " + error.second);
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
                    report (change, what + "change anything itself");
                }
                if (!function->errors.empty ())
                {
                    bool isAny = function->errors.count (m_program.anyError) != 0;
                    report (function->node,
                            what + (isAny ? "fail; write 'never fails'" : "fail; use 'requires'"));
                }
                if (function->prints || doesPrint (function->node))
                {
                    report (function->node, what + "print");
                }
            }

            void
            checkSingleton (const Symbol* function)
            {
                const Symbol* close = getClose (function);
                if (close != nullptr && close->singletons.count (function->singleton) != 0)
                {
                    report (function->node, "'" + close->name + "' uses '" + function->name +
                                                "' again, which it closes when the program ends");
                }
                else if (function->singletons.count (function->singleton) != 0)
                {
                    report (function->node,
                            "'" + function->name + "' needs its own result while it makes it");
                }
                if (function->singleton->isMutable && !function->errors.empty ())
                {
                    report (function->node, "making this singleton can fail with " +
                                                describe (*function->errors.begin ()) +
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
                Errors errors =
                    function->isVirtual ? collectErrors (getBody (function)) : function->errors;
                if (function->overridden != nullptr)
                {
                    checkErrorsOfReplaced (function);
                }
                const Node* expected = function->expectedError;
                if (expected != nullptr && !canFailWith (function->errors, expected->symbol))
                {
                    report (expected, "'" + function->name + "' can never fail with '" +
                                          expected->symbol->name + "'");
                }
                for (Node* contract : getContracts (function))
                {
                    // what is wrong with the contract of another function is a mistake there
                    bool isOwn = isIn (function->node, contract);
                    const Node* node = isOwn ? contract : function->node;
                    std::string end = isOwn ? "" : getReplaced (function, contract);
                    if (contract->kind == NodeKind::FailsOnly)
                    {
                        std::set<Symbol*> allowed;
                        for (Node* error = contract->firstChild; error != nullptr;
                             error = error->next)
                        {
                            allowed.insert (error->symbol);
                        }
                        for (const auto& error : errors)
                        {
                            if (allowed.count (error.first) == 0)
                            {
                                report (node, "'" + function->name + "' can also fail with " +
                                                  describe (error) + end);
                            }
                        }
                    }
                    else if (contract->kind == NodeKind::Never && contract->lexeme.text == "fails")
                    {
                        for (const auto& error : errors)
                        {
                            report (node, "'" + function->name + "' can fail with " +
                                              describe (error) + end);
                        }
                    }
                    else if (contract->kind == NodeKind::Never && contract->lexeme.text == "faults")
                    {
                        // the prover checks it
                    }
                    else if (contract->kind == NodeKind::Never)
                    {
                        requireNoAllocation (function->node);
                    }
                    else if (isOwn)
                    {
                        checkCondition (contract->firstChild);
                    }
                }
                if (hasMark (function, "noAlloc"))
                {
                    requireNoAllocation (function->node);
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

            /** What a function says itself about its errors cannot be more than what it replaces.
             */
            void
            checkErrorsOfReplaced (const Symbol* function)
            {
                const Symbol* other = function->overridden;
                if (other->errors.count (m_program.anyError) != 0)
                {
                    return;
                }
                for (const auto& error : function->errors)
                {
                    if (other->errors.count (error.first) == 0)
                    {
                        report (function->node, "'" + other->name + "' never fails with " +
                                                    describe (error) + ", and this replaces it");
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
                    report (found, what + ", which is not allowed here");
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
                    report (node, "a contract cannot change anything");
                    return;
                }
                bool isSingleton = node->kind == NodeKind::Name && getCalled (node) != nullptr;
                if (isSingleton ||
                    (getCalled (node) != nullptr && !node->symbol->singletons.empty ()))
                {
                    report (node, isSingleton ? "a contract cannot use a singleton"
                                              : "a contract cannot call '" + node->symbol->name +
                                                    "', which uses a singleton");
                    return;
                }
                if (isCallOf (node, SymbolKind::Function) &&
                    (node->symbol->changesArguments () || node->symbol->handsOut () ||
                     !node->symbol->errors.empty ()))
                {
                    report (node, "a contract cannot call '" + node->symbol->name +
                                      "', which can change something or fail");
                    return;
                }
                if (doesPrint (node))
                {
                    report (node, "a contract cannot print");
                    return;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    checkCondition (child);
                }
            }

            void
            checkBlock (const Node* first, bool isInTry)
            {
                for (const Node* node = first; node != nullptr; node = node->next)
                {
                    checkStatement (node, isInTry);
                }
            }

            void
            checkStatement (const Node* node, bool isInTry)
            {
                switch (node->kind)
                {
                    case NodeKind::Let:
                    case NodeKind::CallStatement:
                    case NodeKind::Fail:
                        checkValue (node->lastChild, isInTry);
                        break;
                    case NodeKind::Return:
                        if (node->firstChild != nullptr)
                        {
                            checkValue (node->firstChild, isInTry);
                        }
                        break;
                    case NodeKind::Assign:
                        checkPart (node->firstChild);
                        checkValue (node->lastChild, isInTry);
                        break;
                    case NodeKind::If:
                    {
                        const Node* body = node->firstChild->next;
                        checkPart (node->firstChild);
                        checkBlock (body->firstChild, isInTry);
                        if (body->next != nullptr && body->next->kind == NodeKind::If)
                        {
                            checkStatement (body->next, isInTry);
                        }
                        else if (body->next != nullptr)
                        {
                            checkBlock (body->next->firstChild, isInTry);
                        }
                        break;
                    }
                    case NodeKind::Switch:
                        checkPart (node->firstChild);
                        for (const Node* part = node->firstChild->next; part != nullptr;
                             part = part->next)
                        {
                            checkBlock (part->lastChild->firstChild, isInTry);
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
                            checkCondition (invariant->firstChild);
                        }
                        checkBlock (node->lastChild->firstChild, isInTry);
                        break;
                    }
                    case NodeKind::Count:
                    {
                        const Node* start = node->firstChild->next;
                        const Node* condition = start->next;
                        const Node* step = condition->next;
                        checkMarks (node, node->firstChild);
                        checkStatement (start, isInTry);
                        checkPart (condition);
                        checkStatement (step, isInTry);
                        for (const Node* invariant = step->next->firstChild; invariant != nullptr;
                             invariant = invariant->next)
                        {
                            checkCondition (invariant->firstChild);
                        }
                        checkBlock (node->lastChild->firstChild, isInTry);
                        break;
                    }
                    case NodeKind::Block:
                        checkMarks (node, node->firstChild);
                        checkBlock (node->firstChild->next, isInTry);
                        break;
                    case NodeKind::Try:
                        checkTry (node, isInTry);
                        break;
                    default:
                        break;
                }
            }

            void
            checkTry (const Node* node, bool isInTry)
            {
                Errors errors = collectErrors (node->firstChild);
                checkBlock (node->firstChild->firstChild, true);
                for (const Node* child = node->firstChild->next; child != nullptr;
                     child = child->next)
                {
                    if (child->kind == NodeKind::Finally)
                    {
                        for (const auto& error : collectErrors (child))
                        {
                            report (child, "a 'finally' block cannot let an error escape, and "
                                           "this can fail with " + describe (error));
                        }
                        checkBlock (child->firstChild->firstChild, true);
                        continue;
                    }
                    const Node* error = child->firstChild;
                    if (!canFailWith (errors, error->symbol))
                    {
                        report (error, "nothing in this 'try' block fails with '" +
                                           error->symbol->name + "'");
                    }
                    checkBlock (error->next->firstChild, isInTry);
                }
            }

            // a whole value: here a call can fail or change its arguments
            void
            checkValue (const Node* node, bool isInTry)
            {
                const Node* call = node->kind == NodeKind::TryCall ? node->firstChild : node;
                const Symbol* called = getCalled (call);
                bool canFail = called != nullptr && !called->errors.empty ();
                if (node->kind == NodeKind::TryCall && !canFail)
                {
                    report (node, "this call cannot fail, so it needs no 'try'");
                }
                if (canFail && node->kind != NodeKind::TryCall && !isInTry)
                {
                    report (call, "'" + called->name + "' can fail with " +
                                      describe (*called->errors.begin ()) +
                                      "; write 'try' before it, or catch the error");
                }
                int effects = called != nullptr && hasEffect (call, called);
                effects += getChangedArray (call) != nullptr;
                if (call->kind == NodeKind::Call)
                {
                    for (const Node* child = call->firstChild->next; child != nullptr;
                         child = child->next)
                    {
                        effects += checkParts (child);
                    }
                }
                else if (called == nullptr)
                {
                    effects += checkParts (call);
                }
                requireOneEffect (node, effects);
            }

            static bool
            hasEffect (const Node* node, const Symbol* called)
            {
                return called->prints || called->changesSingletons ||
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
                    report (node, "more than one call here prints or changes something; give each "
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
                    report (node, "'" + node->symbol->name +
                                      "' changes the array, so give its "
                                      "result a name on its own line first");
                }
                if (const Symbol* function = getCalled (node))
                {
                    bool changes = node->kind == NodeKind::Call &&
                                   (function->changesArguments () || function->changesSingletons);
                    if (!function->errors.empty () || changes)
                    {
                        report (node, "'" + function->name + "' can " +
                                          (function->errors.empty () ? function->changesArguments ()
                                                                           ? "change its arguments"
                                                                           : "change a singleton"
                                                                     : "fail") +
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
        bool allocates = node->kind == NodeKind::Array && node->firstChild != nullptr && !isInside;
        if (isCallOf (node, SymbolKind::Builtin))
        {
            const std::string& name = node->symbol->name;
            // all the room of a T[max] is there from the start
            const Node* values = getChangedArray (node);
            bool isCapped = values != nullptr && values->type->isCapped;
            allocates = ((name == "copy" || name == "promote") && holdsPointers (node->type)) ||
                        (name == "array" && !isInside) || name == "concat" ||
                        name == "setMaxLength" || name == "reserve" || name == "shrinkToFit" ||
                        (!isCapped && (name == "append" || name == "appendAll" ||
                                       name == "insert" || name == "resize"));
        }
        if (isCallOf (node, SymbolKind::Class))
        {
            allocates = node->symbol->isOpen; // it is in an lv::Box
        }
        if (getCalled (node) != nullptr)
        {
            allocates = getCalled (node)->allocates;
        }
        if (allocates)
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
