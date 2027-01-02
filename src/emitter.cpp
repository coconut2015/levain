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
#include "hash.hpp"
#include "program.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>

namespace levain
{
    namespace
    {
        /**
         * Writes C++.
         *
         * Names of the program get a prefix, so that they cannot clash with those of C++: fn_ for
         * functions, v_ for variables, c_ for constants, S_ for classes and f_ for fields.
         */
        class Emitter
        {
        public:
            Emitter (Program& program, bool hasLines, bool isForTests)
                : m_program (program)
                , m_hasLines (hasLines)
                , m_isForTests (isForTests)
            {
                program.points.clear ();
            }

            /** The whole program as one file. */
            std::string
            emit ()
            {
                addDeclarations ();
                std::string names;
                for (const SyntaxTree* tree : m_program.getTrees ())
                {
                    names += (names.empty () ? "" : ", ") + quoteless (tree->getPath ());
                }
                std::string code = getBeginning (names);
                for (const std::string& declaration : m_declarations)
                {
                    code += declaration;
                }
                for (const Symbol* symbol : m_program.functions)
                {
                    if (!isOnlyPromise (symbol->owner))
                    {
                        code += capture ([&] { emitFunction (symbol); });
                    }
                }
                for (const Symbol* symbol : m_program.classes)
                {
                    code += capture ([&] { emitEntries (symbol); });
                }
                return code + capture ([&] { emitStarts (); });
            }

            /**
             * A C++ file for each group of files, and one that starts the program. Each only has
             * the declarations that it needs, so that it stays the same when something else
             * changes.
             */
            std::vector<CppFile>
            emitFiles ()
            {
                m_isSplit = true;
                addDeclarations ();
                std::vector<CppFile> files;
                std::string names;
                std::string code;
                const std::vector<SyntaxTree*>& trees = m_program.getTrees ();
                for (std::size_t i = 0; i < trees.size (); ++i)
                {
                    if (names.empty ())
                    {
                        files.push_back (CppFile{getId (trees[i]->getName ()), ""});
                    }
                    names += (names.empty () ? "" : ", ") + quoteless (trees[i]->getPath ());
                    code += emitFunctions (trees[i]);
                    if (i + 1 == trees.size () || endsGroup (trees[i], trees[i + 1]))
                    {
                        files.back ().code = getBeginning (names) + getDeclarations (code) + code;
                        names.clear ();
                        code.clear ();
                    }
                }
                code = capture ([&] { emitStarts (); });
                files.push_back (
                    CppFile{m_isForTests ? "tests" : "program",
                            getBeginning ("the program") + getDeclarations (code) + code});
                return files;
            }

        private:
            struct Loop
            {
                const Symbol* values;
                std::string cppValues;
                std::string cppIndex;
            };

            Program& m_program;
            /** What other code can use, in the order that C++ needs. */
            std::vector<std::string> m_declarations;
            /** Their positions, by the names that they have in C++. */
            std::map<std::string, std::vector<std::size_t>, std::less<>> m_positions;
            std::map<const SyntaxTree*, std::vector<const Symbol*>> m_functions;
            bool m_isSplit = false; // whether each file of the program gets its own C++
            bool m_hasLines;
            bool m_isForTests; // the program runs a test in place of its 'main'
            std::ostringstream m_out;
            int m_depth = 0;
            int m_unique = 0;
            std::vector<Loop> m_loops;
            std::map<const Node*, std::string> m_old;
            int m_context = 0;
            bool m_isReference = false; // whether the function gives back a part of an object
            const Type* m_result = nullptr; // of the function

            /** What a 'return' has to leave, from the outside to the inside. */
            // where the results of the blocks around wait until these have ended, see 'emitEnding'
            std::vector<std::string> m_slots;
            const Symbol* m_covered = nullptr; // the function that says where it comes by
            int m_nextPoint = 0;
            const Node* m_statement = nullptr; // the last one that was begun
            std::map<std::pair<const Node*, CoveragePoint::Kind>, int> m_points;

            ////////////////////////////////////////////////////////////////////
            // Files
            ////////////////////////////////////////////////////////////////////

            /** What an action writes. Names that are numbered start again with 1. */
            template <class Action>
            std::string
            capture (Action action)
            {
                m_unique = 0;
                m_out.str ("");
                action ();
                return m_out.str ();
            }

            std::string
            getBeginning (const std::string& names) const
            {
                return "// Generated by levain from " + names +
                       ". Do not edit.\n#include <levain_runtime.hpp>\n" +
                       (m_program.hasCoverage ? "#include <levain_coverage.hpp>\n\n" : "\n");
            }

            ////////////////////////////////////////////////////////////////////
            // Coverage
            ////////////////////////////////////////////////////////////////////

            /**
             * C++ that says that the program came by here, or nothing if nobody wants to know. The
             * numbers start again in each function, so a change in one leaves the others alone.
             */
            std::string
            reach (const Node* node, CoveragePoint::Kind kind, const Node* decision = nullptr)
            {
                if (m_covered == nullptr)
                {
                    return "";
                }
                if (kind == CoveragePoint::Statement)
                {
                    m_statement = node;
                }
                auto [found, isNew] = m_points.emplace (std::pair (node, kind), m_nextPoint);
                if (isNew)
                {
                    m_program.points.push_back (
                        CoveragePoint{m_covered, node, kind, m_nextPoint, decision, m_statement});
                    ++m_nextPoint;
                }
                return "[] { static bool isReached = false; lv::reach (isReached, " +
                       quote (m_covered->name) + ", " + std::to_string (found->second) + "); } ()";
            }

            void
            emitReach (const Node* node, CoveragePoint::Kind kind, const Node* decision = nullptr)
            {
                std::string text = reach (node, kind, decision);
                if (!text.empty ())
                {
                    line (text + ";");
                }
            }

            /** A block that says that it was reached. */
            void
            emitBranch (const Node* node, CoveragePoint::Kind kind, const Node* first,
                        const Node* decision = nullptr)
            {
                open ();
                emitReach (node, kind, decision);
                emitStatements (first);
                close ();
            }

            /** One of the two values of '?:'. */
            std::string
            branchValue (const Node* node, CoveragePoint::Kind kind, const Node* branch)
            {
                std::string text = reach (node, kind);
                std::string result = value (branch, node->type);
                return text.empty () ? result : "(" + text + ", " + result + ")";
            }

            /** Whether it matters where the tests come by: not in the tests or in other modules. */
            bool
            isCovered (const Symbol* function) const
            {
                const SyntaxTree* tree = function->node->tree;
                return m_program.hasCoverage && !isInvariant (function) &&
                       !function->node->isAdded && !function->isTest && !tree->isTest () &&
                       tree->getModule () == m_program.getModule ();
            }

            /**
             * Whether a group of files ends between two that follow each other. Starting the C++
             * compiler takes as long as some thousand lines, so a file alone would be too little.
             * Only the name decides, for one of 16, so a change never moves a file to another
             * group.
             */
            static bool
            endsGroup (const SyntaxTree* tree, const SyntaxTree* next)
            {
                return tree->getModule () != next->getModule () ||
                       getHash (tree->getName ())[0] == '0';
            }

            std::string
            emitFunctions (const SyntaxTree* tree)
            {
                return capture (
                    [&]
                    {
                        for (const Symbol* symbol : m_functions[tree])
                        {
                            if (symbol->isSingleton)
                            {
                                emitSingleton (symbol);
                            }
                            emitFunction (symbol);
                        }
                        for (const Symbol* symbol : m_program.classes)
                        {
                            if (symbol->node->tree == tree)
                            {
                                emitEntries (symbol);
                            }
                        }
                    });
            }

            template <class Action>
            void
            declare (const std::vector<std::string>& names, Action action)
            {
                for (const std::string& name : names)
                {
                    m_positions[name].push_back (m_declarations.size ());
                }
                m_declarations.push_back (capture (action));
            }

            void
            addDeclarations ()
            {
                for (const SyntaxTree* tree : m_program.getTrees ())
                {
                    if (!tree->getName ().empty ())
                    {
                        declare ({nameOfFile (tree)},
                                 [&]
                                 {
                                     line ("inline constexpr char " + nameOfFile (tree) +
                                           "[] = " + quote (tree->getPath ()) + ";");
                                 });
                    }
                }
                for (const Symbol* symbol : m_program.enums)
                {
                    if (symbol->type->element != nullptr)
                    {
                        std::string id = getId (symbol->name);
                        declare ({"index_" + id, "fromNumber_" + id}, [&] { emitEnum (symbol); });
                    }
                }
                for (const Symbol* symbol : m_program.classes)
                {
                    if (isOnlyPromise (symbol))
                    {
                        continue;
                    }
                    std::string name = "S_" + getId (symbol->name);
                    declare ({name}, [&] { line ("struct " + name + ";"); });
                }
                for (const Symbol* symbol : m_program.classes)
                {
                    if (!isOnlyPromise (symbol))
                    {
                        declare ({"S_" + getId (symbol->name)}, [&] { emitClass (symbol); });
                    }
                }
                for (const Symbol* symbol : m_program.constants)
                {
                    declare ({nameOf (symbol)}, [&] { emitConstant (symbol); });
                }
                for (const Symbol* symbol : m_program.functions)
                {
                    if (isOnlyPromise (symbol->owner))
                    {
                        continue;
                    }
                    m_functions[symbol->node->tree].push_back (symbol);
                    declare ({nameOf (symbol), nameOf (symbol) + KNOWN},
                             [&]
                             {
                                 line (getSignature (symbol) + ";");
                                 if (hasTwoEntries (symbol))
                                 {
                                     line (getSignature (symbol, KNOWN) + ";");
                                 }
                             });
                }
                for (const Symbol* symbol : m_program.functions)
                {
                    if (symbol->isSingleton && !m_isSplit &&
                        symbol->type->symbol->release != nullptr)
                    {
                        // it can use one that comes later
                        declare ({nameOfSingleton (symbol)},
                                 [&] { line (getSingletonSignature (symbol) + ";"); });
                    }
                }
                for (const Symbol* symbol : m_program.functions)
                {
                    if (symbol->isSingleton)
                    {
                        declare ({nameOfSingleton (symbol)},
                                 [&]
                                 {
                                     if (m_isSplit)
                                     {
                                         line (getSingletonSignature (symbol) + ";");
                                     }
                                     else
                                     {
                                         emitSingleton (symbol);
                                     }
                                 });
                    }
                }
            }

            /**
             * The declarations that some code needs, and those that they need themselves. Whatever
             * C++ has to know is named in the code or in a declaration, so it is enough to look for
             * the names. A name in a text only adds one that is not needed.
             */
            std::string
            getDeclarations (const std::string& code) const
            {
                std::set<std::size_t> needed;
                std::vector<std::string_view> open{code};
                while (!open.empty ())
                {
                    std::string_view text = open.back ();
                    open.pop_back ();
                    for (std::string_view name : getNames (text))
                    {
                        auto found = m_positions.find (name);
                        if (found == m_positions.end ())
                        {
                            continue;
                        }
                        for (std::size_t position : found->second)
                        {
                            if (needed.insert (position).second)
                            {
                                open.push_back (m_declarations[position]);
                            }
                        }
                    }
                }
                std::string result;
                for (std::size_t position : needed)
                {
                    result += m_declarations[position];
                }
                return result;
            }

            static std::set<std::string_view>
            getNames (std::string_view text)
            {
                auto isPart = [] (char c)
                {
                    return c == '_' || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
                           (c >= 'A' && c <= 'Z');
                };
                std::set<std::string_view> names;
                std::size_t begin = 0;
                while (begin < text.size ())
                {
                    std::size_t end = begin;
                    while (end < text.size () && isPart (text[end]))
                    {
                        ++end;
                    }
                    if (end > begin)
                    {
                        names.insert (text.substr (begin, end - begin));
                    }
                    begin = end + 1;
                }
                return names;
            }

            static std::string
            nameOfFile (const SyntaxTree* tree)
            {
                return "file_" + getId (tree->getName ());
            }

            /** Functions that only one C++ file knows can be left out if nothing calls them. */
            std::string
            getLinkage () const
            {
                return m_isSplit ? "" : "LV_STATIC ";
            }

            ////////////////////////////////////////////////////////////////////
            // Text
            ////////////////////////////////////////////////////////////////////

            void
            line (const std::string& text)
            {
                if (!text.empty ())
                {
                    m_out << std::string (m_depth * 4, ' ');
                }
                m_out << text << '\n';
            }

            void
            markLine (const Node* node)
            {
                if (m_hasLines)
                {
                    m_out << "#line " << node->lexeme.line << ' ' << quote (node->tree->getPath ())
                          << '\n';
                }
                else
                {
                    line ("// " + quoteless (m_program.getPlace (node)));
                }
            }

            void
            open ()
            {
                line ("{");
                ++m_depth;
            }

            void
            close (const std::string& end = "")
            {
                --m_depth;
                line ("}" + end);
            }

            std::string
            unique (const std::string& name)
            {
                return name + std::to_string (++m_unique);
            }

            static std::string
            quoteless (std::string text)
            {
                for (char& c : text)
                {
                    if (c == '\n' || c == '\r' || c == '\\')
                    {
                        c = '_';
                    }
                }
                return text;
            }

            static std::string
            quote (std::string_view text)
            {
                static const char DIGITS[] = "01234567";
                std::string result = "\"";
                for (char c : text)
                {
                    unsigned char byte = static_cast<unsigned char> (c);
                    if (byte < 32 || byte > 126 || c == '"' || c == '\\' || c == '?')
                    {
                        result += '\\';
                        result += DIGITS[byte >> 6];
                        result += DIGITS[(byte >> 3) & 7];
                        result += DIGITS[byte & 7];
                    }
                    else
                    {
                        result += c;
                    }
                }
                return result + "\"";
            }

            /** The line of something, for the message of an error. */
            std::string
            lineOf (const Node* node) const
            {
                std::string line = std::to_string (node->lexeme.line);
                return node->tree->getName ().empty ()
                           ? line
                           : "{" + line + ", " + nameOfFile (node->tree) + "}";
            }

            ////////////////////////////////////////////////////////////////////
            // Declarations
            ////////////////////////////////////////////////////////////////////

