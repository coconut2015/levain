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
#include "builder.hpp"
#include "facts.hpp"
#include "hash.hpp"
#include "program.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <tuple>
#include <unistd.h>
#include <unordered_map>

namespace levain
{
    namespace
    {
        /** Something that the prover cannot say anything about. */
        struct Opaque
        {
        };

        typedef std::map<const Symbol*, std::string, ByOrder> Environment;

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
         * Everything that is asked about the functions of a class, which says nothing about other
         * classes. One for each function would be better still, but to start again takes the solver
         * longer than most functions do.
         */
        struct Script
        {
            std::size_t firstQuestion;
            std::size_t questionCount;
            std::string text;
            std::string key;    // a hash of the text and the version of the solver
            std::string answer; // a line for each question
            bool hasUnknown = false; // the solver gave up, maybe because of the time
        };

        // so many steps for a question, and not a time, since computers differ. That is about 2
        // seconds, and what can be proved usually takes less than a tenth of it.
        constexpr const char* LIMIT = "(set-option :rlimit 3000000)\n";
        // some steps of the solver take long, so this ends what would go on forever
        constexpr int LONGEST_SECONDS = 60;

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
            Prover (Program& program, const std::string& solver, const std::string& version,
                    KeptProofs* kept)
                : m_program (program)
                , m_solver (solver)
                , m_version (version)
                , m_kept (kept)
                , m_broken (program)
            {
            }

            /** Returns the new answers. */
            std::map<std::string, std::string>
            prove ()
            {
                describeTypes ();
                for (Symbol* constant : m_program.constants)
                {
                    m_function = nullptr;
                    m_state = State ();
                    startFunction (constant);
                    evaluateOrGiveUp (constant->node->lastChild);
                    finishFunction ();
                }
                for (Symbol* function : m_program.functions)
                {
                    if (function->owner->isInterface)
                    {
                        continue; // each class with it proves the contracts for itself
                    }
                    startFunction (function);
                    proveFunction (function);
                    finishFunction ();
                }
                finishScript ();
                std::map<std::string, std::string> answers = ask ();
                markProved ();
                findErrors ();
                checkNeverErrors ();
                return answers;
            }

        private:
            struct Loop
            {
                std::vector<State> breaks;
                std::function<void ()> onContinue;
                std::size_t cleanups; // how many finally blocks were around the loop
                bool isSwitch = false; // which 'break' leaves too, but 'continue' does not
            };

            Program& m_program;
            std::string m_solver;
            std::string m_version;
            KeptProofs* m_kept;
            std::vector<Script> m_scripts;
            const Symbol* m_class = nullptr; // which the current script is about
            std::string m_script;
            std::size_t m_firstQuestion = 0;    // of the script
            std::size_t m_writtenQuestions = 0; // of all scripts
            std::string m_types;                // of the current function
            std::string m_declarations;         // the same
            std::vector<Question> m_questions;
            std::map<const Node*, std::vector<std::size_t>> m_checks; // the questions of each node
            std::set<const Node*> m_unclear; // nodes with a check that cannot even be asked

            typedef std::pair<const Node*, const Node*> Required; // a call, and what it has to keep

            std::map<Required, std::vector<std::size_t>> m_required; // the questions of each
            std::set<Required> m_unclearRequired;
            std::set<Required> m_unprovedRequired;
            /** A place where an object has to keep an invariant, and the questions about it. */
            std::map<Required, std::vector<std::size_t>> m_keptInvariants;
            std::set<Required> m_unclearInvariants;
            std::set<Required> m_unprovedInvariants;
            std::vector<std::set<const Symbol*>> m_caught; // by the 'try' blocks around this place
            std::map<std::string, std::string> m_literals;
            std::set<std::string> m_declared;
            int m_unique = 0;

            const Symbol* m_function = nullptr;
            State m_state;
            Environment m_entry; // the values at the start of the function
            std::vector<Loop> m_loops;
            std::vector<const Node*> m_cleanups; // the finally blocks around this place
            Environment m_visited;               // how far the loops over slices are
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
                if (type->is (TypeKind::Char))
                {
                    // all but the halves of a pair in UTF-16
                    return "(and (<= 0 " + term + ") (<= " + term + " 1114111) (or (< " + term +
                           " 55296) (< 57343 " + term + ")))";
                }
                std::string low = type->isSigned ? "(- " + power (type->bits - 1) + ")" : "0";
                std::string end = power (type->isSigned ? type->bits - 1 : type->bits);
                return "(and (<= " + low + " " + term + ") (< " + term + " " + end + "))";
            }

            /** Whether a number is that of a value of an enum. */
            static std::string
            isValue (const std::string& term, const Type* type)
            {
                const std::vector<Symbol*>& values = type->symbol->values;
                if (type->element == nullptr)
                {
                    return "(and (<= 0 " + term + ") (< " + term + " " +
                           std::to_string (values.size ()) + "))";
                }
                std::string condition = "(or false";
                for (const Symbol* value : values)
                {
                    condition += " (= " + term + " " + number (value->number) + ")";
                }
                return condition + ")";
            }

