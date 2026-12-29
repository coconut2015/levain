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

namespace levain
{
    namespace
    {
        bool
        isFunctionCall (const Node* node)
        {
            return node->kind == NodeKind::Call && node->symbol != nullptr &&
                   node->symbol->kind == SymbolKind::Function;
        }

        bool
        isBuiltinCall (const Node* node, std::string_view name)
        {
            return node->kind == NodeKind::Call && node->symbol != nullptr &&
                   node->symbol->kind == SymbolKind::Builtin && node->symbol->name == name;
        }

        const Node*
        valueOf (const Node* argument)
        {
            return argument->kind == NodeKind::Argument ? argument->firstChild : argument;
        }

        const Node*
        getBody (const Symbol* function)
        {
            return function->node->lastChild;
        }

        ////////////////////////////////////////////////////////////////////////
        // Changes
        ////////////////////////////////////////////////////////////////////////

        void
        merge (Changes& changes, const Changes& more)
        {
            for (const auto& [symbol, change] : more)
            {
                changes[symbol].add (change);
            }
        }

        /** Adds that a place, such as this.accounts[i].balance, gets a new value. */
        void
        addPlace (const Node* place, bool isResized, Changes& changes)
        {
            Change change;
            change.isResized = isResized;
            const Node* part = nullptr; // the outermost part, such as this.accounts
            while (place->kind != NodeKind::Name)
            {
                part = place;
                place = place->firstChild;
            }
            const Type* type = place->symbol->type;
            if (part != nullptr && part->kind == NodeKind::Member && type->is (TypeKind::Class))
            {
                change.fields.insert (type->symbol->findField (part->lexeme.text));
            }
            else
            {
                change.isWhole = true;
            }
            changes[place->symbol].add (change);
        }

        /** Adds what a call does to its arguments, going by what the function does to its own. */
        void
        addArguments (const Node* call, const Changes& inside, Changes& changes)
        {
            const Node* argument = call->firstChild->next;
            for (const Symbol* parameter : call->symbol->parameters)
            {
                auto found = inside.find (parameter);
                if (found != inside.end ())
                {
                    const Node* place = valueOf (argument);
                    if (place->kind == NodeKind::Name)
                    {
                        changes[place->symbol].add (found->second);
                    }
                    else
                    {
                        addPlace (place, false, changes);
                    }
                }
                argument = argument->next;
            }
        }

        /** Adds what one node changes itself, without its children. */
        void
        addOwnChanges (const Node* node, Changes& changes)
        {
            if (node->kind == NodeKind::Assign)
            {
                addPlace (node->firstChild, node->firstChild->kind == NodeKind::Name, changes);
            }
            else if (isBuiltinCall (node, "append"))
            {
                addPlace (node->firstChild->next, true, changes);
            }
            else if (isFunctionCall (node))
            {
                addArguments (node, node->symbol->facts.changes, changes);
            }
        }

        /** Goes through code in its order, and keeps what is changed whenever an error leaves it. */
        class ErrorFinder
        {
        public:
            Changes atError;
            bool canFail = false;

            void
            visit (const Node* node)
            {
                if (node->kind == NodeKind::For || node->kind == NodeKind::Count ||
                    node->kind == NodeKind::While)
                {
                    // an error can come in a later round
                    collectChanges (node, m_changes);
                }
                if (node->kind == NodeKind::Try && node->lastChild->kind == NodeKind::Finally)
                {
                    visitWithFinally (node);
                    return;
                }
                visitChildren (node);
                if (node->kind == NodeKind::Fail)
                {
                    addError ();
                }
                if (isFunctionCall (node) && !node->symbol->errors.empty ())
                {
                    addError ();
                    addArguments (node, node->symbol->facts.changesBeforeError, atError);
                }
                addOwnChanges (node, m_changes);
            }

        private:
            Changes m_changes; // so far

            void
            visitChildren (const Node* node)
            {
                // the value comes before the place that it is assigned to, which cannot fail
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    visit (child);
                }
            }

            void
            addError ()
            {
                canFail = true;
                merge (atError, m_changes);
            }

            // the 'finally' block runs after an error too, and before anybody can see it
            void
            visitWithFinally (const Node* node)
            {
                bool couldFail = canFail;
                canFail = false;
                visitChildren (node);
                if (canFail)
                {
                    collectChanges (node->lastChild, atError);
                }
                canFail = canFail || couldFail;
            }
        };

