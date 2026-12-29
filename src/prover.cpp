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
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <tuple>
#include <unistd.h>

namespace levain
{
    namespace
    {
        /** Something that the prover cannot say anything about. */
        struct Opaque
        {
        };

        typedef std::map<const Symbol*, std::string> Environment;

        /** What is known at a place in a function. */
        struct State
        {
            Environment values;
            std::vector<std::string> facts;
            bool isReachable = true;
        };

        /** One reason why a check may fail: a goal that has to follow from facts. */
        struct Question
        {
            const Node* node;
            std::vector<std::string> facts;
            std::string goal;
            std::vector<std::pair<std::string, std::string>> watched; // names and terms
        };

        struct Answer
        {
            bool isProved = false;
            std::string example;
        };

        /**
         * Proves that checks cannot fail.
         *
         * It goes through each function once and keeps what every variable is, as a term of the
         * solver Z3, and the facts about these terms. At each check it asks whether the condition
         * follows from the facts. Afterwards the condition is a fact in any case: it was proved, or
         * the program checks it when it runs and stops if it does not hold. So a mistake is never
         * hidden by an earlier check that could not be proved.
         *
         * A loop is entered with nothing known about the variables that it changes but its
         * invariants. A call tells only what the contract of the function says.
         *
         * Slices are plain values here. That is right because the checker makes sure that a slice
         * that can change has no other name.
         */
        class Prover
        {
        public:
            Prover (Program& program, const std::string& solver)
                : m_program (program)
                , m_solver (solver)
            {
            }

            void
            prove ()
            {
                declareTypes ();
                for (Symbol* constant : m_program.constants)
                {
                    m_function = nullptr;
                    m_state = State ();
                    evaluateOrGiveUp (constant->node->lastChild);
                }
                for (Symbol* function : m_program.functions)
                {
                    proveFunction (function);
                }
                ask ();
                markProved ();
                checkNeverFaults ();
            }

        private:
            struct Loop
            {
                std::vector<State> breaks;
                std::function<void ()> onContinue;
                std::size_t cleanups; // how many finally blocks were around the loop
            };

            Program& m_program;
            std::string m_solver;
            std::string m_types;
            std::string m_declarations;
            std::vector<Question> m_questions;
            std::map<const Node*, std::vector<std::size_t>> m_checks; // the questions of each node
            std::set<const Node*> m_unclear; // nodes with a check that cannot even be asked
            std::map<std::string, std::string> m_literals;
            std::set<std::string> m_declared;
            int m_unique = 0;

            const Symbol* m_function = nullptr;
            State m_state;
            Environment m_entry; // the values at the start of the function
            std::vector<Loop> m_loops;
            std::vector<const Node*> m_cleanups; // the finally blocks around this place
            std::map<const Symbol*, std::string> m_visited; // how far the loops over slices are
            std::string m_result;
            bool m_isQuiet = false; // no questions: the check belongs to another place
            bool m_isBound = false; // inside a quantifier, where terms cannot get names

            ////////////////////////////////////////////////////////////////////
            // Terms
            ////////////////////////////////////////////////////////////////////

            static std::string
            apply (const std::string& function, std::initializer_list<std::string> arguments)
            {
                std::string term = "(" + function;
                for (const std::string& argument : arguments)
                {
                    term += " " + argument;
                }
                return term + ")";
            }

            static std::string
            number (const std::string& digits)
            {
                return digits[0] == '-' ? "(- " + digits.substr (1) + ")" : digits;
            }

            static std::string
            power (int bits)
            {
                static const std::map<int, std::string> POWERS = {
                    {7, "128"},         {8, "256"},
                    {15, "32768"},      {16, "65536"},
                    {31, "2147483648"}, {32, "4294967296"},
                    {63, "9223372036854775808"}, {64, "18446744073709551616"}};
                return POWERS.at (bits);
            }

            static std::string
            isInRange (const std::string& term, const Type* type)
            {
                std::string low = type->isSigned ? "(- " + power (type->bits - 1) + ")" : "0";
                std::string end = power (type->isSigned ? type->bits - 1 : type->bits);
                return "(and (<= " + low + " " + term + ") (< " + term + " " + end + "))";
            }

            static std::string
            sortOf (const Type* type)
            {
                switch (type->kind)
                {
                    case TypeKind::Bool:
                        return "Bool";
                    case TypeKind::Int:
                        return "Int";
                    case TypeKind::Float:
                        return type->bits == 32 ? "F32" : "F64";
                    case TypeKind::Str:
                        return "Str";
                    case TypeKind::Class:
                        return "S_" + type->name;
                    case TypeKind::Slice:
                        return "(Slice " + sortOfElement (type->element) + ")";
                    case TypeKind::Optional:
                        return "(Opt " + sortOf (type->element) + ")";
                    default:
                        throw Opaque ();
                }
            }

            /** Whether a struct has a slice, possibly inside another struct, that leads back to it. */
            static bool
            leadsTo (const Type* type, const Symbol* structure, std::set<const Symbol*>& seen)
            {
                while (type->is (TypeKind::Slice) || type->is (TypeKind::Optional))
                {
                    type = type->element;
                }
                if (!type->is (TypeKind::Class))
                {
                    return false;
                }
                if (type->symbol == structure)
                {
                    return true;
                }
                if (!seen.insert (type->symbol).second)
                {
                    return false;
                }
                for (const Symbol* field : type->symbol->fields)
                {
                    if (leadsTo (field->type, structure, seen))
                    {
                        return true;
                    }
                }
                return false;
            }

            /**
             * Z3 has no arrays inside a type that lead back to the type. So the elements of such a
             * slice are boxes, and only opening one gives the struct.
             */
            static bool
            isBoxed (const Type* element)
            {
                while (element->is (TypeKind::Optional))
                {
                    element = element->element;
                }
                if (!element->is (TypeKind::Class))
                {
                    return false;
                }
                std::set<const Symbol*> seen;
                for (const Symbol* field : element->symbol->fields)
                {
                    if (leadsTo (field->type, element->symbol, seen))
                    {
                        return true;
                    }
                }
                return false;
            }

            static std::string
            sortOfElement (const Type* element)
            {
                return isBoxed (element) ? "|box of " + element->name + "|" : sortOf (element);
            }

            /** The element of a slice at an index. */
            std::string
            select (const std::string& slice, const std::string& index, const Type* element)
            {
                std::string term = "(select (data " + slice + ") " + index + ")";
                return isBoxed (element) ? "(|open " + element->name + "| " + term + ")" : term;
            }

            /** A value as it is kept in a slice. */
            std::string
            box (const std::string& value, const Type* element)
            {
                if (!isBoxed (element))
                {
                    return value;
                }
                if (m_isBound)
                {
                    throw Opaque ();
                }
                std::string term = declare ("box", sortOfElement (element));
                addFact ("(= (|open " + element->name + "| " + term + ") " + value + ")");
                return term;
            }

            void
            declareTypes ()
            {
                m_types = "(declare-sort Str 0)\n"
                          "(declare-sort F32 0)\n"
                          "(declare-sort F64 0)\n"
                          "(declare-fun length (Str) Int)\n"
                          "(declare-fun join (Str Str) Str)\n"
                          "(declare-datatypes ((Slice 1)) ((par (T) "
                          "((slice (data (Array Int T)) (len Int))))))\n"
                          "(declare-datatypes ((Opt 1)) ((par (T) ((missing) (some (val T))))))\n"
                          "(define-fun quotient ((a Int) (b Int)) Int "
                          "(ite (>= a 0) (div a b) (- (div (- a) b))))\n"
                          "(define-fun remainder ((a Int) (b Int)) Int "
                          "(- a (* b (quotient a b))))\n";
                // all at once, since structs can refer to each other through slices
                if (m_program.classes.empty ())
                {
                    return;
                }
                std::string names;
                std::string bodies;
                std::string boxes;
                for (const Symbol* symbol : m_program.classes)
                {
                    names += "(S_" + symbol->name + " 0) ";
                    if (isBoxed (symbol->type))
                    {
                        const Type* optional = m_program.getOptional (symbol->type);
                        for (const Type* element : {symbol->type, optional})
                        {
                            m_types += "(declare-sort " + sortOfElement (element) + " 0)\n";
                            boxes += "(declare-fun |open " + element->name + "| (" +
                                     sortOfElement (element) + ") " + sortOf (element) + ")\n";
                        }
                    }
                    bodies += "((make_" + symbol->name;
                    for (const Symbol* field : symbol->fields)
                    {
                        bodies += " (" + fieldOf (symbol, field->name) + " " +
                                  sortOf (field->type) + ")";
                    }
                    bodies += ")) ";
                }
                m_types += "(declare-datatypes (" + names + ") (" + bodies + "))\n" + boxes;
            }

            static std::string
            fieldOf (const Symbol* structure, std::string_view field)
            {
                return "get_" + structure->name + "." + std::string (field);
            }

            static std::string
            make (const Symbol* structure, const std::vector<std::string>& fields)
            {
                if (fields.empty ())
                {
                    return "make_" + structure->name;
                }
                std::string term = "(make_" + structure->name;
                for (const std::string& field : fields)
                {
                    term += " " + field;
                }
                return term + ")";
            }