            static std::string
            sortOf (const Type* type)
            {
                switch (type->kind)
                {
                    case TypeKind::Bool:
                        return "Bool";
                    case TypeKind::Int:
                    case TypeKind::Char:
                    case TypeKind::Enum:
                        return "Int";
                    case TypeKind::Float:
                        return type->name == "bfloat16" ? "B16" : "F" + std::to_string (type->bits);
                    case TypeKind::Str:
                        return "Str";
                    case TypeKind::Link:
                        return "Link"; // only the same address is equal
                    case TypeKind::Class:
                        return "S_" + getId (type->name);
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

            /** Something that the solver has to know, if a function uses it. */
            struct Declaration
            {
                std::string name; // only of a class
                std::string sorts;
                std::string body; // of a class, and what else it needs is found in it
                std::string functions;
            };

            std::vector<Declaration> m_known;                          // classes come last
            std::unordered_map<std::string, std::size_t> m_knownNames; // by all that means it

            void
            addKnown (const std::string& sorts, std::initializer_list<const char*> names)
            {
                for (const char* name : names)
                {
                    m_knownNames[name] = m_known.size ();
                }
                m_known.push_back (Declaration{"", sorts, "", ""});
            }

            void
            describeTypes ()
            {
                addKnown ("(declare-sort F16 0)\n", {"F16"});
                addKnown ("(declare-sort B16 0)\n", {"B16"});
                addKnown ("(declare-sort F32 0)\n", {"F32"});
                addKnown ("(declare-sort F64 0)\n", {"F64"});
                addKnown ("(declare-sort Str 0)\n"
                          "(declare-fun length (Str) Int)\n"
                          "(declare-fun join (Str Str) Str)\n",
                          {"Str", "length", "join"});
                addKnown ("(declare-sort Link 0)\n", {"Link"});
                addKnown ("(declare-datatypes ((Slice 1)) ((par (T) "
                          "((slice (data (Array Int T)) (len Int) (cap Int))))))\n",
                          {"Slice", "slice", "data", "len", "cap"});
                addKnown ("(declare-datatypes ((Opt 1)) ((par (T) ((missing) (some (val T))))))\n",
                          {"Opt", "missing", "some", "val"});
                addKnown ("(define-fun quotient ((a Int) (b Int)) Int "
                          "(ite (>= a 0) (div a b) (- (div (- a) b))))\n"
                          "(define-fun remainder ((a Int) (b Int)) Int "
                          "(- a (* b (quotient a b))))\n",
                          {"quotient", "remainder"});
                // their order in the program depends on classes that a question does not speak of
                std::set<const Symbol*, ByName> classes (m_program.classes.begin (),
                                                         m_program.classes.end ());
                for (const Symbol* symbol : classes)
                {
                    Declaration known;
                    std::string id = getId (symbol->name);
                    known.name = "(S_" + id + " 0) ";
                    m_knownNames["S_" + id] = m_known.size ();
                    m_knownNames["make_" + id] = m_known.size ();
                    if (isBoxed (symbol->type))
                    {
                        const Type* optional = m_program.getOptional (symbol->type);
                        for (const Type* element : {symbol->type, optional})
                        {
                            std::string sort = sortOfElement (element);
                            std::string open = "|open " + element->name + "|";
                            known.sorts += "(declare-sort " + sort + " 0)\n";
                            known.functions += "(declare-fun " + open + " (" + sort + ") " +
                                               sortOf (element) + ")\n";
                            m_knownNames[sort] = m_known.size ();
                            m_knownNames[open] = m_known.size ();
                        }
                    }
                    known.body = "((make_" + id;
                    for (const Symbol* field : symbol->fields)
                    {
                        std::string name = fieldOf (symbol, field->name);
                        known.body += " (" + name + " " + sortOf (field->type) + ")";
                        m_knownNames[name] = m_known.size ();
                    }
                    known.body += ")) ";
                    m_known.push_back (known);
                }
            }

            /** Adds what a text for the solver speaks of, also through the fields of classes. */
            void
            addNeeded (std::string_view text, std::set<std::size_t>& needed) const
            {
                constexpr std::string_view ENDS = " ()\n";
                for (std::size_t i = 0; i < text.size ();)
                {
                    if (ENDS.find (text[i]) != std::string_view::npos)
                    {
                        ++i;
                        continue;
                    }
                    std::size_t end =
                        text[i] == '|' ? text.find ('|', i + 1) + 1 : text.find_first_of (ENDS, i);
                    end = std::min (end, text.size ());
                    auto found = m_knownNames.find (std::string (text.substr (i, end - i)));
                    if (found != m_knownNames.end () && needed.insert (found->second).second)
                    {
                        const Declaration& known = m_known[found->second];
                        addNeeded (known.body, needed);
                        addNeeded (known.functions, needed);
                    }
                    i = end;
                }
            }

            /**
             * Only what the text needs, so that other classes can change without another proof. It
             * also saves time, since the solver reads this again for each function.
             */
            std::string
            declareTypes (std::string_view text) const
            {
                std::set<std::size_t> needed;
                addNeeded (text, needed);
                std::string sorts;
                std::string names;
                std::string bodies;
                std::string functions;
                for (std::size_t i : needed)
                {
                    const Declaration& known = m_known[i];
                    sorts += known.sorts;
                    names += known.name;
                    bodies += known.body;
                    functions += known.functions;
                }
                // all classes at once, since they can refer to each other through slices
                return sorts +
                       (names.empty () ? ""
                                       : "(declare-datatypes (" + names + ") (" + bodies + "))\n") +
                       functions;
            }

            static std::string
            fieldOf (const Symbol* structure, std::string_view field)
            {
                return "get_" + getId (structure->name) + "." + std::string (field);
            }

            static std::string
            make (const Symbol* structure, const std::vector<std::string>& fields)
            {
                if (fields.empty ())
                {
                    return "make_" + getId (structure->name);
                }
                std::string term = "(make_" + getId (structure->name);
                for (const std::string& field : fields)
                {
                    term += " " + field;
                }
                return term + ")";
            }

            std::string
            declare (const std::string& name, const std::string& sort)
            {
                // the variable of a singleton has the name 'Global.getGlobal ()'
                std::string term =
                    getId (name.substr (0, name.find (" ("))) + "!" + std::to_string (++m_unique);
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

            /** The length of an array. That of a T[SIZE] is known. */
            static std::string
            lengthOf (const std::string& term, const Type* type)
            {
                return isFixed (type) ? std::to_string (type->length) : "(len " + term + ")";
            }

            void
            addTypeFacts (const std::string& term, const Type* type)
            {
                if (m_isBound)
                {
                    return;
                }
                if (type->is (TypeKind::Int) || type->is (TypeKind::Char))
                {
                    addFact (isInRange (term, type));
                }
                else if (type->is (TypeKind::Enum))
                {
                    addFact (isValue (term, type));
                }
                else if (isFixed (type))
                {
                    addFact ("(= (len " + term + ") " + lengthOf (term, type) + ")");
                }
                else if (type->is (TypeKind::Slice))
                {
                    addFact ("(and (<= 0 (len " + term + ")) (< (len " + term + ") " + power (63) +
                             "))");
                    if (type->isCapped)
                    {
                        addFact ("(and (<= (len " + term + ") (cap " + term + ")) (< (cap " + term +
                                 ") " + power (63) + "))");
                    }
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
                std::set<const Symbol*> replaced; // they have the values of our own parameters
                // a constant is proved without a function
                const Symbol* first = m_function == nullptr ? nullptr : m_function->overridden;
                for (const Symbol* other = first; other != nullptr; other = other->overridden)
                {
                    replaced.insert (other->parameters.begin (), other->parameters.end ());
                }
                for (const auto& [symbol, term] : m_state.values)
                {
                    // a '_' is only in the names of iterators that nobody wrote
                    if (replaced.count (symbol) != 0 ||
                        symbol->name.find ('_') != std::string::npos)
                    {
                        continue;
                    }
                    if (symbol->type->is (TypeKind::Int) || symbol->type->is (TypeKind::Bool))
                    {
                        watched.emplace_back (symbol->name, term);
                    }
                    else if (symbol->type->is (TypeKind::Slice) && !isFixed (symbol->type))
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

            void
            proveFunction (const Symbol* function)
            {
                m_function = function;
                m_state = State ();
                m_loops.clear ();
                m_cleanups.clear ();
                m_caught.clear ();
                m_handlers.clear ();
                m_everFollowed.clear ();
                m_notFollowed.clear ();
                m_visited.clear ();
                for (const Symbol* parameter : function->parameters)
                {
                    m_state.values[parameter] = makeUnknown (parameter->name, parameter->type);
                }
                for (const Symbol* singleton : function->singletons)
                {
                    m_state.values[singleton] = makeUnknown (singleton->name, singleton->type);
                }
                bindReplaced (function, m_state.values);
                assumeWhole (function);
                std::vector<Node*> contracts = getContracts (function);
                for (const Node* node : contracts)
                {
                    if (node->kind == NodeKind::Requires || node->kind == NodeKind::Invariant)
                    {
                        std::string condition = evaluateOrGiveUp (node->firstChild);
                        if (!condition.empty ())
                        {
                            addFact (condition);
                        }
                    }
                }
                m_entry = m_state.values;
                for (const Node* node : contracts)
                {
                    if (node->kind == NodeKind::Ensures || node->kind == NodeKind::EnsuresThrown)
                    {
                        evaluateOld (node);
                    }
                }
                if (function->isAbstract)
                {
                    return;
                }
                forgetReplaced (function);
                execute (function->node->lastChild->firstChild);
                if (m_state.isReachable)
                {
                    checkEnsures ("");
                }
            }

            /**
             * Adds the invariants of the object of a function. The program checks at the start that
             * no error has left the object in the middle of a change, and nobody else can see it
             * there. 'release' and 'isReleased' are there for that too, so they do not know them.
             */
            void
            assumeWhole (const Symbol* function)
            {
                if (function->enclosing != nullptr || function->node->isStatic ||
                    isInvariant (function) || worksIfBroken (function))
                {
                    return;
                }
                const Symbol* object = function->parameters[0];
                for (const Symbol* invariant : getInvariants (function->owner))
                {
                    for (const Node* node : getContracts (invariant))
                    {
                        std::string condition =
                            evaluateFor (invariant, node, m_state.values.at (object), object->type);
                        if (!condition.empty ())
                        {
                            addFact (condition);
                        }
                    }
                }
            }

            /** What an invariant says about an object. Its term can come from the values that
             * change here. */
            std::string
            evaluateFor (const Symbol* invariant, const Node* node, const std::string object,
                         const Type* type)
            {
                const Symbol* parameter = invariant->parameters[0];
                Environment inside;
                inside[parameter] = wrap (object, type, parameter->type);
                return evaluateInside (node->firstChild, inside, inside, "");
            }

            /** Asks whether an object keeps its invariants at a place. Afterwards they are facts.
             */
            void
            requireWhole (const Node* place, const std::string object, const Type* type)
            {
                if (m_isQuiet || !m_state.isReachable)
                {
                    return;
                }
                // 'release' can have got a broken object, and then nothing checks it when it ends
                bool isChecked = m_function == nullptr || !isReleasing (m_function) ||
                                 place->isWholeObject || place->kind == NodeKind::Call;
                for (const Symbol* invariant : getInvariants (type->symbol))
                {
                    for (const Node* node : getContracts (invariant))
                    {
                        std::string condition = evaluateFor (invariant, node, object, type);
                        if (condition.empty () || m_isBound)
                        {
                            m_unclearInvariants.insert ({place, node});
                            continue;
                        }
                        m_keptInvariants[{place, node}].push_back (m_questions.size ());
                        m_questions.push_back (
                            Question{node, m_state.facts, condition, getWatched ()});
                        if (isChecked)
                        {
                            addFact (condition);
                        }
                    }
                }
            }

            /** Notes that nothing can be said about the invariants of an object at a place. */
            void
            giveUpWhole (const Node* place, const Symbol* symbol)
            {
                for (const Symbol* invariant : getInvariants (symbol))
                {
                    for (const Node* node : getContracts (invariant))
                    {
                        m_unclearInvariants.insert ({place, node});
                    }
                }
            }

            /** What the function promises for the exceptions that leave it at a place. */
            std::vector<const Node*>
            findPromises (const Node* code) const
            {
                std::vector<const Node*> promises;
                std::vector<Thrown> leaving;
                for (const Node* node : getContracts (m_function))
                {
                    if (node->kind != NodeKind::EnsuresThrown)
                    {
                        continue;
                    }
                    if (promises.empty () && leaving.empty ())
                    {
                        collectLeaving (code, leaving);
                    }
                    if (std::any_of (leaving.begin (), leaving.end (),
                                     [&] (const Thrown& thrown) { return canFit (node, thrown); }))
                    {
                        promises.push_back (node);
                    }
                }
                return promises;
            }

            /** Asks whether a promise for an exception holds at the place where that leaves. */
            void
            checkPromise (const Node* place, const Node* promise)
            {
                Required kept (place, promise);
                m_promised[m_function].insert (kept);
                std::string condition = evaluateOrGiveUp (promise->firstChild);
                if (condition.empty () || m_isBound)
                {
                    m_unclearPromises.insert (kept);
                    return;
                }
                m_keptPromises[kept].push_back (m_questions.size ());
                m_questions.push_back (Question{promise, m_state.facts, condition, getWatched ()});
            }

            /**
             * Asks for the invariants of the object of this function, and for what the function
             * promises, at each place where an exception leaves it.
             */
            void
            requireKeptIfThrown (const Node* code)
            {
                if (m_function == nullptr)
                {
                    return;
                }
                const bool isWhole = canBreakInvariant (m_function) && canLeave (code);
                const std::vector<const Node*> promises = findPromises (code);
                if (!isWhole && promises.empty ())
                {
                    return;
                }
                State before = m_state;
                forget (findChangesBeforeException (code));
                for (const Node* cleanup : m_cleanups)
                {
                    forget (cleanup);
                }
                if (isWhole)
                {
                    const Symbol* object = m_function->parameters[0];
                    requireWhole (code, m_state.values.at (object), object->type);
                    m_thrown[m_function].insert (code);
                }
                bindReplaced (m_function, m_state.values);
                const State leaving = m_state;
                for (const Node* promise : promises)
                {
                    // they can be about different exceptions, so none helps to prove another one
                    m_state = leaving;
                    checkPromise (code, promise);
                }
                m_state = before;
            }

            /** A 'try' around the place that is looked at, and what holds where its 'catch' start.
             */
            struct Handlers
            {
                const Node* statement;
                std::size_t cleanups; // how many 'finally' blocks were around its block
                std::map<const Node*, std::vector<State>> states;
            };

            typedef std::function<void (const std::vector<Thrown>&)> Assumption;

            std::vector<Handlers> m_handlers;
            const Node* m_statement = nullptr; // which is evaluated now
            std::set<const Node*> m_followed;  // whose exceptions were followed, in this statement
            std::set<const Node*> m_everFollowed;   // the same for the whole function
            std::set<const Node*> m_notFollowed;    // at least once
            static constexpr std::size_t MANY = 20; // ways to one 'catch', which only cost time

            /**
             * Follows exceptions from a place to each 'catch' that takes some of them, and out of
             * the function. The state is the one when they leave the place.
             *
             * @param   assume
             *          adds what is known if it is one of some exceptions
             */
            void
            followExceptions (const Node* place, std::vector<Thrown> thrown,
                              const Assumption& assume)
            {
                const State leaving = m_state;
                for (auto handlers = m_handlers.rbegin (); handlers != m_handlers.rend ();
                     ++handlers)
                {
                    for (const Node* handler = handlers->statement->firstChild->next;
                         handler != nullptr && handler->kind == NodeKind::Catch;
                         handler = handler->next)
                    {
                        std::vector<Thrown> caught;
                        std::vector<Thrown> rest;
                        for (const Thrown& exception : thrown)
                        {
                            if (auto part = getCaught (exception, handler->firstChild->symbol))
                            {
                                caught.push_back (*part);
                            }
                            if (auto part = getUncaught (exception, handler->firstChild->symbol))
                            {
                                rest.push_back (*part);
                            }
                        }
                        thrown = rest;
                        // one more than MANY says that there are too many
                        if (!caught.empty () && handlers->states[handler].size () <= MANY)
                        {
                            m_state = leaving;
                            assume (caught);
                            forgetCleanups (handlers->cleanups);
                            handlers->states[handler].push_back (m_state);
                        }
                    }
                }
                if (!thrown.empty ())
                {
                    leaveFunction (leaving, thrown, assume);
                }
                m_state = leaving;
                m_followed.insert (place);
                m_everFollowed.insert (place);
            }

            /** Asks for all that has to hold when some exceptions leave the function. */
            void
            leaveFunction (const State& leaving, const std::vector<Thrown>& thrown,
                           const Assumption& assume)
            {
                if (canBreakInvariant (m_function))
                {
                    m_state = leaving;
                    assume (thrown);
                    forgetCleanups (0);
                    const Symbol* object = m_function->parameters[0];
                    requireWhole (m_statement, m_state.values.at (object), object->type);
                    m_thrown[m_function].insert (m_statement);
                }
                for (const Node* promise : getContracts (m_function))
                {
                    if (promise->kind != NodeKind::EnsuresThrown)
                    {
                        continue;
                    }
                    std::vector<Thrown> fitting = getFitting (promise, thrown);
                    if (fitting.empty ())
                    {
                        continue;
                    }
                    // they can be about different exceptions, so none helps to prove another one
                    m_state = leaving;
                    assume (fitting);
                    forgetCleanups (0);
                    assumeWhole (m_function); // the program has checked that before
                    bindReplaced (m_function, m_state.values);
                    checkPromise (m_statement, promise);
                }
            }

            /** The part of some exceptions that an 'ensures (throws ...)' is about. */
            static std::vector<Thrown>
            getFitting (const Node* promise, const std::vector<Thrown>& thrown)
            {
                if (promise->firstChild->next == nullptr)
                {
                    return thrown;
                }
                std::vector<Thrown> fitting;
                for (const Thrown& exception : thrown)
                {
                    for (const Node* name = promise->lastChild->firstChild; name != nullptr;
                         name = name->next)
                    {
                        if (auto part = getCaught (exception, name->symbol))
                        {
                            fitting.push_back (*part);
                        }
                    }
                }
                return fitting;
            }

            /** Whether an 'ensures (throws ...)' is about each of some exceptions. */
            static bool
            coversEach (const Node* promise, const std::vector<Thrown>& thrown)
            {
                return std::all_of (thrown.begin (), thrown.end (),
                                    [&] (const Thrown& exception)
                                    {
                                        if (promise->firstChild->next == nullptr)
                                        {
                                            return true;
                                        }
                                        for (const Node* name = promise->lastChild->firstChild;
                                             name != nullptr; name = name->next)
                                        {
                                            if (isA (exception.symbol, name->symbol))
                                            {
                                                return true;
                                            }
                                        }
                                        return false;
                                    });
            }

            /**
             * Follows the exceptions of a call. Its arguments are evaluated, and it has all that it
             * requires.
             */
            void
            followCall (const Node* node, const Environment& before)
            {
                const Symbol* function = node->symbol;
                const State state = m_state;
                try
                {
                    fixIndexes (node);
                    Environment after = before;
                    const Changes& changes = function->facts.changesBeforeException;
                    const Node* child = node->firstChild->next;
                    for (const Symbol* parameter : function->parameters)
                    {
                        auto found = changes.find (parameter);
                        if (found != changes.end ())
                        {
                            after[parameter] = changeArgument (
                                parameter, valueOf (child), before.at (parameter), found->second);
                        }
                        child = child->next;
                    }
                    bindReplaced (function, after);
                    forgetSingletons (function, changes);
                    std::vector<Thrown> thrown;
                    for (const auto& [exception, way] : function->exceptions)
                    {
                        thrown.push_back (exception);
                    }
                    m_indexes.clear ();
                    followExceptions (node, thrown,
                                      [&] (const std::vector<Thrown>& exceptions)
                                      {
                                          assumePromises (function, before, after, exceptions);
                                          assumeKept (function, after);
                                      });
                }
                catch (const Opaque&)
                {
                    // whoever asks sees that these exceptions were not followed
                }
                m_indexes.clear ();
                m_state = state;
            }

            /** Adds what a function ensures if one of some exceptions leaves it. */
            void
            assumePromises (const Symbol* function, const Environment& before,
                            const Environment& after, const std::vector<Thrown>& exceptions)
            {
                for (const Node* node : getContracts (function))
                {
                    if (node->kind == NodeKind::EnsuresThrown && coversEach (node, exceptions))
                    {
                        std::string condition =
                            evaluateInside (node->firstChild, before, after, "");
                        if (!condition.empty ())
                        {
                            addFact (condition);
                        }
                    }
                }
            }

            static bool
            canThrow (const Node* node)
            {
                const Symbol* called = getThrowing (node);
                return node->kind == NodeKind::Throw ||
                       (called != nullptr && !called->exceptions.empty ());
            }

            /** Whether some code has a place with exceptions that is in a set, or that is not. */
            static bool
            hasPlace (const Node* code, const std::set<const Node*>& places, bool isIn)
            {
                if (canThrow (code) && (places.count (code) != 0) == isIn)
                {
                    return true;
                }
                for (const Node* child = code->firstChild; child != nullptr; child = child->next)
                {
                    if (hasPlace (child, places, isIn))
                    {
                        return true;
                    }
                }
                return false;
            }

            /** Notes the places in some code whose exceptions were not followed just now. */
            void
            addNotFollowed (const Node* code)
            {
                if (canThrow (code) && m_followed.count (code) == 0)
                {
                    m_notFollowed.insert (code);
                }
                for (const Node* child = code->firstChild; child != nullptr; child = child->next)
                {
                    addNotFollowed (child);
                }
            }

            void
            startStatement (const Node* node)
            {
                m_statement = node;
                m_followed.clear ();
            }

            /** After a statement: what its exceptions need, if not all of them were followed. */
            void
            finishStatement (const Node* node, const State& before)
            {
                addNotFollowed (node);
                if (hasPlace (node, m_followed, false))
                {
                    const State after = std::exchange (m_state, before);
                    requireKeptIfThrown (node);
                    m_state = after;
                }
            }

            /** Where each function has to keep what it promises for an exception. */
            std::map<const Symbol*, std::set<Required>> m_promised;
            std::map<Required, std::vector<std::size_t>> m_keptPromises;
            std::set<Required> m_unclearPromises;
            std::set<Required> m_unprovedPromises;

            /** Where exceptions can leave each function. */
            std::map<const Symbol*, std::set<const Node*>> m_thrown;

            /** The exceptions in a piece of code that get past all 'catch' of this function. */
            void
            collectLeaving (const Node* code, std::vector<Thrown>& leaving) const
            {
                auto add = [&] (const Thrown& exception)
                {
                    if (std::optional<Thrown> rest = getRest (exception))
                    {
                        leaving.push_back (*rest);
                    }
                };
                if (code->kind == NodeKind::Throw)
                {
                    for (const Thrown& exception : getThrown (code))
                    {
                        add (exception);
                    }
                }
                if (const Symbol* called = getThrowing (code))
                {
                    for (const auto& [exception, way] : called->exceptions)
                    {
                        add (exception);
                    }
                }
                for (const Node* child = code->firstChild; child != nullptr; child = child->next)
                {
                    collectLeaving (child, leaving);
                }
            }

            /** What a 'throw' throws, which is more than one if it is caught already. */
            static std::vector<Thrown>
            getThrown (const Node* node)
            {
                if (!node->isRethrown)
                {
                    return {Thrown{node->firstChild->type->symbol, false, {}}};
                }
                std::vector<Thrown> thrown;
                for (const auto& [exception, way] : node->firstChild->symbol->exceptions)
                {
                    thrown.push_back (exception);
                }
                return thrown;
            }

            static bool
            canThrowInside (const Node* code)
            {
                static const std::set<const Node*> NONE;
                return hasPlace (code, NONE, false);
            }

            /** Whether an exception in a piece of code gets past all 'catch' of this function. */
            bool
            canLeave (const Node* code) const
            {
                std::vector<Thrown> leaving;
                collectLeaving (code, leaving);
                return !leaving.empty ();
            }

            /** What of some exceptions no 'catch' of this function takes, or nothing. */
            std::optional<Thrown>
            getRest (const Thrown& exception) const
            {
                std::optional<Thrown> rest = exception;
                for (const std::set<const Symbol*>& caught : m_caught)
                {
                    for (const Symbol* handler : caught)
                    {
                        rest = rest ? getUncaught (*rest, handler) : rest;
                    }
                }
                return rest;
            }

            /**
             * Gives the parameters of the functions that this one replaces their values too, since
             * their contracts are written with those.
             */
            void
            bindReplaced (const Symbol* function, Environment& values)
            {
                for (const Symbol* other = function->overridden; other != nullptr;
                     other = other->overridden)
                {
                    for (std::size_t i = 0; i < other->parameters.size (); ++i)
                    {
                        const Symbol* parameter = function->parameters[i];
                        values[other->parameters[i]] = wrap (values.at (parameter), parameter->type,
                                                             other->parameters[i]->type);
                    }
                }
            }

            void
            forgetReplaced (const Symbol* function)
            {
                for (const Symbol* other = function->overridden; other != nullptr;
                     other = other->overridden)
                {
                    for (const Symbol* parameter : other->parameters)
                    {
                        m_state.values.erase (parameter);
                    }
                }
            }

            /** Whether a contract is written with this function, and not with one that it replaces.
             */
            static bool
            isOwn (const Symbol* function, const Node* contract)
            {
                const Node* contracts = function->node->firstChild->next->next->next;
                for (const Node* node = contracts->firstChild; node != nullptr; node = node->next)
                {
                    if (node == contract)
                    {
                        return true;
                    }
                }
                return false;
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
                if (canBreakInvariant (m_function))
                {
                    const Symbol* object = m_function->parameters[0];
                    requireWhole (m_function->node, m_state.values.at (object), object->type);
                }
                bindReplaced (m_function, m_state.values);
                for (const Node* node : getContracts (m_function))
                {
                    if (node->kind != NodeKind::Ensures)
                    {
                        continue;
                    }
                    if (isOwn (m_function, node))
                    {
                        checkCondition (node);
                    }
                    else
                    {
                        checkReplaced (node);
                    }
                }
                forgetReplaced (m_function);
                m_state.isReachable = false;
            }

            /** Each function decides for itself whether it keeps what the one it replaces says. */
            void
            checkReplaced (const Node* contract)
            {
                Required required (m_function->node, contract);
                std::string condition = evaluateOrGiveUp (contract->firstChild);
                if (condition.empty ())
                {
                    m_unclearRequired.insert (required);
                    return;
                }
                if (m_state.isReachable)
                {
                    m_required[required].push_back (m_questions.size ());
                    m_questions.push_back (
                        Question{contract, m_state.facts, condition, getWatched ()});
                }
                addFact (condition);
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
                const State before = canThrowInside (node) ? m_state : State ();
                switch (node->kind)
                {
                    case NodeKind::Let:
                    case NodeKind::Assign:
                    case NodeKind::CallStatement:
                    case NodeKind::Return:
                    case NodeKind::Throw:
                        startStatement (node);
                        break;
                    case NodeKind::If:
                    case NodeKind::Switch:
                    case NodeKind::For:
                    case NodeKind::Count:
                    case NodeKind::While:
                    case NodeKind::When:
                        giveUpIfThrown (node);
                        break;
                    default:
                        break;
                }
                switch (node->kind)
                {
                    case NodeKind::Let:
                        if (node->lastChild->kind == NodeKind::Start)
                        {
                            start (node->lastChild, node->symbol);
                            finishStatement (node, before);
                            break;
                        }
                        m_state.values[node->symbol] =
                            evaluateOrUnknown (node->lastChild, node->symbol->type,
                                               node->symbol->name);
                        finishStatement (node, before);
                        break;
                    case NodeKind::Assign:
                        executeAssign (node);
                        finishStatement (node, before);
                        break;
                    case NodeKind::CallStatement:
                        if (evaluateOrGiveUp (node->firstChild).empty ())
                        {
                            forget (node);
                        }
                        finishStatement (node, before);
                        break;
                    case NodeKind::Return:
                    {
                        std::string result;
                        if (node->firstChild != nullptr)
                        {
                            result = evaluateOrUnknown (node->firstChild, m_function->type,
                                                        "result");
                        }
                        finishStatement (node, before);
                        checkEnsures (result);
                        break;
                    }
                    case NodeKind::Throw:
                        evaluateOrGiveUp (node->firstChild);
                        followExceptions (node, getThrown (node),
                                          [] (const std::vector<Thrown>&) {});
                        finishStatement (node, before);
                        m_state.isReachable = false;
                        break;
                    case NodeKind::Break:
                        forgetCleanups (m_loops.back ().cleanups);
                        m_loops.back ().breaks.push_back (m_state);
                        m_state.isReachable = false;
                        break;
                    case NodeKind::Continue:
                    {
                        std::size_t loop = m_loops.size () - 1;
                        while (m_loops[loop].isSwitch)
                        {
                            --loop;
                        }
                        forgetCleanups (m_loops[loop].cleanups);
                        m_loops[loop].onContinue ();
                        m_state.isReachable = false;
                        break;
                    }
                    case NodeKind::Switch:
                        executeSwitch (node);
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
                    case NodeKind::When:
                    {
                        // the block only starts when this holds
                        const std::string condition = evaluateOrGiveUp (node->firstChild);
                        if (!condition.empty ())
                        {
                            addFact (condition);
                        }
                        break;
                    }
                    case NodeKind::Block:
                        execute (node->firstChild->next);
                        break;
                    default:
                        break;
                }
            }

            /**
             * What each task with a name ensures, which is only true after its end. The arguments
             * and the result are the same as those of a call at the start, since nobody else can
             * see or change them until then.
             */
            std::map<const Symbol*, std::vector<std::string>> m_ensured;
            bool m_isStarting = false; // in the call of a task

            /** The parameters of a task before it starts, and when it has ended in any way. */
            struct Values
            {
                Environment before;
                Environment after;
            };

            std::map<const Symbol*, Values> m_given; // for each task with a name
            Values m_lastGiven;                      // to the task that was started last

            void
            start (const Node* node, const Symbol* task)
            {
                m_ensured[task].clear ();
                m_given.erase (task);
                std::string result = evaluateOrGiveUp (node);
                const Type* type = node->type->element;
                if (result.empty ())
                {
                    forget (node);
                    result = type->is (TypeKind::Nothing) ? "true" : makeUnknown (task->name, type);
                }
                else
                {
                    m_ensured[task] = std::move (m_laterFacts);
                    m_given[task] = m_lastGiven;
                }
                m_laterFacts.clear ();
                m_state.values[task] =
                    type->is (TypeKind::Nothing) ? result : nameTerm (result, type);
            }

            std::vector<std::string> m_laterFacts; // of the task that was started last

            std::string
            evaluateStart (const Node* node)
            {
                const Node* call = node->firstChild;
                std::vector<std::string> arguments;
                const Node* child = call->firstChild->next;
                for (const Symbol* parameter : call->symbol->parameters)
                {
                    arguments.push_back (evaluate (valueOf (child), parameter->type));
                    child = child->next;
                }
                m_laterFacts.clear ();
                m_isStarting = true;
                try
                {
                    std::string result = evaluateFunction (call, arguments);
                    m_isStarting = false;
                    return result;
                }
                catch (const Opaque&)
                {
                    m_isStarting = false;
                    throw;
                }
            }

            std::string
            evaluateGet (const Node* node)
            {
                if (!m_isQuiet && m_function != nullptr && canThrow (node))
                {
                    followGet (node);
                }
                for (const std::string& fact : m_ensured[node->symbol])
                {
                    addFact (fact);
                }
                return m_state.values.at (node->symbol);
            }

            /**
             * Follows the exceptions of a task. What it was given to change is unknown since its
             * start, and only a normal end says more.
             */
            void
            followGet (const Node* node)
            {
                const Symbol* function = getThrowing (node);
                const State state = m_state;
                std::vector<Thrown> thrown;
                for (const auto& [exception, way] : function->exceptions)
                {
                    thrown.push_back (exception);
                }
                try
                {
                    followExceptions (node, thrown,
                                      [&] (const std::vector<Thrown>& exceptions)
                                      {
                                          auto given = m_given.find (node->symbol);
                                          if (given != m_given.end ())
                                          {
                                              const Values& values = given->second;
                                              assumePromises (function, values.before, values.after,
                                                              exceptions);
                                              assumeKept (function, values.after);
                                          }
                                      });
                }
                catch (const Opaque&)
                {
                    // whoever asks sees that these exceptions were not followed
                }
                m_state = state;
            }

            /** Moves the facts from a position on to those that a task ensures. */
            void
            keepForLater (bool isStarting, std::size_t first)
            {
                if (isStarting)
                {
                    auto begin = m_state.facts.begin () + std::ptrdiff_t (first);
                    m_laterFacts.insert (m_laterFacts.end (), begin, m_state.facts.end ());
                    m_state.facts.erase (begin, m_state.facts.end ());
                }
            }

            /** An exception that comes from the head of a statement, and not from its blocks. */
            void
            giveUpIfThrown (const Node* node)
            {
                if (m_function == nullptr)
                {
                    return;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (child->kind == NodeKind::Block || child->kind == NodeKind::If ||
                        child->kind == NodeKind::Case || child->kind == NodeKind::Default)
                    {
                        continue;
                    }
                    m_followed.clear ();
                    addNotFollowed (child);
                    if (!canLeave (child))
                    {
                        continue;
                    }
                    if (canBreakInvariant (m_function))
                    {
                        giveUpWhole (child, m_function->owner);
                        m_thrown[m_function].insert (child);
                    }
                    for (const Node* promise : findPromises (child))
                    {
                        m_promised[m_function].insert ({child, promise});
                        m_unclearPromises.insert ({child, promise});
                    }
                }
            }

            void
            executeAssign (const Node* node)
            {
                const Node* target = node->firstChild;
                std::string_view text = node->lexeme.text;
                bool isShift = text == "<<=" || text == ">>=";
                std::string value = evaluateOrUnknown (
                    node->lastChild, isShift ? node->lastChild->type : target->type, "value");
                std::size_t count = m_state.facts.size ();
                try
                {
                    if (node->lexeme.text != "=")
                    {
                        value = arithmetic (node, getOperator (node), target->type,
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
                    forget (node);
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
                if (getRoot (place) == nullptr || isHandedOut (place))
                {
                    return; // nobody keeps it, or the call that handed it out forgot it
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
                            box (value, place->type) + ") (len " + old + ") (cap " + old + "))";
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

            /** Forgets what a piece of code changes. */
            void
            forget (const Node* code)
            {
                Changes changes;
                collectChanges (code, changes);
                forget (changes);
            }

            void
            forget (const Changes& changes)
            {
                std::vector<const Symbol*> known;
                for (const auto& [symbol, term] : m_state.values)
                {
                    if (changes.count (symbol) != 0)
                    {
                        known.push_back (symbol);
                    }
                }
                std::sort (known.begin (), known.end (),
                           [] (const Symbol* a, const Symbol* b) { return a->name < b->name; });
                for (const Symbol* symbol : known)
                {
                    m_state.values[symbol] =
                        change (symbol, m_state.values[symbol], changes.at (symbol));
                }
            }

            /** Forgets what a function changes of the singletons. */
            void
            forgetSingletons (const Symbol* function, const Changes& all)
            {
                Changes changes;
                for (const Symbol* singleton : function->singletons)
                {
                    auto found = all.find (singleton);
                    if (found != all.end ())
                    {
                        changes[singleton] = found->second;
                    }
                }
                forget (changes);
            }

            /** A value after a change, of which only the parts are known that stay the same. */
            std::string
            change (const Symbol* symbol, const std::string& old, const Change& change)
            {
                return this->change (symbol->name, symbol->type, old, change);
            }

            std::string
            change (const std::string& name, const Type* type, const std::string& old,
                    const Change& change)
            {
                if (type->is (TypeKind::Class) && !change.isWhole)
                {
                    const Symbol* structure = type->symbol;
                    std::vector<std::string> fields;
                    for (const Symbol* field : structure->fields)
                    {
                        std::string part = "(" + fieldOf (structure, field->name) + " " + old + ")";
                        auto found = change.fields.find (field);
                        if (found != change.fields.end ())
                        {
                            std::string value = makeUnknown (field->name, field->type);
                            keepExtent (field->type, found->second, part, value);
                            part = value;
                        }
                        fields.push_back (part);
                    }
                    return nameTerm (make (structure, fields), type);
                }
                std::string value = makeUnknown (name, type);
                keepExtent (type, change.extent, old, value);
                return value;
            }

            /** Adds what stays the same of an array that changes. */
            void
            keepExtent (const Type* type, Extent extent, const std::string& old,
                        const std::string& value)
            {
                if (type->is (TypeKind::Slice) && extent < Extent::Length)
                {
                    addFact ("(= (len " + value + ") (len " + old + "))");
                }
                if (type->is (TypeKind::Slice) && type->isCapped && extent < Extent::Maximum)
                {
                    addFact ("(= (cap " + value + ") (cap " + old + "))");
                }
            }

            void
            forgetCleanups (std::size_t first)
            {
                for (std::size_t i = first; i < m_cleanups.size (); ++i)
                {
                    forget (m_cleanups[i]);
                }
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

            void
            executeSwitch (const Node* node)
            {
                const Node* first = node->firstChild->next;
                std::string value = evaluateOrGiveUp (node->firstChild);
                State before = m_state;

                // what holds for each part, and what holds if no 'case' fits
                std::vector<std::string> conditions;
                std::string other = "(and true";
                std::size_t defaultPart = std::size_t (-1);
                for (const Node* part = first; part != nullptr; part = part->next)
                {
                    std::string condition = "(or false";
                    for (const Node* label = part->firstChild->firstChild; label != nullptr;
                         label = label->next)
                    {
                        std::string text;
                        if (!findNumber (label, text))
                        {
                            defaultPart = conditions.size ();
                            continue;
                        }
                        condition += " (= " + value + " " + number (text) + ")";
                        other += " (not (= " + value + " " + number (text) + "))";
                    }
                    conditions.push_back (condition);
                }
                other += ")";

                m_loops.push_back (Loop{{}, [] {}, m_cleanups.size (), true});
                State fromAbove = before; // the end of a part without a 'break'
                fromAbove.isReachable = false;
                std::size_t index = 0;
                for (const Node* part = first; part != nullptr; part = part->next, ++index)
                {
                    m_state = before;
                    if (!value.empty ())
                    {
                        addFact (conditions[index] +
                                 (index == defaultPart ? " " + other + ")" : ")"));
                    }
                    if (fromAbove.isReachable)
                    {
                        merge (before, {m_state, fromAbove});
                    }
                    execute (part->lastChild->firstChild);
                    fromAbove = m_state;
                }
                std::vector<State> states = m_loops.back ().breaks;
                m_loops.pop_back ();
                states.push_back (fromAbove);
                if (!coversAll (node))
                {
                    m_state = before;
                    if (!value.empty ())
                    {
                        addFact (other);
                    }
                    states.push_back (m_state);
                }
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

            /** Whether the body of a loop leaves its variable alone, and the step goes one way. */
            static char
            getDirection (const Node* node)
            {
                const Node* start = node->firstChild->next;
                const Node* step = start->next->next;
                Changes changes;
                collectChanges (node->lastChild, changes);
                bool isSteady = start->symbol->type->is (TypeKind::Int) &&
                                changes.count (start->symbol) == 0 &&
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
                std::string count = lengthOf (slice, type);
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
                        m_visited[source] = "(slice (data " + slice + ") " + index + " 0)";
                    }
                };

                atIndex ("0");
                checkInvariants (invariants);
                forget (node); // also the elements, if the loop can change them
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

                if (source != nullptr)
                {
                    m_visited.erase (source);
                }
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
                std::set<const Symbol*> caught;
                for (const Node* handler = node->firstChild->next;
                     handler != nullptr && handler->kind == NodeKind::Catch;
                     handler = handler->next)
                {
                    caught.insert (handler->firstChild->symbol);
                }
                m_caught.push_back (caught);
                m_handlers.push_back (Handlers{node, m_cleanups.size (), {}});
                execute (node->firstChild->firstChild);
                std::map<const Node*, std::vector<State>> ways =
                    std::move (m_handlers.back ().states);
                m_handlers.pop_back ();
                m_caught.pop_back ();
                states.push_back (m_state);
                const bool isFollowed = !hasPlace (node->firstChild, m_everFollowed, false) &&
                                        !hasPlace (node->firstChild, m_notFollowed, true);
                for (const Node* handler = node->firstChild->next;
                     handler != nullptr && handler->kind == NodeKind::Catch;
                     handler = handler->next)
                {
                    m_state = before;
                    if (catchesErrors (handler))
                    {
                        forget (node->firstChild); // an error can come from anywhere
                    }
                    else if (isFollowed && !ways[handler].empty () && ways[handler].size () <= MANY)
                    {
                        merge (before, ways[handler]);
                    }
                    else
                    {
                        // it can come from anywhere in the block, but not before that was changed
                        forget (findChangesBeforeException (node->firstChild));
                    }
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
                // who comes to the end of a block that hands its object over releases nothing
                bool isHandedOver = node->isAdded && node->firstChild->lastChild != nullptr &&
                                    node->firstChild->lastChild->kind == NodeKind::HandOver &&
                                    node->firstChild->lastChild->lastChild->symbol == node->symbol;
                if (m_state.isReachable && !isHandedOver)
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
                bool isNew = node->kind == NodeKind::Call && node->symbol != nullptr &&
                             node->symbol->kind == SymbolKind::Class;
                if ((isNew || node->isWholeObject) && !m_isQuiet)
                {
                    giveUpWhole (node, isNew ? node->symbol : node->type->symbol);
                }
                if (node->kind == NodeKind::Call && node->symbol != nullptr &&
                    node->symbol->kind == SymbolKind::Function)
                {
                    // nobody asked whether this call keeps what the function requires
                    for (const Node* contract : getContracts (node->symbol))
                    {
                        if (contract->kind == NodeKind::Requires && !m_isQuiet)
                        {
                            m_unclearRequired.insert ({node, contract});
                        }
                    }
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    giveUpAll (child);
                }
            }

            /**
             * Puts a value that is never missing into an optional, if one is wanted. An object of
             * which only the base class is known has the fields of that one.
             */
            std::string
            wrap (const std::string& term, const Type* from, const Type* to)
            {
                if (from == to)
                {
                    return term;
                }
                if (from->is (TypeKind::Class) && to->is (TypeKind::Class))
                {
                    std::string object = nameTerm (term, from);
                    std::vector<std::string> fields;
                    for (const Symbol* field : to->symbol->fields)
                    {
                        fields.push_back ("(" + fieldOf (from->symbol, field->name) + " " + object +
                                          ")");
                    }
                    return make (to->symbol, fields);
                }
                if (!to->is (TypeKind::Optional))
                {
                    return term;
                }
                if (from->is (TypeKind::None))
                {
                    return "(as missing " + sortOf (to) + ")";
                }
                return "((as some " + sortOf (to) + ") " + wrap (term, from, to->element) + ")";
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
                    case NodeKind::Character:
                        return std::to_string (*getCharacter (node->lexeme.text));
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
                    {
                        std::string term = evaluateMember (node);
                        if (node->present)
                        {
                            term = "(val " + term + ")";
                            addTypeFacts (term, node->type);
                        }
                        return term;
                    }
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
                        require (node, "(and (<= 0 " + index + ") (< " + index + " " +
                                           lengthOf (slice, node->firstChild->type) + "))");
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
                    case NodeKind::Conditional:
                    {
                        const Node* first = node->firstChild->next;
                        std::string condition = evaluate (node->firstChild);
                        std::string yes = evaluateIf (condition, first, node->type);
                        std::string no =
                            evaluateIf ("(not " + condition + ")", node->lastChild, node->type);
                        return nameTerm ("(ite " + condition + " " + yes + " " + no + ")",
                                         node->type);
                    }
                    case NodeKind::ForAll:
                    case NodeKind::Exists:
                        return evaluateQuantifier (node);
                    case NodeKind::Start:
                        return evaluateStart (node);
                    case NodeKind::Get:
                        return evaluateGet (node);
                    case NodeKind::Stop:
                        return "true";
                    case NodeKind::Locked:
                        evaluate (node->firstChild);
                        return makeUnknown ("locked", node->type); // others can have changed it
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
                    std::string name = "float_" + std::string (isNegative ? "minus_" : "") +
                                       digits + "_" + sortOf (node->type);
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
                if (!symbol->number.empty ()) // the value of an enum, or a constant
                {
                    return number (symbol->number);
                }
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
                if (node->isWholeObject)
                {
                    requireWhole (node, term, node->type);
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
                std::string length = std::to_string (count);
                return "((as slice " + sortOf (node->type) + ") " + array + " " + length + " " +
                       (node->type->isCapped ? length : "0") + ")";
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
                if (object->type->is (TypeKind::Slice) && node->lexeme.text == "capacity")
                {
                    if (m_isBound)
                    {
                        throw Opaque ();
                    }
                    std::string capacity = makeUnknown ("capacity", node->type);
                    addFact ("(<= (len " + term + ") " + capacity + ")");
                    return capacity;
                }
                if (isFixed (object->type))
                {
                    return lengthOf (term, object->type);
                }
                addTypeFacts (term, object->type);
                if (object->type->is (TypeKind::Slice) && node->lexeme.text == "maxLength")
                {
                    return "(cap " + term + ")";
                }
                if (object->type->is (TypeKind::Enum))
                {
                    if (object->type->element == nullptr)
                    {
                        return term;
                    }
                    std::string index = "0";
                    for (const Symbol* value : object->type->symbol->values)
                    {
                        index = "(ite (= " + term + " " + number (value->number) + ") " +
                                std::to_string (value->index) + " " + index + ")";
                    }
                    return index;
                }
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
                if (node->lexeme.text == "~")
                {
                    // all bits change, so that a number and the result make -1, or the highest one
                    std::string highest =
                        node->type->isSigned ? "(- 1)" : "(- " + power (node->type->bits) + " 1)";
                    return "(- " + highest + " " + evaluate (operand) + ")";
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
                if (isBitOperator (op))
                {
                    return bitOperation (node, op, type, left, right);
                }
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

            /** Evaluates what only counts, and only runs, if a condition holds. */
            std::string
            evaluateIf (const std::string& guard, const Node* node, const Type* type)
            {
                std::size_t count = m_state.facts.size ();
                addFact (guard);
                std::string term = evaluate (node, type);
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
                return term;
            }

            /** Reads a term that is only a number and not negative. */
            static bool
            readNumber (const std::string& term, std::uint64_t& value)
            {
                if (term.empty () || term.find_first_not_of ("0123456789") != std::string::npos)
                {
                    return false;
                }
                value = std::strtoull (term.c_str (), nullptr, 10);
                return true;
            }

            /**
             * A bit operation. With a number on the right it is arithmetic that the solver knows,
             * and otherwise a function of which only the sign and the size are known.
             */
            std::string
            bitOperation (const Node* node, std::string_view op, const Type* type, std::string left,
                          std::string right)
            {
                std::uint64_t number = 0;
                std::uint64_t bits = std::uint64_t (type->bits);
                if (op == "<<" || op == ">>")
                {
                    require (node, "(and (<= 0 " + right + ") (< " + right + " " +
                                       std::to_string (bits) + "))");
                    if (readNumber (right, number) && number < bits)
                    {
                        std::string factor = std::to_string (std::uint64_t (1) << number);
                        // 'div' rounds down, as the shift does
                        return op == "<<" ? truncate ("(* " + left + " " + factor + ")", type)
                                          : "(div " + left + " " + factor + ")";
                    }
                }
                if (op == "&" && readNumber (left, number))
                {
                    std::swap (left, right);
                }
                if (op == "&" && readNumber (right, number) && (number & (number + 1)) == 0)
                {
                    // the lowest bits, also of a negative number
                    return number + 1 == 0
                               ? left
                               : "(mod " + left + " " + std::to_string (number + 1) + ")";
                }
                std::string term = call ("|bits " + getBitName (op) + " " + type->name + "|",
                                         {"Int", "Int"}, "Int", {left, right});
                addTypeFacts (term, type);
                std::string isLeft = "(<= 0 " + left + ")";
                std::string isRight = "(<= 0 " + right + ")";
                std::string isBoth = "(and " + isLeft + " " + isRight + ")";
                std::string isResult = "(<= 0 " + term + ")";
                if (op == "&")
                {
                    addFact ("(=> " + isLeft + " (<= 0 " + term + " " + left + "))");
                    addFact ("(=> " + isRight + " (<= 0 " + term + " " + right + "))");
                    addFact ("(= " + isResult + " (or " + isLeft + " " + isRight + "))");
                }
                else if (op == "|")
                {
                    addFact ("(=> " + isBoth + " (and (<= " + left + " " + term + ") (<= " + right +
                             " " + term + " (+ " + left + " " + right + "))))");
                    addFact ("(= " + isResult + " " + isBoth + ")");
                }
                else if (op == "^")
                {
                    addFact ("(=> " + isBoth + " (<= " + term + " (+ " + left + " " + right +
                             ")))");
                    addFact ("(= " + isResult + " (= " + isLeft + " " + isRight + "))");
                    addFact ("(= (= " + term + " 0) (= " + left + " " + right + "))");
                }
                else if (op == ">>")
                {
                    addFact ("(ite " + isLeft + " (<= 0 " + term + " " + left +
                             ") (and (<= " + left + " " + term + ") (< " + term + " 0)))");
                }
                return term;
            }

            static std::string
            getBitName (std::string_view op)
            {
                return op == "&"    ? "and"
                       : op == "|"  ? "or"
                       : op == "^"  ? "xor"
                       : op == "<<" ? "left"
                                    : "right";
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
                    std::string right = evaluateIf (guard, node->lastChild, node->lastChild->type);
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
                    return slice.empty () ? "(and (<= " + begin + " " + index + ") (" +
                                                std::string (values->lexeme.text) + " " + index +
                                                " " + end + "))"
                                          : "(and (<= 0 " + index + ") (< " + index + " " +
                                                lengthOf (slice, type) + "))";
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
                    // from now on, the new object can change what it refers to
                    child = node->firstChild->next;
                    for (const Symbol* field : parameters)
                    {
                        if (field->isReference && field->isMutable)
                        {
                            store (valueOf (child), makeUnknown (field->name, field->type));
                        }
                        child = child->next;
                    }
                    std::string object = make (symbol, arguments);
                    requireWhole (node, object, symbol->type);
                    return object;
                }
                return evaluateFunction (node, arguments);
            }

            std::string
            evaluateFunction (const Node* node, const std::vector<std::string>& arguments)
            {
                const Symbol* function = node->symbol;
                const bool isStarting = std::exchange (m_isStarting, false);
                checkSeparateElements (node);

                // what the contract of the function means here
                Environment inside;
                for (std::size_t i = 0; i < arguments.size (); ++i)
                {
                    inside[function->parameters[i]] = arguments[i];
                }
                bindReplaced (function, inside);
                if (!m_isQuiet)
                {
                    const std::size_t count = m_state.facts.size ();
                    checkRequires (node, inside);
                    keepForLater (isStarting, count); // if it fails, the task ends, and not this
                    if (!m_isBound && m_function != nullptr && canThrow (node))
                    {
                        followCall (node, inside);
                    }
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
                    auto found = function->facts.changes.find (parameter);
                    if (found != function->facts.changes.end ())
                    {
                        inside[parameter] = changeArgument (parameter, valueOf (child),
                                                            before[parameter], found->second);
                    }
                    child = child->next;
                }
                bindReplaced (function, inside);
                forgetSingletons (function, function->facts.changes);
                if (isStarting)
                {
                    m_lastGiven = Values{before, inside};
                }
                if (!m_isQuiet && !m_isBound)
                {
                    const std::size_t count = m_state.facts.size ();
                    assumeEnsures (function, before, inside, result);
                    assumeKept (function, inside);
                    keepForLater (isStarting, count);
                }
                // what it ensures is only true until the caller changes the result
                child = node->firstChild->next;
                for (const Symbol* parameter : function->parameters)
                {
                    auto found = function->facts.handedOut.find (parameter);
                    if (found != function->facts.handedOut.end ())
                    {
                        changeArgument (parameter, valueOf (child), inside[parameter],
                                        found->second);
                    }
                    child = child->next;
                }
                m_indexes.clear ();
                return result;
            }

            /**
             * Changes an argument as its parameter changes, and returns the new value of the
             * parameter. An object of another class has fields that the function does not know.
             */
            std::string
            changeArgument (const Symbol* parameter, const Node* argument, const std::string& old,
                            const Change& change)
            {
                if (argument->type == parameter->type || getRoot (argument) == nullptr)
                {
                    std::string value = this->change (parameter, old, change);
                    store (argument, value);
                    return value;
                }
                bool isQuiet = m_isQuiet;
                m_isQuiet = true; // it was evaluated before
                std::string whole = evaluate (argument);
                m_isQuiet = isQuiet;
                std::string value = this->change (parameter->name, argument->type, whole, change);
                store (argument, value);
                return wrap (value, argument->type, parameter->type);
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
                    while (parameter->isMutable && getRoot (place) != nullptr &&
                           !isHandedOut (place) && place->kind != NodeKind::Name)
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
                if (function->facts.looksAround)
                {
                    return makeUnknown (function->name, function->type);
                }
                std::string value = getKnownValue (function, arguments);
                if (!value.empty ())
                {
                    return value;
                }
                std::vector<std::string> sorts;
                for (const Symbol* parameter : function->parameters)
                {
                    sorts.push_back (sortOf (parameter->type));
                }
                return call ("fn_" + getId (function->name), sorts, sortOf (function->type),
                             arguments);
            }

            /** Whether it belongs to Context<T>, of which everybody knows what 'getContent'
             * returns. */
            static bool
            isPartOfContext (const Symbol* function)
            {
                return function->owner != nullptr && isContextType (function->owner->type);
            }

            /** What a function returns, if that is one of its facts and this is its module. */
            std::string
            getKnownValue (const Symbol* function, const std::vector<std::string>& arguments)
            {
                if (function->facts.value == nullptr || m_function == nullptr ||
                    (function->enclosing == nullptr && // who gets a lambda gets all of it
                     !isPartOfContext (function) &&
                     function->node->tree->getModule () != m_function->node->tree->getModule ()))
                {
                    return "";
                }
                Environment inside;
                for (std::size_t i = 0; i < arguments.size (); ++i)
                {
                    inside[function->parameters[i]] = arguments[i];
                }
                return evaluateInside (function->facts.value, inside, inside, "");
            }

            void
            checkRequires (const Node* call, const Environment& inside)
            {
                std::vector<std::pair<std::string, std::string>> watched = getWatched ();
                for (const Node* node : getContracts (call->symbol))
                {
                    if (node->kind != NodeKind::Requires)
                    {
                        continue;
                    }
                    std::string condition = evaluateInside (node->firstChild, inside, inside, "");
                    if (condition.empty ())
                    {
                        m_unclearRequired.insert ({call, node});
                        continue;
                    }
                    m_required[{call, node}].push_back (m_questions.size ());
                    m_questions.push_back (Question{node, m_state.facts, condition, watched});
                    addFact (condition);
                }
            }

            /** A function that returns has kept the invariants of its object. */
            void
            assumeKept (const Symbol* function, const Environment& after)
            {
                if (function->node->isStatic || function->enclosing != nullptr ||
                    !function->parameters[0]->isMutable || isReleasing (function))
                {
                    return;
                }
                const Symbol* object = function->parameters[0];
                for (const Symbol* invariant : getInvariants (function->owner))
                {
                    for (const Node* node : getContracts (invariant))
                    {
                        std::string condition =
                            evaluateFor (invariant, node, after.at (object), object->type);
                        if (!condition.empty ())
                        {
                            addFact (condition);
                        }
                    }
                }
            }

            void
            assumeEnsures (const Symbol* function, const Environment& before,
                           const Environment& after, const std::string& result)
            {
                for (const Node* node : getContracts (function))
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
                std::string condition = "(and";
                for (const auto& [first, second] : findElementPairs (node))
                {
                    bool isQuiet = m_isQuiet;
                    m_isQuiet = true;
                    condition += " (not (= " + evaluate (first->lastChild) + " " +
                                 evaluate (second->lastChild) + "))";
                    m_isQuiet = isQuiet;
                }
                for (const auto& [first, second] : findLinkPairs (node))
                {
                    bool isQuiet = m_isQuiet;
                    m_isQuiet = true;
                    condition += " (not (= " + evaluate (first) + " " + evaluate (second) + "))";
                    m_isQuiet = isQuiet;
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
                if (name == "readName")
                {
                    throw Opaque (); // equal exceptions can have different classes
                }
                if (name == "print" || name == "writeTrace")
                {
                    for (const Node* child = first; child != nullptr; child = child->next)
                    {
                        evaluateOrGiveUp (child);
                    }
                    return "true";
                }
                if (name == "check")
                {
                    std::string condition = evaluateOrGiveUp (first);
                    if (condition.empty ())
                    {
                        giveUp (node);
                    }
                    else
                    {
                        require (node, condition);
                    }
                    return "true";
                }
                if (name == "copy")
                {
                    if (copiesLinks (node))
                    {
                        giveUp (node);
                    }
                    return evaluate (first);
                }
                if (name == "isStopped")
                {
                    return makeUnknown ("isStopped", node->type); // each time anew
                }
                if (isLinkCall (node))
                {
                    // what links lead to is not in the content, which is all that is known here
                    return makeUnknown ("linked", node->type);
                }
                if (isSharedCall (node))
                {
                    // what is found for them is not needed, but their checks and changes are
                    for (const Node* part = first; part != nullptr && name == "memoryWaitFirst";
                         part = part->next)
                    {
                        evaluate (part);
                    }
                    // others can do something there at any time
                    return node->type->is (TypeKind::Nothing) ? "true"
                                                              : makeUnknown ("shared", node->type);
                }
                if (name == "atomicCanAdd")
                {
                    return makeUnknown ("canAdd", node->type); // nobody knows the number before
                }
                if (name == "memoryClean")
                {
                    return "true";
                }
                if (name == "memoryUsed")
                {
                    std::string term = makeUnknown ("memory", node->type);
                    addFact ("(<= 0 " + term + ")");
                    return term;
                }
                if (name == "slice")
                {
                    std::string slice = evaluate (first);
                    std::string from = evaluate (first->next);
                    std::string to = evaluate (first->next->next);
                    addTypeFacts (slice, first->type);
                    require (node, "(and (<= 0 " + from + ") (<= " + from + " " + to +
                                       ") (<= " + to + " " + lengthOf (slice, first->type) + "))");
                    std::string k = "k" + std::to_string (++m_unique);
                    return nameTerm ("((as slice " + sortOf (node->type) + ") (lambda ((" + k +
                                         " Int)) (select (data " + slice + ") (+ " + k + " " +
                                         from + "))) (- " + to + " " + from + ") 0)",
                                     node->type);
                }
                if (name == "array" && node->type->isCapped)
                {
                    std::string count = evaluate (first);
                    require (node, "(<= 0 " + count + ")");
                    return "((as slice " + sortOf (node->type) + ") " +
                           getEmptyArray (node->type->element) + " 0 " + count + ")";
                }
                if (name == "array")
                {
                    std::string count = evaluate (first);
                    std::string value = evaluate (first->next, node->type->element);
                    require (node, "(<= 0 " + count + ")");
                    return "((as slice " + sortOf (node->type) + ") ((as const (Array Int " +
                           sortOfElement (node->type->element) + ")) " +
                           box (value, node->type->element) + ") " + count + " 0)";
                }
                if (name == "indexOf")
                {
                    return evaluateIndexOf (node, first);
                }
                if (getChangedArray (node) != nullptr && name != "append")
                {
                    return evaluateArrayChange (node, name, first);
                }
                if (name == "contains")
                {
                    std::string slice = evaluate (first);
                    std::string value = evaluate (first->next);
                    std::string index = "k" + std::to_string (++m_unique);
                    return "(exists ((" + index + " Int)) (and (<= 0 " + index + ") (< " + index +
                           " " + lengthOf (slice, first->type) + ") " +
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
                if (name == "characterAt")
                {
                    std::string text = evaluate (first);
                    std::string position = evaluate (first->next);
                    addTypeFacts (text, first->type);
                    require (node, "(and (<= 0 " + position + ") (< " + position + " (length " +
                                       text + ")))");
                    std::string term =
                        call ("|character|", {"Str", "Int"}, "Int", {text, position});
                    addTypeFacts (term, node->type);
                    return term;
                }
                if (name == "append")
                {
                    std::string slice = evaluate (first);
                    std::string value = evaluate (first->next, first->type->element);
                    if (first->type->isCapped)
                    {
                        addTypeFacts (slice, first->type);
                        require (node, "(< (len " + slice + ") (cap " + slice + "))");
                    }
                    std::string whole = "(slice (store (data " + slice + ") (len " + slice + ") " +
                                        box (value, first->type->element) + ") (+ (len " + slice +
                                        ") 1) (cap " + slice + "))";
                    std::string term = nameTerm (whole, first->type);
                    addTypeFacts (term, first->type); // there is not enough memory for more
                    store (first, term);
                    return "true";
                }
                if (name == "fromNumber")
                {
                    std::string term = evaluate (first);
                    std::string sort = sortOf (node->type);
                    return "(ite " + isValue (term, node->type->element) + " ((as some " + sort +
                           ") " + term + ") (as missing " + sort + "))";
                }
                if (name == "convert" || name == "truncate")
                {
                    return evaluateConversion (node, first);
                }
                if (name == "multiplyAdd")
                {
                    std::string sort = sortOf (node->type);
                    std::string a = evaluate (first);
                    std::string b = evaluate (first->next);
                    std::string c = evaluate (first->next->next);
                    return call ("|multiplyAdd " + sort + "|", {sort, sort, sort}, sort, {a, b, c});
                }
                // wrappingAdd, saturatingAdd and the like
                std::string left = evaluate (first);
                std::string right = evaluate (first->next);
                std::string word = name.substr (name.size () - 3);
                std::string op = word == "Add" ? "+" : word == "Sub" ? "-" : "*";
                if (name.compare (0, 10, "saturating") == 0)
                {
                    const Type* type = node->type;
                    std::string exact = nameTerm ("(" + op + " " + left + " " + right + ")", type);
                    std::string end = power (type->isSigned ? type->bits - 1 : type->bits);
                    std::string low = type->isSigned ? "(- " + end + ")" : "0";
                    return "(ite (< " + exact + " " + low + ") " + low + " (ite (>= " + exact +
                           " " + end + ") (- " + end + " 1) " + exact + "))";
                }
                return truncate ("(" + op + " " + left + " " + right + ")", node->type);
            }

            /** The first index of a value, or missing. */
            std::string
            evaluateIndexOf (const Node* node, const Node* first)
            {
                std::string slice = evaluate (first);
                std::string value = evaluate (first->next);
                if (m_isBound)
                {
                    throw Opaque (); // it would need another index for each value of the variable
                }
                std::string result = makeUnknown ("index", node->type);
                std::string index = "k" + std::to_string (++m_unique);
                std::string length = lengthOf (slice, first->type);
                std::string isBefore =
                    "(forall ((" + index + " Int)) (=> (and (<= 0 " + index + ") (< " + index + " ";
                std::string isOther =
                    ")) (not " +
                    compare ("==", first->type->element,
                             "(select (data " + slice + ") " + index + ")", value) +
                    ")))";
                std::string found = "(val " + result + ")";
                addFact ("(ite (= " + result + " (as missing " + sortOf (node->type) + ")) " +
                         isBefore + length + isOther + " (and (<= 0 " + found + ") (< " + found +
                         " " + length + ") " +
                         compare ("==", first->type->element,
                                  "(select (data " + slice + ") " + found + ")", value) +
                         " " + isBefore + found + isOther + "))");
                return result;
            }

            /** Everything but 'append': the check, the new length and the new elements. */
            std::string
            evaluateArrayChange (const Node* node, const std::string& name, const Node* first)
            {
                const Type* element = first->type->element;
                std::string slice = evaluate (first);
                std::string length = lengthOf (slice, first->type);
                std::string data = "(data " + slice + ")";
                std::string cap = "(cap " + slice + ")";
                addTypeFacts (slice, first->type);
                std::vector<std::string> values;
                for (const Node* child = first->next; child != nullptr; child = child->next)
                {
                    bool isElement = child == node->lastChild &&
                                     (name == "insert" || name == "fill" || name == "resize");
                    values.push_back (isElement ? box (evaluate (child, element), element)
                                                : evaluate (child));
                }
                auto isIndex = [&] (const std::string& term)
                {
                    return "(and (<= 0 " + term + ") (< " + term + " " + length + "))";
                };
                std::string k = "k" + std::to_string (++m_unique);
                // the elements, going by the index k
                auto makeData = [&] (const std::string& term)
                {
                    return "(lambda ((" + k + " Int)) " + term + ")";
                };
                std::string result = "true";
                if (name == "appendAll")
                {
                    std::string other = values[0];
                    data =
                        makeData ("(ite (< " + k + " " + length + ") (select " + data + " " + k +
                                  ") (select (data " + other + ") (- " + k + " " + length + ")))");
                    length = "(+ " + length + " (len " + other + "))";
                }
                else if (name == "insert")
                {
                    require (node, "(and (<= 0 " + values[0] + ") (<= " + values[0] + " " + length +
                                       "))");
                    data = makeData ("(ite (= " + k + " " + values[0] + ") " + values[1] +
                                     " (select " + data + " (ite (< " + k + " " + values[0] + ") " +
                                     k + " (- " + k + " 1))))");
                    length = "(+ " + length + " 1)";
                }
                else if (takesOut (node))
                {
                    std::string last = "(- " + length + " 1)";
                    std::string index = name == "removeLast" ? last : values[0];
                    require (node, isIndex (index));
                    result = nameTerm (select (slice, index, element), element);
                    addTypeFacts (result, element);
                    if (name == "removeAt")
                    {
                        data = makeData ("(select " + data + " (ite (< " + k + " " + index + ") " +
                                         k + " (+ " + k + " 1)))");
                    }
                    else if (name == "removeSwap")
                    {
                        data =
                            "(store " + data + " " + index + " (select " + data + " " + last + "))";
                    }
                    length = last;
                }
                else if (name == "removeRange")
                {
                    require (node, "(and (<= 0 " + values[0] + ") (<= " + values[0] + " " +
                                       values[1] + ") (<= " + values[1] + " " + length + "))");
                    std::string count = "(- " + values[1] + " " + values[0] + ")";
                    data = makeData ("(select " + data + " (ite (< " + k + " " + values[0] + ") " +
                                     k + " (+ " + k + " " + count + ")))");
                    length = "(- " + length + " " + count + ")";
                }
                else if (name == "truncate")
                {
                    require (node, "(and (<= 0 " + values[0] + ") (<= " + values[0] + " " + length +
                                       "))");
                    length = values[0];
                }
                else if (name == "setMaxLength")
                {
                    require (node, "(<= " + length + " " + values[0] + ")");
                    cap = values[0];
                }
                else if (name == "clear")
                {
                    length = "0";
                }
                else if (name == "resize")
                {
                    require (node, "(<= 0 " + values[0] + ")");
                    data = makeData ("(ite (< " + k + " " + length + ") (select " + data + " " + k +
                                     ") " + values[1] + ")");
                    length = values[0];
                }
                else if (name == "fill")
                {
                    data = "((as const (Array Int " + sortOfElement (element) + ")) " + values[0] +
                           ")";
                }
                else if (name == "swap")
                {
                    require (node, "(and " + isIndex (values[0]) + " " + isIndex (values[1]) + ")");
                    data = "(store (store " + data + " " + values[0] + " (select " + data + " " +
                           values[1] + ")) " + values[1] + " (select " + data + " " + values[0] +
                           "))";
                }
                else if (name == "reverse")
                {
                    data = makeData ("(select " + data + " (- " + length + " 1 " + k + "))");
                }
                else
                {
                    // it is only about the room for more elements
                    if (name == "reserve")
                    {
                        require (node, "(<= 0 " + values[0] + ")");
                    }
                    return result;
                }
                bool canGrow = name == "insert" || name == "appendAll" || name == "resize";
                if (first->type->isCapped && canGrow)
                {
                    require (node, "(<= " + length + " " + cap + ")");
                }
                std::string term = nameTerm ("((as slice " + sortOf (first->type) + ") " + data +
                                                 " " + length + " " + cap + ")",
                                             first->type);
                addTypeFacts (term, first->type); // there is not enough memory for more
                store (first, term);
                return result;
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
                if ((from->is (TypeKind::Int) || from->is (TypeKind::Enum) ||
                     from->is (TypeKind::Char)) &&
                    (to->is (TypeKind::Int) || to->is (TypeKind::Char)))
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
            startFunction (const Symbol* symbol)
            {
                if (symbol->owner != m_class)
                {
                    finishScript ();
                    m_class = symbol->owner;
                }
            }

            /** Writes what is asked about the current function, and forgets it for the next one. */
            void
            finishFunction ()
            {
                if (m_questions.size () > m_writtenQuestions)
                {
                    m_script += "(push)\n" + m_types + m_declarations;
                    if (m_literals.size () > 1)
                    {
                        m_script += "(assert (distinct";
                        for (const auto& literal : m_literals)
                        {
                            m_script += " " + literal.second;
                        }
                        m_script += "))\n";
                    }
                    for (; m_writtenQuestions < m_questions.size (); ++m_writtenQuestions)
                    {
                        writeQuestion (m_questions[m_writtenQuestions]);
                    }
                    m_script += "(pop)\n";
                }
                m_types.clear ();
                m_declarations.clear ();
                m_literals.clear ();
                m_declared.clear ();
                m_unique = 0;
            }

            void
            writeQuestion (Question& question)
            {
                m_script += "(echo \"@\")\n(push)\n";
                for (const std::string& fact : question.facts)
                {
                    m_script += "(assert " + fact + ")\n";
                }
                m_script += "(assert (not " + question.goal + "))\n(check-sat)\n";
                for (const auto& [name, term] : question.watched)
                {
                    m_script += "(echo \"= " + name + "\")\n(eval " + term + " :completion true)\n";
                }
                m_script += "(pop)\n";
                question = Question{question.node, {}, "", {}};
            }

            void
            finishScript ()
            {
                if (!m_script.empty ())
                {
                    std::string text = LIMIT + declareTypes (m_script) + m_script;
                    m_scripts.push_back (Script{m_firstQuestion,
                                                m_writtenQuestions - m_firstQuestion, text,
                                                getHash (m_version + '\n' + text), ""});
                }
                m_script.clear ();
                m_firstQuestion = m_writtenQuestions;
            }

            /** Finds the answers to all questions, and returns those that were not known before. */
            std::map<std::string, std::string>
            ask ()
            {
                m_answers.assign (m_questions.size (), Answer ());
                if (const char* path = std::getenv ("LEVAIN_KEEP_SMT"))
                {
                    std::ofstream out (path);
                    for (const Script& script : m_scripts)
                    {
                        writeScript (out, script);
                    }
                }
                std::map<std::string, std::vector<Script*>> unknown; // the same can be asked twice
                std::vector<Script*> asked;
                for (Script& script : m_scripts)
                {
                    std::optional<std::string> answer =
                        m_kept == nullptr ? std::nullopt : m_kept->findProof (script.key);
                    if (answer && takeAnswer (script, *answer))
                    {
                        continue;
                    }
                    std::vector<Script*>& same = unknown[script.key];
                    if (same.empty ())
                    {
                        asked.push_back (&script);
                    }
                    same.push_back (&script);
                }
                std::map<std::string, std::string> answers;
                for (const Script* script : askSolvers (asked))
                {
                    answers.emplace (script->key, script->answer);
                }
                for (const Script* script : asked)
                {
                    for (const Script* same : unknown[script->key])
                    {
                        takeAnswer (*same, script->answer);
                    }
                }
                return answers;
            }

            /** Returns whether it is an answer to these questions. A file can be damaged. */
            bool
            takeAnswer (const Script& script, const std::string& answer)
            {
                std::istringstream lines (answer);
                std::string line;
                std::vector<Answer> answers;
                while (std::getline (lines, line))
                {
                    if (line == "proved")
                    {
                        answers.push_back (Answer{true, ""});
                    }
                    else if (line.compare (0, 9, "unproved ") == 0)
                    {
                        answers.push_back (Answer{false, line.substr (9)});
                    }
                    else
                    {
                        return false;
                    }
                }
                if (answers.size () != script.questionCount)
                {
                    return false;
                }
                std::copy (answers.begin (), answers.end (),
                           m_answers.begin () + std::ptrdiff_t (script.firstQuestion));
                return true;
            }

            /**
             * Asks several solvers at once.
             *
             * @return  those whose answers are the same each time
             */
            std::vector<const Script*>
            askSolvers (const std::vector<Script*>& scripts)
            {
                // to start one takes as long as many questions
                static const std::size_t ENOUGH = 100000;
                std::size_t size = 0;
                for (const Script* script : scripts)
                {
                    size += script->text.size ();
                }
                std::size_t limit = std::max (1u, std::thread::hardware_concurrency ());
                // more parts than processors, since these can differ in speed
                std::size_t share = std::max (ENOUGH, size / (limit * 3) + 1);
                std::vector<std::vector<Script*>> parts;
                std::size_t used = share;
                for (Script* script : scripts)
                {
                    if (used >= share)
                    {
                        parts.emplace_back ();
                        used = 0;
                    }
                    parts.back ().push_back (script);
                    used += script->text.size ();
                }
                std::vector<std::string> outputs (parts.size ());
                std::vector<std::string> mistakes (parts.size ());
                std::vector<char> isInTime (parts.size ());
                std::atomic<std::size_t> next = 0;
                auto work = [&] ()
                {
                    for (std::size_t i = next++; i < parts.size (); i = next++)
                    {
                        try
                        {
                            auto start = std::chrono::steady_clock::now ();
                            outputs[i] = runSolver (parts[i]);
                            isInTime[i] = std::chrono::steady_clock::now () - start <
                                          std::chrono::seconds (LONGEST_SECONDS);
                        }
                        catch (const std::exception& error)
                        {
                            mistakes[i] = error.what ();
                        }
                    }
                };
                std::vector<std::thread> threads;
                for (std::size_t i = 1; i < std::min (limit, parts.size ()); ++i)
                {
                    threads.emplace_back (work);
                }
                work ();
                for (std::thread& thread : threads)
                {
                    thread.join ();
                }
                std::vector<const Script*> result;
                for (std::size_t i = 0; i < parts.size (); ++i)
                {
                    if (!mistakes[i].empty ())
                    {
                        throw std::runtime_error (mistakes[i]);
                    }
                    readAnswers (outputs[i], parts[i]);
                    for (const Script* script : parts[i])
                    {
                        // what the solver knows is the same each time, but not when it gives up
                        // because of the time
                        if (isInTime[i] != 0 || !script->hasUnknown)
                        {
                            result.push_back (script);
                        }
                    }
                }
                return result;
            }

            static void
            writeScript (std::ostream& out, const Script& script)
            {
                // nothing is left of the class before it, which could change an answer
                out << "(reset)\n(set-option :timeout " << LONGEST_SECONDS * 1000
                    << ")\n(echo \"#\")\n"
                    << script.text;
            }

            std::string
            runSolver (const std::vector<Script*>& scripts) const
            {
                TemporaryFile questions;
                {
                    std::ofstream out (questions.path);
                    for (const Script* script : scripts)
                    {
                        writeScript (out, *script);
                    }
                    if (!out.flush ())
                    {
                        throw std::runtime_error ("cannot write a temporary file");
                    }
                }
                // it fails if any model is missing, so only what it writes tells whether it worked
                std::string output;
                readCommand (m_solver + " -smt2 " + quote (questions.path) + " 2>&1", output);
                return output;
            }

            /**
             * Reads what a solver writes. Whatever is not expected is a mistake, since a wrong
             * proof would take a check out of the program.
             */
            static void
            readAnswers (const std::string& output, const std::vector<Script*>& scripts)
            {
                std::istringstream lines (output);
                std::string line;
                std::string last;
                std::size_t script = 0;    // counts from 1
                std::size_t questions = 0; // of this script
                std::string result;        // of this question
                std::string example;
                std::string name;
                auto finishQuestion = [&] ()
                {
                    if (questions == 0)
                    {
                        return;
                    }
                    if (result.empty ())
                    {
                        throw std::runtime_error ("the solver did not answer all questions; its "
                                                  "last words were: " +
                                                  last);
                    }
                    Script& current = *scripts[script - 1];
                    current.answer += result == "unsat" ? "proved\n" : "unproved " + example + "\n";
                    current.hasUnknown = current.hasUnknown || result == "unknown";
                    result.clear ();
                    example.clear ();
                    name.clear ();
                };
                auto finishScript = [&] ()
                {
                    finishQuestion ();
                    if (script > 0 && questions != scripts[script - 1]->questionCount)
                    {
                        throw std::runtime_error ("the solver did not answer all questions; its "
                                                  "last words were: " +
                                                  last);
                    }
                    questions = 0;
                };
                for (; std::getline (lines, line); last = line)
                {
                    if (line == "#" && script < scripts.size ())
                    {
                        finishScript ();
                        ++script;
                    }
                    else if (line == "@" && script > 0)
                    {
                        finishQuestion ();
                        ++questions;
                    }
                    else if (questions == 0)
                    {
                        throw std::runtime_error ("the solver does not understand the program: " +
                                                  line);
                    }
                    else if (result.empty () &&
                             (line == "unsat" || line == "sat" || line == "unknown"))
                    {
                        result = line;
                    }
                    else if (!result.empty () && line.compare (0, 2, "= ") == 0)
                    {
                        name = line.substr (2);
                    }
                    else if (line.compare (0, 6, "(error") == 0)
                    {
                        // there is only a value if the goal can be wrong
                        if (name.empty () || result == "sat" ||
                            line.find ("model is not available") == std::string::npos)
                        {
                            throw std::runtime_error ("the solver reports a mistake: " + line);
                        }
                    }
                    else if (name.empty () || result == "unsat")
                    {
                        throw std::runtime_error ("the solver says something unexpected: " + line);
                    }
                    else if (result == "sat")
                    {
                        std::string value = line;
                        if (value.compare (0, 3, "(- ") == 0)
                        {
                            value = "-" + value.substr (3, value.size () - 4);
                        }
                        example += (example.empty () ? "" : ", ") + name + " = " + value;
                    }
                }
                finishScript ();
                if (script != scripts.size ())
                {
                    throw std::runtime_error ("the solver did not answer all questions; its last "
                                              "words were: " +
                                              last);
                }
            }

            ////////////////////////////////////////////////////////////////////
            // Results
            ////////////////////////////////////////////////////////////////////

            void
            markProved ()
            {
                std::set<std::string> needed = m_program.getNeededModules ();
                for (const auto* symbols : {&m_program.functions, &m_program.constants})
                {
                    for (const Symbol* symbol : *symbols)
                    {
                        const SyntaxTree* tree = symbol->node->tree;
                        if (symbol->isTest || tree->isTest () ||
                            needed.count (tree->getModule ()) == 0)
                        {
                            addTestNodes (symbol->node);
                        }
                    }
                }
                for (const auto& [node, questions] : m_checks)
                {
                    std::string example;
                    bool isProved = areProved (questions, example) && m_unclear.count (node) == 0;
                    const_cast<Node*> (node)->isProved = isProved;
                    if (isProved)
                    {
                        countProved (node);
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
                markRequired ();
                markInvariants ();
                markPromises ();
                std::sort (m_program.unproved.begin (), m_program.unproved.end (),
                           [] (const Diagnostic& a, const Diagnostic& b)
                           {
                               return std::tie (a.path, a.line, a.column, a.message) <
                                      std::tie (b.path, b.line, b.column, b.message);
                           });
            }

            /**
             * What is in tests, or in modules that only they use. It is no part of the program, and
             * the tests run, so what is not proved in it is not worth a word.
             */
            std::set<const Node*> m_testNodes;

            void
            addTestNodes (const Node* node)
            {
                m_testNodes.insert (node);
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    addTestNodes (child);
                }
            }

            void
            countProved (const Node* node)
            {
                m_program.provedCount += m_testNodes.count (node) == 0 ? 1 : 0;
            }

            /** Whether all of these are proved, and an example if one is not. */
            bool
            areProved (const std::vector<std::size_t>& questions, std::string& example) const
            {
                bool result = true;
                for (std::size_t question : questions)
                {
                    if (!m_answers[question].isProved)
                    {
                        result = false;
                        example = example.empty () ? m_answers[question].example : example;
                    }
                }
                return result;
            }

            /** Each call decides for itself, so one that is not proved costs the others nothing. */
            void
            markRequired ()
            {
                for (const auto& [required, questions] : m_required)
                {
                    const_cast<Node*> (required.first)->keepsRequired = true;
                }
                for (const auto& [required, questions] : m_required)
                {
                    std::string example;
                    if (areProved (questions, example) && m_unclearRequired.count (required) == 0)
                    {
                        countProved (required.first);
                        continue;
                    }
                    const_cast<Node*> (required.first)->keepsRequired = false;
                    m_unprovedRequired.insert (required);
                    addUnproved (required.first, example, describe (required));
                }
                for (const Required& required : m_unclearRequired)
                {
                    const_cast<Node*> (required.first)->keepsRequired = false;
                    m_unprovedRequired.insert (required);
                    if (m_required.count (required) == 0)
                    {
                        addUnproved (required.first, "", describe (required));
                    }
                }
            }

            /** The same for what a function promises if an exception leaves it. */
            void
            markPromises ()
            {
                for (const auto& promised : m_promised)
                {
                    const Symbol* function = promised.first;
                    std::map<const Node*, bool> isKept;
                    for (const Required& kept : promised.second)
                    {
                        std::string example;
                        auto questions = m_keptPromises.find (kept);
                        bool isProved = m_unclearPromises.count (kept) == 0 &&
                                        areProved (questions->second, example);
                        if (isProved)
                        {
                            countProved (kept.first);
                        }
                        else
                        {
                            m_unprovedPromises.insert (kept);
                            addUnproved (kept.first, example, describePromise (kept));
                        }
                        bool& all = isKept.try_emplace (kept.second, true).first->second;
                        all = all && isProved;
                    }
                    // one mark is for all that the function got from those that it replaces
                    auto isAsked = [&] (const auto& required)
                    {
                        return getCall (required) == function->node;
                    };
                    bool keepsReplaced =
                        function->node->keepsRequired ||
                        (std::none_of (m_required.begin (), m_required.end (), isAsked) &&
                         std::none_of (m_unclearRequired.begin (), m_unclearRequired.end (),
                                       isAsked));
                    for (const auto& [promise, isProved] : isKept)
                    {
                        if (isOwn (function, promise))
                        {
                            const_cast<Node*> (promise)->isProved = isProved;
                        }
                        else
                        {
                            keepsReplaced = keepsReplaced && isProved;
                            function->node->keepsRequired = keepsReplaced;
                        }
                    }
                }
            }

            static const Node*
            getCall (const Required& required)
            {
                return required.first;
            }

            static const Node*
            getCall (const std::pair<const Required, std::vector<std::size_t>>& required)
            {
                return required.first.first;
            }

            std::string
            describePromise (const Required& kept) const
            {
                return "not proved: " + m_program.getSourceLine (kept.second) + ", if this throws";
            }

            /** The same for the places where an object has to keep its invariants. */
            void
            markInvariants ()
            {
                for (const auto& [kept, questions] : m_keptInvariants)
                {
                    const_cast<Node*> (kept.first)->keepsInvariant = true;
                }
                for (const auto& [kept, questions] : m_keptInvariants)
                {
                    std::string example;
                    if (areProved (questions, example) && m_unclearInvariants.count (kept) == 0)
                    {
                        countProved (kept.first);
                        continue;
                    }
                    m_unprovedInvariants.insert (kept);
                    addUnproved (kept.first, example, describeInvariant (kept));
                }
                for (const Required& kept : m_unclearInvariants)
                {
                    m_unprovedInvariants.insert (kept);
                    if (m_keptInvariants.count (kept) == 0)
                    {
                        addUnproved (kept.first, "", describeInvariant (kept));
                    }
                }
                for (const Required& kept : m_unprovedInvariants)
                {
                    const_cast<Node*> (kept.first)->keepsInvariant = false;
                }
                for (const Symbol* function : m_program.functions)
                {
                    bool isKept = true;
                    for (const Node* place : m_thrown[function])
                    {
                        // one that was never asked about cannot be reached
                        auto unproved =
                            m_unprovedInvariants.lower_bound (Required (place, nullptr));
                        isKept = isKept && (unproved == m_unprovedInvariants.end () ||
                                            unproved->first != place);
                    }
                    function->node->keepsInvariantIfThrown = isKept;
                }
            }

            std::string
            describeInvariant (const Required& kept) const
            {
                const Node* place = kept.first;
                std::string when = place->kind == NodeKind::Function
                                       ? "at the end of '" + place->symbol->name + "'"
                                   : place->kind == NodeKind::Call ? "for this new object"
                                   : place->isWholeObject ? "here, where others get the object"
                                                          : "if this throws";
                return "not proved: " + m_program.getSourceLine (kept.second) + ", " + when;
            }

            std::string
            describe (const Required& required) const
            {
                return "not proved: '" + required.first->symbol->name + "' " +
                       m_program.getSourceLine (required.second);
            }

            void
            addUnproved (const Node* node, const std::string& example)
            {
                addUnproved (node, example, describe (node));
            }

            void
            addUnproved (const Node* node, const std::string& example, std::string message)
            {
                if (m_testNodes.count (node) != 0)
                {
                    return;
                }
                if (!example.empty ())
                {
                    message += "\n    it could fail with " + example;
                }
                m_program.unproved.push_back (diagnoseInside (node, message));
            }

            /** The elements of one array that a call changes, two by two. They have to differ. */
            static std::vector<std::pair<const Node*, const Node*>>
            findElementPairs (const Node* node)
            {
                std::vector<const Node*> elements;
                std::vector<std::pair<const Node*, const Node*>> pairs;
                const Node* child = node->firstChild->next;
                for (const Symbol* parameter : node->symbol->parameters)
                {
                    const Node* place = valueOf (child);
                    if (parameter->isMutable && place->kind == NodeKind::Index &&
                        getRoot (place) != nullptr)
                    {
                        for (const Node* other : elements)
                        {
                            if (getRoot (other)->symbol == getRoot (place)->symbol &&
                                getOverlap (other, place) == Overlap::SameIndex)
                            {
                                pairs.emplace_back (other, place);
                            }
                        }
                        elements.push_back (place);
                    }
                    child = child->next;
                }
                return pairs;
            }

            static bool
            changesSeveralElements (const Node* node)
            {
                return node->symbol != nullptr && node->symbol->kind == SymbolKind::Function &&
                       (!findElementPairs (node).empty () || !findLinkPairs (node).empty ());
            }

            static bool
            canFail (std::string_view op)
            {
                return op != "&" && op != "|" && op != "^";
            }

            /** Whether there is a condition for a change of an array. */
            static bool
            canFailToChange (const Node* call)
            {
                const std::string& name = call->symbol->name;
                bool isAppend = name == "append" || name == "appendAll";
                return (!isAppend || getChangedArray (call)->type->isCapped) && name != "clear" &&
                       name != "fill" && name != "reverse" && name != "shrinkToFit";
            }

            /** Whether a copy can fail since its links belong to another context. */
            static bool
            copiesLinks (const Node* node)
            {
                return isBuiltin (node, "copy") && !node->isCounting &&
                       holdsLinks (valueOf (node->lastChild)->type);
            }

            static bool
            isCheck (const Node* node)
            {
                switch (node->kind)
                {
                    case NodeKind::Ensures:
                    case NodeKind::Invariant:
                    case NodeKind::Index:
                        return true;
                    case NodeKind::Assign:
                        return node->lexeme.text != "=" &&
                               node->firstChild->type->is (TypeKind::Int) &&
                               canFail (getOperator (node));
                    case NodeKind::Binary:
                        return node->type->is (TypeKind::Int) && canFail (node->lexeme.text);
                    case NodeKind::Unary:
                        return node->type->is (TypeKind::Int) && node->lexeme.text != "~" &&
                               node->firstChild->kind != NodeKind::Number;
                    case NodeKind::Call:
                        return changesSeveralElements (node) || isBuiltin (node, "array") ||
                               isBuiltin (node, "check") || isBuiltin (node, "characterAt") ||
                               isSliceCall (node) || copiesLinks (node) ||
                               (getChangedArray (node) != nullptr && canFailToChange (node)) ||
                               (isBuiltin (node, "convert") && (node->type->is (TypeKind::Int) ||
                                                                node->type->is (TypeKind::Char)));
                    default:
                        return false;
                }
            }

            static std::string
            describe (const Node* node)
            {
                switch (node->kind)
                {
                    case NodeKind::Ensures:
                        return "not proved: this 'ensures' holds";
                    case NodeKind::Invariant:
                        return "not proved: this 'invariant' holds";
                    case NodeKind::Index:
                        return "not proved: there is such an element";
                    case NodeKind::Call:
                        if (isBuiltin (node, "check"))
                        {
                            return "not proved: this 'check' holds";
                        }
                        if (isSliceCall (node))
                        {
                            return "not proved: there are such elements";
                        }
                        if (copiesLinks (node))
                        {
                            return "not proved: the links belong to the context of the copy";
                        }
                        if (isBuiltin (node, "setMaxLength"))
                        {
                            return "not proved: the array is not longer than that";
                        }
                        if (getChangedArray (node) != nullptr &&
                            getChangedArray (node)->type->isCapped &&
                            (isBuiltin (node, "append") || isBuiltin (node, "appendAll") ||
                             isBuiltin (node, "insert") || isBuiltin (node, "resize")))
                        {
                            // two checks for one place
                            return isBuiltin (node, "insert")
                                       ? "not proved: there is such an index, and room for this"
                                   : isBuiltin (node, "resize")
                                       ? "not proved: the length is not negative, and there is "
                                         "room for it"
                                       : "not proved: the array has room for this";
                        }
                        if (isBuiltin (node, "array") || isBuiltin (node, "resize") ||
                            isBuiltin (node, "reserve"))
                        {
                            return "not proved: the length is not negative";
                        }
                        if (getChangedArray (node) != nullptr)
                        {
                            return isBuiltin (node, "removeLast")
                                       ? "not proved: the array is not empty"
                                       : "not proved: '" + node->symbol->name +
                                             "' stays inside of the array";
                        }
                        if (isBuiltin (node, "characterAt"))
                        {
                            return "not proved: there is such a character";
                        }
                        if (isBuiltin (node, "convert"))
                        {
                            return node->type->is (TypeKind::Char)
                                       ? "not proved: there is a character with this number"
                                       : "not proved: the number fits into " + node->type->name;
                        }
                        return node->symbol->kind == SymbolKind::Function &&
                                       !findLinkPairs (node).empty ()
                                   ? "not proved: these links do not lead to the same object"
                                   : "not proved: these are different elements";
                    default:
                    {
                        std::string op (node->kind == NodeKind::Assign ? getOperator (node)
                                                                       : node->lexeme.text);
                        if (op == "%" || op == "/")
                        {
                            return "not proved: '" + op + "' does not divide by zero" +
                                   (op == "/" ? " or overflow" : "");
                        }
                        if (op.compare (0, 2, "<<") == 0 || op.compare (0, 2, ">>") == 0)
                        {
                            return "not proved: '" + op + "' shifts by less than the " +
                                   std::to_string (
                                       (node->kind == NodeKind::Assign ? node->firstChild : node)
                                           ->type->bits) +
                                   " bits of the number";
                        }
                        return "not proved: the result of '" + op + "' fits into " +
                               (node->kind == NodeKind::Assign ? node->firstChild : node)
                                   ->type->name;
                    }
                }
            }

            ////////////////////////////////////////////////////////////////////
            // never errors
            ////////////////////////////////////////////////////////////////////

            /** The kind of error that the check of a node makes. */
            static unsigned
            getKind (const Node* node)
            {
                switch (node->kind)
                {
                    case NodeKind::Assign:
                    case NodeKind::Binary:
                    case NodeKind::Unary:
                        return ARITHMETIC_ERROR;
                    case NodeKind::Index:
                        return INDEX_ERROR;
                    case NodeKind::Call:
                        return changesSeveralElements (node) || copiesLinks (node) ? CONTRACT_ERROR
                               : isBuiltin (node, "check")       ? getErrorKind (node)
                               : isBuiltin (node, "convert")     ? ARITHMETIC_ERROR
                               : isBuiltin (node, "characterAt") ? INDEX_ERROR | CONTRACT_ERROR
                                                                 : INDEX_ERROR;
                    default:
                        return CONTRACT_ERROR;
                }
            }

            /** The first check of these kinds in what a function does, or nothing. */
            static std::string
            getError (const Symbol* called, unsigned kinds)
            {
                if (kinds == PROVABLE_ERRORS)
                {
                    return called->facts.error;
                }
                for (const auto& [kind, error] : called->facts.errorsByKind)
                {
                    if ((kind & kinds) != 0 && !error.empty ())
                    {
                        return error;
                    }
                }
                return "";
            }

            /** The errors of a called function, without those of its arguments. */
            std::string
            findErrorInCalled (const Node* node, unsigned kinds)
            {
                if ((kinds & BROKEN_OBJECT_ERROR) != 0)
                {
                    if (const Symbol* broken = m_broken.findNeeded (node, m_sources))
                    {
                        return m_program.getPlace (node) + ", " + m_broken.describe (broken);
                    }
                }
                const Symbol* called = getCalled (node);
                if (called != nullptr && node->kind == NodeKind::Call && !node->keepsRequired)
                {
                    for (const Node* contract : getContracts (called))
                    {
                        // one that was never asked about cannot be reached
                        Required required (node, contract);
                        if ((getErrorKind (contract) & kinds) != 0 &&
                            m_unprovedRequired.count (required) != 0)
                        {
                            return m_program.getPlace (node) + ", " + describe (required);
                        }
                    }
                }
                const std::string error = called == nullptr ? "" : getError (called, kinds);
                if (!error.empty () && !(m_skipsUnknown && error == UNKNOWN))
                {
                    return error;
                }
                return "";
            }

            /**
             * The first error with which some code can end while it stops: of a 'finally' or a
             * 'release ()' around a place where it waits, or of a task that it has started. Nothing
             * that the stop passes by catches it. It also looks into each 'finally', where no stop
             * from outside can start, since a 'tasks' block in there can have one of its own. That
             * counts some errors that cannot happen.
             */
            std::string
            findErrorInStop (const Node* node, unsigned kinds)
            {
                if (isParallel (node))
                {
                    // the rounds go on, and an error in one takes the place of the stop
                    std::string found = findError (node->lastChild, kinds);
                    if (!found.empty ())
                    {
                        return found;
                    }
                }
                if (isTasks (node))
                {
                    for (const Node* start : findStarts (node))
                    {
                        std::string found = findErrorInCalled (start->firstChild, kinds);
                        if (!found.empty ())
                        {
                            return found;
                        }
                    }
                }
                else if (node->kind == NodeKind::Try && node->lastChild->kind == NodeKind::Finally)
                {
                    bool waits = startsWithJoin (node->lastChild);
                    for (const Node* part = node->firstChild; part != node->lastChild;
                         part = part->next)
                    {
                        waits = waits || canWait (part);
                    }
                    std::string found =
                        waits ? findErrorInFinally (node, node->lastChild, kinds) : "";
                    if (!found.empty ())
                    {
                        return found;
                    }
                }
                const Symbol* called = node->isStarted ? nullptr : getCalled (node);
                if (called != nullptr)
                {
                    for (const auto& [kind, error] : called->facts.errorsInStop)
                    {
                        // those of 'never errors' come last, and are the same
                        if (kind != PROVABLE_ERRORS && (kind & kinds) != 0 && !error.empty () &&
                            !(m_skipsUnknown && error == UNKNOWN))
                        {
                            return error;
                        }
                    }
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    std::string found = findErrorInStop (child, kinds);
                    if (!found.empty ())
                    {
                        return found;
                    }
                }
                return "";
            }

            /** The error of a check that is not proved. */
            std::string
            findOwnError (const Node* node, unsigned kinds)
            {
                return isCheck (node) && (getKind (node) & kinds) != 0 && !node->isProved &&
                               m_checks.count (node) + m_unclear.count (node) > 0
                           ? m_program.getPlace (node) + ", " + describe (node)
                           : "";
            }

            /**
             * The first check in a piece of code, or in what it calls, that is not proved. Only the
             * ones that make an error of these kinds count.
             */
            std::string
            findError (const Node* node, unsigned kinds)
            {
                if (node->kind == NodeKind::Start)
                {
                    // here the arguments can fail, and that they are apart; for the rest, see below
                    const Node* argument = node->firstChild->firstChild->next;
                    for (; argument != nullptr; argument = argument->next)
                    {
                        std::string found = findError (argument, kinds);
                        if (!found.empty ())
                        {
                            return found;
                        }
                    }
                    return findOwnError (node->firstChild, kinds);
                }
                std::string own = findOwnError (node, kinds);
                if (!own.empty ())
                {
                    return own;
                }
                if (node->kind == NodeKind::Locked && (kinds & BROKEN_OBJECT_ERROR) != 0 &&
                    !isPublishedType (node->firstChild->type)) // it throws the broken one away
                {
                    return m_program.getPlace (node) +
                           ", an earlier error can have left what this locks in the middle of a "
                           "change";
                }
                const bool hasContracts = (kinds & CONTRACT_ERROR) != 0;
                const std::vector<const Node*> locks = getLocks (node);
                std::set<const Type*> types; // only objects of the same type can be the same one
                for (const Node* locked : locks)
                {
                    types.insert (locked->symbol->type);
                }
                if (hasContracts && types.size () < locks.size ())
                {
                    return m_program.getPlace (node) + ", two of these can be the same object";
                }
                auto unproved = m_unprovedInvariants.lower_bound (Required (node, nullptr));
                if (hasContracts && unproved != m_unprovedInvariants.end () &&
                    unproved->first == node)
                {
                    return m_program.getPlace (node) + ", " + describeInvariant (*unproved);
                }
                std::string inCalled = findErrorInCalled (node, kinds);
                if (!inCalled.empty ())
                {
                    return inCalled;
                }
                if (node->kind == NodeKind::Name && node->symbol != nullptr &&
                    node->symbol->kind == SymbolKind::Constant && node->symbol->number.empty ())
                {
                    std::string found = findError (node->symbol->node, kinds);
                    if (!found.empty ())
                    {
                        return found;
                    }
                }
                // the error of a task comes out where it is waited for
                std::vector<const Node*> starts;
                if (node->kind == NodeKind::Get)
                {
                    starts.push_back (node->symbol->node->lastChild);
                }
                else if (isTasks (node))
                {
                    starts = findStarts (node);
                }
                for (const Node* start : starts)
                {
                    std::string found = findErrorInCalled (start->firstChild, kinds);
                    if (!found.empty ())
                    {
                        return found;
                    }
                }
                const Node* first = node->firstChild;
                if (keepsErrors (node))
                {
                    // some errors of the block stay in it
                    unsigned rest = kinds;
                    for (const Node* part = first->next; part != nullptr; part = part->next)
                    {
                        rest &=
                            catchesErrors (part) ? ~getErrorKinds (part->firstChild->symbol) : ~0u;
                    }
                    std::string found = rest == 0 ? "" : findError (first, rest);
                    if (found.empty ())
                    {
                        static const std::string REASON =
                            "; no 'catch' gets this while the task is stopped";
                        found = findErrorInStop (first, kinds);
                        bool isKnown = found.empty () || found == UNKNOWN ||
                                       found.find (REASON) != std::string::npos;
                        found += isKnown ? "" : REASON;
                    }
                    if (!found.empty ())
                    {
                        return found;
                    }
                    first = first->next;
                }
                for (const Node* child = first; child != nullptr; child = child->next)
                {
                    std::string found =
                        child->kind == NodeKind::Finally && (kinds & BROKEN_OBJECT_ERROR) != 0
                            ? findErrorInFinally (node, child, kinds)
                            : findError (child, kinds);
                    if (!found.empty ())
                    {
                        return found;
                    }
                }
                return "";
            }

            /** The same for a 'finally', which can meet what an error before it has broken. */
            std::string
            findErrorInFinally (const Node* statement, const Node* last, unsigned kinds)
            {
                BrokenObjects::Classes sources = m_sources;
                if (!m_broken.isEmpty () && canHaveErrorBefore (statement, last))
                {
                    for (const Node* part = statement->firstChild; part != last; part = part->next)
                    {
                        m_broken.addChanged (part, m_sources);
                    }
                }
                std::string found = findError (last, kinds);
                m_sources = sources;
                return found;
            }

            /** Whether an error can start a 'finally'. Memory that is used up does not count. */
            bool
            canHaveErrorBefore (const Node* statement, const Node* last)
            {
                auto known = m_errorsBefore.find (statement);
                if (known != m_errorsBefore.end ())
                {
                    return known->second; // blocks in each other would ask for it again and again
                }
                bool skipsUnknown = std::exchange (m_skipsUnknown, false);
                bool hasError = false;
                for (const Node* part = statement->firstChild; part != last && !hasError;
                     part = part->next)
                {
                    hasError = canWait (part) || !findError (part, ALL_ERRORS).empty ();
                }
                m_skipsUnknown = skipsUnknown;
                m_errorsBefore[statement] = hasError;
                return hasError;
            }

            /** The same for a function, which also has to keep what the ones it replaces ensure. */
            std::string
            findError (const Symbol* function, unsigned kinds)
            {
                const bool hasContracts = (kinds & CONTRACT_ERROR) != 0;
                const bool hasBroken = (kinds & BROKEN_OBJECT_ERROR) != 0;
                m_errorsBefore.clear ();
                m_sources = hasBroken ? m_broken.findSources (function) : BrokenObjects::Classes ();
                std::string found = findError (function->node, kinds);
                const Symbol* broken = found.empty () && hasBroken
                                           ? m_broken.findNeededAtEnd (function, m_sources)
                                           : nullptr;
                if (broken != nullptr)
                {
                    return m_program.getPlace (function->node) + ", " + m_broken.describe (broken);
                }
                // a 'catch' for errors does not keep an exception, and what is checked when that
                // leaves the function comes after it
                auto thrown = m_thrown.find (function);
                if (found.empty () && hasContracts && thrown != m_thrown.end ())
                {
                    for (const Node* place : thrown->second)
                    {
                        auto unproved =
                            m_unprovedInvariants.lower_bound (Required (place, nullptr));
                        if (unproved != m_unprovedInvariants.end () && unproved->first == place)
                        {
                            return m_program.getPlace (place) + ", " +
                                   describeInvariant (*unproved);
                        }
                    }
                }
                auto promised = m_promised.find (function);
                if (found.empty () && hasContracts && promised != m_promised.end ())
                {
                    for (const Required& kept : promised->second)
                    {
                        if (m_unprovedPromises.count (kept) != 0)
                        {
                            return m_program.getPlace (kept.first) + ", " + describePromise (kept);
                        }
                    }
                }
                for (const Node* contract : getContracts (function))
                {
                    if (!found.empty ())
                    {
                        return found;
                    }
                    if (isOwn (function, contract))
                    {
                        continue;
                    }
                    Required required (function->node, contract);
                    if (hasContracts && m_unprovedRequired.count (required) != 0)
                    {
                        return m_program.getPlace (function->node) + ", " + describe (required);
                    }
                    found = findError (contract, kinds);
                }
                return found;
            }

            std::string
            findError (const Symbol* function, unsigned kinds, bool isInStop)
            {
                if (!isInStop)
                {
                    return findError (function, kinds);
                }
                m_errorsBefore.clear ();
                m_sources = (kinds & BROKEN_OBJECT_ERROR) != 0 ? m_broken.findSources (function)
                                                               : BrokenObjects::Classes ();
                return findErrorInStop (function->node, kinds);
            }

            /** Whether others can replace a function with one that stops with an error. */
            static bool
            canHaveErrorLater (const Symbol* function)
            {
                if (!function->isVirtual)
                {
                    return false;
                }
                for (const Node* node : getContracts (function))
                {
                    if (node->kind == NodeKind::Never && node->lexeme.text == "errors")
                    {
                        return false;
                    }
                }
                return true;
            }

            BrokenObjects m_broken;
            BrokenObjects::Classes m_sources; // of broken objects, where 'findError' is now
            std::map<const Node*, bool> m_errorsBefore; // the 'finally' of each statement
            const std::string UNKNOWN = "?"; // an error that is not described yet
            bool m_skipsUnknown = false;

            /** Finds the first error of each function, in the order of its code. */
            void
            findErrors ()
            {
                // a 'catch' can be for some kinds, so those that are left have to be known first
                for (unsigned kind : {CHECK_ERROR, CONTRACT_ERROR, INDEX_ERROR, ARITHMETIC_ERROR,
                                      BROKEN_OBJECT_ERROR, PROVABLE_ERRORS})
                {
                    findErrors (kind);
                }
                m_broken.finish ();
                m_sources.clear ();
                m_errorsBefore.clear ();
            }

            /** Where the first error of a function is kept, or the first while it stops. */
            static std::string&
            errorOf (Symbol* function, unsigned kinds, bool isInStop)
            {
                if (isInStop)
                {
                    return function->facts.errorsInStop[kinds];
                }
                return kinds == PROVABLE_ERRORS ? function->facts.error
                                                : function->facts.errorsByKind[kinds];
            }

            void
            findErrors (unsigned kinds)
            {
                for (Symbol* function : m_program.functions)
                {
                    if (canHaveErrorLater (function))
                    {
                        const std::string error = "'" + function->name +
                                                  "' can be replaced, and does not say "
                                                  "'never errors'";
                        errorOf (function, kinds, false) = error;
                        errorOf (function, kinds, true) = error;
                    }
                }
                // functions can call each other in circles, so go on until nothing is new
                bool isNew = true;
                while (isNew)
                {
                    // which objects can be broken depends on the errors, and the errors on that
                    isNew = kinds == BROKEN_OBJECT_ERROR && m_broken.update ();
                    for (Symbol* function : m_program.functions)
                    {
                        for (bool isInStop : {false, true})
                        {
                            if (errorOf (function, kinds, isInStop).empty () &&
                                !findError (function, kinds, isInStop).empty ())
                            {
                                errorOf (function, kinds, isInStop) = UNKNOWN;
                                isNew = true;
                            }
                        }
                    }
                }
                // in a circle none is described first, so there a call of the others does not count
                while (describeErrors (kinds, false) || describeErrors (kinds, true))
                {
                }
            }

            /** Returns whether it could describe one. */
            bool
            describeErrors (unsigned kinds, bool skipsUnknown)
            {
                for (Symbol* function : m_program.functions)
                {
                    for (bool isInStop : {false, true})
                    {
                        if (errorOf (function, kinds, isInStop) != UNKNOWN)
                        {
                            continue;
                        }
                        m_skipsUnknown = skipsUnknown;
                        std::string error = findError (function, kinds, isInStop);
                        m_skipsUnknown = false;
                        if (!error.empty () && error != UNKNOWN)
                        {
                            errorOf (function, kinds, isInStop) = error;
                            return true;
                        }
                    }
                }
                return false;
            }

            void
            checkNeverErrors ()
            {
                for (const Symbol* function : m_program.functions)
                {
                    if (function->owner->isInterface)
                    {
                        continue;
                    }
                    for (const Node* node : getContracts (function))
                    {
                        // a contract goes away only if nobody can notice that it is not evaluated
                        if (node->kind == NodeKind::Invariant)
                        {
                            keepIfNoticed (node, true, true); // each place proves it for itself
                        }
                        if ((node->kind == NodeKind::Requires || node->kind == NodeKind::Ensures ||
                             node->kind == NodeKind::EnsuresThrown))
                        {
                            // those that replace a function prove what it ensures for themselves
                            keepIfNoticed (node, checksWhole (function), function->isVirtual);
                        }
                        if (node->kind != NodeKind::Never || node->lexeme.text != "errors")
                        {
                            continue;
                        }
                        if (!function->facts.error.empty ())
                        {
                            m_program.diagnostics.push_back (diagnose (
                                isOwn (function, node) ? node : function->node,
                                "'" + function->name +
                                    "' could stop with an error: " + function->facts.error));
                        }
                    }
                    keepNoticedInvariants (function->node, checksWhole (function));
                }
            }

            void
            keepNoticedInvariants (const Node* node, bool isOwnWhole)
            {
                if (node->kind == NodeKind::Invariant)
                {
                    keepIfNoticed (node, isOwnWhole);
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    keepNoticedInvariants (child, isOwnWhole);
                }
            }

            // What a function ensures is only true if it returns, so a condition that calls one
            // which could run forever has to run before that is used. An object that an earlier
            // error has broken is an error too, and the prover does not know about it.
            void
            keepIfNoticed (const Node* node, bool isOwnWhole, bool isForOthers = false)
            {
                // what is required is proved for each call, and not here
                bool isProved = node->isProved || isForOthers || node->kind == NodeKind::Requires;
                if (isProved &&
                    (!findError (node->firstChild, PROVABLE_ERRORS).empty () ||
                     findAllocation (node->firstChild) != nullptr || mayNotEnd (node->firstChild) ||
                     needsWhole (node->firstChild, isOwnWhole)))
                {
                    const_cast<Node*> (node)->mustRun = true;
                }
            }
        };
    }

    std::map<std::string, std::string>
    prove (Program& program, const std::string& solver, const std::string& version,
           KeptProofs* kept)
    {
        return Prover (program, solver, version, kept).prove ();
    }
}
