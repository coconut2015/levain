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
#include <charconv>
#include <cstdint>
#include <limits>
#include <utility>

namespace levain
{
    namespace
    {
        /** Leaves a statement or a declaration that has a mistake. */
        struct Mistake
        {
        };

        class TypeChecker
        {
        public:
            explicit TypeChecker (Program& program)
                : m_program (program)
                , m_i64 (program.getBasicType ("i64"))
                , m_f64 (program.getBasicType ("f64"))
                , m_bool (program.getBasicType ("bool"))
                , m_str (program.getBasicType ("str"))
                , m_nothing (program.getBasicType ("nothing"))
                , m_none (program.getBasicType ("none"))
            {
            }

            void
            check ()
            {
                const Node* root = m_program.getTree ().getRoot ();
                for (const char* name : {"print", "copy", "promote", "old", "visited", "array",
                                         "append", "memory_used", "wrapping_add", "wrapping_sub",
                                         "wrapping_mul"})
                {
                    m_globals[name] = m_program.addSymbol (SymbolKind::Builtin, name, nullptr);
                }
                for (Node* node = root->firstChild; node != nullptr; node = node->next)
                {
                    attempt ([&] { declare (node); });
                }
                for (Node* node = root->firstChild; node != nullptr; node = node->next)
                {
                    if (node->kind == NodeKind::Struct && node->symbol != nullptr)
                    {
                        resolveFields (node->symbol);
                    }
                }
                for (Node* node = root->firstChild; node != nullptr; node = node->next)
                {
                    if (node->kind == NodeKind::Struct && node->symbol != nullptr)
                    {
                        attempt ([&] { orderStruct (node->symbol); });
                    }
                }
                if (!m_program.diagnostics.empty ())
                {
                    return;
                }
                for (Node* node = root->firstChild; node != nullptr; node = node->next)
                {
                    if (node->kind == NodeKind::Const)
                    {
                        attempt ([&] { checkConstant (node); });
                    }
                    else if (node->kind == NodeKind::Function)
                    {
                        attempt ([&] { resolveSignature (node->symbol); });
                    }
                }
                if (!m_program.diagnostics.empty ())
                {
                    return;
                }
                for (Symbol* function : m_program.functions)
                {
                    checkFunction (function);
                }
            }

        private:
            typedef std::map<std::string, Symbol*, std::less<>> Scope;

            /** A for loop over a slice. */
            struct Loop
            {
                Symbol* values; // the slice, if it is a variable, for visited ()
                std::vector<const Symbol*> changes; // the variables whose elements it can go through
            };

            Program& m_program;
            const Type* m_i64;
            const Type* m_f64;
            const Type* m_bool;
            const Type* m_str;
            const Type* m_nothing;
            const Type* m_none;
            Scope m_globals;
            std::vector<Scope> m_scopes;
            std::set<Symbol*> m_present; // optional variables that are known to have a value
            std::map<Symbol*, int> m_structState;
            std::vector<Loop> m_loops;
            /** Variables that can change and whose elements are returned, and where. */
            std::vector<std::pair<const Node*, const Symbol*>> m_returned;
            Symbol* m_function = nullptr;
            int m_context = 0;
            int m_loopDepth = 0;
            bool m_inEnsures = false;
            bool m_inOld = false;
            bool m_inInvariant = false;
            bool m_inFinally = false;

            ////////////////////////////////////////////////////////////////////
            // Mistakes
            ////////////////////////////////////////////////////////////////////

            void
            report (const Node* node, const std::string& message)
            {
                m_program.diagnostics.push_back (
                    Diagnostic{node->lexeme.line, node->lexeme.column, message});
            }

            [[noreturn]] void
            fail (const Node* node, const std::string& message)
            {
                report (node, message);
                throw Mistake ();
            }

            [[noreturn]] void
            unsupported (const Node* node, const std::string& what)
            {
                fail (node, what + " is not supported yet");
            }

            template <class Action>
            void
            attempt (Action action)
            {
                try
                {
                    action ();
                }
                catch (const Mistake&)
                {
                    // it is reported; go on with the next one
                }
            }

            ////////////////////////////////////////////////////////////////////
            // Declarations
            ////////////////////////////////////////////////////////////////////

            void
            declare (Node* node)
            {
                SymbolKind kind = node->kind == NodeKind::Function ? SymbolKind::Function
                                  : node->kind == NodeKind::Struct ? SymbolKind::Struct
                                                                   : SymbolKind::Constant;
                std::string name (node->lexeme.text);
                if (m_program.getBasicType (name) != nullptr || m_globals.count (name) != 0)
                {
                    fail (node, "there is already something named '" + name + "'");
                }
                Symbol* symbol = m_program.addSymbol (kind, name, node);
                node->symbol = symbol;
                m_globals[name] = symbol;
                if (kind == SymbolKind::Function)
                {
                    m_program.functions.push_back (symbol);
                }
                if (kind == SymbolKind::Struct)
                {
                    Type type{TypeKind::Struct, name};
                    type.symbol = symbol;
                    symbol->type = m_program.getType (type);
                }
                checkAnnotations (node, node->firstChild);
            }

            void
            checkAnnotations (const Node* owner, const Node* annotations)
            {
                for (Node* node = annotations->firstChild; node != nullptr; node = node->next)
                {
                    if (node->kind == NodeKind::Doc)
                    {
                        continue;
                    }
                    std::string_view name = node->lexeme.text;
                    bool isBlock = owner->kind == NodeKind::Block;
                    bool isLoop = owner->kind == NodeKind::For || owner->kind == NodeKind::While;
                    if (name == "error" && owner->kind == NodeKind::Struct)
                    {
                        owner->symbol->isError = true;
                    }
                    else if (name == "no_alloc" &&
                             (owner->kind == NodeKind::Function || isBlock || isLoop))
                    {
                        // checkEffects () enforces it
                    }
                    else if (name == "unproven" && isBlock)
                    {
                        if (node->firstChild == nullptr ||
                            node->firstChild->kind != NodeKind::String)
                        {
                            fail (node, "'@unproven' needs a reason, such as "
                                        "@unproven(\"vendor library\")");
                        }
                    }
                    else if (name == "context" && isBlock)
                    {
                        checkContextArguments (node);
                    }
                    else
                    {
                        unsupported (node, "'@" + std::string (name) + "' here");
                    }
                }
            }

            void
            checkContextArguments (Node* annotation)
            {
                Node* argument = annotation->firstChild;
                if (argument == nullptr)
                {
                    return;
                }
                if (argument->next != nullptr || argument->kind != NodeKind::Argument ||
                    argument->lexeme.text != "limit" ||
                    argument->firstChild->kind != NodeKind::Size)
                {
                    fail (annotation, "write the limit of a context as @context(limit: 64MB)");
                }
                std::string_view size = argument->firstChild->lexeme.text;
                std::uint32_t number = 0;
                std::from_chars_result result =
                    std::from_chars (size.data (), size.data () + size.size () - 2, number);
                if (result.ec != std::errc () || number == 0 || number > 4095)
                {
                    fail (argument, "the limit of a context is from 1 to 4095 KB, MB or GB");
                }
            }

            void
            resolveFields (Symbol* symbol)
            {
                for (Node* node = symbol->node->firstChild->next; node != nullptr;
                     node = node->next)
                {
                    attempt (
                        [&]
                        {
                            checkAnnotations (node, node->firstChild);
                            std::string name (node->lexeme.text);
                            if (symbol->findField (name) != nullptr)
                            {
                                fail (node, "there is already a field named '" + name + "'");
                            }
                            Symbol* field =
                                m_program.addSymbol (SymbolKind::Variable, name, node);
                            symbol->fields.push_back (field);
                            field->type = resolveType (node->firstChild->next);
                        });
                }
            }