            static std::string
            typeOf (const Type* type)
            {
                switch (type->kind)
                {
                    case TypeKind::Nothing:
                        return "void";
                    case TypeKind::Bool:
                        return "bool";
                    case TypeKind::Int:
                    case TypeKind::Enum:
                        return std::string (type->isSigned ? "std::int" : "std::uint") +
                               std::to_string (type->bits) + "_t";
                    case TypeKind::Char:
                        return "char32_t";
                    case TypeKind::Float:
                        return type->name == "bfloat16" ? "lv::BFloat16"
                               : type->bits == 16       ? "lv::Float16"
                               : type->bits == 32       ? "float"
                                                        : "double";
                    case TypeKind::Str:
                        return "lv::Str";
                    case TypeKind::Class:
                        return isOpen (type) ? "lv::Box<S_" + getId (type->name) + ">"
                                             : "S_" + getId (type->name);
                    case TypeKind::Slice:
                        if (isFixed (type))
                        {
                            return "lv::Fixed<" + typeOf (type->element) + ", " +
                                   std::to_string (type->length) + ">";
                        }
                        return (type->isCapped ? "lv::Capped<" : "lv::Slice<") +
                               typeOf (type->element) + ">";
                    case TypeKind::Optional:
                        return "std::optional<" + typeOf (type->element) + ">";
                    case TypeKind::Function:
                    case TypeKind::Constant:
                    case TypeKind::Range:
                        return "lv::Range<" + typeOf (type->element) + ">";
                    case TypeKind::None:
                        return "std::nullopt_t";
                    case TypeKind::Task:
                        return "lv::Task<" + typeOf (type->element) + ">";
                    case TypeKind::Link:
                        return "lv::Link<" + typeOf (type->element) + ">";
                }
                return "";
            }

            /** What a reference to something is a reference to: an object, and not its box. */
            static std::string
            placeTypeOf (const Type* type)
            {
                return isOpen (type) ? "S_" + getId (type->name) : typeOf (type);
            }

            /** The type of a name for something that does not change. */
            static std::string
            constTypeOf (const Type* type)
            {
                return "const " + placeTypeOf (type) + (isLarge (type) ? "&" : "");
            }

            /** The type of a parameter that does not change, which does not count a text or an array. */
            static std::string
            parameterTypeOf (const Type* type)
            {
                return "const " + placeTypeOf (type) +
                       (isLarge (type) || holdsPointers (type) ? "&" : "");
            }

            /** The type of a field or a result, which can be a part of something else. */
            static std::string
            typeOf (const Symbol* symbol)
            {
                if (!symbol->isReference)
                {
                    return typeOf (symbol->type);
                }
                return symbol->isMutable        ? placeTypeOf (symbol->type) + "&"
                       : isLarge (symbol->type) ? constTypeOf (symbol->type)
                                                : typeOf (symbol->type);
            }

            /** The name of a function or a constant, which has that of its class in it. */
            static std::string
            nameOf (const Symbol* symbol)
            {
                std::string name =
                    (symbol->kind == SymbolKind::Constant ? "c_" : "fn_") + getId (symbol->name);
                std::replace (name.begin (), name.end (), '.', '_');
                return name;
            }

            /** The positions of the values of an enum with numbers, and the way back from them. */
            void
            emitEnum (const Symbol* symbol)
            {
                std::string type = typeOf (symbol->type);
                line ("inline std::int64_t");
                line ("index_" + getId (symbol->name) + " (" + type + " value)");
                open ();
                line ("switch (value)");
                open ();
                for (const Symbol* value : symbol->values)
                {
                    line ("case " + literal (value->number, symbol->type) + ": return " +
                          std::to_string (value->index) + ";");
                }
                line ("default: return 0;");
                close ();
                close ();
                line ("inline std::optional<" + type + ">");
                line ("fromNumber_" + getId (symbol->name) + " (" + type + " value)");
                open ();
                line ("switch (value)");
                open ();
                for (const Symbol* value : symbol->values)
                {
                    line ("case " + literal (value->number, symbol->type) + ":");
                }
                line ("return value;");
                line ("default: return std::nullopt;");
                close ();
                close ();
            }

            /** An integer as C++. */
            static std::string
            literal (const std::string& number, const Type* type)
            {
                bool isNegative = number[0] == '-';
                return typeOf (type) + (isNegative ? " (0 - " : " (") +
                       number.substr (isNegative ? 1 : 0) + "ull)";
            }

            void
            emitSwitch (const Node* node)
            {
                const Node* value_ = node->firstChild;
                bool hasDefault = false;
                emitWaitLine (value_);
                line ("switch (" + value (value_) + ")");
                open ();
                for (const Node* part = value_->next; part != nullptr; part = part->next)
                {
                    for (const Node* label = part->firstChild->firstChild; label != nullptr;
                         label = label->next)
                    {
                        std::string number;
                        hasDefault = hasDefault || label->kind == NodeKind::Default;
                        line (findNumber (label, number)
                                  ? "case " + literal (number, value_->type) + ":"
                                  : "default:");
                    }
                    emitBranch (part, CoveragePoint::Case, part->lastChild->firstChild, node);
                }
                if (value_->type->is (TypeKind::Enum) && coversAll (node) && !hasDefault)
                {
                    // C++ does not know that an enum has no other values
                    line ("break;"); // the last part can go on to its end
                    line ("default: std::abort ();");
                }
                else if (!hasDefault && m_covered != nullptr)
                {
                    line ("break;");
                    line ("default:");
                    emitBranch (node, CoveragePoint::False, nullptr);
                }
                close ();
            }

            /** A class that others inherit from, or that inherits. */
            void
            emitOpenClass (const Symbol* symbol)
            {
                std::string name = "S_" + getId (symbol->name);
                std::string interfaces;
                for (const Symbol* other : symbol->open)
                {
                    interfaces += ", virtual S_" + getId (other->name);
                }
                std::string base =
                    symbol->base == nullptr ? "lv::Object" : "S_" + getId (symbol->base->name);
                std::size_t inherited = symbol->base == nullptr ? 0 : symbol->base->fields.size ();
                std::string parameters;
                std::string outer;
                std::string values;
                std::string copies;
                for (std::size_t i = 0; i < symbol->fields.size (); ++i)
                {
                    std::string field = symbol->fields[i]->name;
                    parameters += (i == 0 ? "" : ", ") + typeOf (symbol->fields[i]) + " p_" + field;
                    copies += (isImmutable (symbol) ? ", lv::share (context, f_"
                                                    : ", lv::copy (context, f_") +
                              field + ")";
                    std::string moved = "std::move (p_" + field + ")";
                    if (i < inherited)
                    {
                        outer += (outer.empty () ? "" : ", ") + moved;
                    }
                    else
                    {
                        values += ", f_" + field + " (" + moved + ")";
                    }
                }
                line ("");
                line ("struct " + name + " : " + base + interfaces);
                open ();
                for (std::size_t i = inherited; i < symbol->fields.size (); ++i)
                {
                    line (typeOf (symbol->fields[i]) + " f_" + symbol->fields[i]->name + ";");
                }
                if (symbol->invariant != nullptr &&
                    (symbol->base == nullptr || getInvariants (symbol->base).empty ()))
                {
                    line ("bool isBroken = false; // also of the classes that inherit from this");
                }
                if (symbol->invariant != nullptr && symbol->release != nullptr)
                {
                    // the invariants of what the object really is, for the end of 'release'
                    line ("virtual void checkAll () const;");
                }
                line ("");
                line ("explicit " + name + " (" + parameters + ")");
                line ("    : " + base + " (" + outer + ")" + values);
                open ();
                close ();
                line ("");
                line ("lv::Object* copyTo (lv::Context& context) const override");
                open ();
                if (isImmutable (symbol))
                {
                    line ("if (lv::Object* same = lv::countObject (context, *this))");
                    open ();
                    line ("return same;");
                    close ();
                }
                std::string copy =
                    "lv::New<" + name + ">{context, 0" + copies + "}.box.release ();";
                if (getInvariants (symbol).empty ())
                {
                    line ("return " + copy);
                }
                else
                {
                    line ("auto* result = " + copy);
                    line ("result->isBroken = isBroken;");
                    line ("return result;");
                }
                close ();
                for (const Symbol* function : m_program.functions)
                {
                    if (function->isVirtual && function->owner == symbol)
                    {
                        line ((function->overridden == nullptr ? "virtual " : "") +
                              getMethod (function, "") +
                              (function->overridden != nullptr ? " override" : "") + ";");
                    }
                }
                for (const auto& [other, function] : symbol->entries)
                {
                    line (getMethod (other, "") + " override;");
                }
                if (!symbol->open.empty ())
                {
                    line ("const lv::Object& getObject () const override");
                    open ();
                    line ("return *this;");
                    close ();
                }
                close (";");
            }

            /** An interface has no fields, so a class can have any number of them. */
            void
            emitInterface (const Symbol* symbol)
            {
                std::string others;
                for (const Symbol* other : symbol->open)
                {
                    others += (others.empty () ? "" : ", ") + ("virtual S_" + getId (other->name));
                }
                line ("");
                line ("struct S_" + getId (symbol->name) + " : " +
                      (others.empty () ? "virtual lv::Interface" : others));
                open ();
                for (const Symbol* function : m_program.functions)
                {
                    if (function->owner == symbol)
                    {
                        line ("virtual " + getMethod (function, "") + " = 0;");
                    }
                }
                close (";");
            }

            /** What C++ calls if it only knows an interface: the function of the class itself. */
            void
            emitEntries (const Symbol* symbol)
            {
                if (symbol->isOpen && symbol->invariant != nullptr && symbol->release != nullptr)
                {
                    line ("");
                    line ("void S_" + getId (symbol->name) + "::checkAll () const");
                    open ();
                    line ("const auto& v_this = *this;");
                    line (checkInvariants (symbol, false) + ";");
                    close ();
                }
                for (const auto& [other, function] : symbol->entries)
                {
                    std::string arguments = "*this";
                    for (std::size_t i = 1; i < other->parameters.size (); ++i)
                    {
                        arguments += ", v_" + other->parameters[i]->name;
                    }
                    line ("");
                    line (getMethod (other, "S_" + getId (symbol->name) + "::"));
                    open ();
                    // the interface has checked what this requires, which is the same
                    line ("return " + nameOf (function) + (hasTwoEntries (function) ? KNOWN : "") +
                          " (" + arguments + ");");
                    close ();
                }
            }

            /** Whether only the compiler needs a class, since it is an interface without values. */
            static bool
            isOnlyPromise (const Symbol* symbol)
            {
                return symbol->isInterface && !symbol->isUsed;
            }

            void
            emitClass (const Symbol* symbol)
            {
                if (symbol->isInterface)
                {
                    emitInterface (symbol);
                    return;
                }
                if (symbol->isOpen)
                {
                    emitOpenClass (symbol);
                    return;
                }
                line ("");
                line ("struct S_" + getId (symbol->name) +
                      (symbol->base == nullptr ? "" : " : S_" + getId (symbol->base->name)));
                open ();
                if (isContextType (symbol->type))
                {
                    emitNamedContext (symbol);
                    return;
                }
                if (isPublishedType (symbol->type))
                {
                    line ("lv::PublishedMonitor<" + typeOf (symbol->fields.front ()) +
                          "> monitor;"); // it has all versions
                    close (";");
                    return;
                }
                std::string copies;
                std::string shared; // for a copy of an '@immutable' object that has this one
                for (const Symbol* field : getOwnFields (symbol))
                {
                    line (typeOf (field) + " f_" + field->name + ";");
                    std::string name = "f_" + field->name;
                    const std::string comma = copies.empty () ? "" : ", ";
                    const std::string arguments = " (context, " + name + ")";
                    copies += comma + (field->isReference ? name : "lv::copy" + arguments);
                    shared += comma + (field->isReference ? name : "lv::share" + arguments);
                }
                if (isSharedType (symbol->type))
                {
                    line (isReadWriteType (symbol->type) ? "lv::ReadWriteMonitor monitor;"
                                                         : "lv::Monitor monitor;");
                }
                if (isQueueType (symbol->type))
                {
                    line ("lv::Mailbox mailbox;");
                }
                if (isAtomicType (symbol->type))
                {
                    line ("lv::Atomic<" + typeOf (symbol->fields.front ()) + "> number{f_" +
                          symbol->fields.front ()->name + "};");
                }
                if (!getInvariants (symbol).empty () &&
                    (symbol->base == nullptr || getInvariants (symbol->base).empty ()))
                {
                    line ("bool isBroken = false;");
                    const std::string comma = copies.empty () ? "" : ", ";
                    copies += comma + "isBroken";
                    shared += comma + "isBroken";
                }
                if (hasOrigin (symbol))
                {
                    line ("lv::Origin origin = {};");
                    copies += ", origin";
                }
                if (holdsContext (symbol->type))
                {
                    close (";"); // nobody copies it
                    return;
                }
                line ("");
                line ("S_" + getId (symbol->name) + " copyTo (lv::Context& context) const");
                open ();
                line ("(void)context;");
                // an exception only points to literals, and a copy in a context could not leave it
                line (symbol->isException ? "return *this;"
                                          : "return S_" + getId (symbol->name) + "{" +
                                                (isImmutable (symbol) ? shared : copies) + "};");
                close ();
                if (!symbol->isException && !isImmutable (symbol) && holdsSlices (symbol->type))
                {
                    line ("");
                    line ("S_" + getId (symbol->name) + " shareTo (lv::Context& context) const");
                    open ();
                    line ("return S_" + getId (symbol->name) + "{" + shared + "};");
                    close ();
                }
                if (hasChangingSlices (symbol->type))
                {
                    line ("");
                    line ("using HasOwnArrays = void;");
                }
                close (";");
            }

            /** A Context<T>: its memory goes away last, and nobody copies it. */
            void
            emitNamedContext (const Symbol* symbol)
            {
                const Symbol* content = symbol->fields.front ();
                line ("lv::NamedMemory memory;");
                line (typeOf (content) + " f_" + content->name + ";");
                line ("lv::NamedEnding ending;");
                line ("");
                line ("lv::Context& context () const");
                open ();
                line ("return *memory;");
                close ();
                close (";");
            }

            /** Makes a Context<T>. Its content is made in its memory. */
            std::string
            namedContext (const Node* node, const std::string& content)
            {
                const std::string inner = context (node->context + 1);
                return "[&] { lv::NamedMemory memory (" + lineOf (node) +
                       (node->limit != nullptr ? ", " + getBytes (node->limit->lexeme.text) : "") +
                       "); lv::Context& " + inner + " = *memory; (void)" + inner +
                       "; lv::NamedScope scope (" + inner + "); return " + typeOf (node->type) +
                       "{std::move (memory), " + content + ", lv::NamedEnding (" + inner +
                       ")}; } ()";
            }