            std::string
            declare (const std::string& name, const std::string& sort)
            {
                std::string term = name + "!" + std::to_string (++m_unique);
                m_declarations += "(declare-const " + term + " " + sort + ")\n";
                return term;
            }

            /** A value that nothing is known about, except what its type says. */
            std::string
            makeUnknown (const std::string& name, const Type* type)
            {
                if (m_isBound)
                {
                    throw Opaque ();
                }
                std::string term = declare (name, sortOf (type));
                addTypeFacts (term, type);
                return term;
            }

            void
            addFact (const std::string& fact)
            {
                if (!m_isBound)
                {
                    m_state.facts.push_back (fact);
                }
            }

            void
            addTypeFacts (const std::string& term, const Type* type)
            {
                if (m_isBound)
                {
                    return;
                }
                if (type->is (TypeKind::Int))
                {
                    addFact (isInRange (term, type));
                }
                else if (type->is (TypeKind::Slice))
                {
                    addFact ("(and (<= 0 (len " + term + ")) (< (len " + term + ") " + power (63) +
                             "))");
                }
                else if (type->is (TypeKind::Str))
                {
                    addFact ("(and (<= 0 (length " + term + ")) (< (length " + term + ") " +
                             power (63) + "))");
                }
            }

            // a function of the solver that nothing is known about, but that it is a function
            std::string
            call (const std::string& name, const std::vector<std::string>& sorts,
                  const std::string& result, const std::vector<std::string>& arguments)
            {
                if (m_declared.insert (name).second)
                {
                    m_types += "(declare-fun " + name + " (";
                    for (const std::string& sort : sorts)
                    {
                        m_types += sort + " ";
                    }
                    m_types += ") " + result + ")\n";
                }
                if (arguments.empty ())
                {
                    return name;
                }
                std::string term = "(" + name;
                for (const std::string& argument : arguments)
                {
                    term += " " + argument;
                }
                return term + ")";
            }

            ////////////////////////////////////////////////////////////////////
            // Questions
            ////////////////////////////////////////////////////////////////////

            /** Asks whether a check always holds. Afterwards it is a fact. */
            void
            require (const Node* node, const std::string& goal)
            {
                if (!m_isQuiet && m_state.isReachable)
                {
                    m_checks[node].push_back (m_questions.size ());
                    m_questions.push_back (Question{node, m_state.facts, goal, getWatched ()});
                }
                if (!m_isQuiet)
                {
                    addFact (goal);
                }
            }

            /** Notes that a check exists that nothing can be said about. */
            void
            giveUp (const Node* node)
            {
                if (!m_isQuiet)
                {
                    m_unclear.insert (node);
                }
            }

            // numbers and bools that an example can show
            std::vector<std::pair<std::string, std::string>>
            getWatched () const
            {
                std::vector<std::pair<std::string, std::string>> watched;
                for (const auto& [symbol, term] : m_state.values)
                {
                    if (symbol->type->is (TypeKind::Int) || symbol->type->is (TypeKind::Bool))
                    {
                        watched.emplace_back (symbol->name, term);
                    }
                    else if (symbol->type->is (TypeKind::Slice))
                    {
                        watched.emplace_back (symbol->name + ".length", "(len " + term + ")");
                    }
                    else if (symbol->type->is (TypeKind::Class))
                    {
                        for (const Symbol* field : symbol->type->symbol->fields)
                        {
                            if (field->type->is (TypeKind::Int) || field->type->is (TypeKind::Bool))
                            {
                                watched.emplace_back (
                                    symbol->name + "." + field->name,
                                    "(" + fieldOf (symbol->type->symbol, field->name) + " " +
                                        term + ")");
                            }
                        }
                    }
                }
                std::sort (watched.begin (), watched.end ());
                return watched;
            }

            ////////////////////////////////////////////////////////////////////
            // Functions
            ////////////////////////////////////////////////////////////////////

            static const Node*
            getContracts (const Symbol* function)
            {
                return function->node->firstChild->next->next->next;
            }

            void
            proveFunction (const Symbol* function)
            {
                m_function = function;
                m_state = State ();
                m_loops.clear ();
                m_cleanups.clear ();
                m_visited.clear ();
                for (const Symbol* parameter : function->parameters)
                {
                    m_state.values[parameter] = makeUnknown (parameter->name, parameter->type);
                }
                const Node* contracts = getContracts (function);
                for (const Node* node = contracts->firstChild; node != nullptr; node = node->next)
                {
                    if (node->kind == NodeKind::Requires)
                    {
                        std::string condition = evaluateOrGiveUp (node->firstChild);
                        if (!condition.empty ())
                        {
                            addFact (condition);
                        }
                    }
                }
                m_entry = m_state.values;
                for (const Node* node = contracts->firstChild; node != nullptr; node = node->next)
                {
                    if (node->kind == NodeKind::Ensures)
                    {
                        evaluateOld (node);
                    }
                }
                execute (contracts->next->firstChild);
                if (m_state.isReachable)
                {
                    checkEnsures ("");
                }
            }

            void
            evaluateOld (const Node* node)
            {
                if (isBuiltin (node, "old"))
                {
                    evaluateOrGiveUp (node->lastChild);
                    return;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    evaluateOld (child);
                }
            }

            void
            checkEnsures (const std::string& result)
            {
                // finally blocks run before the contract is checked
                for (const Node* cleanup : m_cleanups)
                {
                    forget (cleanup);
                }
                m_result = result;
                for (const Node* node = getContracts (m_function)->firstChild; node != nullptr;
                     node = node->next)
                {
                    if (node->kind == NodeKind::Ensures)
                    {
                        checkCondition (node);
                    }
                }
                m_state.isReachable = false;
            }

            // requires, ensures and invariant
            void
            checkCondition (const Node* node)
            {
                std::string condition = evaluateOrGiveUp (node->firstChild);
                if (condition.empty ())
                {
                    giveUp (node);
                }
                else
                {
                    require (node, condition);
                }
            }

            static bool
            isBuiltin (const Node* node, const char* name)
            {
                return node->kind == NodeKind::Call && node->symbol != nullptr &&
                       node->symbol->kind == SymbolKind::Builtin && node->symbol->name == name;
            }

            ////////////////////////////////////////////////////////////////////
            // Statements
            ////////////////////////////////////////////////////////////////////

            void
            execute (const Node* first)
            {
                for (const Node* node = first; node != nullptr && m_state.isReachable;
                     node = node->next)
                {
                    executeStatement (node);
                }
            }

            void
            executeStatement (const Node* node)
            {
                switch (node->kind)
                {
                    case NodeKind::Let:
                        m_state.values[node->symbol] =
                            evaluateOrUnknown (node->lastChild, node->symbol->type,
                                               node->symbol->name);
                        break;
                    case NodeKind::Assign:
                        executeAssign (node);
                        break;
                    case NodeKind::CallStatement:
                        if (evaluateOrGiveUp (node->firstChild).empty ())
                        {
                            forget (node);
                        }
                        break;
                    case NodeKind::Return:
                    {
                        std::string result;
                        if (node->firstChild != nullptr)
                        {
                            result = evaluateOrUnknown (node->firstChild, m_function->type,
                                                        "result");
                        }
                        checkEnsures (result);
                        break;
                    }
                    case NodeKind::Fail:
                        evaluateOrGiveUp (node->firstChild);
                        m_state.isReachable = false;
                        break;
                    case NodeKind::Break:
                        forgetCleanups (m_loops.back ().cleanups);
                        m_loops.back ().breaks.push_back (m_state);
                        m_state.isReachable = false;
                        break;
                    case NodeKind::Continue:
                        forgetCleanups (m_loops.back ().cleanups);
                        m_loops.back ().onContinue ();
                        m_state.isReachable = false;
                        break;
                    case NodeKind::If:
                        executeIf (node);
                        break;
                    case NodeKind::For:
                        executeFor (node);
                        break;
                    case NodeKind::Count:
                        executeCount (node);
                        break;
                    case NodeKind::While:
                        executeWhile (node);
                        break;
                    case NodeKind::Try:
                        executeTry (node);
                        break;
                    case NodeKind::Block:
                        execute (node->firstChild->next);
                        break;
                    default:
                        break;
                }
            }

            void
            executeAssign (const Node* node)
            {
                const Node* target = node->firstChild;
                std::string value = evaluateOrUnknown (node->lastChild, target->type, "value");
                std::size_t count = m_state.facts.size ();
                try
                {
                    if (node->lexeme.text != "=")
                    {
                        value = arithmetic (node, node->lexeme.text.substr (0, 1), target->type,
                                            evaluate (target), value);
                    }
                    else
                    {
                        evaluatePlace (target);
                    }
                    store (target, value);
                }
                catch (const Opaque&)
                {
                    m_state.facts.resize (count);
                    giveUp (node);
                    giveUpAll (target);
                    forgetRoot (target);
                }
            }

            // the checks on the way to a place, but not of the place itself
            void
            evaluatePlace (const Node* place)
            {
                if (place->kind != NodeKind::Name)
                {
                    evaluate (place);
                }
            }