            // C++ needs a struct after those that it contains
            void
            orderStruct (Symbol* symbol)
            {
                int& state = m_structState[symbol];
                if (state == 2)
                {
                    return;
                }
                if (state == 1)
                {
                    fail (symbol->node, "'" + symbol->name +
                                            "' contains itself; use a slice for the inner ones");
                }
                state = 1;
                for (const Symbol* field : symbol->fields)
                {
                    const Type* type = field->type;
                    while (type != nullptr && type->is (TypeKind::Optional))
                    {
                        type = type->element;
                    }
                    if (type != nullptr && type->is (TypeKind::Struct))
                    {
                        orderStruct (type->symbol);
                    }
                    if (symbol->isError && field->type != nullptr && holdsSlices (field->type))
                    {
                        fail (field->node, "an error outlives the memory of its function, so it "
                                           "cannot hold a slice");
                    }
                }
                m_structState[symbol] = 2;
                m_program.structs.push_back (symbol);
            }

            const Type*
            resolveType (Node* node)
            {
                if (node->kind == NodeKind::SliceType)
                {
                    return m_program.getSlice (resolveType (node->firstChild));
                }
                if (node->kind == NodeKind::OptionalType)
                {
                    const Type* element = resolveType (node->firstChild);
                    if (element->is (TypeKind::Optional))
                    {
                        fail (node, "a value cannot be optional twice");
                    }
                    return m_program.getOptional (element);
                }
                if (node->firstChild != nullptr)
                {
                    unsupported (node, "a type in a module");
                }
                std::string_view name = node->lexeme.text;
                const Type* basic = m_program.getBasicType (name);
                if (basic != nullptr && basic != m_nothing && basic != m_none)
                {
                    return basic;
                }
                auto found = m_globals.find (name);
                if (found == m_globals.end () || found->second->kind != SymbolKind::Struct)
                {
                    fail (node, "there is no type named '" + std::string (name) + "'");
                }
                return found->second->type;
            }

            void
            checkConstant (Node* node)
            {
                Node* typeNode = node->firstChild->next;
                const Type* type = resolveType (typeNode);
                if (!type->is (TypeKind::Int) && !type->is (TypeKind::Float) &&
                    !type->is (TypeKind::Bool) && !type->is (TypeKind::Str))
                {
                    fail (typeNode, "a constant is a number, a bool or a str");
                }
                Node* value = typeNode->next;
                requireConstant (value);
                expect (value, type);
                if (type == m_str && value->kind != NodeKind::String &&
                    value->kind != NodeKind::Name)
                {
                    fail (value, "a constant str is a literal");
                }
                // only now, so that a constant can use only those before it
                node->symbol->type = type;
                m_program.constants.push_back (node->symbol);
            }

            void
            requireConstant (const Node* node)
            {
                if (node->kind == NodeKind::Call || node->kind == NodeKind::Array ||
                    node->kind == NodeKind::ForAll || node->kind == NodeKind::Exists)
                {
                    fail (node, "a constant can only use literals, operators and constants");
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    requireConstant (child);
                }
            }

            void
            resolveSignature (Symbol* function)
            {
                Node* parameters = function->node->firstChild->next;
                for (Node* node = parameters->firstChild; node != nullptr; node = node->next)
                {
                    checkAnnotations (node, node->firstChild);
                    std::string name (node->lexeme.text);
                    for (const Symbol* other : function->parameters)
                    {
                        if (other->name == name)
                        {
                            fail (node, "there is already a parameter named '" + name + "'");
                        }
                    }
                    Symbol* symbol = m_program.addSymbol (SymbolKind::Variable, name, node);
                    symbol->isParameter = true;
                    node->symbol = symbol;
                    Node* type = node->firstChild->next;
                    if (type->kind == NodeKind::Mutable)
                    {
                        symbol->isMutable = true;
                        type = type->firstChild;
                    }
                    symbol->type = resolveType (type);
                    function->parameters.push_back (symbol);
                }
                Node* result = parameters->next;
                function->type =
                    result->firstChild == nullptr ? m_nothing : resolveType (result->firstChild);
                if (function->name == "main" &&
                    (!function->parameters.empty () || function->type != m_nothing))
                {
                    fail (function->node, "'main' takes no parameters and returns nothing");
                }
            }

            void
            checkFunction (Symbol* function)
            {
                m_function = function;
                m_context = 0;
                m_loopDepth = 0;
                m_present.clear ();
                m_returned.clear ();
                m_scopes.assign (1, Scope ());
                for (Symbol* parameter : function->parameters)
                {
                    attempt ([&] { addToScope (parameter); });
                }
                Node* contracts = function->node->firstChild->next->next->next;
                for (Node* node = contracts->firstChild; node != nullptr; node = node->next)
                {
                    attempt ([&] { checkContract (node); });
                }
                Node* body = contracts->next;
                std::size_t mistakes = m_program.diagnostics.size ();
                bool ends = checkBlock (body, body->firstChild);
                // a statement with a mistake may be the one that returns
                if (!ends && function->type != m_nothing &&
                    m_program.diagnostics.size () == mistakes)
                {
                    report (function->node,
                            "'" + function->name + "' can end without returning a value");
                }
            }

            void
            checkContract (Node* node)
            {
                if (node->kind == NodeKind::Requires)
                {
                    expect (node->firstChild, m_bool);
                }
                else if (node->kind == NodeKind::Ensures)
                {
                    m_scopes.emplace_back ();
                    if (m_function->type != m_nothing)
                    {
                        Symbol* result =
                            m_program.addSymbol (SymbolKind::Variable, "result", node);
                        result->type = m_function->type;
                        addToScope (result);
                    }
                    m_inEnsures = true;
                    std::set<Symbol*> present = m_present;
                    attempt ([&] { expect (node->firstChild, m_bool); });
                    m_present = present;
                    m_inEnsures = false;
                    m_scopes.pop_back ();
                }
                else if (node->kind == NodeKind::FailsOnly)
                {
                    for (Node* type = node->firstChild; type != nullptr; type = type->next)
                    {
                        type->symbol = resolveError (type);
                    }
                }
                else
                {
                    std::string_view limit = node->lexeme.text;
                    if (node->firstChild != nullptr || (limit != "fails" && limit != "allocates" && limit != "faults"))
                    {
                        unsupported (node, "'never " + std::string (limit) + "'");
                    }
                }
            }

            Symbol*
            resolveError (Node* node)
            {
                const Type* type = resolveType (node);
                if (!type->is (TypeKind::Struct) || !type->symbol->isError)
                {
                    fail (node, "'" + type->name + "' is not an error; mark the struct '@error'");
                }
                return type->symbol;
            }

            ////////////////////////////////////////////////////////////////////
            // Scopes
            ////////////////////////////////////////////////////////////////////

            void
            addToScope (Symbol* symbol)
            {
                if (find (symbol->name) != nullptr ||
                    m_program.getBasicType (symbol->name) != nullptr)
                {
                    fail (symbol->node, "there is already something named '" + symbol->name +
                                            "'; choose another name");
                }
                m_scopes.back ()[symbol->name] = symbol;
            }

            Symbol*
            find (std::string_view name)
            {
                for (auto scope = m_scopes.rbegin (); scope != m_scopes.rend (); ++scope)
                {
                    auto found = scope->find (name);
                    if (found != scope->end ())
                    {
                        return found->second;
                    }
                }
                auto found = m_globals.find (name);
                return found == m_globals.end () ? nullptr : found->second;
            }

            // a variable without a type comes from a statement that has a mistake
            Symbol*
            addVariable (Node* node, const Type* type, bool isMutable, int region)
            {
                Symbol* symbol = m_program.addSymbol (SymbolKind::Variable,
                                                      std::string (node->lexeme.text), node);
                symbol->type = type;
                symbol->isMutable = isMutable;
                symbol->depth = m_context;
                symbol->region = isMutable ? m_context : region;
                node->symbol = symbol;
                addToScope (symbol);
                return symbol;
            }

