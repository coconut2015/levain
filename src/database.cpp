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
#include "database.hpp"

#include "facts.hpp"
#include "hash.hpp"
#include "test_runner.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <optional>
#include <ostream>
#include <set>
#include <sqlite3.h>
#include <sstream>
#include <stdexcept>
#include <variant>

namespace levain
{
    namespace
    {
        // says that a file is one of these databases, and no other one of SQLite
        constexpr int APPLICATION = 0x4C65764E;
        // another number for each change of the tables
        constexpr int FORMAT = 6;

        /** 'user' uses 'target' at a line of its own file. */
        // these belong to no source, so they stay when the rest is replaced
        constexpr const char* PROOFS = R"(
            CREATE TABLE IF NOT EXISTS proofs (question TEXT PRIMARY KEY, answer TEXT NOT NULL,
                hash TEXT NOT NULL, lastDay INTEGER NOT NULL) WITHOUT ROWID;
        )";
        constexpr int KEPT_DAYS = 30; // for a proof that nobody needs

        // something, its parts, and for a template also what comes from it with some types
        constexpr const char* PARTS = R"(
            SELECT id FROM symbols WHERE id = ?1 OR owner = ?1
            UNION SELECT u.user FROM uses u JOIN symbols t ON t.id = u.target
                WHERE u.kind = 'comes from' AND (t.id = ?1 OR t.owner = ?1))";

        constexpr const char* TABLES = R"(
            CREATE TABLE facts_of_all (name TEXT PRIMARY KEY, value TEXT NOT NULL) WITHOUT ROWID;
            CREATE TABLE modules (id INTEGER PRIMARY KEY, name TEXT NOT NULL UNIQUE,
                version TEXT NOT NULL, path TEXT NOT NULL);
            CREATE TABLE dependencies (module INTEGER NOT NULL, name TEXT NOT NULL);
            CREATE TABLE files (id INTEGER PRIMARY KEY, module INTEGER, path TEXT NOT NULL,
                isTest INTEGER NOT NULL);
            CREATE TABLE symbols (id INTEGER PRIMARY KEY, name TEXT NOT NULL, kind TEXT NOT NULL,
                file INTEGER NOT NULL, line INTEGER NOT NULL, owner INTEGER,
                isPublic INTEGER NOT NULL, comment TEXT NOT NULL, source TEXT NOT NULL,
                facts TEXT NOT NULL);
            CREATE TABLE uses (target INTEGER NOT NULL, user INTEGER NOT NULL, kind TEXT NOT NULL,
                line INTEGER NOT NULL, PRIMARY KEY (target, user, kind, line)) WITHOUT ROWID;
            CREATE TABLE exceptions (function INTEGER NOT NULL, exception INTEGER NOT NULL,
                way TEXT NOT NULL, PRIMARY KEY (function, exception)) WITHOUT ROWID;
            CREATE TABLE switches (id INTEGER PRIMARY KEY, enum INTEGER NOT NULL,
                function INTEGER NOT NULL, line INTEGER NOT NULL, defaultLine INTEGER);
            CREATE TABLE cases (switch INTEGER NOT NULL, value INTEGER NOT NULL,
                line INTEGER NOT NULL, PRIMARY KEY (switch, value)) WITHOUT ROWID;
            CREATE TABLE catches (id INTEGER PRIMARY KEY, function INTEGER NOT NULL,
                class INTEGER NOT NULL, line INTEGER NOT NULL, isSilent INTEGER NOT NULL);
            CREATE TABLE caught (catch INTEGER NOT NULL, exception INTEGER NOT NULL,
                way TEXT NOT NULL, PRIMARY KEY (catch, exception)) WITHOUT ROWID;
            CREATE TABLE unproved (path TEXT NOT NULL, line INTEGER NOT NULL,
                column INTEGER NOT NULL, function INTEGER, message TEXT NOT NULL);
            CREATE INDEX symbolOwners ON symbols (owner);
            CREATE INDEX switchEnums ON switches (enum);
        )";

        [[noreturn]] void
        fail (sqlite3* database)
        {
            throw std::runtime_error ("the database: " + std::string (sqlite3_errmsg (database)));
        }

        void
        execute (sqlite3* database, const char* sql)
        {
            if (sqlite3_exec (database, sql, nullptr, nullptr, nullptr) != SQLITE_OK)
            {
                fail (database);
            }
        }

        /** One statement of SQL, which can run many times with other values. */
        class Statement
        {
        public:
            Statement (sqlite3* database, const char* sql)
                : m_database (database)
            {
                if (sqlite3_prepare_v2 (database, sql, -1, &m_statement, nullptr) != SQLITE_OK)
                {
                    fail (database);
                }
            }

            Statement (const Statement&) = delete;
            Statement& operator= (const Statement&) = delete;

            ~Statement ()
            {
                sqlite3_finalize (m_statement);
            }

            /** Starts it again with these values in place of each '?'. */
            template <class... Values>
            Statement&
            with (const Values&... values)
            {
                sqlite3_reset (m_statement);
                int position = 0;
                (bind (++position, values), ...);
                return *this;
            }

            /** Goes to the next row. Returns whether there is one. */
            bool
            next ()
            {
                int result = sqlite3_step (m_statement);
                if (result != SQLITE_ROW && result != SQLITE_DONE)
                {
                    fail (m_database);
                }
                return result == SQLITE_ROW;
            }

            void
            run ()
            {
                next ();
                sqlite3_reset (m_statement);
            }

            std::int64_t
            getNumber (int column) const
            {
                return sqlite3_column_int64 (m_statement, column);
            }

            std::string
            getText (int column) const
            {
                const unsigned char* text = sqlite3_column_text (m_statement, column);
                std::size_t size = std::size_t (sqlite3_column_bytes (m_statement, column));
                return text == nullptr ? ""
                                       : std::string (reinterpret_cast<const char*> (text), size);
            }

            bool
            isNull (int column) const
            {
                return sqlite3_column_type (m_statement, column) == SQLITE_NULL;
            }

        private:
            sqlite3* m_database;
            sqlite3_stmt* m_statement = nullptr;

            void
            bind (int position, const std::string& text)
            {
                check (sqlite3_bind_text (m_statement, position, text.data (), int (text.size ()),
                                          SQLITE_TRANSIENT));
            }

            void
            bind (int position, std::int64_t number)
            {
                check (sqlite3_bind_int64 (m_statement, position, number));
            }

            void
            bind (int position, const std::optional<std::int64_t>& number)
            {
                check (number ? sqlite3_bind_int64 (m_statement, position, *number)
                              : sqlite3_bind_null (m_statement, position));
            }

            void
            check (int result)
            {
                if (result != SQLITE_OK)
                {
                    fail (m_database);
                }
            }
        };

        /** Everything until commit () happens at once, or not at all. */
        class Transaction
        {
        public:
            Transaction (sqlite3* database, bool isForChanges)
                : m_database (database)
            {
                execute (database, isForChanges ? "BEGIN IMMEDIATE" : "BEGIN");
            }

            Transaction (const Transaction&) = delete;
            Transaction& operator= (const Transaction&) = delete;

            ~Transaction ()
            {
                if (!m_isDone)
                {
                    sqlite3_exec (m_database, "ROLLBACK", nullptr, nullptr, nullptr);
                }
            }

            void
            commit ()
            {
                execute (m_database, "COMMIT");
                m_isDone = true;
            }

        private:
            sqlite3* m_database;
            bool m_isDone = false;
        };

        /** A damaged answer, or one of another question, would be a wrong proof. */
        std::string
        getProofHash (const std::string& question, const std::string& answer)
        {
            return getHash (question + '\n' + answer);
        }

        std::int64_t
        getDay ()
        {
            return std::chrono::duration_cast<std::chrono::hours> (
                       std::chrono::system_clock::now ().time_since_epoch ())
                       .count () /
                   24;
        }

        ////////////////////////////////////////////////////////////////////
        // What is entered
        ////////////////////////////////////////////////////////////////////

        std::string_view
        trim (std::string_view text)
        {
            std::size_t start = text.find_first_not_of (" \t\r");
            return start == std::string_view::npos
                       ? ""
                       : text.substr (start, text.find_last_not_of (" \t\r") - start + 1);
        }

        /**
         * The source of a declaration without its block: the first line and those of the contract.
         * An opening brace always has a line of its own.
         */
        std::string
        getDeclaration (const Node* node)
        {
            std::string_view source = node->tree->getSource ();
            std::size_t begin = node->tree->getLineStart (node->lexeme.line);
            std::size_t indentation = source.find_first_not_of (" \t", begin) - begin;
            std::string result;
            while (begin < source.size ())
            {
                std::size_t end = source.find ('\n', begin);
                std::string_view text = source.substr (begin, end - begin);
                std::string_view trimmed = trim (text);
                if (trimmed.substr (0, 1) == "{") // a comment can follow it
                {
                    break;
                }
                bool isInside = text.find_first_not_of (" \t") > indentation && !trimmed.empty ();
                if (node->isAbstract && !result.empty () && !isInside)
                {
                    break; // it has no block, and its contract is indented
                }
                text.remove_prefix (std::min (indentation, text.size ()));
                result += (result.empty () ? "" : "\n") +
                          std::string (text.substr (0, text.find_last_not_of (" \t\r") + 1));
                begin = end + 1;
            }
            return result;
        }

        const Node*
        getAnnotations (const Node* node)
        {
            for (const Node* child = node->firstChild; child != nullptr; child = child->next)
            {
                if (child->kind == NodeKind::Annotations)
                {
                    return child;
                }
            }
            return nullptr;
        }

        std::string
        getComment (const Node* node)
        {
            std::string result;
            if (node->lexeme.text == INVARIANT_NAME)
            {
                return result; // each invariant shows its own
            }
            const Node* annotations = getAnnotations (node);
            for (const Node* child = annotations == nullptr ? nullptr : annotations->firstChild;
                 child != nullptr; child = child->next)
            {
                if (child->kind == NodeKind::Doc)
                {
                    std::string_view text = child->lexeme.text;
                    text.remove_prefix (text.substr (0, 3) == "///" ? 3 : 0);
                    result += (result.empty () ? "" : "\n") + std::string (trim (text));
                }
            }
            return result;
        }

        /** The annotations of a declaration, each on a line, and then the declaration. */
        std::string
        getSource (const Symbol* symbol)
        {
            if (symbol->enclosing != nullptr)
            {
                return Program::getLambdaText (symbol);
            }
            std::string result;
            if (symbol->node->isAdded)
            {
                bool isRelease = symbol->node->lexeme.text == RELEASE_NAME;
                return std::string (symbol->node->isPublic ? "public " : "") +
                       (symbol->node->isOverride  ? "override "
                        : symbol->node->isVirtual ? "virtual "
                                                  : "") +
                       (isRelease ? "void release ()" : "const bool isReleased () const") +
                       " // written by the compiler";
            }
            if (symbol->node->lexeme.text == INVARIANT_NAME)
            {
                const Node* contracts = symbol->node->firstChild->next->next->next;
                const Node* comment = symbol->node->firstChild->firstChild;
                for (const Node* child = contracts->firstChild; child != nullptr;
                     child = child->next)
                {
                    for (; comment != nullptr && comment->lexeme.line < child->lexeme.line;
                         comment = comment->next)
                    {
                        result += std::string (trim (comment->lexeme.text)) + "\n";
                    }
                    result += Program::getSourceLine (child) + (child->next == nullptr ? "" : "\n");
                }
                return result;
            }
            const Node* annotations = getAnnotations (symbol->node);
            for (const Node* child = annotations == nullptr ? nullptr : annotations->firstChild;
                 child != nullptr; child = child->next)
            {
                // what is after the ':' of an interface is in its own line
                if ((child->kind == NodeKind::Annotation || child->kind == NodeKind::Template) &&
                    child->lexeme.line != symbol->node->lexeme.line)
                {
                    result += Program::getSourceLine (child) + "\n";
                }
            }
            bool hasBlock = symbol->kind == SymbolKind::Function ||
                            symbol->kind == SymbolKind::Class || symbol->kind == SymbolKind::Enum;
            return result + (hasBlock ? getDeclaration (symbol->node)
                                      : Program::getSourceLine (symbol->node));
        }

        const char*
        getKind (const Symbol* symbol)
        {
            switch (symbol->kind)
            {
                case SymbolKind::Function:
                    return symbol->isTemplate                            ? "template function"
                           : symbol->isTest                              ? "test"
                           : symbol->node->lexeme.text == INVARIANT_NAME ? "invariant"
                           : symbol->enclosing != nullptr                ? "lambda"
                                                                         : "function";
                case SymbolKind::Class:
                    return symbol->isTemplate
                               ? (symbol->isInterface ? "template interface" : "template class")
                           : symbol->isInterface ? "interface"
                           : symbol->isException ? "exception"
                           : symbol->isError     ? "error"
                                                 : "class";
                case SymbolKind::Enum:
                    return "enum";
                case SymbolKind::EnumValue:
                    return "value";
                case SymbolKind::Constant:
                    return "constant";
                default:
                    return "field";
            }
        }

        /** Enters a program. */
        class Writer
        {
        public:
            Writer (sqlite3* database, const Program& program, bool hasProofs)
                : m_database (database)
                , m_program (program)
                , m_hasProofs (hasProofs)
                , m_addSymbol (database, "INSERT INTO symbols VALUES (?,?,?,?,?,?,?,?,?,?)")
                , m_addUse (database, "INSERT OR IGNORE INTO uses VALUES (?,?,?,?)")
                , m_addSwitch (database, "INSERT INTO switches VALUES (?,?,?,?,?)")
                , m_addCase (database, "INSERT OR IGNORE INTO cases VALUES (?,?,?)")
                , m_addCatch (database, "INSERT INTO catches VALUES (?,?,?,?,?)")
                , m_addCaught (database, "INSERT INTO caught VALUES (?,?,?)")
            {
            }

            void
            write (const std::vector<ModuleEntry>& modules)
            {
                addFiles (modules);
                addSymbols ();
                Statement addException (m_database, "INSERT INTO exceptions VALUES (?,?,?)");
                for (const Symbol* function : m_program.functions)
                {
                    m_user = m_symbols.at (function);
                    addUses (function->node);
                    addType (function->type, function->node);
                    for (const Symbol* parameter : function->parameters)
                    {
                        if (parameter->name != "this")
                        {
                            addType (parameter->type, parameter->node);
                        }
                    }
                    for (const auto& [symbol, way] : findWays (function->exceptions))
                    {
                        addException.with (m_user, m_symbols.at (symbol), way).run ();
                    }
                    if (function->overridden != nullptr)
                    {
                        addUse (function->overridden, "replaces", function->node);
                    }
                    for (const Symbol* other : function->callers)
                    {
                        addUse (other, "implements", function->node);
                    }
                }
                for (const Symbol* constant : m_program.constants)
                {
                    m_user = m_symbols.at (constant);
                    addUses (constant->node);
                    addType (constant->type, constant->node);
                }
                for (const Symbol* symbol : m_program.classes)
                {
                    for (const Symbol* field : getOwnFields (symbol))
                    {
                        m_user = m_symbols.at (field);
                        addType (field->type, field->node);
                    }
                    m_user = m_symbols.at (symbol);
                    if (symbol->base != nullptr)
                    {
                        addUse (symbol->base, "inherits from", symbol->node);
                    }
                    for (const Symbol* interface : symbol->interfaces)
                    {
                        addUse (interface, "implements", symbol->node);
                    }
                    for (const Node* node = symbol->node->firstChild; node != nullptr;
                         node = node->next)
                    {
                        if (node->kind == NodeKind::Invariant || node->kind == NodeKind::Invariants)
                        {
                            addUses (node);
                        }
                    }
                }
                addUnproved ();
            }

        private:
            sqlite3* m_database;
            const Program& m_program;
            bool m_hasProofs;
            Statement m_addSymbol;
            Statement m_addUse;
            Statement m_addSwitch;
            Statement m_addCase;
            Statement m_addCatch;
            Statement m_addCaught;
            std::map<const SyntaxTree*, std::int64_t> m_files;
            std::map<const Symbol*, std::int64_t> m_symbols;
            /** What a template has, by its place. Each of its instances has the same places. */
            std::map<std::tuple<const SyntaxTree*, int, int>, std::int64_t> m_templates;
            std::int64_t m_count = 0;
            std::int64_t m_switchCount = 0;
            std::int64_t m_catchCount = 0;
            std::int64_t m_user = 0;         // whose code is entered
            std::set<const Node*> m_changed; // the names of what this code changes
            std::set<const Node*> m_entered; // what was entered with the node above it

            void
            addFiles (const std::vector<ModuleEntry>& modules)
            {
                std::map<std::string, std::int64_t> numbers;
                Statement addModule (m_database, "INSERT INTO modules VALUES (?,?,?,?)");
                Statement addDependency (m_database, "INSERT INTO dependencies VALUES (?,?)");
                for (const ModuleEntry& module : modules)
                {
                    std::int64_t number = std::int64_t (numbers.size ()) + 1;
                    numbers[module.name] = number;
                    addModule.with (number, module.name, module.version, module.path).run ();
                    for (const std::string& dependency : module.dependencies)
                    {
                        addDependency.with (number, dependency).run ();
                    }
                }
                Statement addFile (m_database, "INSERT INTO files VALUES (?,?,?,?)");
                for (const SyntaxTree* tree : m_program.getTrees ())
                {
                    std::int64_t number = std::int64_t (m_files.size ()) + 1;
                    m_files[tree] = number;
                    std::optional<std::int64_t> module;
                    auto found = numbers.find (tree->getModule ());
                    if (found != numbers.end ())
                    {
                        module = found->second;
                    }
                    addFile.with (number, module, tree->getPath (), std::int64_t (tree->isTest ()))
                        .run ();
                }
            }

            void
            addSymbol (const Symbol* symbol, const Symbol* owner, const std::string& name)
            {
                std::int64_t number = ++m_count;
                m_symbols[symbol] = number;
                std::optional<std::int64_t> ownerNumber;
                if (owner != nullptr)
                {
                    ownerNumber = m_symbols.at (owner);
                }
                // each value of an enum that others can use is there for them too
                bool isPublic =
                    (symbol->kind == SymbolKind::EnumValue ? owner : symbol)->node->isPublic;
                std::string facts =
                    symbol->kind == SymbolKind::Function && !symbol->isTemplate
                        ? describeFacts (symbol, m_hasProofs,
                                         symbol->node->tree->getModule () != m_program.getModule ())
                    : symbol->kind == SymbolKind::Class && !symbol->isTemplate
                        ? describeClass (symbol,
                                         symbol->node->tree->getModule () != m_program.getModule ())
                        : "";
                m_addSymbol
                    .with (number, name, std::string (getKind (symbol)),
                           m_files.at (symbol->node->tree),
                           std::int64_t (symbol->node->lexeme.line), ownerNumber,
                           std::int64_t (isPublic), getComment (symbol->node), getSource (symbol),
                           facts)
                    .run ();
            }

            static std::tuple<const SyntaxTree*, int, int>
            placeOf (const Node* node)
            {
                return {node->tree, node->lexeme.line, node->lexeme.column};
            }

            /** Enters a template as it is written, since it only means something with its types. */
            void
            addTemplate (const Symbol* symbol)
            {
                if (symbol->node->instance != nullptr)
                {
                    return; // it is written in a template itself
                }
                addSymbol (symbol, symbol->owner, symbol->name);
                std::int64_t number = m_symbols.at (symbol);
                m_templates[placeOf (symbol->node)] = number;
                for (const Node* node = symbol->node->firstChild->next;
                     symbol->kind == SymbolKind::Class && node != nullptr; node = node->next)
                {
                    bool isFunction = node->kind == NodeKind::Function;
                    if (!isFunction && node->kind != NodeKind::Field &&
                        node->kind != NodeKind::Const)
                    {
                        continue;
                    }
                    Symbol member;
                    member.kind = isFunction                      ? SymbolKind::Function
                                  : node->kind == NodeKind::Const ? SymbolKind::Constant
                                                                  : SymbolKind::Variable;
                    member.node = const_cast<Node*> (node);
                    const Node* annotations = getAnnotations (node);
                    for (const Node* child = annotations->firstChild; child != nullptr;
                         child = child->next)
                    {
                        member.isTemplate = member.isTemplate || child->kind == NodeKind::Template;
                    }
                    m_addSymbol
                        .with (++m_count, symbol->name + "." + std::string (node->lexeme.text),
                               std::string (getKind (&member)), m_files.at (node->tree),
                               std::int64_t (node->lexeme.line),
                               std::optional<std::int64_t> (number), std::int64_t (node->isPublic),
                               getComment (node), getSource (&member), std::string ())
                        .run ();
                    m_templates[placeOf (node)] = m_count;
                }
            }

            /** Says of each class and function with types from which template it comes. */
            void
            addOrigins ()
            {
                for (const auto& [symbol, number] : m_symbols)
                {
                    auto found = symbol->node->instance == nullptr || symbol->node->isAdded
                                     ? m_templates.end ()
                                     : m_templates.find (placeOf (symbol->node));
                    if (found != m_templates.end ())
                    {
                        m_addUse
                            .with (found->second, number, std::string ("comes from"),
                                   std::int64_t (symbol->node->lexeme.line))
                            .run ();
                    }
                }
            }

            void
            addSymbols ()
            {
                for (const Symbol* symbol : m_program.enums)
                {
                    addSymbol (symbol, nullptr, symbol->name);
                    for (const Symbol* value : symbol->values)
                    {
                        addSymbol (value, symbol, value->name);
                    }
                }
                for (const Symbol* symbol : m_program.classes)
                {
                    addSymbol (symbol, nullptr, symbol->name);
                    for (const Symbol* field : getOwnFields (symbol))
                    {
                        addSymbol (field, symbol, symbol->name + "." + field->name);
                    }
                }
                for (const std::vector<Symbol*>* symbols :
                     {&m_program.constants, &m_program.functions})
                {
                    for (const Symbol* symbol : *symbols)
                    {
                        addSymbol (symbol, symbol->owner, symbol->name);
                    }
                }
                for (const Symbol* symbol : m_program.templates)
                {
                    addTemplate (symbol);
                }
                addOrigins ();
            }

            void
            addUse (const Symbol* target, const char* kind, const Node* node)
            {
                node = getWriter (node); // the line is one of the file that the user is in
                auto found = m_symbols.find (target);
                if (found != m_symbols.end ())
                {
                    m_addUse
                        .with (found->second, m_user, std::string (kind),
                               std::int64_t (node->lexeme.line))
                        .run ();
                }
            }

            /** Enters the class or enum that a type is made of, as that of 'Account[]?'. */
            void
            addType (const Type* type, const Node* node)
            {
                while (type != nullptr &&
                       (type->is (TypeKind::Slice) || type->is (TypeKind::Optional) ||
                        type->is (TypeKind::Link)))
                {
                    type = type->element;
                }
                if (type != nullptr && type->symbol != nullptr)
                {
                    addUse (type->symbol, "names", node);
                }
            }

            /** Remembers what a change of a place changes: 'a.b' and 'a.b.c' in 'a.b[0].c = 1'. */
            void
            markChanged (const Node* place)
            {
                while (place->kind == NodeKind::Index || place->kind == NodeKind::Member)
                {
                    m_changed.insert (place);
                    place = place->firstChild;
                }
            }

            void
            markChangedArguments (const Node* call)
            {
                if (const Node* array = getChangedArray (call))
                {
                    markChanged (array);
                }
                if (call->symbol != nullptr && call->symbol->kind == SymbolKind::Class)
                {
                    const Node* argument = call->firstChild->next;
                    for (const Symbol* field : call->symbol->fields)
                    {
                        addUse (field, "sets", argument);
                        if (field->isReference && field->isMutable)
                        {
                            markChanged (valueOf (argument)); // through the new object
                        }
                        argument = argument->next;
                    }
                }
                if (getCalled (call) == nullptr || call->kind != NodeKind::Call)
                {
                    return;
                }
                const std::vector<Symbol*>& parameters = call->symbol->parameters;
                std::size_t position = 0;
                for (const Node* argument = call->firstChild->next; argument != nullptr;
                     argument = argument->next, ++position)
                {
                    const Symbol* parameter =
                        position < parameters.size () ? parameters[position] : nullptr;
                    if (argument->kind == NodeKind::Argument)
                    {
                        for (const Symbol* other : parameters)
                        {
                            parameter = other->name == argument->lexeme.text ? other : parameter;
                        }
                    }
                    if (parameter != nullptr && parameter->isMutable)
                    {
                        markChanged (valueOf (argument));
                    }
                }
            }

            /** Enters what a piece of code uses. */
            void
            addUses (const Node* node)
            {
                if (node->kind == NodeKind::Assign)
                {
                    markChanged (node->firstChild);
                }
                else if (node->kind == NodeKind::Call)
                {
                    markChangedArguments (node);
                }
                else if (node->kind == NodeKind::Switch)
                {
                    addSwitch (node);
                }
                else if (node->kind == NodeKind::For &&
                         node->declaredType->kind == NodeKind::ReferenceType)
                {
                    markChanged (node->firstChild->next);
                }
                if (m_entered.count (node) != 0)
                {
                    // the node above it says more
                }
                else if (const Symbol* called = getCalled (node))
                {
                    addUse (called, "calls", node);
                }
                else if (node->symbol != nullptr && node->kind == NodeKind::Call)
                {
                    if (node->symbol->name == "fromNumber")
                    {
                        addType (node->type, node); // it can give back each value of the enum
                    }
                    addUse (node->symbol, "makes", node);
                }
                else if (node->kind == NodeKind::Throw)
                {
                    addUse (node->firstChild->type->symbol, "throws", node);
                    m_entered.insert (node->firstChild);
                }
                else if (node->kind == NodeKind::TypeName && node->symbol != nullptr)
                {
                    addUse (node->symbol, "names", node); // an exception, as in 'throws only'
                }
                else if (node->kind == NodeKind::Catch && !node->isAdded)
                {
                    addUse (node->firstChild->symbol, "catches", node);
                    addCatch (node);
                    m_entered.insert (node->firstChild);
                }
                else if (node->kind == NodeKind::Let && node->symbol != nullptr)
                {
                    addType (node->symbol->type, node);
                }
                else if (node->kind == NodeKind::Name && node->symbol != nullptr &&
                         (node->symbol->kind == SymbolKind::Constant ||
                          node->symbol->kind == SymbolKind::EnumValue))
                {
                    addUse (node->symbol, "reads", node);
                }
                else if (node->kind == NodeKind::Member && node->firstChild->type != nullptr &&
                         node->firstChild->type->is (TypeKind::Class))
                {
                    addUse (node->firstChild->type->symbol->findField (node->lexeme.text),
                            m_changed.count (node) != 0 ? "changes" : "reads", node);
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    addUses (child);
                }
            }

            /** Each class of exceptions that there is now, with the way that it takes. */
            std::map<const Symbol*, std::string, ByName>
            findWays (const Exceptions& exceptions) const
            {
                std::map<const Symbol*, std::string, ByName> ways;
                for (const auto& [exception, way] : exceptions)
                {
                    if (!exception.isOpen)
                    {
                        ways.emplace (exception.symbol, way);
                        continue;
                    }
                    for (const Symbol* symbol : m_program.classes)
                    {
                        if (symbol->isException && !isAnyException (symbol) &&
                            exception.covers (Thrown{const_cast<Symbol*> (symbol), false, {}}))
                        {
                            bool isAny = way.empty () && isAnyException (exception.symbol);
                            ways.emplace (symbol, isAny ? "whatever replaces it, since it has "
                                                          "no 'throws only'"
                                                        : way);
                        }
                    }
                }
                return ways;
            }

            /** Whether some code uses the variable with this name. */
            static bool
            usesName (const Node* node, std::string_view name)
            {
                if (node->kind == NodeKind::Name && node->lexeme.text == name)
                {
                    return true;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (usesName (child, name))
                    {
                        return true;
                    }
                }
                return false;
            }

            /** Some code in a 'catch', and what is around it there. */
            struct Inside
            {
                std::vector<const Symbol*> handlers = {}; // of a 'try' in the 'catch'
                bool isInLoop = false;
                bool isInSwitch = false;
            };

            /** Whether a 'catch' around some code in another one takes a part of this. */
            static bool
            isTaken (const Thrown& thrown, const Inside& inside)
            {
                return std::any_of (inside.handlers.begin (), inside.handlers.end (),
                                    [&] (const Symbol* handler)
                                    { return getCaught (thrown, handler).has_value (); });
            }

            /** Whether an exception from some code in a 'catch' can leave that. */
            static bool
            canLeave (const Thrown& thrown, const Inside& inside)
            {
                std::optional<Thrown> rest = thrown;
                for (const Symbol* handler : inside.handlers)
                {
                    rest = rest ? getUncaught (*rest, handler) : rest;
                }
                return rest.has_value ();
            }

            /** Whether a 'catch' can be left here in another way than with what it caught. */
            static bool
            canLose (const Node* node, const Symbol* caught, Inside inside)
            {
                switch (node->kind)
                {
                    case NodeKind::Return:
                        return true;
                    case NodeKind::Break:
                        return !inside.isInLoop && !inside.isInSwitch;
                    case NodeKind::Continue:
                        return !inside.isInLoop;
                    case NodeKind::For:
                    case NodeKind::Count:
                    case NodeKind::While:
                        inside.isInLoop = true;
                        break;
                    case NodeKind::Switch:
                        inside.isInSwitch = true;
                        break;
                    case NodeKind::Throw:
                    {
                        const Symbol* thrown = node->firstChild->symbol;
                        if (node->isRethrown && thrown == caught)
                        {
                            return isTaken (Thrown{caught->type->symbol, true, {}}, inside);
                        }
                        if (!node->isRethrown)
                        {
                            if (canLeave (Thrown{node->firstChild->type->symbol, false, {}},
                                          inside))
                            {
                                return true;
                            }
                        }
                        else if (std::any_of (thrown->exceptions.begin (),
                                              thrown->exceptions.end (), [&] (const auto& entry)
                                              { return canLeave (entry.first, inside); }))
                        {
                            return true;
                        }
                        break;
                    }
                    case NodeKind::Try:
                    {
                        Inside block = inside;
                        for (const Node* part = node->firstChild->next; part != nullptr;
                             part = part->next)
                        {
                            if (part->kind == NodeKind::Catch && !part->firstChild->symbol->isError)
                            {
                                block.handlers.push_back (part->firstChild->symbol);
                            }
                            if (canLose (part, caught, inside))
                            {
                                return true;
                            }
                        }
                        return canLose (node->firstChild, caught, block);
                    }
                    default:
                        break;
                }
                if (const Symbol* called = getThrowing (node))
                {
                    if (std::any_of (called->exceptions.begin (), called->exceptions.end (),
                                     [&] (const auto& entry)
                                     { return canLeave (entry.first, inside); }))
                    {
                        return true;
                    }
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (canLose (child, caught, inside))
                    {
                        return true;
                    }
                }
                return false;
            }

            /** Whether a 'catch' always throws again what it caught. */
            static bool
            handsOn (const Node* node)
            {
                return node->symbol != nullptr && node->alwaysLeaves &&
                       !canLose (node->lastChild, node->symbol, {});
            }

            /** A 'catch', if an error stays unknown there, or an exception that it does not name.
             */
            void
            addCatch (const Node* node)
            {
                const Symbol* symbol = node->firstChild->symbol;
                bool isSilent =
                    symbol->isError &&
                    (node->symbol == nullptr || !usesName (node->lastChild, node->symbol->name));
                std::map<const Symbol*, std::string, ByName> ways;
                auto found = m_program.caught.find (node);
                if (!symbol->isError && found != m_program.caught.end () && !handsOn (node))
                {
                    ways = findWays (found->second);
                    ways.erase (symbol);
                }
                if (!isSilent && ways.empty ())
                {
                    return;
                }
                std::int64_t number = ++m_catchCount;
                m_addCatch
                    .with (number, m_user, m_symbols.at (symbol), std::int64_t (node->lexeme.line),
                           std::int64_t (isSilent))
                    .run ();
                for (const auto& [exception, way] : ways)
                {
                    m_addCaught.with (number, m_symbols.at (exception), way).run ();
                }
            }

            void
            addSwitch (const Node* node)
            {
                const Type* type = node->firstChild->type;
                if (type == nullptr || !type->is (TypeKind::Enum))
                {
                    return;
                }
                std::int64_t number = ++m_switchCount;
                std::optional<std::int64_t> defaultLine;
                for (const Node* part = node->firstChild->next; part != nullptr; part = part->next)
                {
                    for (const Node* label = part->firstChild->firstChild; label != nullptr;
                         label = label->next)
                    {
                        if (label->kind == NodeKind::Default)
                        {
                            defaultLine = label->lexeme.line;
                        }
                        for (const Symbol* value : type->symbol->values)
                        {
                            // a constant can stand for it
                            std::string stored;
                            if (findNumber (label, stored) && stored == value->number)
                            {
                                m_addCase
                                    .with (number, m_symbols.at (value),
                                           std::int64_t (label->lexeme.line))
                                    .run ();
                            }
                        }
                    }
                }
                m_addSwitch
                    .with (number, m_symbols.at (type->symbol), m_user,
                           std::int64_t (node->lexeme.line), defaultLine)
                    .run ();
            }

            /** The innermost lambda of a function that a check is in, or the function itself. */
            const Symbol*
            findLambda (const Diagnostic& check, const Symbol* function) const
            {
                const SyntaxTree* tree = function->node->tree;
                std::size_t position =
                    tree->getLineStart (check.line) + std::size_t (check.column) - 1;
                std::size_t start = 0;
                const Symbol* result = function;
                for (const Symbol* lambda : m_program.functions)
                {
                    if (lambda->enclosing != nullptr && lambda->node->tree == tree &&
                        lambda->node->instance == check.instance)
                    {
                        auto [begin, end] = Program::findLambda (lambda);
                        if (begin <= position && position < end && begin >= start)
                        {
                            start = begin;
                            result = lambda;
                        }
                    }
                }
                return result;
            }

            void
            addUnproved ()
            {
                Statement add (m_database, "INSERT INTO unproved VALUES (?,?,?,?,?)");
                // by their lines
                std::map<std::pair<std::string, const Instance*>, std::map<int, const Symbol*>>
                    functions;
                for (const Symbol* function : m_program.functions)
                {
                    const Node* node = function->node;
                    if (function->enclosing != nullptr)
                    {
                        continue; // it is a part of a line of another one
                    }
                    functions[{node->tree->getPath (), node->instance}][node->lexeme.line] =
                        function;
                }
                for (const Diagnostic& check : m_program.unproved)
                {
                    // the last function that starts before it
                    const std::map<int, const Symbol*>& lines =
                        functions[{check.path, check.instance}];
                    auto after = lines.upper_bound (check.line);
                    const Symbol* function =
                        after == lines.begin () ? nullptr : std::prev (after)->second;
                    if (function == nullptr && check.instance != nullptr)
                    {
                        function = check.instance->symbol; // it keeps the contract of an interface
                    }
                    std::optional<std::int64_t> number;
                    if (function != nullptr)
                    {
                        number = m_symbols.at (findLambda (check, function));
                    }
                    add.with (check.path, std::int64_t (check.line), std::int64_t (check.column),
                              number, check.message)
                        .run ();
                }
            }
        };

        ////////////////////////////////////////////////////////////////////
        // Answers
        ////////////////////////////////////////////////////////////////////

        /** A value of JSON: nothing, a number, true or false, a text, or several texts. */
        typedef std::variant<std::monostate, std::int64_t, bool, std::string,
                             std::vector<std::string>>
            Value;

        /** One part of an answer, with a name for each value and in the form for people. */
        struct Entry
        {
            std::vector<std::pair<const char*, Value>> values;
            std::string text;
        };

        std::string
        quoteJson (const std::string& text)
        {
            std::string result = "\"";
            for (std::size_t i = 0; i < text.size ();)
            {
                char c = text[i];
                std::size_t length = getLength (text, i);
                if (c == '"' || c == '\\')
                {
                    result += std::string ("\\") + c;
                }
                else if (c == '\n')
                {
                    result += "\\n";
                }
                else if (length == 0)
                {
                    result += "\\ufffd"; // no character of UTF-8
                }
                else if ((unsigned char)c < 32)
                {
                    const char* digits = "0123456789abcdef";
                    result += std::string ("\\u00") + digits[c >> 4] + digits[c & 15];
                }
                else
                {
                    result += text.substr (i, length);
                }
                i += std::max (length, std::size_t (1));
            }
            return result + "\"";
        }

        std::string
        toJson (const Value& value)
        {
            if (const std::int64_t* number = std::get_if<std::int64_t> (&value))
            {
                return std::to_string (*number);
            }
            if (const bool* flag = std::get_if<bool> (&value))
            {
                return *flag ? "true" : "false";
            }
            if (const std::string* text = std::get_if<std::string> (&value))
            {
                return quoteJson (*text);
            }
            if (const std::vector<std::string>* texts =
                    std::get_if<std::vector<std::string>> (&value))
            {
                std::string result = "[";
                for (const std::string& text : *texts)
                {
                    result += (result.size () == 1 ? "" : ", ") + quoteJson (text);
                }
                return result + "]";
            }
            return "null";
        }

        std::vector<std::string>
        splitLines (const std::string& text)
        {
            std::vector<std::string> result;
            std::istringstream lines (text);
            for (std::string line; std::getline (lines, line);)
            {
                result.push_back (line);
            }
            return result;
        }

        std::string
        indent (const std::string& text, const std::string& prefix)
        {
            std::string result;
            for (const std::string& line : splitLines (text))
            {
                result += prefix + line + '\n';
            }
            return result;
        }

        struct Found
        {
            std::int64_t id;
            std::string name;
            std::string kind;
        };

        /** Finds the answers. */
        class Reader
        {
        public:
            explicit Reader (sqlite3* database)
                : m_database (database)
            {
                m_current = std::filesystem::current_path ();
                m_directory = m_current;
                Statement directory (database,
                                     "SELECT value FROM facts_of_all WHERE name = 'directory'");
                if (directory.next ())
                {
                    m_directory = directory.getText (0);
                }
            }

            /** The symbols that a name can mean: its full name, or the end of it. */
            std::vector<Found>
            find (const std::string& name) const
            {
                std::vector<Found> result;
                Statement all (m_database, "SELECT id, name, kind FROM symbols ORDER BY name");
                while (all.next ())
                {
                    std::string full = all.getText (1);
                    if (full == name)
                    {
                        return {Found{all.getNumber (0), full, all.getText (2)}};
                    }
                    if (full.size () > name.size () &&
                        full.compare (full.size () - name.size (), name.size (), name) == 0 &&
                        std::strchr (":/.", full[full.size () - name.size () - 1]) != nullptr)
                    {
                        result.push_back (Found{all.getNumber (0), full, all.getText (2)});
                    }
                }
                return result;
            }

            std::vector<Entry>
            show (std::int64_t id) const
            {
                return readSymbols ("s.id = ?1 OR s.owner = ?1 ORDER BY s.id <> ?1, s.id", id,
                                    true);
            }

            /** What others can use of a module, or nothing if there is no such module. */
            std::optional<std::vector<Entry>>
            showModule (const std::string& name) const
            {
                Statement module (m_database,
                                  "SELECT id, version, path FROM modules WHERE name = ?");
                if (!module.with (name).next ())
                {
                    return std::nullopt;
                }
                std::vector<std::string> dependencies;
                Statement names (m_database,
                                 "SELECT name FROM dependencies WHERE module = ? ORDER BY name");
                for (names.with (module.getNumber (0)); names.next ();)
                {
                    dependencies.push_back (names.getText (0));
                }
                Entry entry;
                entry.values = {{"name", name},
                                {"kind", "module"},
                                {"version", module.getText (1)},
                                {"file", getPath (module.getText (2))},
                                {"dependencies", dependencies}};
                entry.text =
                    module.getText (2) + ": module " + name + " " + module.getText (1) + "\n";
                for (const std::string& dependency : dependencies)
                {
                    entry.text += "    uses the module " + dependency + "\n";
                }
                std::vector<Entry> result{entry};
                for (const Entry& symbol : readSymbols (
                         "s.isPublic AND f.module = ?1 AND NOT f.isTest AND s.name NOT LIKE '%<%' "
                         "AND (s.owner IS NULL "
                         "OR (SELECT o.isPublic FROM symbols o WHERE o.id = s.owner)) "
                         "ORDER BY f.path, coalesce (s.owner, s.id), s.owner IS NOT NULL, "
                         "s.line, s.id",
                         module.getNumber (0), false))
                {
                    result.push_back (symbol);
                }
                addInherited (module.getNumber (0), result);
                return result;
            }

            /**
             * What the public classes of a module inherit from classes that are not public. For
             * others it belongs to the public ones, and they never see the names of these.
             */
            void
            addInherited (std::int64_t module, std::vector<Entry>& entries) const
            {
                Statement classes (m_database, R"(
                    SELECT s.id, s.name FROM symbols s JOIN files f ON f.id = s.file
                    WHERE s.kind = 'class' AND s.isPublic AND f.module = ? AND NOT f.isTest
                    ORDER BY f.path, s.id)");
                Statement bases (m_database, R"(
                    SELECT t.id, t.name, t.isPublic FROM uses u JOIN symbols t ON t.id = u.target
                    WHERE u.user = ? AND u.kind = 'inherits from')");
                Statement interfaces (m_database, R"(
                    SELECT DISTINCT t.name FROM uses u JOIN symbols t ON t.id = u.target
                    WHERE u.user = ? AND u.kind = 'implements' AND NOT t.isPublic)");
                Statement members (m_database, "SELECT name FROM symbols WHERE owner = ?");
                for (classes.with (module); classes.next ();)
                {
                    std::string name = classes.getText (1);
                    std::int64_t id = classes.getNumber (0);
                    std::set<std::string> known; // a nearer class replaces them
                    auto hide = [&] (const std::string& parent, const std::string& others)
                    {
                        for (Entry& entry : entries)
                        {
                            if (std::get<std::string> (entry.values[0].second) == name)
                            {
                                replaceParent (entry, parent, others);
                            }
                        }
                    };
                    while (true)
                    {
                        for (interfaces.with (id); interfaces.next ();)
                        {
                            hide (interfaces.getText (0), "");
                            for (Entry& entry : entries)
                            {
                                removeFact (entry, "is also called through " +
                                                       interfaces.getText (0) + ".");
                            }
                        }
                        for (members.with (id); members.next ();)
                        {
                            known.insert (getLastName (members.getText (0)));
                        }
                        if (!bases.with (id).next () || bases.getNumber (2) != 0)
                        {
                            break;
                        }
                        id = bases.getNumber (0);
                        std::string base = bases.getText (1);
                        std::string others; // what the base class has after its ':'
                        for (const Entry& entry : readSymbols ("s.id = ?1", id, false))
                        {
                            others = getParents (entry.text).second;
                        }
                        hide (base, others);
                        for (Entry& entry : entries)
                        {
                            removeFact (entry, "replaces " + base + ".");
                        }
                        for (Entry& entry :
                             readSymbols ("s.owner = ?1 AND s.isPublic AND "
                                          "s.kind IN ('function', 'field') ORDER BY s.id",
                                          id, false))
                        {
                            std::string full = std::get<std::string> (entry.values[0].second);
                            if (known.count (getLastName (full)) == 0)
                            {
                                replace (entry, base + ".", name + ".");
                                entries.push_back (entry);
                            }
                        }
                    }
                }
            }

            static std::string
            getLastName (const std::string& name)
            {
                return name.substr (name.rfind ('.') + 1);
            }

            /** Where the names after the ':' of a class begin, and these. */
            static std::pair<std::size_t, std::string>
            getParents (const std::string& text)
            {
                constexpr std::string_view SPACES = "    ";
                for (std::size_t start = 0; start < text.size ();)
                {
                    std::size_t end = std::min (text.find ('\n', start), text.size ());
                    std::string line = text.substr (start, end - start);
                    std::size_t skipped =
                        line.compare (0, SPACES.size (), SPACES) == 0 ? SPACES.size () : 0;
                    std::size_t found = line.find (" : ");
                    if (found != std::string::npos &&
                        (line.compare (skipped, 6, "class ") == 0 ||
                         line.compare (skipped, 13, "public class ") == 0))
                    {
                        return {start + found, line.substr (found + 3)};
                    }
                    start = end + 1;
                }
                return {std::string::npos, ""};
            }

            /** Puts others in the place of a name after the ':' of a class. */
            static void
            replaceParent (Entry& entry, const std::string& parent, const std::string& others)
            {
                std::string name = parent.substr (parent.find_last_of (":/") + 1);
                auto change = [&] (std::string& text)
                {
                    auto [start, parents] = getParents (text);
                    if (start == std::string::npos)
                    {
                        return;
                    }
                    std::string result;
                    int depth = 0;
                    for (std::size_t i = 0, first = 0; i <= parents.size (); ++i)
                    {
                        char next = i == parents.size () ? ',' : parents[i];
                        depth += next == '<' ? 1 : next == '>' ? -1 : 0;
                        if (next != ',' || depth != 0)
                        {
                            continue;
                        }
                        std::string part = parents.substr (first, i - first);
                        part = part == name ? others : part;
                        result += (result.empty () || part.empty () ? "" : ", ") + part;
                        first = i + 2; // after the space
                    }
                    text.replace (start, parents.size () + 3,
                                  result.empty () ? "" : " : " + result);
                };
                change (entry.text);
                for (auto& [key, value] : entry.values)
                {
                    if (std::string* text = std::get_if<std::string> (&value))
                    {
                        change (*text);
                    }
                }
            }

            /** Leaves out the facts that start with a text. */
            static void
            removeFact (Entry& entry, const std::string& start)
            {
                for (auto& [name, value] : entry.values)
                {
                    auto* facts = std::get_if<std::vector<std::string>> (&value);
                    for (std::size_t i = 0; facts != nullptr && i < facts->size ();)
                    {
                        if ((*facts)[i].compare (0, start.size (), start) != 0)
                        {
                            ++i;
                            continue;
                        }
                        std::string line = "      - " + (*facts)[i] + "\n";
                        std::size_t found = entry.text.find (line);
                        if (found != std::string::npos)
                        {
                            entry.text.erase (found, line.size ());
                        }
                        facts->erase (facts->begin () + std::ptrdiff_t (i));
                    }
                }
            }

            /** Replaces a text in all that is told about something. */
            static void
            replace (Entry& entry, const std::string& before, const std::string& after)
            {
                auto change = [&] (std::string& text)
                {
                    std::size_t found = text.find (before);
                    while (found != std::string::npos)
                    {
                        text.replace (found, before.size (), after);
                        found = text.find (before, found + after.size ());
                    }
                };
                change (entry.text);
                for (auto& [name, value] : entry.values)
                {
                    if (std::string* text = std::get_if<std::string> (&value))
                    {
                        change (*text);
                    }
                    else if (auto* lines = std::get_if<std::vector<std::string>> (&value))
                    {
                        for (std::string& line : *lines)
                        {
                            change (line);
                        }
                    }
                }
            }

            std::vector<Entry>
            findCallers (std::int64_t id) const
            {
                std::vector<Entry> result;
                std::string sql = R"(
                    SELECT f.path, u.line, s.name, u.kind, t.name, f.isTest
                    FROM uses u JOIN symbols t ON t.id = u.target JOIN symbols s ON s.id = u.user
                        JOIN files f ON f.id = s.file
                    WHERE u.kind <> 'comes from' AND t.id IN ()" +
                                  std::string (PARTS) + R"()
                    ORDER BY f.path, u.line, t.name, u.kind, s.name)";
                Statement uses (m_database, sql.c_str ());
                for (uses.with (id); uses.next ();)
                {
                    Entry entry;
                    entry.values = {
                        {"file", getPath (uses.getText (0))}, {"line", uses.getNumber (1)},
                        {"user", uses.getText (2)},           {"does", uses.getText (3)},
                        {"target", uses.getText (4)},         {"isTest", uses.getNumber (5) != 0}};
                    entry.text = getPlace (uses) + uses.getText (2) + " " + uses.getText (3) + " " +
                                 uses.getText (4) + "\n";
                    result.push_back (entry);
                }
                return result;
            }

            std::vector<Entry>
            findExceptions (std::int64_t id) const
            {
                std::vector<Entry> result;
                Statement exceptions (m_database, R"(
                    SELECT f.path, s.line, s.name, e.way
                    FROM exceptions e JOIN symbols s ON s.id = e.exception JOIN files f ON f.id = s.file
                    WHERE e.function = ? ORDER BY s.name)");
                for (exceptions.with (id); exceptions.next ();)
                {
                    Entry entry;
                    std::string way = exceptions.getText (3);
                    entry.values = {{"exception", exceptions.getText (2)},
                                    {"way", way},
                                    {"file", getPath (exceptions.getText (0))},
                                    {"line", exceptions.getNumber (1)}};
                    entry.text = exceptions.getText (2) +
                                 (way.empty () ? " is thrown here" : " comes from " + way) + "\n";
                    result.push_back (entry);
                }
                return result;
            }

            std::vector<Entry>
            findUnproved () const
            {
                std::vector<Entry> result;
                Statement checks (m_database, R"(
                    SELECT u.path, u.line, s.name, u.column, u.message
                    FROM unproved u LEFT JOIN symbols s ON s.id = u.function
                    ORDER BY u.path, u.line, u.column, u.message)");
                while (checks.next ())
                {
                    Entry entry;
                    entry.values = {{"file", getPath (checks.getText (0))},
                                    {"line", checks.getNumber (1)},
                                    {"column", checks.getNumber (3)},
                                    {"function", checks.isNull (2) ? Value () : checks.getText (2)},
                                    {"message", checks.getText (4)}};
                    entry.text = getPath (checks.getText (0)) + ":" + checks.getText (1) + ":" +
                                 checks.getText (3) + ": " + checks.getText (4) + "\n";
                    result.push_back (entry);
                }
                return result;
            }

            /** What to say if nothing names a function, since a call can still get to it. */
            std::string
            describeUnused (std::int64_t id) const
            {
                Statement others (m_database, R"(
                    SELECT DISTINCT t.name FROM uses u JOIN symbols t ON t.id = u.target
                    WHERE u.user = ? AND t.kind LIKE '%function'
                        AND u.kind IN ('replaces', 'implements') ORDER BY t.name)");
                others.with (id);
                std::string names;
                while (others.next ())
                {
                    names += (names.empty () ? "'" : ", '") + others.getText (0) + "'";
                }
                return names.empty ()
                           ? "nothing uses it"
                           : "nothing names it, but whoever calls " + names + " can get here";
            }

            /** Each class that inherits from another one. */
            std::vector<Entry>
            findInheritance () const
            {
                std::vector<Entry> result;
                Statement classes (m_database, R"(
                    SELECT f.path, s.line, s.name, t.name, f.isTest
                    FROM uses u JOIN symbols t ON t.id = u.target JOIN symbols s ON s.id = u.user
                        JOIN files f ON f.id = s.file
                    WHERE u.kind = 'inherits from' ORDER BY f.path, s.line)");
                while (classes.next ())
                {
                    Entry entry;
                    entry.values = {{"file", getPath (classes.getText (0))},
                                    {"line", classes.getNumber (1)},
                                    {"class", classes.getText (2)},
                                    {"base", classes.getText (3)},
                                    {"isTest", classes.getNumber (4) != 0}};
                    entry.text = getPlace (classes) + classes.getText (2) + " inherits from " +
                                 classes.getText (3) + "\n";
                    result.push_back (entry);
                }
                return result;
            }

            /** Each 'catch' that hides something from whoever looks for a mistake later. */
            std::vector<Entry>
            findCatches () const
            {
                std::vector<Entry> result;
                Statement rows (m_database, R"(
                    SELECT f.path, c.line, s.name, t.name, c.isSilent, e.name, w.way, c.id, f.isTest
                    FROM catches c JOIN symbols s ON s.id = c.function JOIN files f ON f.id = s.file
                        JOIN symbols t ON t.id = c.class
                        LEFT JOIN caught w ON w.catch = c.id LEFT JOIN symbols e ON e.id = w.exception
                    ORDER BY f.path, c.line, c.id, e.name)");
                std::int64_t last = 0;
                while (rows.next ())
                {
                    bool isSilent = rows.getNumber (4) != 0;
                    Entry entry;
                    entry.values = {{"file", getPath (rows.getText (0))},
                                    {"line", rows.getNumber (1)},
                                    {"function", rows.getText (2)},
                                    {"catches", rows.getText (3)},
                                    {"isSilent", isSilent},
                                    {"exception", rows.isNull (5) ? Value () : rows.getText (5)},
                                    {"way", rows.isNull (6) ? Value () : rows.getText (6)},
                                    {"isTest", rows.getNumber (8) != 0}};
                    if (rows.getNumber (7) != last)
                    {
                        entry.text = getPlace (rows) + rows.getText (2) + " catches " +
                                     rows.getText (3) +
                                     (isSilent ? " and does not use it\n" : ", and so\n");
                        last = rows.getNumber (7);
                    }
                    if (!rows.isNull (5))
                    {
                        std::string way = rows.getText (6);
                        entry.text += "    " + rows.getText (5) +
                                      (way.empty () ? ", which is thrown here"
                                                    : ", which comes from " + way) +
                                      "\n";
                    }
                    result.push_back (entry);
                }
                return result;
            }

            /**
             * What each 'switch' over an enum does with its values.
             *
             * @param   chosen
             *          only these values, or all if there is none
             */
            std::vector<Entry>
            findSwitches (std::int64_t id, const std::set<std::string>& chosen) const
            {
                std::vector<Entry> result;
                Statement rows (m_database, R"(
                    SELECT f.path, w.line, s.name, v.name, c.line, w.defaultLine, w.id, f.isTest
                    FROM switches w JOIN symbols s ON s.id = w.function JOIN files f ON f.id = s.file
                        JOIN symbols v ON v.owner = w.enum
                        LEFT JOIN cases c ON c.switch = w.id AND c.value = v.id
                    WHERE w.enum = ? ORDER BY f.path, w.line, w.id, v.id)");
                std::int64_t last = 0;
                for (rows.with (id); rows.next ();)
                {
                    std::string value = rows.getText (3);
                    if (!chosen.empty () && chosen.count (value) == 0)
                    {
                        continue;
                    }
                    bool hasCase = !rows.isNull (4);
                    bool hasDefault = !rows.isNull (5);
                    Value line;
                    if (hasCase || hasDefault)
                    {
                        line = rows.getNumber (hasCase ? 4 : 5);
                    }
                    Entry entry;
                    entry.values = {{"file", getPath (rows.getText (0))},
                                    {"line", rows.getNumber (1)},
                                    {"function", rows.getText (2)},
                                    {"value", value},
                                    {"goesTo", line},
                                    {"isDefault", !hasCase && hasDefault},
                                    {"isTest", rows.getNumber (7) != 0}};
                    std::string what = hasCase ? "goes to line " + rows.getText (4)
                                       : hasDefault
                                           ? "goes to 'default' in line " + rows.getText (5)
                                           : "has no case, so nothing happens";
                    if (rows.getNumber (6) != last)
                    {
                        entry.text = getPlace (rows) + rows.getText (2) + "\n";
                        last = rows.getNumber (6);
                    }
                    entry.text += "    " + value.substr (value.rfind ('.') + 1) + " " + what + "\n";
                    result.push_back (entry);
                }
                return result;
            }

            /** What uses something, also through others, the nearest first. */
            std::vector<Entry>
            findImpact (std::int64_t id) const
            {
                std::set<std::int64_t> known{id};
                std::set<std::int64_t> starts;
                std::vector<std::int64_t> current;
                Statement parts (m_database, PARTS);
                for (parts.with (id); parts.next ();)
                {
                    starts.insert (parts.getNumber (0));
                    current.push_back (parts.getNumber (0));
                }
                std::vector<Entry> result;
                Statement users (m_database, "SELECT DISTINCT user FROM uses WHERE target = ? "
                                             "AND kind <> 'comes from'");
                Statement describe (m_database, R"(
                    SELECT f.path, s.line, s.name, s.kind, f.isTest, s.name
                    FROM symbols s JOIN files f ON f.id = s.file WHERE s.id = ?)");
                for (std::int64_t distance = 1; !current.empty (); ++distance)
                {
                    std::vector<std::int64_t> next;
                    std::map<std::tuple<std::string, std::int64_t, std::string>, Entry> entries;
                    for (std::int64_t target : current)
                    {
                        for (users.with (target); users.next ();)
                        {
                            std::int64_t user = users.getNumber (0);
                            if (!known.insert (user).second)
                            {
                                continue;
                            }
                            if (starts.count (user) == 0)
                            {
                                next.push_back (user);
                            }
                            describe.with (user).next ();
                            Entry& entry = entries[{describe.getText (0), describe.getNumber (1),
                                                    describe.getText (2)}];
                            entry.values = {{"file", getPath (describe.getText (0))},
                                            {"line", describe.getNumber (1)},
                                            {"name", describe.getText (2)},
                                            {"kind", describe.getText (3)},
                                            {"isTest", describe.getNumber (4) != 0},
                                            {"distance", distance}};
                            entry.text =
                                getPlace (describe) + describe.getText (3) + " " +
                                describe.getText (2) +
                                (distance == 1
                                     ? " uses it"
                                     : " uses it through " + std::to_string (distance - 1) +
                                           (distance == 2 ? " other" : " others")) +
                                "\n";
                        }
                    }
                    for (const auto& entry : entries)
                    {
                        result.push_back (entry.second);
                    }
                    current = next;
                }
                return result;
            }

        private:
            sqlite3* m_database;
            std::filesystem::path m_current;
            std::filesystem::path m_directory; // where the paths in the database begin

            /** A path from the current directory. An old answer can be from another one. */
            std::string
            getPath (const std::string& path) const
            {
                return m_directory == m_current ? path
                                                : (m_directory / path)
                                                      .lexically_normal ()
                                                      .lexically_proximate (m_current)
                                                      .string ();
            }

            /** The beginning of a line about a place, from the first two columns. */
            std::string
            getPlace (const Statement& row) const
            {
                return getPath (row.getText (0)) + ":" + row.getText (1) + ": ";
            }

            /** Symbols with all that is known about them. */
            std::vector<Entry>
            readSymbols (const std::string& condition, std::int64_t id, bool isForOne) const
            {
                std::vector<Entry> result;
                std::string sql = R"(
                    SELECT f.path, s.line, s.name, s.kind, s.isPublic, s.comment, s.source, s.facts
                    FROM symbols s JOIN files f ON f.id = s.file WHERE )" +
                                  condition;
                Statement rows (m_database, sql.c_str ());
                for (rows.with (id); rows.next ();)
                {
                    Entry entry;
                    entry.values = {{"name", rows.getText (2)},
                                    {"kind", rows.getText (3)},
                                    {"file", getPath (rows.getText (0))},
                                    {"line", rows.getNumber (1)},
                                    {"isPublic", rows.getNumber (4) != 0},
                                    {"comment", rows.getText (5)},
                                    {"source", rows.getText (6)},
                                    {"facts", splitLines (rows.getText (7))}};
                    entry.text = getPlace (rows) + rows.getText (3) + " " + rows.getText (2) +
                                 "\n" + indent (rows.getText (5), "    /// ") +
                                 indent (rows.getText (6), "    ");
                    // the parts of a class are a list, and each can be asked for
                    if (!isForOne || result.empty ())
                    {
                        entry.text += indent (rows.getText (7), "      - ");
                    }
                    result.push_back (entry);
                }
                return result;
            }
        };

        void
        write (std::ostream& out, const std::vector<Entry>& entries, bool isJson,
               const std::string& ifNothing)
        {
            if (!isJson)
            {
                for (const Entry& entry : entries)
                {
                    out << entry.text;
                }
                out << (entries.empty () ? ifNothing + "\n" : "");
                return;
            }
            out << "[";
            for (std::size_t i = 0; i < entries.size (); ++i)
            {
                out << (i == 0 ? "\n" : ",\n") << "  {";
                bool isFirst = true;
                for (const auto& [name, value] : entries[i].values)
                {
                    out << (isFirst ? "" : ", ") << quoteJson (name) << ": " << toJson (value);
                    isFirst = false;
                }
                out << "}";
            }
            out << (entries.empty () ? "]\n" : "\n]\n");
        }
    }

    void
    Database::Releaser::operator() (sqlite3* database) const
    {
        sqlite3_close (database);
    }

    Database::Database (const std::filesystem::path& path, bool isReadOnly)
        : m_isReadOnly (isReadOnly)
    {
        std::string name = path.empty () ? ":memory:" : path.string ();
        std::error_code error;
        std::string journal = name + "-journal";
        if (!path.empty () && !std::filesystem::exists (path, error) &&
            std::filesystem::exists (journal, error))
        {
            // SQLite would remove it
            throw std::runtime_error (journal + ": this belongs to no database; if nobody needs "
                                                "it, remove it");
        }
        sqlite3* database = nullptr;
        int flags = isReadOnly ? SQLITE_OPEN_READONLY : SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE;
        int result = sqlite3_open_v2 (name.c_str (), &database, flags, nullptr);
        m_database.reset (database);
        if (result != SQLITE_OK)
        {
            throw std::runtime_error (name + ": cannot open the database");
        }
        sqlite3_busy_timeout (database, 10000); // another command may be writing
        try
        {
            // both at one time, since another command can be making the tables now
            Transaction transaction (database, false);
            std::int64_t application = getPragma ("application_id");
            Statement tables (database, "SELECT count (*) FROM sqlite_schema");
            if (application != APPLICATION &&
                (application != 0 || (tables.next () && tables.getNumber (0) != 0)))
            {
                throw std::runtime_error ("it belongs to another program");
            }
        }
        catch (const std::exception& mistake)
        {
            int code = sqlite3_errcode (database);
            bool isOther = code == SQLITE_OK || code == SQLITE_DONE || code == SQLITE_ROW ||
                           code == SQLITE_NOTADB || code == SQLITE_CORRUPT;
            throw std::runtime_error (isOther
                                          ? name + ": this is not a database of levain (" +
                                                mistake.what () + "); if nobody needs it, remove it"
                                          : name + ": " + mistake.what ());
        }
    }

    std::int64_t
    Database::getPragma (const std::string& name) const
    {
        Statement query (m_database.get (), ("PRAGMA " + name).c_str ());
        return query.next () ? query.getNumber (0) : 0;
    }

    bool
    Database::isEmpty () const
    {
        if (!hasTables ())
        {
            return true;
        }
        Statement query (m_database.get (), "SELECT 1 FROM facts_of_all");
        return !query.next (); // it may only have proofs
    }

    bool
    Database::hasTables () const
    {
        return getPragma ("user_version") == FORMAT; // otherwise it is new, or of another levain
    }

    void
    Database::makeTables ()
    {
        sqlite3* database = m_database.get ();
        std::vector<std::string> tables;
        {
            Statement names (database, "SELECT name FROM sqlite_schema WHERE type = 'table' "
                                       "AND name NOT LIKE 'sqlite!_%' ESCAPE '!'");
            while (names.next ())
            {
                tables.push_back (names.getText (0));
            }
        }
        bool hasProofs = hasTables ();
        for (const std::string& name : tables)
        {
            if (!hasProofs || name != "proofs")
            {
                execute (database, ("DROP TABLE \"" + name + "\"").c_str ());
            }
        }
        execute (database, TABLES);
        execute (database, PROOFS);
        execute (database, ("PRAGMA application_id = " + std::to_string (APPLICATION)).c_str ());
        execute (database, ("PRAGMA user_version = " + std::to_string (FORMAT)).c_str ());
    }

    std::optional<std::string>
    Database::findProof (const std::string& question)
    {
        try
        {
            if (!hasTables ())
            {
                return std::nullopt;
            }
            Statement query (m_database.get (),
                             "SELECT answer, hash, lastDay FROM proofs WHERE question = ?");
            if (!query.with (question).next () ||
                query.getText (1) != getProofHash (question, query.getText (0)))
            {
                return std::nullopt;
            }
            if (query.getNumber (2) != getDay ())
            {
                m_usedProofs.push_back (question);
            }
            return query.getText (0);
        }
        catch (const std::exception&)
        {
            return std::nullopt; // then it is proved again
        }
    }

    void
    Database::keepProofs (const std::map<std::string, std::string>& answers)
    {
        if (m_isReadOnly || (answers.empty () && m_usedProofs.empty ()))
        {
            return; // so others do not have to wait
        }
        sqlite3* database = m_database.get ();
        Transaction transaction (database, true);
        if (!hasTables ())
        {
            makeTables ();
        }
        execute (database, PROOFS);
        std::int64_t day = getDay ();
        Statement add (database, "INSERT OR REPLACE INTO proofs VALUES (?,?,?,?)");
        for (const auto& [question, answer] : answers)
        {
            add.with (question, answer, getProofHash (question, answer), day).run ();
        }
        Statement use (database, "UPDATE proofs SET lastDay = ? WHERE question = ?");
        for (const std::string& question : m_usedProofs)
        {
            use.with (day, question).run ();
        }
        Statement remove (database, "DELETE FROM proofs WHERE lastDay < ?");
        remove.with (day - KEPT_DAYS).run ();
        transaction.commit ();
        m_usedProofs.clear ();
    }

    bool
    Database::isCurrent (const std::string& stamp, bool hasProofs) const
    {
        if (isEmpty ())
        {
            return false;
        }
        Statement query (m_database.get (), "SELECT value FROM facts_of_all WHERE name = ?");
        return query.with (std::string ("stamp")).next () && query.getText (0) == stamp &&
               query.with (std::string ("hasProofs")).next () &&
               (!hasProofs || query.getText (0) == "1");
    }

    std::string
    Database::update (const Program& program, const std::vector<ModuleEntry>& modules,
                      const std::string& stamp, bool hasProofs)
    {
        sqlite3* database = m_database.get ();
        if (!hasProofs && isCurrent (stamp, false))
        {
            return ""; // nothing changed, and what is there may even be proved
        }
        Transaction transaction (database, true);
        std::map<std::string, std::set<std::string>> before; // the values of each enum
        if (!isEmpty ())
        {
            Statement values (database, "SELECT e.name, v.name FROM symbols v "
                                        "JOIN symbols e ON e.id = v.owner WHERE v.kind = 'value'");
            while (values.next ())
            {
                before[values.getText (0)].insert (values.getText (1));
            }
        }
        makeTables ();
        Statement add (database, "INSERT INTO facts_of_all VALUES (?,?)");
        add.with (std::string ("stamp"), stamp).run ();
        add.with (std::string ("hasProofs"), std::string (hasProofs ? "1" : "0")).run ();
        add.with (std::string ("module"), program.getModule ()).run ();
        add.with (std::string ("directory"), std::filesystem::current_path ().string ()).run ();
        Writer (database, program, hasProofs).write (modules);
        std::string notes = describeNewValues (program, before);
        transaction.commit ();
        return notes;
    }

    std::string
    Database::describeNewValues (const Program& program,
                                 const std::map<std::string, std::set<std::string>>& before) const
    {
        std::string notes;
        Reader reader (m_database.get ());
        for (const Symbol* symbol : program.enums)
        {
            auto old = before.find (symbol->name);
            std::set<std::string> added;
            std::string names;
            for (const Symbol* value : symbol->values)
            {
                if (old != before.end () && old->second.count (value->name) == 0)
                {
                    added.insert (value->name);
                    names += (names.empty () ? "" : ", ") + std::string (value->node->lexeme.text);
                }
            }
            if (added.empty ())
            {
                continue;
            }
            std::string switches;
            for (const Entry& entry : reader.findSwitches (reader.find (symbol->name)[0].id, added))
            {
                switches += entry.text;
            }
            if (!switches.empty ())
            {
                notes += symbol->name + " has the new " +
                         (added.size () == 1 ? "value " : "values ") + names +
                         ". Look at each 'switch' over it:\n" + switches;
            }
        }
        return notes;
    }

    bool
    Database::isQuestion (const Question& question)
    {
        if (question.kind == "unproved" || question.kind == "inherits" ||
            question.kind == "catches")
        {
            return question.name.empty ();
        }
        for (const char* kind : {"show", "callers", "exceptions", "switches", "impact"})
        {
            if (question.kind == kind)
            {
                return !question.name.empty ();
            }
        }
        return question.kind == "module";
    }

    Database::Answer
    Database::answer (const Question& question, bool isJson,
                      const std::optional<std::string>& stamp, bool hasProofs) const
    {
        Answer result;
        std::ostringstream out;
        std::ostringstream errors;
        {
            // others can replace everything between two questions, but not within this block
            Transaction transaction (m_database.get (), false);
            result.isCurrent = !isEmpty () && (!stamp || isCurrent (*stamp, hasProofs));
            result.isFound = result.isCurrent && find (out, errors, question, isJson);
        }
        result.text = out.str ();
        result.errors = errors.str ();
        return result;
    }

    bool
    Database::find (std::ostream& out, std::ostream& errors, const Question& question,
                    bool isJson) const
    {
        Reader reader (m_database.get ());
        if (question.kind == "unproved")
        {
            Statement proofs (m_database.get (),
                              "SELECT value FROM facts_of_all WHERE name = 'hasProofs'");
            if (!proofs.next () || proofs.getText (0) != "1")
            {
                errors << "levain: nothing was proved, so nobody knows\n";
                return false;
            }
            write (out, reader.findUnproved (), isJson, "everything is proved");
            return true;
        }
        if (question.kind == "inherits")
        {
            write (out, reader.findInheritance (), isJson, "no class inherits from another one");
            return true;
        }
        if (question.kind == "catches")
        {
            write (out, reader.findCatches (), isJson, "no 'catch' hides anything");
            return true;
        }
        if (question.kind == "module")
        {
            std::string name = question.name;
            Statement own (m_database.get (),
                           "SELECT value FROM facts_of_all WHERE name = 'module'");
            if (name.empty () && own.next ())
            {
                name = own.getText (0);
            }
            std::optional<std::vector<Entry>> entries = reader.showModule (name);
            if (!entries)
            {
                errors << "levain: there is no module '" << name << "' in this program\n";
                return false;
            }
            write (out, *entries, isJson, "");
            return true;
        }
        std::vector<Found> found = reader.find (question.name);
        if (found.size () != 1)
        {
            errors << "levain: " << (found.empty () ? "there is nothing named '" : "'")
                   << question.name << (found.empty () ? "'" : "' can be each of these:") << '\n';
            for (const Found& symbol : found)
            {
                errors << "    " << symbol.name << '\n';
            }
            return false;
        }
        const Found& symbol = found[0];
        bool isFunction = symbol.kind == "function" || symbol.kind == "test";
        if ((question.kind == "exceptions" && !isFunction) ||
            (question.kind == "switches" && symbol.kind != "enum"))
        {
            errors << "levain: '" << symbol.name << "' is no "
                   << (question.kind == "exceptions" ? "function" : "enum") << '\n';
            return false;
        }
        if (question.kind == "show")
        {
            write (out, reader.show (symbol.id), isJson, "");
        }
        else if (question.kind == "callers")
        {
            write (out, reader.findCallers (symbol.id), isJson, reader.describeUnused (symbol.id));
        }
        else if (question.kind == "exceptions")
        {
            write (out, reader.findExceptions (symbol.id), isJson, "it throws no exceptions");
        }
        else if (question.kind == "switches")
        {
            write (out, reader.findSwitches (symbol.id, {}), isJson,
                   "there is no 'switch' over it");
        }
        else
        {
            write (out, reader.findImpact (symbol.id), isJson, reader.describeUnused (symbol.id));
        }
        return true;
    }
}
