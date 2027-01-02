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
#include <cctype>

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
                findShown ();
                for (const SyntaxTree* tree : m_program.getTrees ())
                {
                    for (const Node* node = tree->getRoot ()->firstChild; node != nullptr;
                         node = node->next)
                    {
                        checkDeclaration (node);
                        checkAsked (node, node);
                    }
                }
                for (const Symbol* symbol : m_program.classes)
                {
                    if (symbol->instance != nullptr)
                    {
                        checkDeclaration (symbol->node);
                    }
                }
                for (const Symbol* function : m_program.functions)
                {
                    if (function->instance != nullptr || function->enclosing != nullptr)
                    {
                        checkUses (function->node);
                        if (isPublic (function) && !isInvariant (function))
                        {
                            checkFunction (function);
                        }
                    }
                }
                for (const Node* node : m_program.arguments)
                {
                    checkUses (node);
                }
                for (const Symbol* function : m_program.functions)
                {
                    const Symbol* known =
                        isPublic (function) ? nullptr : findPublicCaller (function);
                    if (known != nullptr)
                    {
                        checkSecretExceptions (function, "others call this as '" + known->name +
                                                             "', and it can throw '");
                    }
                }
            }

        private:
            Program& m_program;

            // a template is checked with its types, since only then its names mean something
            void
            checkDeclaration (const Node* node)
            {
                if (node->symbol != nullptr && node->symbol->isTemplate)
                {
                    return;
                }
                checkUses (node);
                if (node->kind == NodeKind::Class)
                {
                    checkBase (node->symbol);
                    checkClass (node->symbol);
                }
            }

            /** Checks that others know the interfaces that a public class and its functions ask
             * for. */
            void
            checkAsked (const Node* node, const Node* owner)
            {
                if (!node->isPublic ||
                    (node->kind != NodeKind::Class && node->kind != NodeKind::Function))
                {
                    return;
                }
                for (const Node* line = node->firstChild->firstChild; line != nullptr;
                     line = line->next)
                {
                    for (const Node* parameter = line->firstChild;
                         line->kind == NodeKind::Template && parameter != nullptr;
                         parameter = parameter->next)
                    {
                        if (parameter->declaredType != nullptr)
                        {
                            requireKnown (parameter->declaredType, owner);
                        }
                    }
                }
                for (const Node* member = node->firstChild->next;
                     node->kind == NodeKind::Class && member != nullptr; member = member->next)
                {
                    checkAsked (member, node);
                }
            }

            /**
             * Checks the interface that a template asks for, and the types and constants in it.
             *
             * @param   owner
             *          the class that the template is or is in, whose constants need no class
             */
            void
            requireKnown (const Node* type, const Node* owner)
            {
                const Symbol* symbol = type->symbol;
                if (type->kind == NodeKind::TypeName && symbol != nullptr &&
                    !symbol->node->isPublic)
                {
                    reportUnknown (type, symbol->name);
                }
                if (type->kind == NodeKind::Name)
                {
                    requireKnownConstant (type, owner, owner->symbol->name);
                }
                if (type->kind == NodeKind::Member && type->firstChild->symbol != nullptr)
                {
                    for (symbol = type->firstChild->symbol; symbol != nullptr;
                         symbol = symbol->base)
                    {
                        requireKnownConstant (type, symbol->node, symbol->name);
                    }
                }
                for (const Node* child = type->firstChild; child != nullptr; child = child->next)
                {
                    requireKnown (child, owner);
                }
            }

            /** Checks a constant, if this is the class that has it. */
            void
            requireKnownConstant (const Node* use, const Node* owner, const std::string& name)
            {
                for (const Node* member = owner->firstChild->next; member != nullptr;
                     member = member->next)
                {
                    if (member->kind == NodeKind::Const && !member->isPublic &&
                        member->lexeme.text == use->lexeme.text)
                    {
                        reportUnknown (use, name + "." + std::string (use->lexeme.text));
                    }
                }
            }

            void
            reportUnknown (const Node* node, const std::string& name)
            {
                report (node, "not-public",
                        "'" + name + "' is not public, so others cannot know what this asks for");
            }

            /**
             * Whether the code of a template got a class with its types. Whoever wrote the types
             * can use the class, so the template can do that too.
             */
            static bool
            isHandedIn (const Node* node, const Symbol* symbol)
            {
                if (symbol->owner != nullptr)
                {
                    symbol = symbol->owner;
                }
                for (const Instance* instance = node->instance; instance != nullptr;
                     instance = instance->use->instance)
                {
                    // a template in a class that is one too got both
                    const Symbol* owner = instance->source->owner;
                    if (instance->has (symbol) || (owner != nullptr && owner->instance != nullptr &&
                                                   owner->instance->has (symbol)))
                    {
                        return true;
                    }
                }
                return false;
            }

            /**
             * Finds a use of a template by a module that cannot use what is private in another one.
             * The code of a template can do with an object what those can who gave it, and no more.
             * So what it can do has to be right for all who use it with the same types.
             */
            static const Node*
            findStranger (const Instance* instance, const std::string& module,
                          std::set<const Instance*>& seen)
            {
                if (!seen.insert (instance).second)
                {
                    return nullptr;
                }
                for (const Node* use : instance->uses)
                {
                    if (use->tree->getModule () == module)
                    {
                        continue;
                    }
                    const Node* stranger =
                        use->instance == nullptr ? use : findStranger (use->instance, module, seen);
                    if (stranger != nullptr)
                    {
                        return stranger;
                    }
                }
                return nullptr;
            }

            static const Node*
            findStranger (const Node* node, const Symbol* used)
            {
                std::set<const Instance*> seen;
                return node->instance == nullptr
                           ? node
                           : findStranger (node->instance, used->node->tree->getModule (), seen);
            }

            /** Whether the module that gave a template its types can use a class. */
            bool
            isKnownToUser (const Node* node, const Symbol* symbol) const
            {
                for (const Instance* instance = node->instance; instance != nullptr;
                     instance = instance->use->instance)
                {
                    if (m_program.canUse (instance->use->tree, symbol->node->tree->getModule ()))
                    {
                        return true;
                    }
                }
                return false;
            }

            void
            report (const Node* node, const char* name, const std::string& message)
            {
                Diagnostic diagnostic = diagnose (node, name, message);
                for (const Diagnostic& other : m_program.diagnostics)
                {
                    if (std::tie (other.path, other.line, other.column, other.message) ==
                        std::tie (diagnostic.path, diagnostic.line, diagnostic.column,
                                  diagnostic.message))
                    {
                        return; // the argument of a template can be found in two ways
                    }
                }
                m_program.diagnostics.push_back (std::move (diagnostic));
            }

            /**
             * What a node uses of a class: a function, a constant, the value of an enum or a field.
             * It is the class itself where an object is made, and nothing if the node uses none.
             */
            static const Symbol*
            getUsed (const Node* node)
            {
                const Symbol* symbol = node->symbol;
                if (node->kind == NodeKind::Member && node->isAdded)
                {
                    return nullptr; // somebody wrote a call of its getter, which is public
                }
                if (node->kind == NodeKind::Call && node->isAdded)
                {
                    return nullptr; // what 'send' and a loop do with a MessageQueue<T>
                }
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
            bool
            isPublic (const Symbol* symbol) const
            {
                if (symbol->kind == SymbolKind::EnumValue)
                {
                    return symbol->owner->node->isPublic;
                }
                return symbol->node->isPublic &&
                       (symbol->owner == nullptr || symbol->owner->node->isPublic ||
                        (!symbol->node->isStatic && m_shown.count (symbol->owner) != 0));
            }

            /** Classes that are not public, but a public one inherits what is public in them. */
            std::set<const Symbol*> m_shown;

            void
            findShown ()
            {
                for (const Symbol* symbol : m_program.classes)
                {
                    const Symbol* base = symbol->base;
                    for (; symbol->node->isPublic && base != nullptr; base = base->base)
                    {
                        if (!base->node->isPublic)
                        {
                            m_shown.insert (base);
                        }
                    }
                }
            }

            /** The first field that keeps others from making an object of a class, or nothing. */
            static const Symbol*
            getHiddenField (const Symbol* symbol)
            {
                if (isTransactionType (symbol->type))
                {
                    return nullptr; // only a 'transaction' makes one, which is checked before
                }
                if (isContextType (symbol->type) || isForTasks (symbol->type))
                {
                    return nullptr; // everybody gives it its content
                }
                for (const Symbol* field : symbol->fields)
                {
                    if (!field->node->isPublic && !isGivenMessage (field))
                    {
                        return field;
                    }
                }
                return nullptr;
            }

            /** Whoever makes an exception gives it a message, although only the class reads it. */
            static bool
            isGivenMessage (const Symbol* field)
            {
                return field->name == "message" &&
                       field->node->tree->getName () == std::string (SYSTEM_MODULE) + ":Exception";
            }

            /** How to read a field of an exception or error, for a message. */
            static std::string
            getReader (const Symbol* field)
            {
                const std::string file = field->node->tree->getName ();
                const std::string system = std::string (SYSTEM_MODULE) + ":";
                if (field->kind == SymbolKind::Function || field->name.empty () ||
                    (file != system + "Exception" && file != system + "Error" &&
                     file != system + "Transaction"))
                {
                    return "";
                }
                std::string name = field->name;
                name[0] = char (std::toupper (static_cast<unsigned char> (name[0])));
                return "; use 'get" + name + " ()'";
            }

            /** Why others cannot use what a node uses, or nothing if they can. */
            std::string
            findSecret (const Node* node, const Node* writer) const
            {
                const Symbol* used = getUsed (node);
                if (used == nullptr || findStranger (writer, used) == nullptr)
                {
                    return "";
                }
                if (!isPublic (used))
                {
                    bool isField = node->kind == NodeKind::Member;
                    return "'" + (isField ? node->firstChild->type->name + "." : "") + used->name +
                           "' is not public" + (isField ? getReader (used) : "");
                }
                if (used->kind == SymbolKind::Class)
                {
                    const Symbol* field = getHiddenField (used);
                    if (field != nullptr)
                    {
                        return "making '" + used->name + "' needs '" + field->name +
                               "', which is not public";
                    }
                }
                return "";
            }

            /** The class or enum that a type is made of, or nothing. */
            static const Symbol*
            getClass (const Type* type)
            {
                while (type != nullptr &&
                       (type->is (TypeKind::Slice) || type->is (TypeKind::Optional) ||
                        type->is (TypeKind::Constant) || type->is (TypeKind::Link)))
                {
                    type = type->element;
                }
                return type == nullptr ? nullptr : type->symbol;
            }

            /**
             * A class that a node uses without naming it, of a module that its own one does not
             * depend on. Or nothing.
             */
            const Symbol*
            findUnknown (const Node* node) const
            {
                auto isUnknown = [&] (const Symbol* symbol)
                {
                    return symbol != nullptr && !isKnownToUser (node, symbol) &&
                           !m_program.canUse (node->tree, symbol->node->tree->getModule ());
                };
                const Symbol* symbol = getClass (node->type);
                if (isUnknown (symbol))
                {
                    return symbol;
                }
                const Symbol* used = getUsed (node);
                if (used != nullptr && used->kind == SymbolKind::Function)
                {
                    for (const Symbol* parameter : used->parameters)
                    {
                        symbol = getClass (parameter->type);
                        if (isUnknown (symbol))
                        {
                            return symbol;
                        }
                    }
                }
                return nullptr;
            }

            void
            checkUses (const Node* node)
            {
                if (node->isAdded &&
                    (node->kind == NodeKind::Function || node->kind == NodeKind::CallStatement))
                {
                    return; // the compiler releases what it has to, whoever can see it
                }
                if (const Symbol* symbol = findUnknown (node))
                {
                    report (node, "wrong-import",
                            "this uses '" + symbol->name + "', and '" + node->tree->getModule () +
                                "' does not depend on '" + symbol->node->tree->getModule () + "'");
                    return;
                }
                const Symbol* used = getUsed (node);
                if (node->isWhole)
                {
                    // the base class has made the fields that only it can see
                }
                else if (used != nullptr && used->kind == SymbolKind::Class &&
                         used->node->tree->getModule () == node->tree->getModule ())
                {
                    checkInheritedFields (node, used);
                }
                else if (used != nullptr &&
                         used->node->tree->getModule () != node->tree->getModule ())
                {
                    std::string secret = findSecret (node, node);
                    if (!secret.empty ())
                    {
                        const Node* stranger = findStranger (node, used);
                        if (stranger != node)
                        {
                            secret = "this template needs more than '" +
                                     stranger->tree->getModule () + "' can use: " + secret + " (" +
                                     m_program.getPlace (node) + ")";
                        }
                        report (stranger, "not-public", secret);
                    }
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    checkUses (child);
                }
            }

            /** Checks that a class of this module does not need a value that is none of its
             * business. */
            void
            checkInheritedFields (const Node* node, const Symbol* symbol)
            {
                for (const Symbol* field : symbol->fields)
                {
                    if (!field->node->isPublic && !isGivenMessage (field) &&
                        field->node->tree->getModule () != node->tree->getModule ())
                    {
                        report (node, "not-public",
                                "making '" + symbol->name + "' needs '" + field->name +
                                    "', which another module has and is not public");
                        return;
                    }
                }
            }

            void
            checkBase (const Symbol* symbol)
            {
                const Symbol* base = symbol->base;
                if (base == nullptr)
                {
                    return;
                }
                if (base->node->tree->getModule () != symbol->node->tree->getModule () &&
                    !base->node->isPublic)
                {
                    report (symbol->node->declaredType, "not-public",
                            "'" + base->name + "' is not public");
                }
                for (const auto& [name, member] : symbol->members)
                {
                    const Symbol* other = member->overridden;
                    if (other != nullptr && !isPublic (other) &&
                        other->node->tree->getModule () != symbol->node->tree->getModule ())
                    {
                        report (member->node, "not-public",
                                "'" + other->name +
                                    "' is not public, so only its own module can "
                                    "replace it");
                    }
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
                    if (!symbol->node->isPublic && (node->isStatic || m_shown.count (symbol) == 0))
                    {
                        report (node, "not-public",
                                "'" + symbol->name + "' is not public, so nobody could reach this");
                    }
                    else if (node->symbol != nullptr && node->symbol->isTemplate)
                    {
                        // checked with its types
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

            /** A public function that others can call and that comes here, or nothing. */
            const Symbol*
            findPublicCaller (const Symbol* function) const
            {
                std::vector<const Symbol*> others (function->callers.begin (),
                                                   function->callers.end ());
                if (function->overridden != nullptr)
                {
                    others.push_back (function->overridden);
                }
                for (const Symbol* other : others)
                {
                    if (isPublic (other))
                    {
                        return other;
                    }
                    if (const Symbol* found = findPublicCaller (other))
                    {
                        return found;
                    }
                }
                return nullptr;
            }

            /**
             * Whether a function of a template has a type that is as secret as the exception. Then
             * only the module of both can call it.
             */
            bool
            isForSecret (const Symbol* function, const Symbol* exception) const
            {
                const Instance* instances[] = {function->instance, function->owner->instance};
                return std::any_of (
                    m_program.classes.begin (), m_program.classes.end (),
                    [&] (const Symbol* symbol)
                    {
                        return !isPublic (symbol) &&
                               symbol->node->tree->getModule () ==
                                   exception->node->tree->getModule () &&
                               std::any_of (
                                   std::begin (instances), std::end (instances),
                                   [&] (const Instance* instance)
                                   { return instance != nullptr && instance->has (symbol); });
                    });
            }

            /** An exception that is not public never gets out, also not as one that it inherits
             * from. */
            void
            checkSecretExceptions (const Symbol* function, const std::string& what)
            {
                for (const auto& [exception, way] : function->exceptionsNow)
                {
                    if (!exception.isOpen && !isPublic (exception.symbol) &&
                        !isForSecret (function, exception.symbol))
                    {
                        report (function->node, "not-public",
                                what + exception.symbol->name + "', which is not public" +
                                    (way.empty () ? "" : "; it comes from " + way));
                    }
                }
            }

            void
            checkFunction (const Symbol* function)
            {
                requirePublicType (function->node, function->type);
                for (const Symbol* parameter : function->parameters)
                {
                    // others know a class that inherits, and nobody sees what a lambda uses
                    if (parameter->name == "this" || parameter->isCaptured)
                    {
                        continue;
                    }
                    requirePublicType (parameter->node, parameter->type);
                }
                for (const Symbol* parameter : function->functions)
                {
                    const Symbol* lambda = parameter->type->symbol;
                    requirePublicType (parameter->node, lambda->type);
                    for (const Symbol* own : lambda->parameters)
                    {
                        if (!own->isCaptured)
                        {
                            requirePublicType (parameter->node, own->type);
                        }
                    }
                }
                checkSecretExceptions (function, "this is public and can throw '");
                for (const Symbol* other = function->overridden;
                     other != nullptr && !isPublic (other); other = other->overridden)
                {
                    checkContracts (function, other); // nobody else looks at these
                }
                checkContracts (function, function);
            }

            /** Checks what a public function says, or what one that it replaces says for it. */
            void
            checkContracts (const Symbol* function, const Symbol* writer)
            {
                const Node* contracts = writer->node->firstChild->next->next->next;
                for (const Node* node = contracts->firstChild; node != nullptr; node = node->next)
                {
                    const Node* names = node->kind == NodeKind::ThrowsOnly ? node
                                        : node->kind == NodeKind::EnsuresThrown
                                            ? node->firstChild->next
                                            : nullptr;
                    if (names != nullptr)
                    {
                        for (const Node* exception = names->firstChild; exception != nullptr;
                             exception = exception->next)
                        {
                            if (!isPublic (exception->symbol) &&
                                std::none_of (function->exceptionsNow.begin (),
                                              function->exceptionsNow.end (),
                                              [&] (const auto& entry)
                                              {
                                                  return !entry.first.isOpen &&
                                                         entry.first.symbol == exception->symbol;
                                              }))
                            {
                                report (exception, "not-public",
                                        "'" + exception->symbol->name +
                                            "' is not public, and this function is");
                            }
                        }
                    }
                    if (node->kind == NodeKind::EnsuresThrown)
                    {
                        checkContract (node->firstChild);
                    }
                    else if (names == nullptr)
                    {
                        checkContract (node);
                    }
                }
            }

            void
            checkContract (const Node* node)
            {
                if (node->kind == NodeKind::Name && node->symbol != nullptr &&
                    node->symbol->isCaptured)
                {
                    return; // nobody wrote this
                }
                // a class shows what it has from an interface as if it was written there
                std::string secret = findSecret (node, getWriter (node));
                if (!secret.empty ())
                {
                    report (node, "not-public", secret + ", and this contract is");
                    return;
                }
                // also a type that is not written, as that of 'Kind.fromNumber (1)'
                const Symbol* symbol = findHidden (node, node->type);
                if (symbol != nullptr)
                {
                    report (node, "not-public",
                            "'" + symbol->name + "' is not public, and this contract is");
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

            /** A class of a type that is not public, also one that a template has, or nothing. */
            static const Symbol*
            findHidden (const Node* node, const Type* type)
            {
                const Symbol* symbol = getClass (type);
                if (symbol == nullptr || isHandedIn (node, symbol))
                {
                    return nullptr;
                }
                if (!symbol->node->isPublic)
                {
                    return symbol;
                }
                if (symbol->instance != nullptr)
                {
                    for (const Type* other : symbol->instance->types)
                    {
                        if (const Symbol* hidden = findHidden (node, other))
                        {
                            return hidden;
                        }
                    }
                }
                return nullptr;
            }

            void
            requirePublicType (const Node* node, const Type* type)
            {
                if (const Symbol* symbol = findHidden (node, type))
                {
                    report (node, "not-public",
                            "this is public, and '" + symbol->name + "' is not");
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