            ////////////////////////////////////////////////////////////////////
            // Statements. Each returns whether the code after it is never reached.
            ////////////////////////////////////////////////////////////////////

            bool
            checkBlock (Node* block, Node* first)
            {
                (void)block;
                m_scopes.emplace_back ();
                std::set<Symbol*> present = m_present;
                bool ends = false;
                for (Node* node = first; node != nullptr; node = node->next)
                {
                    if (ends)
                    {
                        report (node, "this statement is never reached");
                        break;
                    }
                    attempt ([&] { ends = checkStatement (node); });
                }
                m_present = present;
                m_scopes.pop_back ();
                return ends;
            }

            bool
            checkStatement (Node* node)
            {
                switch (node->kind)
                {
                    case NodeKind::Let:
                        checkLet (node);
                        return false;
                    case NodeKind::Assign:
                        checkAssign (node);
                        return false;
                    case NodeKind::CallStatement:
                    {
                        Node* value = node->firstChild;
                        const Type* type = infer (value, nullptr);
                        if (type != m_nothing)
                        {
                            fail (value, "the result of this call, of type " + type->name +
                                             ", is not used");
                        }
                        return false;
                    }
                    case NodeKind::Return:
                        checkReturn (node);
                        return true;
                    case NodeKind::Fail:
                    {
                        if (m_inFinally)
                        {
                            fail (node, "a 'finally' block cannot let an error escape");
                        }
                        const Type* type = infer (node->firstChild, nullptr);
                        if (!type->is (TypeKind::Struct) || !type->symbol->isError)
                        {
                            fail (node, "'" + type->name +
                                            "' is not an error; mark the struct '@error'");
                        }
                        return true;
                    }
                    case NodeKind::Break:
                    case NodeKind::Continue:
                        if (m_loopDepth == 0)
                        {
                            fail (node, "there is no loop to leave here");
                        }
                        return true;
                    case NodeKind::If:
                        return checkIf (node);
                    case NodeKind::For:
                        checkFor (node);
                        return false;
                    case NodeKind::While:
                        checkWhile (node);
                        return false;
                    case NodeKind::Try:
                        return checkTry (node);
                    case NodeKind::Block:
                        return checkInnerBlock (node);
                    case NodeKind::Use:
                        unsupported (node, "'use'");
                    case NodeKind::Assembly:
                        unsupported (node, "'@asm'");
                    default:
                        fail (node, "this is not a statement");
                }
            }

            void
            checkLet (Node* node)
            {
                Node* child = node->firstChild;
                bool isMutable = child->kind == NodeKind::Mutable;
                if (isMutable)
                {
                    child = child->next;
                }
                const Type* type = nullptr;
                try
                {
                    if (child->next != nullptr)
                    {
                        type = resolveType (child);
                        child = child->next;
                        expect (child, type);
                    }
                    else
                    {
                        type = infer (child, nullptr);
                    }
                    if (type == m_nothing)
                    {
                        fail (child, "this call returns nothing");
                    }
                    if (type == m_none)
                    {
                        fail (child, "the type is not clear; write it, as in 'let x: i64? = none'");
                    }
                    if (type->is (TypeKind::Range))
                    {
                        unsupported (child, "a range in a variable");
                    }
                    if (isMutable && holdsSlices (type) && !isFresh (child))
                    {
                        fail (child, "a variable that can change needs elements of its own; "
                                     "use 'copy'");
                    }
                    requireNoAlias (child, type);
                }
                catch (const Mistake&)
                {
                    // the name exists all the same, so that its uses are not mistakes too
                    addVariable (node, nullptr, isMutable, 0);
                    throw;
                }
                addVariable (node, type, isMutable, regionOf (child));
            }

            void
            checkAssign (Node* node)
            {
                Node* target = node->firstChild;
                Node* value = target->next;
                const Type* type = infer (target, nullptr);
                Symbol* root = requireMutable (target);
                if (node->lexeme.text != "=")
                {
                    if (!type->is (TypeKind::Int) && !type->is (TypeKind::Float))
                    {
                        fail (node, "'" + std::string (node->lexeme.text) +
                                        "' needs a number, and this is " + type->name);
                    }
                    if (type->is (TypeKind::Float) && node->lexeme.text == "%=")
                    {
                        fail (node, "'%=' needs an integer");
                    }
                    expect (value, type);
                    return;
                }
                m_target = root;
                m_hasTarget = true;
                try
                {
                    expect (value, type);
                }
                catch (const Mistake&)
                {
                    m_hasTarget = false;
                    throw;
                }
                m_hasTarget = false;
                if (!holdsPointers (type))
                {
                    return;
                }
                requireLiteralInError (target, value);
                if (holdsSlices (type) && root->isMutable && !isFresh (value))
                {
                    fail (value,
                          "a variable that can change needs elements of its own; use 'copy'");
                }
                requireOutlives (value, root);
            }

            /** Checks that a part of an error only gets text that is never released. */
            void
            requireLiteralInError (const Node* target, const Node* value)
            {
                while (target->kind == NodeKind::Member || target->kind == NodeKind::Index)
                {
                    target = target->firstChild;
                    if (target->type->is (TypeKind::Struct) && target->type->symbol->isError &&
                        regionOf (value) != STATIC_REGION)
                    {
                        fail (value, "an error outlives the memory of its function, so its "
                                     "text has to be a literal");
                    }
                }
            }

            /** Checks that the memory of a value is not released before a variable. */
            void
            requireOutlives (const Node* value, const Symbol* root)
            {
                int region = regionOf (value);
                if (root->isParameter && region != STATIC_REGION)
                {
                    fail (value, "this value can be released before '" + root->name +
                                     "', which belongs to the caller; return it instead");
                }
                if (region > root->depth)
                {
                    fail (value, "this value is released at the end of its context, before '" +
                                     root->name + "'; use 'promote' to keep it");
                }
            }

            void
            checkReturn (Node* node)
            {
                if (m_inFinally)
                {
                    fail (node, "a 'finally' block cannot return");
                }
                Node* value = node->firstChild;
                if (value == nullptr)
                {
                    if (m_function->type != m_nothing)
                    {
                        fail (node, "'" + m_function->name + "' returns " +
                                        m_function->type->name);
                    }
                    return;
                }
                if (m_function->type == m_nothing)
                {
                    fail (value, "'" + m_function->name + "' returns nothing");
                }
                m_target = nullptr;
                m_hasTarget = true;
                try
                {
                    expect (value, m_function->type);
                }
                catch (const Mistake&)
                {
                    m_hasTarget = false;
                    throw;
                }
                m_hasTarget = false;
                if (holdsPointers (m_function->type) && regionOf (value) > 0)
                {
                    fail (value, "this value is released at the end of its context, before the "
                                 "caller gets it; use 'promote' to keep it");
                }
                if (holdsSlices (m_function->type))
                {
                    for (const Symbol* alias : findMutableSlices (value))
                    {
                        if (alias->isParameter)
                        {
                            fail (value, "'" + alias->name + "' belongs to the caller, who can "
                                         "change it; use 'copy'");
                        }
                        m_returned.emplace_back (value, alias);
                    }
                }
            }

            bool
            checkIf (Node* node)
            {
                Node* condition = node->firstChild;
                Node* body = condition->next;
                Node* otherwise = body->next;
                expect (condition, m_bool);

                std::set<Symbol*> present = m_present;
                addPresent (condition, true);
                bool bodyEnds = checkBlock (body, body->firstChild);
                m_present = present;

                addPresent (condition, false);
                bool otherwiseEnds = false;
                if (otherwise != nullptr)
                {
                    otherwiseEnds = otherwise->kind == NodeKind::If
                                        ? checkIf (otherwise)
                                        : checkBlock (otherwise, otherwise->firstChild);
                }
                // after "if x == none { return }", x is present
                if (!bodyEnds)
                {
                    m_present = present;
                }
                if (otherwiseEnds && !bodyEnds)
                {
                    addPresent (condition, true);
                }
                return bodyEnds && otherwiseEnds;
            }

