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
        /** Whether a value of the type has memory that can be freed. */
        bool
        hasMemory (const Type* type)
        {
            return type != nullptr && (isText (type) || ownsArrays (type));
        }

        const Node*
        unwrap (const Node* node)
        {
            while (node->kind == NodeKind::Argument || node->kind == NodeKind::TryCall)
            {
                node = node->firstChild;
            }
            return node;
        }

        bool
        isBuiltin (const Node* node, const char* name)
        {
            return node->symbol->kind == SymbolKind::Builtin && node->symbol->name == name;
        }

        /**
         * Finds the variables of one function that own what they have.
         *
         * An array that can change has one owner anyway, which is also why append () can move it.
         * Anything else is owned if it is new, and if the function only looks at it: as soon as a
         * second name, an object or a result could have it too, it is kept.
         */
        class ReleaseFinder
        {
        public:
            explicit ReleaseFinder (Symbol* function)
                : m_function (function)
            {
            }

            /** Returns whether the result turned out not to be new. */
            bool
            find ()
            {
                Node* contracts = m_function->node->firstChild->next->next->next;
                visitChildren (contracts, false);
                visitChildren (contracts->next, false);
                for (Symbol* variable : m_variables)
                {
                    variable->isOwner = isOwner (variable);
                }
                if (!m_function->facts.isResultNew || isResultNew ())
                {
                    return false;
                }
                m_function->facts.isResultNew = false;
                return true;
            }

        private:
            Symbol* m_function;
            std::vector<Symbol*> m_variables;
            std::set<const Symbol*> m_kept;  // somebody else can have what is in it
            std::set<const Symbol*> m_mixed; // it can have a text that is not new
            std::set<const Symbol*> m_new;   // it can have one that is
            std::vector<const Node*> m_results;

            bool
            isOwner (const Symbol* variable) const
            {
                const Type* type = variable->type;
                if (m_kept.count (variable) != 0)
                {
                    return false;
                }
                if (isText (type))
                {
                    return m_new.count (variable) != 0;
                }
                // two variables that cannot change can share their arrays
                return ownsArrays (type) && (variable->isMutable || m_mixed.count (variable) == 0);
            }

            bool
            isResultNew () const
            {
                if (!hasMemory (m_function->type) || m_function->isReference || m_results.empty ())
                {
                    return false;
                }
                for (const Node* result : m_results)
                {
                    const Node* value = unwrap (result);
                    bool isOwned = value->kind == NodeKind::Name && value->symbol->isOwner &&
                                   (!isText (value->type) || m_mixed.count (value->symbol) == 0);
                    if (!isOwned && !isNewValue (value))
                    {
                        return false;
                    }
                }
                return true;
            }

            void
            visitChildren (Node* node, bool isKept)
            {
                for (Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    visit (child, isKept);
                }
            }

            /** Adds a value that a variable gets. */
            void
            setValue (const Symbol* variable, Node* value)
            {
                (isNewValue (value) ? m_new : m_mixed).insert (variable);
                visit (value, true);
            }

            /**
             * Goes through an expression or a statement.
             *
             * @param   isKept
             *          whether somebody can still have the value after the statement
             */
            void
            visit (Node* node, bool isKept)
            {
                visit (node, isKept, isKept);
            }

            /**
             * The same for a value of which only a part may be kept.
             *
             * @param   isPartKept
             *          whether somebody can still have what the value points to, such as the text
             * of an element
             */
            void
            visit (Node* node, bool isKept, bool isPartKept)
            {
                if (node->type != nullptr && isPlain (node->type) && !isText (node->type))
                {
                    // a number is copied, whatever it was read from
                    isKept = false;
                    isPartKept = false;
                }
                bool isValue = node->kind == NodeKind::Array || node->kind == NodeKind::Call;
                node->isTemporary = isValue && !isKept && isNewValue (node);
                switch (node->kind)
                {
                    case NodeKind::Name:
                        if (isKept)
                        {
                            m_kept.insert (node->symbol);
                        }
                        break;
                    case NodeKind::Let:
                        m_variables.push_back (node->symbol);
                        setValue (node->symbol, node->lastChild);
                        break;
                    case NodeKind::Assign:
                        visitAssign (node);
                        break;
                    case NodeKind::Return:
                        visitReturn (node);
                        break;
                    case NodeKind::Member:
                        // an array of an object belongs to the variable of the object
                        visit (node->firstChild, isKept && holdsSlices (node->type), isPartKept);
                        break;
                    case NodeKind::Index:
                        // an element is copied, and what it points to is never freed
                        visit (node->firstChild, false, isPartKept);
                        visit (node->lastChild, false);
                        break;
                    case NodeKind::For:
                        // the elements are used in the loop, where a text can be replaced
                        for (Node* child = node->firstChild; child != nullptr; child = child->next)
                        {
                            visit (child, false, child == node->firstChild->next);
                        }
                        break;
                    case NodeKind::Argument:
                    case NodeKind::TryCall:
                        visit (node->firstChild, isKept, isPartKept);
                        break;
                    case NodeKind::Array:
                        // only the array itself is freed after the statement
                        visitChildren (node, isPartKept);
                        break;
                    case NodeKind::Fail:
                        visitChildren (node, true);
                        break;
                    case NodeKind::Call:
                        visitCall (node, isPartKept);
                        break;
                    default:
                        visitChildren (node, false);
                        break;
                }
            }

            void
            visitAssign (Node* node)
            {
                Node* target = node->firstChild;
                if (target->kind == NodeKind::Name)
                {
                    setValue (target->symbol, node->lastChild);
                    return;
                }
                visit (target, false);
                visit (node->lastChild, true);
            }

            void
            visitReturn (Node* node)
            {
                Node* value = node->firstChild;
                if (value == nullptr)
                {
                    return;
                }
                m_results.push_back (value);
                // a variable hands over what it has
                if (value->kind != NodeKind::Name || m_function->isReference)
                {
                    visit (value, true);
                }
            }

            void
            visitCall (Node* node, bool isPartKept)
            {
                Node* argument = node->firstChild->next;
                const Symbol* symbol = node->symbol;
                if (symbol->kind == SymbolKind::Function)
                {
                    for (const Symbol* parameter : symbol->parameters)
                    {
                        // a text, or the arrays of an object without a name, can be others
                        // afterwards
                        bool canChange =
                            parameter->isMutable &&
                            (isText (parameter->type) || getRoot (valueOf (argument)) == nullptr);
                        visit (argument,
                               canChange || (isPartKept &&
                                             symbol->facts.resultOrigins.count (parameter) != 0));
                        argument = argument->next;
                    }
                    return;
                }
                for (int i = 0; argument != nullptr; argument = argument->next, ++i)
                {
                    bool isKept = false;
                    if (symbol->kind == SymbolKind::Class)
                    {
                        // an object frees its arrays itself
                        isKept = isPartKept || ownsArrays (valueOf (argument)->type);
                    }
                    else if (isBuiltin (node, "array"))
                    {
                        isKept = isPartKept;
                    }
                    else if (isBuiltin (node, "append"))
                    {
                        isKept = i == 1;
                    }
                    else
                    {
                        // the value itself is the copy if it is new
                        isKept = isNeedlessCopy (node);
                    }
                    visit (argument, isKept);
                }
            }
        };
    }

    bool
    ownsArrays (const Type* type)
    {
        if (type->is (TypeKind::Slice))
        {
            return true;
        }
        if (type->is (TypeKind::Optional))
        {
            return ownsArrays (type->element);
        }
        if (!type->is (TypeKind::Class))
        {
            return false;
        }
        for (const Symbol* field : type->symbol->fields)
        {
            if (!field->isReference && field->isMutable && ownsArrays (field->type))
            {
                return true;
            }
        }
        return false;
    }

    bool
    isNewValue (const Node* node)
    {
        node = unwrap (node);
        if (node->kind == NodeKind::None)
        {
            return true;
        }
        if (!hasMemory (node->type))
        {
            return false;
        }
        if (node->kind == NodeKind::Array)
        {
            return true;
        }
        if (node->kind == NodeKind::String)
        {
            return node->lexeme.text == "\"\""; // it has no memory
        }
        if (node->kind != NodeKind::Call)
        {
            return false;
        }
        if (node->symbol->kind == SymbolKind::Function)
        {
            return node->symbol->facts.isResultNew;
        }
        if (node->symbol->kind == SymbolKind::Class)
        {
            const Node* argument = node->firstChild->next;
            for (const Symbol* field : node->symbol->fields)
            {
                // only these are freed with the object
                bool isOwned = !field->isReference && field->isMutable && ownsArrays (field->type);
                if (isOwned && !isNewValue (argument))
                {
                    return false;
                }
                argument = argument->next;
            }
            return true;
        }
        return isBuiltin (node, "concat") || isBuiltin (node, "array") ||
               isBuiltin (node, "copy") || isBuiltin (node, "promote");
    }

    bool
    isText (const Type* type)
    {
        return type->is (TypeKind::Str) ||
               (type->is (TypeKind::Optional) && type->element->is (TypeKind::Str));
    }

    bool
    isNeedlessCopy (const Node* node)
    {
        const Node* argument = node->firstChild->next;
        const Type* type = node->type->is (TypeKind::Optional) ? node->type->element : node->type;
        // what the elements of a new array point to does not have to be new
        bool isDeep = type->is (TypeKind::Str) ||
                      (type->is (TypeKind::Slice) && !holdsPointers (type->element));
        return isBuiltin (node, "copy") && isDeep && isNewValue (argument) &&
               unwrap (argument)->context == node->context;
    }

    void
    findReleases (Program& program)
    {
        // each result is new until a function is found that gives back something else, so that
        // functions can call each other
        for (Symbol* function : program.functions)
        {
            function->facts.isResultNew = hasMemory (function->type) && !function->isReference;
        }
        bool isChanged = true;
        while (isChanged)
        {
            isChanged = false;
            for (Symbol* function : program.functions)
            {
                isChanged = ReleaseFinder (function).find () || isChanged;
            }
        }
    }
}