            /** Sets a variable, or a part of one. */
            void
            store (const Node* place, const std::string& value)
            {
                if (place->kind == NodeKind::Name)
                {
                    m_state.values[place->symbol] = value;
                    return;
                }
                const Node* object = place->firstChild;
                bool isQuiet = m_isQuiet;
                m_isQuiet = true; // it was evaluated before
                std::string old = evaluate (object);
                std::string whole;
                if (place->kind == NodeKind::Index)
                {
                    std::string index = evaluateIndex (place);
                    whole = "(slice (store (data " + old + ") " + index + " " +
                            box (value, place->type) +
                            ") (len " + old + "))";
                }
                else
                {
                    const Symbol* structure = object->type->symbol;
                    std::vector<std::string> fields;
                    for (const Symbol* field : structure->fields)
                    {
                        fields.push_back (field->name == place->lexeme.text
                                              ? value
                                              : "(" + fieldOf (structure, field->name) + " " +
                                                    old + ")");
                    }
                    whole = make (structure, fields);
                }
                m_isQuiet = isQuiet;
                store (object, nameTerm (whole, object->type));
            }

            // a name for a long term, so that terms do not grow without end
            std::string
            nameTerm (const std::string& term, const Type* type)
            {
                if (term.size () < 40 || m_isBound)
                {
                    return term;
                }
                std::string name = declare ("t", sortOf (type));
                addFact ("(= " + name + " " + term + ")");
                return name;
            }

            static const Symbol*
            getRoot (const Node* place)
            {
                while (place->kind != NodeKind::Name)
                {
                    place = place->firstChild;
                }
                return place->symbol;
            }

            void
            forgetRoot (const Node* place)
            {
                const Symbol* root = getRoot (place);
                m_state.values[root] = makeUnknown (root->name, root->type);
            }

            /** Forgets the variables that a piece of code changes. */
            void
            forget (const Node* code)
            {
                std::set<const Symbol*> changed;
                collectChanged (code, changed);
                std::vector<const Symbol*> known;
                for (const auto& [symbol, term] : m_state.values)
                {
                    if (changed.count (symbol) != 0)
                    {
                        known.push_back (symbol);
                    }
                }
                std::sort (known.begin (), known.end (),
                           [] (const Symbol* a, const Symbol* b) { return a->name < b->name; });
                std::set<const Symbol*> resized;
                collectResized (code, resized);
                for (const Symbol* symbol : known)
                {
                    forgetValue (symbol, m_state.values[symbol], resized.count (symbol) != 0);
                }
            }

            void
            forgetValue (const Symbol* symbol, const std::string& old, bool isResized)
            {
                std::string value = makeUnknown (symbol->name, symbol->type);
                if (symbol->type->is (TypeKind::Slice) && !isResized)
                {
                    addFact ("(= (len " + value + ") (len " + old + "))");
                }
                m_state.values[symbol] = value;
            }

            /** Finds the slices whose length a piece of code can change, not only their elements. */
            void
            collectResized (const Node* node, std::set<const Symbol*>& resized)
            {
                if (node->kind == NodeKind::Assign && node->firstChild->kind == NodeKind::Name)
                {
                    resized.insert (node->firstChild->symbol);
                }
                if (isBuiltin (node, "append"))
                {
                    resized.insert (getRoot (node->firstChild->next));
                }
                if (node->kind == NodeKind::Call && node->symbol != nullptr &&
                    node->symbol->kind == SymbolKind::Function)
                {
                    const Node* argument = node->firstChild->next;
                    for (const Symbol* parameter : node->symbol->parameters)
                    {
                        if (parameter->isMutable && isResized (node->symbol, parameter))
                        {
                            resized.insert (getRoot (valueOf (argument)));
                        }
                        argument = argument->next;
                    }
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    collectResized (child, resized);
                }
            }

            /** Whether a function can change the length of a parameter. */
            bool
            isResized (const Symbol* function, const Symbol* parameter)
            {
                auto found = m_resized.find (function);
                if (found == m_resized.end ())
                {
                    // while it is being looked at, a function that calls itself could do anything
                    m_resized[function].insert (function->parameters.begin (),
                                                function->parameters.end ());
                    std::set<const Symbol*> resized;
                    collectResized (function->node, resized);
                    m_resized[function] = resized;
                    found = m_resized.find (function);
                }
                return found->second.count (parameter) != 0;
            }

            std::map<const Symbol*, std::set<const Symbol*>> m_resized;

            void
            forgetCleanups (std::size_t first)
            {
                for (std::size_t i = first; i < m_cleanups.size (); ++i)
                {
                    forget (m_cleanups[i]);
                }
            }

            static void
            collectChanged (const Node* node, std::set<const Symbol*>& changed)
            {
                if (node->kind == NodeKind::Assign)
                {
                    changed.insert (getRoot (node->firstChild));
                }
                if (isBuiltin (node, "append"))
                {
                    changed.insert (getRoot (node->firstChild->next));
                }
                if (node->kind == NodeKind::Call && node->symbol != nullptr &&
                    node->symbol->kind == SymbolKind::Function)
                {
                    const Node* argument = node->firstChild->next;
                    for (const Symbol* parameter : node->symbol->parameters)
                    {
                        if (parameter->isMutable)
                        {
                            changed.insert (getRoot (valueOf (argument)));
                        }
                        argument = argument->next;
                    }
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    collectChanged (child, changed);
                }
            }

            static const Node*
            valueOf (const Node* argument)
            {
                return argument->kind == NodeKind::Argument ? argument->firstChild : argument;
            }

            void
            executeIf (const Node* node)
            {
                const Node* body = node->firstChild->next;
                const Node* otherwise = body->next;
                std::string condition = evaluateOrGiveUp (node->firstChild);
                State before = m_state;
                std::vector<State> states;

                if (!condition.empty ())
                {
                    addFact (condition);
                }
                execute (body->firstChild);
                states.push_back (m_state);

                m_state = before;
                if (!condition.empty ())
                {
                    addFact ("(not " + condition + ")");
                }
                if (otherwise != nullptr && otherwise->kind == NodeKind::If)
                {
                    executeIf (otherwise);
                }
                else if (otherwise != nullptr)
                {
                    execute (otherwise->firstChild);
                }
                states.push_back (m_state);
                merge (before, states);
            }

            /** Goes on after code that can end in several states. */
            void
            merge (const State& before, const std::vector<State>& all)
            {
                std::vector<const State*> states;
                for (const State& state : all)
                {
                    if (state.isReachable)
                    {
                        states.push_back (&state);
                    }
                }
                if (states.empty ())
                {
                    m_state = before;
                    m_state.isReachable = false;
                    return;
                }
                if (states.size () == 1)
                {
                    m_state = *states[0];
                    return;
                }
                State merged = before;
                std::vector<std::string> choices;
                std::string any = "(or";
                for (const State* state : states)
                {
                    std::string choice = declare ("way", "Bool");
                    choices.push_back (choice);
                    any += " " + choice;
                    // the facts from before are the first ones of every state
                    for (std::size_t i = before.facts.size (); i < state->facts.size (); ++i)
                    {
                        merged.facts.push_back ("(=> " + choice + " " + state->facts[i] + ")");
                    }
                }
                merged.facts.push_back (any + ")");
                for (auto& [symbol, term] : merged.values)
                {
                    bool isSame = true;
                    for (const State* state : states)
                    {
                        isSame = isSame && state->values.at (symbol) == states[0]->values.at (symbol);
                    }
                    if (isSame)
                    {
                        term = states[0]->values.at (symbol);
                        continue;
                    }
                    term = declare (symbol->name, sortOf (symbol->type));
                    for (std::size_t i = 0; i < states.size (); ++i)
                    {
                        merged.facts.push_back ("(=> " + choices[i] + " (= " + term + " " +
                                                states[i]->values.at (symbol) + "))");
                    }
                }
                m_state = merged;
            }

            void
            checkInvariants (const Node* invariants)
            {
                for (const Node* node = invariants->firstChild; node != nullptr; node = node->next)
                {
                    checkCondition (node);
                }
            }

            void
            assumeInvariants (const Node* invariants)
            {
                bool isQuiet = m_isQuiet;
                m_isQuiet = true;
                for (const Node* node = invariants->firstChild; node != nullptr; node = node->next)
                {
                    std::string condition = evaluateOrGiveUp (node->firstChild);
                    if (!condition.empty ())
                    {
                        addFact (condition);
                    }
                }
                m_isQuiet = isQuiet;
            }

            void
            executeWhile (const Node* node)
            {
                const Node* condition = node->firstChild->next;
                const Node* invariants = condition->next;
                checkInvariants (invariants);
                forget (node->lastChild);
                State before = m_state;
                assumeInvariants (invariants);
                std::string term = evaluateOrGiveUp (condition);
                State atEnd = m_state;
                if (!term.empty ())
                {
                    addFact (term);
                    atEnd.facts.push_back ("(not " + term + ")");
                }
                m_loops.push_back (Loop{{}, [&] { checkInvariants (invariants); },
                                        m_cleanups.size ()});
                execute (node->lastChild->firstChild);
                if (m_state.isReachable)
                {
                    checkInvariants (invariants);
                }
                std::vector<State> states = m_loops.back ().breaks;
                m_loops.pop_back ();
                states.push_back (atEnd);
                merge (before, states);
            }