            void
            checkInvariants (Node* invariants)
            {
                m_inInvariant = true;
                for (Node* node = invariants->firstChild; node != nullptr; node = node->next)
                {
                    attempt ([&] { expect (node->firstChild, m_bool); });
                }
                m_inInvariant = false;
            }

            void
            checkFor (Node* node)
            {
                Node* annotations = node->firstChild;
                Node* values = annotations->next;
                Node* invariants = values->next;
                Node* body = invariants->next;
                checkAnnotations (node, annotations);
                const Type* type = infer (values, nullptr);
                if (!type->is (TypeKind::Slice) && !type->is (TypeKind::Range))
                {
                    fail (values, "a 'for' loop needs a slice or a range, and this is " +
                                      type->name);
                }
                m_loops.push_back (Loop{values->kind == NodeKind::Name ? values->symbol : nullptr,
                                         findMutableSlices (values)});
                m_scopes.emplace_back ();
                // the next number of a range exists before the round, but the next element may not
                if (type->is (TypeKind::Slice))
                {
                    checkInvariants (invariants);
                }
                attempt ([&] { addVariable (node, type->element, false, regionOf (values)); });
                if (type->is (TypeKind::Range))
                {
                    checkInvariants (invariants);
                }
                ++m_loopDepth;
                checkBlock (body, body->firstChild);
                --m_loopDepth;
                m_scopes.pop_back ();
                m_loops.pop_back ();
            }

            void
            checkWhile (Node* node)
            {
                Node* condition = node->firstChild->next;
                Node* invariants = condition->next;
                Node* body = invariants->next;
                checkAnnotations (node, node->firstChild);
                expect (condition, m_bool);
                checkInvariants (invariants);
                std::set<Symbol*> present = m_present;
                addPresent (condition, true);
                ++m_loopDepth;
                checkBlock (body, body->firstChild);
                --m_loopDepth;
                m_present = present;
            }

            bool
            checkTry (Node* node)
            {
                Node* body = node->firstChild;
                std::size_t returned = m_returned.size ();
                bool ends = checkBlock (body, body->firstChild);
                std::set<Symbol*> caught;
                for (Node* child = body->next; child != nullptr; child = child->next)
                {
                    if (child->kind == NodeKind::Finally)
                    {
                        Node* cleanup = child->firstChild;
                        bool inFinally = m_inFinally;
                        int loopDepth = m_loopDepth;
                        m_inFinally = true;
                        m_loopDepth = 0;
                        checkBlock (cleanup, cleanup->firstChild);
                        m_inFinally = inFinally;
                        m_loopDepth = loopDepth;
                        for (std::size_t i = returned; i < m_returned.size (); ++i)
                        {
                            const auto& [value, symbol] = m_returned[i];
                            if (changes (cleanup, symbol))
                            {
                                report (value, "the 'finally' block changes '" + symbol->name +
                                                   "' after it is returned; use 'copy'");
                            }
                        }
                        continue;
                    }
                    Node* error = child->firstChild;
                    error->symbol = resolveError (error);
                    if (!caught.insert (error->symbol).second)
                    {
                        fail (error, "'" + error->symbol->name + "' is already caught above");
                    }
                    m_scopes.emplace_back ();
                    if (!child->lexeme.text.empty ())
                    {
                        attempt (
                            [&]
                            { addVariable (child, error->symbol->type, false, STATIC_REGION); });
                    }
                    Node* handler = error->next;
                    ends = checkBlock (handler, handler->firstChild) && ends;
                    m_scopes.pop_back ();
                }
                return ends;
            }

            bool
            checkInnerBlock (Node* node)
            {
                Node* annotations = node->firstChild;
                checkAnnotations (node, annotations);
                bool hasContext = false;
                for (Node* mark = annotations->firstChild; mark != nullptr; mark = mark->next)
                {
                    hasContext = hasContext || mark->lexeme.text == "context";
                }
                m_context += hasContext;
                bool ends = checkBlock (node, annotations->next);
                m_context -= hasContext;
                return ends;
            }

            ////////////////////////////////////////////////////////////////////
            // Memory: regions, copies and changes
            ////////////////////////////////////////////////////////////////////

            Symbol* m_target = nullptr; // what is assigned to, or nothing for a return
            bool m_hasTarget = false;

            /** The innermost context whose memory a value can point into. */
            int
            regionOf (const Node* node)
            {
                if (!holdsPointers (node->type) && !node->type->is (TypeKind::Range))
                {
                    return STATIC_REGION;
                }
                switch (node->kind)
                {
                    case NodeKind::String:
                    case NodeKind::None:
                        return STATIC_REGION;
                    case NodeKind::Name:
                        return node->symbol->kind == SymbolKind::Constant ? STATIC_REGION
                                                                          : node->symbol->region;
                    case NodeKind::Member:
                    case NodeKind::Index:
                        return regionOf (node->firstChild);
                    case NodeKind::TryCall:
                        return regionOf (node->firstChild);
                    case NodeKind::Call:
                        if (node->symbol->kind == SymbolKind::Struct)
                        {
                            int region = STATIC_REGION;
                            for (const Node* child = node->firstChild->next; child != nullptr;
                                 child = child->next)
                            {
                                region = std::max (region, regionOf (valueOf (child)));
                            }
                            return region;
                        }
                        return node->context;
                    default:
                        return node->context;
                }
            }

            /** The value of an argument, which can have a name. */
            static Node*
            valueOf (Node* node)
            {
                return node->kind == NodeKind::Argument ? node->firstChild : node;
            }

            static const Node*
            valueOf (const Node* node)
            {
                return node->kind == NodeKind::Argument ? node->firstChild : node;
            }

            /** Whether nothing else points to the slices of a value. */
            bool
            isFresh (const Node* node)
            {
                if (!holdsSlices (node->type) || node->kind == NodeKind::None)
                {
                    return true;
                }
                if (node->kind == NodeKind::Array)
                {
                    return areFresh (node->firstChild);
                }
                if (node->kind != NodeKind::Call)
                {
                    return false;
                }
                if (node->symbol->kind == SymbolKind::Struct)
                {
                    return areFresh (node->firstChild->next);
                }
                return node->symbol->kind == SymbolKind::Builtin &&
                       node->symbol->name != "visited" &&
                       (node->symbol->name != "array" ||
                        isFresh (node->lastChild));
            }

            bool
            areFresh (const Node* first)
            {
                for (const Node* node = first; node != nullptr; node = node->next)
                {
                    if (!isFresh (valueOf (node)))
                    {
                        return false;
                    }
                }
                return true;
            }

            /** The variables that can change and whose elements a value could share. */
            std::vector<const Symbol*>
            findMutableSlices (const Node* node)
            {
                if (node->type == nullptr || !holdsSlices (node->type))
                {
                    return {};
                }
                if (node->kind == NodeKind::Name)
                {
                    return node->symbol->isMutable ? std::vector<const Symbol*>{node->symbol}
                                                   : std::vector<const Symbol*> ();
                }
                if (node->kind == NodeKind::Call && node->symbol->kind == SymbolKind::Builtin)
                {
                    return {};
                }
                std::vector<const Symbol*> symbols;
                const Node* child = node->firstChild;
                if (node->kind == NodeKind::Call)
                {
                    child = child->next;
                }
                for (; child != nullptr; child = child->next)
                {
                    std::vector<const Symbol*> more = findMutableSlices (valueOf (child));
                    symbols.insert (symbols.end (), more.begin (), more.end ());
                }
                return symbols;
            }

            static bool
            isIn (const std::vector<const Symbol*>& symbols, const Symbol* symbol)
            {
                return std::find (symbols.begin (), symbols.end (), symbol) != symbols.end ();
            }