            void
            emitConstant (const Symbol* symbol)
            {
                line ("");
                line ("inline " + typeOf (symbol->type) + " " + nameOf (symbol) + " ()");
                open ();
                markLine (symbol->node);
                line ("return " +
                      (symbol->number.empty () ? value (symbol->node->lastChild, symbol->type)
                                               : literal (symbol->number, symbol->type)) +
                      ";");
                close ();
            }

            std::string
            getSignature (const Symbol* function, const char* ending = "") const
            {
                return getLinkage () + typeOf (function) + " " + nameOf (function) + ending + " (" +
                       getParameters (function, 0) + ")";
            }

            static std::string
            getParameters (const Symbol* function, std::size_t first)
            {
                std::string parameters;
                for (std::size_t i = first; i < function->parameters.size (); ++i)
                {
                    const Symbol* parameter = function->parameters[i];
                    parameters += (parameters.empty () ? "" : ", ") +
                                  (parameter->isMutable ? placeTypeOf (parameter->type) + "&"
                                                        : parameterTypeOf (parameter->type)) +
                                  " v_" + parameter->name;
                }
                return parameters;
            }

            std::string
            getSingletonSignature (const Symbol* function) const
            {
                return getLinkage () + (function->singleton->isMutable ? "" : "const ") +
                       typeOf (function->type) + "& " + nameOfSingleton (function) + " ()";
            }

            void
            emitSingleton (const Symbol* function)
            {
                std::string type = typeOf (function->type);
                std::string name = nameOfSingleton (function);
                line ("");
                line ("static lv::Singleton<" + type + "> " + name + "_place;");
                line ("");
                line (getSingletonSignature (function));
                open ();
                const Symbol* releasing = function->type->symbol->release;
                if (releasing == nullptr)
                {
                    line ("return " + name + "_place.get (" + nameOf (function) + ");");
                    close ();
                    return;
                }
                std::string others; // it needs them when the program ends
                for (const Symbol* singleton : releasing->singletons)
                {
                    others += nameOfSingleton (singleton->maker) + " (); ";
                }
                line ("return " + name + "_place.get ([] { " + others + "return " +
                      nameOf (function) + " (); }, [] (" + type + "& object) { " +
                      nameOf (releasing) + " (" + (isOpen (function->type) ? "*" : "") +
                      "object); });");
                close ();
            }

            static std::string
            nameOfSingleton (const Symbol* function)
            {
                return nameOf (function) + "_object";
            }

            void
            emitFunction (const Symbol* function)
            {
                std::vector<Node*> contracts = getContracts (function);
                m_owner = function->owner;
                m_isInRelease = isReleasing (function);
                m_context = 0;
                m_isReference = function->isReference;
                m_result = function->type;
                m_slots.clear ();
                m_old.clear ();
                line ("");
                markLine (function->node);
                line (getSignature (function));
                open ();
                line ("lv::Context& context0 = lv::current ();");
                line ("(void)context0;");
                emitWaiting (function);
                m_nextPoint = 0;
                if (!function->isVirtual)
                {
                    emitEntry (function);
                }
                emitWholeCheck (function);
                for (const Node* node : contracts)
                {
                    if (node->kind == NodeKind::Requires)
                    {
                        emitCheck (node);
                    }
                    else if (node->kind == NodeKind::Invariant)
                    {
                        writeCheck (node); // whoever knows that it holds does not call this
                    }
                }
                std::string arguments;
                std::string others; // without the object
                for (const Symbol* parameter : function->parameters)
                {
                    std::string name = "v_" + parameter->name;
                    arguments += (arguments.empty () ? "" : ", ") + name;
                    if (parameter != function->parameters[0])
                    {
                        others += (others.empty () ? "" : ", ") + name;
                    }
                }
                if (hasTwoEntries (function))
                {
                    line ("return " + nameOf (function) + KNOWN + " (" + arguments + ");");
                    close ();
                    line ("");
                    line (getSignature (function, KNOWN));
                    open ();
                    if (!function->isVirtual)
                    {
                        line ("lv::Context& context0 = lv::current ();");
                        line ("(void)context0;");
                        emitWaiting (function);
                        emitEntry (function);
                    }
                    emitWholeCheck (function);
                }
                if (function->isVirtual)
                {
                    // C++ goes on in the class that the object really has
                    line ("return v_this." + nameOfMethod (function) + " (" + others + ");");
                    close ();
                    line ("");
                    line (getMethod (function, "S_" + getId (function->owner->name) + "::"));
                    open ();
                    if (function->isAbstract)
                    {
                        // a constructor makes an object of the base class, but only for its fields
                        line ("std::abort ();");
                        close ();
                        return;
                    }
                    line (std::string (function->parameters[0]->isMutable ? "" : "const ") + "S_" +
                          getId (function->owner->name) + "& v_this = *this;");
                    line ("(void)v_this;");
                    line ("lv::Context& context0 = lv::current ();");
                    line ("(void)context0;");
                    emitWaiting (function);
                    emitEntry (function);
                    emitWholeCheck (function);
                }
                emitProtection (function);
                emitChecked (function, contracts);
                close ();
            }

            /** The caller can still wait after this, with its own line (see 'getWaitLine'). */
            void
            emitWaiting (const Symbol* function)
            {
                if (function->node->tree->getModule () != SYSTEM_MODULE && canWait (function))
                {
                    line ("const lv::WaitingCall " + unique ("waiting") + ";");
                }
            }

            /**
             * Nothing stops in the middle of a 'release ()', also not in what it ensures.
             * 'isReleased' decides whether something has to be released, so that has to have an
             * answer too.
             */
            void
            emitProtection (const Symbol* function)
            {
                if (worksIfBroken (function) && function->facts.waits)
                {
                    line ("const lv::Protected " + unique ("whole") + ";");
                }
            }

            /**
             * A function relies on the invariants of its object. They only do not hold here if an
             * error has left the object in the middle of a change. 'release' and 'isReleased' have
             * to work even then.
             */
            void
            emitWholeCheck (const Symbol* function)
            {
                if (checksWhole (function))
                {
                    line ("lv::checkWhole (lv::object (v_this).isBroken, " +
                          lineOf (function->node) + ", " + quote (function->owner->name) + ");");
                }
            }

            /** The checks that an object keeps its invariants, for the ones that are not proved. */
            static std::string
            checkInvariants (const Symbol* symbol, bool isProved)
            {
                std::string result;
                for (const Symbol* invariant : getInvariants (symbol))
                {
                    bool isNeeded = !isProved;
                    for (const Node* node : getContracts (invariant))
                    {
                        isNeeded = isNeeded || node->mustRun;
                    }
                    if (isNeeded)
                    {
                        result += (result.empty () ? "" : ", ") + nameOf (invariant) + " (v_this)";
                    }
                }
                return result;
            }

            /** Whether no other class adds an invariant to those of an object of this class. */
            bool
            knowsAllInvariants (const Symbol* symbol) const
            {
                for (const Symbol* other : m_program.classes)
                {
                    const Symbol* base = other->invariant == nullptr ? nullptr : other->base;
                    while (base != nullptr && base != symbol)
                    {
                        base = base->base;
                    }
                    if (base != nullptr)
                    {
                        return false;
                    }
                }
                return true;
            }

            /** Checks all that an object has to keep, or nothing if this class does not know it. */
            std::string
            checkAll (const Symbol* symbol) const
            {
                return symbol->isOpen                ? "v_this.checkAll ()"
                       : knowsAllInvariants (symbol) ? checkInvariants (symbol, false)
                                                     : "";
            }

            /** Whether nothing can leave a function in the middle of a change. */
            static bool
            isWithoutError (const Symbol* function)
            {
                // that something is proved also says that the prover was there
                return function->node->keepsInvariant && function->facts.error.empty () &&
                       !function->facts.needsWhole && !function->allocates &&
                       !function->facts.waits;
            }

            /** The body of a function, which has to keep the invariants of its object. */
            void
            emitKeeping (const Symbol* function, const Node* first)
            {
                std::string atEnd =
                    checkInvariants (function->owner, function->node->keepsInvariant);
                std::string ifThrown =
                    function->exceptions.empty ()
                        ? ""
                        : checkInvariants (function->owner, function->node->keepsInvariantIfThrown);
                // the object can be whole again at the end, also if it was broken before
                bool canMend = isReleasing (function) &&
                               !getInvariants (function->owner).empty () &&
                               !checkAll (function->owner).empty ();
                if (!canBreakInvariant (function) ||
                    (!canMend && atEnd.empty () && ifThrown.empty () && isWithoutError (function)))
                {
                    emitBody (function, first);
                    return;
                }

                std::string releasing =
                    function->isReference ? "" : releaseOf (function->type, "result");
                releasing = releasing.empty () ? "" : ", [&] (auto& result) { " + releasing + " }";
                std::string check = "[&] { " + checkInvariants (function->owner, false) + "; }";
                line (std::string (canMend ? "" : "return ") + "lv::keep (v_this, [&] () -> " +
                      typeOf (function));
                open ();
                emitBody (function, first);
                close (", [&] { " + atEnd + (atEnd.empty () ? "" : "; ") + "}, [&] { " + ifThrown +
                       (ifThrown.empty () ? "" : "; ") + "}, " + check + releasing + ");");
                if (canMend)
                {
                    line ("lv::mend (v_this, [&] { " + checkAll (function->owner) + "; });");
                }
            }

            /** The body of a function, with what it has to ensure if an exception leaves it. */
            void
            emitPromised (const Symbol* function, const Node* first,
                          const std::vector<const Node*>& promises)
            {
                if (promises.empty ())
                {
                    emitKeeping (function, first);
                    return;
                }
                line ("try");
                open ();
                emitKeeping (function, first);
                close ();
                line ("catch (const lv::Unwind&)");
                open ();
                line ("throw;");
                close ();
                line ("catch (...)");
                open ();
                for (const Node* promise : promises)
                {
                    const Node* exceptions = promise->firstChild->next;
                    if (exceptions == nullptr)
                    {
                        writeCheck (promise);
                        continue;
                    }
                    std::string fits;
                    for (const Node* exception = exceptions->firstChild; exception != nullptr;
                         exception = exception->next)
                    {
                        fits += (fits.empty () ? "" : " || ") +
                                ("lv::isThrown<S_" + getId (exception->symbol->name)) + "> ()";
                    }
                    line ("if (" + fits + ")");
                    open ();
                    writeCheck (promise);
                    close ();
                }
                line ("throw;");
                close ();
            }

            /** The body of a function, with what it has to ensure around it. */
            void
            emitChecked (const Symbol* function, const std::vector<Node*>& contracts)
            {
                std::vector<const Node*> checks;
                std::vector<const Node*> promises; // for when an exception leaves it
                const Node* own = function->node->firstChild->next->next->next->firstChild;
                bool isOwn = false;
                for (const Node* node : contracts)
                {
                    isOwn = isOwn || node == own;
                    // the prover answers for each function that replaces another one
                    bool isKept =
                        isOwn ? !isNeeded (node) : function->node->keepsRequired && !node->mustRun;
                    bool isPromise = node->kind == NodeKind::EnsuresThrown;
                    if ((node->kind == NodeKind::Ensures || isPromise) && !isKept)
                    {
                        (isPromise ? promises : checks).push_back (node);
                        emitOld (node); // after everything that is required
                    }
                }
                const Node* first = function->node->lastChild->firstChild;
                if (checks.empty ())
                {
                    emitPromised (function, first, promises);
                    return;
                }
                bool hasResult = !function->type->is (TypeKind::Nothing);
                std::string releasing =
                    function->isReference ? "" : releaseOf (function->type, "v_result");
                line (std::string (hasResult ? "decltype (auto) v_result = " : "") + "[&] () -> " +
                      typeOf (function));
                open ();
                emitPromised (function, first, promises);
                close (" ();");
                if (!releasing.empty ())
                {
                    line ("try");
                    open ();
                }
                for (const Node* node : checks)
                {
                    writeCheck (node);
                }
                if (!releasing.empty ())
                {
                    close ();
                    line ("catch (...)");
                    open ();
                    line (releasing); // the caller does not get it
                    line ("throw;");
                    close ();
                }
                if (hasResult)
                {
                    line ("return v_result;");
                }
            }

            /** The name that a function and all that replace it have in C++. */
            static std::string
            nameOfMethod (const Symbol* function)
            {
                if (function->owner->isInterface)
                {
                    return "i_" + getId (function->owner->name) + "_" + // not one of the class
                           std::string (function->node->lexeme.text);
                }
                return "m_" + std::string (function->node->lexeme.text);
            }

            /** The head of the C++ function of a class that others can replace. */
            std::string
            getMethod (const Symbol* function, const std::string& owner) const
            {
                return typeOf (function) + " " + owner + nameOfMethod (function) + " (" +
                       getParameters (function, 1) + ")" +
                       (function->parameters[0]->isMutable ? "" : " const");
            }

            void
            emitBody (const Symbol* function, const Node* first)
            {
                m_covered = isCovered (function) ? function : nullptr;
                emitStatements (first);
                m_covered = nullptr;
            }

            /** A call that breaks a 'requires' is one too, so this comes before all contracts. */
            void
            emitEntry (const Symbol* function)
            {
                m_covered = isCovered (function) ? function : nullptr;
                m_statement = nullptr;
                emitReach (function->node, CoveragePoint::Function);
                m_covered = nullptr;
            }

            const Symbol* m_owner = nullptr; // the class of the function
            bool m_isInRelease = false;      // whether it releases its object
            static constexpr const char* KNOWN = "_known";

            /**
             * Whether a function has a second entry, for the calls that are proved to keep all that
             * it requires. There is none if somebody could notice that this is not evaluated.
             */
            static bool
            hasTwoEntries (const Symbol* function)
            {
                bool result = false;
                for (const Node* node : getContracts (function))
                {
                    if (node->kind == NodeKind::Requires)
                    {
                        if (node->mustRun)
                        {
                            return false;
                        }
                        result = true;
                    }
                }
                return result;
            }

            // a contract that is proved does not have to be evaluated, unless that could stop
            static bool
            isNeeded (const Node* node)
            {
                return !node->isProved || node->mustRun;
            }