            static bool
            isName (const Node* node, const Symbol* symbol)
            {
                return node->kind == NodeKind::Name && node->symbol == symbol;
            }

            /**
             * Whether a loop changes its variable only by one, in its step, and where it ends: the
             * comparison with an end that stays the same. Nothing if it is not such a loop.
             */
            const Node*
            findEnd (const Node* node)
            {
                const Node* start = node->firstChild->next;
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
                std::set<const Symbol*> changed;
                collectChanged (node->lastChild, changed);
                if (changed.count (start->symbol) != 0)
                {
                    return nullptr;
                }
                changed.insert (start->symbol);
                std::set<const Symbol*> resized;
                collectResized (node->lastChild, resized);
                return findEnd (condition, start->symbol, direction == '+' ? '<' : '>', changed,
                                resized);
            }

            static const Node*
            findEnd (const Node* condition, const Symbol* variable, char op,
                     const std::set<const Symbol*>& changed, const std::set<const Symbol*>& resized)
            {
                if (condition->kind == NodeKind::Binary && condition->lexeme.text == "and")
                {
                    const Node* found =
                        findEnd (condition->firstChild, variable, op, changed, resized);
                    return found != nullptr
                               ? found
                               : findEnd (condition->lastChild, variable, op, changed, resized);
                }
                bool isEnd = condition->kind == NodeKind::Compare &&
                             condition->lexeme.text[0] == op &&
                             isName (condition->firstChild, variable) &&
                             isFixed (condition->lastChild, changed, resized);
                return isEnd ? condition : nullptr;
            }

            /** Whether an expression has the same value in each round of a loop. */
            static bool
            isFixed (const Node* node, const std::set<const Symbol*>& changed,
                     const std::set<const Symbol*>& resized)
            {
                switch (node->kind)
                {
                    case NodeKind::Number:
                        return true;
                    case NodeKind::Name:
                        return changed.count (node->symbol) == 0;
                    case NodeKind::Member:
                        // the length stays the same when only elements change
                        if (node->firstChild->kind == NodeKind::Name &&
                            node->firstChild->type->is (TypeKind::Slice))
                        {
                            return changed.count (node->firstChild->symbol) == 0 ||
                                   resized.count (node->firstChild->symbol) == 0;
                        }
                        return isFixed (node->firstChild, changed, resized);
                    case NodeKind::Unary:
                    case NodeKind::Binary:
                        for (const Node* child = node->firstChild; child != nullptr;
                             child = child->next)
                        {
                            if (!isFixed (child, changed, resized))
                            {
                                return false;
                            }
                        }
                        return true;
                    default:
                        return false; // such as a call, which could look at something else
                }
            }

            /** Whether the body of a loop leaves its variable alone, and the step goes one way. */
            static char
            getDirection (const Node* node)
            {
                const Node* start = node->firstChild->next;
                const Node* step = start->next->next;
                std::set<const Symbol*> changed;
                collectChanged (node->lastChild, changed);
                bool isSteady = start->symbol->type->is (TypeKind::Int) &&
                                changed.count (start->symbol) == 0 &&
                                step->lexeme.text != "=" &&
                                step->lastChild->kind == NodeKind::Number;
                char op = step->lexeme.text[0];
                return isSteady && (op == '+' || op == '-') ? op : 0;
            }

            /** What is known about the variable of a loop that counts, before each round. */
            void
            addCountFacts (const Node* node, const std::string& first)
            {
                const Symbol* variable = node->firstChild->next->symbol;
                const std::string& now = m_state.values[variable];
                char direction = getDirection (node);
                if (direction == 0)
                {
                    return;
                }
                addFact (std::string (direction == '+' ? "(>= " : "(<= ") + now + " " + first +
                         ")");
                const Node* end = findEnd (node);
                if (end == nullptr)
                {
                    return;
                }
                // the round before was still inside, and the step was one
                bool isQuiet = m_isQuiet;
                m_isQuiet = true;
                std::string last = evaluateOrGiveUp (end->lastChild);
                m_isQuiet = isQuiet;
                if (last.empty ())
                {
                    return;
                }
                if (end->lexeme.text.size () == 2)
                {
                    last = std::string (direction == '+' ? "(+ " : "(- ") + last + " 1)";
                }
                addFact ("(or (= " + now + " " + first + ") (" +
                         (direction == '+' ? "<= " : ">= ") + now + " " + last + "))");
            }

            void
            executeCount (const Node* node)
            {
                const Node* start = node->firstChild->next;
                const Node* condition = start->next;
                const Node* step = condition->next;
                const Node* invariants = step->next;
                executeStatement (start);
                std::string first = m_state.values[start->symbol];
                checkInvariants (invariants);
                // the start is no change, and everything else in the loop is
                forget (node);
                addCountFacts (node, first);
                State before = m_state;
                assumeInvariants (invariants);
                std::string term = evaluateOrGiveUp (condition);
                State atEnd = m_state;
                if (!term.empty ())
                {
                    addFact (term);
                    atEnd.facts.push_back ("(not " + term + ")");
                }
                auto checkNext = [&]
                {
                    executeStatement (step);
                    checkInvariants (invariants);
                };
                m_loops.push_back (Loop{{}, checkNext, m_cleanups.size ()});
                execute (node->lastChild->firstChild);
                if (m_state.isReachable)
                {
                    checkNext ();
                }
                std::vector<State> states = m_loops.back ().breaks;
                m_loops.pop_back ();
                states.push_back (atEnd);
                merge (before, states);
            }

            void
            executeFor (const Node* node)
            {
                const Node* values = node->firstChild->next;
                const Node* invariants = values->next;
                const Type* type = values->type;
                std::string slice = evaluateOrGiveUp (values);
                if (slice.empty ())
                {
                    slice = makeUnknown ("values", type);
                }
                std::string count = "(len " + slice + ")";
                const Symbol* source = values->kind == NodeKind::Name ? values->symbol : nullptr;
                std::string outerVisited;
                if (source != nullptr && m_visited.count (source) != 0)
                {
                    outerVisited = m_visited[source];
                }
                auto atIndex = [&] (const std::string& index)
                {
                    if (source != nullptr)
                    {
                        m_visited[source] = "(slice (data " + slice + ") " + index + ")";
                    }
                };

                atIndex ("0");
                checkInvariants (invariants);
                forget (node->lastChild);
                State before = m_state;

                // after the last round
                atIndex (count);
                assumeInvariants (invariants);
                State atEnd = m_state;

                // any round
                m_state = before;
                std::string index = declare ("index", "Int");
                addFact ("(and (<= 0 " + index + ") (< " + index + " " + count + "))");
                atIndex (index);
                std::string value = select (slice, index, type->element);
                std::string variable = declare (node->symbol->name, sortOf (type->element));
                addFact ("(= " + variable + " " + value + ")");
                addTypeFacts (variable, type->element);
                m_state.values[node->symbol] = variable;
                assumeInvariants (invariants);

                auto checkNext = [&]
                {
                    atIndex ("(+ " + index + " 1)");
                    checkInvariants (invariants);
                    atIndex (index);
                    m_state.values[node->symbol] = variable;
                };
                m_loops.push_back (Loop{{}, checkNext, m_cleanups.size ()});
                execute (node->lastChild->firstChild);
                if (m_state.isReachable)
                {
                    checkNext ();
                }
                std::vector<State> states = m_loops.back ().breaks;
                m_loops.pop_back ();
                states.push_back (atEnd);
                merge (before, states);

                m_visited.erase (source);
                if (!outerVisited.empty ())
                {
                    m_visited[source] = outerVisited;
                }
            }

            void
            executeTry (const Node* node)
            {
                const Node* cleanup =
                    node->lastChild->kind == NodeKind::Finally ? node->lastChild : nullptr;
                State before = m_state;
                std::vector<State> states;
                if (cleanup != nullptr)
                {
                    m_cleanups.push_back (cleanup);
                }
                execute (node->firstChild->firstChild);
                states.push_back (m_state);
                // an error can come from anywhere in the block
                for (const Node* handler = node->firstChild->next;
                     handler != nullptr && handler->kind == NodeKind::Catch;
                     handler = handler->next)
                {
                    m_state = before;
                    forget (node->firstChild);
                    if (handler->symbol != nullptr)
                    {
                        m_state.values[handler->symbol] =
                            makeUnknown (handler->symbol->name, handler->symbol->type);
                    }
                    execute (handler->lastChild->firstChild);
                    states.push_back (m_state);
                }
                if (cleanup == nullptr)
                {
                    merge (before, states);
                    return;
                }
                m_cleanups.pop_back ();

                // the finally block runs after any part of the rest
                m_state = before;
                for (const Node* part = node->firstChild; part != cleanup; part = part->next)
                {
                    forget (part);
                }
                execute (cleanup->firstChild->firstChild);
                merge (before, states);
                if (m_state.isReachable)
                {
                    forget (cleanup);
                }
            }

            ////////////////////////////////////////////////////////////////////
            // Expressions
            ////////////////////////////////////////////////////////////////////

            /** The term of an expression, or nothing if the prover does not understand it. */
            std::string
            evaluateOrGiveUp (const Node* node)
            {
                std::size_t count = m_state.facts.size ();
                try
                {
                    return evaluate (node);
                }
                catch (const Opaque&)
                {
                    // some may only hold behind an 'and' or 'or' that was left halfway
                    m_state.facts.resize (count);
                    giveUpAll (node);
                    return "";
                }
            }