            /** Whether a piece of code changes a variable or a part of it. */
            static bool
            changes (const Node* node, const Symbol* symbol)
            {
                const Node* first = node->firstChild;
                if (node->kind == NodeKind::Assign && getRoot (first) == symbol)
                {
                    return true;
                }
                if (node->kind == NodeKind::Call && node->symbol != nullptr)
                {
                    const Node* argument = first->next;
                    if (node->symbol->kind == SymbolKind::Builtin &&
                        node->symbol->name == "append" && getRoot (argument) == symbol)
                    {
                        return true;
                    }
                    if (node->symbol->kind == SymbolKind::Function)
                    {
                        for (const Symbol* parameter : node->symbol->parameters)
                        {
                            if (argument == nullptr)
                            {
                                break; // a mistake, which is reported already
                            }
                            if (parameter->isMutable && getRoot (valueOf (argument)) == symbol)
                            {
                                return true;
                            }
                            argument = argument->next;
                        }
                    }
                }
                for (const Node* child = first; child != nullptr; child = child->next)
                {
                    if (changes (child, symbol))
                    {
                        return true;
                    }
                }
                return false;
            }

            /** The variable that a place belongs to, or nothing if it is not a place. */
            static const Symbol*
            getRoot (const Node* place)
            {
                while (place != nullptr && place->kind != NodeKind::Name)
                {
                    place = place->firstChild;
                }
                return place == nullptr ? nullptr : place->symbol;
            }

            void
            requireNoAlias (const Node* value, const Type* type)
            {
                if (!holdsSlices (type))
                {
                    return;
                }
                for (const Symbol* symbol : findMutableSlices (value))
                {
                    fail (value, "'" + symbol->name +
                                     "' can change, so another name for its elements is not "
                                     "allowed; use 'copy'");
                }
            }

            /** Checks that a place can be assigned to, and returns its variable. */
            Symbol*
            requireMutable (const Node* place)
            {
                const Node* node = place;
                bool isElement = false;
                while (node->kind == NodeKind::Member || node->kind == NodeKind::Index)
                {
                    if (node->kind == NodeKind::Index)
                    {
                        if (node->firstChild->kind != NodeKind::Name)
                        {
                            unsupported (place, "changing an element of anything but a variable");
                        }
                        isElement = true;
                    }
                    node = node->firstChild;
                }
                if (node->kind != NodeKind::Name || node->symbol->kind != SymbolKind::Variable)
                {
                    fail (place, "this cannot change");
                }
                if (!node->symbol->isMutable)
                {
                    std::string hint;
                    if (node->symbol->isParameter)
                    {
                        hint = "; declare it with the type 'mut " + node->symbol->type->name + "'";
                    }
                    else if (node->symbol->node->kind == NodeKind::Let)
                    {
                        hint = "; declare it with 'let mut'";
                    }
                    fail (place, "'" + node->symbol->name + "' cannot change" + hint);
                }
                for (const Loop& loop : m_loops)
                {
                    if (loop.values == node->symbol || isIn (loop.changes, node->symbol))
                    {
                        fail (place, "'" + node->symbol->name +
                                         "' cannot change in a loop over it");
                    }
                }
                if (isElement && holdsSlices (place->type))
                {
                    unsupported (place, "changing a slice inside a slice");
                }
                return node->symbol;
            }

            ////////////////////////////////////////////////////////////////////
            // Values that are known to be present
            ////////////////////////////////////////////////////////////////////

            // what a condition tells about optional variables, when it is true or when it is false
            void
            addPresent (const Node* condition, bool holds)
            {
                if (condition->kind == NodeKind::Unary && condition->lexeme.text == "not")
                {
                    addPresent (condition->firstChild, !holds);
                    return;
                }
                if (condition->kind == NodeKind::Binary &&
                    condition->lexeme.text == (holds ? "and" : "or"))
                {
                    addPresent (condition->firstChild, holds);
                    addPresent (condition->lastChild, holds);
                    return;
                }
                if (condition->kind != NodeKind::Compare ||
                    condition->lexeme.text != (holds ? "!=" : "=="))
                {
                    return;
                }
                const Node* left = condition->firstChild;
                const Node* right = condition->lastChild;
                if (left->kind == NodeKind::None)
                {
                    std::swap (left, right);
                }
                // a variable that can change could be set to none again
                if (right->kind == NodeKind::None && left->kind == NodeKind::Name &&
                    left->symbol->kind == SymbolKind::Variable && !left->symbol->isMutable)
                {
                    m_present.insert (left->symbol);
                }
            }

            ////////////////////////////////////////////////////////////////////
            // Expressions
            ////////////////////////////////////////////////////////////////////

            /** Checks that an expression has a type. */
            void
            expect (Node* node, const Type* type)
            {
                const Type* actual = infer (node, type);
                if (actual == type)
                {
                    return;
                }
                // a value can stand where one may be missing
                if (type->is (TypeKind::Optional) && (actual == type->element || actual == m_none))
                {
                    if (actual == m_none)
                    {
                        node->type = type;
                    }
                    return;
                }
                std::string message = "expected " + type->name + ", but this is " + actual->name;
                if (type->is (TypeKind::Int) &&
                    (actual->is (TypeKind::Int) || actual->is (TypeKind::Float)))
                {
                    message += "; convert it with '" + type->name + "(...)'";
                }
                if (type->is (TypeKind::Float) &&
                    (actual->is (TypeKind::Int) || actual->is (TypeKind::Float)))
                {
                    message += "; convert it with '" + type->name + "(...)'";
                }
                if (actual->is (TypeKind::Optional) && actual->element == type)
                {
                    message += "; check that it is not none first";
                }
                fail (node, message);
            }

            /** Finds the type of an expression. The hint gives a literal its type. */
            const Type*
            infer (Node* node, const Type* hint)
            {
                node->context = m_context;
                node->type = inferKind (node, hint);
                return node->type;
            }

            const Type*
            inferKind (Node* node, const Type* hint)
            {
                if (hint != nullptr && hint->is (TypeKind::Optional) &&
                    node->kind != NodeKind::None && node->kind != NodeKind::Name)
                {
                    hint = hint->element;
                }
                switch (node->kind)
                {
                    case NodeKind::Number:
                        return inferNumber (node, hint, false);
                    case NodeKind::String:
                        return m_str;
                    case NodeKind::True:
                    case NodeKind::False:
                        return m_bool;
                    case NodeKind::None:
                        return hint != nullptr && hint->is (TypeKind::Optional) ? hint : m_none;
                    case NodeKind::Name:
                        return inferName (node);
                    case NodeKind::Array:
                        return inferArray (node, hint);
                    case NodeKind::Member:
                        return inferMember (node);
                    case NodeKind::Index:
                        return inferIndex (node);
                    case NodeKind::Unary:
                        return inferUnary (node, hint);
                    case NodeKind::Binary:
                        return inferBinary (node, hint);
                    case NodeKind::Compare:
                        return inferCompare (node);
                    case NodeKind::CompareChain:
                        return inferChain (node);
                    case NodeKind::Range:
                    {
                        const Type* type =
                            inferPair (node->firstChild, node->lastChild, hint, node);
                        if (!type->is (TypeKind::Int))
                        {
                            fail (node, "a range needs integers, and these are " + type->name);
                        }
                        return m_program.getRange (type);
                    }
                    case NodeKind::ForAll:
                    case NodeKind::Exists:
                        return inferQuantifier (node);
                    case NodeKind::TryCall:
                        return infer (node->firstChild, hint);
                    case NodeKind::Call:
                        return inferCall (node, hint);
                    case NodeKind::Lambda:
                        unsupported (node, "a lambda");
                    case NodeKind::Size:
                        fail (node, "a size can only be the limit of a context");
                    default:
                        fail (node, "this is not a value");
                }
            }