        ////////////////////////////////////////////////////////////////////////
        // What a result refers to
        ////////////////////////////////////////////////////////////////////////

        typedef std::set<const Symbol*> Symbols;

        /** Finds the parameters whose memory the result of a function can point into. */
        class ResultFinder
        {
        public:
            Symbols
            find (const Symbol* function)
            {
                if (!holdsPointers (function->type))
                {
                    return {};
                }
                for (const Symbol* parameter : function->parameters)
                {
                    m_origins[parameter] = {parameter};
                }
                // a variable can get its value from one that is set further down
                do
                {
                    m_isNew = false;
                    visit (getBody (function));
                }
                while (m_isNew);
                return m_result;
            }

        private:
            std::map<const Symbol*, Symbols> m_origins;
            Symbols m_result;
            bool m_isNew = false;

            void
            add (Symbols& symbols, const Symbols& more)
            {
                std::size_t size = symbols.size ();
                symbols.insert (more.begin (), more.end ());
                m_isNew = m_isNew || symbols.size () != size;
            }

            void
            visit (const Node* node)
            {
                switch (node->kind)
                {
                    case NodeKind::Let:
                        add (m_origins[node->symbol], originsOf (node->lastChild));
                        break;
                    case NodeKind::Assign:
                        add (m_origins[getRoot (node->firstChild)], originsOf (node->lastChild));
                        break;
                    case NodeKind::For:
                        add (m_origins[node->symbol], originsOf (node->firstChild->next));
                        break;
                    case NodeKind::Return:
                        if (node->firstChild != nullptr)
                        {
                            add (m_result, originsOf (node->firstChild));
                        }
                        break;
                    default:
                        if (isBuiltinCall (node, "append"))
                        {
                            const Node* values = node->firstChild->next;
                            add (m_origins[getRoot (values)], originsOf (values->next));
                        }
                        break;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    visit (child);
                }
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

            Symbols
            originsOf (const Node* node)
            {
                node = valueOf (node);
                if (node->type == nullptr || !holdsPointers (node->type))
                {
                    return {};
                }
                switch (node->kind)
                {
                    case NodeKind::Name:
                        return m_origins[node->symbol];
                    case NodeKind::Member:
                    case NodeKind::Index:
                    case NodeKind::TryCall:
                        return originsOf (node->firstChild);
                    case NodeKind::Array:
                        return originsOfAll (node->firstChild);
                    case NodeKind::Call:
                        return originsOfCall (node);
                    default:
                        return {}; // a literal
                }
            }

            Symbols
            originsOfAll (const Node* first)
            {
                Symbols all;
                for (const Node* node = first; node != nullptr; node = node->next)
                {
                    Symbols more = originsOf (node);
                    all.insert (more.begin (), more.end ());
                }
                return all;
            }

            Symbols
            originsOfCall (const Node* node)
            {
                const Node* argument = node->firstChild->next;
                if (node->symbol->kind == SymbolKind::Class || isBuiltinCall (node, "array") ||
                    isBuiltinCall (node, "visited"))
                {
                    return originsOfAll (argument);
                }
                Symbols all;
                if (isFunctionCall (node))
                {
                    for (const Symbol* parameter : node->symbol->parameters)
                    {
                        if (node->symbol->facts.resultOrigins.count (parameter) != 0)
                        {
                            Symbols more = originsOf (argument);
                            all.insert (more.begin (), more.end ());
                        }
                        argument = argument->next;
                    }
                }
                return all; // the other built-in functions make something new
            }
        };

        ////////////////////////////////////////////////////////////////////////
        // Loops
        ////////////////////////////////////////////////////////////////////////