            void
            emitCheck (const Node* node)
            {
                if (isNeeded (node))
                {
                    writeCheck (node);
                }
            }

            /** The function that makes the error if a condition does not hold. */
            static std::string
            getCheck (const Node* node)
            {
                std::string error = node->error != nullptr ? getErrorClass (node->error)
                                    : getErrorKind (node) == CHECK_ERROR ? "lv::CheckError"
                                                                         : "lv::ContractError";
                return "lv::check<" + error + ">";
            }

            void
            writeCheck (const Node* node)
            {
                markLine (node);
                emitWaitLine (node);
                // what a contract evaluates is not what the program does
                const Symbol* covered = m_covered;
                m_covered = nullptr;
                line (getCheck (node) + " (" + value (node->firstChild) + ", " + lineOf (node) +
                      ", " + quote (m_program.getSourceLine (node)) + ");");
                m_covered = covered;
            }

            // old (x) is evaluated before the body
            void
            emitOld (const Node* node)
            {
                if (node->kind == NodeKind::Call && node->symbol != nullptr &&
                    node->symbol->kind == SymbolKind::Builtin && node->symbol->name == "old")
                {
                    std::string name = unique ("old");
                    line ("const auto " + name + " = " + value (node->lastChild) + ";");
                    m_old[node] = name;
                    return;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    emitOld (child);
                }
            }

            void
            emitMain (const Symbol* function)
            {
                line ("");
                line ("int main (int count, char* words[])");
                open ();
                emitStart (function, "main");
                close ();
            }

            /** What starts the program, or its tests. */
            void
            emitStarts ()
            {
                line ("");
                line ("const char* const lv::fileName = " +
                      quote (m_program.getTrees ().front ()->getPath ()) + ";");
                if (m_isForTests)
                {
                    emitTests ();
                    return;
                }
                for (const Symbol* symbol : m_program.functions)
                {
                    if (symbol->isMain)
                    {
                        emitMain (symbol);
                    }
                }
            }

            /** The program gets the position of the test that it runs. */
            void
            emitTests ()
            {
                line ("");
                line ("int main (int, char* arguments[])");
                open ();
                line ("switch (std::atoi (arguments[1]))");
                open ();
                int count = 0;
                for (const Symbol* symbol : m_program.functions)
                {
                    if (symbol->isTest)
                    {
                        line ("case " + std::to_string (count++) + ":");
                        emitStart (symbol, symbol->name);
                    }
                }
                close ();
                line ("return 2;");
                close ();
            }

            /** What the runtime throws for a kind of errors. */
            static std::string
            getErrorClass (const Symbol* symbol)
            {
                return "lv::" + (getErrorKinds (symbol) == ALL_ERRORS
                                     ? "Unwind"
                                     : std::string (symbol->node->lexeme.text));
            }

            /** How many classes a class inherits from. */
            static int
            getDepth (const Symbol* symbol)
            {
                return symbol->base == nullptr ? 0 : 1 + getDepth (symbol->base);
            }

            void
            emitStart (const Symbol* function, const std::string& name)
            {
                line ("return lv::run" +
                      (function->expectedError == nullptr
                           ? ""
                           : "<" + getErrorClass (function->expectedError->symbol) + ">") +
                      (function->isMain ? " ([&] ()" : " ([] ()"));
                open ();
                line ("try");
                open ();
                if (function->isMain)
                {
                    line ("return lv::exitCode (" + nameOf (function) +
                          " (lv::argumentsOf (count, words, " + lineOf (function->node) + ")), " +
                          lineOf (function->node) + ");");
                }
                else
                {
                    line (nameOf (function) + " ();");
                    line ("return 0;");
                }
                close ();
                std::vector<const Symbol*> exceptions;
                for (const Symbol* symbol : m_program.classes)
                {
                    Thrown thrown{const_cast<Symbol*> (symbol), false, {}};
                    if (symbol->isException && !isAnyException (symbol) &&
                        std::any_of (function->exceptions.begin (), function->exceptions.end (),
                                     [&] (const auto& entry)
                                     { return entry.first.covers (thrown); }))
                    {
                        exceptions.push_back (symbol);
                    }
                }
                // C++ takes the first one that fits, so what inherits comes first
                std::sort (exceptions.begin (), exceptions.end (),
                           [] (const Symbol* left, const Symbol* right)
                           {
                               int difference = getDepth (left) - getDepth (right);
                               return difference == 0 ? left->name < right->name : difference > 0;
                           });
                for (const Symbol* exception : exceptions)
                {
                    bool isExpected = function->expectedException != nullptr &&
                                      isA (exception, function->expectedException->symbol);
                    line ("catch (const S_" + getId (exception->name) +
                          (isExpected ? "&)" : "& exception)"));
                    open ();
                    if (isExpected)
                    {
                        line ("throw lv::ExpectedException ();");
                    }
                    else
                    {
                        line ("lv::uncaught (" + quote (exception->name) + ", " +
                              lineOf (function->node) + ", " + quote (name) +
                              ", exception.f_message.view (), exception.origin.trace.get ());");
                    }
                    close ();
                }
                if (function->expectedError != nullptr)
                {
                    line ("catch (const " + getErrorClass (function->expectedError->symbol) + "&)");
                    open ();
                    line ("throw lv::ExpectedException ();");
                    close ();
                }
                line ("catch (const lv::Unwind&)");
                open ();
                line ("throw;");
                close ();
                close (m_isForTests ? ", true);" : ");");
            }

            ////////////////////////////////////////////////////////////////////
            // Statements
            ////////////////////////////////////////////////////////////////////

            /** Throws an exception, which gets its trace here. */
            std::string
            throwNew (const Node* node)
            {
                const Node* exception = node->firstChild;
                std::vector<std::string> names;
                for (const Symbol* symbol = exception->type->symbol; symbol != nullptr;
                     symbol = symbol->base)
                {
                    names.push_back (quote (symbol->name));
                }
                return "throw lv::thrown (" + value (exception) + ", " + lineOf (node) + ", {" +
                       join (names) + "});";
            }

            /** Names a version of a PublishedContext<T>. */
            void
            emitVersion (const Node* node, const std::string& version)
            {
                const std::string name = "v_" + node->symbol->name;
                line (typeOf (node->symbol->type) + "& " + name + " = " +
                      m_locks.at (node->symbol) + version + ";");
                line ("(void)" + name + ";");
            }

            /** Waits until the condition of a 'synchronized' block holds. Nothing has changed until
             * then. */
            void
            emitWhen (const Node* block, const std::string& locks,
                      const std::vector<const Node*>& published)
            {
                line ("for (;;)");
                open ();
                line ("lv::look (" + lineOf (block->lastChild) + ", " + locks + ");");
                for (const Node* node : published)
                {
                    emitVersion (node, ".getNow ()");
                }
                for (const Node* node = block->firstChild->next; node != block->lastChild;
                     node = node->next)
                {
                    emitStatement (node);
                }
                line ("if (" + value (block->lastChild->firstChild) + ")");
                open ();
                line ("break;");
                close ();
                line ("lv::wait (" + locks + ");");
                close ();
            }

            /** Takes all locks of a block at once, and writes the rest of the block. */
            void
            emitLocks (const Node* first)
            {
                std::vector<std::string> names;
                std::vector<std::string> changing;
                std::vector<std::string> monitors;
                std::vector<const Node*> published; // which the block changes
                std::vector<const Node*> versions;  // which it reads, as late as possible
                const Node* node = first;
                for (; node->kind == NodeKind::Let && node->lastChild->kind == NodeKind::Locked;
                     node = node->next)
                {
                    emitStatement (node);
                    monitors.push_back ("&shared_" + m_locks.at (node->symbol) + ".monitor");
                    if (isVersion (node->lastChild))
                    {
                        versions.push_back (node);
                        continue;
                    }
                    names.push_back (m_locks.at (node->symbol));
                    if (isPublishedType (node->lastChild->firstChild->type))
                    {
                        published.push_back (node);
                    }
                    else if (!node->isConst)
                    {
                        changing.push_back (names.back ());
                    }
                }
                if (names.size () > 1)
                {
                    emitWaitLine (first); // and not the line of the last object
                }
                if (!versions.empty () && monitors.size () > 1)
                {
                    line ("lv::requireDifferent (" + lineOf (first) + ", {" + join (monitors) +
                          "});");
                }
                if (!names.empty ())
                {
                    line ("lv::take (" + lineOf (first) + ", " + join (names) + ");");
                }
                if (node->lastChild->kind == NodeKind::When)
                {
                    emitWhen (node, join (names), published);
                    node = node->next;
                }
                for (const Node* version : versions)
                {
                    const std::string& lock = m_locks.at (version->symbol);
                    line ("const lv::Version<" + typeOf (version->symbol->type) + "> " + lock +
                          " (shared_" + lock + ".monitor);");
                    emitVersion (version, ".get ()");
                }
                for (const Node* change : published)
                {
                    emitVersion (change, ".startChange (" + lineOf (change) + ")");
                }
                if (changing.empty ())
                {
                    emitStatements (node);
                    return;
                }
                // after an error, nobody knows how far the change came
                line ("try");
                emitBlock (node);
                line ("catch (const lv::Unwind&)");
                open ();
                for (const std::string& lock : changing)
                {
                    line (lock + ".setBroken ();");
                }
                line ("throw;");
                close ();
            }

            void
            emitStatements (const Node* first, bool isContext = false)
            {
                for (const Node* node = first; node != nullptr; node = node->next)
                {
                    if (node->kind == NodeKind::Let && node->lastChild->kind == NodeKind::Locked)
                    {
                        emitLocks (node);
                        return;
                    }
                    emitStatement (node);
                    if (isContext && node->kind == NodeKind::Let &&
                        holdsPointers (node->symbol->type))
                    {
                        // when the variable ends, so does the context
                        line ("lv::Ending " + unique ("ending") + " (" + context (m_context) +
                              ");");
                    }
                }
            }

            void
            emitBlock (const Node* first)
            {
                open ();
                emitStatements (first);
                close ();
            }

            /** Whether a statement has no others in it, which remember their own lines. */
            static bool
            hasNoOthers (const Node* node)
            {
                switch (node->kind)
                {
                    case NodeKind::Let:
                    case NodeKind::Assign:
                    case NodeKind::CallStatement:
                    case NodeKind::Return:
                    case NodeKind::Throw:
                        return true;
                    default:
                        return false;
                }
            }

            /**
             * Remembers the line before something that can wait, for when all tasks do. The lines
             * of what the standard library does for it would say less.
             */
            std::string
            getWaitLine (const Node* node) const
            {
                return node->tree->getModule () != SYSTEM_MODULE && canWait (node)
                           ? "lv::waitsAt (" + lineOf (node) + ")"
                           : "";
            }

            void
            emitWaitLine (const Node* node)
            {
                const std::string text = getWaitLine (node);
                if (!text.empty ())
                {
                    line (text + ";");
                }
            }

            void
            emitStatement (const Node* node)
            {
                markLine (node);
                if (!node->isAdded)
                {
                    emitReach (node, CoveragePoint::Statement);
                }
                if (hasNoOthers (node))
                {
                    emitWaitLine (node);
                }
                switch (node->kind)
                {
                    case NodeKind::Let:
                        emitLet (node);
                        if (node->symbol->isLent)
                        {
                            // C++ frees it at the end of its block, before the tasks are finished
                            line ("lv::TasksGuard " + unique ("guard") + " (" + m_tasks.back () +
                                  ");");
                        }
                        for (const Node* name : getHandedOver (node))
                        {
                            if (name->symbol->isOwner)
                            {
                                line (m_releasing.at (name->symbol) + ".dismiss ();");
                            }
                        }
                        break;
                    case NodeKind::Assign:
                        emitAssign (node);
                        break;
                    case NodeKind::CallStatement:
                        emitLost (node);
                        line (value (node->firstChild) + ";");
                        break;
                    case NodeKind::Return:
                        emitNewCheck (node);
                        if (node->firstChild != nullptr && keepsResult ())
                        {
                            emitResult (node);
                            break;
                        }
                        line (node->firstChild == nullptr ? "return;"
                              : node->firstChild->isMarked
                                  ? "return " + place (node->firstChild) + ";"
                                  : "return " + moved (node->firstChild) + ";");
                        break;
                    case NodeKind::Throw:
                        // C++ would only copy the part that the name shows
                        line (node->isRethrown ? "throw;" : throwNew (node));
                        break;
                    case NodeKind::Break:
                        line ("break;");
                        break;
                    case NodeKind::Continue:
                        line ("continue;");
                        break;
                    case NodeKind::If:
                        emitIf (node);
                        break;
                    case NodeKind::Switch:
                        emitSwitch (node);
                        break;
                    case NodeKind::For:
                        emitFor (node);
                        break;
                    case NodeKind::Count:
                        emitCount (node);
                        break;
                    case NodeKind::While:
                        emitWhile (node);
                        break;
                    case NodeKind::HandOver:
                        emitHandOver (node);
                        break;
                    case NodeKind::Join:
                        // only the last one tells of errors, when all is released
                        line (m_tasks.back () + (node->isAdded ? ".wait ();" : ".finish ();"));
                        break;
                    case NodeKind::Try:
                        emitTry (node);
                        break;
                    case NodeKind::Block:
                        emitInnerBlock (node);
                        break;
                    default:
                        break;
                }
            }

            const Node* m_checkedNew = nullptr; // what a constructor returns, already checked

            /**
             * Checks the object that a constructor returns, if it has changed what the invariants
             * read. It is a statement of its own, so that C++ still moves the object out.
             */
            void
            emitNewCheck (const Node* node)
            {
                const Node* object = node->firstChild;
                if (!node->isAdded || object == nullptr || !object->isWholeObject)
                {
                    return;
                }
                const std::string checks = checkInvariants (m_owner, object->keepsInvariant);
                if (!checks.empty ())
                {
                    line (checks + ";");
                }
                m_checkedNew = object;
            }

            /**
             * Before the object that a constructor did not get to return is released: if it does
             * not keep its invariants, 'release' has to know that.
             */
            void
            emitLost (const Node* node)
            {
                const Node* object = node->isAdded && node->firstChild->kind == NodeKind::Call
                                         ? node->firstChild->firstChild->next
                                         : nullptr;
                if (object != nullptr && object->isAskedIfReleased && !m_isInRelease)
                {
                    line ("lv::markBroken (lv::object (v_this), [&] { " +
                          checkInvariants (m_owner, false) + "; });");
                }
            }

