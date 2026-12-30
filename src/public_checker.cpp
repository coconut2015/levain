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
        /**
         * Checks what 'public' means: another module can only use what is public, and what is
         * public only speaks of what is public.
         */
        class PublicChecker
        {
        public:
            explicit PublicChecker (Program& program)
                : m_program (program)
            {
            }

            void
            check ()
            {
                for (const SyntaxTree* tree : m_program.getTrees ())
                {
                    for (const Node* node = tree->getRoot ()->firstChild; node != nullptr;
                         node = node->next)
                    {
                        checkUses (node);
                        if (node->kind == NodeKind::Class)
                        {
                            checkClass (node->symbol);
                        }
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

            /**
             * What a node uses of a class: a function, a constant, the value of an enum or a field.
             * It is the class itself where an object is made, and nothing if the node uses none.
             */
            static const Symbol*
            getUsed (const Node* node)
            {
                const Symbol* symbol = node->symbol;
                if (node->kind == NodeKind::Member)
                {
                    const Type* type = node->firstChild->type;
                    return type != nullptr && type->is (TypeKind::Class)
                               ? type->symbol->findField (node->lexeme.text)
                               : nullptr;
                }
                if (symbol == nullptr)
                {
                    return nullptr;
                }
                if (node->kind == NodeKind::Name && symbol->maker != nullptr)
                {
                    return symbol->maker;
                }
                bool isCall = node->kind == NodeKind::Call && symbol->kind != SymbolKind::Builtin;
                bool isValue =
                    node->kind == NodeKind::Name &&
                    (symbol->kind == SymbolKind::Constant || symbol->kind == SymbolKind::EnumValue);
                return isCall || isValue ? symbol : nullptr;
            }

            /** Whether others can use something. A field or a function also needs a public class.
             */
            static bool
            isPublic (const Symbol* symbol)
            {
                if (symbol->kind == SymbolKind::EnumValue)
                {
                    return symbol->owner->node->isPublic;
                }
                return symbol->node->isPublic &&
                       (symbol->owner == nullptr || symbol->owner->node->isPublic);
            }

            /** The first field that keeps others from making an object of a class, or nothing. */
            static const Symbol*
            getHiddenField (const Symbol* symbol)
            {
                for (const Symbol* field : symbol->fields)
                {
                    if (!field->node->isPublic)
                    {
                        return field;
                    }
                }
                return nullptr;
            }

            /** Why others cannot use what a node uses, or nothing if they can. */
            static std::string
            findSecret (const Node* node)
            {
                const Symbol* used = getUsed (node);
                if (used == nullptr)
                {
                    return "";
                }
                if (!isPublic (used))
                {
                    bool isField = node->kind == NodeKind::Member;
                    return "'" + (isField ? node->firstChild->type->name + "." : "") + used->name +
                           "' is not public";
                }
                if (used->kind == SymbolKind::Class)
                {
                    if (const Symbol* field = getHiddenField (used))
                    {
                        return "making '" + used->name + "' needs '" + field->name +
                               "', which is not public";
                    }
                }
                return "";
            }

            void
            checkUses (const Node* node)
            {
                const Symbol* used = getUsed (node);
                if (used != nullptr && used->node->tree->getModule () != node->tree->getModule ())
                {
                    std::string secret = findSecret (node);
                    if (!secret.empty ())
                    {
                        report (node, secret);
                    }
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    checkUses (child);
                }
            }

            void
            checkClass (const Symbol* symbol)
            {
                for (const Node* node = symbol->node->firstChild->next; node != nullptr;
                     node = node->next)
                {
                    if (!node->isPublic)
                    {
                        continue;
                    }
                    if (!symbol->node->isPublic)
                    {
                        report (node,
                                "'" + symbol->name + "' is not public, so nobody could reach this");
                    }
                    else if (node->kind == NodeKind::Function)
                    {
                        checkFunction (node->symbol);
                    }
                    else
                    {
                        const Symbol* member = node->kind == NodeKind::Field
                                                   ? symbol->findField (node->lexeme.text)
                                                   : node->symbol;
                        requirePublicType (node, member->type);
                    }
                }
            }

            void
            checkFunction (const Symbol* function)
            {
                requirePublicType (function->node, function->type);
                for (const Symbol* parameter : function->parameters)
                {
                    requirePublicType (parameter->node, parameter->type);
                }
                for (const auto& [error, way] : function->errors)
                {
                    if (!isPublic (error))
                    {
                        report (function->node, "this is public and can fail with '" + error->name +
                                                    "', which is not public" +
                                                    (way.empty () ? "" : "; it comes from " + way));
                    }
                }
                const Node* contracts = function->node->firstChild->next->next->next;
                for (const Node* node = contracts->firstChild; node != nullptr; node = node->next)
                {
                    if (node->kind == NodeKind::FailsOnly)
                    {
                        for (const Node* error = node->firstChild; error != nullptr;
                             error = error->next)
                        {
                            if (!isPublic (error->symbol) &&
                                function->errors.count (error->symbol) == 0)
                            {
                                report (error, "'" + error->symbol->name +
                                                   "' is not public, and this function is");
                            }
                        }
                    }
                    else
                    {
                        checkContract (node);
                    }
                }
            }

            void
            checkContract (const Node* node)
            {
                std::string secret = findSecret (node);
                if (!secret.empty ())
                {
                    report (node, secret + ", and this contract is");
                    return;
                }
                if (node->declaredType != nullptr && node->declaredType->type != nullptr)
                {
                    requirePublicType (node->declaredType, node->declaredType->type);
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    checkContract (child);
                }
            }

            void
            requirePublicType (const Node* node, const Type* type)
            {
                while (type->is (TypeKind::Slice) || type->is (TypeKind::Optional))
                {
                    type = type->element;
                }
                if (type->symbol != nullptr && !type->symbol->node->isPublic)
                {
                    report (node, "this is public, and '" + type->name + "' is not");
                }
            }
        };
    }

    void
    checkPublic (Program& program)
    {
        PublicChecker (program).check ();
    }
}
