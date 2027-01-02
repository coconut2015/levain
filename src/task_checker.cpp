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
#include <utility>

namespace levain
{
    namespace
    {
        /**
         * Checks what tasks do with what others can see. The type checker and the reference checker
         * know that nobody changes it, but texts and arrays have counters without locks, and each
         * context belongs to one thread.
         */
        class TaskChecker
        {
        public:
            explicit TaskChecker (Program& program)
                : m_program (program)
            {
            }

            void
            visit (const Symbol* function)
            {
                m_function = function;
                visit (function->node);
            }

            void
            visit (const Node* node)
            {
                if (node->kind == NodeKind::Start)
                {
                    check (node->firstChild);
                }
                if (isParallel (node))
                {
                    checkRounds (node);
                }
                const std::size_t outer = m_contexts.size ();
                const std::size_t variables = m_variables.size ();
                if (const Node* context = getNamedContext (node))
                {
                    m_contexts.push_back (context);
                }
                if (node->kind == NodeKind::For && holdsLinks (node->firstChild->next->type) &&
                    getRoot (node->firstChild->next) == nullptr)
                {
                    m_variables.push_back (node->symbol); // a new array stays until the loop ends
                }
                if (const std::vector<const Node*> locks = getLocks (node); !locks.empty ())
                {
                    for (const Node* part = locks.back ()->next; part != nullptr; part = part->next)
                    {
                        requireNoWait (part);
                        checkReading (part, locks);
                    }
                }
                checkReplaced (node);
                checkLent (node);
                checkHandedOver (node);
                requireNamedContext (node);
                if (!m_contexts.empty ())
                {
                    checkSingletons (node);
                }
                if (node->kind == NodeKind::Call && node->symbol->kind == SymbolKind::Class &&
                    isContextType (node->type))
                {
                    checkContent (valueOf (node->firstChild->next));
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (child->kind == NodeKind::Start && node->kind != NodeKind::Let &&
                        !child->firstChild->symbol->exceptions.empty ())
                    {
                        report (child->firstChild, "lost-exception",
                                "'" + child->firstChild->symbol->name +
                                    "' can throw, and nobody would get that exception; give the "
                                    "task a name and call its 'get ()', or catch it in the task");
                    }
                    visit (child);
                }
                m_contexts.resize (outer);
                m_variables.resize (variables);
                if (node->kind == NodeKind::Let && node->symbol != nullptr &&
                    isOnlyLinks (node->symbol->type))
                {
                    m_variables.push_back (node->symbol); // until its block ends
                }
            }

            /**
             * Checks 'never waits'. It promises all that a 'synchronized' block needs, so each
             * function with it can be called there.
             */
            void
            checkLimit (const Symbol* function)
            {
                if (!isLimited (function, "waits") ||
                    function->node->lastChild->kind != NodeKind::Block)
                {
                    return;
                }
                const Node* own = function->node->firstChild->next->next->next->firstChild;
                while (own != nullptr &&
                       !(own->kind == NodeKind::Never && own->lexeme.text == "waits"))
                {
                    own = own->next;
                }
                const std::string outer = std::exchange (
                    m_noWait, own != nullptr ? ", and '" + function->name + "' says 'never waits'"
                                             : ", and what '" + function->name +
                                                   "' replaces says 'never waits'");
                m_limited = function;
                if (function->isSingleton)
                {
                    report (own != nullptr ? own : function->node, "waits-in-lock",
                            "another task can be making '" + function->type->name + "' now" +
                                m_noWait);
                }
                else if (!requireNoWait (function->node))
                {
                    // what runs here besides what somebody wrote in it
                    const std::vector<Node*> contracts = getContracts (function);
                    if (canWait (function) ||
                        std::any_of (contracts.begin (), contracts.end (),
                                     [] (const Node* contract) { return canWait (contract); }))
                    {
                        report (own != nullptr ? own : function->node, "waits-in-lock",
                                "a contract or an invariant can wait" + m_noWait);
                    }
                    else if (!function->isVirtual && !function->singletons.empty ())
                    {
                        report (own != nullptr ? own : function->node, "waits-in-lock",
                                "another task can be making '" +
                                    (*function->singletons.begin ())->type->name + "' now" +
                                    m_noWait);
                    }
                }
                m_limited = nullptr;
                m_noWait = outer;
            }