        /** Whether an expression has the same value in each round of a loop. */
        bool
        isFixed (const Node* node, const Changes& changes)
        {
            switch (node->kind)
            {
                case NodeKind::Number:
                    return true;
                case NodeKind::Name:
                    return changes.count (node->symbol) == 0;
                case NodeKind::Member:
                {
                    const Node* object = node->firstChild;
                    auto found = object->kind == NodeKind::Name ? changes.find (object->symbol)
                                                                : changes.end ();
                    if (found == changes.end ())
                    {
                        return isFixed (object, changes);
                    }
                    if (object->type->is (TypeKind::Slice))
                    {
                        // the length stays the same when only elements change
                        return !found->second.isResized;
                    }
                    return object->type->is (TypeKind::Class) && !found->second.isWhole &&
                           found->second.fields.count (
                               object->type->symbol->findField (node->lexeme.text)) == 0;
                }
                case NodeKind::Unary:
                case NodeKind::Binary:
                    for (const Node* child = node->firstChild; child != nullptr;
                         child = child->next)
                    {
                        if (!isFixed (child, changes))
                        {
                            return false;
                        }
                    }
                    return true;
                default:
                    return false; // such as a call, which could look at something else
            }
        }

        const Node*
        findEnd (const Node* condition, const Symbol* variable, char op, const Changes& changes)
        {
            if (condition->kind == NodeKind::Binary && condition->lexeme.text == "and")
            {
                const Node* found = findEnd (condition->firstChild, variable, op, changes);
                return found != nullptr ? found
                                        : findEnd (condition->lastChild, variable, op, changes);
            }
            bool isEnd = condition->kind == NodeKind::Compare && condition->lexeme.text[0] == op &&
                         condition->firstChild->kind == NodeKind::Name &&
                         condition->firstChild->symbol == variable &&
                         isFixed (condition->lastChild, changes);
            return isEnd ? condition : nullptr;
        }
    }

    bool
    Change::add (const Change& other)
    {
        bool isNew = (other.isWhole && !isWhole) || (other.isResized && !isResized);
        isWhole = isWhole || other.isWhole;
        isResized = isResized || other.isResized;
        for (const Symbol* field : other.fields)
        {
            isNew = fields.insert (field).second || isNew;
        }
        return isNew;
    }

    void
    collectChanges (const Node* code, Changes& changes)
    {
        addOwnChanges (code, changes);
        for (const Node* child = code->firstChild; child != nullptr; child = child->next)
        {
            collectChanges (child, changes);
        }
    }

    Changes
    findChangesBeforeError (const Node* code)
    {
        ErrorFinder finder;
        finder.visit (code);
        return finder.atError;
    }

    const Node*
    findEnd (const Node* loop)
    {
        const Node* start = loop->firstChild->next;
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
        Changes changes;
        collectChanges (loop->lastChild, changes);
        if (changes.count (start->symbol) != 0)
        {
            return nullptr;
        }
        changes[start->symbol].isWhole = true;
        return findEnd (condition, start->symbol, direction == '+' ? '<' : '>', changes);
    }

    bool
    mayNotEnd (const Node* code)
    {
        if (code->kind == NodeKind::While ||
            (code->kind == NodeKind::Count && findEnd (code) == nullptr) ||
            (isFunctionCall (code) && code->symbol->facts.mayNotEnd))
        {
            return true;
        }
        for (const Node* child = code->firstChild; child != nullptr; child = child->next)
        {
            if (mayNotEnd (child))
            {
                return true;
            }
        }
        return false;
    }

    bool
    looksAround (const Node* code)
    {
        if (isBuiltinCall (code, "memoryUsed") ||
            (isFunctionCall (code) && code->symbol->facts.looksAround))
        {
            return true;
        }
        for (const Node* child = code->firstChild; child != nullptr; child = child->next)
        {
            if (looksAround (child))
            {
                return true;
            }
        }
        return false;
    }

    namespace
    {
        void
        collectCalls (const Node* node, Symbols& functions)
        {
            if (isFunctionCall (node))
            {
                functions.insert (node->symbol);
            }
            for (const Node* child = node->firstChild; child != nullptr; child = child->next)
            {
                collectCalls (child, functions);
            }
        }

        /** Marks the functions that can come back to themselves, which may go on forever. */
        void
        markCircles (Program& program)
        {
            std::map<const Symbol*, Symbols> calls;
            for (const Symbol* function : program.functions)
            {
                collectCalls (function->node, calls[function]);
            }
            for (Symbol* function : program.functions)
            {
                Symbols reached;
                std::vector<const Symbol*> open (calls[function].begin (), calls[function].end ());
                while (!open.empty ())
                {
                    const Symbol* next = open.back ();
                    open.pop_back ();
                    if (reached.insert (next).second)
                    {
                        open.insert (open.end (), calls[next].begin (), calls[next].end ());
                    }
                }
                function->facts.mayNotEnd = reached.count (function) != 0;
            }
        }