            std::map<const Symbol*, std::string> m_locks; // what holds each lock

            void
            emitLet (const Node* node)
            {
                const Symbol* symbol = node->symbol;
                if (node->lastChild->kind == NodeKind::Locked)
                {
                    const Node* shared = node->lastChild->firstChild;
                    const std::string lock = m_locks[symbol] = unique ("lock");
                    const std::string type = typeOf (shared->type);
                    line ("const " + type + "& shared_" + lock + " = " + value (shared) + ";");
                    if (isVersion (node->lastChild))
                    {
                        return; // it gets one when the block has all locks
                    }
                    if (isPublishedType (shared->type))
                    {
                        line ("lv::PublishingLock<" + typeOf (symbol->type) + "> " + lock +
                              " (shared_" + lock + ".monitor);");
                        return; // who changes it gets a copy after the 'when'
                    }
                    line ((node->isConst ? "lv::Locked " : "lv::ChangingLock ") + lock +
                          " (shared_" + lock + ".monitor" + (node->isConst ? ", true" : "") + ");");
                    // who has the lock can change it, and no object of this class is 'const' in C++
                    line (typeOf (symbol->type) + "& v_" + symbol->name + " = const_cast<" + type +
                          "&> (shared_" + lock + ").f_content;");
                    line ("(void)v_" + symbol->name + ";");
                    return;
                }
                if (node->lastChild->kind == NodeKind::Start)
                {
                    line ("lv::NamedTask<" + typeOf (symbol->type->element) + "> v_" +
                          symbol->name + " (" + startTask (node->lastChild, true) + ");");
                    return;
                }
                if (symbol->isElement)
                {
                    line (placeTypeOf (symbol->type) + "& v_" + symbol->name + " = " +
                          value (node->lastChild) + ";");
                    line ("(void)v_" + symbol->name + ";");
                    return;
                }
                if (isLater (symbol))
                {
                    std::string type = typeOf (symbol->type);
                    line ("lv::Later<" + type + "> later_" + symbol->name + ";");
                    line (type + "& v_" + symbol->name + " = later_" + symbol->name + ".value;");
                    line ("(void)v_" + symbol->name + ";");
                    return;
                }
                bool isReference = isReferenceInCpp (node);
                line ((symbol->isMutable || symbol->isHandedOver || symbol->isOwner ||
                               (holdsContext (symbol->type) && !isReference)
                           ? ""
                           : "const ") +
                      (isReference ? placeTypeOf (symbol->type) : typeOf (symbol->type)) +
                      (isReference ? "&" : "") + " v_" + symbol->name + " = " +
                      value (node->lastChild, symbol->type) + ";");
            }

            /** What a 'transaction' sets: a value that it has made, or the variable that gets it.
             */
            void
            emitCompletion (const Node* node)
            {
                const Symbol* symbol = node->firstChild->symbol;
                const Node* source = node->lastChild;
                bool isMade = source->kind == NodeKind::Name && source->symbol->node->isAdded &&
                              isLater (source->symbol);
                std::string text = isMade ? "std::move (v_" + source->symbol->name + ")"
                                   : holdsContext (symbol->type) ? moved (source)
                                                                 : value (source, symbol->type);
                if (symbol->node->isAdded)
                {
                    emitReach (node, CoveragePoint::Statement); // a line of 'complete'
                }
                if (!isLater (symbol) && holdsContext (symbol->type))
                {
                    line ("lv::replace (v_" + symbol->name + ", " + text + ");");
                    return;
                }
                line (isLater (symbol) ? "later_" + symbol->name + ".set (" + text + ");"
                                       : "v_" + symbol->name + " = " + text + ";");
                if (symbol->isOwner && !symbol->node->isAdded)
                {
                    line ("later_" + symbol->name + ".own ();");
                }
            }

            /** Neither can fail: a copy gets its owner, or the last owner gets it. */
            void
            emitHandOver (const Node* node)
            {
                const Symbol* copy = node->firstChild->symbol;
                if (node->firstChild == node->lastChild)
                {
                    line (m_releasing.at (copy) + ".dismiss ();");
                    return;
                }
                line (m_releasing.at (node->lastChild->symbol) + ".dismiss ();");
                line ("later_" + copy->name + ".own ();");
            }

            void
            emitAssign (const Node* node)
            {
                const Node* target = node->firstChild;
                const Node* source = node->lastChild;
                std::string_view op = node->lexeme.text;
                if (node->isAdded)
                {
                    emitCompletion (node);
                    return;
                }
                if (holdsContext (target->type))
                {
                    // all that making the new one needed of the old one is gone before that
                    open ();
                    std::string name = unique ("value");
                    line (typeOf (target->type) + " " + name + " = " + moved (source) + ";");
                    line ("lv::replace (" + place (target) + ", std::move (" + name + "));");
                    close ();
                    return;
                }
                // the value first, and the place only once
                open ();
                std::string name = unique ("value");
                bool isMoved = holdsPointers (target->type);
                // how many bits to shift can have a type of its own
                const Type* type = op == "<<=" || op == ">>=" ? source->type : target->type;
                line ((isMoved ? "" : "const ") + typeOf (type) + " " + name + " = " +
                      value (source, type) + ";");
                if (op == "=")
                {
                    line (place (target) + " = " + (isMoved ? "std::move (" + name + ")" : name) +
                          ";");
                }
                else
                {
                    line ("auto& target = " + place (target) + ";");
                    line ("target = " +
                          arithmetic (getOperator (node), target->type, "target", name, node) +
                          ";");
                }
                close ();
            }

            void
            emitIf (const Node* node)
            {
                const Node* body = node->firstChild->next;
                emitWaitLine (node->firstChild);
                line ("if (" + value (node->firstChild) + ")");
                if (node->isAdded)
                {
                    emitBlock (body->firstChild);
                    if (body->next != nullptr)
                    {
                        line ("else");
                        open ();
                        emitStatements (body->next->kind == NodeKind::If ? body->next
                                                                         : body->next->firstChild);
                        close ();
                    }
                    return;
                }
                emitBranch (node, CoveragePoint::True, body->firstChild);
                if (body->next == nullptr)
                {
                    if (m_covered != nullptr)
                    {
                        line ("else");
                        emitBranch (node, CoveragePoint::False, nullptr);
                    }
                    return;
                }
                line ("else");
                if (body->next->kind == NodeKind::If)
                {
                    open ();
                    emitReach (node, CoveragePoint::False);
                    emitReach (body->next, CoveragePoint::Statement);
                    emitIf (body->next);
                    close ();
                }
                else
                {
                    emitBranch (node, CoveragePoint::False, body->next->firstChild);
                }
            }

            // the invariants hold before each round, and after the last one
            void
            emitInvariants (const Node* invariants)
            {
                for (const Node* node = invariants->firstChild; node != nullptr; node = node->next)
                {
                    emitCheck (node);
                }
            }

            void
            emitFor (const Node* node)
            {
                const Node* values = node->firstChild->next;
                const Node* invariants = values->next;
                std::string cppValues = unique ("values");
                std::string cppIndex = unique ("index");
                bool isMutable = node->symbol->isMutable;
                std::string variable = (isMutable ? placeTypeOf (node->symbol->type) + "&"
                                                  : parameterTypeOf (node->symbol->type)) +
                                       " v_" + node->symbol->name;
                open ();
                bool isNamed = !values->type->is (TypeKind::Range) && getRoot (values) != nullptr;
                emitWaitLine (values);
                line (std::string (isNamed ? "const auto& " : "const auto ") + cppValues + " = " +
                      value (values) + ";");
                if (isParallel (node))
                {
                    // each part is a task with its own memory
                    const std::string first = unique ("first");
                    const std::string end = unique ("end");
                    const std::string own = context (m_context);
                    line ("lv::runRounds (" + lineOf (node) + ", " + cppValues + ".length (), " +
                          "[&] (lv::Context& " + own + ", std::int64_t " + first +
                          ", std::int64_t " + end + ")");
                    open ();
                    line ("(void)" + own + ";");
                    line ("for (std::int64_t " + cppIndex + " = " + first + "; " + cppIndex +
                          " < " + end + "; ++" + cppIndex + ")");
                    open ();
                    m_loops.push_back (Loop{nullptr, cppValues, cppIndex});
                    line (variable + " = " + cppValues + ".proved (" + cppIndex + ");");
                    line ("(void)v_" + node->symbol->name + ";");
                    emitBlock (node->lastChild->firstChild);
                    m_loops.pop_back ();
                    close ();
                    close ();
                    line (");");
                    close ();
                    return;
                }
                line ("for (std::int64_t " + cppIndex + " = 0;; ++" + cppIndex + ")");
                open ();
                m_loops.push_back (
                    Loop{values->kind == NodeKind::Name ? values->symbol : nullptr, cppValues,
                         cppIndex});
                std::string declaration = variable + " = " + cppValues +
                                          (isMutable ? ".proved (" : ".get (") + cppIndex + ");";
                emitInvariants (invariants);
                line ("if (" + cppValues + ".isEnd (" + cppIndex + "))");
                open ();
                line ("break;");
                close ();
                line (declaration);
                line ("(void)v_" + node->symbol->name + ";");
                emitBlock (node->lastChild->firstChild);
                m_loops.pop_back ();
                close ();
                close ();
            }

            // the 'for' of C++, so 'continue' goes on with the step there too
            void
            emitCount (const Node* node)
            {
                const Node* start = node->firstChild->next;
                const Node* condition = start->next;
                const Node* step = condition->next;
                const Type* type = start->symbol->type;
                std::string variable = "v_" + start->symbol->name;
                std::string_view op = step->lexeme.text;
                // how many bits to shift can have a type of its own
                const Type* by = op == "<<=" || op == ">>=" ? step->lastChild->type : type;
                std::string next = value (step->lastChild, by);
                if (op != "=")
                {
                    // the value first, since it can change the variable
                    std::string name = unique ("value");
                    next = "[&] () { const " + typeOf (by) + " " + name + " = " + next +
                           "; return " +
                           arithmetic (getOperator (step), type, variable, name, step) + "; }()";
                }
                const std::string wait = getWaitLine (step);
                next = wait.empty () ? next : "(" + wait + ", " + next + ")";
                open ();
                emitWaitLine (start);
                emitLet (start);
                line ("for (;; " + variable + " = " + next + ")");
                open ();
                emitInvariants (step->next);
                emitWaitLine (condition);
                line ("if (!(" + value (condition) + "))");
                open ();
                line ("break;");
                close ();
                emitBlock (node->lastChild->firstChild);
                close ();
                close ();
            }

            void
            emitWhile (const Node* node)
            {
                const Node* condition = node->firstChild->next;
                line ("for (;;)");
                open ();
                emitInvariants (condition->next);
                emitWaitLine (condition);
                line ("if (!(" + value (condition) + "))");
                open ();
                line ("break;");
                close ();
                emitBlock (node->lastChild->firstChild);
                close ();
            }

            std::map<const Symbol*, std::string>
                m_releasing; // the C++ names that release each owner

            /** Whether something runs between making a result and giving it to the caller. */
            bool
            keepsResult () const
            {
                return !m_isReference && !m_result->is (TypeKind::Nothing) && !m_slots.empty ();
            }

            static bool
            hasReturn (const Node* node)
            {
                if (node->kind == NodeKind::Return)
                {
                    return true;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (hasReturn (child))
                    {
                        return true;
                    }
                }
                return false;
            }

            /** What releases an object that has no name yet, or nothing. */
            static std::string
            releaseOf (const Type* type, const std::string& object)
            {
                return type->is (TypeKind::Class) && type->symbol->release != nullptr
                           ? nameOf (type->symbol->release) + " (" + object + ");"
                           : "";
            }

            /** A value. A Context<T> that has a name is not copied, and its variable is empty then.
             */
            std::string
            moved (const Node* node)
            {
                const bool isMoved = holdsContext (node->type) && node->kind == NodeKind::Name;
                return isMoved ? "std::move (" + value (node) + ")" : value (node);
            }

            /**
             * Returns a value, after all that has to be cleaned up. If that ends with an error,
             * the result is still a variable, which is freed, and released if it has to be. Making
             * it can throw too, so it comes before anything is handed over.
             */
            void
            emitResult (const Node* node)
            {
                std::string name = unique ("result");
                open ();
                line (typeOf (m_result) + " " + name + " = " + moved (node->firstChild) + ";");
                for (const Node* owner : getHandedOver (node))
                {
                    if (owner->symbol->isOwner)
                    {
                        line (m_releasing.at (owner->symbol) + ".dismiss ();");
                    }
                }
                emitLeaving (name);
                close ();
            }

            /**
             * Gives a result to the block around, or to the caller. Leaving a block frees its
             * variables, so only then what is around it is cleaned up.
             */
            void
            emitLeaving (const std::string& result)
            {
                if (m_slots.empty ())
                {
                    line ("return std::move (" + result + ");");
                    return;
                }
                line (m_slots.back () + ".emplace (std::move (" + result + "));");
                line ("goto leave_" + m_slots.back () + ";");
            }

            /**
             * Writes a block that ends before anything around it is cleaned up. Its result waits
             * in a variable outside of it, a slot, until the cleanup of this block has run too.
             */
            template <class Write>
            void
            emitEnding (const Node* body, const std::string& cleanup, Write write)
            {
                bool hasResult =
                    !m_isReference && !m_result->is (TypeKind::Nothing) && hasReturn (body);
                if (!hasResult || (cleanup.empty () && m_slots.empty ()))
                {
                    write ();
                    return;
                }
                std::string slot = unique ("slot");
                open ();
                line ("std::optional<" + typeOf (m_result) + "> " + slot + ";");
                m_slots.push_back (slot);
                write ();
                m_slots.pop_back ();
                line ("leave_" + slot + ":");
                line ("if (" + slot + ".has_value ())");
                open ();
                std::string result = "(*" + slot + ")";
                if (!cleanup.empty ())
                {
                    emitCleanup (cleanup, releaseOf (m_result, result));
                }
                emitLeaving (result);
                close ();
                close ();
            }

            /** Cleans up while there is a result, which is released if the caller cannot get it. */
            void
            emitCleanup (const std::string& cleanup, const std::string& releasing)
            {
                if (releasing.empty ())
                {
                    line (cleanup + ".run ();");
                    return;
                }
                line ("try");
                open ();
                line (cleanup + ".run ();");
                close ();
                line ("catch (...)");
                open ();
                line (releasing);
                line ("throw;");
                close ();
            }