        private:
            Program& m_program;
            std::vector<const Node*> m_contexts; // of each '@context (shop)' around this
            std::string m_noWait = ", and nothing can wait in a 'synchronized' block";
            std::vector<const Symbol*> m_variables; // which are there now and can have links

            const Symbol* m_function = nullptr;
            bool m_isInRound = false;          // whether a round of a '@parallel' loop is checked
            const Symbol* m_limited = nullptr; // the function whose 'never waits' is checked

            /**
             * Nothing waits in a 'synchronized' block, so locks are short, and no two tasks wait
             * for what the other one has. Reports the innermost places that could.
             */
            bool
            requireNoWait (const Node* node)
            {
                bool isReported = false;
                const std::vector<const Node*> locks = getLocks (node);
                const auto waiting =
                    std::find_if (locks.begin (), locks.end (),
                                  [] (const Node* lock) { return canWait (lock->lastChild); });
                if (waiting != locks.end ())
                {
                    report (*waiting, "waits-in-lock",
                            (m_limited == nullptr && !m_isInRound ? "this waits for another lock"
                                                                  : "this waits for a lock") +
                                m_noWait);
                    return true;
                }
                if (m_isInRound && node->kind == NodeKind::Start)
                {
                    report (node, "parallel-loop",
                            "the rounds of a '@parallel' loop run at the same time, so none "
                            "can start a task in the block around the loop");
                    return true;
                }
                if (isTasks (node))
                {
                    report (node, "waits-in-lock",
                            "a 'tasks' block waits for its tasks" + m_noWait);
                    return true;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    isReported = requireNoWait (child) || isReported;
                }
                if (isReported)
                {
                    return true;
                }
                const Symbol* called = getCalled (node);
                const Symbol* singleton = node->kind == NodeKind::Name && called != nullptr
                                              ? node->symbol
                                          : called != nullptr && !called->singletons.empty ()
                                              ? *called->singletons.begin ()
                                              : nullptr;
                if (singleton != nullptr)
                {
                    report (node, "waits-in-lock",
                            "another task can be making '" + singleton->type->name + "' now" +
                                m_noWait +
                                (m_limited == nullptr ? "; give it a name before the block"
                                                      : "; take it as an argument"));
                    return true;
                }
                if (canWaitItself (node))
                {
                    report (node, "waits-in-lock",
                            (called != nullptr ? "'" + called->name + "' can wait"
                                               : std::string ("this can wait")) +
                                m_noWait);
                    return true;
                }
                return false;
            }

            /**
             * A variable with links changes their counters when it goes away. So until then, the
             * context has to stay, and stay here. Whoever returns it ends the variables too.
             */
            void
            checkHandedOver (const Node* node)
            {
                if (node->kind == NodeKind::Assign && holdsContext (node->firstChild->type))
                {
                    requireNoLinks (node->firstChild, "this replaces");
                }
                if (node->kind != NodeKind::Return)
                {
                    for (const Node* name : getHandedOver (node))
                    {
                        requireNoLinks (name, "this hands over");
                    }
                }
            }

            static bool
            canReturnLinkOf (const Symbol* function, const Symbol* parameter)
            {
                return function->isVirtual || // nobody knows what the others do
                       std::any_of (function->comesFrom.begin (), function->comesFrom.end (),
                                    [&] (const Symbol* source)
                                    { return getHolder (source) == parameter; });
            }

            /** A link that comes from a new context can be there a little longer than that one. */
            void
            requireNamedContext (const Node* call)
            {
                const Symbol* function = call->kind == NodeKind::Call ? call->symbol : nullptr;
                if (function == nullptr || function->kind != SymbolKind::Function ||
                    function->type == nullptr || !holdsLinks (function->type) ||
                    holdsContext (function->type))
                {
                    return;
                }
                const Node* child = call->firstChild->next;
                for (const Symbol* parameter : function->parameters)
                {
                    const Node* value = valueOf (child);
                    child = child->next;
                    if (holdsContext (value->type) && getRoot (value) == nullptr &&
                        canReturnLinkOf (function, parameter))
                    {
                        report (value, "wrong-context",
                                "this is gone after this line, and the result of '" +
                                    function->name + "' can be a link of it; give it a name first");
                    }
                }
            }