        /** Keeps what is about the parameters, since nobody else sees the variables of a function. */
        bool
        addParameters (const Symbol* function, const Changes& found, Changes& changes)
        {
            bool isNew = false;
            for (const Symbol* parameter : function->parameters)
            {
                auto change = found.find (parameter);
                if (change != found.end ())
                {
                    isNew = changes.count (parameter) == 0 || isNew;
                    isNew = changes[parameter].add (change->second) || isNew;
                }
            }
            return isNew;
        }

        bool
        updateFacts (Symbol* function)
        {
            Facts& facts = function->facts;
            Changes changes;
            collectChanges (getBody (function), changes);
            bool isNew = addParameters (function, changes, facts.changes);
            isNew = addParameters (function, findChangesBeforeError (getBody (function)),
                                   facts.changesBeforeError) || isNew;

            Symbols origins = ResultFinder ().find (function);
            isNew = isNew || origins.size () != facts.resultOrigins.size ();
            facts.resultOrigins = origins;

            if (!facts.looksAround && looksAround (function->node))
            {
                facts.looksAround = true;
                isNew = true;
            }
            return isNew;
        }

        std::string
        describe (const Symbol* function, const Changes& changes)
        {
            std::string text;
            auto add = [&] (const std::string& name)
            { text += (text.empty () ? "" : ", ") + name; };
            for (const Symbol* parameter : function->parameters)
            {
                auto found = changes.find (parameter);
                if (found == changes.end ())
                {
                    continue;
                }
                const Change& change = found->second;
                if (change.isWhole)
                {
                    bool isSlice = parameter->type->is (TypeKind::Slice);
                    add (parameter->name + (isSlice && !change.isResized ? "[...]" : ""));
                    continue;
                }
                for (const Symbol* field : parameter->type->symbol->fields)
                {
                    if (change.fields.count (field) != 0)
                    {
                        add (parameter->name + "." + field->name);
                    }
                }
            }
            return text.empty () ? "nothing" : text;
        }
    }

    void
    findFacts (Program& program)
    {
        markCircles (program);
        // functions can call each other in circles, so go on until nothing is new
        bool isNew = true;
        while (isNew)
        {
            isNew = false;
            for (Symbol* function : program.functions)
            {
                isNew = updateFacts (function) || isNew;
            }
        }
        // whether a loop has an end depends on what the calls in it change
        isNew = true;
        while (isNew)
        {
            isNew = false;
            for (Symbol* function : program.functions)
            {
                if (!function->facts.mayNotEnd && mayNotEnd (function->node))
                {
                    function->facts.mayNotEnd = true;
                    isNew = true;
                }
            }
        }
    }

    void
    printFacts (std::ostream& out, const Program& program, bool hasProofs)
    {
        for (const Symbol* function : program.functions)
        {
            const Facts& facts = function->facts;
            out << function->name << '\n';
            out << "    changes " << describe (function, facts.changes) << '\n';
            if (!function->errors.empty ())
            {
                std::set<std::string> names;
                for (const auto& error : function->errors)
                {
                    names.insert (error.first->name);
                }
                out << "    can fail with";
                for (const std::string& name : names)
                {
                    out << (name == *names.begin () ? " " : ", ") << name;
                }
                out << ", after changing " << describe (function, facts.changesBeforeError)
                    << '\n';
            }
            if (holdsPointers (function->type))
            {
                out << "    result refers to ";
                bool isFirst = true;
                for (const Symbol* parameter : function->parameters)
                {
                    if (facts.resultOrigins.count (parameter) != 0)
                    {
                        out << (isFirst ? "" : ", ") << parameter->name;
                        isFirst = false;
                    }
                }
                out << (isFirst ? "nothing else" : "") << '\n';
            }
            out << (function->allocates ? "    allocates memory\n" : "")
                << (function->prints ? "    prints\n" : "")
                << (facts.looksAround ? "    depends on more than its arguments\n" : "")
                << (facts.mayNotEnd ? "    may run forever\n" : "");
            if (hasProofs && !facts.fault.empty ())
            {
                out << "    can stop with a fault: " << facts.fault << '\n';
            }
        }
    }
}