            static bool
            isLiteral (const Node* node)
            {
                if (node->kind == NodeKind::Number)
                {
                    return true;
                }
                if (node->kind == NodeKind::Unary && node->lexeme.text == "-")
                {
                    return isLiteral (node->firstChild);
                }
                return node->kind == NodeKind::Binary && isLiteral (node->firstChild) &&
                       isLiteral (node->lastChild);
            }

            const Type*
            inferNumber (Node* node, const Type* hint, bool isNegative)
            {
                std::string digits;
                for (char c : node->lexeme.text)
                {
                    if (c != '_')
                    {
                        digits += c;
                    }
                }
                bool isFloat = digits.find ('.') != std::string::npos;
                if (isFloat || (hint != nullptr && hint->is (TypeKind::Float)))
                {
                    if (digits.compare (0, 2, "0x") == 0)
                    {
                        fail (node, "a hexadecimal number is an integer");
                    }
                    return hint != nullptr && hint->is (TypeKind::Float) ? hint : m_f64;
                }
                const Type* type = hint != nullptr && hint->is (TypeKind::Int) ? hint : m_i64;
                bool isHex = digits.compare (0, 2, "0x") == 0;
                const char* begin = digits.data () + (isHex ? 2 : 0);
                const char* end = digits.data () + digits.size ();
                std::uint64_t value = 0;
                std::from_chars_result result =
                    std::from_chars (begin, end, value, isHex ? 16 : 10);
                std::uint64_t max = type->isSigned
                                        ? (std::uint64_t (1) << (type->bits - 1)) - !isNegative
                                        : (type->bits == 64
                                               ? std::numeric_limits<std::uint64_t>::max ()
                                               : (std::uint64_t (1) << type->bits) - 1);
                if (isNegative && !type->isSigned)
                {
                    max = 0;
                }
                if (result.ec != std::errc () || result.ptr != end || value > max)
                {
                    fail (node, std::string (isNegative ? "-" : "") +
                                    std::string (node->lexeme.text) + " does not fit into " +
                                    type->name);
                }
                return type;
            }

            const Type*
            inferName (Node* node)
            {
                std::string_view name = node->lexeme.text;
                Symbol* symbol = find (name);
                if (symbol == nullptr)
                {
                    fail (node, "there is nothing named '" + std::string (name) + "'");
                }
                if (symbol->kind != SymbolKind::Variable && symbol->kind != SymbolKind::Constant)
                {
                    fail (node, "'" + std::string (name) + "' is not a value");
                }
                node->symbol = symbol;
                if (symbol->type == nullptr)
                {
                    if (symbol->kind == SymbolKind::Constant)
                    {
                        fail (node, "a constant can only use those before it");
                    }
                    throw Mistake (); // reported where it is declared
                }
                if (m_present.count (symbol) != 0)
                {
                    node->present = true;
                    return symbol->type->element;
                }
                return symbol->type;
            }

            const Type*
            inferArray (Node* node, const Type* hint)
            {
                const Type* element =
                    hint != nullptr && hint->is (TypeKind::Slice) ? hint->element : nullptr;
                if (node->firstChild == nullptr && element == nullptr)
                {
                    fail (node, "the type is not clear; write it, as in 'let x: [i64] = []'");
                }
                for (Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (child->kind == NodeKind::Argument)
                    {
                        fail (child, "the elements of an array have no names");
                    }
                    if (element == nullptr)
                    {
                        element = infer (child, nullptr);
                        requireElement (child, element);
                    }
                    else
                    {
                        expect (child, element);
                    }
                    requireNoAlias (child, element);
                }
                return m_program.getSlice (element);
            }

            void
            requireElement (const Node* node, const Type* type)
            {
                if (type == m_nothing || type == m_none || type->is (TypeKind::Range))
                {
                    fail (node, "this cannot be an element, since it is " + type->name);
                }
            }

            const Type*
            inferMember (Node* node)
            {
                Node* object = node->firstChild;
                const Type* type = infer (object, nullptr);
                std::string name (node->lexeme.text);
                if (type->is (TypeKind::Optional))
                {
                    fail (object, "this may be none; check that it is not before using '." +
                                      name + "'");
                }
                if (type->is (TypeKind::Struct))
                {
                    Symbol* field = type->symbol->findField (name);
                    if (field == nullptr)
                    {
                        fail (node, "'" + type->name + "' has no field named '" + name + "'");
                    }
                    return field->type;
                }
                if ((type->is (TypeKind::Slice) || type->is (TypeKind::Str)) && name == "length")
                {
                    return m_i64;
                }
                fail (node, type->name + " has no '" + name + "'");
            }

            const Type*
            inferIndex (Node* node)
            {
                const Type* type = infer (node->firstChild, nullptr);
                if (!type->is (TypeKind::Slice))
                {
                    fail (node, "only a slice has elements, and this is " + type->name);
                }
                expect (node->lastChild, m_i64);
                return type->element;
            }

            const Type*
            inferUnary (Node* node, const Type* hint)
            {
                Node* operand = node->firstChild;
                if (node->lexeme.text == "not")
                {
                    expect (operand, m_bool);
                    return m_bool;
                }
                if (operand->kind == NodeKind::Number)
                {
                    operand->type = inferNumber (operand, hint, true);
                    return operand->type;
                }
                const Type* type = infer (operand, hint);
                if (!type->is (TypeKind::Float) && !(type->is (TypeKind::Int) && type->isSigned))
                {
                    fail (node, "'-' needs a signed number, and this is " + type->name);
                }
                return type;
            }

            /** Finds the common type of two operands; a literal takes that of the other. */
            const Type*
            inferPair (Node* left, Node* right, const Type* hint, const Node* place)
            {
                if (isLiteral (left) && !isLiteral (right))
                {
                    const Type* type = infer (right, hint);
                    requireSame (infer (left, type), type, place);
                    return type;
                }
                const Type* type = infer (left, hint);
                requireSame (type, infer (right, type), place);
                return type;
            }

            void
            requireSame (const Type* left, const Type* right, const Node* place)
            {
                if (left != right)
                {
                    std::string message = "these have different types, " + left->name + " and " +
                                          right->name;
                    if ((left->is (TypeKind::Int) || left->is (TypeKind::Float)) &&
                        (right->is (TypeKind::Int) || right->is (TypeKind::Float)))
                    {
                        message += "; convert one, as in '" + left->name + "(...)'";
                    }
                    fail (place, message);
                }
            }

            const Type*
            inferBinary (Node* node, const Type* hint)
            {
                std::string_view op = node->lexeme.text;
                Node* left = node->firstChild;
                Node* right = node->lastChild;
                if (op == "and" || op == "or")
                {
                    expect (left, m_bool);
                    std::set<Symbol*> present = m_present;
                    addPresent (left, op == "and");
                    expect (right, m_bool);
                    m_present = present;
                    return m_bool;
                }
                const Type* type = inferPair (left, right, hint, node);
                if (type == m_str && op == "+")
                {
                    return type;
                }
                if (!type->is (TypeKind::Int) && !type->is (TypeKind::Float))
                {
                    fail (node, "'" + std::string (op) + "' needs numbers, and these are " +
                                    type->name);
                }
                if (op == "%" && !type->is (TypeKind::Int))
                {
                    fail (node, "'%' needs integers");
                }
                return type;
            }

            void
            requireComparable (const Node* place, const Type* type, std::string_view op)
            {
                bool isOrder = op != "==" && op != "!=";
                bool isNumber = type->is (TypeKind::Int) || type->is (TypeKind::Float);
                if (!isNumber && (isOrder || (type != m_bool && type != m_str)))
                {
                    fail (place, "'" + std::string (op) + "' does not work for " + type->name);
                }
            }