            /** Returns whether there is no variable with a link of it. */
            bool
            requireNoLinks (const Node* place, const std::string& what)
            {
                for (const Symbol* variable : m_variables)
                {
                    for (const Symbol* source : variable->comesFrom)
                    {
                        if (isContextType (source->type) && isContextAt (source, place))
                        {
                            report (place, "wrong-context",
                                    what + " '" + describePlace (place) + "', and '" +
                                        variable->name +
                                        "' can have links of it until its block ends; put "
                                        "what needs them into a block of its own");
                            return false;
                        }
                    }
                }
                return true;
            }

            /**
             * While a block takes memory in a context, that one has to stay. And a text of it that
             * the function gets too would go away with it.
             */
            void
            checkReplaced (const Node* node)
            {
                const Symbol* function = node->kind == NodeKind::Call ? getCalled (node) : nullptr;
                if (function == nullptr || function->facts.replaced.empty ())
                {
                    return;
                }
                const Node* child = node->firstChild->next;
                for (const Symbol* parameter : function->parameters)
                {
                    const Node* value = valueOf (child);
                    if (function->facts.replaced.count (parameter) != 0)
                    {
                        checkReplaced (node, value);
                    }
                    child = child->next;
                }
            }

            /** In a block that takes memory in a context, no function can let a task do that too.
             */
            void
            checkLent (const Node* node)
            {
                const Symbol* function = node->kind == NodeKind::Call ? getCalled (node) : nullptr;
                if (function == nullptr || function->facts.lent.empty ())
                {
                    return;
                }
                const Node* child = node->firstChild->next;
                for (const Symbol* parameter : function->parameters)
                {
                    const Node* value = valueOf (child);
                    child = child->next;
                    // checkReplaced () reports what can be replaced
                    if (function->facts.lent.count (parameter) == 0 ||
                        function->facts.replaced.count (parameter) != 0 ||
                        getRoot (value) == nullptr)
                    {
                        continue;
                    }
                    requireNoPart (node, value, "a task of '" + function->name + "'");
                    if (isUsedByBlock (value))
                    {
                        report (value, "wrong-task",
                                "'" + function->name + "' can let a task use '" +
                                    describePlace (value) +
                                    "', in which this block makes its memory; call it "
                                    "outside of the block");
                    }
                }
            }

            /** Whether an '@context (shop)' around this is for a context at this place. */
            bool
            isUsedByBlock (const Node* place) const
            {
                return std::any_of (m_contexts.begin (), m_contexts.end (),
                                    [&] (const Node* context)
                                    { return arePartsOfEachOther (place, context); });
            }

            /**
             * A task can use the memory of a context that it was lent, if nobody else does until
             * its end. The reference checker keeps others away from the context itself. But a link
             * has its counter there, and a block makes its memory there.
             */
            void
            checkContext (const Node* call, const Symbol* parameter, const Node* value)
            {
                const std::string place = "'" + describePlace (value) + "'";
                if (isUsedByBlock (value))
                {
                    report (value, "wrong-task",
                            "this block makes its memory in " + place +
                                ", so no task can do that at the same time; start the task "
                                "outside of the block");
                    return;
                }
                // checkReplaced () reports the other arguments of what can replace it
                if (requireNoLinks (value, "this lends") &&
                    call->symbol->facts.replaced.count (parameter) == 0)
                {
                    requireNoPart (call, value, "the task of '" + call->symbol->name + "'");
                }
            }

            /**
             * The counters of texts and links are in their context. So whoever lets a task use that
             * one cannot have a part of it meanwhile, and would not know if it is given one.
             */
            void
            requireNoPart (const Node* call, const Node* lent, const std::string& who)
            {
                for (const Node* child = call->firstChild->next; child != nullptr;
                     child = child->next)
                {
                    const Node* value = valueOf (child);
                    if (value != lent && holdsPointers (value->type) &&
                        (uses (value, lent) || hasLinkOf (value, lent)))
                    {
                        report (value, "missing-copy",
                                who + " changes '" + describePlace (lent) +
                                    "' and its counters, and this could be a part of it" +
                                    (holdsLinks (value->type) ? "" : "; use 'copy'"));
                    }
                }
            }