            std::string
            evaluateOrUnknown (const Node* node, const Type* type, const std::string& name)
            {
                std::string term = evaluateOrGiveUp (node);
                if (term.empty ())
                {
                    forget (node);
                    return makeUnknown (name, type);
                }
                return nameTerm (wrap (term, node->type, type), type);
            }

            // every check in an expression that was left halfway
            void
            giveUpAll (const Node* node)
            {
                giveUp (node);
                if (node->kind == NodeKind::Call && node->symbol != nullptr &&
                    node->symbol->kind == SymbolKind::Function)
                {
                    // nobody asked whether this call keeps what the function requires
                    for (const Node* contract = getContracts (node->symbol)->firstChild;
                         contract != nullptr; contract = contract->next)
                    {
                        if (contract->kind == NodeKind::Requires)
                        {
                            giveUp (contract);
                        }
                    }
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    giveUpAll (child);
                }
            }

            /** Puts a value that is never missing into an optional, if one is wanted. */
            static std::string
            wrap (const std::string& term, const Type* from, const Type* to)
            {
                if (from == to || !to->is (TypeKind::Optional))
                {
                    return term;
                }
                if (from->is (TypeKind::None))
                {
                    return "(as missing " + sortOf (to) + ")";
                }
                return "((as some " + sortOf (to) + ") " + term + ")";
            }

            std::string
            evaluate (const Node* node, const Type* type)
            {
                return wrap (evaluate (node), node->type, type);
            }

            std::string
            evaluate (const Node* node)
            {
                switch (node->kind)
                {
                    case NodeKind::Number:
                        return evaluateNumber (node, false);
                    case NodeKind::String:
                        return evaluateString (node);
                    case NodeKind::True:
                        return "true";
                    case NodeKind::False:
                        return "false";
                    case NodeKind::None:
                        return node->type->is (TypeKind::None)
                                   ? "missing"
                                   : "(as missing " + sortOf (node->type) + ")";
                    case NodeKind::Name:
                        return evaluateName (node);
                    case NodeKind::Array:
                        return evaluateArray (node);
                    case NodeKind::Member:
                        return evaluateMember (node);
                    case NodeKind::Index:
                    {
                        std::string slice = evaluate (node->firstChild);
                        std::string index = evaluateIndex (node);
                        if (node->firstChild->type->is (TypeKind::Str))
                        {
                            addTypeFacts (slice, node->firstChild->type);
                            require (node, "(and (<= 0 " + index + ") (< " + index + " (length " +
                                               slice + ")))");
                            std::string byte = call ("byte", {"Str", "Int"}, "Int", {slice, index});
                            addTypeFacts (byte, node->type);
                            return byte;
                        }
                        require (node, "(and (<= 0 " + index + ") (< " + index + " (len " + slice +
                                           ")))");
                        std::string term = select (slice, index, node->type);
                        addTypeFacts (term, node->type);
                        return term;
                    }
                    case NodeKind::Unary:
                        return evaluateUnary (node);
                    case NodeKind::Binary:
                        return evaluateBinary (node);
                    case NodeKind::Compare:
                        return evaluateCompare (node);
                    case NodeKind::ForAll:
                    case NodeKind::Exists:
                        return evaluateQuantifier (node);
                    case NodeKind::TryCall:
                    case NodeKind::Argument:
                        return evaluate (node->firstChild);
                    case NodeKind::Call:
                        return evaluateCall (node);
                    default:
                        throw Opaque ();
                }
            }

            std::string
            evaluateNumber (const Node* node, bool isNegative)
            {
                std::string digits;
                for (char c : node->lexeme.text)
                {
                    if (c != '_')
                    {
                        digits += c;
                    }
                }
                if (node->type->is (TypeKind::Float))
                {
                    std::string name = "float_" + std::string (isNegative ? "minus_" : "") + digits +
                                       "_" + std::to_string (node->type->bits);
                    return call (name, {}, sortOf (node->type), {});
                }
                bool isHex = digits.compare (0, 2, "0x") == 0;
                unsigned long long value =
                    std::strtoull (digits.c_str () + (isHex ? 2 : 0), nullptr, isHex ? 16 : 10);
                return number ((isNegative && value != 0 ? "-" : "") + std::to_string (value));
            }

            std::string
            evaluateString (const Node* node)
            {
                // different literals can be the same text, such as "a" and "\a"
                std::string text = getBytes (node);
                auto found = m_literals.find (text);
                if (found == m_literals.end ())
                {
                    std::string name = "text" + std::to_string (m_literals.size ());
                    m_types += "(declare-const " + name + " Str)\n(assert (= (length " + name +
                               ") " + std::to_string (text.size ()) + "))\n";
                    found = m_literals.emplace (text, name).first;
                }
                return found->second;
            }

            std::string
            evaluateName (const Node* node)
            {
                const Symbol* symbol = node->symbol;
                if (symbol->kind == SymbolKind::Constant)
                {
                    bool isQuiet = m_isQuiet;
                    m_isQuiet = true;
                    std::string term = evaluate (symbol->node->lastChild);
                    m_isQuiet = isQuiet;
                    return term;
                }
                std::string term;
                if (symbol->name == "result" && m_state.values.count (symbol) == 0)
                {
                    term = m_result;
                }
                else
                {
                    auto found = m_state.values.find (symbol);
                    if (found == m_state.values.end ())
                    {
                        throw Opaque ();
                    }
                    term = found->second;
                }
                if (node->present)
                {
                    term = "(val " + term + ")";
                    addTypeFacts (term, node->type);
                }
                return term;
            }

            std::string
            evaluateArray (const Node* node)
            {
                std::string array = getEmptyArray (node->type->element);
                int count = 0;
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    array = "(store " + array + " " + std::to_string (count) + " " +
                            box (evaluate (child, node->type->element), node->type->element) +
                            ")";
                    ++count;
                }
                return "((as slice " + sortOf (node->type) + ") " + array + " " +
                       std::to_string (count) + ")";
            }

            // the elements of an empty slice, which nothing is known about
            std::string
            getEmptyArray (const Type* element)
            {
                std::string sort = sortOfElement (element);
                std::string name = "|elements of " + element->name + "|";
                return call (name, {}, "(Array Int " + sort + ")", {});
            }

            std::string
            evaluateMember (const Node* node)
            {
                const Node* object = node->firstChild;
                std::string term = evaluate (object);
                if (object->type->is (TypeKind::Class))
                {
                    std::string field =
                        "(" + fieldOf (object->type->symbol, node->lexeme.text) + " " + term + ")";
                    addTypeFacts (field, node->type);
                    return field;
                }
                addTypeFacts (term, object->type);
                return "(" + std::string (object->type->is (TypeKind::Str) ? "length" : "len") +
                       " " + term + ")";
            }

            std::string
            evaluateUnary (const Node* node)
            {
                const Node* operand = node->firstChild;
                if (node->lexeme.text == "not")
                {
                    return "(not " + evaluate (operand) + ")";
                }
                if (operand->kind == NodeKind::Number)
                {
                    return evaluateNumber (operand, true);
                }
                std::string term = evaluate (operand);
                if (node->type->is (TypeKind::Float))
                {
                    std::string sort = sortOf (node->type);
                    return call ("negate_" + sort, {sort}, sort, {term});
                }
                std::string result = "(- " + term + ")";
                require (node, isInRange (result, node->type));
                return result;
            }

            std::string
            arithmetic (const Node* node, std::string_view op, const Type* type,
                        const std::string& left, const std::string& right)
            {
                const char* name = op == "+"   ? "+"
                                   : op == "-" ? "-"
                                   : op == "*" ? "*"
                                   : op == "/" ? "quotient"
                                               : "remainder";
                if (type->is (TypeKind::Float))
                {
                    std::string sort = sortOf (type);
                    std::string word = op == "/" ? "divide" : std::string (name);
                    return call ("|" + word + " " + sort + "|", {sort, sort}, sort, {left, right});
                }
                std::string result = "(" + std::string (name) + " " + left + " " + right + ")";
                if (op == "/" || op == "%")
                {
                    std::string condition = "(not (= " + right + " 0))";
                    // only the smallest number divided by -1 does not fit
                    if (op == "/")
                    {
                        condition = "(and " + condition + " " + isInRange (result, type) + ")";
                    }
                    require (node, condition);
                }
                else
                {
                    require (node, isInRange (result, type));
                }
                return result;
            }

            std::string
            evaluateBinary (const Node* node)
            {
                std::string_view op = node->lexeme.text;
                std::string left = evaluate (node->firstChild);
                if (op == "and" || op == "or")
                {
                    // the right side only counts if the left one does not decide it
                    std::string guard = op == "and" ? left : "(not " + left + ")";
                    std::size_t count = m_state.facts.size ();
                    addFact (guard);
                    std::string right = evaluate (node->lastChild);
                    if (!m_isBound)
                    {
                        std::vector<std::string> more (m_state.facts.begin () + count + 1,
                                                       m_state.facts.end ());
                        m_state.facts.resize (count);
                        for (const std::string& fact : more)
                        {
                            addFact ("(=> " + guard + " " + fact + ")");
                        }
                    }
                    return "(" + std::string (op) + " " + left + " " + right + ")";
                }
                std::string right = evaluate (node->lastChild);
                return arithmetic (node, op, node->type, left, right);
            }

