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
                // functions can call each other in circles, so go on until nothing is new
                bool isNew = true;
                while (isNew)
                {
                    isNew = false;
                    for (Symbol* function : m_program.functions)
                    {
                        Node* body = getBody (function);
                        Errors errors = collectErrors (body);
                        bool allocates = findAllocation (function->node) != nullptr;
                        bool prints = doesPrint (function->node);
                        isNew = isNew || errors.size () != function->errors.size () ||
                                allocates != function->allocates || prints != function->prints;
                        function->errors.insert (errors.begin (), errors.end ());
                        function->allocates = allocates;
                        function->prints = prints;
                    }
                }
                for (Symbol* function : m_program.functions)
                {
                    checkLimits (function);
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
                m_program.diagnostics.push_back (
                    Diagnostic{node->lexeme.line, node->lexeme.column, message});
            }

            static Node*
            getContracts (Symbol* function)
            {
                return function->node->firstChild->next->next->next;
            }

            static Node*
            getBody (Symbol* function)
            {
                return getContracts (function)->next;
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
                if (isCallOf (node, SymbolKind::Function))
                {
                    for (const auto& [error, way] : node->symbol->errors)
                    {
                        errors[error] = "'" + node->symbol->name + "'" +
                                        (way.empty () ? "" : ", " + way);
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
                    (isCallOf (node, SymbolKind::Function) && node->symbol->prints))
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

            ////////////////////////////////////////////////////////////////////
            // Limits
            ////////////////////////////////////////////////////////////////////

            static std::string
            describe (const std::pair<Symbol* const, std::string>& error)
            {
                return "'" + error.first->name + "'" +
                       (error.second.empty () ? "" : ", through " + error.second);
            }

            /** The first thing that changes a parameter, or nothing. */
            static const Node*
            findChange (const Node* node)
            {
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
                if (place != nullptr && isOfParameter (place))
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
                        if (changes && isOfParameter (valueOf (argument)))
                        {
                            return node;
                        }
                        argument = argument->next;
                    }
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    const Node* found = findChange (child);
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
                const Node* change = findChange (getBody (function));
                std::string what = "'" + function->name +
                                   "' hands out a part that can change, so it "
                                   "cannot ";
                if (change != nullptr)
                {
                    report (change, what + "change anything itself");
                }
                if (!function->errors.empty ())
                {
                    report (function->node, what + "fail; use 'requires'");
                }
                if (function->prints)
                {
                    report (function->node, what + "print");
                }
            }

            void
            checkLimits (Symbol* function)
            {
                if (function->handsOut ())
                {
                    checkHandsOut (function);
                }
                for (Node* node = getContracts (function)->firstChild; node != nullptr;
                     node = node->next)
                {
                    if (node->kind == NodeKind::FailsOnly)
                    {
                        std::set<Symbol*> allowed;
                        for (Node* error = node->firstChild; error != nullptr;
                             error = error->next)
                        {
                            allowed.insert (error->symbol);
                        }
                        for (const auto& error : function->errors)
                        {
                            if (allowed.count (error.first) == 0)
                            {
                                report (node, "'" + function->name + "' can also fail with " +
                                                  describe (error));
                            }
                        }
                    }
                    else if (node->kind == NodeKind::Never && node->lexeme.text == "fails")
                    {
                        for (const auto& error : function->errors)
                        {
                            report (node, "'" + function->name + "' can fail with " +
                                              describe (error));
                        }
                    }
                    else if (node->kind == NodeKind::Never && node->lexeme.text == "faults")
                    {
                        // the prover checks it
                    }
                    else if (node->kind == NodeKind::Never)
                    {
                        requireNoAllocation (function->node);
                    }
                    else
                    {
                        checkCondition (node->firstChild);
                    }
                }
                checkMarks (function->node, function->node->firstChild);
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
                    std::string what = isCallOf (found, SymbolKind::Function)
                                           ? "'" + found->symbol->name + "' allocates memory"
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
                    if (errors.count (error->symbol) == 0)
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
                bool canFail =
                    isCallOf (call, SymbolKind::Function) && !call->symbol->errors.empty ();
                if (node->kind == NodeKind::TryCall && !canFail)
                {
                    report (node, "this call cannot fail, so it needs no 'try'");
                }
                if (canFail && node->kind != NodeKind::TryCall && !isInTry)
                {
                    report (call, "'" + call->symbol->name + "' can fail with " +
                                      describe (*call->symbol->errors.begin ()) +
                                      "; write 'try' before it, or catch the error");
                }
                int effects = isCallOf (call, SymbolKind::Function) &&
                              (call->symbol->prints || call->symbol->changesArguments ());
                effects += getChangedArray (call) != nullptr;
                if (call->kind == NodeKind::Call)
                {
                    for (const Node* child = call->firstChild->next; child != nullptr;
                         child = child->next)
                    {
                        effects += checkParts (child);
                    }
                }
                else
                {
                    effects += checkParts (call);
                }
                requireOneEffect (node, effects);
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
                if (isCallOf (node, SymbolKind::Function))
                {
                    const Symbol* function = node->symbol;
                    if (!function->errors.empty () || function->changesArguments ())
                    {
                        report (node, "'" + function->name + "' can " +
                                          (function->errors.empty () ? "change its arguments"
                                                                     : "fail") +
                                          ", so give its result a name on its own line first");
                    }
                    effects = function->prints;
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
        bool allocates = node->kind == NodeKind::Array && node->firstChild != nullptr;
        if (isCallOf (node, SymbolKind::Builtin))
        {
            const std::string& name = node->symbol->name;
            // all the room of a T[max] is there from the start
            const Node* values = getChangedArray (node);
            bool isCapped = values != nullptr && values->type->isCapped;
            allocates = ((name == "copy" || name == "promote") && holdsPointers (node->type)) ||
                        name == "array" || name == "concat" || name == "setMaxLength" ||
                        name == "reserve" || name == "shrinkToFit" ||
                        (!isCapped && (name == "append" || name == "appendAll" ||
                                       name == "insert" || name == "resize"));
        }
        if (isCallOf (node, SymbolKind::Function))
        {
            allocates = node->symbol->allocates;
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