            /** Whether a variable in an expression can have a link of a context at a place. */
            static bool
            hasLinkOf (const Node* node, const Node* place)
            {
                if (node->kind == NodeKind::Name && node->symbol != nullptr &&
                    node->symbol->kind == SymbolKind::Variable && holdsLinks (node->type) &&
                    std::any_of (
                        node->symbol->comesFrom.begin (), node->symbol->comesFrom.end (),
                        [&] (const Symbol* source)
                        { return isContextType (source->type) && isContextAt (source, place); }))
                {
                    return true;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (hasLinkOf (child, place))
                    {
                        return true;
                    }
                }
                return false;
            }

            void
            checkReplaced (const Node* call, const Node* replaced)
            {
                if (getRoot (replaced) == nullptr)
                {
                    return; // it is new
                }
                const std::string what = "'" + call->symbol->name + "' can replace " +
                                         (isContextType (replaced->type) ? "" : "a context in ") +
                                         "'" + describePlace (replaced) + "', ";
                for (const Node* context : m_contexts)
                {
                    if (arePartsOfEachOther (replaced, context))
                    {
                        report (replaced, "wrong-context",
                                what + "which this block uses; call it after the block");
                        return;
                    }
                }
                if (!requireNoLinks (replaced, "'" + call->symbol->name + "' can replace"))
                {
                    return;
                }
                for (const Node* child = call->firstChild->next; child != nullptr;
                     child = child->next)
                {
                    const Node* value = valueOf (child);
                    if (value != replaced && holdsPointers (value->type) && uses (value, replaced))
                    {
                        report (value, "missing-copy",
                                what + "and this could be a part of it; use 'copy'");
                    }
                }
            }

            /**
             * Whether a value can have a part of a context, or of an object with one, also through
             * another name for a part of it. A copy has none, but for links, which it only counts.
             */
            static bool
            uses (const Node* node, const Node* context)
            {
                if (node->type != nullptr && isPlain (node->type) && !holdsPointers (node->type))
                {
                    return false; // such as the length of an array in it
                }
                if (node->kind == NodeKind::Call && node->symbol->kind == SymbolKind::Builtin &&
                    (node->symbol->name == "copy" || node->symbol->name == "concat") &&
                    !holdsLinks (node->type))
                {
                    return false;
                }
                if (isOutside (node))
                {
                    return false;
                }
                const Node* root = getRoot (node);
                const Symbol* symbol = root == nullptr ? nullptr : root->symbol;
                if (symbol != nullptr && symbol == getRoot (context)->symbol)
                {
                    // another context of the same object is apart from it
                    return arePartsOfEachOther (node, context);
                }
                if (symbol != nullptr && symbol->source != nullptr &&
                    uses (symbol->source, context))
                {
                    return true;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (uses (child, context))
                    {
                        return true;
                    }
                }
                return false;
            }

            /** Whether a place is a field of an object, and not in a context that it has. */
            static bool
            isOutside (const Node* node)
            {
                if (node->kind != NodeKind::Member || holdsContext (node->type))
                {
                    return false;
                }
                while (node->kind == NodeKind::Member && !isContextType (node->type))
                {
                    node = node->firstChild;
                }
                return node->kind == NodeKind::Name && !isContextType (node->type) &&
                       node->symbol->source == nullptr;
            }

            /** What a function counts of a singleton could stay in the context of the block. */
            void
            checkSingletons (const Node* node)
            {
                const Symbol* function = getCalled (node);
                if (function == nullptr || function->isSingleton)
                {
                    return;
                }
                for (const Symbol* singleton : function->singletons)
                {
                    if (function->facts.counted.count (singleton) != 0)
                    {
                        report (node, "missing-copy",
                                "'" + function->name +
                                    "' can count one more name for a part of the singleton '" +
                                    singleton->type->name + "', which could stay in '" +
                                    describePlace (m_contexts.back ()) + "'; let it keep a 'copy'");
                    }
                }
            }