            const Type*
            inferCompare (Node* node)
            {
                std::string_view op = node->lexeme.text;
                Node* left = node->firstChild;
                Node* right = node->lastChild;
                if (op == "in")
                {
                    const Type* values = infer (right, nullptr);
                    if (!values->is (TypeKind::Slice) && !values->is (TypeKind::Range))
                    {
                        fail (node, "'in' needs a slice or a range, and this is " + values->name);
                    }
                    requireComparable (node, values->element, "==");
                    expect (left, values->element);
                    if (left->type->is (TypeKind::Optional))
                    {
                        fail (left, "this may be none; check that it is not first");
                    }
                    return m_bool;
                }
                bool leftIsNone = left->kind == NodeKind::None;
                if (leftIsNone || right->kind == NodeKind::None)
                {
                    Node* value = leftIsNone ? right : left;
                    Node* none = leftIsNone ? left : right;
                    const Type* type = infer (value, nullptr);
                    none->type = m_none;
                    if (!type->is (TypeKind::Optional))
                    {
                        fail (value, "this is " + type->name + " and never none");
                    }
                    if (op != "==" && op != "!=")
                    {
                        fail (node, "none can only be compared with '==' and '!='");
                    }
                    return m_bool;
                }
                requireComparable (node, inferPair (left, right, nullptr, node), op);
                return m_bool;
            }

            const Type*
            inferChain (Node* node)
            {
                const Type* type = nullptr;
                for (Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (child->kind != NodeKind::Operator && !isLiteral (child))
                    {
                        type = infer (child, type);
                        break;
                    }
                }
                for (Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (child->kind == NodeKind::Operator)
                    {
                        continue;
                    }
                    const Type* other = infer (child, type);
                    if (type == nullptr)
                    {
                        type = other;
                    }
                    requireSame (type, other, child);
                }
                requireComparable (node, type, node->lexeme.text);
                return m_bool;
            }

            const Type*
            inferQuantifier (Node* node)
            {
                Node* values = node->firstChild;
                const Type* type = infer (values, nullptr);
                if (!type->is (TypeKind::Slice) && !type->is (TypeKind::Range))
                {
                    fail (values, "this needs a slice or a range, and is " + type->name);
                }
                m_scopes.emplace_back ();
                try
                {
                    Symbol* symbol = addVariable (node, type->element, false, regionOf (values));
                    m_bound.insert (symbol);
                    expect (node->lastChild, m_bool);
                }
                catch (const Mistake&)
                {
                    m_scopes.pop_back ();
                    throw;
                }
                m_scopes.pop_back ();
                return m_bool;
            }

            std::set<Symbol*> m_bound; // the variables of quantifiers

            ////////////////////////////////////////////////////////////////////
            // Calls
            ////////////////////////////////////////////////////////////////////

            const Type*
            inferCall (Node* node, const Type* hint)
            {
                Node* callee = node->firstChild;
                if (callee->kind != NodeKind::Name)
                {
                    unsupported (callee, "a call of anything but a named function");
                }
                std::string name (callee->lexeme.text);
                const Type* basic = m_program.getBasicType (name);
                if (basic != nullptr &&
                    (basic->is (TypeKind::Int) || basic->is (TypeKind::Float)))
                {
                    return inferConversion (node, basic);
                }
                const std::string truncate = "truncate_";
                if (name.compare (0, truncate.size (), truncate) == 0)
                {
                    basic = m_program.getBasicType (name.substr (truncate.size ()));
                    if (basic != nullptr && basic->is (TypeKind::Int))
                    {
                        const Type* type = inferConversion (node, basic);
                        if (!node->lastChild->type->is (TypeKind::Int))
                        {
                            fail (node, "'" + name + "' needs an integer");
                        }
                        return type;
                    }
                }
                Symbol* symbol = find (name);
                if (symbol == nullptr)
                {
                    fail (callee, "there is no function named '" + name + "'");
                }
                node->symbol = symbol;
                switch (symbol->kind)
                {
                    case SymbolKind::Builtin:
                        if (name != "append")
                        {
                            requireNoMarks (node);
                        }
                        return inferBuiltin (node, name, hint);
                    case SymbolKind::Function:
                        checkArguments (node, symbol->parameters, true);
                        return symbol->type;
                    case SymbolKind::Struct:
                        requireNoMarks (node);
                        checkArguments (node, symbol->fields, false);
                        return symbol->type;
                    default:
                        fail (callee, "'" + name + "' is not a function");
                }
            }

            const Type*
            inferConversion (Node* node, const Type* type)
            {
                // a conversion is not a symbol of its own
                static Symbol conversion = [] ()
                {
                    Symbol symbol;
                    symbol.kind = SymbolKind::Builtin;
                    symbol.name = "convert";
                    return symbol;
                }();
                node->symbol = &conversion;
                requireNoMarks (node);
                Node* argument = requireOneArgument (node);
                const Type* from = infer (argument, nullptr);
                if (!from->is (TypeKind::Int) && !from->is (TypeKind::Float))
                {
                    fail (argument, "only a number converts to " + type->name +
                                        ", and this is " + from->name);
                }
                return type;
            }

            Node*
            requireOneArgument (Node* node)
            {
                Node* argument = node->firstChild->next;
                if (argument == nullptr || argument->next != nullptr ||
                    argument->kind == NodeKind::Argument)
                {
                    fail (node, "'" + std::string (node->firstChild->lexeme.text) +
                                    "' takes one argument, without a name");
                }
                return argument;
            }

            // a call shows what it changes, so that nobody has to look up the function
            void
            requireMark (const Node* value, const std::string& name)
            {
                if (!value->isMarked)
                {
                    fail (value, "'" + name + "' can change this, so write 'mut' in front of it");
                }
            }

            void
            requireNoMark (const Node* value, const std::string& name)
            {
                if (value->isMarked)
                {
                    fail (value, "'" + name + "' does not change this, so leave out 'mut'");
                }
            }

            void
            requireNoMarks (const Node* call)
            {
                for (const Node* child = call->firstChild->next; child != nullptr;
                     child = child->next)
                {
                    requireNoMark (valueOf (child), std::string (call->firstChild->lexeme.text));
                }
            }

            void
            checkArguments (Node* node, const std::vector<Symbol*>& parameters, bool isFunction)
            {
                std::string name (node->firstChild->lexeme.text);
                std::size_t count = 0;
                for (Node* child = node->firstChild->next; child != nullptr; child = child->next)
                {
                    ++count;
                }
                if (count != parameters.size ())
                {
                    fail (node, "'" + name + "' takes " + std::to_string (parameters.size ()) +
                                    (parameters.size () == 1 ? " argument" : " arguments") +
                                    ", not " + std::to_string (count));
                }
                Node* child = node->firstChild->next;
                for (const Symbol* parameter : parameters)
                {
                    checkArgumentName (child, name, parameter, parameters);
                    Node* value = valueOf (child);
                    expect (value, parameter->type);
                    if (isFunction && parameter->isMutable)
                    {
                        requireMutable (value);
                        if (value->type != parameter->type)
                        {
                            fail (value, "'" + parameter->name + "' can change this, so it has "
                                         "to be " + parameter->type->name + " exactly");
                        }
                        requireMark (value, name);
                    }
                    else
                    {
                        requireNoMark (value, name);
                    }
                    if (!isFunction)
                    {
                        requireNoAlias (value, parameter->type);
                        if (node->symbol->isError && holdsPointers (parameter->type) &&
                            regionOf (value) != STATIC_REGION)
                        {
                            fail (value, "an error outlives the memory of its function, so its "
                                         "text has to be a literal");
                        }
                    }
                    child->type = value->type;
                    child = child->next;
                }
                if (isFunction)
                {
                    checkSeparate (node, parameters);
                }
            }