            std::string
            compare (std::string_view op, const Type* type, const std::string& left,
                     const std::string& right)
            {
                bool isNegated = op == "!=";
                std::string name = isNegated || op == "==" ? "=" : std::string (op);
                std::string term = "(" + name + " " + left + " " + right + ")";
                if (type->is (TypeKind::Float))
                {
                    // nan is not even equal to itself
                    std::string sort = sortOf (type);
                    term = call ("|" + name + " " + sort + "|", {sort, sort}, "Bool", {left, right});
                }
                return isNegated ? "(not " + term + ")" : term;
            }

            std::string
            evaluateCompare (const Node* node)
            {
                const Node* left = node->firstChild;
                const Node* right = node->lastChild;
                if (left->type->is (TypeKind::None) || right->type->is (TypeKind::None))
                {
                    const Node* value = left->type->is (TypeKind::None) ? right : left;
                    // not with a tester, which versions of Z3 write in different ways
                    std::string term =
                        "(= " + evaluate (value) + " (as missing " + sortOf (value->type) + "))";
                    return node->lexeme.text == "==" ? term : "(not " + term + ")";
                }
                std::string first = evaluate (left);
                return compare (node->lexeme.text, left->type, first, evaluate (right));
            }

            std::string
            evaluateQuantifier (const Node* node)
            {
                const Node* values = node->firstChild;
                const Type* type = values->type;
                std::string begin;
                std::string end;
                std::string slice;
                if (type->is (TypeKind::Range))
                {
                    begin = evaluate (values->firstChild);
                    end = evaluate (values->lastChild);
                }
                else
                {
                    slice = evaluate (values);
                }
                auto getRange = [&] (const std::string& index)
                {
                    return slice.empty ()
                               ? "(and (<= " + begin + " " + index + ") (" +
                                     std::string (values->lexeme.text) + " " + index + " " + end +
                                     "))"
                               : "(and (<= 0 " + index + ") (< " + index + " (len " + slice + ")))";
                };
                auto getValue = [&] (const std::string& index)
                { return slice.empty () ? index : select (slice, index, type->element); };

                // the checks inside have to hold for any one value
                if (!m_isBound && !m_isQuiet)
                {
                    State state = m_state;
                    std::string index = declare ("any", "Int");
                    addFact (getRange (index));
                    std::string value = getValue (index);
                    addTypeFacts (value, type->element);
                    m_state.values[node->symbol] = value;
                    evaluateOrGiveUp (node->lastChild);
                    m_state = state;
                }

                std::string index = "q" + std::to_string (++m_unique);
                bool isBound = m_isBound;
                bool isQuiet = m_isQuiet;
                Environment values_ = m_state.values;
                m_isBound = true;
                m_isQuiet = true;
                m_state.values[node->symbol] = getValue (index);
                std::string body;
                try
                {
                    body = evaluate (node->lastChild);
                }
                catch (const Opaque&)
                {
                    m_isBound = isBound;
                    m_isQuiet = isQuiet;
                    m_state.values = values_;
                    throw;
                }
                m_isBound = isBound;
                m_isQuiet = isQuiet;
                m_state.values = values_;
                bool isForAll = node->kind == NodeKind::ForAll;
                return "(" + std::string (isForAll ? "forall" : "exists") + " ((" + index +
                       " Int)) (" + (isForAll ? "=>" : "and") + " " + getRange (index) + " " + body +
                       "))";
            }

            ////////////////////////////////////////////////////////////////////
            // Calls
            ////////////////////////////////////////////////////////////////////

            std::string
            evaluateCall (const Node* node)
            {
                const Symbol* symbol = node->symbol;
                if (symbol->kind == SymbolKind::Builtin)
                {
                    return evaluateBuiltin (node);
                }
                const std::vector<Symbol*>& parameters =
                    symbol->kind == SymbolKind::Class ? symbol->fields : symbol->parameters;
                std::vector<std::string> arguments;
                const Node* child = node->firstChild->next;
                for (const Symbol* parameter : parameters)
                {
                    arguments.push_back (evaluate (valueOf (child), parameter->type));
                    child = child->next;
                }
                if (symbol->kind == SymbolKind::Class)
                {
                    return make (symbol, arguments);
                }
                return evaluateFunction (node, arguments);
            }

            std::string
            evaluateFunction (const Node* node, const std::vector<std::string>& arguments)
            {
                const Symbol* function = node->symbol;
                checkSeparateElements (node);

                // what the contract of the function means here
                Environment inside;
                for (std::size_t i = 0; i < arguments.size (); ++i)
                {
                    inside[function->parameters[i]] = arguments[i];
                }
                if (!m_isQuiet)
                {
                    checkRequires (function, inside);
                }

                std::string result = "true"; // of a function that returns nothing
                if (!function->type->is (TypeKind::Nothing))
                {
                    result = getResult (function, arguments);
                    addTypeFacts (result, function->type);
                }
                Environment before = inside;
                fixIndexes (node);
                const Node* child = node->firstChild->next;
                for (const Symbol* parameter : function->parameters)
                {
                    if (parameter->isMutable)
                    {
                        std::string value = makeUnknown (parameter->name, parameter->type);
                        inside[parameter] = value;
                        if (parameter->type->is (TypeKind::Slice) &&
                            !isResized (function, parameter))
                        {
                            addFact ("(= (len " + value + ") (len " + before[parameter] + "))");
                        }
                        store (valueOf (child), value);
                    }
                    child = child->next;
                }
                m_indexes.clear ();
                if (!m_isQuiet && !m_isBound)
                {
                    assumeEnsures (function, before, inside, result);
                }
                return result;
            }

            std::map<const Node*, std::string> m_indexes; // those that are known already

            /**
             * Evaluates the indexes of the elements that a call changes. The call finds its elements
             * before it changes anything, also an index of another one.
             */
            void
            fixIndexes (const Node* node)
            {
                std::map<const Node*, std::string> indexes;
                bool isQuiet = m_isQuiet;
                m_isQuiet = true; // they were evaluated before
                const Node* child = node->firstChild->next;
                for (const Symbol* parameter : node->symbol->parameters)
                {
                    const Node* place = valueOf (child);
                    while (parameter->isMutable && place->kind != NodeKind::Name)
                    {
                        if (place->kind == NodeKind::Index)
                        {
                            indexes[place] = evaluate (place->lastChild);
                        }
                        place = place->firstChild;
                    }
                    child = child->next;
                }
                m_isQuiet = isQuiet;
                m_indexes = indexes;
            }

            std::string
            evaluateIndex (const Node* node)
            {
                auto found = m_indexes.find (node);
                return found == m_indexes.end () ? evaluate (node->lastChild) : found->second;
            }

            // The same arguments give the same result, unless the function looks at something else.
            std::string
            getResult (const Symbol* function, const std::vector<std::string>& arguments)
            {
                std::set<const Symbol*> seen;
                if (looksAround (function, seen))
                {
                    return makeUnknown (function->name, function->type);
                }
                std::vector<std::string> sorts;
                for (const Symbol* parameter : function->parameters)
                {
                    sorts.push_back (sortOf (parameter->type));
                }
                return call ("fn_" + function->name, sorts, sortOf (function->type), arguments);
            }

            static bool
            looksAround (const Symbol* function, std::set<const Symbol*>& seen)
            {
                return seen.insert (function).second && looksAround (function->node, seen);
            }

            static bool
            looksAround (const Node* node, std::set<const Symbol*>& seen)
            {
                if (isBuiltin (node, "memoryUsed"))
                {
                    return true;
                }
                if (node->kind == NodeKind::Call && node->symbol != nullptr &&
                    node->symbol->kind == SymbolKind::Function && looksAround (node->symbol, seen))
                {
                    return true;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (looksAround (child, seen))
                    {
                        return true;
                    }
                }
                return false;
            }

            void
            checkRequires (const Symbol* function, const Environment& inside)
            {
                std::vector<std::pair<std::string, std::string>> watched = getWatched ();
                for (const Node* node = getContracts (function)->firstChild; node != nullptr;
                     node = node->next)
                {
                    if (node->kind != NodeKind::Requires)
                    {
                        continue;
                    }
                    std::string condition = evaluateInside (node->firstChild, inside, inside, "");
                    if (condition.empty ())
                    {
                        m_unclear.insert (node);
                        continue;
                    }
                    m_checks[node].push_back (m_questions.size ());
                    m_questions.push_back (Question{node, m_state.facts, condition, watched});
                    addFact (condition);
                }
            }

            void
            assumeEnsures (const Symbol* function, const Environment& before,
                           const Environment& after, const std::string& result)
            {
                for (const Node* node = getContracts (function)->firstChild; node != nullptr;
                     node = node->next)
                {
                    if (node->kind == NodeKind::Ensures)
                    {
                        std::string condition =
                            evaluateInside (node->firstChild, before, after, result);
                        if (!condition.empty ())
                        {
                            addFact (condition);
                        }
                    }
                }
            }