            void
            emitTry (const Node* node)
            {
                const Node* last = node->lastChild;
                if (last->kind != NodeKind::Finally)
                {
                    emitCatches (node);
                    return;
                }
                open ();
                if (isTasks (node))
                {
                    m_tasks.push_back (unique ("tasks"));
                    const Node* limit = last->firstChild->firstChild->firstChild;
                    if (limit != nullptr)
                    {
                        emitWaitLine (limit);
                    }
                    line ("lv::Tasks " + m_tasks.back () + " (" + lineOf (node) +
                          (limit == nullptr
                               ? ""
                               : ", std::chrono::nanoseconds (" + value (limit) + ".f_length)") +
                          ");");
                }
                std::string cleanup = unique ("cleanup");
                if (node->symbol != nullptr)
                {
                    m_releasing[node->symbol] = cleanup;
                }
                line ("auto " + cleanup + " = lv::finally ([&] ()");
                open ();
                if (!node->isAdded && canWait (last))
                {
                    line ("const lv::Protected " + unique ("whole") + ";");
                }
                emitStatements (last->firstChild->firstChild);
                close (");");
                emitEnding (node, cleanup, [&] { emitCleanedUp (node, cleanup); });
                if (isTasks (node))
                {
                    m_tasks.pop_back ();
                }
                close ();
            }

            std::vector<std::string> m_tasks; // the objects of the 'tasks' blocks around this

            /**
             * Starts a task. A lambda evaluates the arguments in the context of the task, and gives
             * another one that has them and makes the call.
             */
            std::string
            startTask (const Node* node, bool isNamed)
            {
                const Node* call = node->firstChild;
                const Symbol* function = call->symbol;
                const std::string own = context (m_context);
                const bool canChange = canReplaceTexts (function);
                std::string statements = "(void)" + own + "; ";
                std::vector<std::string> kept;
                std::vector<std::string> arguments;
                std::vector<std::string> elements;
                const Node* child = call->firstChild->next;
                for (const Symbol* parameter : function->parameters)
                {
                    const Node* argument = valueOf (child);
                    child = child->next;
                    const std::string name = "a" + std::to_string (kept.size ());
                    const Type* type = parameter->type;
                    bool isPlace = getRoot (argument) != nullptr && !isSliceCall (argument) &&
                                   (argument->kind != NodeKind::Name ||
                                    argument->symbol->kind != SymbolKind::Constant);
                    bool isCopied = !isLarge (type) && (!holdsPointers (type) || canChange);
                    bool isSame = argument->type == type || isOpen (type);
                    if (isPlace && (parameter->isMutable || (!isCopied && isSame)))
                    {
                        // the task refers to something that is there until its end
                        statements += "auto* " + name + " = std::addressof (" +
                                      (parameter->isMutable ? place (argument) : value (argument)) +
                                      "); ";
                        kept.push_back (name);
                        arguments.push_back ("*" + name);
                        if (parameter->isMutable && argument->kind == NodeKind::Index)
                        {
                            elements.push_back (name);
                        }
                        continue;
                    }
                    statements += typeOf (isOpen (type) ? argument->type : type) + " " + name +
                                  " = " + this->argument (argument, type) + "; ";
                    kept.push_back (name + " = std::move (" + name + ")");
                    arguments.push_back (name);
                }
                // no task gets what a link leads to for changes, so there are no links to compare
                if (elements.size () > 1 && !call->isProved)
                {
                    statements +=
                        "lv::checkSeparate ({" + join (elements) + "}, " + lineOf (call) + "); ";
                }
                bool isKnown = call->keepsRequired && hasTwoEntries (function);
                const std::string result = typeOf (node->type->element);
                return m_tasks.back () + ".start<" + result + "> (" + lineOf (node) +
                       ", [&] (lv::Context& " + own + ") { " + statements + "return [" +
                       join (kept) + "] () mutable -> " + result + " { return " +
                       nameOf (function) + (isKnown ? KNOWN : "") + " (" + join (arguments) +
                       "); }; }, " + (isNamed ? "true" : "false") + ")";
            }

            /** The blocks before the finally block. */
            void
            emitCleanedUp (const Node* node, const std::string& cleanup)
            {
                line ("try");
                open ();
                emitCatches (node);
                close ();
                // an exception or an error goes on after the finally block, unless that has an
                // error
                line ("catch (...)");
                open ();
                if (startsWithJoin (node->lastChild))
                {
                    line (m_tasks.back () + ".leave ();");
                }
                line (cleanup + ".run ();");
                line ("throw;");
                close ();
            }

            /** The block of a try statement and what catches its exceptions, without the finally
             * block. */
            void
            emitCatches (const Node* node)
            {
                const Node* handler = node->firstChild->next;
                if (handler->kind != NodeKind::Catch)
                {
                    emitBlock (node->firstChild->firstChild);
                    return;
                }
                if (keepsErrors (node))
                {
                    emitEnding (node->firstChild, "", [&] { emitTryBlock (node); });
                    return;
                }
                emitTryBlock (node);
            }

            /**
             * Says for each kind who gets to know the message. C++ takes the first 'catch' that
             * fits, so that one is written last.
             */
            void
            emitQuietScopes (const Node* handler)
            {
                if (handler == nullptr || handler->kind != NodeKind::Catch)
                {
                    return;
                }
                emitQuietScopes (handler->next);
                if (!catchesErrors (handler))
                {
                    return;
                }
                const Symbol* symbol = handler->firstChild->symbol;
                bool isAny = getErrorKinds (symbol) == ALL_ERRORS;
                line ("lv::QuietScope " + unique ("quiet") +
                      " (lv::Report::" + (handler->symbol != nullptr ? "Keep" : "Nobody") +
                      (isAny ? "" : ", " + getErrorClass (symbol) + "::kind") + ");");
            }

            void
            emitTryBlock (const Node* node)
            {
                const Node* handler = node->firstChild->next;
                // a stop goes on through the 'catch', and so does an error that takes its place
                std::string stop =
                    keepsErrors (node) && canWait (node->firstChild) ? unique ("stop") : "";
                if (!stop.empty ())
                {
                    open ();
                    line ("const std::size_t " + stop + " = lv::stopping ().stop;");
                }
                line ("try");
                open ();
                if (keepsErrors (node))
                {
                    emitQuietScopes (handler);
                }
                emitStatements (node->firstChild->firstChild);
                close ();
                // a 'return' in a 'catch' is not in the block any more
                bool isOwn = keepsErrors (node) && keepsResult () && hasReturn (node->firstChild);
                std::string slot = isOwn ? m_slots.back () : "";
                if (isOwn)
                {
                    m_slots.pop_back ();
                }
                for (; handler != nullptr && handler->kind == NodeKind::Catch;
                     handler = handler->next)
                {
                    const Node* exception = handler->firstChild;
                    if (catchesErrors (handler))
                    {
                        emitErrorHandler (handler, stop);
                        continue;
                    }
                    std::string name = handler->symbol == nullptr
                                           ? ""
                                           : " v_" + handler->symbol->name;
                    line ("catch (const S_" + getId (exception->symbol->name) + "&" + name + ")");
                    open ();
                    if (!handler->isAdded)
                    {
                        emitReach (handler, CoveragePoint::Statement);
                    }
                    emitStatements (exception->next->firstChild);
                    close ();
                }
                if (isOwn)
                {
                    m_slots.push_back (slot);
                }
                if (!stop.empty ())
                {
                    close ();
                }
            }

            void
            emitErrorHandler (const Node* handler, const std::string& stop)
            {
                std::string error = unique ("error");
                const Symbol* symbol = handler->firstChild->symbol;
                line ("catch (const " + getErrorClass (symbol) + "& " + error + ")");
                open ();
                line ("(void)" + error + ";");
                if (!stop.empty ())
                {
                    line ("if (lv::isPassedByStop (" + stop + "))");
                    open ();
                    line ("throw;");
                    close ();
                }
                if (handler->symbol != nullptr)
                {
                    std::string name = "v_" + handler->symbol->name;
                    line ("const S_" + getId (symbol->name) + " " + name + " = " + "lv::caught (" +
                          makeFlat (symbol,
                                    {"lv::messageOf (" + error + ", " + context (m_context) + ")",
                                     "lv::fileOf (" + error + ")", error + ".line"}) +
                          ", " + error + ");");
                    line ("(void)" + name + ";");
                }
                if (!handler->isAdded)
                {
                    emitReach (handler, CoveragePoint::Statement);
                }
                emitStatements (handler->lastChild->firstChild);
                close ();
            }

            void
            emitInnerBlock (const Node* node)
            {
                const Node* annotations = node->firstChild;
                const Node* context = nullptr;
                for (const Node* mark = annotations->firstChild; mark != nullptr;
                     mark = mark->next)
                {
                    if (mark->lexeme.text == "context")
                    {
                        context = mark;
                    }
                }
                if (context != nullptr)
                {
                    emitEnding (node, "", [&] { emitContextBlock (node, context); });
                    return;
                }
                emitContextBlock (node, nullptr);
            }

            void
            emitContextBlock (const Node* node, const Node* context)
            {
                const Node* annotations = node->firstChild;
                open ();
                const Node* named = context != nullptr ? getNamedContext (context) : nullptr;
                if (named != nullptr)
                {
                    ++m_context;
                    const std::string number = std::to_string (m_context);
                    line ("lv::Context& context" + number + " = " + place (named) + ".context ();");
                    line ("lv::NamedScope scope" + number + " (context" + number + ");");
                    emitStatements (annotations->next); // it stays when its variables end
                    --m_context;
                    close ();
                    return;
                }
                if (context != nullptr)
                {
                    std::string limit = "0";
                    if (context->firstChild != nullptr)
                    {
                        limit = getBytes (context->firstChild->firstChild->lexeme.text);
                    }
                    ++m_context;
                    std::string number = std::to_string (m_context);
                    line ("lv::ContextScope scope" + number + " (" + limit + ");");
                    line ("lv::Context& context" + number + " = scope" + number + ".context;");
                    line ("(void)context" + number + ";");
                }
                emitStatements (annotations->next, context != nullptr);
                m_context -= context != nullptr;
                close ();
            }

            static std::string
            getBytes (std::string_view size)
            {
                std::string number (size.substr (0, size.size () - 2));
                std::string_view unit = size.substr (size.size () - 2);
                int shift = unit == "KB" ? 10 : unit == "MB" ? 20 : 30;
                return "std::size_t (" + number + "u) << " + std::to_string (shift);
            }

            ////////////////////////////////////////////////////////////////////
            // Expressions
            ////////////////////////////////////////////////////////////////////

            static std::string
            context (int depth)
            {
                return depth == STATIC_REGION ? "lv::global ()"
                                              : "context" + std::to_string (depth);
            }

            /** A value of a type, which wraps one that is never missing in an optional. */
            std::string
            value (const Node* node, const Type* type)
            {
                std::string result = value (node);
                return node->type == type ? result : typeOf (type) + " (" + result + ")";
            }

            /** The same for a parameter, which only refers to an object that somebody else has. */
            std::string
            argument (const Node* node, const Type* type)
            {
                return isOpen (type) ? value (node) : value (node, type);
            }

            /** The object that has a field, which can be in a box. */
            static std::string
            objectOf (const Node* node, const std::string& text)
            {
                return isOpen (node->type) ? "lv::object (" + text + ")" : text;
            }

            /** A place that can be changed. */
            std::string
            place (const Node* node)
            {
                switch (node->kind)
                {
                    case NodeKind::Member:
                        return objectOf (node->firstChild, place (node->firstChild)) + ".f_" +
                               std::string (node->lexeme.text);
                    case NodeKind::Index:
                        return place (node->firstChild) + element (node);
                    case NodeKind::Call:
                        return value (node); // what a function hands out
                    default:
                        return node->symbol->maker != nullptr || node->isWholeObject ||
                                       node->isAskedIfReleased
                                   ? name (node)
                                   : "v_" + node->symbol->name;
                }
            }

            std::string
            element (const Node* node)
            {
                std::string index = value (node->lastChild);
                return node->isProved ? ".proved (" + index + ")"
                                      : ".at (" + index + ", " + lineOf (node) + ")";
            }

            std::string
            index (const Node* node)
            {
                std::string object = value (node->firstChild);
                if (!node->firstChild->type->is (TypeKind::Str))
                {
                    return object + element (node);
                }
                return inOrder ({{node->firstChild, object},
                                 {node->lastChild, value (node->lastChild)}},
                                [&] (const std::vector<std::string>& texts)
                                {
                                    return node->isProved
                                               ? "std::uint8_t (" + texts[0] + "[std::size_t (" +
                                                     texts[1] + ")])"
                                               : "lv::byteAt (" + join (texts) + ", " +
                                                     lineOf (node) + ")";
                                });
            }

            /** A part of an expression, as C++. */
            struct Operand
            {
                const Node* node;
                std::string text;
                bool isPlace = false; // that a function changes
                bool isNew = false;   // an object without a name, which a function changes
            };

            /** Whether it does not matter when a value is evaluated: it checks and calls nothing. */
            static bool
            isSimple (const Node* node)
            {
                switch (node->kind)
                {
                    case NodeKind::Number:
                    case NodeKind::Character:
                    case NodeKind::String:
                    case NodeKind::True:
                    case NodeKind::False:
                    case NodeKind::None:
                        return true;
                    case NodeKind::Name:
                        return node->symbol->kind == SymbolKind::Variable &&
                               node->symbol->maker == nullptr;
                    case NodeKind::Argument:
                    case NodeKind::Member:
                        return isSimple (node->firstChild);
                    default:
                        return false;
                }
            }

            std::unordered_map<const Node*, bool> m_hasGet; // so each node is only looked at once

            bool
            hasGet (const Node* node)
            {
                if (m_tasks.empty ())
                {
                    return false;
                }
                auto known = m_hasGet.find (node);
                if (known != m_hasGet.end ())
                {
                    return known->second;
                }
                bool found = node->kind == NodeKind::Get;
                for (const Node* child = node->firstChild; child != nullptr && !found;
                     child = child->next)
                {
                    found = hasGet (child);
                }
                m_hasGet[node] = found;
                return found;
            }