            // two arguments of the same type are easy to mix up, so they need names
            void
            checkArgumentName (const Node* argument, const std::string& function,
                               const Symbol* parameter, const std::vector<Symbol*>& parameters)
            {
                if (argument->kind == NodeKind::Argument)
                {
                    if (argument->lexeme.text != parameter->name)
                    {
                        fail (argument, "expected the argument '" + parameter->name + "' of '" +
                                            function + "' here");
                    }
                    return;
                }
                if (argument->kind == NodeKind::Name && argument->lexeme.text == parameter->name)
                {
                    return;
                }
                for (const Symbol* other : parameters)
                {
                    if (other != parameter && other->type == parameter->type)
                    {
                        fail (argument, "'" + parameter->name + "' and '" + other->name + "' of '" +
                                            function + "' are both " + parameter->type->name +
                                            ", so name them: '" + parameter->name + ": ...'");
                    }
                }
            }

            // an argument that the function changes must not be reachable through another one
            void
            checkSeparate (const Node* node, const std::vector<Symbol*>& parameters)
            {
                std::vector<const Node*> values;
                for (const Node* child = node->firstChild->next; child != nullptr;
                     child = child->next)
                {
                    values.push_back (valueOf (child));
                }
                for (std::size_t i = 0; i < values.size (); ++i)
                {
                    if (!parameters[i]->isMutable)
                    {
                        continue;
                    }
                    const Node* root = values[i];
                    while (root->kind != NodeKind::Name)
                    {
                        root = root->firstChild;
                    }
                    for (std::size_t j = 0; j < values.size (); ++j)
                    {
                        bool bothElements = parameters[j]->isMutable &&
                                            values[i]->kind == NodeKind::Index &&
                                            values[j]->kind == NodeKind::Index;
                        // two elements are compared when the program runs
                        if (i != j && !bothElements && uses (values[j], root->symbol) &&
                            (parameters[j]->isMutable || holdsSlices (parameters[j]->type)))
                        {
                            fail (values[j], "'" + root->symbol->name +
                                                 "' is also changed through '" +
                                                 parameters[i]->name + "'");
                        }
                    }
                }
            }

            static bool
            uses (const Node* node, const Symbol* symbol)
            {
                if (node->kind == NodeKind::Name && node->symbol == symbol)
                {
                    return true;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (uses (child, symbol))
                    {
                        return true;
                    }
                }
                return false;
            }

            const Type*
            inferBuiltin (Node* node, const std::string& name, const Type* hint)
            {
                if (name == "print")
                {
                    return inferPrint (node);
                }
                if (name == "copy" || name == "promote")
                {
                    Node* argument = requireOneArgument (node);
                    const Type* type = infer (argument, hint);
                    if (!holdsPointers (type))
                    {
                        fail (node, type->name + " is always copied, so '" + name +
                                        "' does nothing");
                    }
                    if (name == "promote")
                    {
                        if (m_context == 0)
                        {
                            fail (node, "'promote' only works inside an '@context' block");
                        }
                        // to where the value goes, or else to the enclosing context
                        node->context = m_context - 1;
                        if (m_hasTarget)
                        {
                            node->context = m_target == nullptr ? 0 : m_target->depth;
                        }
                    }
                    return type;
                }
                if (name == "old")
                {
                    return inferOld (node, hint);
                }
                if (name == "visited")
                {
                    Node* argument = requireOneArgument (node);
                    const Type* type = infer (argument, nullptr);
                    if (m_inInvariant && argument->kind == NodeKind::Name &&
                        type->is (TypeKind::Slice))
                    {
                        for (const Loop& loop : m_loops)
                        {
                            if (loop.values == argument->symbol)
                            {
                                return type;
                            }
                        }
                    }
                    fail (node, "'visited' only works in an 'invariant', with the slice that its "
                                "loop goes through");
                }
                if (name == "array")
                {
                    Node* count = node->firstChild->next;
                    if (count == nullptr || count->next == nullptr ||
                        count->next->next != nullptr || count->kind == NodeKind::Argument ||
                        count->next->kind == NodeKind::Argument)
                    {
                        fail (node, "write 'array(count, value)'");
                    }
                    expect (count, m_i64);
                    Node* value = count->next;
                    const Type* element =
                        hint != nullptr && hint->is (TypeKind::Slice) ? hint->element : nullptr;
                    if (element != nullptr)
                    {
                        expect (value, element);
                    }
                    else
                    {
                        element = infer (value, nullptr);
                        requireElement (value, element);
                    }
                    requireNoAlias (value, element);
                    return m_program.getSlice (element);
                }
                if (name == "memory_used")
                {
                    if (node->firstChild->next != nullptr)
                    {
                        fail (node, "'memory_used' takes no arguments");
                    }
                    return m_i64;
                }
                if (name == "append")
                {
                    return inferAppend (node);
                }
                // wrapping_add, wrapping_sub and wrapping_mul
                Node* left = node->firstChild->next;
                if (left == nullptr || left->next == nullptr || left->next->next != nullptr ||
                    left->kind == NodeKind::Argument || left->next->kind == NodeKind::Argument)
                {
                    fail (node, "'" + name + "' takes two arguments, without names");
                }
                const Type* type = inferPair (left, left->next, hint, node);
                if (!type->is (TypeKind::Int))
                {
                    fail (node, "'" + name + "' needs integers");
                }
                return type;
            }

            const Type*
            inferAppend (Node* node)
            {
                Node* slice = node->firstChild->next;
                if (slice == nullptr || slice->next == nullptr || slice->next->next != nullptr ||
                    slice->kind == NodeKind::Argument || slice->next->kind == NodeKind::Argument)
                {
                    fail (node, "write 'append(mut slice, value)'");
                }
                Node* value = slice->next;
                const Type* type = infer (slice, nullptr);
                if (!type->is (TypeKind::Slice))
                {
                    fail (slice, "'append' needs a slice, and this is " + type->name);
                }
                if (slice->kind != NodeKind::Name)
                {
                    unsupported (slice, "'append' to anything but a variable");
                }
                Symbol* root = requireMutable (slice);
                requireMark (slice, "append");
                requireNoMark (value, "append");
                m_target = root;
                m_hasTarget = true;
                try
                {
                    expect (value, type->element);
                }
                catch (const Mistake&)
                {
                    m_hasTarget = false;
                    throw;
                }
                m_hasTarget = false;
                requireNoAlias (value, type->element);
                requireOutlives (value, root);
                return m_nothing;
            }

            const Type*
            inferPrint (Node* node)
            {
                for (Node* child = node->firstChild->next; child != nullptr; child = child->next)
                {
                    if (child->kind == NodeKind::Argument)
                    {
                        fail (child, "the arguments of 'print' have no names");
                    }
                    const Type* type = infer (child, nullptr);
                    if (!type->is (TypeKind::Int) && !type->is (TypeKind::Float) &&
                        type != m_bool && type != m_str)
                    {
                        fail (child, "'print' cannot write " + type->name);
                    }
                }
                return m_nothing;
            }

            const Type*
            inferOld (Node* node, const Type* hint)
            {
                if (!m_inEnsures || m_inOld)
                {
                    fail (node, "'old' only works in 'ensures'");
                }
                Node* argument = requireOneArgument (node);
                m_inOld = true;
                const Type* type = nullptr;
                try
                {
                    type = infer (argument, hint);
                }
                catch (const Mistake&)
                {
                    m_inOld = false;
                    throw;
                }
                m_inOld = false;
                requireBeforeCall (argument);
                if (holdsSlices (type))
                {
                    fail (node, "'old' cannot keep the elements of a slice; use single values");
                }
                return type;
            }

            void
            requireBeforeCall (const Node* node)
            {
                if (node->kind == NodeKind::Name && node->symbol != nullptr &&
                    (node->symbol->name == "result" || m_bound.count (node->symbol) != 0))
                {
                    fail (node, "'" + node->symbol->name + "' does not exist before the call");
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    requireBeforeCall (child);
                }
            }
        };
    }

    void
    checkTypes (Program& program)
    {
        TypeChecker (program).check ();
    }
}