            /** The term of a contract of another function, whose checks are not made here. */
            std::string
            evaluateInside (const Node* node, const Environment& before, const Environment& after,
                            const std::string& result)
            {
                Environment values = m_state.values;
                Environment entry = m_entry;
                std::string outerResult = m_result;
                bool isQuiet = m_isQuiet;
                m_state.values = after;
                m_entry = before;
                m_result = result;
                m_isQuiet = true;
                std::string term = evaluateOrGiveUp (node);
                m_state.values = values;
                m_entry = entry;
                m_result = outerResult;
                m_isQuiet = isQuiet;
                return term;
            }

            // two elements of a slice that a function changes have to be different ones
            void
            checkSeparateElements (const Node* node)
            {
                // elements of different variables are never the same, whatever their indexes are
                std::map<const Symbol*, std::vector<std::string>> indexes;
                const Node* child = node->firstChild->next;
                for (const Symbol* parameter : node->symbol->parameters)
                {
                    const Node* place = valueOf (child);
                    if (parameter->isMutable && place->kind == NodeKind::Index)
                    {
                        bool isQuiet = m_isQuiet;
                        m_isQuiet = true;
                        indexes[getRoot (place)].push_back (evaluate (place->lastChild));
                        m_isQuiet = isQuiet;
                    }
                    child = child->next;
                }
                std::string condition = "(and";
                for (const auto& [slice, terms] : indexes)
                {
                    if (terms.size () > 1)
                    {
                        condition += " (distinct";
                        for (const std::string& term : terms)
                        {
                            condition += " " + term;
                        }
                        condition += ")";
                    }
                }
                if (condition != "(and")
                {
                    require (node, condition + ")");
                }
            }

            std::string
            evaluateBuiltin (const Node* node)
            {
                const std::string& name = node->symbol->name;
                const Node* first = node->firstChild->next;
                if (name == "old")
                {
                    Environment values = m_state.values;
                    bool isQuiet = m_isQuiet;
                    m_state.values = m_entry;
                    m_isQuiet = true; // checked at the start of the function
                    std::string term = evaluateOrGiveUp (first);
                    m_state.values = values;
                    m_isQuiet = isQuiet;
                    if (term.empty ())
                    {
                        throw Opaque ();
                    }
                    return term;
                }
                if (name == "visited")
                {
                    auto found = m_visited.find (first->symbol);
                    if (found == m_visited.end ())
                    {
                        throw Opaque ();
                    }
                    return found->second;
                }
                if (name == "print")
                {
                    for (const Node* child = first; child != nullptr; child = child->next)
                    {
                        evaluateOrGiveUp (child);
                    }
                    return "true";
                }
                if (name == "copy" || name == "promote")
                {
                    return evaluate (first);
                }
                if (name == "memoryUsed")
                {
                    std::string term = makeUnknown ("memory", node->type);
                    addFact ("(<= 0 " + term + ")");
                    return term;
                }
                if (name == "array")
                {
                    std::string count = evaluate (first);
                    std::string value = evaluate (first->next, node->type->element);
                    require (node, "(<= 0 " + count + ")");
                    return "((as slice " + sortOf (node->type) + ") ((as const (Array Int " + sortOfElement (node->type->element) +
                           ")) " + box (value, node->type->element) + ") " + count + ")";
                }
                if (name == "contains")
                {
                    std::string slice = evaluate (first);
                    std::string value = evaluate (first->next);
                    std::string index = "k" + std::to_string (++m_unique);
                    return "(exists ((" + index + " Int)) (and (<= 0 " + index + ") (< " + index +
                           " (len " + slice + ")) " +
                           compare ("==", first->type->element,
                                    "(select (data " + slice + ") " + index + ")", value) +
                           "))";
                }
                if (name == "concat")
                {
                    std::string left = evaluate (first);
                    std::string right = evaluate (first->next);
                    std::string term = "(join " + left + " " + right + ")";
                    addTypeFacts (left, node->type);
                    addTypeFacts (right, node->type);
                    addFact ("(= (length " + term + ") (+ (length " + left + ") (length " + right +
                             ")))");
                    addTypeFacts (term, node->type);
                    return term;
                }
                if (name == "append")
                {
                    std::string slice = evaluate (first);
                    std::string value = evaluate (first->next, first->type->element);
                    std::string whole = "(slice (store (data " + slice + ") (len " + slice + ") " +
                                        box (value, first->type->element) + ") (+ (len " + slice + ") 1))";
                    std::string term = nameTerm (whole, first->type);
                    addTypeFacts (term, first->type); // there is not enough memory for more
                    store (first, term);
                    return "true";
                }
                if (name == "convert" || name == "truncate")
                {
                    return evaluateConversion (node, first);
                }
                // wrappingAdd, wrappingSub and wrappingMul
                std::string left = evaluate (first);
                std::string right = evaluate (first->next);
                std::string op = name == "wrappingAdd"   ? "+"
                                 : name == "wrappingSub" ? "-"
                                                          : "*";
                return truncate ("(" + op + " " + left + " " + right + ")", node->type);
            }

            static std::string
            truncate (const std::string& term, const Type* type)
            {
                std::string size = power (type->bits);
                if (!type->isSigned)
                {
                    return "(mod " + term + " " + size + ")";
                }
                std::string half = power (type->bits - 1);
                return "(- (mod (+ " + term + " " + half + ") " + size + ") " + half + ")";
            }

            std::string
            evaluateConversion (const Node* node, const Node* argument)
            {
                const Type* from = argument->type;
                const Type* to = node->type;
                std::string term = evaluate (argument);
                if (from->is (TypeKind::Int) && to->is (TypeKind::Int))
                {
                    if (node->symbol->name == "truncate")
                    {
                        return truncate (term, to);
                    }
                    require (node, isInRange (term, to));
                    return term;
                }
                if (to->is (TypeKind::Int))
                {
                    giveUp (node);
                }
                std::string result =
                    call ("|" + from->name + " to " + to->name + "|", {sortOf (from)}, sortOf (to),
                          {term});
                addTypeFacts (result, to);
                return result;
            }

            ////////////////////////////////////////////////////////////////////
            // The solver
            ////////////////////////////////////////////////////////////////////

            std::vector<Answer> m_answers;

            /** A file that is removed at the end. */
            class TemporaryFile
            {
            public:
                TemporaryFile ()
                {
                    const char* directory = std::getenv ("TMPDIR");
                    path = std::string (directory == nullptr ? "/tmp" : directory) +
                           "/levain-XXXXXX";
                    int file = mkstemp (path.data ());
                    if (file < 0)
                    {
                        throw std::runtime_error ("cannot make a temporary file");
                    }
                    close (file);
                }

                TemporaryFile (const TemporaryFile&) = delete;
                TemporaryFile& operator= (const TemporaryFile&) = delete;

                ~TemporaryFile ()
                {
                    std::remove (path.c_str ());
                }

                std::string path;
            };

            void
            ask ()
            {
                m_answers.assign (m_questions.size (), Answer ());
                if (m_questions.empty ())
                {
                    return;
                }
                TemporaryFile file;
                {
                    std::ofstream out (file.path);
                    out << "(set-option :timeout 2000)\n" << m_types << m_declarations;
                    std::vector<std::string> names;
                    for (const auto& literal : m_literals)
                    {
                        names.push_back (literal.second);
                    }
                    if (names.size () > 1)
                    {
                        out << "(assert (distinct";
                        for (const std::string& name : names)
                        {
                            out << ' ' << name;
                        }
                        out << "))\n";
                    }
                    for (std::size_t i = 0; i < m_questions.size (); ++i)
                    {
                        const Question& question = m_questions[i];
                        out << "(echo \"@" << i << "\")\n(push)\n";
                        for (const std::string& fact : question.facts)
                        {
                            out << "(assert " << fact << ")\n";
                        }
                        out << "(assert (not " << question.goal << "))\n(check-sat)\n";
                        for (const auto& [name, term] : question.watched)
                        {
                            out << "(echo \"= " << name << "\")\n(eval " << term
                                << " :completion true)\n";
                        }
                        out << "(pop)\n";
                    }
                    if (!out.flush ())
                    {
                        throw std::runtime_error ("cannot write a temporary file");
                    }
                }
                if (std::getenv ("LEVAIN_KEEP_SMT") != nullptr)
                {
                    std::ifstream in (file.path);
                    std::ofstream (std::getenv ("LEVAIN_KEEP_SMT")) << in.rdbuf ();
                }
                std::string command = m_solver + " -smt2 '" + file.path + "' 2>&1";
                FILE* pipe = popen (command.c_str (), "r");
                if (pipe == nullptr)
                {
                    throw std::runtime_error ("cannot start the solver");
                }
                std::string output;
                char buffer[4096];
                std::size_t count = 0;
                while ((count = std::fread (buffer, 1, sizeof (buffer), pipe)) > 0)
                {
                    output.append (buffer, count);
                }
                pclose (pipe);
                readAnswers (output);
            }