            /**
             * Writes an expression whose operands are evaluated from left to right, each once. C++
             * leaves their order open, but a check can be proved by one that comes before it.
             *
             * @param   write
             *          gives the expression for the texts of the operands
             * @param   isNamed
             *          whether the expression uses an operand more than once
             * @param   isReference
             *          whether its value is a part of an operand
             */
            template <class Write>
            std::string
            inOrder (std::vector<Operand> operands, Write write, bool isNamed = false,
                     bool isReference = false)
            {
                int count = 0;
                for (const Operand& operand : operands)
                {
                    // even a name after it has to wait for the end of the task
                    count += hasGet (operand.node) ? 2 : !isSimple (operand.node);
                }
                std::string statements;
                std::vector<std::string> texts;
                for (const Operand& operand : operands)
                {
                    if ((count < 2 && !isNamed) || isSimple (operand.node))
                    {
                        texts.push_back (operand.isNew ? "lv::keep (" + operand.text + ")"
                                                       : operand.text);
                        continue;
                    }
                    std::string name = unique ("operand");
                    const char* type =
                        operand.isNew     ? "auto "
                        : operand.isPlace ? "auto& "
                        : (isLarge (operand.node->type) || holdsPointers (operand.node->type)) &&
                                getRoot (operand.node) != nullptr
                            ? "const auto& "
                            : "const auto ";
                    statements += type + name + " = " + operand.text + "; ";
                    texts.push_back (name);
                }
                std::string expression = write (texts);
                return statements.empty ()
                           ? expression
                           : std::string ("[&] () ") + (isReference ? "-> decltype (auto) " : "") +
                                 "{ " + statements + "return " + expression + "; }()";
            }

            static std::string
            join (const std::vector<std::string>& texts)
            {
                std::string result;
                for (const std::string& text : texts)
                {
                    result += (result.empty () ? "" : ", ") + text;
                }
                return result;
            }

            std::string
            value (const Node* node)
            {
                switch (node->kind)
                {
                    case NodeKind::Number:
                        return number (node, false);
                    case NodeKind::Character:
                        return typeOf (node->type) + " (" +
                               std::to_string (*getCharacter (node->lexeme.text)) + ")";
                    case NodeKind::String:
                        return string (node);
                    case NodeKind::True:
                        return "true";
                    case NodeKind::False:
                        return "false";
                    case NodeKind::None:
                        return node->type->is (TypeKind::None) ? "std::nullopt"
                                                               : typeOf (node->type) + " ()";
                    case NodeKind::Name:
                        return name (node);
                    case NodeKind::Array:
                        return array (node);
                    case NodeKind::Member:
                        return node->present ? "(*" + member (node) + ")" : member (node);
                    case NodeKind::Index:
                        return index (node);
                    case NodeKind::Unary:
                        return unary (node);
                    case NodeKind::Binary:
                        return binary (node);
                    case NodeKind::Compare:
                        return compare (node);
                    case NodeKind::MustRelease:
                        return "later_" + node->symbol->name + ".mustRelease ()";
                    case NodeKind::Conditional:
                    {
                        const Node* first = node->firstChild->next;
                        // one after the other, so that the places have the same numbers everywhere
                        std::string condition = value (node->firstChild);
                        std::string isTrue = branchValue (node, CoveragePoint::True, first);
                        std::string isFalse =
                            branchValue (node, CoveragePoint::False, node->lastChild);
                        std::string text = "(" + condition + " ? " + isTrue + " : " + isFalse + ")";
                        // a text of its own, since C++ would give a reference to one of the two
                        return holdsPointers (node->type) ? typeOf (node->type) + " " + text : text;
                    }
                    case NodeKind::Range:
                        return typeOf (node->type) + "{" + value (node->firstChild) + ", " +
                               value (node->lastChild) + ", " +
                               (node->lexeme.text == "<=" ? "true" : "false") + "}";
                    case NodeKind::ForAll:
                    case NodeKind::Exists:
                        return quantifier (node);
                    case NodeKind::Argument:
                        return value (node->firstChild);
                    case NodeKind::Call:
                        return call (node);
                    case NodeKind::Start:
                        return startTask (node, false);
                    case NodeKind::Get:
                        return "v_" + node->symbol->name + ".get ()";
                    case NodeKind::Stop:
                        return "v_" + node->symbol->name + ".stop ()";
                    default:
                        return "";
                }
            }

            static std::string
            number (const Node* node, bool isNegative)
            {
                std::string digits;
                for (char c : node->lexeme.text)
                {
                    if (c != '_')
                    {
                        digits += c;
                    }
                }
                std::string type = typeOf (node->type);
                if (node->type->is (TypeKind::Float))
                {
                    if (digits.find ('.') == std::string::npos)
                    {
                        digits += ".0";
                    }
                    std::string sign = isNegative ? "-" : "";
                    if (node->type->bits == 16)
                    {
                        // C++ has no such literals
                        std::uint16_t bits = *roundNumber (digits, node->type);
                        return type + "::ofBits (" +
                               std::to_string (bits | (isNegative ? 0x8000 : 0)) + ")";
                    }
                    return type + " (" + sign + digits + (node->type->bits == 32 ? "f" : "") + ")";
                }
                // a leading 0 would make it octal in C++
                if (digits.compare (0, 2, "0x") != 0)
                {
                    std::size_t first = digits.find_first_not_of ('0');
                    digits = first == std::string::npos ? "0" : digits.substr (first);
                }
                // -128 is one number here, but 128 with a sign in C++, which i8 cannot hold
                return isNegative ? type + " (0 - " + digits + "ull)" : type + " (" + digits + "ull)";
            }

            static std::string
            string (const Node* node)
            {
                std::string bytes = levain::getBytes (node);
                return "lv::Str (" + quote (bytes) + ", " + std::to_string (bytes.size ()) + ")";
            }

            std::string
            name (const Node* node)
            {
                if (node->symbol->kind == SymbolKind::EnumValue)
                {
                    return literal (node->symbol->number, node->type);
                }
                if (node->symbol->kind == SymbolKind::Constant && node->symbol->owner == nullptr)
                {
                    return value (node->symbol->node->lastChild); // what a template got for it
                }
                if (node->symbol->kind == SymbolKind::Constant)
                {
                    return nameOf (node->symbol) + " ()";
                }
                if (node->symbol->maker != nullptr)
                {
                    return nameOfSingleton (node->symbol->maker) + " ()";
                }
                std::string name = "v_" + node->symbol->name;
                // whatever an error has left there, the object can be whole again
                std::string mend = m_isInRelease &&
                                           (node->isAskedIfReleased || node->isWholeObject) &&
                                           !checkAll (m_owner).empty ()
                                       ? "lv::mend (v_this, [&] { " + checkAll (m_owner) + "; })"
                                       : "";
                if (node->isAskedIfReleased && !mend.empty ())
                {
                    return "(" + mend + ", " + name + ")";
                }
                if (node->isWholeObject && node != m_checkedNew)
                {
                    std::string checks = checkInvariants (m_owner, node->keepsInvariant);
                    checks += (checks.empty () || mend.empty () ? "" : ", ") + mend;
                    return checks.empty () ? name : "(" + checks + ", " + name + ")";
                }
                name = node->present ? "(*" + name + ")" : name;
                return node->isLastUse ? "std::move (" + name + ")" : movedOut (node, name);
            }

            /** What a constructor has for a field goes into the object, without a copy. */
            static std::string
            movedOut (const Node* node, const std::string& name)
            {
                return node->isMovedOut && !isPlain (node->type) ? "std::move (" + name + ")"
                                                                 : name;
            }

            std::string
            array (const Node* node)
            {
                std::string element = typeOf (node->type->element);
                if (isFixed (node->type))
                {
                    std::string elements;
                    for (const Node* child = node->firstChild; child != nullptr;
                         child = child->next)
                    {
                        elements +=
                            (elements.empty () ? "" : ", ") + value (child, node->type->element);
                    }
                    return typeOf (node->type) + "{{" + elements + "}}"; // braces keep the order
                }
                if (node->type->isCapped && node->firstChild == nullptr)
                {
                    return "lv::Capped<" + element + "> (" + context (node->context) + ", 0, 0)";
                }
                if (node->type->isCapped)
                {
                    return "lv::Capped<" + element + "> (" + elements (node, element) + ")";
                }
                return elements (node, element);
            }

            std::string
            elements (const Node* node, const std::string& element)
            {
                if (node->firstChild == nullptr)
                {
                    return "lv::Slice<" + element + "> (" + context (node->context) + ")";
                }
                std::string elements;
                bool isLiteral = true;
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    isLiteral = isLiteral && child->kind == NodeKind::String;
                    elements += (elements.empty () ? "" : ", ") +
                                value (child, node->type->element);
                }
                if (holdsPointers (node->type->element) && !isLiteral)
                {
                    return "lv::Array<" + element + "> {" + context (node->context) + ", " +
                           lineOf (node) + ", " + elements + "}.slice";
                }
                return "lv::array<" + element + "> (" + context (node->context) + ", {" + elements +
                       "}, " + lineOf (node) + ")";
            }

            std::string
            member (const Node* node)
            {
                std::string object = value (node->firstChild);
                if (node->firstChild->type->is (TypeKind::Class))
                {
                    return movedOut (node, objectOf (node->firstChild, object) + ".f_" +
                                               std::string (node->lexeme.text));
                }
                const Type* type = node->firstChild->type;
                if (type->is (TypeKind::Enum))
                {
                    return type->element == nullptr
                               ? "std::int64_t (" + object + ")"
                               : "index_" + getId (type->name) + " (" + object + ")";
                }
                if (node->lexeme.text == "capacity" || node->lexeme.text == "maxLength")
                {
                    return object + ".capacity ()";
                }
                return "lv::length (" + object + ")";
            }

            std::string
            unary (const Node* node)
            {
                const Node* operand = node->firstChild;
                if (node->lexeme.text == "not")
                {
                    return "(!" + value (operand) + ")";
                }
                if (node->lexeme.text == "~")
                {
                    return "static_cast<" + typeOf (node->type) + "> (~" + value (operand) + ")";
                }
                if (operand->kind == NodeKind::Number)
                {
                    return number (operand, true);
                }
                if (node->type->is (TypeKind::Float))
                {
                    return "(-" + value (operand) + ")";
                }
                if (node->isProved)
                {
                    return "static_cast<" + typeOf (node->type) + "> (-" + value (operand) + ")";
                }
                return "lv::negate (" + value (operand) + ", " + lineOf (node) + ")";
            }

            std::string
            arithmetic (std::string_view op, const Type* type, const std::string& left,
                        const std::string& right, const Node* node)
            {
                if (type->is (TypeKind::Float))
                {
                    return "(" + left + " " + std::string (op) + " " + right + ")";
                }
                if (op == "<<" || op == ">>")
                {
                    return std::string ("lv::") + (op == "<<" ? "shiftLeft" : "shiftRight") + "<" +
                           typeOf (type) + "> (" + left + ", " + right +
                           (node->isProved ? "" : ", " + lineOf (node)) + ")";
                }
                if (node->isProved && op == "%")
                {
                    // not with the operator of C++, which cannot divide the smallest number by -1
                    return "lv::remainder<" + typeOf (type) + "> (" + left + ", " + right + ")";
                }
                if (node->isProved || isBitOperator (op))
                {
                    return "static_cast<" + typeOf (type) + "> (" + left + " " + std::string (op) +
                           " " + right + ")";
                }
                const char* function = op == "+"   ? "add"
                                       : op == "-" ? "subtract"
                                       : op == "*" ? "multiply"
                                       : op == "/" ? "divide"
                                                   : "remainder";
                return std::string ("lv::") + function + "<" + typeOf (type) + "> (" + left + ", " +
                       right + ", " + lineOf (node) + ")";
            }

            std::string
            binary (const Node* node)
            {
                std::string_view op = node->lexeme.text;
                std::string left = value (node->firstChild);
                std::string right = value (node->lastChild);
                if (op == "and" || op == "or")
                {
                    return "(" + left + (op == "and" ? " && " : " || ") + right + ")";
                }
                return inOrder (
                    {{node->firstChild, left}, {node->lastChild, right}},
                    [&] (const std::vector<std::string>& texts)
                    {
                        return arithmetic (op, node->type, texts[0], texts[1], node);
                    });
            }

            std::string
            compare (const Node* node)
            {
                std::string left = value (node->firstChild);
                std::string right = value (node->lastChild);
                return inOrder (
                    {{node->firstChild, left}, {node->lastChild, right}},
                    [&] (const std::vector<std::string>& texts)
                    {
                        return "(" + texts[0] + " " + std::string (node->lexeme.text) + " " +
                               texts[1] + ")";
                    });
            }

            std::string
            quantifier (const Node* node)
            {
                std::string function = node->kind == NodeKind::ForAll ? "forAll" : "exists";
                return "lv::" + function + " (" + value (node->firstChild) + ", [&] (" +
                       parameterTypeOf (node->symbol->type) + " v_" + node->symbol->name +
                       ") { return " + value (node->lastChild) + "; })";
            }