            void
            report (const Node* node, const char* name, const std::string& message)
            {
                m_program.diagnostics.push_back (diagnose (node, name, message));
            }

            /**
             * The rounds of a '@parallel' loop run in several tasks. The reference checker keeps
             * each away from the elements of the others, and all read the rest together.
             */
            void
            checkRounds (const Node* loop)
            {
                const Node* body = loop->lastChild;
                const std::string outer = std::exchange (
                    m_noWait, ", and no round of a '@parallel' loop waits for something");
                m_isInRound = true;
                const bool isReported = requireNoWait (body);
                m_isInRound = false;
                m_noWait = outer;
                if (isReported)
                {
                    return;
                }
                checkRoundSingletons (body);
                const BlockFacts facts = findBlockFacts (m_function, body);
                for (const Symbol* symbol : facts.refilled)
                {
                    report (loop, "parallel-loop",
                            "a round gets or frees memory of " + nameOf (symbol) +
                                ", and the rounds of a '@parallel' loop run at the same "
                                "time; only what has no memory of its own can change, such "
                                "as numbers");
                    return;
                }
                for (const Symbol* symbol : facts.counted)
                {
                    report (loop, "missing-copy",
                            "a round can count one more name for a part of " + nameOf (symbol) +
                                ", which the other rounds can use at the same time; use a "
                                "'copy'");
                    return;
                }
            }

            /**
             * Several tasks can read a ReadWriteContext<T>, or the same version of a
             * PublishedContext<T>, at the same time. So none of them counts anything in it.
             */
            void
            checkReading (const Node* block, const std::vector<const Node*>& locks)
            {
                const bool isWhen = block->next != nullptr; // the other one comes last
                const auto isShared = [&] (const Node* lock)
                {
                    return isReading (lock, isWhen);
                };
                if (std::none_of (locks.begin (), locks.end (), isShared))
                {
                    return;
                }
                const BlockFacts facts = findBlockFacts (m_function, block);
                for (const Node* lock : locks)
                {
                    if (isShared (lock) && facts.counted.count (lock->symbol) != 0)
                    {
                        report (lock->lastChild->firstChild, "missing-copy",
                                (isWhen ? "this 'when'" : "this block") +
                                    std::string (" can count one more name for a part of what it "
                                                 "reads, and others can read it at the same time; "
                                                 "use a 'copy'"));
                    }
                }
            }

            /**
             * Whether others can read the same object at the same time. Who changes a
             * PublishedContext<T> has a copy, but not before the 'when' holds.
             */
            static bool
            isReading (const Node* lock, bool isWhen)
            {
                const Type* type = lock->lastChild->firstChild->type;
                return (lock->isConst && isReadWriteType (type)) ||
                       ((lock->isConst || isWhen) && isPublishedType (type));
            }

            static std::string
            nameOf (const Symbol* symbol)
            {
                return symbol->maker != nullptr ? "the singleton '" + symbol->type->name + "'"
                       : symbol->name == "this" ? std::string ("the object")
                                                : "'" + symbol->name + "'";
            }

            void
            checkRoundSingletons (const Node* node)
            {
                if (const Symbol* called = getCalled (node))
                {
                    for (const Symbol* singleton : called->singletons)
                    {
                        if (singleton->isMutable)
                        {
                            report (node, "parallel-loop",
                                    "this uses " + nameOf (singleton) +
                                        ", which can change, and the rounds of a "
                                        "'@parallel' loop run at the same time");
                            return;
                        }
                    }
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    checkRoundSingletons (child);
                }
            }

            void
            check (const Node* call)
            {
                const Symbol* function = call->symbol;
                const std::string name = "'" + function->name + "'";
                for (const Symbol* singleton : function->singletons)
                {
                    const std::string what = "the singleton '" + singleton->type->name + "'";
                    if (singleton->isMutable)
                    {
                        report (call, "wrong-task",
                                name + " uses " + what +
                                    ", which can change, so it cannot be a task");
                    }
                    else if (function->facts.counted.count (singleton) != 0)
                    {
                        report (call, "missing-copy",
                                name + " can count one more name for a part of " + what +
                                    ", so it cannot be a task; let it keep a 'copy'");
                    }
                }
                const Node* child = call->firstChild->next;
                for (const Symbol* parameter : function->parameters)
                {
                    checkArgument (call, parameter, valueOf (child));
                    child = child->next;
                }
            }