            void
            readAnswers (const std::string& output)
            {
                std::istringstream lines (output);
                std::string line;
                std::size_t current = m_answers.size ();
                std::string name;
                bool isExample = false;
                std::size_t seen = 0;
                while (std::getline (lines, line))
                {
                    if (line[0] == '@')
                    {
                        current = std::stoul (line.substr (1));
                        name.clear ();
                        isExample = false;
                        ++seen;
                    }
                    else if (current == m_answers.size ())
                    {
                        throw std::runtime_error ("the solver does not understand the program: " +
                                                  line);
                    }
                    else if (line == "unsat")
                    {
                        m_answers[current].isProved = true;
                    }
                    else if (line == "sat")
                    {
                        isExample = true;
                    }
                    else if (line.compare (0, 2, "= ") == 0)
                    {
                        name = line.substr (2);
                    }
                    else if (isExample && !name.empty () && line.compare (0, 6, "(error") != 0)
                    {
                        std::string value = line;
                        if (value.compare (0, 3, "(- ") == 0)
                        {
                            value = "-" + value.substr (3, value.size () - 4);
                        }
                        std::string& example = m_answers[current].example;
                        example += (example.empty () ? "" : ", ") + name + " = " + value;
                    }
                    else if (line.compare (0, 6, "(error") == 0 && !m_answers[current].isProved &&
                             line.find ("model is not available") == std::string::npos)
                    {
                        throw std::runtime_error ("the solver reports a mistake: " + line);
                    }
                }
                if (seen != m_questions.size ())
                {
                    throw std::runtime_error ("the solver did not answer all questions; its last "
                                              "words were: " + line);
                }
            }

            ////////////////////////////////////////////////////////////////////
            // Results
            ////////////////////////////////////////////////////////////////////

            void
            markProved ()
            {
                for (const auto& [node, questions] : m_checks)
                {
                    bool isProved = m_unclear.count (node) == 0;
                    std::string example;
                    for (std::size_t question : questions)
                    {
                        if (!m_answers[question].isProved)
                        {
                            isProved = false;
                            if (example.empty ())
                            {
                                example = m_answers[question].example;
                            }
                        }
                    }
                    const_cast<Node*> (node)->isProved = isProved;
                    if (isProved)
                    {
                        ++m_program.provedCount;
                    }
                    else
                    {
                        addUnproved (node, example);
                    }
                }
                for (const Node* node : m_unclear)
                {
                    if (m_checks.count (node) == 0 && isCheck (node))
                    {
                        addUnproved (node, "");
                    }
                }
                std::sort (m_program.unproved.begin (), m_program.unproved.end (),
                           [] (const Diagnostic& a, const Diagnostic& b)
                           {
                               return std::tie (a.line, a.column, a.message) <
                                      std::tie (b.line, b.column, b.message);
                           });
            }

            void
            addUnproved (const Node* node, const std::string& example)
            {
                std::string message = describe (node);
                if (!example.empty ())
                {
                    message += "\n    it could fail with " + example;
                }
                m_program.unproved.push_back (
                    Diagnostic{node->lexeme.line, node->lexeme.column, message});
            }

            /** Whether a call changes two elements of one slice, which have to be different. */
            static bool
            changesSeveralElements (const Node* node)
            {
                if (node->symbol == nullptr || node->symbol->kind != SymbolKind::Function)
                {
                    return false;
                }
                std::set<const Symbol*> slices;
                const Node* child = node->firstChild->next;
                for (const Symbol* parameter : node->symbol->parameters)
                {
                    const Node* place = valueOf (child);
                    if (parameter->isMutable && place->kind == NodeKind::Index &&
                        !slices.insert (getRoot (place)).second)
                    {
                        return true;
                    }
                    child = child->next;
                }
                return false;
            }

            static bool
            isCheck (const Node* node)
            {
                switch (node->kind)
                {
                    case NodeKind::Requires:
                    case NodeKind::Ensures:
                    case NodeKind::Invariant:
                    case NodeKind::Index:
                        return true;
                    case NodeKind::Assign:
                        return node->lexeme.text != "=" &&
                               node->firstChild->type->is (TypeKind::Int);
                    case NodeKind::Binary:
                        return node->type->is (TypeKind::Int);
                    case NodeKind::Unary:
                        return node->type->is (TypeKind::Int) &&
                               node->firstChild->kind != NodeKind::Number;
                    case NodeKind::Call:
                        return changesSeveralElements (node) || isBuiltin (node, "array") ||
                               (isBuiltin (node, "convert") && node->type->is (TypeKind::Int));
                    default:
                        return false;
                }
            }

            static std::string
            describe (const Node* node)
            {
                switch (node->kind)
                {
                    case NodeKind::Requires:
                        return "not proved for every call: this 'requires' holds";
                    case NodeKind::Ensures:
                        return "not proved: this 'ensures' holds";
                    case NodeKind::Invariant:
                        return "not proved: this 'invariant' holds";
                    case NodeKind::Index:
                        return "not proved: there is such an element";
                    case NodeKind::Call:
                        if (isBuiltin (node, "array"))
                        {
                            return "not proved: the length is not negative";
                        }
                        if (isBuiltin (node, "convert"))
                        {
                            return "not proved: the number fits into " + node->type->name;
                        }
                        return "not proved: these are different elements";
                    default:
                    {
                        std::string op (node->lexeme.text.substr (0, 1));
                        if (op == "%" || op == "/")
                        {
                            return "not proved: '" + op + "' does not divide by zero" +
                                   (op == "/" ? " or overflow" : "");
                        }
                        return "not proved: the result of '" + op + "' fits into " +
                               (node->kind == NodeKind::Assign ? node->firstChild : node)
                                   ->type->name;
                    }
                }
            }

            ////////////////////////////////////////////////////////////////////
            // never faults
            ////////////////////////////////////////////////////////////////////

            /** The first check of a function, or of one that it calls, that is not proved. */
            const Node*
            findFault (const Node* node, std::set<const Symbol*>& seen)
            {
                if (isCheck (node) && !node->isProved && m_checks.count (node) + m_unclear.count (node) > 0)
                {
                    return node;
                }
                if (node->kind == NodeKind::Call && node->symbol != nullptr &&
                    node->symbol->kind == SymbolKind::Function)
                {
                    if (seen.insert (node->symbol).second)
                    {
                        const Node* found = findFault (node->symbol->node, seen);
                        if (found != nullptr)
                        {
                            return found;
                        }
                    }
                }
                if (node->kind == NodeKind::Name && node->symbol != nullptr &&
                    node->symbol->kind == SymbolKind::Constant)
                {
                    const Node* found = findFault (node->symbol->node, seen);
                    if (found != nullptr)
                    {
                        return found;
                    }
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    const Node* found = findFault (child, seen);
                    if (found != nullptr)
                    {
                        return found;
                    }
                }
                return nullptr;
            }

            void
            checkNeverFaults ()
            {
                for (const Symbol* function : m_program.functions)
                {
                    for (const Node* node = getContracts (function)->firstChild; node != nullptr;
                         node = node->next)
                    {
                        std::set<const Symbol*> seen;
                        seen.insert (function);
                        // a contract goes away only if nobody can notice that it is not evaluated
                        if ((node->kind == NodeKind::Requires || node->kind == NodeKind::Ensures))
                        {
                            keepIfNoticed (node);
                        }
                        if (node->kind != NodeKind::Never || node->lexeme.text != "faults")
                        {
                            continue;
                        }
                        const Node* fault = findFault (function->node, seen);
                        if (fault != nullptr)
                        {
                            m_program.diagnostics.push_back (Diagnostic{
                                node->lexeme.line, node->lexeme.column,
                                "'" + function->name + "' could stop with a fault: line " +
                                    std::to_string (fault->lexeme.line) + ", " +
                                    describe (fault)});
                        }
                    }
                    keepNoticedInvariants (function->node);
                }
            }

            void
            keepNoticedInvariants (const Node* node)
            {
                if (node->kind == NodeKind::Invariant)
                {
                    keepIfNoticed (node);
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    keepNoticedInvariants (child);
                }
            }

            std::map<const Symbol*, bool> m_mayNotEnd;

            /**
             * Whether a condition calls something that could run forever. What a function ensures is
             * only true if it returns, so the condition has to run before that is used.
             */
            bool
            mayNotEnd (const Node* node)
            {
                if (node->kind == NodeKind::While ||
                    (node->kind == NodeKind::Count && findEnd (node) == nullptr))
                {
                    return true;
                }
                if (node->kind == NodeKind::Call && node->symbol != nullptr &&
                    node->symbol->kind == SymbolKind::Function)
                {
                    // a function that is still being looked at calls itself
                    if (m_mayNotEnd.emplace (node->symbol, true).second)
                    {
                        bool result = mayNotEnd (node->symbol->node);
                        m_mayNotEnd[node->symbol] = result;
                    }
                    if (m_mayNotEnd[node->symbol])
                    {
                        return true;
                    }
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (mayNotEnd (child))
                    {
                        return true;
                    }
                }
                return false;
            }

            void
            keepIfNoticed (const Node* node)
            {
                std::set<const Symbol*> seen;
                if (node->isProved && (findFault (node->firstChild, seen) != nullptr ||
                                       findAllocation (node->firstChild) != nullptr ||
                                       mayNotEnd (node->firstChild)))
                {
                    const_cast<Node*> (node)->mustRun = true;
                }
            }
        };
    }

    void
    prove (Program& program, const std::string& solver)
    {
        Prover (program, solver).prove ();
    }
}