            std::string
            call (const Node* node)
            {
                const Symbol* symbol = node->symbol;
                const Node* first = node->firstChild->next;
                if (symbol->kind == SymbolKind::Builtin)
                {
                    return builtin (node, first);
                }
                std::vector<Operand> operands;
                const std::vector<Symbol*>& parameters =
                    symbol->kind == SymbolKind::Class ? symbol->fields : symbol->parameters;
                std::vector<std::size_t> elements; // that the function changes
                bool canChange = symbol->kind == SymbolKind::Function && canReplaceTexts (symbol);
                const Node* child = first;
                for (const Symbol* parameter : parameters)
                {
                    const Node* argument =
                        child->kind == NodeKind::Argument ? child->firstChild : child;
                    bool isFunction = symbol->kind == SymbolKind::Function;
                    bool isNew = getRoot (argument) == nullptr;
                    bool isPlace = parameter->isMutable && (isFunction || parameter->isReference);
                    const bool isGiven =
                        !isFunction && !parameter->isReference && holdsContext (argument->type);
                    std::string text = isGiven             ? moved (argument)
                                       : isPlace && !isNew ? place (argument)
                                       : isFunction ? this->argument (argument, parameter->type)
                                                    : value (argument, parameter->type);
                    if (isFunction && canChange && !parameter->isMutable && !isNew &&
                        isPlain (parameter->type) && holdsPointers (parameter->type) &&
                        argument->type == parameter->type)
                    {
                        // the function can replace the text where this one comes from
                        text = typeOf (parameter->type) + " (" + text + ")";
                    }
                    if (isPlace && argument->kind == NodeKind::Index)
                    {
                        elements.push_back (operands.size ());
                    }
                    operands.push_back (Operand{argument, text, isPlace, isPlace && isNew});
                    child = child->next;
                }
                if (symbol->kind == SymbolKind::Class)
                {
                    // braces keep the order
                    std::vector<std::string> fields;
                    for (const Operand& operand : operands)
                    {
                        fields.push_back (operand.text);
                    }
                    if (isContextType (symbol->type))
                    {
                        return whole (node, namedContext (node, fields.front ()));
                    }
                    if (isPublishedType (symbol->type))
                    {
                        fields = {"lv::PublishedMonitor<" + typeOf (symbol->fields.front ()) +
                                  "> (" + lineOf (node) + ", " + fields.front () + ")"};
                    }
                    else if (isSharedType (symbol->type))
                    {
                        fields.push_back ((isReadWriteType (symbol->type) ? "lv::ReadWriteMonitor ("
                                                                          : "lv::Monitor (") +
                                          lineOf (node) + ")");
                    }
                    if (isQueueType (symbol->type))
                    {
                        fields.push_back ("lv::Mailbox (" + lineOf (node) + ")");
                    }
                    if (symbol->isOpen)
                    {
                        fields.insert (fields.begin (), {context (node->context), lineOf (node)});
                        return whole (node, "lv::New<S_" + getId (symbol->name) + ">{" +
                                                join (fields) + "}.box");
                    }
                    return whole (node, makeFlat (symbol, fields));
                }
                std::vector<std::string> checks;
                if (!node->isProved)
                {
                    for (const auto& [left, right] : findLinkPairs (node))
                    {
                        checks.push_back ("lv::requireOtherLink (" + value (left) + ", " +
                                          value (right) + ", " + lineOf (node) + ")");
                    }
                }
                bool isChecked = (elements.size () > 1 && !node->isProved) || !checks.empty ();
                return inOrder (
                    operands,
                    [&] (const std::vector<std::string>& texts)
                    {
                        bool isKnown = node->keepsRequired && hasTwoEntries (symbol);
                        std::string result =
                            nameOf (symbol) + (isKnown ? KNOWN : "") + " (" + join (texts) + ")";
                        if (!isChecked)
                        {
                            return result;
                        }
                        std::vector<std::string> all = checks;
                        std::vector<std::string> addresses;
                        for (std::size_t element : elements)
                        {
                            addresses.push_back ("&" + texts[element]);
                        }
                        if (addresses.size () > 1)
                        {
                            all.push_back ("lv::checkSeparate ({" + join (addresses) + "}, " +
                                           lineOf (node) + ")");
                        }
                        all.push_back (result);
                        return "(" + join (all) + ")";
                    },
                    isChecked, symbol->isReference);
            }

            /** The braces for an object that is no part of a box, with those of its base class. */
            std::string
            makeFlat (const Symbol* symbol, const std::vector<std::string>& fields,
                      const Symbol* made = nullptr)
            {
                made = made == nullptr ? symbol : made;
                std::string own;
                if (symbol->base != nullptr)
                {
                    std::size_t count = symbol->base->fields.size ();
                    own = makeFlat (symbol->base,
                                    {fields.begin (), fields.begin () + std::ptrdiff_t (count)},
                                    made);
                    for (std::size_t i = count; i < fields.size (); ++i)
                    {
                        own += ", " + fields[i];
                    }
                }
                else
                {
                    own = join (fields);
                }
                if (hasOrigin (symbol))
                {
                    own += ", lv::Origin{" + quote (made->name) + "}";
                }
                return "S_" + getId (symbol->name) + "{" + own + "}";
            }

            /** A new object, which has to keep its invariants from the start. */
            static std::string
            whole (const Node* node, const std::string& object)
            {
                std::string checks = checkInvariants (node->symbol, node->keepsInvariant);
                return checks.empty ()
                           ? object
                           : "lv::whole (" + object + ", [&] (const S_" +
                                 getId (node->symbol->name) + "& v_this) { " + checks + "; })";
            }

            /** A comparison also tells both values if it is wrong. */
            std::string
            check (const Node* node, const Node* condition)
            {
                std::string place =
                    lineOf (node) + ", " + quote (m_program.getSourceLine (node)) + ")";
                if (condition->kind != NodeKind::Compare || !canPrint (condition->firstChild) ||
                    !canPrint (condition->lastChild))
                {
                    return getCheck (node) + " (" + value (condition) + ", " + place;
                }
                const Node* left = condition->firstChild;
                const Node* right = condition->lastChild;
                return inOrder (
                    {{left, value (left)}, {right, value (right)}},
                    [&] (const std::vector<std::string>& texts)
                    {
                        return getCheck (node) + " (" + texts[0] + " " +
                               std::string (condition->lexeme.text) + " " + texts[1] + ", " +
                               join (texts) + ", " + place;
                    },
                    true);
            }

            static bool
            canPrint (const Node* node)
            {
                const Type* type = node->type;
                return type->is (TypeKind::Int) || type->is (TypeKind::Float) ||
                       type->is (TypeKind::Bool) || type->is (TypeKind::Char) ||
                       type->is (TypeKind::Str);
            }

            std::string
            arrayChange (const Node* node, const std::string& name, const Node* first)
            {
                std::vector<Operand> operands = {{first, place (first), true}};
                for (const Node* child = first->next; child != nullptr; child = child->next)
                {
                    bool isElement = child == node->lastChild &&
                                     (name == "insert" || name == "fill" || name == "resize");
                    operands.push_back (
                        {child, isElement ? value (child, first->type->element) : value (child)});
                }
                return inOrder (operands,
                                [&] (const std::vector<std::string>& texts)
                                {
                                    std::string call = texts[0] + "." + name + " (";
                                    for (std::size_t i = 1; i < texts.size (); ++i)
                                    {
                                        call += texts[i] + ", ";
                                    }
                                    return call + lineOf (node) + ")";
                                });
            }

            std::string
            builtin (const Node* node, const Node* first)
            {
                const std::string& name = node->symbol->name;
                if (name == "old")
                {
                    return m_old.at (node);
                }
                if (name == "visited")
                {
                    // of loops inside each other, the innermost one
                    for (auto loop = m_loops.rbegin (); loop != m_loops.rend (); ++loop)
                    {
                        if (loop->values == first->symbol)
                        {
                            return loop->cppValues + ".first (" + loop->cppIndex + ")";
                        }
                    }
                }
                if (name == "print")
                {
                    std::vector<Operand> operands;
                    for (const Node* child = first; child != nullptr; child = child->next)
                    {
                        operands.push_back (Operand{child, value (child)});
                    }
                    return inOrder (operands, [] (const std::vector<std::string>& texts)
                                    { return "lv::print (" + join (texts) + ")"; });
                }
                if (name == "check")
                {
                    // also if it is proved, since what it calls may do something
                    return check (node, first);
                }
                if (name == "memoryUsed")
                {
                    return "lv::memoryUsed (" +
                           (first != nullptr ? value (first) + ".context ()"
                                             : context (node->context)) +
                           ")";
                }
                if (name == "isStopped")
                {
                    return "lv::isStopped ()";
                }
                if (name == "memorySend")
                {
                    // 'send' gets a new message from everybody, and nobody uses it after that
                    const std::string queue = value (first);
                    const Node* message = first->next;
                    return queue + ".mailbox.send (" + lineOf (node) + ", " + queue + ".f_max, " +
                           "std::move (const_cast<" + typeOf (message->type) + "&> (" +
                           value (message) + ")))";
                }
                if (name == "memoryWait")
                {
                    return value (first) + ".mailbox.waitForMessage ()";
                }
                if (name == "memoryWaitFirst")
                {
                    std::vector<std::string> queues;
                    std::string limit;
                    for (const Node* part = first; part != nullptr; part = part->next)
                    {
                        if (isQueueType (part->type))
                        {
                            queues.push_back ("&" + value (part) + ".mailbox");
                        }
                        else
                        {
                            limit = ", std::chrono::nanoseconds (" + value (part) + ".f_length)";
                        }
                    }
                    return "lv::Mailbox::waitForFirst<" + std::to_string (queues.size ()) + "> ({" +
                           join (queues) + "}" + limit + ")";
                }
                if (name == "memoryTake")
                {
                    return "lv::Mailbox::take<" + typeOf (node->type) + "> ()";
                }
                if (name.compare (0, 6, "atomic") == 0)
                {
                    std::vector<std::string> values;
                    for (const Node* part = first->next; part != nullptr; part = part->next)
                    {
                        values.push_back (value (part));
                    }
                    std::string function = name.substr (6);
                    function[0] = char (std::tolower (function[0]));
                    return value (first) + ".number." + function + " (" + join (values) + ")";
                }
                if (name == "memoryFinish")
                {
                    return value (first) + ".mailbox.finish ()";
                }
                if (name == "memoryClean")
                {
                    return "lv::freeUnlinked (" + value (first) + ".context ())";
                }
                if (name == "memoryAdd")
                {
                    return "lv::addLinked (" + value (first) + ".context (), " +
                           value (first->next) + ", " + lineOf (node) + ")";
                }
                if (name == "memoryContains")
                {
                    return value (first->next) + ".isIn (" + value (first) + ".context ())";
                }
                if (name == "memoryGet" || name == "memoryGetMutable")
                {
                    return value (first->next) + ".get ()";
                }
                if (getChangedArray (node) != nullptr && name != "append")
                {
                    return arrayChange (node, name, first);
                }
                if (name == "append")
                {
                    return place (first) + ".append (" + value (first->next, first->type->element) +
                           ", " + lineOf (node) + ")";
                }
                if (name == "contains" || name == "indexOf")
                {
                    return inOrder ({{first, value (first)}, {first->next, value (first->next)}},
                                    [&] (const std::vector<std::string>& texts)
                                    { return texts[0] + "." + name + " (" + texts[1] + ")"; });
                }
                if (name == "concat")
                {
                    return inOrder ({{first, value (first)}, {first->next, value (first->next)}},
                                    [&] (const std::vector<std::string>& texts)
                                    {
                                        return "lv::join (" + context (node->context) + ", " +
                                               join (texts) + ", " + lineOf (node) + ")";
                                    });
                }
                if (name == "copy" && node->isCounting)
                {
                    return "lv::copyLinks (" + context (node->context) + ", " + value (first) + ")";
                }
                if (name == "copy")
                {
                    // another function has made the array, and only the array knows where
                    std::string target = node->array != nullptr
                                             ? place (node->array) + ".context ()"
                                             : context (node->context);
                    return "lv::copyAt (" + lineOf (node) + ", " + target + ", " + value (first) +
                           ")";
                }
                if (name == "slice")
                {
                    return inOrder ({{first, value (first)},
                                     {first->next, value (first->next)},
                                     {first->next->next, value (first->next->next)}},
                                    [&] (const std::vector<std::string>& texts)
                                    {
                                        return texts[0] + ".slice (" + texts[1] + ", " + texts[2] +
                                               ", " + lineOf (node) + ")";
                                    });
                }
                if (name == "array" && node->type->isCapped)
                {
                    return typeOf (node->type) + " (" + context (node->context) + ", " +
                           value (first) + ", " + lineOf (node) + ")";
                }
                if (name == "array" && isFixed (node->type))
                {
                    return typeOf (node->type) + "::of (" + context (node->context) + ", " +
                           value (first->next, node->type->element) + ", " + lineOf (node) + ")";
                }
                if (name == "array")
                {
                    return inOrder (
                        {{first, value (first)},
                         {first->next, value (first->next, node->type->element)}},
                        [&] (const std::vector<std::string>& texts)
                        {
                            return "lv::fill<" + typeOf (node->type->element) + "> (" +
                                   context (node->context) + ", " + join (texts) + ", " +
                                   lineOf (node) + ")";
                        });
                }
                if (name == "writeTrace")
                {
                    return "lv::printTrace (" + value (first) + ".origin, " + value (first) +
                           ".f_message.view ())";
                }
                if (name == "readName")
                {
                    return "lv::nameOf (" + value (first) + ".origin)";
                }
                if (name == "characterAt")
                {
                    return inOrder ({{first, value (first)}, {first->next, value (first->next)}},
                                    [&] (const std::vector<std::string>& texts)
                                    {
                                        return "lv::characterAt (" + join (texts) + ", " +
                                               lineOf (node) + ")";
                                    });
                }
                std::string type = typeOf (node->type);
                if (name == "fromNumber")
                {
                    return "fromNumber_" + getId (node->type->element->name) + " (" +
                           value (first) + ")";
                }
                if (name == "convert" || name == "truncate")
                {
                    bool isTruncated = name == "truncate" || node->isProved;
                    if (!isTruncated && node->type->is (TypeKind::Char))
                    {
                        return "lv::toCharacter (" + value (first) + ", " + lineOf (node) + ")";
                    }
                    return isTruncated ? "static_cast<" + type + "> (" + value (first) + ")"
                                       : "lv::convert<" + type + "> (" + value (first) + ", " +
                                             lineOf (node) + ")";
                }
                if (name == "multiplyAdd")
                {
                    const Node* second = first->next;
                    return inOrder ({{first, value (first)},
                                     {second, value (second)},
                                     {second->next, value (second->next)}},
                                    [&] (const std::vector<std::string>& texts)
                                    { return "lv::multiplyAdd (" + join (texts) + ")"; });
                }
                if (name.compare (0, 10, "saturating") == 0)
                {
                    return inOrder (
                        {{first, value (first)}, {first->next, value (first->next)}},
                        [&] (const std::vector<std::string>& texts)
                        { return "lv::" + name + "<" + type + "> (" + join (texts) + ")"; });
                }
                const char* op = name == "wrappingAdd"   ? "+"
                                 : name == "wrappingSub" ? "-"
                                                          : "*";
                return inOrder (
                    {{first, value (first)}, {first->next, value (first->next)}},
                    [&] (const std::vector<std::string>& texts)
                    {
                        return "static_cast<" + type + "> (std::uint64_t (" + texts[0] + ") " + op +
                               " std::uint64_t (" + texts[1] + "))";
                    });
            }
        };
    }

    std::string
    emit (Program& program, bool hasLines, bool isForTests)
    {
        return Emitter (program, hasLines, isForTests).emit ();
    }

    std::vector<CppFile>
    emitFiles (Program& program, bool isForTests)
    {
        return Emitter (program, true, isForTests).emitFiles ();
    }
}