            static bool
            isLinkOnly (const Type* type)
            {
                return (type->is (TypeKind::Optional) ? type->element : type)->is (TypeKind::Link);
            }

            void
            checkArgument (const Node* call, const Symbol* parameter, const Node* value)
            {
                const Symbol* function = call->symbol;
                bool isCounted = function->facts.counted.count (parameter) != 0;
                bool isRefilled = function->facts.refilled.count (parameter) != 0;
                if ((!isCounted && !isRefilled) || belongsToTask (value))
                {
                    return;
                }
                if (parameter->isMutable && holdsContext (parameter->type) &&
                    (isContextType (parameter->type) ||
                     function->facts.outside.count (parameter) == 0))
                {
                    checkContext (call, parameter, value);
                    return;
                }
                const std::string name = parameter->name == "this" ? "its object"
                                                                   : "'" + parameter->name + "'";
                report (value, "wrong-task",
                        isRefilled
                            ? "'" + function->name + "' gets or frees memory of " + name +
                                  ", which belongs to whoever starts the task; let it return "
                                  "something new"
                            : "'" + function->name + "' can count one more name for a part of " +
                                  name + ", which others can use at the same time; " +
                                  (isLinkOnly (parameter->type)
                                       ? "let it use the link where it is"
                                       : "give the task a 'copy', or let it keep one"));
            }

            /** A context can go away, or to another task, so nothing in it can belong to others. */
            void
            checkContent (const Node* value)
            {
                if (!belongsToTask (value, true))
                {
                    report (value, "missing-copy",
                            "something in this belongs to somebody outside of the new "
                            "context; use 'copy' to put it there");
                }
            }

            /**
             * Whether nobody else has a new value, or any text or array in it. The result of a task
             * can go to another one, but not into a new context, since its memory is elsewhere.
             */
            static bool
            belongsToTask (const Node* value, bool isContent = false)
            {
                value = valueOf (value);
                if (!holdsPointers (value->type) && !holdsReferences (value->type))
                {
                    return true;
                }
                switch (value->kind)
                {
                    case NodeKind::String:
                    case NodeKind::None:
                        return true;
                    case NodeKind::Get:
                        return !isContent;
                    case NodeKind::Array:
                        return belongToTask (value->firstChild, isContent);
                    case NodeKind::Conditional:
                        return belongToTask (value->firstChild->next, isContent);
                    case NodeKind::Call:
                        break;
                    default:
                        return false;
                }
                const Symbol* function = value->symbol;
                if (isReferenceCall (value))
                {
                    return false;
                }
                if (function->kind == SymbolKind::Builtin &&
                    (function->name == "copy" || function->name == "concat"))
                {
                    // a copy that goes out of its block can be one more name for the same text, and
                    // that of a link always has the same counter
                    return !value->isOutward && (isContent || !holdsLinks (value->type));
                }
                if (function->kind != SymbolKind::Function)
                {
                    return belongToTask (value->firstChild->next, isContent);
                }
                for (const Symbol* singleton : function->singletons)
                {
                    if (function->facts.counted.count (singleton) != 0)
                    {
                        return false;
                    }
                }
                const Node* child = value->firstChild->next;
                for (const Symbol* parameter : function->parameters)
                {
                    if (function->facts.counted.count (parameter) != 0 && !belongsToTask (child, isContent))
                    {
                        return false;
                    }
                    child = child->next;
                }
                return true;
            }

            static bool
            belongToTask (const Node* first, bool isContent)
            {
                for (const Node* value = first; value != nullptr; value = value->next)
                {
                    if (!belongsToTask (value, isContent))
                    {
                        return false;
                    }
                }
                return true;
            }
        };
    }

    void
    checkTasks (Program& program)
    {
        TaskChecker checker (program);
        for (const Symbol* function : program.functions)
        {
            checker.visit (function);
            checker.checkLimit (function);
        }
    }
}
