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
#include "constructors.hpp"
#include "program.hpp"
#include "system.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <list>
#include <tuple>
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
                , m_i64 (program.getBasicType ("int64"))
                , m_f64 (program.getBasicType ("float64"))
                , m_bool (program.getBasicType ("bool"))
                , m_str (program.getBasicType ("String"))
                , m_char (program.getBasicType ("char"))
                , m_nothing (program.getBasicType ("nothing"))
                , m_none (program.getBasicType ("null"))
            {
            }

            void
            check ()
            {
                for (const char* name : {"print",
                                         "copy",
                                         "old",
                                         "visited",
                                         "array",
                                         "append",
                                         "contains",
                                         "appendAll",
                                         "insert",
                                         "removeLast",
                                         "removeAt",
                                         "removeSwap",
                                         "removeRange",
                                         "truncate",
                                         "clear",
                                         "resize",
                                         "fill",
                                         "swap",
                                         "reverse",
                                         "reserve",
                                         "shrinkToFit",
                                         "indexOf",
                                         "setMaxLength",
                                         "slice",
                                         "concat",
                                         "memoryUsed",
                                         "wrappingAdd",
                                         "wrappingSub",
                                         "wrappingMul",
                                         "saturatingAdd",
                                         "saturatingSub",
                                         "saturatingMul",
                                         "multiplyAdd",
                                         "convert",
                                         "fromNumber",
                                         "check",
                                         "characterAt",
                                         "writeTrace",
                                         "readName",
                                         "isStopped",
                                         "memoryAdd",
                                         "memoryClean",
                                         "memoryContains",
                                         "memoryGet",
                                         "memoryGetMutable",
                                         "memorySend",
                                         "memoryWait",
                                         "memoryWaitFirst",
                                         "memoryTake",
                                         "memoryFinish",
                                         "atomicGet",
                                         "atomicSet",
                                         "atomicCanAdd",
                                         "atomicGetAndAdd",
                                         "atomicCompareAndSet"})
                {
                    m_builtins[name] = m_program.addSymbol (SymbolKind::Builtin, name, nullptr);
                }
                m_builtins["slice"]->isReference = true; // a part of the array
                m_builtins["memoryGet"]->isReference = true; // what links lead to
                m_builtins["memoryGetMutable"]->isReference = true;
                m_builtins["memoryGetMutable"]->isMutable = true;
                std::vector<Node*> declarations;
                for (const SyntaxTree* tree : m_program.getTrees ())
                {
                    checkFile (tree);
                    for (Node* node = tree->getRoot ()->firstChild; node != nullptr;
                         node = node->next)
                    {
                        if (node->kind != NodeKind::Import)
                        {
                            declarations.push_back (node);
                            attempt ([&] { declare (node); });
                        }
                    }
                }
                for (const SyntaxTree* tree : m_program.getTrees ())
                {
                    addImports (tree);
                }
                for (Node* node : declarations)
                {
                    if (node->symbol == nullptr)
                    {
                        continue;
                    }
                    if (node->symbol->isTemplate)
                    {
                        attempt ([&] { checkTemplate (node, {}); });
                    }
                    else if (node->kind == NodeKind::Class)
                    {
                        node->symbol->isOpen = node->symbol->isInterface || hasVirtual (node);
                        m_classList.push_back (node->symbol);
                    }
                    else
                    {
                        attempt ([&] { resolveEnum (node); });
                    }
                }
                for (Symbol* symbol : m_classList)
                {
                    addConstants (symbol); // a type can need some, as in Grid<int64, SIZE>
                }
                // a template with new types adds a class to the list, which goes through this too
                for (Stage stage : {BASE, MEMBERS, ORDER, SIGNATURES, OVERRIDES})
                {
                    for (std::size_t i = 0; i < m_classList.size (); ++i)
                    {
                        // more about a class made from a template that is wrong would only confuse
                        if (m_stages[m_classList[i]] < stage &&
                            (m_classList[i]->instance == nullptr ||
                             m_broken.count (m_classList[i]) == 0))
                        {
                            takeStage (m_classList[i], stage);
                        }
                    }
                    if (stage == ORDER && m_program.diagnostics.empty ())
                    {
                        checkMessages ();
                    }
                    if (stage >= ORDER && !m_program.diagnostics.empty ())
                    {
                        return;
                    }
                    m_stage = stage;
                }
                m_classesAreKnown = true;
                for (std::size_t i = 0; i < m_program.functions.size (); ++i)
                {
                    Symbol* function = m_program.functions[i];
                    if (m_broken.count (function->owner) == 0) // its signature can be missing
                    {
                        checkFunction (function);
                    }
                }
                for (const Symbol* symbol : m_classList)
                {
                    if (m_broken.count (symbol) == 0)
                    {
                        requireShared (symbol);
                        requireImmutable (symbol);
                        attempt ([&] { requireNoConstructor (symbol); });
                    }
                }
                if (m_program.diagnostics.empty ())
                {
                    for (const Symbol* function : m_program.functions)
                    {
                        requireNoVirtual (function);
                        attempt ([&] { requireRelease (function); });
                    }
                }
                if (m_program.diagnostics.empty ())
                {
                    findPlaces ();
                }
                // whether something changes is only clear if everything else is right
                if (m_program.diagnostics.empty ())
                {
                    findChangedPlaces ();
                    for (Symbol* symbol : m_classList)
                    {
                        requireConstFields (symbol);
                    }
                    for (const auto& [symbol, message] : m_unchanged)
                    {
                        requireChange (symbol, message);
                    }
                    for (Symbol* function : m_program.functions)
                    {
                        const Symbol* singleton = function->singleton;
                        if (singleton != nullptr && singleton->isMutable &&
                            !function->node->isPublic && m_changed.count (singleton) == 0)
                        {
                            requireChange (function, "nothing changes this singleton, so write "
                                                     "'const' before its type");
                        }
                    }
                    requireUsedImports ();
                }
                findUsedInterfaces ();
                m_program.keepOnly (findUsedTrees ()); // 'sort' can be another function
            }

        private:
            typedef std::map<std::string, Symbol*, std::less<>> Scope;

            /** What the parameters of a template stand for. */
            typedef std::map<std::string_view, const Type*> Bindings;

            /** What is known about a class. Each step needs the ones before it of all classes. */
            enum Stage
            {
                NEW,
                BASE,
                MEMBERS,
                ORDER,
                SIGNATURES,
                OVERRIDES
            };

            /** A for loop over a slice. */
            struct Loop
            {
                Symbol* values; // the slice, if it is a variable, for visited ()
                std::vector<const Symbol*> changes; // the variables whose elements it can go through
                const Symbol* field; // the only field of the variable that it goes through
                const Node* part;    // the part of a Context that it goes through, or nothing
            };

            Program& m_program;
            const Type* m_i64;
            const Type* m_f64;
            const Type* m_bool;
            const Type* m_str;
            const Type* m_char;
            const Type* m_nothing;
            const Type* m_none;
            /** The classes and enums of each file, by the names that it has for them. */
            std::map<const SyntaxTree*, Scope> m_classes;
            std::map<std::string, const Symbol*> m_mains; // by module
            Scope m_fullNames; // all of them, as in bank:transfer/Limits
            std::set<std::pair<const SyntaxTree*, const Symbol*>> m_used; // by which file
            std::set<const Symbol*> m_constants; // those that are checked, or are about to be
            Scope m_builtins;
            Symbol* m_class = nullptr; // whose code is checked
            std::set<const Symbol*> m_changed; // variables and fields that something changes
            std::vector<Symbol*> m_locals;
            std::set<const Symbol*> m_sharing; // the locals that share an object with another name
            std::vector<Scope> m_scopes;
            std::set<Symbol*> m_present; // optional variables that are known to have a value
            /** Variables of transactions that have a value, or nothing if no path comes there. */
            typedef std::optional<std::set<Symbol*>> Carried;
            Carried m_carried; // where the last block has ended
            Carried* m_atBreak = nullptr; // for the 'switch' that a 'break' leaves, and no loop
            std::map<Symbol*, int> m_classState;
            std::vector<Loop> m_loops;
            /** Variables that can change and whose elements are returned, and where. */
            std::vector<std::pair<const Node*, const Symbol*>> m_returned;
            Symbol* m_function = nullptr;
            int m_context = 0;

            /** An '@context (shop)', with those around it. What is made in it belongs to 'shop'. */
            struct NamedBlock
            {
                const NamedBlock* outer;
                int depth; // that of m_context in it
                const Node* place; // 'shop', or a field as 'this.shop'
                const Symbol* home;
            };

            std::list<NamedBlock> m_namedBlocks;
            const NamedBlock* m_namedBlock = nullptr;
            std::map<const Node*, const NamedBlock*> m_blocksOfNodes;
            std::map<const Symbol*, const NamedBlock*> m_blocksOfVariables;
            int m_loopDepth = 0;
            int m_rounds = 0; // all loops around, also those around a 'finally'
            int m_switchDepth = 0;

            /** The '@parallel' loop around this: its first scope, and how deep it is. */
            struct Parallel
            {
                std::size_t scope = 0; // or there is none
                int loopDepth = 0;
                int switchDepth = 0;
            };

            Parallel m_parallel;
            bool m_inEnsures = false;
            bool m_inOld = false;
            bool m_inInvariant = false;
            bool m_inContract = false;
            bool m_breaksNew = false; // whether a constructor changes what an invariant reads
            bool m_inFinally = false;

            ////////////////////////////////////////////////////////////////////
            // Mistakes
            ////////////////////////////////////////////////////////////////////

            void
            report (const Node* node, const char* name, const std::string& message)
            {
                m_program.diagnostics.push_back (diagnose (node, name, message));
            }

            [[noreturn]] void
            fail (const Node* node, const char* name, const std::string& message)
            {
                report (node, name, message);
                throw Mistake ();
            }

            [[noreturn]] void
            unsupported (const Node* node, const std::string& what)
            {
                fail (node, "not-supported", what + " is not supported yet");
            }

            template <class Action>
            void
            attempt (Action action)
            {
                std::set<Symbol*> present = m_present;
                try
                {
                    action ();
                }
                catch (const Mistake&)
                {
                    // it is reported; go on with the next one, without what only a part of this one
                    // knew
                    m_present = std::move (present);
                }
            }

            ////////////////////////////////////////////////////////////////////
            // Declarations
            ////////////////////////////////////////////////////////////////////

            /** Checks that several tasks can use an object of a '@shared' class at once. */
            void
            requireShared (const Symbol* symbol)
            {
                if (!isMarkedShared (symbol))
                {
                    std::vector<const Symbol*> parents (symbol->interfaces.begin (),
                                                        symbol->interfaces.end ());
                    if (symbol->base != nullptr)
                    {
                        parents.push_back (symbol->base);
                    }
                    for (const Symbol* parent : parents)
                    {
                        if (isMarkedShared (parent))
                        {
                            report (symbol->node, "wrong-shared",
                                    "'" + parent->name + "' is '@shared', so '" + symbol->name +
                                        "' has to be it too");
                            return;
                        }
                    }
                    return;
                }
                bool isReported = false;
                auto contains = [] (const std::vector<Symbol*>& fields, const Symbol* field)
                {
                    return std::find (fields.begin (), fields.end (), field) != fields.end ();
                };
                for (const Symbol* field : symbol->fields)
                {
                    const std::string reason = getUnsharedField (field);
                    if (!reason.empty ())
                    {
                        const bool isOwn =
                            symbol->base == nullptr || !contains (symbol->base->fields, field);
                        report (isOwn ? field->node : symbol->node, "wrong-shared",
                                "several tasks can use a '@shared' object at once, and " + reason +
                                    (field->isMutable && !field->isReference
                                         ? "; a 'SharedContext' can have what changes"
                                         : ""));
                        isReported = true;
                    }
                }
                if (const std::string reason = getUnshared (symbol);
                    !isReported && !reason.empty ())
                {
                    report (symbol->node, "wrong-shared",
                            "several tasks can use a '@shared' object at once, and " + reason);
                }
            }

            /** Checks that nothing in an object of an '@immutable' class can change. */
            void
            requireImmutable (const Symbol* symbol)
            {
                if (!isImmutable (symbol))
                {
                    std::vector<const Symbol*> parents (symbol->interfaces.begin (),
                                                        symbol->interfaces.end ());
                    parents.push_back (symbol->base);
                    for (const Symbol* parent : parents)
                    {
                        if (parent != nullptr && isImmutable (parent))
                        {
                            report (symbol->node, "wrong-immutable",
                                    "'" + parent->name + "' is '@immutable', so '" + symbol->name +
                                        "' has to be it too");
                            return;
                        }
                    }
                    return;
                }
                if (symbol->base != nullptr && !isImmutable (symbol->base))
                {
                    report (symbol->node, "wrong-immutable",
                            "'" + symbol->base->name + "' is not '@immutable', so '" +
                                symbol->name + "' cannot be it");
                    return;
                }
                const std::size_t inherited =
                    symbol->base == nullptr ? 0 : symbol->base->fields.size ();
                for (std::size_t i = inherited; i < symbol->fields.size (); ++i)
                {
                    const Symbol* field = symbol->fields[i];
                    const std::string reason = getChanging (field);
                    if (!reason.empty ())
                    {
                        report (field->node, "wrong-immutable",
                                "an '@immutable' object never changes, and " + reason);
                    }
                    else if (field->isMutable)
                    {
                        report (field->node, "wrong-immutable",
                                "an '@immutable' object never changes, so '" + field->name +
                                    "' has to be 'const'");
                    }
                }
                for (const auto& [name, member] : symbol->members)
                {
                    if (member->kind != SymbolKind::Function || member->owner != symbol ||
                        member->node->isStatic)
                    {
                        continue;
                    }
                    // a template has no parameters with types, but it says 'const' too
                    if (!member->node->firstChild->next->firstChild->isConst)
                    {
                        report (member->node, "wrong-immutable",
                                "an '@immutable' object never changes, so write 'const' after "
                                "the ')'");
                    }
                }
            }

            /** In a module, a file is one class or enum with the same name. */
            void
            checkFile (const SyntaxTree* tree)
            {
                const std::string& name = tree->getName ();
                if (name.empty ())
                {
                    return;
                }
                const Node* first = tree->getRoot ()->firstChild;
                while (first != nullptr && first->kind == NodeKind::Import)
                {
                    first = first->next;
                }
                std::string own = getSimpleName (name);
                if (first == nullptr)
                {
                    m_program.diagnostics.push_back (
                        Diagnostic{tree->getPath (), 1, 1, "wrong-name",
                                   "there is no class '" + own + "' in this file"});
                }
                else if (first->lexeme.text != own)
                {
                    report (first, "wrong-name",
                            "a file has the name of its class, so this one has to be '" + own +
                                "'");
                }
                else if (first->next != nullptr)
                {
                    report (first->next, "wrong-name",
                            "a file of a module has only one class or enum, so '" +
                                std::string (first->next->lexeme.text) +
                                "' needs a file of its own");
                }
            }

            /** The name of the class in a full name such as bank:transfer/Limits. */
            static std::string
            getSimpleName (std::string_view name)
            {
                return std::string (name.substr (name.find_last_of (":/") + 1));
            }

            void
            requireNewName (const Node* node, const std::string& name)
            {
                if (m_program.getBasicType (name) != nullptr || name == "Memory" ||
                    m_classes[node->tree].count (name) != 0)
                {
                    fail (node, "name-taken", "there is already something named '" + name + "'");
                }
            }

            void
            addImports (const SyntaxTree* tree)
            {
                std::string_view last;
                for (Node* node = tree->getRoot ()->firstChild;
                     node != nullptr && node->kind == NodeKind::Import; node = node->next)
                {
                    attempt ([&] { addImport (node, last); });
                    last = node->lexeme.text;
                }
            }

            void
            addImport (Node* node, std::string_view last)
            {
                std::string_view name = node->lexeme.text;
                std::string other (name.substr (0, name.find (':')));
                if (node->tree->getName ().empty () && other != SYSTEM_MODULE)
                {
                    fail (node, "wrong-import",
                          "a file outside of a module can only import from '" +
                              std::string (SYSTEM_MODULE) + "'");
                }
                if (name == last)
                {
                    fail (node, "name-taken", "this is imported already");
                }
                if (name < last)
                {
                    fail (node, "wrong-import",
                          "imports are sorted, so this one goes before '" + std::string (last) +
                              "'");
                }
                std::string module = node->tree->getModule ();
                if (!m_program.canUse (node->tree, other))
                {
                    fail (node, "wrong-import",
                          "'" + module + "' does not depend on '" + other +
                              "'; its module.toml says what it depends on");
                }
                auto found = m_fullNames.find (name);
                if (found == m_fullNames.end ())
                {
                    fail (node, "unknown-name", "there is no '" + std::string (name) + "'");
                }
                if (name == node->tree->getName ())
                {
                    fail (node, "wrong-import", "a file knows its own class without an import");
                }
                if (other != module && !found->second->node->isPublic)
                {
                    fail (node, "not-public", "'" + std::string (name) + "' is not public");
                }
                if (found->second->node->tree->isTest () && !node->tree->isTest ())
                {
                    fail (node, "wrong-import",
                          "'" + std::string (name) +
                              "' is below a test directory, so only tests can use it");
                }
                std::string own = getSimpleName (name);
                const Node* alias = node->firstChild;
                if (alias != nullptr && alias->lexeme.text == own)
                {
                    fail (alias, "wrong-import", "this is its name already");
                }
                if (alias != nullptr)
                {
                    own = alias->lexeme.text;
                }
                for (const char* ending : {EXCEPTION_NAME, ERROR_NAME})
                {
                    if (alias != nullptr && endsWith (own, ending) != endsWith (name, ending))
                    {
                        fail (alias, "wrong-name",
                              endsWith (own, ending)
                                  ? "'" + std::string (name) + "' has no name that ends in '" +
                                        ending + "', so the other name cannot either"
                                  : "the other name has to end in '" + std::string (ending) +
                                        "' too");
                    }
                }
                if (m_classes[node->tree].count (own) != 0 && alias == nullptr)
                {
                    fail (node, "name-taken",
                          "there is already something named '" + own +
                              "'; give this one another name with 'as'");
                }
                requireNewName (alias == nullptr ? node : alias, own);
                m_classes[node->tree][own] = found->second;
                node->symbol = found->second;
            }

            void
            requireUsedImports ()
            {
                for (const SyntaxTree* tree : m_program.getTrees ())
                {
                    for (const Node* node = tree->getRoot ()->firstChild;
                         node != nullptr && node->kind == NodeKind::Import; node = node->next)
                    {
                        if (m_used.count ({tree, node->symbol}) == 0)
                        {
                            report (node, "unused-import",
                                    "nothing in this file uses '" +
                                        std::string (node->lexeme.text) + "'");
                        }
                    }
                }
            }

            ////////////////////////////////////////////////////////////////////
            // Templates
            ////////////////////////////////////////////////////////////////////

            std::vector<Symbol*> m_classList;        // without the templates themselves
            std::map<const Symbol*, Stage> m_stages; // how much is known about each of them
            Stage m_stage = NEW;                     // what is known about all of them
            std::map<std::pair<const Symbol*, std::vector<const Type*>>, Symbol*> m_instances;
            std::set<const Symbol*> m_broken; // instances with a mistake, which is reported

            /** A place in the source. Everything that comes from the same template shares it. */
            typedef std::tuple<const SyntaxTree*, int, int> Place;
            std::set<Place> m_changedPlaces;
            /** What does not change in a template with some types, and what to say about it. */
            std::vector<std::pair<const Symbol*, std::string>> m_unchanged;

            /**
             * Does something that has nothing to do with the function that is checked. So it does
             * not see the variables of that, or whether this is in a contract.
             */
            template <class Action>
            void
            stepOut (Action action)
            {
                auto scopes = std::exchange (m_scopes, {});
                auto group = std::exchange (m_group, nullptr);
                auto catching = std::exchange (m_catching, 0);
                auto parallel = std::exchange (m_parallel, {});
                auto firstPart = std::exchange (m_firstPart, 0);
                auto present = std::exchange (m_present, {});
                auto loops = std::exchange (m_loops, {});
                auto bound = std::exchange (m_bound, {});
                Symbol* own = m_class;
                Symbol* function = std::exchange (m_function, nullptr);
                int context = std::exchange (m_context, 0);
                const NamedBlock* namedBlock = std::exchange (m_namedBlock, nullptr);
                bool inEnsures = std::exchange (m_inEnsures, false);
                bool inOld = std::exchange (m_inOld, false);
                bool inInvariant = std::exchange (m_inInvariant, false);
                bool inContract = std::exchange (m_inContract, false);
                bool inFinally = std::exchange (m_inFinally, false);
                const Symbol* target = std::exchange (m_target, nullptr);
                bool hasTarget = std::exchange (m_hasTarget, false);
                const Node* targetArray = std::exchange (m_targetArray, nullptr);
                action (); // it reports mistakes, and throws none
                m_scopes = std::move (scopes);
                m_group = group;
                m_catching = catching;
                m_parallel = parallel;
                m_firstPart = firstPart;
                m_present = std::move (present);
                m_loops = std::move (loops);
                m_bound = std::move (bound);
                m_class = own;
                m_function = function;
                m_context = context;
                m_namedBlock = namedBlock;
                m_inEnsures = inEnsures;
                m_inOld = inOld;
                m_inInvariant = inInvariant;
                m_inContract = inContract;
                m_inFinally = inFinally;
                m_target = target;
                m_hasTarget = hasTarget;
                m_targetArray = targetArray;
            }

            void
            takeStage (Symbol* symbol, Stage stage)
            {
                stepOut ([&] { takeStageAlone (symbol, stage); });
            }

            void
            takeStageAlone (Symbol* symbol, Stage stage)
            {
                Stage before = m_stage;
                bool wereKnown = m_classesAreKnown;
                std::size_t mistakes = m_program.diagnostics.size ();
                m_stages[symbol] = stage;
                m_stage = Stage (stage - 1);
                m_classesAreKnown = stage > ORDER;
                m_class = symbol;
                switch (stage)
                {
                    case BASE:
                        if (symbol->node->declaredType != nullptr)
                        {
                            attempt ([&] { resolveBase (symbol); });
                        }
                        resolveInterfaces (symbol);
                        break;
                    case MEMBERS:
                        attempt ([&] { requireLimits (symbol); }); // all interfaces are known now
                        resolveMembers (symbol);
                        break;
                    case ORDER:
                        attempt ([&] { orderClass (symbol); });
                        break;
                    case SIGNATURES:
                        resolveSignatures (symbol);
                        break;
                    default:
                        if (symbol->base != nullptr && m_stages[symbol->base] < stage)
                        {
                            takeStage (symbol->base, stage); // what it promises holds here too
                        }
                        for (const auto& [name, member] : symbol->members)
                        {
                            const Symbol* function = member;
                            if (function->overridden != nullptr)
                            {
                                attempt ([&] { checkOverride (function); });
                            }
                        }
                        checkInterfaces (symbol);
                        attempt ([&] { checkReleasable (symbol); });
                        attempt ([&] { checkNamesOfSingleton (symbol); });
                }
                m_stage = before;
                m_classesAreKnown = wereKnown;
                if (m_program.diagnostics.size () != mistakes)
                {
                    m_broken.insert (symbol);
                }
            }

            /** Finds out as much about new classes as is known about all others. */
            void
            catchUp ()
            {
                std::size_t mistakes = m_program.diagnostics.size ();
                std::vector<const Symbol*> done;
                while (true)
                {
                    Symbol* next = nullptr;
                    for (Symbol* symbol : m_classList)
                    {
                        if (m_stages[symbol] < m_stage &&
                            (next == nullptr || m_stages[symbol] < m_stages[next]))
                        {
                            next = symbol;
                        }
                    }
                    if (m_stage >= ORDER && (next == nullptr || m_stages[next] >= ORDER))
                    {
                        if (m_program.diagnostics.size () == mistakes)
                        {
                            checkMessages ();
                        }
                        if (m_program.diagnostics.size () != mistakes)
                        {
                            break; // nobody can look through a class that contains itself
                        }
                    }
                    if (next == nullptr)
                    {
                        break;
                    }
                    done.push_back (next);
                    bool isBroken = m_broken.count (next) != 0 || m_broken.count (next->base) != 0;
                    for (const Symbol* interface : next->interfaces)
                    {
                        isBroken = isBroken || m_broken.count (interface) != 0;
                    }
                    if (isBroken)
                    {
                        m_broken.insert (next);
                        m_stages[next] = m_stage; // more about it would only be confusing
                        continue;
                    }
                    takeStage (next, Stage (m_stages[next] + 1));
                }
                if (m_program.diagnostics.size () != mistakes)
                {
                    m_broken.insert (done.begin (), done.end ());
                    m_messages.clear (); // a class can contain itself
                    throw Mistake ();
                }
            }

            static const Node*
            getTemplate (const Node* declaration)
            {
                for (const Node* node = declaration->firstChild->firstChild; node != nullptr;
                     node = node->next)
                {
                    if (node->kind == NodeKind::Template)
                    {
                        return node;
                    }
                }
                return nullptr;
            }

            /** The first type or constant that a template takes. One with functions may have none.
             */
            static const Node*
            getFirstType (const Node* declaration)
            {
                const Node* line = getTemplate (declaration);
                return line == nullptr ? nullptr : line->firstChild;
            }

            /** Whether these are the built-in functions that have no type in front of them. */
            static bool
            isPlainCall (const std::string& name)
            {
                static const std::set<std::string> PLAIN = {"print",   "copy",  "old",
                                                            "visited", "array", "check"};
                return PLAIN.count (name) != 0;
            }

            /** A call has only one meaning, so a parameter cannot take the place of 'copy'. */
            void
            requireOwnNames (const Node* declaration)
            {
                for (const Node* node = declaration->firstChild->next->firstChild; node != nullptr;
                     node = node->next)
                {
                    std::string name (node->lexeme.text);
                    if (node->lastChild->kind == NodeKind::FunctionType && isPlainCall (name))
                    {
                        fail (node, "wrong-name",
                              "'" + name +
                                  " (...)' has a meaning in the language already, "
                                  "so a function needs another name");
                    }
                }
            }

            /** The first parameter that is a function, or nothing. */
            static const Node*
            getFunctionParameter (const Node* declaration)
            {
                if (declaration->kind != NodeKind::Function)
                {
                    return nullptr;
                }
                for (const Node* node = declaration->firstChild->next->firstChild; node != nullptr;
                     node = node->next)
                {
                    if (node->lastChild->kind == NodeKind::FunctionType)
                    {
                        return node;
                    }
                }
                return nullptr;
            }

            /**
             * Checks what is clear about a template without its types: the names of other types.
             * All else is checked for each type that it is used with.
             */
            void
            checkTemplate (const Node* declaration, std::set<std::string_view> names)
            {
                const Node* first = getFirstType (declaration);
                if (declaration->kind == NodeKind::Function)
                {
                    requireOwnNames (declaration);
                }
                for (const Node* node = first; node != nullptr; node = node->next)
                {
                    std::string name (node->lexeme.text);
                    requireNewName (node, name);
                    if (!names.insert (node->lexeme.text).second)
                    {
                        failTwice (node);
                    }
                    if (node->kind == NodeKind::Parameter)
                    {
                        checkTypeNames (node->firstChild, {});
                        getConstantType (node);
                    }
                }
                for (const Node* node = first; node != nullptr; node = node->next)
                {
                    if (node->declaredType != nullptr)
                    {
                        checkAsked (node, names);
                    }
                }
                for (const Node* node = declaration->firstChild->next;
                     declaration->kind == NodeKind::Class && node != nullptr; node = node->next)
                {
                    if (names.count (node->lexeme.text) != 0)
                    {
                        failTwice (node);
                    }
                }
                if (declaration->kind == NodeKind::Function)
                {
                    for (const Node* node = first; node != nullptr; node = node->next)
                    {
                        if (!usesName (declaration->firstChild->next, node->lexeme.text))
                        {
                            fail (node, "wrong-template",
                                  std::string (node->kind == NodeKind::Parameter ? "the constants"
                                                                                 : "the types") +
                                      " of a function follow from its arguments, and no "
                                      "parameter has '" +
                                      std::string (node->lexeme.text) + "' in its type");
                        }
                    }
                }
                for (const Node* node = declaration->firstChild->next;
                     declaration->kind == NodeKind::Class && node != nullptr; node = node->next)
                {
                    if (node->kind == NodeKind::Function)
                    {
                        requireOwnNames (node);
                        requireNoStart (node);
                    }
                }
                checkTypeNames (declaration, names);
            }

            /** Checks what is after the ':' of a type that a template takes. */
            void
            checkAsked (const Node* parameter, const std::set<std::string_view>& names)
            {
                Node* limit = parameter->declaredType;
                checkTypeNames (limit, names);
                linkNames (limit, names);
                if (limit->symbol == nullptr || !limit->symbol->isInterface)
                {
                    fail (limit, "wrong-interface",
                          "'" + std::string (limit->lexeme.text) +
                              "' is no interface, and only one can stand after the ':' here");
                }
            }

            /** Notes the classes in a type, for who can see them. */
            void
            linkNames (Node* node, const std::set<std::string_view>& names)
            {
                if (node->kind == NodeKind::TypeName && names.count (node->lexeme.text) == 0 &&
                    m_program.getBasicType (node->lexeme.text) == nullptr)
                {
                    node->symbol = findClass (node, node->lexeme.text);
                }
                for (Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    linkNames (child, names);
                }
            }

            /** Checks that the types of a template have the interfaces that it asks for. */
            void
            requireLimits (const Symbol* symbol)
            {
                const Instance* instance = symbol->instance;
                if (instance == nullptr)
                {
                    return;
                }
                std::size_t next = 0;
                for (const Node* node = getFirstType (symbol->node); node != nullptr;
                     node = node->next)
                {
                    const Type* type = instance->types[next++];
                    if (node->declaredType == nullptr)
                    {
                        continue;
                    }
                    const Type* asked = findType (node->declaredType);
                    const Symbol* interface = asked == nullptr ? nullptr : getClass (asked);
                    if (interface == nullptr || !interface->isInterface)
                    {
                        throw Mistake (); // it is reported at the template itself
                    }
                    if (!isComparable (type, interface) &&
                        (getClass (type) == nullptr || !hasInterface (getClass (type), interface)))
                    {
                        bool isFloat = type->is (TypeKind::Float) && isComparison (interface);
                        fail (instance->use, "missing-interface",
                              "'" + instance->source->name + "' needs a '" +
                                  std::string (node->lexeme.text) + "' that is '" +
                                  interface->name + "', and " + type->name + " is not" +
                                  (isFloat ? ", since NaN has no place in an order" : ""));
                    }
                }
            }

            /** Whether an interface is a system:Comparable<T>. */
            static bool
            isComparison (const Symbol* interface)
            {
                return interface->instance != nullptr &&
                       interface->instance->source->name ==
                           std::string (SYSTEM_MODULE) + ":Comparable";
            }

            /** Whether it is a type with an order of its own, and the interface says just that. */
            bool
            isComparable (const Type* type, const Symbol* interface) const
            {
                return hasOrder (type) && isComparison (interface) &&
                       interface->instance->types.front () == type;
            }

            /** Whether values of a type have 'compareTo', although it is no class. */
            bool
            hasOrder (const Type* type) const
            {
                return type->is (TypeKind::Int) || type == m_char || type == m_str;
            }

            /** Checks that nothing in a template class has to run without anybody using it. */
            void
            requireNoStart (const Node* function)
            {
                bool isStart = function->isStatic && function->lexeme.text == "main";
                for (const Node* node = function->firstChild->firstChild; node != nullptr;
                     node = node->next)
                {
                    isStart = isStart ||
                              (node->kind == NodeKind::Annotation && node->lexeme.text == "test");
                }
                if (isStart)
                {
                    fail (function, "wrong-template",
                          "nobody says which types this class has here, so put '" +
                              std::string (function->lexeme.text) +
                              "' into a class that is no template");
                }
            }

            [[noreturn]] void
            failTwice (const Node* node)
            {
                fail (node, "name-taken",
                      "there is already something named '" + std::string (node->lexeme.text) + "'");
            }

            static bool
            usesName (const Node* node, std::string_view name)
            {
                if ((node->kind == NodeKind::TypeName || node->kind == NodeKind::Name) &&
                    node->lexeme.text == name)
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

            void
            checkTypeNames (const Node* node, const std::set<std::string_view>& names)
            {
                if (node->kind == NodeKind::Parameter && node->lexeme.text == "this")
                {
                    return; // nobody wrote its type
                }
                if (findShared (node) != nullptr)
                {
                    return; // its type follows from the argument, which is next to this
                }
                if (node->kind == NodeKind::TypeName && node->bound == nullptr &&
                    names.count (node->lexeme.text) != 0)
                {
                    if (node->firstChild != nullptr)
                    {
                        fail (node, "wrong-template",
                              "'" + std::string (node->lexeme.text) +
                                  "' stands for any type, so it has no types itself");
                    }
                    return;
                }
                if (node->kind == NodeKind::TypeName && node->bound == nullptr &&
                    m_program.getBasicType (node->lexeme.text) == nullptr &&
                    node->lexeme.text != "Memory")
                {
                    const Symbol* found = findClass (node, node->lexeme.text);
                    if (found == nullptr)
                    {
                        failUnknown (node);
                    }
                    requireTypes (node, found);
                }
                if (node->declaredType != nullptr)
                {
                    checkTypeNames (node->declaredType, names);
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    bool isInner =
                        child->kind == NodeKind::Function && getTemplate (child) != nullptr;
                    if (isInner)
                    {
                        attempt ([&] { checkTemplate (child, names); });
                    }
                    else if (child->kind != NodeKind::Template)
                    {
                        checkTypeNames (child, names);
                    }
                }
            }

            [[noreturn]] void
            failUnknown (const Node* node)
            {
                std::string name (node->lexeme.text);
                fail (node, "unknown-name",
                      "there is no type named '" + name + "'" + proposeImport (node, name));
            }

            /** Checks that a name has as many types after it as its class needs. */
            void
            requireTypes (const Node* node, const Symbol* symbol)
            {
                std::string name (node->lexeme.text);
                std::size_t count = countChildren (node);
                if (!symbol->isTemplate)
                {
                    if (count != 0)
                    {
                        fail (node, "wrong-template",
                              "'" + name + "' is no template, so leave out the '<...>'");
                    }
                    return;
                }
                std::size_t expected = countChildren (getTemplate (symbol->node));
                bool hasConstants = false;
                std::string example;
                for (const Node* child = getTemplate (symbol->node)->firstChild; child != nullptr;
                     child = child->next)
                {
                    bool isConstant = child->kind == NodeKind::Parameter;
                    hasConstants = hasConstants || isConstant;
                    example += isConstant               ? std::string (child->lexeme.text)
                               : child->next == nullptr ? "int64"
                                                        : "String";
                    example += child->next == nullptr ? "" : ", ";
                }
                std::string what = hasConstants ? "argument" : "type";
                what += expected == 1 ? "" : "s";
                if (count == 0)
                {
                    fail (node, "wrong-template",
                          "'" + name + "' is a template, so write its " +
                              (expected == 1 ? "" : std::to_string (expected) + " ") + what +
                              ", as in '" + name + "<" + example + ">'");
                }
                if (count != expected)
                {
                    fail (node, "wrong-arguments",
                          "'" + name + "' takes " + std::to_string (expected) + " " + what +
                              ", not " + std::to_string (count));
                }
            }

            static std::size_t
            countChildren (const Node* node)
            {
                std::size_t count = 0;
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    ++count;
                }
                return count;
            }

            /**
             * The class or function that a template is with its types. It has nodes of its own,
             * since the checker writes down what they mean, and that is not the same for each type.
             *
             * @param   use
             *          the node that needs it, for messages
             */
            Symbol*
            instantiate (const Symbol* source, const std::vector<const Type*>& types,
                         const Node* use)
            {
                Symbol*& known = m_instances[{source, types}];
                if (known != nullptr)
                {
                    if (m_broken.count (known) != 0)
                    {
                        throw Mistake ();
                    }
                    const_cast<Instance*> (known->instance)->addUse (use);
                    return known;
                }
                requireEnd (source, use);
                Instance* instance =
                    m_program.addInstance (Instance{source, types, nullptr, use, {use}});
                Bindings bindings;
                std::string name = source->name + "<";
                const Node* parameter = getFirstType (source->node);
                for (const Type* type : types)
                {
                    name += (name.back () == '<' ? "" : ", ") + type->name;
                    if (parameter != nullptr) // the functions come after them
                    {
                        bindings[parameter->lexeme.text] = type;
                        parameter = parameter->next;
                    }
                }
                name += ">";
                Node* node = clone (source->node, instance, bindings);
                Symbol* symbol = m_program.addSymbol (source->kind, name, node);
                known = symbol;
                instance->symbol = symbol;
                symbol->instance = instance;
                symbol->owner = source->owner;
                symbol->isInterface = source->isInterface;
                node->symbol = symbol;
                std::size_t mistakes = m_program.diagnostics.size ();
                bool isKnown = true;
                attempt ([&] { checkAnnotations (node, node->firstChild); });
                if (symbol->kind == SymbolKind::Class)
                {
                    Type type{TypeKind::Class, name};
                    type.symbol = symbol;
                    symbol->type = m_program.getType (type);
                    bindThis (node, symbol->type);
                    symbol->isOpen = symbol->isInterface || hasVirtual (node);
                    m_classList.push_back (symbol);
                    addConstants (symbol);
                    catchUp ();
                }
                else
                {
                    isKnown = false; // it can need something that is wrong, which is reported
                    stepOut (
                        [&]
                        {
                            m_class = symbol->owner;
                            attempt (
                                [&]
                                {
                                    requireLimits (symbol);
                                    addFunctions (symbol, use);
                                    resolveSignature (symbol);
                                    linkCaptures (symbol);
                                    isKnown = true;
                                });
                        });
                }
                if (m_program.diagnostics.size () != mistakes || !isKnown)
                {
                    m_broken.insert (symbol);
                    throw Mistake ();
                }
                if (symbol->kind == SymbolKind::Function)
                {
                    m_program.functions.push_back (symbol); // its body comes later
                }
                return symbol;
            }

            /** Checks that a template does not need itself with other types again and again. */
            void
            requireEnd (const Symbol* source, const Node* use)
            {
                int count = 0;
                const Node* first = use;
                while (first->instance != nullptr)
                {
                    count += first->instance->source->node->lexeme.text.data () ==
                             source->node->lexeme.text.data ();
                    first = first->instance->use;
                }
                if (count > 10)
                {
                    fail (
                        first, "wrong-template",
                        "'" + source->name + "' needs itself with other " +
                            (getFunctionParameter (source->node) != nullptr ? "lambdas" : "types") +
                            ", and that never ends");
                }
            }

            // the name of the class alone is no type, and nobody wrote it
            static void
            bindThis (Node* node, const Type* type)
            {
                for (Node* member = node->firstChild->next; member != nullptr;
                     member = member->next)
                {
                    if (member->kind == NodeKind::Function && !member->isStatic)
                    {
                        Node* parameter = member->firstChild->next->firstChild;
                        parameter->firstChild->next->bound = type;
                    }
                }
            }

            static Node*
            clone (const Node* node, const Instance* instance, const Bindings& bindings)
            {
                // a tree is only constant for those that read it
                SyntaxTree* tree = const_cast<SyntaxTree*> (node->tree);
                Node* result = tree->create (node->kind, node->lexeme);
                *result = *node;
                result->instance = instance;
                result->firstChild = nullptr;
                result->lastChild = nullptr;
                result->next = nullptr;
                if (node->kind == NodeKind::TypeName && node->bound == nullptr)
                {
                    auto found = bindings.find (node->lexeme.text);
                    result->bound = found == bindings.end () ? nullptr : found->second;
                }
                if (node->kind == NodeKind::Name)
                {
                    auto found = bindings.find (node->lexeme.text);
                    if (found != bindings.end ())
                    {
                        result->symbol = found->second->symbol; // a constant
                        result->type = found->second->element;
                    }
                }
                if (node->declaredType != nullptr)
                {
                    result->declaredType = clone (node->declaredType, instance, bindings);
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    Node* copy = clone (child, instance, bindings);
                    (result->firstChild == nullptr ? result->firstChild : result->lastChild->next) =
                        copy;
                    result->lastChild = copy;
                }
                return result;
            }

            /** The function that a call means, if that depends on the types of its arguments. */
            Symbol*
            chooseInstance (Node* call, Symbol* function, Bindings bindings = {})
            {
                if (!function->isTemplate)
                {
                    return function;
                }
                const Node* parameters = function->node->firstChild->next;
                const Node* first = parameters->firstChild;
                std::size_t expected = countChildren (parameters);
                if (!function->node->isStatic)
                {
                    first = first->next; // the object
                    --expected;
                }
                requireCount (call, function->name, countChildren (call) - 1, expected);
                Node* value = call->firstChild->next;
                for (const Node* parameter = first; parameter != nullptr;
                     parameter = parameter->next, value = value->next)
                {
                    bindLengths (parameter->firstChild->next, valueOf (value), function->node,
                                 bindings);
                }
                // a number has the type that it needs, so it says something only if nothing else
                // does
                std::vector<const Type*> lambdas = findLambdas (call, first);
                bindArguments (call, first, function, false, bindings);
                bindParameters (first, lambdas, function, bindings);
                findResults (first, lambdas, function, Round::Clear, bindings);
                bindArguments (call, first, function, true, bindings);
                findResults (first, lambdas, function, Round::Flexible, bindings);
                findResults (first, lambdas, function, Round::Rest, bindings);
                std::vector<const Type*> types;
                for (const Node* node = getFirstType (function->node); node != nullptr;
                     node = node->next)
                {
                    auto found = bindings.find (node->lexeme.text);
                    if (found == bindings.end ())
                    {
                        fail (call, "wrong-template",
                              "the arguments do not say what '" + std::string (node->lexeme.text) +
                                  "' of '" + function->name + "' is");
                    }
                    bool isValue = found->second->is (TypeKind::Constant);
                    if (isValue != (node->kind == NodeKind::Parameter))
                    {
                        fail (call, "wrong-template",
                              "'" + std::string (node->lexeme.text) + "' of '" + function->name +
                                  "' is " +
                                  (isValue ? "a type, and here it would be a value"
                                           : "a value, and here it would be a type"));
                    }
                    if (isValue)
                    {
                        const Type* type = getConstantType (node);
                        if (found->second->element != type)
                        {
                            fail (call, "wrong-template",
                                  "'" + std::string (node->lexeme.text) + "' of '" +
                                      function->name + "' is " + type->name +
                                      ", and here it would be " + found->second->element->name);
                        }
                    }
                    types.push_back (found->second);
                }
                types.insert (types.end (), lambdas.begin (), lambdas.end ());
                Symbol* instance = instantiate (function, types, call);
                replaceFunctions (call, first, instance);
                return instance;
            }

            /** Which lambdas say something about their results, in the order in which they are
             * asked. */
            enum class Round
            {
                Clear,    // the type does not depend on what is needed
                Flexible, // a number that is written, which has the type that it needs
                Rest      // null or '[]', which only say something if all else is known
            };

            /** Finds what the arguments that are no functions say about a template. */
            void
            bindArguments (Node* call, const Node* first, const Symbol* function, bool areFlexible,
                           Bindings& bindings)
            {
                Node* argument = call->firstChild->next;
                for (const Node* parameter = first; parameter != nullptr;
                     parameter = parameter->next, argument = argument->next)
                {
                    const Node* pattern = parameter->firstChild->next;
                    if (pattern->kind != NodeKind::FunctionType &&
                        isFlexible (argument) == areFlexible && !saysNothing (argument) &&
                        isOpenFor (function->node, pattern, bindings))
                    {
                        bind (pattern, infer (valueOf (argument), nullptr), function->node,
                              bindings);
                    }
                }
            }

            /** The same for the parameters of lambdas, which show their types. */
            void
            bindParameters (const Node* first, const std::vector<const Type*>& lambdas,
                            const Symbol* function, Bindings& bindings)
            {
                std::size_t next = 0;
                for (const Node* parameter = first; parameter != nullptr;
                     parameter = parameter->next)
                {
                    if (parameter->lastChild->kind == NodeKind::FunctionType)
                    {
                        bindFunction (parameter->lastChild, lambdas[next++]->symbol, function->node,
                                      bindings);
                    }
                }
            }

            static bool
            isFunction (const Symbol* symbol)
            {
                return symbol->type != nullptr && symbol->type->is (TypeKind::Function);
            }

            static Node*
            makeNode (const Node* place, NodeKind kind, std::string_view text,
                      std::initializer_list<Node*> children = {})
            {
                SyntaxTree* tree = const_cast<SyntaxTree*> (place->tree);
                Node* node = tree->create (kind, place->lexeme);
                node->lexeme.text = text;
                node->instance = place->instance;
                for (Node* child : children)
                {
                    addChild (node, child);
                }
                return node;
            }

            static void
            addChild (Node* node, Node* child)
            {
                (node->firstChild == nullptr ? node->firstChild : node->lastChild->next) = child;
                node->lastChild = child;
            }

            /** A parameter that nobody wrote, such as one for something that a lambda uses. */
            Node*
            makeCapture (const Node* place, std::string_view name, const Type* type)
            {
                Node* written = makeNode (place, NodeKind::TypeName, name);
                written->bound = type;
                Node* node = makeNode (place, NodeKind::Parameter, name,
                                       {makeNode (place, NodeKind::Annotations, ""), written});
                node->isConst = true;
                return node;
            }

            Symbol*
            addCapture (Symbol* function, const Node* place, std::string_view name,
                        const Type* type)
            {
                Node* node = makeCapture (place, name, type);
                addChild (function->node->firstChild->next, node);
                Symbol* symbol =
                    m_program.addSymbol (SymbolKind::Variable, std::string (name), node);
                symbol->isParameter = true;
                symbol->isCaptured = true;
                symbol->type = type;
                node->symbol = symbol;
                function->parameters.push_back (symbol);
                return symbol;
            }

            /** The lambdas that a call hands over, for the parameters that are functions. */
            std::vector<const Type*>
            findLambdas (Node* call, const Node* first)
            {
                std::vector<const Type*> lambdas;
                Node* argument = call->firstChild->next;
                for (const Node* parameter = first; parameter != nullptr;
                     parameter = parameter->next, argument = argument->next)
                {
                    if (parameter->lastChild->kind != NodeKind::FunctionType)
                    {
                        continue;
                    }
                    std::string name (parameter->lexeme.text);
                    if (argument->kind == NodeKind::Argument && argument->lexeme.text != name)
                    {
                        fail (argument, "wrong-arguments",
                              "expected the argument '" + name + "' here");
                    }
                    for (const Node* other = first;
                         argument->kind != NodeKind::Argument && other != nullptr;
                         other = other->next)
                    {
                        if (other != parameter && other->lastChild->kind == NodeKind::FunctionType)
                        {
                            fail (argument, "wrong-arguments",
                                  "'" + name + "' and '" + std::string (other->lexeme.text) +
                                      "' are both functions, so name them: '" + name + ": ...'");
                        }
                    }
                    Node* value = const_cast<Node*> (valueOf (argument));
                    requireNoMark (value, std::string (call->firstChild->lexeme.text));
                    Symbol* known =
                        value->kind == NodeKind::Name ? find (value->lexeme.text) : nullptr;
                    if (known != nullptr && isFunction (known))
                    {
                        lambdas.push_back (known->type);
                        continue;
                    }
                    if (value->kind != NodeKind::Lambda)
                    {
                        fail (value, "wrong-lambda",
                              "'" + name +
                                  "' is a function, so this has to be a lambda, "
                                  "as in '(const int64 a) => a + 1'");
                    }
                    lambdas.push_back (m_program.getFunction (makeFunction (value)));
                }
                return lambdas;
            }

            /**
             * Makes a function of a lambda. What it uses of the function around it are parameters
             * too, which cannot change. So all that holds for functions holds for it.
             */
            Symbol*
            makeFunction (Node* lambda)
            {
                if (lambda->symbol != nullptr)
                {
                    return lambda->symbol;
                }
                if (m_function == nullptr)
                {
                    unsupported (lambda, "a lambda outside of a function");
                }
                if (m_inContract || m_inInvariant)
                {
                    unsupported (lambda, "a lambda in a contract");
                }
                Node* body = lambda->lastChild;
                Node* written = lambda->firstChild;
                Node* parameters = makeNode (lambda, NodeKind::Parameters, "");
                Node* result = makeNode (lambda, NodeKind::Result, "");
                Node* node = makeNode (lambda, NodeKind::Function, "lambda",
                                       {makeNode (lambda, NodeKind::Annotations, ""), parameters,
                                        result, makeNode (lambda, NodeKind::Contracts, "")});
                node->isConst = true;
                Symbol* symbol = m_program.addSymbol (
                    SymbolKind::Function,
                    m_function->name + ".lambda" + std::to_string (++m_function->lambdaCount),
                    node);
                node->symbol = symbol;
                symbol->owner = m_class;
                symbol->enclosing = m_function;
                std::vector<Symbol*> used;
                findUsed (body, used);
                auto object = std::find_if (used.begin (), used.end (), [] (const Symbol* other)
                                            { return other->name == "this"; });
                node->isStatic = object == used.end ();
                if (object != used.end ())
                {
                    std::rotate (used.begin (), object, object + 1);
                    capture (symbol, lambda, used.front ());
                    used.erase (used.begin ());
                }
                std::set<std::string_view> names;
                for (Node* parameter = written->firstChild; parameter != nullptr;)
                {
                    Node* next = std::exchange (parameter->next, nullptr);
                    checkAnnotations (parameter, parameter->firstChild);
                    std::string name (parameter->lexeme.text);
                    if (find (name) != nullptr || !names.insert (parameter->lexeme.text).second)
                    {
                        fail (parameter, "name-taken",
                              "there is already something named '" + name +
                                  "'; choose another name");
                    }
                    addChild (parameters, parameter);
                    Symbol* own = m_program.addSymbol (SymbolKind::Variable, name, parameter);
                    own->isParameter = true;
                    own->type = resolveType (parameter->lastChild);
                    parameter->symbol = own;
                    symbol->parameters.push_back (own);
                    parameter = next;
                }
                for (Symbol* other : used)
                {
                    if (!isFunction (other))
                    {
                        capture (symbol, lambda, other);
                        continue;
                    }
                    Symbol* own = m_program.addSymbol (SymbolKind::Variable, other->name, node);
                    own->type = other->type;
                    for (const Symbol* inner : other->captures)
                    {
                        own->captures.push_back (addCapture (
                            symbol, lambda, m_program.keepName (inner->name), inner->type));
                        symbol->captures.push_back (own->captures.back ());
                        symbol->sources.push_back (inner);
                    }
                    symbol->functions.push_back (own);
                }
                addChild (node, makeNode (lambda, NodeKind::Block, "",
                                          {makeNode (lambda, NodeKind::Return, "return", {body})}));
                lambda->symbol = symbol;
                return symbol;
            }

            void
            capture (Symbol* function, const Node* lambda, Symbol* used)
            {
                if (used->type != nullptr && used->type->is (TypeKind::Task))
                {
                    fail (lambda, "wrong-task",
                          "a task stays in its block, so a lambda cannot use '" + used->name + "'");
                }
                std::string_view name = m_program.keepName (used->name);
                Node* use = makeNode (lambda, NodeKind::Name, name);
                const Type* type =
                    infer (use, nullptr); // without '?' if it is known not to be null
                function->captures.push_back (addCapture (function, lambda, name, type));
                function->sources.push_back (used);
            }

            /** Finds what an expression uses of the function around it. */
            void
            findUsed (const Node* node, std::vector<Symbol*>& used)
            {
                if (node->kind == NodeKind::Name)
                {
                    Symbol* symbol = find (node->lexeme.text);
                    if (symbol != nullptr &&
                        std::find (used.begin (), used.end (), symbol) == used.end ())
                    {
                        used.push_back (symbol);
                    }
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    findUsed (child, used);
                }
            }

            /** Compares a parameter that is a function with its lambda, as far as they agree. */
            void
            bindFunction (const Node* pattern, const Symbol* lambda, const Node* declaration,
                          Bindings& bindings)
            {
                const Node* parameter = pattern->lastChild->firstChild;
                for (const Symbol* own : lambda->parameters)
                {
                    if (!own->isCaptured && parameter != nullptr)
                    {
                        bind (parameter, own->type, declaration, bindings);
                        parameter = parameter->next;
                    }
                }
            }

            /** Finds what the lambdas of a call return, which can say what a template needs. */
            void
            findResults (const Node* first, const std::vector<const Type*>& lambdas,
                         const Symbol* function, Round round, Bindings& bindings)
            {
                std::size_t next = 0;
                for (const Node* parameter = first; parameter != nullptr;
                     parameter = parameter->next)
                {
                    if (parameter->lastChild->kind != NodeKind::FunctionType)
                    {
                        continue;
                    }
                    Symbol* lambda = lambdas[next++]->symbol;
                    const Node* pattern = parameter->lastChild->firstChild->firstChild;
                    if (lambda->type != nullptr)
                    {
                        bind (pattern, lambda->type, function->node, bindings);
                        continue;
                    }
                    const Node* value = getLambdaValue (lambda);
                    Round needed = saysNothing (value)  ? Round::Rest
                                   : isFlexible (value) ? Round::Flexible
                                                        : Round::Clear;
                    if (needed <= round || !isOpenFor (function->node, pattern, bindings))
                    {
                        findResult (lambda, pattern, function, bindings);
                    }
                }
            }

            static Node*
            getLambdaValue (const Symbol* lambda)
            {
                return lambda->node->lastChild->firstChild->firstChild;
            }

            /** Finds the type of the result of a lambda: that of its parameter, once it is known.
             */
            void
            findResult (Symbol* lambda, const Node* pattern, const Symbol* function,
                        Bindings& bindings)
            {
                std::size_t mistakes = m_program.diagnostics.size ();
                stepOut (
                    [&]
                    {
                        attempt (
                            [&]
                            {
                                if (isOpenFor (function->node, pattern, bindings))
                                {
                                    bindResult (lambda, pattern, function, bindings);
                                }
                                m_class = function->owner;
                                lambda->type =
                                    resolveType (clone (pattern, pattern->instance, bindings));
                            });
                    });
                if (m_program.diagnostics.size () != mistakes)
                {
                    throw Mistake ();
                }
                Node* result = lambda->node->firstChild->next->next;
                Node* written = makeNode (lambda->node, NodeKind::TypeName, "");
                written->bound = lambda->type;
                addChild (result, written);
                result->isConst = isPlain (lambda->type);
                m_program.functions.push_back (lambda); // its body comes later
            }

            void
            bindResult (Symbol* lambda, const Node* pattern, const Symbol* function,
                        Bindings& bindings)
            {
                Node* value = getLambdaValue (lambda);
                if (!saysNothing (value))
                {
                    m_function = lambda;
                    m_scopes.assign (1, Scope ());
                    for (const auto* symbols : {&lambda->parameters, &lambda->functions})
                    {
                        for (Symbol* symbol : *symbols)
                        {
                            addToScope (symbol);
                        }
                    }
                    bindLengths (pattern, value, function->node, bindings);
                    bind (pattern, infer (value, nullptr), function->node, bindings);
                }
                if (isOpenFor (function->node, pattern, bindings))
                {
                    fail (lambda->node, "wrong-lambda",
                          "nothing says which type this lambda returns");
                }
            }

            /** What a function looks like as a parameter: 'const bool (const T, const T)'. */
            static std::string
            describeFunction (const Type* result, const std::vector<const Type*>& parameters)
            {
                std::string text = (isPlain (result) ? "const " : "") + result->name + " (";
                for (std::size_t i = 0; i < parameters.size (); ++i)
                {
                    text += (i == 0 ? "const " : ", const ") + parameters[i]->name;
                }
                return text + ")";
            }

            /**
             * Takes the parameters that are functions away from an instance, since each only stands
             * for one lambda. What the lambdas use comes in at the end in their place.
             */
            void
            addFunctions (Symbol* instance, const Node* use)
            {
                Node* parameters = instance->node->firstChild->next;
                std::vector<Node*> functions;
                Node* child = std::exchange (parameters->firstChild, nullptr);
                parameters->lastChild = nullptr;
                while (child != nullptr)
                {
                    Node* next = std::exchange (child->next, nullptr);
                    if (child->lastChild->kind == NodeKind::FunctionType)
                    {
                        functions.push_back (child);
                    }
                    else
                    {
                        addChild (parameters, child);
                    }
                    child = next;
                }
                const std::vector<const Type*>& types = instance->instance->types;
                std::size_t next = types.size () - functions.size ();
                for (Node* node : functions)
                {
                    checkAnnotations (node, node->firstChild);
                    Symbol* lambda = types[next++]->symbol;
                    std::string name (node->lexeme.text);
                    Symbol* symbol = m_program.addSymbol (SymbolKind::Variable, name, node);
                    symbol->type = m_program.getFunction (lambda);
                    node->symbol = symbol;
                    instance->functions.push_back (symbol);
                    checkFunctionType (node, lambda, use);
                    for (const Symbol* inner : lambda->captures)
                    {
                        // nobody can write a name with a '_' in it
                        std::string_view own = m_program.keepName (name + "_" + inner->name);
                        addChild (parameters, makeCapture (node, own, inner->type));
                    }
                }
            }

            void
            checkFunctionType (const Node* parameter, const Symbol* lambda, const Node* use)
            {
                Node* result = parameter->lastChild->firstChild;
                const Type* type = resolveType (result->firstChild);
                requireNoException (use, type);
                if (isPlain (type) != result->isConst && !dependsOnTypes (result))
                {
                    fail (result, "missing-const",
                          isPlain (type)
                              ? "nobody can change this result, so write 'const " + type->name + "'"
                              : "this result belongs to the caller, who can "
                                "change it, so leave out 'const'");
                }
                std::vector<const Type*> expected;
                for (Node* node = result->next->firstChild; node != nullptr; node = node->next)
                {
                    expected.push_back (resolveType (node));
                }
                std::vector<const Type*> actual;
                for (const Symbol* own : lambda->parameters)
                {
                    if (!own->isCaptured)
                    {
                        actual.push_back (own->type);
                    }
                }
                if (type != lambda->type || expected != actual)
                {
                    fail (use, "wrong-lambda",
                          "'" + std::string (parameter->lexeme.text) + "' has to be '" +
                              describeFunction (type, expected) + "', and this lambda is '" +
                              describeFunction (lambda->type, actual) + "'");
                }
            }

            /** Hands over what the lambdas of a call use, in place of the lambdas themselves. */
            void
            replaceFunctions (Node* call, const Node* parameter, const Symbol* instance)
            {
                if (instance->functions.empty ())
                {
                    return;
                }
                Node* child = std::exchange (call->firstChild->next, nullptr);
                call->lastChild = call->firstChild;
                std::vector<const Symbol*> used;
                for (; child != nullptr; parameter = parameter->next)
                {
                    Node* next = std::exchange (child->next, nullptr);
                    const Node* value = valueOf (child);
                    if (parameter->lastChild->kind != NodeKind::FunctionType)
                    {
                        addChild (call, child);
                    }
                    else if (value->kind == NodeKind::Lambda)
                    {
                        const std::vector<const Symbol*>& sources = value->symbol->sources;
                        used.insert (used.end (), sources.begin (), sources.end ());
                    }
                    else
                    {
                        const std::vector<Symbol*>& captures = find (value->lexeme.text)->captures;
                        used.insert (used.end (), captures.begin (), captures.end ());
                    }
                    child = next;
                }
                for (const Symbol* symbol : used)
                {
                    addChild (call,
                              makeNode (call, NodeKind::Name, m_program.keepName (symbol->name)));
                }
            }

            /** Marks the parameters that came in for the lambdas, which are the last ones. */
            static void
            linkCaptures (Symbol* instance)
            {
                std::size_t count = 0;
                for (const Symbol* function : instance->functions)
                {
                    count += function->type->symbol->captures.size ();
                }
                std::size_t next = instance->parameters.size () - count;
                for (Symbol* function : instance->functions)
                {
                    for (std::size_t i = 0; i < function->type->symbol->captures.size (); ++i)
                    {
                        Symbol* parameter = instance->parameters[next++];
                        parameter->isCaptured = true;
                        function->captures.push_back (parameter);
                    }
                }
            }

            /** Calls a parameter that is a function. The lambda that it stands for is known. */
            const Type*
            inferLambdaCall (Node* node, const Symbol* function)
            {
                Symbol* lambda = function->type->symbol;
                std::size_t expected = lambda->parameters.size () - lambda->captures.size ();
                requireCount (node, function->name, countChildren (node) - 1, expected);
                for (const Node* child = node->firstChild->next; child != nullptr;
                     child = child->next)
                {
                    if (child->kind == NodeKind::Argument)
                    {
                        fail (child, "wrong-template",
                              "the parameters of '" + function->name + "' have no names");
                    }
                }
                Node* object = nullptr;
                for (const Symbol* used : function->captures)
                {
                    Node* name = makeNode (node, NodeKind::Name, m_program.keepName (used->name));
                    if (object == nullptr && !lambda->node->isStatic)
                    {
                        object = name;
                    }
                    else
                    {
                        addChild (node, name);
                    }
                }
                setCallee (node, lambda, object);
                checkArguments (node, lambda->parameters, true);
                return lambda->type;
            }

            /** Whether a value has the type that it needs: a number that is written, or '[]'. */
            static bool
            isFlexible (const Node* node)
            {
                if (node->kind == NodeKind::Number || node->kind == NodeKind::Character ||
                    saysNothing (node))
                {
                    return true;
                }
                if (node->kind == NodeKind::Conditional)
                {
                    return isFlexible (node->firstChild->next) && isFlexible (node->lastChild);
                }
                if ((node->kind != NodeKind::Argument && node->kind != NodeKind::Unary &&
                     node->kind != NodeKind::Binary && node->kind != NodeKind::Array) ||
                    node->firstChild == nullptr)
                {
                    return false;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (child->kind != NodeKind::Operator && !isFlexible (child))
                    {
                        return false;
                    }
                }
                return true;
            }

            /** Whether a value says nothing about its type: null, or an array of nothing else. */
            static bool
            saysNothing (const Node* node)
            {
                node = valueOf (node);
                if (node->kind == NodeKind::None)
                {
                    return true;
                }
                if (node->kind != NodeKind::Array)
                {
                    return false;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (!saysNothing (child))
                    {
                        return false;
                    }
                }
                return true;
            }

            static bool
            isParameter (const Node* declaration, const Node* type)
            {
                for (const Node* node = getFirstType (declaration); node != nullptr;
                     node = node->next)
                {
                    if ((type->kind == NodeKind::TypeName || type->kind == NodeKind::Name) &&
                        type->bound == nullptr && node->lexeme.text == type->lexeme.text)
                    {
                        return true;
                    }
                }
                return false;
            }

            /** Whether the type of a parameter has something in it that is not known yet. */
            static bool
            isOpenFor (const Node* declaration, const Node* type, const Bindings& bindings)
            {
                if (isParameter (declaration, type))
                {
                    return bindings.count (type->lexeme.text) == 0;
                }
                for (const Node* child = type->firstChild; child != nullptr; child = child->next)
                {
                    if (isOpenFor (declaration, child, bindings))
                    {
                        return true;
                    }
                }
                return false;
            }

            /** Takes the lengths of T[SIZE] from a literal, or from 'array (SIZE, value)'. */
            void
            bindLengths (const Node* pattern, Node* value, const Node* declaration,
                         Bindings& bindings)
            {
                while (pattern->kind == NodeKind::OptionalType)
                {
                    pattern = pattern->firstChild;
                }
                bool isFilled =
                    value->kind == NodeKind::Call && value->firstChild->kind == NodeKind::Name &&
                    value->firstChild->lexeme.text == "array" && countChildren (value) == 3;
                if (pattern->kind != NodeKind::SliceType ||
                    (value->kind != NodeKind::Array && !isFilled))
                {
                    return;
                }
                if (isFixedType (pattern) && isParameter (declaration, pattern->lastChild))
                {
                    std::int64_t length = std::int64_t (countChildren (value));
                    if (isFilled)
                    {
                        length = computeLength (value->firstChild->next);
                    }
                    bindLength (pattern, length, bindings);
                }
                Node* element = isFilled ? value->lastChild : value->firstChild;
                if (element != nullptr)
                {
                    bindLengths (pattern->firstChild, element, declaration, bindings);
                }
            }

            void
            bindLength (const Node* pattern, std::int64_t length, Bindings& bindings)
            {
                const Node* name = pattern->lastChild;
                bindings.emplace (
                    name->lexeme.text,
                    m_program.getConstant (m_i64, std::to_string (length), nullptr, name));
            }

            /** Compares the type of a parameter with that of an argument, as far as they agree. */
            void
            bind (const Node* pattern, const Type* type, const Node* declaration,
                  Bindings& bindings)
            {
                if (type->is (TypeKind::None) || type->is (TypeKind::Nothing))
                {
                    return;
                }
                if (isParameter (declaration, pattern))
                {
                    bindings.emplace (pattern->lexeme.text, type);
                }
                else if (pattern->kind == NodeKind::OptionalType)
                {
                    bind (pattern->firstChild, type->is (TypeKind::Optional) ? type->element : type,
                          declaration, bindings);
                }
                else if (pattern->kind == NodeKind::SliceType && type->is (TypeKind::Slice))
                {
                    bind (pattern->firstChild, type->element, declaration, bindings);
                    if (isFixed (type) && isFixedType (pattern) &&
                        isParameter (declaration, pattern->lastChild))
                    {
                        bindLength (pattern, type->length, bindings);
                    }
                }
                else if (pattern->kind == NodeKind::TypeName && isLink (type))
                {
                    // one that can be null does not fit, but then it is clear what is wrong
                    type = type->is (TypeKind::Optional) ? type->element : type;
                    const Symbol* source = findClass (pattern, pattern->lexeme.text);
                    if (isLinkClass (source) && pattern->firstChild != nullptr)
                    {
                        bind (pattern->firstChild, type->element, declaration, bindings);
                    }
                }
                else if (pattern->kind == NodeKind::TypeName && type->is (TypeKind::Class))
                {
                    const Symbol* source = findClass (pattern, pattern->lexeme.text);
                    const Symbol* symbol = type->symbol;
                    while (symbol != nullptr &&
                           (symbol->instance == nullptr || symbol->instance->source != source))
                    {
                        symbol = symbol->base;
                    }
                    const Node* child = pattern->firstChild;
                    for (std::size_t i = 0; symbol != nullptr && child != nullptr &&
                                            i < symbol->instance->types.size ();
                         ++i)
                    {
                        bind (child, symbol->instance->types[i], declaration, bindings);
                        child = child->next;
                    }
                }
            }

            static Place
            placeOf (const Symbol* symbol)
            {
                const Node* node = symbol->node;
                return Place (node->tree, node->lexeme.line, node->lexeme.column);
            }

            void
            findChangedPlaces ()
            {
                for (const Symbol* symbol : m_changed)
                {
                    if (symbol->node != nullptr && symbol->node->instance != nullptr)
                    {
                        m_changedPlaces.insert (placeOf (symbol));
                    }
                }
            }

            /**
             * Reports something that has to be 'const'. In a template that holds only if nothing
             * changes it for any of the types.
             */
            void
            requireChange (const Symbol* symbol, const std::string& message)
            {
                if (symbol->node->instance == nullptr)
                {
                    report (symbol->node, "missing-const", message);
                }
                else if (m_changedPlaces.insert (placeOf (symbol)).second)
                {
                    m_program.diagnostics.push_back (
                        Diagnostic{symbol->node->tree->getPath (), symbol->node->lexeme.line,
                                   symbol->node->lexeme.column, "missing-const", message});
                }
            }

            /** Whether a type in the code of a template can be something else for other types. */
            static bool
            dependsOnTypes (const Node* node)
            {
                if (node->bound != nullptr)
                {
                    return true;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (dependsOnTypes (child))
                    {
                        return true;
                    }
                }
                return false;
            }

            /**
             * The type that a name stands for, with the types after it, or nothing if there is
             * none.
             */
            const Type*
            findType (Node* node)
            {
                if (node->bound != nullptr)
                {
                    return node->bound;
                }
                std::string_view name = node->lexeme.text;
                const Type* basic = m_program.getBasicType (name);
                if (basic != nullptr)
                {
                    return basic;
                }
                Symbol* found = findClass (node, name);
                if (found == nullptr)
                {
                    return nullptr;
                }
                requireTypes (node, found);
                if (!found->isTemplate)
                {
                    return found->type;
                }
                std::vector<const Type*> types;
                const Node* parameter = getTemplate (found->node)->firstChild;
                for (Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    types.push_back (parameter->kind == NodeKind::Parameter
                                         ? resolveConstant (child, parameter, found)
                                         : resolveTypeArgument (child, parameter, found));
                    parameter = parameter->next;
                }
                if (isLinkClass (found))
                {
                    if (!types.front ()->is (TypeKind::Class))
                    {
                        fail (node, "wrong-type",
                              "a link leads to an object of a class, and not to " +
                                  types.front ()->name);
                    }
                    return m_program.getLink (types.front ());
                }
                if (found->name == std::string (SYSTEM_MODULE) + ":" + CONTEXT_NAME)
                {
                    const Type* inner = getMessageOfContext (types.front ());
                    if (inner != nullptr)
                    {
                        return inner; // a context needs no other one around it
                    }
                }
                if (found->name == std::string (SYSTEM_MODULE) + ":" + ATOMIC_NAME &&
                    !types.front ()->is (TypeKind::Int) && types.front () != m_bool)
                {
                    fail (node, "wrong-type",
                          "an 'Atomic' is for a whole number or a 'bool', and not for " +
                              types.front ()->name + "; a 'SharedContext' can have the rest");
                }
                if (found->name == std::string (SYSTEM_MODULE) + ":" + MESSAGE_QUEUE_NAME)
                {
                    if (m_stage < ORDER)
                    {
                        m_messages.emplace_back (node, types.front ());
                    }
                    else
                    {
                        requireMessage (node, types.front ());
                    }
                }
                return instantiate (found, types, node)->type;
            }

            /** What a Message<T> has, if that is a context. */
            static const Type*
            getMessageOfContext (const Type* type)
            {
                static const std::string START = std::string (SYSTEM_MODULE) + ":" + MESSAGE_NAME +
                                                 "<" + SYSTEM_MODULE + ":" + CONTEXT_NAME + "<";
                return type->is (TypeKind::Class) &&
                               type->symbol->name.compare (0, START.size (), START) == 0
                           ? type->symbol->instance->types.front ()
                           : nullptr;
            }

            // What the queues in fields hand over. Only when the order of the classes is known, all
            // fields are there, and no class contains itself.
            std::vector<std::pair<const Node*, const Type*>> m_messages;

            void
            checkMessages ()
            {
                for (const auto& message : std::exchange (m_messages, {}))
                {
                    attempt ([&] { requireMessage (message.first, message.second); });
                }
            }

            /** Checks that a queue can hand something over, which has to be all in its message. */
            void
            requireMessage (const Node* node, const Type* type)
            {
                if (isContextType (type))
                {
                    // it is handed over as it is, and nobody may have made one before this
                    requireInContext (node, type->symbol->instance->types.front ());
                    return;
                }
                if (canBeOpen (type) || holdsOpen (type) || isReleasable (type) ||
                    holdsContext (type) || holdsReferences (type) || holdsLinks (type) ||
                    (type->is (TypeKind::Class) &&
                     (type->symbol->isException || type->symbol->isError ||
                      isSingletonType (type))))
                {
                    unsupported (node, "a 'MessageQueue' for " + type->name);
                }
            }

            /** Whether a type has a length in its brackets, as in 'int64[4]'. */
            static bool
            isFixedType (const Node* node)
            {
                return node->kind == NodeKind::SliceType && node->lastChild != node->firstChild;
            }

            static bool
            isTypeNode (const Node* node)
            {
                return node->kind == NodeKind::TypeName || node->kind == NodeKind::SliceType ||
                       node->kind == NodeKind::OptionalType;
            }

            const Type*
            resolveTypeArgument (Node* node, const Node* parameter, const Symbol* symbol)
            {
                if (!isTypeNode (node))
                {
                    fail (node, "wrong-template",
                          "'" + std::string (parameter->lexeme.text) + "' of '" + symbol->name +
                              "' is a type, and this is a value");
                }
                return resolveType (node);
            }

            /** The type of a constant that a template takes. */
            const Type*
            getConstantType (const Node* parameter)
            {
                const Node* node = parameter->firstChild;
                const Type* type = nullptr;
                if (node->kind == NodeKind::TypeName && node->firstChild == nullptr)
                {
                    type = m_program.getBasicType (node->lexeme.text);
                    const Symbol* found =
                        type == nullptr ? findClass (node, node->lexeme.text) : nullptr;
                    type = found != nullptr ? found->type : type;
                }
                // not all templates have a type here, and one could need itself
                if (type == nullptr || (!type->is (TypeKind::Int) && !type->is (TypeKind::Bool) &&
                                        !type->is (TypeKind::Enum)))
                {
                    fail (node, "wrong-template",
                          "a constant of a template is an integer, a bool or the value "
                          "of an enum");
                }
                return type;
            }

            const Type*
            resolveConstant (Node* node, const Node* parameter, const Symbol* symbol)
            {
                const Type* type = getConstantType (parameter);
                if (isTypeNode (node))
                {
                    fail (node, "wrong-template",
                          "'" + std::string (parameter->lexeme.text) + "' of '" + symbol->name +
                              "' is a value of " + type->name + ", and this is a type");
                }
                expect (node, type);
                m_program.arguments.push_back (node);
                try
                {
                    return makeConstant (type, node);
                }
                catch (const Unknown& unknown)
                {
                    failConstant (node, unknown);
                }
            }

            const Type*
            makeConstant (const Type* type, const Node* node)
            {
                if (type->is (TypeKind::Int))
                {
                    return m_program.getConstant (type, describeNumber (compute (node)), nullptr,
                                                  node);
                }
                const Node* value = node;
                while (value->kind == NodeKind::Name && value->symbol->kind == SymbolKind::Constant)
                {
                    value = value->symbol->node->lastChild;
                }
                if (value->kind == NodeKind::Name)
                {
                    return m_program.getConstant (type, value->symbol->name, value->symbol, node);
                }
                if (value->kind != NodeKind::True && value->kind != NodeKind::False)
                {
                    failToCompute (value);
                }
                return m_program.getConstant (
                    type, value->kind == NodeKind::True ? "true" : "false", nullptr, node);
            }

            /** Why the compiler does not know a constant, and where. */
            struct Unknown
            {
                const Node* node;
                std::string message;
                bool isMistake = true; // of the constant itself, whoever uses it
            };

            [[noreturn]] void
            failConstant (const Node* use, const Unknown& unknown)
            {
                if (unknown.isMistake || use->kind != NodeKind::Name)
                {
                    fail (unknown.node, "wrong-constant", unknown.message);
                }
                const Node* node = unknown.node;
                fail (use, "wrong-constant",
                      unknown.message + " (" + node->tree->getPath () + ":" +
                          std::to_string (node->lexeme.line) + ":" +
                          std::to_string (node->lexeme.column) + ")");
            }

            std::map<const Symbol*, __int128> m_computed;

            [[noreturn]] static void
            failToFit (const Node* node, const Type* type)
            {
                throw Unknown{node, "this constant does not fit into " + type->name};
            }

            [[noreturn]] static void
            failToCompute (const Node* node)
            {
                throw Unknown{node,
                              "a type needs this constant, and the compiler can only "
                              "compute numbers with '+', '-', '*', '/' and '%' yet",
                              false};
            }

            static std::string
            describeNumber (__int128 number)
            {
                std::string digits;
                for (__int128 rest = number < 0 ? -number : number; rest != 0; rest /= 10)
                {
                    digits.insert (digits.begin (), char ('0' + int (rest % 10)));
                }
                return (number < 0 ? "-" : "") + (digits.empty () ? "0" : digits);
            }

            /** The value of an integer. It throws Unknown if the compiler cannot tell. */
            __int128
            compute (const Node* node)
            {
                if (node->kind == NodeKind::Name && node->symbol->kind == SymbolKind::Constant)
                {
                    auto known = m_computed.find (node->symbol);
                    return known != m_computed.end () ? known->second
                                                      : compute (node->symbol->node->lastChild);
                }
                __int128 result = 0;
                std::string_view op = node->lexeme.text;
                if (node->kind == NodeKind::Number)
                {
                    bool isHex = op.substr (0, 2) == "0x";
                    for (char c : op.substr (isHex ? 2 : 0))
                    {
                        if (c != '_')
                        {
                            int digit = c <= '9' ? c - '0' : (c | 32) - 'a' + 10;
                            result = result * (isHex ? 16 : 10) + digit;
                        }
                    }
                    return result; // it fits, since its type is checked
                }
                if (node->kind == NodeKind::Character)
                {
                    return *getCharacter (op);
                }
                if (node->kind == NodeKind::Unary && op == "-")
                {
                    result = -compute (node->firstChild);
                }
                else if (node->kind == NodeKind::Binary &&
                         (op == "+" || op == "-" || op == "*" || op == "/" || op == "%"))
                {
                    __int128 left = compute (node->firstChild);
                    __int128 right = compute (node->lastChild);
                    if ((op == "/" || op == "%") && right == 0)
                    {
                        throw Unknown{node, "this constant divides by zero"};
                    }
                    bool isTooLarge = op == "*" && __builtin_mul_overflow (left, right, &result);
                    result = op == "+"   ? left + right
                             : op == "-" ? left - right
                             : op == "/" ? left / right
                             : op == "%" ? left % right
                                         : result;
                    if (isTooLarge)
                    {
                        failToFit (node, node->type);
                    }
                }
                else
                {
                    failToCompute (node);
                }
                const Type* type = node->type;
                __int128 one = 1;
                __int128 end = one << (type->isSigned ? type->bits - 1 : type->bits);
                // a number behind a '-' is not in range by itself, as in -128 for int8
                if (result >= end || result < (type->isSigned ? -end : 0))
                {
                    failToFit (node, type);
                }
                return result;
            }

            /** How a message calls the type that a node names. */
            static std::string
            describeType (const Node* node, const Type* type)
            {
                return type == nullptr || (node->bound == nullptr && node->firstChild == nullptr)
                           ? std::string (node->lexeme.text)
                           : type->name;
            }

            static Symbol*
            getClass (const Type* type)
            {
                return type != nullptr && (type->is (TypeKind::Class) || type->is (TypeKind::Enum))
                           ? type->symbol
                           : nullptr;
            }

            /** The class or enum that a name stands for in the file of a node, or nothing. */
            Symbol*
            findClass (const Node* node, std::string_view name)
            {
                const Scope& names = m_classes[node->tree];
                auto found = names.find (name);
                if (found == names.end ())
                {
                    return nullptr;
                }
                m_used.emplace (node->tree, found->second);
                return found->second;
            }

            /** All files but those of the module 'system' that nothing needs after all. */
            std::set<const SyntaxTree*>
            findUsedTrees () const
            {
                std::set<const SyntaxTree*> used;
                std::vector<const SyntaxTree*> open;
                for (const SyntaxTree* tree : m_program.getTrees ())
                {
                    bool isCalled = std::any_of (
                        m_program.functions.begin (), m_program.functions.end (),
                        [&] (const Symbol* function) { return function->node->tree == tree; });
                    bool isCharacters =
                        tree->getName () == std::string (SYSTEM_MODULE) + ":Characters";
                    bool isComparisons =
                        tree->getName () == std::string (SYSTEM_MODULE) + ":Comparisons";
                    bool isIntegers = tree->getName () == std::string (SYSTEM_MODULE) + ":Integers";
                    bool isArrays = tree->getName () == std::string (SYSTEM_MODULE) + ":Arrays";
                    if (tree->getModule () != SYSTEM_MODULE || (isArrays && isCalled) ||
                        (isCharacters && m_usesCharacters) || (isIntegers && m_usesIntegers) ||
                        (isComparisons && m_usesComparisons) ||
                        (m_usesTransaction &&
                         tree == getSystemClass (TRANSACTION_NAME)->node->tree) ||
                        ((m_usesLimit || m_usesDuration) &&
                         tree == getSystemClass (DURATION_NAME)->node->tree) ||
                        (m_usesLimit &&
                         (tree == getSystemClass (TIMEOUT_ERROR_NAME)->node->tree ||
                          tree == getSystemClass (TIMEOUT_EXCEPTION_NAME)->node->tree)))
                    {
                        open.push_back (tree);
                    }
                }
                while (!open.empty ())
                {
                    const SyntaxTree* tree = open.back ();
                    open.pop_back ();
                    if (!used.insert (tree).second)
                    {
                        continue;
                    }
                    for (const Node* node = tree->getRoot ()->firstChild;
                         node != nullptr && node->kind == NodeKind::Import; node = node->next)
                    {
                        if (node->symbol != nullptr)
                        {
                            open.push_back (node->symbol->node->tree);
                        }
                    }
                }
                return used;
            }

            /** What to import so that a file knows a name, for a message. */
            std::string
            proposeImport (const Node* node, std::string_view name) const
            {
                for (const auto& [own, symbol] : m_classes.at (node->tree))
                {
                    if (symbol->node->tree != node->tree && getSimpleName (symbol->name) == name)
                    {
                        return "; this file calls it '" + std::string (own) + "'";
                    }
                }
                std::string result;
                std::string system = std::string (SYSTEM_MODULE) + ":" + std::string (name);
                if (isSystemClass (name) && m_fullNames.count (system) == 0)
                {
                    result = "; write 'import " + system + "'"; // nothing needs it yet
                }
                for (const auto& [full, symbol] : m_fullNames)
                {
                    std::string own = node->tree->getModule ();
                    std::string module = symbol->node->tree->getModule ();
                    if (getSimpleName (full) == name && m_program.canUse (node->tree, module) &&
                        (node->tree->isTest () || !symbol->node->tree->isTest ()) &&
                        (own == module || symbol->node->isPublic))
                    {
                        result +=
                            (result.empty () ? "; write 'import " : " or 'import ") + full + "'";
                    }
                }
                return result;
            }

            static bool
            endsWith (std::string_view name, std::string_view ending)
            {
                return name.size () >= ending.size () &&
                       name.substr (name.size () - ending.size ()) == ending;
            }

            /** What inherits from 'Exception' is not known yet, so that is checked later. */
            void
            requireFreeName (const Node* node, std::string_view name)
            {
                if (node->tree->getModule () == SYSTEM_MODULE)
                {
                    return;
                }
                if (endsWith (name, ERROR_NAME))
                {
                    fail (node, "wrong-name",
                          "only errors have a name that ends in 'Error', and a program has "
                          "none of its own");
                }
                if (endsWith (name, EXCEPTION_NAME) &&
                    (node->kind != NodeKind::Class || node->isAbstract ||
                     node->declaredType == nullptr))
                {
                    fail (node, "wrong-name",
                          "only a class that inherits from 'Exception' has a name that ends "
                          "in 'Exception'");
                }
            }

            void
            resolveException (Symbol* symbol, Symbol* base)
            {
                if (getTemplate (symbol->node) != nullptr)
                {
                    unsupported (getTemplate (symbol->node), "a template for exceptions");
                }
                if (!endsWith (symbol->node->lexeme.text, EXCEPTION_NAME))
                {
                    fail (symbol->node, "wrong-name",
                          "an exception has a name that ends in 'Exception', such as "
                          "'" +
                              std::string (symbol->node->lexeme.text) + EXCEPTION_NAME + "'");
                }
                symbol->base = base;
                symbol->isException = true;
            }

            void
            declare (Node* node)
            {
                std::string name (node->lexeme.text);
                requireNewName (node, name);
                requireFreeName (node, name);
                bool isEnum = node->kind == NodeKind::Enum;
                SymbolKind kind = isEnum ? SymbolKind::Enum : SymbolKind::Class;
                Scope& names = m_classes[node->tree];
                if (!node->tree->getName ().empty ())
                {
                    // its name in messages, and everywhere outside of its file
                    std::string full = node->tree->getName ();
                    names[name] = m_program.addSymbol (kind, full, node);
                    m_fullNames[full] = names[name];
                }
                else
                {
                    names[name] = m_program.addSymbol (kind, name, node);
                }
                Symbol* symbol = names[name];
                symbol->isInterface = !isEnum && node->isAbstract;
                symbol->isException = isAnyException (symbol);
                symbol->isError = symbol->name == std::string (SYSTEM_MODULE) + ":" + ERROR_NAME;
                node->symbol = symbol;
                if (!isEnum && getTemplate (node) != nullptr)
                {
                    symbol->isTemplate = true;
                    m_program.templates.push_back (symbol);
                    checkAnnotations (node, node->firstChild);
                    if (endsWith (name, EXCEPTION_NAME))
                    {
                        unsupported (getTemplate (node), "a template for exceptions");
                    }
                    return; // it is only a class with its types
                }
                Type type{isEnum ? TypeKind::Enum : TypeKind::Class, symbol->name};
                if (isEnum)
                {
                    setNumberType (node, type);
                }
                type.symbol = symbol;
                symbol->type = m_program.getType (type);
                checkAnnotations (node, node->firstChild);
            }

            /** What an enum is stored in: its number, or else its position in few bytes. */
            void
            setNumberType (const Node* node, Type& type)
            {
                if (node->declaredType != nullptr)
                {
                    const Type* number = m_program.getBasicType (node->declaredType->lexeme.text);
                    if (!number->is (TypeKind::Int))
                    {
                        report (node->declaredType, "wrong-enum",
                                "the numbers of an enum are integers, and not " + number->name);
                        number = m_i64; // so that the enum has a type all the same
                    }
                    type.element = number;
                    type.bits = number->bits;
                    type.isSigned = number->isSigned;
                    return;
                }
                int count = 0;
                for (const Node* value = node->lastChild->firstChild; value != nullptr;
                     value = value->next)
                {
                    ++count;
                }
                type.bits = count <= 256 ? 8 : count <= 65536 ? 16 : 32;
            }

            void
            resolveEnum (Node* node)
            {
                Symbol* symbol = node->symbol;
                const Type* type = symbol->type;
                std::map<std::string, const Symbol*> numbers;
                for (Node* child = node->lastChild->firstChild; child != nullptr;
                     child = child->next)
                {
                    std::string name (child->lexeme.text);
                    if (symbol->members.count (name) != 0)
                    {
                        fail (child, "name-taken",
                              "there is already something named '" + name + "' in '" +
                                  symbol->name + "'");
                    }
                    checkAnnotations (child, child->firstChild);
                    Symbol* value = m_program.addSymbol (SymbolKind::EnumValue,
                                                         symbol->name + "." + name, child);
                    value->owner = symbol;
                    value->type = type;
                    value->index = int (symbol->values.size ());
                    value->number = std::to_string (value->index);
                    child->symbol = value;
                    Node* number = child->firstChild->next;
                    if (type->element == nullptr && number != nullptr)
                    {
                        fail (number, "wrong-enum",
                              "'" + symbol->name +
                                  "' has no type for its numbers; write "
                                  "'enum " +
                                  std::string (node->lexeme.text) + " : int32'");
                    }
                    if (type->element != nullptr && number == nullptr)
                    {
                        fail (child, "wrong-enum",
                              "either all values of an enum have a number, or none");
                    }
                    if (number != nullptr)
                    {
                        if (!findNumber (number, value->number))
                        {
                            fail (number, "wrong-enum", "the number of an enum value is a literal");
                        }
                        expect (number, type->element);
                    }
                    auto [found, isNew] = numbers.emplace (value->number, value);
                    if (!isNew)
                    {
                        fail (number, "wrong-enum",
                              "'" + found->second->name + "' has the number " + value->number +
                                  " too");
                    }
                    symbol->values.push_back (value);
                    symbol->members[name] = value;
                }
                if (symbol->values.empty ())
                {
                    fail (node, "wrong-enum", "this enum has no values");
                }
                m_program.enums.push_back (symbol);
            }

            void
            checkAnnotations (const Node* owner, const Node* annotations)
            {
                for (Node* node = annotations->firstChild; node != nullptr; node = node->next)
                {
                    if (node->kind == NodeKind::Doc || node->kind == NodeKind::Template)
                    {
                        continue;
                    }
                    std::string_view name = node->lexeme.text;
                    bool isBlock = owner->kind == NodeKind::Block;
                    bool isLoop = owner->kind == NodeKind::For || owner->kind == NodeKind::Count ||
                                  owner->kind == NodeKind::While;
                    if (node->firstChild != nullptr &&
                        (name == "singleton" || name == "noAlloc" || name == "shared" ||
                         name == "immutable" || name == OVERRIDES_NAME))
                    {
                        fail (node, "wrong-annotation",
                              "'@" + std::string (name) + "' has no arguments");
                    }
                    if (name == "exception" && owner->kind == NodeKind::Class)
                    {
                        fail (node, "wrong-exception",
                              "an exception is a class that inherits from 'Exception', such "
                              "as 'class NoMoneyException : Exception'");
                    }
                    else if (name == "implements" && owner->kind == NodeKind::Class)
                    {
                        checkImplements (node);
                    }
                    else if (name == "singleton" && owner->kind == NodeKind::Class)
                    {
                        owner->symbol->isSingleton = true;
                    }
                    else if (name == "singleton" && owner->kind == NodeKind::Function)
                    {
                        fail (node, "wrong-annotation",
                              "'@singleton' stands before a class, whose object everybody gets "
                              "from its 'getInstance'");
                    }
                    else if (name == "shared")
                    {
                        if (owner->kind != NodeKind::Class)
                        {
                            fail (node, "wrong-shared",
                                  "'@shared' stands before a class or an interface, whose "
                                  "objects several tasks can use at once");
                        }
                        // requireShared () checks it
                    }
                    else if (name == "immutable")
                    {
                        if (owner->kind != NodeKind::Class)
                        {
                            fail (node, "wrong-immutable",
                                  "'@immutable' stands before a class or an interface, whose "
                                  "objects never change");
                        }
                        // requireImmutable () checks it
                    }
                    else if (name == OVERRIDES_NAME)
                    {
                        if (owner->kind != NodeKind::Function || owner->isStatic)
                        {
                            fail (node, "wrong-annotation",
                                  "'@overrides' stands before a function of an object, which "
                                  "its class has because of an interface");
                        }
                        // checkMarks () compares it with the interfaces
                    }
                    else if (name == "test")
                    {
                        checkTest (owner, node);
                    }
                    else if (name == "noAlloc" &&
                             (owner->kind == NodeKind::Function || isBlock || isLoop))
                    {
                        // checkEffects () enforces it
                    }
                    else if (name == "parallel" && node->firstChild == nullptr)
                    {
                        if (owner->kind != NodeKind::For)
                        {
                            fail (node, "wrong-annotation",
                                  "'@parallel' stands before a loop through the elements of "
                                  "an array");
                        }
                        // checkFor () checks the loop
                    }
                    else if (name == "unproven" && isBlock)
                    {
                        if (node->firstChild == nullptr ||
                            node->firstChild->kind != NodeKind::String ||
                            node->firstChild->next != nullptr)
                        {
                            fail (node, "wrong-annotation",
                                  "'@unproven' needs a reason, such as "
                                  "@unproven (\"vendor library\")");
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
            checkTest (const Node* owner, const Node* annotation)
            {
                if (owner->kind != NodeKind::Function || !owner->isStatic)
                {
                    fail (annotation, "wrong-test", "a test is a 'static' function");
                }
                if (!owner->tree->getName ().empty () && !owner->tree->isTest ())
                {
                    fail (annotation, "wrong-test",
                          "a test of a module is below a test directory, so that it "
                          "is not a part of the program");
                }
                if (owner->symbol->isTest)
                {
                    fail (annotation, "name-taken", "this is a test already");
                }
                owner->symbol->isTest = true;
                std::set<std::string_view> names;
                for (const Node* argument = annotation->firstChild; argument != nullptr;
                     argument = argument->next)
                {
                    checkTestArgument (owner->symbol, argument);
                    if (!names.insert (argument->lexeme.text).second)
                    {
                        fail (argument, "wrong-arguments",
                              "'" + std::string (argument->lexeme.text) + "' is there twice");
                    }
                }
                if (owner->symbol->expectsError && owner->symbol->expectedException != nullptr)
                {
                    fail (annotation, "wrong-test",
                          "a test ends with an error or with an exception, not with both");
                }
            }

            void
            checkTestArgument (Symbol* test, const Node* argument)
            {
                bool isNamed = argument->kind == NodeKind::Argument;
                std::string_view name = isNamed ? argument->lexeme.text : "";
                const Node* value = isNamed ? argument->firstChild : nullptr;
                if (name == "errors" && value->kind == NodeKind::True)
                {
                    test->expectsError = true;
                }
                else if (name == "errors" && value->kind == NodeKind::TypeName)
                {
                    test->expectsError = true;
                    test->expectedError = value; // it gets its class when all of them are known
                }
                else if (name == "throws")
                {
                    test->expectedException = value; // it gets its class when all of them are known
                }
                else if (name == "skip" && value->kind == NodeKind::String &&
                         value->lexeme.text.size () > 2)
                {
                    test->skipReason = getBytes (value);
                }
                else if (name == "limit" && value->kind == NodeKind::Duration)
                {
                    test->timeLimit = getMilliseconds (value);
                }
                else
                {
                    fail (argument, "wrong-test",
                          "a test can have 'errors: true', 'errors: IndexError', "
                          "'throws: SomeException', "
                          "'limit: 10s' and 'skip: \"the reason\"'");
                }
            }

            int
            getMilliseconds (const Node* node)
            {
                std::string_view text = node->lexeme.text;
                bool isShort = text.substr (text.size () - 2) == "ms";
                std::size_t length = text.size () - (isShort ? 2 : 1);
                std::int64_t number = 0;
                std::from_chars_result result =
                    std::from_chars (text.data (), text.data () + length, number);
                if (result.ec != std::errc () || number == 0 || number > (isShort ? 3600000 : 3600))
                {
                    fail (node, "wrong-test", "the limit of a test is from 1ms to 3600s");
                }
                return int (isShort ? number : number * 1000);
            }

            void
            requireNoRequires (const Node* function, const std::string& reason)
            {
                const Node* contracts = function->firstChild->next->next->next;
                for (const Node* node = contracts->firstChild; node != nullptr; node = node->next)
                {
                    if (node->kind == NodeKind::Requires)
                    {
                        fail (node, "wrong-contract", reason + ", so nobody can make sure of this");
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
                const Node* root = argument;
                while (root->kind == NodeKind::Member)
                {
                    root = root->firstChild;
                }
                if (argument->next == nullptr && root->kind == NodeKind::Name)
                {
                    const Type* type = infer (argument, nullptr);
                    if (!isContextType (type))
                    {
                        fail (argument, "wrong-type",
                              "'@context (" + describePlace (argument) +
                                  ")' needs a variable with a 'Context', and this is " +
                                  type->name);
                    }
                    const bool isLocked = argument->kind == NodeKind::Name &&
                                          argument->symbol->isElement &&
                                          argument->symbol->isMutable;
                    if (!isLocked) // what 'synchronized' stands for does not count as a change
                    {
                        requireMutable (argument); // it takes memory there
                    }
                    return;
                }
                if (argument->next != nullptr || argument->kind != NodeKind::Argument ||
                    argument->lexeme.text != "limit" ||
                    argument->firstChild->kind != NodeKind::Size)
                {
                    fail (annotation, "wrong-context",
                          "write the limit of a context as @context (limit: 64MB), or "
                          "the name of one that is there as @context (shop)");
                }
                requireLimit (argument);
            }

            void
            requireLimit (const Node* argument)
            {
                std::string_view size = argument->firstChild->lexeme.text;
                std::uint32_t number = 0;
                std::from_chars_result result =
                    std::from_chars (size.data (), size.data () + size.size () - 2, number);
                if (result.ec != std::errc () || number == 0 || number > 4095)
                {
                    fail (argument, "wrong-context",
                          "the limit of a context is from 1 to 4095 KB, MB or GB");
                }
            }

            static bool
            hasVirtual (const Node* node)
            {
                for (const Node* member = node->firstChild->next; member != nullptr;
                     member = member->next)
                {
                    if (member->isVirtual)
                    {
                        return true;
                    }
                }
                return false;
            }

            void
            resolveBase (Symbol* symbol)
            {
                Node* node = symbol->node->declaredType;
                const Type* type = findType (node);
                std::string name = describeType (node, type);
                Symbol* base = getClass (type);
                if (base == nullptr)
                {
                    fail (node, "unknown-name",
                          "there is no class named '" + name + "'" + proposeImport (node, name));
                }
                if (base->kind == SymbolKind::Enum)
                {
                    fail (node, "wrong-inheritance",
                          "'" + base->name + "' is an enum, and nothing inherits from one");
                }
                if (m_stages[base] < BASE)
                {
                    takeStage (base, BASE); // it can come later, and be an exception
                }
                if (base->isException)
                {
                    resolveException (symbol, base);
                    return;
                }
                if (base->isError)
                {
                    if (symbol->node->tree->getModule () != SYSTEM_MODULE)
                    {
                        fail (node, "wrong-exception",
                              "only a check makes an error, and it knows which one, so nothing "
                              "inherits from '" +
                                  base->name + "'");
                    }
                    symbol->base = base;
                    symbol->isError = true;
                    return;
                }
                if (endsWith (symbol->node->lexeme.text, EXCEPTION_NAME))
                {
                    fail (symbol->node, "wrong-name",
                          "only a class that inherits from 'Exception' has a name "
                          "that ends in 'Exception'");
                }
                if (base->isInterface)
                {
                    addInterface (symbol, base, node, true);
                    return;
                }
                if (base->isSingleton)
                {
                    fail (node, "wrong-singleton",
                          "'" + base->name +
                              "' is a singleton, and an object of another class would be a "
                              "second one, so nothing inherits from it");
                }
                for (const Symbol* other = base; other != nullptr; other = other->base)
                {
                    if (other == symbol)
                    {
                        fail (node, "wrong-inheritance",
                              "'" + symbol->name + "' cannot inherit from itself");
                    }
                }
                const Node* next = base->node->declaredType;
                const Symbol* further =
                    next == nullptr ? nullptr : getClass (findType (const_cast<Node*> (next)));
                bool isLast = next == nullptr || (further != nullptr && further->isInterface);
                if (isLast && !hasVirtual (base->node))
                {
                    fail (node, "wrong-inheritance",
                          "'" + base->name +
                              "' has no 'virtual' function, so nothing inherits from it; use "
                              "a field of this type");
                }
                symbol->base = base;
                symbol->isOpen = true;
            }

            /** The function that an object of a class has for a name, also one that it inherits. */
            static Symbol*
            findInherited (const Symbol* symbol, const std::string& name)
            {
                for (; symbol != nullptr; symbol = symbol->base)
                {
                    auto found = symbol->members.find (name);
                    if (found != symbol->members.end () &&
                        found->second->kind == SymbolKind::Function &&
                        !found->second->node->isStatic)
                    {
                        return found->second;
                    }
                }
                return nullptr;
            }

            /** Checks a name that the base class has too, and finds what it replaces there. */
            void
            checkInherited (const Symbol* owner, const Node* node, Symbol* member)
            {
                std::string name (node->lexeme.text);
                bool isFunction = node->kind == NodeKind::Function;
                Symbol* other = findInherited (owner->base, name);
                if (name == INVARIANT_NAME)
                {
                    return; // each class has its own, and all of them hold
                }
                if (node->isOverride)
                {
                    if (other == nullptr)
                    {
                        fail (node, "wrong-override",
                              "there is no 'virtual' function '" + name +
                                  "' that this could replace");
                    }
                    if (!other->isVirtual)
                    {
                        fail (node, "wrong-override",
                              "only a 'virtual' function can be replaced, and '" + other->name +
                                  "' is none");
                    }
                    if (other->node->isPublic && owner->node->isPublic && !node->isPublic)
                    {
                        fail (node, "wrong-override",
                              "'" + other->name + "' is public, so write 'public' here too");
                    }
                    member->overridden = other;
                    return;
                }
                if (other != nullptr && other->isVirtual && isFunction && !node->isStatic)
                {
                    fail (node, "wrong-override",
                          "this replaces '" + other->name + "', so write 'override'" +
                              (node->isVirtual ? " in place of 'virtual'" : ""));
                }
                bool hasField = owner->base != nullptr && owner->base->findField (name) != nullptr;
                if (other != nullptr || hasField)
                {
                    fail (node, "wrong-override",
                          "'" + owner->name + "' inherits '" + name + "' from '" +
                              owner->base->name + "', so this needs another name");
                }
            }

            ////////////////////////////////////////////////////////////////////
            // Interfaces
            ////////////////////////////////////////////////////////////////////

            /**
             * The functions of interfaces as they were written. The checker writes down what the
             * others mean, and that is something else for each class.
             */
            std::map<const Node*, const Node*> m_written;
            /** The functions that have a promise already, which is given by its origin. */
            std::set<std::pair<const Symbol*, const Node*>> m_kept;
            /** The interfaces of each class, with the places that name them. */
            std::map<const Symbol*, std::vector<std::pair<Symbol*, Node*>>> m_interfaces;
            bool m_allowsInterface = false; // whether the type can be an interface here

            /** Finds the '@implements' of a class, or what is after the ':' of an interface. */
            static std::vector<Node*>
            getImplements (const Symbol* symbol)
            {
                std::vector<Node*> names;
                for (const Node* mark = symbol->node->firstChild->firstChild; mark != nullptr;
                     mark = mark->next)
                {
                    if (mark->kind == NodeKind::Annotation && mark->lexeme.text == "implements")
                    {
                        for (Node* name = mark->firstChild; name != nullptr; name = name->next)
                        {
                            names.push_back (name);
                        }
                    }
                }
                return names;
            }

            void
            checkImplements (const Node* annotation)
            {
                if (annotation->firstChild == nullptr)
                {
                    fail (annotation, "wrong-annotation",
                          "'@implements' needs an interface, as in "
                          "'@implements (Clickable)'");
                }
                for (const Node* name = annotation->firstChild; name != nullptr; name = name->next)
                {
                    if (name->kind != NodeKind::TypeName)
                    {
                        fail (name, "wrong-annotation",
                              "'@implements' takes the names of interfaces");
                    }
                }
            }

            void
            resolveInterfaces (Symbol* symbol)
            {
                for (const Node* mark = symbol->node->firstChild->firstChild; mark != nullptr;
                     mark = mark->next)
                {
                    if (mark->kind != NodeKind::Annotation || mark->lexeme.text != "implements")
                    {
                        continue;
                    }
                    for (Node* name = mark->firstChild; name != nullptr; name = name->next)
                    {
                        if (name->kind == NodeKind::TypeName) // others are reported
                        {
                            attempt ([&] { resolveInterface (symbol, name, mark->isVirtual); });
                        }
                    }
                }
            }

            void
            resolveInterface (Symbol* symbol, Node* node, bool isAfterColon)
            {
                const Type* type = findType (node);
                if (type == nullptr)
                {
                    failUnknown (node);
                }
                Symbol* interface = getClass (type);
                if (interface == nullptr || !interface->isInterface)
                {
                    fail (node, "wrong-interface",
                          "'" + type->name + "' is no interface" +
                              (isAfterColon ? "; a class has one base class at most, and it "
                                              "comes first"
                                            : ""));
                }
                addInterface (symbol, interface, node, isAfterColon);
            }

            void
            addInterface (Symbol* symbol, Symbol* interface, Node* node, bool isAfterColon)
            {
                if (hasInterface (interface, symbol))
                {
                    fail (node, "wrong-interface",
                          "'" + symbol->name + "' cannot have itself as an interface");
                }
                for (const Symbol* other : symbol->interfaces)
                {
                    if (other == interface)
                    {
                        fail (node, "wrong-interface", "'" + interface->name + "' is there twice");
                    }
                }
                symbol->interfaces.push_back (interface);
                m_interfaces[symbol].emplace_back (interface, node);
                if (isAfterColon || symbol->isInterface)
                {
                    symbol->open.push_back (interface);
                }
                if (isAfterColon)
                {
                    if (symbol->isException)
                    {
                        fail (node, "wrong-exception",
                              "an exception is only known by its own class, so write "
                              "'@implements (" +
                                  interface->name + ")'");
                    }
                    symbol->isOpen = true; // each object has a piece of memory of its own
                    interface->isUsed = true;
                }
            }

            /** Where an interface has a function from, if that is another interface. */
            std::map<const Node*, const Node*> m_origins;

            const Node*
            getOrigin (const Node* promise) const
            {
                auto found = m_origins.find (promise);
                return found == m_origins.end () ? promise : found->second;
            }

            /** Gives an interface its own functions for those of the interfaces after its ':'. */
            void
            addFunctionsOfOthers (Symbol* symbol)
            {
                std::map<std::string_view, const Node*> own;
                for (const Node* node = symbol->node->firstChild->next; node != nullptr;
                     node = node->next)
                {
                    own[node->lexeme.text] = node;
                }
                std::map<std::string_view, const Node*> known;
                for (const auto& [other, use] : m_interfaces[symbol])
                {
                    resolveMembers (other);
                    for (const Node* node = other->node->firstChild->next; node != nullptr;
                         node = node->next)
                    {
                        std::string name (node->lexeme.text);
                        const Node* origin = getOrigin (node);
                        auto [found, isNew] = known.emplace (node->lexeme.text, origin);
                        if (own.count (name) != 0)
                        {
                            report (own.at (name), "name-taken",
                                    "'" + symbol->name + "' has '" + name + "' already, from '" +
                                        other->name + "', so leave this out");
                        }
                        else if (!isNew && found->second != origin)
                        {
                            report (use, "wrong-interface",
                                    "two of these interfaces have a function '" + name +
                                        "', so none can have both");
                        }
                        else if (isNew)
                        {
                            addFunctionOfOther (symbol, node, use);
                        }
                    }
                }
            }

            void
            addFunctionOfOther (Symbol* symbol, const Node* node, const Node* use)
            {
                // resolveMembers () gives it the symbol
                Instance* instance = m_program.addInstance (
                    Instance{node->symbol, {symbol->type}, nullptr, use, {use}});
                Node* own = clone (m_written.at (node), instance, {});
                own->firstChild->next->firstChild->firstChild->next->bound = symbol->type;
                own->isPublic = symbol->node->isPublic;
                m_written[own] = clone (own, instance, {});
                symbol->node->lastChild->next = own; // there is always one for the annotations
                symbol->node->lastChild = own;
                m_origins[own] = getOrigin (node);
            }

            /** What an interface says about a function of a class. */
            struct Promise
            {
                Symbol* function;      // of the class
                const Symbol* promise; // of the interface
                Node* use;             // the name of the interface at the class
            };

            /**
             * Checks that a class has the functions of its interfaces. Each gets the contracts of
             * the interface as its own, so nothing after this has to know that there are any.
             */
            void
            checkInterfaces (Symbol* symbol)
            {
                if (symbol->isInterface)
                {
                    return; // its functions have no body, so there is nothing to compare
                }
                std::vector<Promise> promises;
                std::size_t mistakes = m_program.diagnostics.size ();
                for (const auto& [interface, use] : m_interfaces[symbol])
                {
                    if (m_broken.count (interface) != 0)
                    {
                        m_broken.insert (symbol); // that is reported
                        return;
                    }
                    for (const Node* node = interface->node->firstChild->next; node != nullptr;
                         node = node->next)
                    {
                        Promise promise{nullptr, node->symbol, use};
                        attempt ([&] { checkPromise (symbol, promise, promises); });
                    }
                }
                if (m_program.diagnostics.size () == mistakes)
                {
                    std::set<const Symbol*> seen;
                    for (Symbol* interface : symbol->open)
                    {
                        addEntries (symbol, interface, seen);
                    }
                }
                checkMarks (symbol);
                // only now, so that one interface is not compared with what another one says
                for (auto promise = promises.rbegin (); promise != promises.rend (); ++promise)
                {
                    addContracts (symbol, *promise);
                }
            }

            /** The interface that a class names itself and that has a function with this name. */
            const Symbol*
            findPromise (const Symbol* symbol, std::string_view name) const
            {
                auto found = m_interfaces.find (symbol);
                if (found == m_interfaces.end ())
                {
                    return nullptr;
                }
                for (const auto& [interface, use] : found->second)
                {
                    for (const Node* node = interface->node->firstChild->next; node != nullptr;
                         node = node->next)
                    {
                        if (node->lexeme.text == name)
                        {
                            return interface;
                        }
                    }
                }
                return nullptr;
            }

            /**
             * Whoever reads a function sees with '@overrides' that it has contracts of an interface
             * too. 'override' is for what a base class has, and also means that others can replace
             * it again.
             */
            void
            checkMarks (const Symbol* symbol)
            {
                for (const Node* node = symbol->node->firstChild->next; node != nullptr;
                     node = node->next)
                {
                    if (node->kind != NodeKind::Function || node->isStatic || node->isAdded)
                    {
                        continue;
                    }
                    const Node* mark = node->firstChild->firstChild;
                    while (mark != nullptr && (mark->kind != NodeKind::Annotation ||
                                               mark->lexeme.text != OVERRIDES_NAME))
                    {
                        mark = mark->next;
                    }
                    const std::string name (node->lexeme.text);
                    const Symbol* interface = findPromise (symbol, name);
                    if (interface != nullptr && mark == nullptr)
                    {
                        report (node, "wrong-override",
                                "'" + name + "' is a function of the interface '" +
                                    interface->name +
                                    "', so write '@overrides' on the line before it");
                    }
                    else if (interface == nullptr && mark != nullptr)
                    {
                        report (mark, "wrong-override",
                                "'" + symbol->name + "' names no interface that has '" + name +
                                    "'" +
                                    (findInherited (symbol->base, name) != nullptr
                                         ? "; for a function of the base class, write "
                                           "'override' alone"
                                         : ""));
                    }
                }
            }

            /** Finds what a call goes to if only an interface of the class is known. */
            void
            addEntries (Symbol* symbol, const Symbol* interface, std::set<const Symbol*>& seen)
            {
                if (!seen.insert (interface).second)
                {
                    return;
                }
                for (const Symbol* other : interface->open)
                {
                    addEntries (symbol, other, seen);
                }
                for (const Node* node = interface->node->firstChild->next; node != nullptr;
                     node = node->next)
                {
                    Symbol* other = node->symbol;
                    Symbol* function = findInherited (symbol, std::string (node->lexeme.text));
                    if (!isA (function->type, other->type))
                    {
                        report (function->node, "wrong-interface",
                                "'" + other->name + "' returns any object with the interface '" +
                                    other->type->name + "', so '" + function->type->name +
                                    "' needs it after its ':', and not with '@implements'");
                        continue;
                    }
                    symbol->entries.emplace_back (other, function);
                    if (std::find (function->callers.begin (), function->callers.end (), other) ==
                        function->callers.end ())
                    {
                        function->callers.push_back (other);
                    }
                }
            }

            /** The types of the functions of an interface are in the C++ too if the interface is.
             */
            void
            findUsedInterfaces ()
            {
                bool isNew = true;
                auto use = [&] (const Type* type)
                {
                    Symbol* symbol = getClass (type);
                    if (symbol != nullptr && symbol->isInterface && !symbol->isUsed)
                    {
                        symbol->isUsed = true;
                        isNew = true;
                    }
                };
                while (isNew)
                {
                    isNew = false;
                    for (const Symbol* symbol : m_program.classes)
                    {
                        for (const Symbol* other : symbol->open)
                        {
                            if (!symbol->isInterface || symbol->isUsed)
                            {
                                use (other->type);
                            }
                        }
                    }
                    for (const Symbol* function : m_program.functions)
                    {
                        if (function->owner->isInterface && function->owner->isUsed)
                        {
                            use (function->type);
                        }
                    }
                }
            }

            /** What an interface says about a function, as it was written. */
            const Node*
            getPromised (const Symbol* promise) const
            {
                return m_written.at (promise->node)->firstChild->next->next->next->firstChild;
            }

            static bool
            hasRequires (const Node* contract)
            {
                while (contract != nullptr && contract->kind != NodeKind::Requires)
                {
                    contract = contract->next;
                }
                return contract != nullptr;
            }

            void
            checkPromise (Symbol* symbol, Promise promise, std::vector<Promise>& promises)
            {
                const Symbol* other = promise.promise;
                Symbol* function = findInherited (symbol, std::string (other->node->lexeme.text));
                promise.function = function;
                const Node* origin = getOrigin (other->node);
                if (function == nullptr)
                {
                    fail (promise.use, "wrong-override",
                          "'" + symbol->name + "' has no function '" +
                              Program::getSourceLine (other->node) + "', as in '" +
                              other->owner->name + "'" + explainNoDefault (symbol, other));
                }
                if (function->isTemplate)
                {
                    fail (function->node, "wrong-override",
                          "'" + other->name + "' is no template, so this cannot be one");
                }
                if (other->node->isPublic && symbol->node->isPublic && !function->node->isPublic)
                {
                    fail (function->node, "wrong-override",
                          "'" + other->name + "' is public, so write 'public' here too");
                }
                for (const Symbol* own = function; own != nullptr; own = own->overridden)
                {
                    if (m_kept.count ({own, origin}) != 0)
                    {
                        return; // it has this promise from another interface or its base class
                    }
                }
                const Node* contracts = getPromised (other);
                const Symbol* inherited =
                    function->owner != symbol ? function : function->overridden;
                if (inherited != nullptr)
                {
                    for (const Node* contract : getContracts (inherited))
                    {
                        if (contract->kind == NodeKind::Requires)
                        {
                            fail (promise.use, "wrong-override",
                                  "'" + inherited->name + "' requires something that '" +
                                      other->name + "' does not say");
                        }
                    }
                    if (hasRequires (contracts))
                    {
                        fail (function->owner != symbol ? promise.use : function->node,
                              "wrong-override",
                              "'" + other->name + "' requires something, and '" + inherited->name +
                                  "' does not say that");
                    }
                }
                compareSignatures (function, other,
                                   ", and '" + symbol->name + "' has this interface");
                if (function->owner != symbol)
                {
                    if (contracts != nullptr)
                    {
                        fail (promise.use, "wrong-override",
                              "'" + other->name + "' has a contract, and '" + function->name +
                                  "' knows nothing about it, so '" + symbol->name +
                                  "' has to replace it, or '" + function->owner->name +
                                  "' has to have the interface");
                    }
                    return;
                }
                for (const Promise& known : promises)
                {
                    if (known.function == function &&
                        (hasRequires (contracts) || hasRequires (getPromised (known.promise))))
                    {
                        fail (promise.use, "wrong-override",
                              "'" + known.promise->name + "' and '" + other->name +
                                  "' are the same function here, and one of them "
                                  "requires something that the other does not say");
                    }
                }
                function->isPromised = true;
                m_kept.emplace (function, origin);
                promises.push_back (promise);
            }

            /** Gives a function of a class the contracts of an interface, before its own. */
            void
            addContracts (const Symbol* symbol, const Promise& promise)
            {
                // to whom they belong, for messages and for what this module can use
                Instance* instance = m_program.addInstance (Instance{
                    promise.promise, {symbol->type}, promise.function, promise.use, {promise.use}});
                Node* own = promise.function->node->firstChild->next->next->next;
                Node* copies =
                    clone (m_written.at (promise.promise->node)->firstChild->next->next->next,
                           instance, {});
                if (copies->firstChild == nullptr)
                {
                    return;
                }
                copies->lastChild->next = own->firstChild;
                own->lastChild = own->firstChild == nullptr ? copies->lastChild : own->lastChild;
                own->firstChild = copies->firstChild;
            }

            /** An override has the parameters and the result of what it replaces. */
            void
            checkOverride (const Symbol* function)
            {
                compareSignatures (function, function->overridden, ", and this replaces it");
            }

            /** Compares a function with the one that says how it has to look. */
            void
            compareSignatures (const Symbol* function, const Symbol* other, const std::string& end)
            {
                const std::string what = "'" + other->name + "'";
                const std::vector<Symbol*>& parameters = function->parameters;
                if (parameters.size () != other->parameters.size ())
                {
                    std::size_t count = other->parameters.size () - 1;
                    fail (function->node, "wrong-override",
                          what + " has " + std::to_string (count) +
                              (count == 1 ? " parameter" : " parameters") + end);
                }
                if (parameters[0]->isMutable != other->parameters[0]->isMutable)
                {
                    fail (function->node,
                          parameters[0]->isMutable ? "missing-const" : "unneeded-const",
                          what + (parameters[0]->isMutable
                                      ? " has 'const' after the ')', so this too"
                                      : " has no 'const' after the ')', so leave "
                                        "it out"));
                }
                for (std::size_t i = 1; i < parameters.size (); ++i)
                {
                    const Symbol* mine = parameters[i];
                    const Symbol* theirs = other->parameters[i];
                    if (mine->name != theirs->name || mine->type != theirs->type ||
                        mine->isMutable != theirs->isMutable)
                    {
                        fail (mine->node, "wrong-override",
                              "this has to be '" + std::string (theirs->isMutable ? "" : "const ") +
                                  theirs->type->name + " " + theirs->name + "', as in " + what);
                    }
                }
                const Symbol* interface = getClass (other->type);
                bool isAny = interface != nullptr && interface->isInterface;
                if (isAny && !hasInterface (getClass (function->type), interface))
                {
                    fail (function->node, "wrong-interface",
                          what + " returns an object of a class with the interface '" +
                              interface->name + "'" + end);
                }
                if ((function->type != other->type && !isAny) ||
                    function->isReference != other->isReference ||
                    function->isMutable != other->isMutable)
                {
                    bool isConst =
                        !other->isMutable &&
                        (other->isReference || (isPlain (other->type) && other->type != m_nothing));
                    fail (function->node, "wrong-override",
                          what + " returns '" + (isConst ? "const " : "") +
                              (other->type == m_nothing ? "void" : other->type->name) +
                              (other->isReference ? "&" : "") + "'" + end);
                }
                const Node* contracts = function->node->firstChild->next->next->next;
                for (const Node* node = contracts->firstChild; node != nullptr; node = node->next)
                {
                    if (node->kind == NodeKind::Requires)
                    {
                        fail (node, "wrong-override",
                              "this has to do whatever " + what +
                                  " does, so it cannot require anything else");
                    }
                }
            }

            /** The first function that a class still has to write before anybody can make one. */
            static const Symbol*
            findMissing (const Symbol* symbol)
            {
                for (const Symbol* owner = symbol; owner != nullptr; owner = owner->base)
                {
                    for (const auto& [name, member] : owner->members)
                    {
                        if (member->isAbstract && findInherited (symbol, name) == member)
                        {
                            return member;
                        }
                    }
                }
                return nullptr;
            }

            std::set<const Symbol*> m_resolved; // classes whose members are known

            void
            addConstants (Symbol* symbol)
            {
                for (Node* node = symbol->node->firstChild->next; node != nullptr;
                     node = node->next)
                {
                    if (node->kind == NodeKind::Const)
                    {
                        attempt ([&] { addMember (symbol, node); });
                    }
                }
            }

            Symbol*
            addMember (Symbol* symbol, Node* node)
            {
                std::string name (node->lexeme.text);
                if (symbol->members.count (name) != 0)
                {
                    fail (node, "name-taken",
                          "there is already something named '" + name + "' in '" + symbol->name +
                              "'");
                }
                Symbol* member = m_program.addSymbol (
                    node->kind == NodeKind::Function ? SymbolKind::Function : SymbolKind::Constant,
                    symbol->name + "." + name, node);
                member->owner = symbol;
                symbol->members[name] = member;
                node->symbol = member;
                return member;
            }

            void
            resolveMembers (Symbol* symbol)
            {
                if (!m_resolved.insert (symbol).second)
                {
                    return;
                }
                if (symbol->base != nullptr)
                {
                    resolveMembers (symbol->base);
                    symbol->fields = symbol->base->fields;
                }
                if (symbol->isInterface)
                {
                    for (const Node* node = symbol->node->firstChild->next; node != nullptr;
                         node = node->next)
                    {
                        m_written[node] = clone (node, node->instance, {});
                    }
                    addFunctionsOfOthers (symbol);
                }
                for (Node* node = symbol->node->firstChild->next; node != nullptr;
                     node = node->next)
                {
                    resolveMember (symbol, node);
                }
                addReleasing (symbol);
                attempt ([&] { checkSingletonClass (symbol); });
            }

            void
            resolveMember (Symbol* symbol, Node* node)
            {
                attempt (
                    [&]
                    {
                        if (node->kind == NodeKind::Const)
                        {
                            checkAnnotations (node, node->firstChild);
                            return;
                        }
                        std::string name (node->lexeme.text);
                        bool isInherited =
                            symbol->base != nullptr && symbol->base->findField (name) != nullptr;
                        if ((symbol->findField (name) != nullptr && !isInherited) ||
                            symbol->members.count (name) != 0)
                        {
                            fail (node, "name-taken",
                                  "there is already something named '" + name + "' in '" +
                                      symbol->name + "'");
                        }
                        if (node->kind == NodeKind::Field)
                        {
                            checkInherited (symbol, node, nullptr);
                            addField (symbol, node);
                            return;
                        }
                        Symbol* member = addMember (symbol, node);
                        if (name == INVARIANT_NAME)
                        {
                            symbol->invariant = member;
                        }
                        if (node->instance != nullptr && node->instance->symbol == nullptr)
                        {
                            const_cast<Instance*> (node->instance)->symbol = member;
                        }
                        const Node* line = getTemplate (node);
                        line = line == nullptr ? getFunctionParameter (node) : line;
                        member->isTemplate = line != nullptr;
                        (line != nullptr ? m_program.templates : m_program.functions)
                            .push_back (member);
                        member->isSingleton = symbol->isSingleton && name == INSTANCE_NAME;
                        member->isVirtual = node->isVirtual;
                        member->isAbstract = node->isAbstract;
                        if (node->isConstructor)
                        {
                            requireConstructed (symbol, node);
                        }
                        if (!node->isStatic)
                        {
                            checkInherited (symbol, node, member);
                        }
                        checkAnnotations (node, node->firstChild);
                        if (line != nullptr)
                        {
                            checkFunctionTemplate (member, line);
                        }
                    });
            }

            /** Whether an object owns something that has to be released. */
            static bool
            hasToBeReleased (const Symbol* field)
            {
                return !field->isReference && isReleasable (field->type);
            }

            /**
             * Gives a 'Releasable' its 'release' and 'isReleased', if it only contains others and
             * nobody wrote them. The first one is empty, since the fields are released after it.
             */
            void
            addReleasing (Symbol* symbol)
            {
                if (symbol->isInterface || symbol->isException || !isReleasable (symbol->type))
                {
                    return;
                }
                showDefaults (symbol);
                std::vector<Node*> asked;
                bool hasOwn = false; // fields that the base class does not have
                for (const Symbol* field : symbol->fields)
                {
                    if (field->type == nullptr)
                    {
                        return; // it is reported, and could be one that counts
                    }
                    if (!hasToBeReleased (field))
                    {
                        continue;
                    }
                    hasOwn = hasOwn || symbol->base == nullptr ||
                             symbol->base->findField (field->name) == nullptr;
                    const Node* place = symbol->node;
                    Node* object =
                        makeNode (place, NodeKind::Member, m_program.keepName (field->name),
                                  {makeNode (place, NodeKind::Name, "this")});
                    asked.push_back (makeNode (
                        place, NodeKind::Call, "(",
                        {makeNode (place, NodeKind::Member, IS_RELEASED_NAME, {object})}));
                }
                // whoever says when it is released has something else that has to be released
                bool isAsked = symbol->members.count (std::string (IS_RELEASED_NAME)) != 0;
                if (!isAsked && needsDefault (symbol, IS_RELEASED_NAME, hasOwn))
                {
                    Node* condition = asked[0];
                    for (std::size_t i = 1; i < asked.size (); ++i)
                    {
                        condition =
                            makeNode (symbol->node, NodeKind::Binary, "and", {condition, asked[i]});
                    }
                    Node* type = makeNode (symbol->node, NodeKind::TypeName, "bool");
                    type->bound = m_bool;
                    Node* result = makeNode (symbol->node, NodeKind::Result, "", {type});
                    result->isConst = true;
                    addDefault (symbol, IS_RELEASED_NAME, result,
                                makeNode (symbol->node, NodeKind::Return, "return", {condition}));
                }
                if (!isAsked && needsDefault (symbol, RELEASE_NAME, hasOwn))
                {
                    addDefault (symbol, RELEASE_NAME, makeNode (symbol->node, NodeKind::Result, ""),
                                nullptr);
                }
            }

            /** What a public class inherits from one that is not can be used by others too. */
            static void
            showDefaults (const Symbol* symbol)
            {
                for (const Symbol* base = symbol->base; symbol->node->isPublic && base != nullptr;
                     base = base->base)
                {
                    for (const auto& [name, member] : base->members)
                    {
                        member->node->isPublic = member->node->isPublic || member->node->isAdded;
                    }
                }
            }

            /** Why the compiler does not write a function of a 'Releasable', if it is one. */
            static std::string
            explainNoDefault (const Symbol* symbol, const Symbol* promise)
            {
                if (!isReleasable (promise->owner->type) || !isReleasable (symbol->type) ||
                    (promise->node->lexeme.text != RELEASE_NAME &&
                     promise->node->lexeme.text != IS_RELEASED_NAME))
                {
                    return "";
                }
                if (symbol->findField (std::string (promise->node->lexeme.text)) != nullptr)
                {
                    return "; it has a field with this name";
                }
                bool hasFields =
                    std::any_of (symbol->fields.begin (), symbol->fields.end (), hasToBeReleased);
                return hasFields
                           ? "; it has an 'isReleased' of its own, so only you know what else "
                             "has to be released"
                           : "; none of its fields has to be released, so only you know what "
                             "does";
            }

            /** Whether the compiler writes a function of a class with fields that are released. */
            static bool
            needsDefault (const Symbol* symbol, std::string_view name, bool hasOwn)
            {
                std::string text (name);
                if (!hasOwn || symbol->members.count (text) != 0 ||
                    symbol->findField (text) != nullptr)
                {
                    return false;
                }
                const Symbol* inherited = findInherited (symbol->base, text);
                return inherited == nullptr || inherited->node->isAdded;
            }

            void
            addDefault (Symbol* symbol, std::string_view name, Node* result, Node* statement)
            {
                const Node* place = symbol->node;
                const Symbol* inherited = findInherited (symbol->base, std::string (name));
                Node* body = makeNode (place, NodeKind::Block, "{");
                if (statement != nullptr)
                {
                    addChild (body, statement);
                }
                Node* object = makeCapture (place, "this", symbol->type);
                object->isConst = name == IS_RELEASED_NAME;
                Node* function =
                    makeNode (place, NodeKind::Function, name,
                              {makeNode (place, NodeKind::Annotations, ""),
                               makeNode (place, NodeKind::Parameters, "", {object}), result,
                               makeNode (place, NodeKind::Contracts, ""), body});
                function->isAdded = true;
                function->isPublic = place->isPublic;
                function->isConst = name == IS_RELEASED_NAME;
                function->isOverride = inherited != nullptr;
                // as somebody would have to write it, so that it never decides about inheritance
                function->isVirtual = symbol->base != nullptr || hasVirtual (place);
                addChild (symbol->node, function);
                resolveMember (symbol, function);
            }

            void
            checkSingletonClass (const Symbol* symbol)
            {
                if (!symbol->isSingleton)
                {
                    return;
                }
                if (symbol->isException)
                {
                    fail (symbol->node, "wrong-singleton",
                          "each 'throw' makes an exception, so none is a singleton");
                }
                auto found = symbol->members.find (INSTANCE_NAME);
                if (found == symbol->members.end () || !found->second->isSingleton)
                {
                    fail (symbol->node, "wrong-singleton",
                          "a singleton needs a function that makes its object: 'static " +
                              symbol->name + "& getInstance ()'");
                }
            }

            void
            checkFunctionTemplate (const Symbol* function, const Node* line)
            {
                if (function->isVirtual && line->kind == NodeKind::Parameter)
                {
                    fail (line, "wrong-override",
                          "a function that others can replace takes no function, since "
                          "nobody knows which ones it gets");
                }
                if (function->isVirtual)
                {
                    fail (line, "wrong-override",
                          "a function that others can replace is no template, since nobody "
                          "knows which types it needs");
                }
                if (function->isTest || function->isSingleton ||
                    (function->node->isStatic && function->node->lexeme.text == "main"))
                {
                    fail (line, "wrong-template",
                          "nobody gives this function any arguments, so nothing says what "
                          "its types are");
                }
                for (const Node* node = getFirstType (function->node); node != nullptr;
                     node = node->next)
                {
                    if (function->owner->members.count (node->lexeme.text) != 0)
                    {
                        failTwice (node);
                    }
                }
                if (function->node->instance == nullptr)
                {
                    checkTemplate (function->node, {}); // others are checked with their class
                }
            }

            void
            addField (Symbol* symbol, Node* node)
            {
                checkAnnotations (node, node->firstChild);
                Symbol* field = m_program.addSymbol (SymbolKind::Variable,
                                                     std::string (node->lexeme.text), node);
                field->isMutable = !node->isConst;
                symbol->fields.push_back (field);
                Node* type = node->firstChild->next;
                field->isReference = type->kind == NodeKind::ReferenceType;
                field->type = resolveType (field->isReference ? type->firstChild : type);
                if (!isContextType (field->type) || field->isReference)
                {
                    requireNoException (type, field->type);
                }
                if (field->isReference && !field->isMutable && isPlain (field->type) &&
                    dependsOnTypes (type))
                {
                    field->isReference = false; // it is only another object for other types
                }
                if (!field->isReference && isSingletonType (field->type))
                {
                    fail (type, "wrong-singleton",
                          "'" + field->type->name +
                              "' is a singleton, and this field would hold a second one; "
                              "write '&' after its type to refer to it");
                }
                if (field->isReference && !field->isMutable && isPlain (field->type))
                {
                    fail (type, "unneeded-ampersand",
                          field->type->name + " is always copied, so leave out '&'");
                }
                if (field->isReference && symbol->isOpen)
                {
                    unsupported (type, "a field with '&' in a class that others inherit from");
                }
                if (field->isReference && symbol->isException)
                {
                    fail (type, "wrong-exception",
                          "an exception outlives its function, so it cannot refer to an object");
                }
            }

            static bool
            isSingletonType (const Type* type)
            {
                return type->is (TypeKind::Class) && type->symbol->isSingleton;
            }

            /** What a 'getInstance' returns, which is the only place that makes its object. */
            const Node* m_instance = nullptr;

            // what refers to others stays where it was made, so that nobody loses sight of it
            void
            requireNoReleasable (const Node* node, const Type* type)
            {
                while (type->element != nullptr)
                {
                    type = type->element;
                    if (isSingletonType (type))
                    {
                        fail (node, "wrong-singleton",
                              "'" + type->name +
                                  "' is a singleton, and this would hold a second one; use '" +
                                  type->name + ".getInstance ()' where you need it");
                    }
                    if (isReleasable (type))
                    {
                        unsupported (node, "an array or a '?' with objects that are released");
                    }
                }
            }

            void
            requireNoReferences (const Node* node, const Type* type)
            {
                bool isInside = type->is (TypeKind::Slice) || type->is (TypeKind::Optional);
                if (isInside)
                {
                    requireNoException (node, type->element);
                }
                if (m_classesAreKnown)
                {
                    requireNoReleasable (node, type);
                }
                if (m_classesAreKnown && isInside && holdsReferences (type))
                {
                    fail (node, "wrong-type",
                          "'" + type->element->name +
                              "' refers to other objects, so it "
                              "cannot be a part of anything");
                }
            }

            static bool
            isErrorType (const Type* type)
            {
                return type->is (TypeKind::Class) && type->symbol->isError;
            }

            static bool
            isExceptionType (const Type* type)
            {
                return type->is (TypeKind::Class) && type->symbol->isException;
            }

            /**
             * An exception only has one name, and nobody copies it: another place could only have
             * the part of it that a wider class shows.
             */
            void
            requireNoException (const Node* node, const Type* type)
            {
                if (isTransactionType (type))
                {
                    fail (node, "wrong-transaction",
                          "a 'Transaction' belongs to its block, so it is only read and "
                          "given to functions as a 'const' argument");
                }
                if (isContextType (type) || (m_classesAreKnown && holdsContext (type)))
                {
                    requireNoContext (node, type);
                }
                if (node->tree->getName () == std::string (SYSTEM_MODULE) + ":" + TRANSACTION_NAME)
                {
                    return; // the one class that keeps them
                }
                if (isExceptionType (type))
                {
                    fail (node, "wrong-exception",
                          "'" + type->name +
                              "' is an exception, which is only thrown, caught and given to "
                              "functions as a 'const' argument, so nothing else can keep or "
                              "return one");
                }
                if (isErrorType (type))
                {
                    fail (node, "wrong-exception",
                          "'" + type->name +
                              "' is an error, which is only caught and given to functions as a "
                              "'const' argument, so nothing else can keep or return one; its "
                              "texts can be kept");
                }
            }

            bool m_classesAreKnown = false;

            void
            requireConstFields (const Symbol* symbol)
            {
                for (const Symbol* field : getOwnFields (symbol))
                {
                    if (field->isMutable && !field->node->isPublic && m_changed.count (field) == 0)
                    {
                        requireChange (field, "nothing changes '" + field->name +
                                                  "', so it has to be 'const'");
                    }
                }
            }

            // C++ needs a class after those that it contains
            void
            orderClass (Symbol* symbol)
            {
                int& state = m_classState[symbol];
                if (state == 2)
                {
                    return;
                }
                if (state == 1)
                {
                    fail (symbol->node, "impossible-type",
                          "'" + symbol->name +
                              "' contains itself; use an array for the inner ones");
                }
                state = 1;
                if (symbol->isException && symbol->isOpen)
                {
                    fail (symbol->node, "wrong-exception",
                          "an exception has no 'virtual' functions");
                }
                if (symbol->base != nullptr)
                {
                    orderClass (symbol->base);
                }
                for (Symbol* interface : symbol->open)
                {
                    orderClass (interface);
                }
                for (const Symbol* field : symbol->fields)
                {
                    const Type* type = field->type;
                    if (type != nullptr)
                    {
                        requireNoReleasable (field->node, type);
                    }
                    bool isInFixed = false;
                    while (type != nullptr && (type->is (TypeKind::Optional) || isFixed (type)))
                    {
                        isInFixed = isInFixed || isFixed (type);
                        type = type->element;
                    }
                    if (type != nullptr && type->is (TypeKind::Class))
                    {
                        orderClass (type->symbol);
                    }
                    if (isInFixed)
                    {
                        requireNoOpen (field->node, type);
                    }
                    bool isInside =
                        field->type != nullptr &&
                        (field->type->is (TypeKind::Slice) || field->type->is (TypeKind::Optional));
                    if (isInside && holdsReferences (field->type))
                    {
                        fail (field->node, "wrong-type",
                              "'" + field->type->element->name +
                                  "' refers to other objects, so it cannot be a part "
                                  "of anything");
                    }
                    if (!field->isReference && field->type != nullptr &&
                        holdsReferences (field->type))
                    {
                        fail (field->node, "missing-ampersand",
                              "a field of this type needs '&', since '" + field->type->name +
                                  "' refers to other objects");
                    }
                    if (symbol->isException && field->type != nullptr && holdsSlices (field->type))
                    {
                        fail (field->node, "lives-longer",
                              "an exception outlives the memory of its function, so it "
                              "cannot hold " +
                                  std::string (holdsOpen (field->type)
                                                   ? "an object that others inherit "
                                                     "from"
                                                   : "an array"));
                    }
                }
                requireSmall (symbol->node, symbol->type);
                requireOwnContext (symbol);
                m_classState[symbol] = 2;
                m_program.classes.push_back (symbol);
            }

            /** An object with a context has one owner, whose type says exactly what it is. */
            void
            requireOwnContext (const Symbol* symbol)
            {
                for (const Symbol* field : symbol->fields)
                {
                    if (field->type == nullptr)
                    {
                        continue;
                    }
                    if (field->isReference)
                    {
                        if (!isContextType (field->type)) // that was an error already
                        {
                            requireNoContext (field->node, field->type);
                        }
                        continue;
                    }
                    if (holdsLinks (field->type) &&
                        (symbol->isOpen || symbol->base != nullptr || !symbol->open.empty () ||
                         symbol->isException || symbol->isError || symbol->isSingleton ||
                         isReleasable (symbol->type)))
                    {
                        unsupported (field->node,
                                     "a 'Link' in a singleton, in something 'Releasable' or "
                                     "thrown, and in a class with others above or below it");
                    }
                    const bool isPart =
                        field->type->is (TypeKind::Slice) || field->type->is (TypeKind::Optional);
                    if (isPart && holdsContext (field->type))
                    {
                        requireNoContext (field->node, field->type);
                    }
                    if (holdsContext (field->type) && !isContextType (symbol->type) &&
                        (symbol->isOpen || symbol->base != nullptr || !symbol->open.empty () ||
                         symbol->isException || symbol->isError ||
                         (symbol->isSingleton && holdsContext (field->type, false)) ||
                         isReleasable (symbol->type)))
                    {
                        unsupported (field->node,
                                     "a 'Context' in a singleton, in something 'Releasable' or "
                                     "thrown, and in a class with others above or below it");
                    }
                }
            }

            /** Checks that a value has no context where it would need a second owner. */
            void
            requireNoContext (const Node* node, const Type* type)
            {
                if (holdsContext (type))
                {
                    unsupported (node, "a 'Context' in an array, a '?', a task or another "
                                       "'Context', and a reference to one");
                }
            }

            const Type*
            resolveType (Node* node)
            {
                bool allowsInterface = std::exchange (m_allowsInterface, false);
                if (isTaskName (node))
                {
                    fail (node, "wrong-task",
                          "a 'Task' is only the type of a variable that 'start' sets, in a "
                          "'tasks' block");
                }
                if (node->kind == NodeKind::SliceType)
                {
                    const Type* element = resolveType (node->firstChild);
                    const Type* type = isFixedType (node)           ? resolveFixed (node, element)
                                       : node->lexeme.text.empty () ? m_program.getSlice (element)
                                                                    : m_program.getCapped (element);
                    requireNoReferences (node->firstChild, type);
                    return type;
                }
                if (node->kind == NodeKind::OptionalType)
                {
                    const Type* element = resolveType (node->firstChild);
                    if (element->is (TypeKind::Optional))
                    {
                        fail (node, "impossible-type", "a value cannot be optional twice");
                    }
                    const Type* type = m_program.getOptional (element);
                    requireNoReferences (node->firstChild, type);
                    return type;
                }
                const Type* type = findType (node);
                if (type == nullptr)
                {
                    failUnknown (node);
                }
                if (type->is (TypeKind::Class) && type->symbol->isInterface && !allowsInterface)
                {
                    type->symbol->isUsed = true;
                }
                return type;
            }

            /** An array with a length that is known when compiling. */
            const Type*
            resolveFixed (Node* node, const Type* element)
            {
                Node* size = node->lastChild;
                std::int64_t length = computeLength (size);
                m_program.arguments.push_back (size);
                if (length < 1 || length > MAX_FIXED)
                {
                    fail (size, "impossible-type",
                          "the length of such an array is from 1 to " + std::to_string (MAX_FIXED) +
                              ", since it is in the variable itself; use a T[] or a T[max]");
                }
                if (m_classesAreKnown)
                {
                    requireNoOpen (size, element);
                }
                const Type* type = m_program.getFixed (element, length);
                requireSmall (size, type);
                return type;
            }

            /** Checks that a type with a T[SIZE] in it fits on the stack. */
            void
            requireSmall (const Node* node, const Type* type)
            {
                if (countValues (type) > MAX_FIXED)
                {
                    fail (node, "impossible-type",
                          type->name + " has more than " + std::to_string (MAX_FIXED) +
                              " values in the variable itself; use a T[] or a T[max] for "
                              "some of them");
                }
            }

            /** How many numbers, texts and the like are in a variable, up to one too many. */
            static std::int64_t
            countValues (const Type* type)
            {
                if (type->is (TypeKind::Optional))
                {
                    return countValues (type->element);
                }
                if (isFixed (type))
                {
                    // both are small, so the product is not too large
                    return std::min (type->length * countValues (type->element), MAX_FIXED + 1);
                }
                if (!type->is (TypeKind::Class) || isOpen (type))
                {
                    return 1;
                }
                std::int64_t count = 0;
                for (const Symbol* field : type->symbol->fields)
                {
                    count += field->isReference || field->type == nullptr
                                 ? 1
                                 : countValues (field->type);
                    if (count > MAX_FIXED)
                    {
                        return MAX_FIXED + 1;
                    }
                }
                return std::max<std::int64_t> (count, 1);
            }

            static constexpr std::int64_t MAX_FIXED = 65536; // a stack has a few megabytes

            std::int64_t
            computeLength (Node* node)
            {
                expect (node, m_i64);
                try
                {
                    return std::int64_t (compute (node));
                }
                catch (const Unknown& unknown)
                {
                    failConstant (node, unknown);
                }
            }

            void
            requireNoOpen (const Node* node, const Type* element)
            {
                if (holdsOpen (element))
                {
                    unsupported (node, "an array with a fixed length for objects that others "
                                       "inherit from");
                }
            }

            void
            resolveSignatures (Symbol* symbol)
            {
                for (Node* node = symbol->node->firstChild->next; node != nullptr;
                     node = node->next)
                {
                    if (node->kind == NodeKind::Const && node->symbol != nullptr &&
                        m_constants.count (node->symbol) == 0)
                    {
                        m_beingChecked.insert (node->symbol);
                        attempt ([&] { checkConstant (node); });
                        m_beingChecked.erase (node->symbol);
                    }
                    else if (node->kind == NodeKind::Function && !node->symbol->isTemplate)
                    {
                        attempt ([&] { resolveSignature (node->symbol); });
                    }
                }
            }

            void
            checkConstant (Node* node)
            {
                m_constants.insert (node->symbol);
                Node* typeNode = node->firstChild->next;
                const Type* type = resolveType (typeNode);
                if (!type->is (TypeKind::Int) && !type->is (TypeKind::Float) &&
                    !type->is (TypeKind::Bool) && !type->is (TypeKind::Str) &&
                    !type->is (TypeKind::Enum) && type != m_char)
                {
                    fail (typeNode, "wrong-constant",
                          "a constant is a number, a bool, a char, a String or the value "
                          "of an enum");
                }
                Node* value = typeNode->next;
                requireConstant (value);
                expect (value, type);
                if (type == m_str && value->kind != NodeKind::String &&
                    value->kind != NodeKind::Name)
                {
                    fail (value, "wrong-constant", "a constant String is a literal");
                }
                // only now, so that a constant can use only those before it
                node->symbol->type = type;
                m_program.constants.push_back (node->symbol);
                if (type->is (TypeKind::Int))
                {
                    try
                    {
                        __int128 number = compute (value);
                        m_computed[node->symbol] = number;
                        node->symbol->number = describeNumber (number);
                    }
                    catch (const Unknown&)
                    {
                        // the program computes it, and stops if that goes wrong
                    }
                }
            }

            /**
             * Makes sure that the type of a constant is known where another one uses it. In a file
             * those before it are. Files have no order, so one of another file is checked now.
             */
            void
            requireKnownConstant (const Node* node, Symbol* constant)
            {
                if (constant->kind == SymbolKind::Constant && !m_beingChecked.empty () &&
                    constant->node->tree == node->tree &&
                    std::tie (constant->node->lexeme.line, constant->node->lexeme.column) >
                        std::tie (node->lexeme.line, node->lexeme.column))
                {
                    fail (node, "wrong-constant", "a constant can only use those before it");
                }
                if (constant->type != nullptr)
                {
                    return;
                }
                if (m_constants.count (constant) == 0)
                {
                    Symbol* own = m_class;
                    m_class = constant->owner;
                    m_beingChecked.insert (constant);
                    attempt ([&] { checkConstant (constant->node); });
                    m_beingChecked.erase (constant);
                    m_class = own;
                }
                else if (m_beingChecked.count (constant) != 0)
                {
                    fail (node, "wrong-constant",
                          "'" + constant->name + "' needs this constant for its own value");
                }
                if (constant->type == nullptr)
                {
                    throw Mistake (); // reported where it is declared
                }
            }

            std::set<const Symbol*> m_beingChecked; // constants

            void
            requireConstant (const Node* node)
            {
                if (node->kind == NodeKind::Call || node->kind == NodeKind::Array ||
                    node->kind == NodeKind::ForAll || node->kind == NodeKind::Exists)
                {
                    fail (node, "wrong-constant",
                          "a constant can only use literals, operators and constants");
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
                            fail (node, "name-taken",
                                  "there is already a parameter named '" + name + "'");
                        }
                    }
                    Symbol* symbol = m_program.addSymbol (SymbolKind::Variable, name, node);
                    symbol->isParameter = true;
                    node->symbol = symbol;
                    symbol->isMutable = !node->isConst;
                    m_allowsInterface = name == "this";
                    symbol->type = resolveType (node->firstChild->next);
                    if (symbol->isMutable && name != "this" && !holdsContext (symbol->type))
                    {
                        requireNoException (node->firstChild->next, symbol->type);
                    }
                    function->parameters.push_back (symbol);
                }
                Node* result = parameters->next;
                Node* written = result->firstChild;
                function->isReference =
                    written != nullptr && written->kind == NodeKind::ReferenceType;
                function->isMutable = function->isReference && !result->isConst;
                function->isStep = function->isMutable && function->node->lexeme.text == "next" &&
                                   hasSystemInterface (function->owner, "MutableIterator");
                Node* type = function->isReference ? written->firstChild : written;
                m_allowsInterface = function->owner->isInterface && type != nullptr &&
                                    type->kind == NodeKind::TypeName;
                function->type = written == nullptr ? m_nothing : resolveType (type);
                if (written != nullptr && (!holdsContext (function->type) || function->isReference))
                {
                    // who gets a singleton only reaches what it shares with a lock
                    if (!function->isSingleton || holdsContext (function->type, false))
                    {
                        requireNoException (type, function->type);
                    }
                }
                if (function->isReference && !function->isMutable && isPlain (function->type) &&
                    dependsOnTypes (written))
                {
                    function->isReference = false; // a value for these types, and copied
                }
                bool canBeOther = written != nullptr && dependsOnTypes (written);
                if (function->isSingleton)
                {
                    addSingleton (function, written);
                }
                else if (function->isReference)
                {
                    checkReferenceResult (function, written);
                }
                else if (isSingletonType (function->type))
                {
                    fail (written, "wrong-singleton",
                          "'" + function->type->name +
                              "' is a singleton, so nobody can return a new one; use '" +
                              function->type->name + ".getInstance ()'");
                }
                else if (isPlain (function->type) && !result->isConst && !canBeOther)
                {
                    fail (result, "missing-const",
                          "nobody can change this result, so write 'const " + function->type->name +
                              "'");
                }
                else if (!isPlain (function->type) && result->isConst &&
                         written->kind != NodeKind::ReferenceType)
                {
                    fail (result, "unneeded-const",
                          "this result belongs to the caller, who can change it, so leave "
                          "out 'const'");
                }
                bool isNamedMain =
                    function->node->isStatic && function->node->lexeme.text == "main";
                if (isNamedMain && (function->isTest || function->node->tree->isTest ()))
                {
                    fail (function->node, "wrong-test",
                          "'levain test' starts the tests, so they have no 'main'");
                }
                if (function->isTest)
                {
                    if (!function->parameters.empty () || function->type != m_nothing)
                    {
                        fail (function->node, "wrong-test",
                              "a test takes no parameters and returns nothing");
                    }
                    requireNoRequires (function->node, "'levain test' calls this");
                    if (function->expectedError != nullptr)
                    {
                        Node* error = const_cast<Node*> (function->expectedError);
                        const Type* type = resolveType (error);
                        if (!isErrorType (type))
                        {
                            fail (error, "wrong-exception", "'" + type->name + "' is not an error");
                        }
                        error->symbol = type->symbol;
                    }
                    if (function->expectedException != nullptr)
                    {
                        Node* exception = const_cast<Node*> (function->expectedException);
                        exception->symbol = resolveException (exception);
                    }
                }
                if (isNamedMain)
                {
                    requireForm (function, written);
                    // a module that others use can have one too, but it does not start anything
                    const std::string module = function->node->tree->getModule ();
                    const Symbol*& other = m_mains[module];
                    if (other != nullptr)
                    {
                        fail (function->node, "name-taken",
                              "there is already a program, '" + other->name + "'");
                    }
                    other = function;
                    requireNoRequires (function->node, "nobody in the program calls 'main'");
                    function->isMain = module == m_program.getModule ();
                }
            }

            /** The system gives each program its arguments, and wants an exit code. */
            void
            requireForm (const Symbol* main, const Node* result)
            {
                const auto& parameters = main->parameters;
                if (parameters.size () != 1 || parameters.front ()->type->name != "String[]" ||
                    parameters.front ()->isMutable || main->type->name != "int32" ||
                    result->kind == NodeKind::ReferenceType)
                {
                    fail (main->node, "wrong-main",
                          "a program starts with 'static const int32 main (const String[] "
                          "arguments)'");
                }
            }

            /**
             * Adds the variable that stands for a singleton. Each call becomes a use of it, so all
             * rules for variables hold for it too. The function itself makes a new object.
             */
            void
            addSingleton (Symbol* function, const Node* written)
            {
                const Node* node = function->node;
                if (!node->isStatic || !function->parameters.empty ())
                {
                    fail (node, "wrong-singleton",
                          "'getInstance' of a singleton is 'static' and has no parameters");
                }
                if (!function->isReference)
                {
                    fail (written == nullptr ? node : written, "wrong-singleton",
                          "everybody gets the same singleton, so write '&' after its type");
                }
                if (function->type != function->owner->type)
                {
                    fail (written, "wrong-singleton",
                          "'getInstance' gives the object of its own class, '" +
                              function->owner->name + "'");
                }
                if (holdsReferences (function->type))
                {
                    fail (written, "wrong-singleton",
                          "a singleton is an object that does not refer to others");
                }
                for (const Node* contract = node->firstChild->next->next->next->firstChild;
                     contract != nullptr; contract = contract->next)
                {
                    if (contract->kind == NodeKind::Requires ||
                        contract->kind == NodeKind::Ensures ||
                        contract->kind == NodeKind::EnsuresThrown)
                    {
                        unsupported (contract, "a condition for a singleton");
                    }
                }
                Symbol* variable = m_program.addSymbol (SymbolKind::Variable,
                                                        function->name + " ()", function->node);
                variable->type = function->type;
                variable->isMutable = function->isMutable;
                variable->isParameter = true; // it was there before the function that uses it
                variable->maker = function;
                function->singleton = variable;
                function->isReference = false;
                function->isMutable = false;
            }

            void
            checkReferenceResult (const Symbol* function, const Node* written)
            {
                if (function->node->isStatic)
                {
                    fail (written, "unneeded-ampersand",
                          "a 'static' function has no object that it could hand out a "
                          "part of, so leave out '&'" +
                              std::string (function->node->lexeme.text == INSTANCE_NAME
                                               ? ", or mark the class with '@singleton'"
                                               : ""));
                }
                if (!function->isMutable && isPlain (function->type))
                {
                    fail (written, "unneeded-ampersand",
                          function->type->name + " is always copied, so leave out '&'");
                }
                if (function->isMutable && function->node->isConst)
                {
                    fail (written, "missing-const",
                          "the caller can change the object through this result, so write "
                          "'const' in front of it, or leave it out after the ')'");
                }
            }

            void
            checkFunction (Symbol* function)
            {
                m_function = function;
                m_class = function->owner;
                m_locals.clear ();
                m_breaksNew = false;
                m_sharing.clear ();
                m_blocks.assign (1, 0);
                m_ownerBlocks.clear ();
                m_gone.clear ();
                m_context = 0;
                m_namedBlock = nullptr;
                m_loopDepth = 0;
                m_rounds = 0;
                m_catching = 0;
                m_present.clear ();
                m_returned.clear ();
                m_scopes.assign (1, Scope ());
                std::size_t mistakes = m_program.diagnostics.size ();
                for (const auto* parameters : {&function->parameters, &function->functions})
                {
                    for (Symbol* parameter : *parameters)
                    {
                        attempt ([&] { addToScope (parameter); });
                    }
                }
                Node* contracts = function->node->firstChild->next->next->next;
                for (Node* node = contracts->firstChild; node != nullptr; node = node->next)
                {
                    m_inContract = true;
                    attempt (
                        [&]
                        {
                            checkContract (node);
                            if (isReleasedCheck (function))
                            {
                                const Node* object = findWholeObject (node);
                                if (object != nullptr)
                                {
                                    fail (object, "wrong-release",
                                          "'" + function->name +
                                              "' also has to work after an error in the middle of "
                                              "a change, so its contract can only use the fields "
                                              "of the object");
                                }
                            }
                        });
                    m_inContract = false;
                }
                if (isInvariant (function))
                {
                    for (const Node* node = contracts->firstChild; node != nullptr;
                         node = node->next)
                    {
                        if (node->firstChild->type != nullptr) // others are reported already
                        {
                            attempt ([&] { checkClassInvariants (node); });
                        }
                    }
                    return;
                }
                if (function->isAbstract)
                {
                    return;
                }
                Node* body = contracts->next;
                std::vector<Node*> releasing = releaseFields (function, body);
                // each 'try' that releases a field is right by itself
                Node* written = body;
                for (std::size_t i = 0; i < releasing.size (); ++i)
                {
                    written = written->firstChild->firstChild;
                }
                if (function->node->isConstructor && hasVirtual (function->owner))
                {
                    attempt ([&] { requireOnlyFields (body); });
                }
                bool ends = checkBlock (written, written->firstChild);
                checkReleasing (releasing);
                if (canBreakInvariant (function) || m_breaksNew ||
                    (isReleasedCheck (function) && !getInvariants (function->owner).empty ()))
                {
                    markWholeObjects (body);
                }
                // a statement with a mistake may be the one that returns
                if (!ends && function->type != m_nothing &&
                    m_program.diagnostics.size () == mistakes)
                {
                    report (function->node, "missing-return",
                            "'" + function->name + "' can end without returning a value");
                }
                if (m_program.diagnostics.size () == mistakes)
                {
                    requireConst (function);
                }
            }

            ////////////////////////////////////////////////////////////////////
            // Invariants of classes
            ////////////////////////////////////////////////////////////////////

            /**
             * The fields that the invariants of each class read, and whether they read more of them
             * than the length. Changing an element does not matter to those that do not.
             */
            std::map<const Symbol*, std::map<std::string_view, bool>> m_guarded;

            static bool
            isThis (const Node* node)
            {
                return node->kind == NodeKind::Name && node->lexeme.text == "this";
            }

            /**
             * Checks that an invariant is only about the object itself. Whatever else it could read
             * would change without anybody looking at the invariant.
             */
            void
            checkClassInvariants (const Node* node)
            {
                if (isThis (node))
                {
                    fail (node, "wrong-contract",
                          "an invariant is what the functions of the object rely on, so it "
                          "can only read the fields of 'this'");
                }
                if (node->kind == NodeKind::Member && node->firstChild->type != nullptr &&
                    getField (node) != nullptr)
                {
                    const Symbol* field = getField (node);
                    if (field->isReference)
                    {
                        fail (node, "wrong-contract",
                              "'" + field->name +
                                  "' refers to somebody else's object, which can change at "
                                  "any time, so no invariant can be about it");
                    }
                    if (isThis (node->firstChild))
                    {
                        const Symbol* base = m_class->base;
                        if (field->isMutable && base != nullptr &&
                            base->findField (field->name) != nullptr)
                        {
                            fail (node, "wrong-contract",
                                  "the functions of '" + base->name + "' can change '" +
                                      field->name +
                                      "' and do not know this invariant, so it has to be "
                                      "there");
                        }
                        return;
                    }
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    checkClassInvariants (child);
                }
            }

            static void
            collectGuarded (const Node* node, std::map<std::string_view, bool>& fields)
            {
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (child->kind == NodeKind::Member && isThis (child->firstChild))
                    {
                        bool isLength =
                            node->kind == NodeKind::Member &&
                            (node->lexeme.text == "length" || node->lexeme.text == "maxLength");
                        bool& isMore = fields[child->lexeme.text];
                        isMore = isMore || !isLength;
                    }
                    collectGuarded (child, fields);
                }
            }

            /** The fields on the way to a place that invariants read. */
            std::vector<const Node*>
            findGuarded (const Node* place)
            {
                std::vector<const Node*> found;
                const Node* part = nullptr; // of what 'node' is
                for (const Node* node = place; node != nullptr;)
                {
                    bool isElement = part != nullptr && part->kind == NodeKind::Index;
                    if (node->kind == NodeKind::Member && node->firstChild->type != nullptr &&
                        node->firstChild->type->is (TypeKind::Class) &&
                        isGuarded (node->firstChild->type->symbol, node->lexeme.text, isElement))
                    {
                        found.push_back (node);
                    }
                    part = node;
                    node = node->kind == NodeKind::Member || node->kind == NodeKind::Index
                               ? node->firstChild
                           : isReferenceCall (node) ? node->firstChild->next
                                                    : nullptr;
                }
                return found;
            }

            bool
            isGuarded (const Symbol* symbol, std::string_view field, bool isElement)
            {
                for (const Symbol* other : getInvariants (symbol))
                {
                    auto [fields, isNew] = m_guarded.try_emplace (other);
                    if (isNew)
                    {
                        collectGuarded (other->node, fields->second);
                    }
                    auto guarded = fields->second.find (field);
                    if (guarded != fields->second.end () && (guarded->second || !isElement))
                    {
                        return true;
                    }
                }
                return false;
            }

            /**
             * Checks that only the functions of a class change what its invariants are about. Its
             * constructor is one of them, as soon as there is an object.
             */
            void
            requireOwnChange (const Node* place)
            {
                for (const Node* node : findGuarded (place))
                {
                    if (isThis (node->firstChild) && m_function->node->isConstructor)
                    {
                        m_breaksNew = true;
                        continue;
                    }
                    if (!isThis (node->firstChild) || m_function->enclosing != nullptr ||
                        m_function->node->isStatic)
                    {
                        fail (place, "wrong-contract",
                              "'" + node->firstChild->type->name + "' has an invariant about '" +
                                  std::string (node->lexeme.text) +
                                  "', so only its own functions can change that");
                    }
                }
            }

            /** Checks that nobody gets a part to change of which an invariant speaks. */
            void
            requireNoGuarded (const Node* place)
            {
                for (const Node* node : findGuarded (place))
                {
                    fail (place, "wrong-contract",
                          "'" + node->firstChild->type->name + "' has an invariant about '" +
                              std::string (node->lexeme.text) +
                              "', so nobody else can get it to change it");
                }
            }

            /** Whether this is the 'isReleased' of a 'Releasable'. */
            static bool
            isReleasedCheck (const Symbol* function)
            {
                return worksIfBroken (function) && !isReleasing (function);
            }

            /** Where some code uses its whole object, and not only a field, checked or not yet. */
            static const Node*
            findWholeObject (const Node* node, bool isCalled = false)
            {
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (isThis (child) && (node->kind != NodeKind::Member || isCalled))
                    {
                        return child;
                    }
                    bool isCallee = node->kind == NodeKind::Call && child == node->firstChild;
                    if (const Node* found = findWholeObject (child, isCallee))
                    {
                        return found;
                    }
                }
                return nullptr;
            }

            /**
             * Whether this only asks the object of a function if it is released, and nothing there
             * relies on the invariants. If the function that is called needs the whole object, it
             * checks its invariants itself, but a base class does not know those that came later.
             */
            bool
            asksIfReleased (const Node* call, const Node* object) const
            {
                if (call->kind != NodeKind::Call || call->symbol == nullptr ||
                    call->symbol->kind != SymbolKind::Function ||
                    call->firstChild->next != object || !isReleasedCheck (call->symbol))
                {
                    return false;
                }
                return call->symbol->isAbstract ||
                       getInvariants (call->symbol->owner) == getInvariants (m_class) ||
                       findWholeObject (call->symbol->node) == nullptr;
            }

            /**
             * The object that a constructor did not get to return, where the compiler releases it.
             * That works for a broken object too, so it does not have to keep its invariants.
             */
            static Node*
            getLostObject (const Node* statement)
            {
                const Node* call = statement->firstChild;
                if (statement->kind != NodeKind::CallStatement || !statement->isAdded ||
                    call->symbol == nullptr || call->symbol->kind != SymbolKind::Function ||
                    !isReleasing (call->symbol) || !isThis (call->firstChild->next))
                {
                    return nullptr;
                }
                return call->firstChild->next;
            }

            /** Marks where a function uses its whole object, and not only a field. */
            void
            markWholeObjects (Node* node) const
            {
                if (Node* object = m_breaksNew ? getLostObject (node) : nullptr)
                {
                    object->isAskedIfReleased = true;
                    return;
                }
                for (Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (isThis (child) && node->kind != NodeKind::Member)
                    {
                        bool isAsked = asksIfReleased (node, child);
                        (isAsked ? child->isAskedIfReleased : child->isWholeObject) = true;
                    }
                    markWholeObjects (child);
                }
            }

            // what never changes says so, except where a later version may change it
            void
            requireConst (const Symbol* function)
            {
                for (const Symbol* parameter : function->parameters)
                {
                    if (function->node->isPublic || function->isVirtual || function->isPromised ||
                        !parameter->isMutable || m_changed.count (parameter) != 0)
                    {
                        continue;
                    }
                    requireChangeLater (
                        parameter,
                        parameter->name == "this"
                            ? (function->node->instance != nullptr ? "this function"
                                                                   : "'" + function->name + "'") +
                                  " does not change its object, so write "
                                  "'const' after the ')'"
                            : "nothing changes '" + parameter->name + "', so it has to be 'const'");
                }
                for (const Symbol* local : m_locals)
                {
                    if (local->isMutable && m_changed.count (local) == 0 &&
                        !isOfConstructor (local))
                    {
                        requireChangeLater (local, "nothing changes '" + local->name +
                                                       "', so it has to be 'const'");
                    }
                }
            }

            /** Whether a variable stands for a part of the object that a constructor makes. */
            static bool
            isOfConstructor (const Symbol* local)
            {
                return local->name == "this" || isPartOfNew (local);
            }

            /** Whether it stands for a field, or for the part of the base class, before that. */
            static bool
            isPartOfNew (const Symbol* local)
            {
                return local->node != nullptr && local->node->isPartOfNew;
            }

            void
            requireChangeLater (const Symbol* symbol, const std::string& message)
            {
                if (symbol->node->instance != nullptr)
                {
                    m_unchanged.emplace_back (symbol, message); // other types are still to come
                }
                else
                {
                    report (symbol->node, "missing-const", message);
                }
            }

            /**
             * Takes the kind of error out of a 'requires' or a 'check', where it comes after the
             * condition. So nothing after this has to skip it.
             */
            void
            takeErrorKind (Node* node, Node* condition)
            {
                Node* argument = condition->next;
                if (argument == nullptr)
                {
                    return;
                }
                if (argument->lexeme.text != "errors")
                {
                    fail (argument, "wrong-contract",
                          "write 'errors' in front of the kind of an error");
                }
                const Type* type = resolveType (argument->firstChild);
                if (!isErrorType (type))
                {
                    fail (argument->firstChild, "wrong-exception",
                          "'" + type->name + "' is not an error");
                }
                if ((getErrorKinds (type->symbol) & ~unsigned (INDEX_ERROR | ARITHMETIC_ERROR)) !=
                    0)
                {
                    fail (
                        argument->firstChild, "wrong-contract",
                        "only 'IndexError' and 'ArithmeticError' can be named; the others say who "
                        "found the mistake");
                }
                if (node->tree->getModule () != SYSTEM_MODULE)
                {
                    fail (argument->firstChild, "wrong-contract",
                          "only the module 'system' names the kind of an error, so that it always "
                          "means the same");
                }
                node->error = type->symbol;
                condition->next = nullptr;
                node->lastChild = condition;
            }

            void
            checkContract (Node* node)
            {
                if (node->kind == NodeKind::Requires || node->kind == NodeKind::Invariant)
                {
                    takeErrorKind (node, node->firstChild);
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
                else if (node->kind == NodeKind::EnsuresThrown)
                {
                    Node* exceptions = node->firstChild->next;
                    for (Node* type = exceptions == nullptr ? nullptr : exceptions->firstChild;
                         type != nullptr; type = type->next)
                    {
                        type->symbol = resolveException (type);
                    }
                    m_inEnsures = true;
                    std::set<Symbol*> present = m_present;
                    attempt ([&] { expect (node->firstChild, m_bool); });
                    m_present = present;
                    m_inEnsures = false;
                }
                else if (node->kind == NodeKind::ChangesOnly)
                {
                    checkChanged (node);
                }
                else if (node->kind == NodeKind::ThrowsOnly)
                {
                    for (Node* type = node->firstChild; type != nullptr; type = type->next)
                    {
                        type->symbol = resolveException (type);
                        if (isAnyException (type->symbol))
                        {
                            fail (type, "wrong-contract",
                                  "this allows every exception, so leave it out");
                        }
                    }
                }
                else
                {
                    std::string_view limit = node->lexeme.text;
                    if (node->firstChild != nullptr || (limit != "throws" && limit != "allocates" &&
                                                        limit != "errors" && limit != "waits"))
                    {
                        unsupported (node, "'never " + std::string (limit) + "'");
                    }
                }
            }

            /** Checks the places in a 'changes only', which all have to be able to change. */
            void
            checkChanged (Node* contract)
            {
                std::set<std::string> known;
                for (Node* place = contract->firstChild; place != nullptr; place = place->next)
                {
                    const bool isField = place->kind == NodeKind::Member;
                    Node* object = isField ? place->firstChild : place;
                    std::string name (object->lexeme.text);
                    std::string what =
                        isField ? name + "." + std::string (place->lexeme.text) : name;
                    if (place->kind == NodeKind::TypeName)
                    {
                        const Type* type = resolveType (place);
                        place->type = type;
                        if (!isSingletonType (type))
                        {
                            fail (place, "wrong-contract",
                                  "'" + type->name +
                                      "' is not a singleton; name a parameter, a field of one, or "
                                      "a singleton");
                        }
                        name = type->name; // of a template, with its types
                        const auto maker = type->symbol->members.find (std::string (INSTANCE_NAME));
                        if (maker != type->symbol->members.end () &&
                            maker->second->singleton != nullptr &&
                            !maker->second->singleton->isMutable)
                        {
                            fail (place, "cannot-change",
                                  "'" + name + "' cannot change, so leave it out");
                        }
                        what = name;
                    }
                    else
                    {
                        infer (place, nullptr);
                        if (!object->symbol->isParameter)
                        {
                            fail (object, "wrong-contract",
                                  "'" + name +
                                      "' is not a parameter; name a parameter, a field of one, or "
                                      "a singleton");
                        }
                        const Symbol* field =
                            isField && object->type->is (TypeKind::Class)
                                ? object->type->symbol->findField (place->lexeme.text)
                                : nullptr;
                        if (isField && field == nullptr)
                        {
                            fail (place, "wrong-contract",
                                  "'" + what + "' is not a field, so name all of '" + name + "'");
                        }
                        if (!object->symbol->isMutable || (isField && !field->isMutable))
                        {
                            fail (place, "cannot-change",
                                  "'" + (object->symbol->isMutable ? what : name) +
                                      "' cannot change, so leave it out");
                        }
                    }
                    const auto next = known.lower_bound (name + ".");
                    const bool hasField = next != known.end () &&
                                          next->compare (0, name.size () + 1, name + ".") == 0;
                    if (known.count (name) != 0 || (!isField && hasField) ||
                        !known.insert (what).second)
                    {
                        fail (place, "wrong-contract", "'" + what + "' is here twice");
                    }
                }
            }

            Symbol*
            resolveException (Node* node)
            {
                const Type* type = resolveType (node);
                if (!type->is (TypeKind::Class) || !type->symbol->isException)
                {
                    fail (node, "wrong-exception",
                          "'" + type->name +
                              "' is not an exception, since it does not inherit from 'Exception'");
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
                    fail (symbol->node, "name-taken",
                          "there is already something named '" + symbol->name +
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
                return nullptr;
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
                m_blocksOfVariables[symbol] = m_namedBlock;
                m_blockOf[symbol] = m_blocks.back ();
                node->symbol = symbol;
                addToScope (symbol);
                return symbol;
            }

            ////////////////////////////////////////////////////////////////////
            // Statements. Each returns whether the code after it is never reached.
            ////////////////////////////////////////////////////////////////////

            /** What is known here about the variables of transactions. They never lose a value. */
            Carried
            getCarried (bool ends) const
            {
                if (ends)
                {
                    return std::nullopt;
                }
                std::set<Symbol*> carried;
                std::copy_if (m_present.begin (), m_present.end (),
                              std::inserter (carried, carried.end ()), isLater);
                return carried;
            }

            /** Leaves only what is also known on another path that comes to the same place. */
            static void
            meet (Carried& carried, const Carried& other)
            {
                if (!carried || !other)
                {
                    carried = carried ? carried : other;
                    return;
                }
                std::set<Symbol*> both;
                std::set_intersection (carried->begin (), carried->end (), other->begin (),
                                       other->end (), std::inserter (both, both.end ()));
                carried = std::move (both);
            }

            void
            addCarried (const Carried& carried)
            {
                if (carried)
                {
                    m_present.insert (carried->begin (), carried->end ());
                }
            }

            bool
            checkBlock (Node* block, Node* first)
            {
                m_blocks.push_back (++m_blockCount);
                bool ends = checkStatements (block, first);
                m_blocks.pop_back ();
                return ends;
            }

            bool
            checkStatements (Node* block, Node* first)
            {
                m_scopes.emplace_back ();
                std::set<Symbol*> present = m_present;
                bool ends = false;
                for (Node* node = first; node != nullptr; node = node->next)
                {
                    if (ends)
                    {
                        report (node, "never-reached", "this statement is never reached");
                        break;
                    }
                    Symbol* transaction = nullptr;
                    attempt (
                        [&]
                        {
                            if (node->kind == NodeKind::Transaction)
                            {
                                transaction = declareTransaction (block, node);
                            }
                            ends = checkStatement (node);
                        });
                    if (transaction != nullptr)
                    {
                        m_present.insert (transaction); // also after a mistake in its block
                    }
                    if (node->kind == NodeKind::Let && node->symbol != nullptr &&
                        node->symbol->isOwner)
                    {
                        ends = checkRest (block, node);
                        addCarried (m_carried);
                        break;
                    }
                }
                m_carried = getCarried (ends);
                m_present = present;
                m_scopes.pop_back ();
                block->alwaysLeaves = ends;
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
                        if (node->isAdded)
                        {
                            checkKept (node);
                            return false;
                        }
                        checkAssign (node);
                        return false;
                    case NodeKind::CallStatement:
                    {
                        Node* value = node->firstChild;
                        if (value->kind == NodeKind::Start)
                        {
                            checkStart (value);
                            if (value->type->element != m_nothing)
                            {
                                fail (value, "unused-result",
                                      "nobody gets the result of this task, of type " +
                                          value->type->element->name + "; give the task a name");
                            }
                            return false;
                        }
                        const Type* type = infer (value, nullptr);
                        if (type != m_nothing && !takesOut (value))
                        {
                            fail (value, "unused-result",
                                  "the result of this call, of type " + type->name +
                                      ", is not used");
                        }
                        return false;
                    }
                    case NodeKind::Return:
                        checkReturn (node);
                        return true;
                    case NodeKind::Throw:
                    {
                        if (m_inFinally)
                        {
                            fail (node, "wrong-jump",
                                  "a 'finally' block cannot let an exception escape");
                        }
                        checkThrow (node);
                        return true;
                    }
                    case NodeKind::Break:
                    case NodeKind::Continue:
                        if (m_loopDepth == 0 &&
                            (node->kind == NodeKind::Continue || m_switchDepth == 0))
                        {
                            requireNoTransaction (node);
                            fail (node, "wrong-jump", "there is no loop to leave here");
                        }
                        if (node->kind == NodeKind::Break && m_parallel.scope != 0 &&
                            m_loopDepth == m_parallel.loopDepth &&
                            m_switchDepth == m_parallel.switchDepth)
                        {
                            fail (node, "wrong-jump",
                                  "the other rounds of a '@parallel' loop run at the same "
                                  "time, so none can end the loop");
                        }
                        if (node->kind == NodeKind::Break && m_atBreak != nullptr)
                        {
                            meet (*m_atBreak, getCarried (false));
                        }
                        return true;
                    case NodeKind::If:
                        return checkIf (node);
                    case NodeKind::Switch:
                        return checkSwitch (node);
                    case NodeKind::For:
                        checkFor (node);
                        return false;
                    case NodeKind::Count:
                        checkCount (node);
                        return false;
                    case NodeKind::While:
                        checkWhile (node);
                        return false;
                    case NodeKind::HandOver:
                        checkHandOver (node);
                        return false;
                    case NodeKind::Transaction:
                        checkTransaction (node);
                        return false;
                    case NodeKind::Tasks:
                        return checkTasks (node);
                    case NodeKind::Wait:
                        return checkWait (node);
                    case NodeKind::Lock:
                        return checkLock (node);
                    case NodeKind::When:
                        m_inInvariant = true;
                        attempt ([&] { expect (node->firstChild, m_bool); });
                        m_inInvariant = false;
                        return false;
                    case NodeKind::Try:
                        return checkTry (node);
                    case NodeKind::Block:
                        return checkInnerBlock (node);
                    case NodeKind::Assembly:
                        unsupported (node, "'@asm'");
                    default:
                        fail (node, "wrong-syntax", "this is not a statement");
                }
            }

            ////////////////////////////////////////////////////////////////////
            // Releasing
            ////////////////////////////////////////////////////////////////////

            std::vector<int> m_blocks{0}; // those around a statement, by their numbers
            int m_blockCount = 0;
            std::map<const Symbol*, int> m_ownerBlocks; // where each owner is declared
            std::set<const Symbol*> m_gone;             // the owners that have handed over
            const Node* m_keeper = nullptr; // the new object that can get what others own
            bool m_isReleasing = false;     // in a call of 'release' that nobody wrote

            /** Whether an object has to be released, and so has one owner. */
            static bool
            isReleasable (const Type* type)
            {
                return type != nullptr && type->is (TypeKind::Class) &&
                       hasSystemInterface (type->symbol, "Releasable");
            }

            /** Whether a new object of a type, such as a result, only has arrays of its own. */
            static bool
            hasOwnArrays (const Type* type)
            {
                return canBeOpen (type) || isReleasable (type) || holdsContext (type);
            }

            /** A 'try' that releases something at its end, which goes around some statements. */
            Node*
            makeReleasing (const Node* place, Node* body, std::initializer_list<Node*> calls)
            {
                return makeReleasing (place, body, std::vector<Node*> (calls));
            }

            Node*
            makeReleasing (const Node* place, Node* body, const std::vector<Node*>& calls)
            {
                Node* cleanup = makeNode (place, NodeKind::Block, "{");
                for (Node* call : calls)
                {
                    addChild (cleanup, call);
                }
                Node* result =
                    makeNode (place, NodeKind::Try, "try",
                              {body, makeNode (place, NodeKind::Finally, "finally", {cleanup})});
                result->isAdded = true;
                return result;
            }

            /** The statement 'object.release ()'. */
            Node*
            makeRelease (const Node* place, Node* object)
            {
                Node* call = makeNode (place, NodeKind::Call, "(",
                                       {makeNode (place, NodeKind::Member, "release", {object})});
                Node* statement = makeNode (place, NodeKind::CallStatement, "(", {call});
                statement->isAdded = true;
                return statement;
            }

            void
            checkReleasing (const std::vector<Node*>& calls)
            {
                Carried carried = m_carried; // of the block that this comes after
                m_isReleasing = true;
                for (Node* call : calls)
                {
                    attempt ([&] { checkStatement (call); });
                }
                m_isReleasing = false;
                m_carried = std::move (carried);
            }

            /** Releases the object of a new variable after the rest of its block. */
            bool
            checkRest (Node* block, Node* variable)
            {
                Symbol* symbol = variable->symbol;
                Node* rest = makeNode (variable, NodeKind::Block, "{");
                rest->firstChild = variable->next;
                rest->lastChild = variable->next == nullptr ? nullptr : block->lastChild;
                variable->next = nullptr;
                block->lastChild = variable;
                Node* object = makeNode (variable, NodeKind::Name, variable->lexeme.text);
                object->symbol = symbol;
                object->type = symbol->type;
                Node* release = isLater (symbol) ? makeReleaseIfOwned (variable, symbol)
                                                 : makeRelease (variable, object);
                std::vector<Node*> calls{release};
                if (m_group != nullptr && m_group->block == m_blocks.back ())
                {
                    // a task can still use it
                    Node* join = makeNode (variable, NodeKind::Join, "");
                    join->isAdded = true;
                    calls.insert (calls.begin (), join);
                }
                Node* releasing = makeReleasing (variable, rest, calls);
                releasing->symbol = symbol;
                addChild (block, releasing);

                std::size_t returned = m_returned.size ();
                bool ends = checkStatements (rest, rest->firstChild);
                checkReleasing ({release});
                for (std::size_t i = returned; i < m_returned.size (); ++i)
                {
                    const auto& [value, other] = m_returned[i];
                    if (other == symbol && !isReleasable (value->type))
                    {
                        report (value, "missing-copy",
                                "'" + symbol->name +
                                    "' is released after this is returned, which can change "
                                    "it; use 'copy'");
                    }
                }
                return ends;
            }

            /** Lets the 'release' of a class also release its fields, in the reverse order. */
            std::vector<Node*>
            releaseFields (const Symbol* function, Node* body)
            {
                std::vector<Node*> calls;
                if (function->node->lexeme.text != "release" || function->node->isStatic ||
                    function->enclosing != nullptr || !function->parameters[0]->isMutable ||
                    !isReleasable (function->owner->type))
                {
                    return calls;
                }
                const std::vector<Symbol*>& fields = function->owner->fields;
                for (auto field = fields.rbegin (); field != fields.rend (); ++field)
                {
                    if ((*field)->isReference || !isReleasable ((*field)->type))
                    {
                        continue;
                    }
                    Node* object = makeNode (function->node, NodeKind::Name, "this");
                    calls.push_back (makeRelease (
                        function->node, makeNode (function->node, NodeKind::Member,
                                                  m_program.keepName ((*field)->name), {object})));
                }
                if (!calls.empty ())
                {
                    Node* rest = makeNode (function->node, NodeKind::Block, "{");
                    rest->firstChild = body->firstChild;
                    rest->lastChild = body->lastChild;
                    body->firstChild = nullptr;
                    body->lastChild = nullptr;
                    // each has its own 'try', since releasing the one before can end with an error
                    for (std::size_t i = 0; i + 1 < calls.size (); ++i)
                    {
                        Node* around = makeNode (function->node, NodeKind::Block, "{");
                        addChild (around, makeReleasing (function->node, rest, {calls[i]}));
                        rest = around;
                    }
                    addChild (body, makeReleasing (function->node, rest, {calls.back ()}));
                    m_changed.insert (function->parameters[0]);
                }
                return calls;
            }

            /**
             * Checks that a singleton is not used as an object of a type that can be copied, since
             * nobody sees there what is copied. What is released can never be copied.
             */
            void
            checkNamesOfSingleton (const Symbol* symbol)
            {
                if (!symbol->isSingleton)
                {
                    return;
                }
                if (symbol->base != nullptr && !isReleasable (symbol->base->type))
                {
                    fail (symbol->node, "cannot-copy",
                          "'" + symbol->name +
                              "' is a singleton, and could be copied "
                              "as a '" +
                              symbol->base->name +
                              "', so it cannot inherit from it; use a field of this "
                              "type");
                }
                for (const Symbol* interface : symbol->open)
                {
                    if (!isReleasable (interface->type))
                    {
                        fail (symbol->node, "cannot-copy",
                              "'" + symbol->name + "' is a singleton, and could be copied as a '" +
                                  interface->name + "', so write '@implements (" + interface->name +
                                  ")', or use a field of this type");
                    }
                }
            }

            /** Checks that no object of a class can lose its 'release'. */
            void
            checkReleasable (Symbol* symbol)
            {
                bool isOne = isReleasable (symbol->type);
                bool hasFields = false;
                const Node* field = nullptr; // the first own one that has to be released
                for (const Symbol* other : symbol->fields)
                {
                    if (other->isReference || !isReleasable (other->type))
                    {
                        continue;
                    }
                    hasFields = true;
                    bool isOwn =
                        symbol->base == nullptr || symbol->base->findField (other->name) == nullptr;
                    field = field == nullptr && isOwn ? other->node : field;
                }
                if (hasFields && !isOne)
                {
                    fail (field == nullptr ? symbol->node : field, "wrong-release",
                          "this has to be released, so '" + symbol->name +
                              "' needs the interface 'Releasable', and nothing more");
                }
                if (!isOne)
                {
                    return;
                }
                if (symbol->isException)
                {
                    fail (symbol->node, "wrong-release",
                          "nobody owns an exception, so it cannot be 'Releasable'");
                }
                std::vector<const Symbol*> others (symbol->open.begin (), symbol->open.end ());
                if (symbol->base != nullptr)
                {
                    others.push_back (symbol->base);
                }
                for (const Symbol* other : others)
                {
                    if (!isReleasable (other->type))
                    {
                        fail (symbol->node, "wrong-release",
                              "'" + symbol->name + "' is 'Releasable' and '" + other->name +
                                  "' is not, so nobody would release it under that "
                                  "name; '" +
                                  other->name + "' needs the interface too");
                    }
                }
                Symbol* release = findInherited (symbol, "release");
                symbol->release = release;
                if (release == nullptr || symbol->isInterface)
                {
                    return; // the first one is reported
                }
                auto asked = symbol->members.find (std::string (IS_RELEASED_NAME));
                if (asked != symbol->members.end () && !asked->second->node->isAdded &&
                    release->owner != symbol && release->node->isAdded)
                {
                    fail (asked->second->node, "wrong-release",
                          "only you know what else has to be released here, so '" + symbol->name +
                              "' needs a 'release' of its own too");
                }
                if (field != nullptr && release->owner != symbol)
                {
                    fail (field, "wrong-release",
                          "this has to be released, so '" + symbol->name +
                              "' needs a 'release' of its own");
                }
                if (hasFields && release->owner == symbol && !release->parameters.empty () &&
                    !release->parameters[0]->isMutable)
                {
                    fail (release->node, "unneeded-const",
                          "this also releases the fields, so leave out 'const' after "
                          "the ')'");
                }
            }

            /** Whether a value is a singleton that never changes, so it can have other names. */
            static bool
            isConstSingleton (const Node* value)
            {
                return value->kind == NodeKind::Name && value->symbol->maker != nullptr &&
                       !value->symbol->isMutable;
            }

            /** Checks that a variable or a caller becomes the only owner of an object. */
            void
            requireOwner (const Node* value)
            {
                value = valueOf (value);
                if (value->kind != NodeKind::Call || isReferenceCall (value) ||
                    value->symbol->kind == SymbolKind::Builtin)
                {
                    fail (value, "wrong-release",
                          "this is released by somebody else, and has one owner, so nobody "
                          "else can keep it; a function can get it as an argument");
                }
            }

            /** Checks that somebody releases an object that is only used here. */
            void
            requireName (const Node* value)
            {
                if (getRoot (value) == nullptr)
                {
                    fail (value, "wrong-release",
                          "nobody releases this object; give it a name first");
                }
            }

            /** An argument for a field, which takes over the object. */
            void
            takeOver (const Node* value, const Node* call)
            {
                if (value->kind == NodeKind::Member && value->isMovedOut)
                {
                    return; // the whole part of the base class is handed over
                }
                if (getRoot (value) == nullptr)
                {
                    fail (value, "wrong-release",
                          "give this a name first, so that it is released if something fails");
                }
                if (value->kind != NodeKind::Name || !value->symbol->isOwner)
                {
                    requireOwner (value);
                }
                if (call != m_keeper)
                {
                    fail (value, "handed-over",
                          "an object is only handed over to a new object that gets a name "
                          "or is returned");
                }
                if (m_ownerBlocks.at (value->symbol) != m_blocks.back () && !m_isReturning)
                {
                    fail (value, "handed-over",
                          "'" + value->symbol->name +
                              "' can only be handed over in the block that it is declared "
                              "in");
                }
                m_gone.insert (value->symbol);
            }

            /** The same for a context, or an object with one, which can also be new. */
            void
            giveContext (const Node* value, const Node* call)
            {
                requireNewOrName (value);
                if (value->kind != NodeKind::Name)
                {
                    return;
                }
                if (call != m_keeper)
                {
                    fail (value, "handed-over",
                          "an object is only handed over to a new object that gets a name "
                          "or is returned");
                }
                if (m_isReturning)
                {
                    requireInside (value, value->symbol);
                    m_gone.insert (value->symbol);
                    return;
                }
                leaveName (value);
            }

            bool m_isReturning = false;

            /** What a new variable gets, or a caller, where a new object can take over others. */
            void
            expectKept (Node* value, const Type* type, bool isReturning)
            {
                Node* keeper = valueOf (value);
                const Node* before = std::exchange (m_keeper, keeper);
                bool wasReturning = std::exchange (m_isReturning, isReturning);
                auto reset = [&]
                {
                    m_keeper = before;
                    m_isReturning = wasReturning;
                };
                try
                {
                    expect (value, type);
                }
                catch (const Mistake&)
                {
                    reset ();
                    throw;
                }
                reset ();
            }

            /** The names of loops for elements that they change, and what has the elements. */
            std::map<const Node*, Node*> m_steps;

            /** An element itself, and not a value of its own. */
            void
            checkElement (Node* node, Node* owner)
            {
                const Type* type = resolveType (node->firstChild);
                m_step = node->lastChild;
                expect (node->lastChild, type);
                m_step = nullptr;
                Symbol* element = addVariable (node, type, true, m_context);
                element->isElement = true;
                element->source = owner;
                m_locals.push_back (element);
            }

            const Node* m_step = nullptr; // the only call of 'next' that can change its result

            /** The variables with exceptions that are new, so that their exact class is known. */
            std::set<const Symbol*> m_newExceptions;

            /** What each 'catch' around this place has caught, or nothing if it has no name. */
            std::vector<const Symbol*> m_caught;

            static bool
            isNewObject (const Node* node)
            {
                return node->kind == NodeKind::Call && node->symbol != nullptr &&
                       node->symbol->kind == SymbolKind::Class;
            }

            void
            requireNewException (const Node* node, const Type* type, const Node* value)
            {
                if (!isNewObject (value) || value->type != type)
                {
                    fail (value, "wrong-exception",
                          "an exception has only one name, so this has to be a new '" + type->name +
                              "'");
                }
                if (!node->isConst)
                {
                    fail (node, "missing-const",
                          "nobody can change an exception, so write 'const'");
                }
            }

            /** Only for a new object, or the one that is caught here, everybody knows what it is.
             */
            void
            checkThrow (Node* node)
            {
                Node* value = node->firstChild;
                const Type* type = infer (value, nullptr);
                if (!isExceptionType (type))
                {
                    fail (node, "wrong-exception",
                          "'" + type->name +
                              "' is not an exception, since it does not inherit from "
                              "'Exception'");
                }
                if (isNewObject (value) ||
                    (value->kind == NodeKind::Name && m_newExceptions.count (value->symbol) != 0))
                {
                    return;
                }
                if (value->kind == NodeKind::Name && !m_caught.empty () &&
                    m_caught.back () == value->symbol)
                {
                    if (m_parallel.scope != 0 && !isDeclaredSince (m_parallel.scope, value->symbol))
                    {
                        // another thread has caught it
                        fail (value, "parallel-loop",
                              "a round of a '@parallel' loop cannot throw what a 'catch' "
                              "around the loop has caught; throw a new exception");
                    }
                    node->isRethrown = true;
                    return;
                }
                fail (value, "wrong-exception",
                      "only a new exception can be thrown, or the one that the innermost "
                      "'catch' around this has caught");
            }

            void
            checkLet (Node* node)
            {
                auto step = m_steps.find (node);
                if (step != m_steps.end ())
                {
                    checkElement (node, step->second);
                    return;
                }
                Node* child = node->firstChild->next;
                if (child->kind == NodeKind::Locked)
                {
                    checkLocked (node);
                    return;
                }
                if (child->kind == NodeKind::Start || isTaskName (node->firstChild))
                {
                    checkTask (node);
                    return;
                }
                bool isMutable = !node->isConst;
                const Type* type = nullptr;
                bool isOwner = false;
                if (child->kind == NodeKind::Unset)
                {
                    checkLater (node);
                    return;
                }
                try
                {
                    type = resolveType (node->firstChild);
                    expectKept (child, type, false);
                    if (isExceptionType (type))
                    {
                        requireNewException (node, type, child);
                    }
                    else if (holdsContext (type))
                    {
                        if (isMutable || !isConstSingleton (child))
                        {
                            requireNewContext (child);
                        }
                    }
                    else
                    {
                        requireNoException (child, type); // an error
                    }
                    isOwner = isReleasable (type) && (isMutable || !isConstSingleton (child));
                    if (isOwner)
                    {
                        requireOwner (child);
                    }
                    if (!isContextType (type) &&
                        (isMutable || !isReferencePlace (child) || child->type != type))
                    {
                        requireCopy (child, isMutable);
                        if (isMutable && holdsSlices (type) && !isFresh (child))
                        {
                            fail (child, "missing-copy",
                                  "a variable that can change needs elements of its own; "
                                  "use 'copy'");
                        }
                        requireNoAlias (child, type);
                    }
                    if (child->type != type)
                    {
                        requireNoSlice (child); // the name is a value of its own
                    }
                }
                catch (const Mistake&)
                {
                    // the name exists all the same, so that its uses are not mistakes too
                    addVariable (node, nullptr, isMutable, 0);
                    throw;
                }
                m_locals.push_back (addVariable (node, type, isMutable, regionOf (child)));
                if (canHaveLinks (m_locals.back ()))
                {
                    countLinks (child);
                }
                if (!isMutable)
                {
                    m_values[m_locals.back ()] = child;
                }
                m_first[m_locals.back ()] = child;
                const bool isOnlyName = !isMutable && !isPlain (type) && child->type == type &&
                                        getRoot (child) != nullptr;
                // an iterator refers to a part of the context, and keeps none
                if (holdsPointers (type) && !isContextType (type) && !isOnlyName &&
                    !holdsReferences (type) && m_loopNames.count (node) == 0)
                {
                    m_named.push_back (Named{child, m_locals.back ()});
                }
                if (isExceptionType (type))
                {
                    m_newExceptions.insert (m_locals.back ());
                }
                if (!isMutable && !isPlain (type) && child->type == type &&
                    getRoot (child) != nullptr)
                {
                    m_locals.back ()->source = child;
                }
                if (findShared (child, true) != nullptr)
                {
                    m_sharing.insert (m_locals.back ());
                }
                if (isOwner)
                {
                    m_locals.back ()->isOwner = true;
                    m_ownerBlocks[m_locals.back ()] = m_blocks.back ();
                }
            }

            /**
             * Whether a value is a part of somebody else's object: what a function hands out for
             * reading, or what a field with '&' refers to.
             */
            static bool
            isReferencePlace (const Node* node)
            {
                if (isHandedOut (node))
                {
                    return false;
                }
                while (node->kind == NodeKind::Member || node->kind == NodeKind::Index)
                {
                    if (node->kind == NodeKind::Member && getField (node) != nullptr &&
                        getField (node)->isReference)
                    {
                        return true;
                    }
                    node = node->firstChild;
                }
                if (node->kind == NodeKind::Name && node->symbol->source != nullptr)
                {
                    return isReferencePlace (node->symbol->source);
                }
                return isReferenceCall (node);
            }

            void
            checkAssign (Node* node)
            {
                Node* target = node->firstChild;
                Node* value = target->next;
                const Type* type = infer (target, nullptr);
                if (target->kind == NodeKind::Call && !isReferenceCall (target))
                {
                    fail (target, "unused-result",
                          "this is a new value, so nobody would see that it changes");
                }
                const Symbol* root = requireMutable (target);
                if (isReleasable (type))
                {
                    fail (target, "wrong-release",
                          "nobody would release the object that is here now, so it cannot "
                          "be replaced");
                }
                if (target->kind == NodeKind::Member && getField (target) != nullptr &&
                    getField (target)->isReference && !isPlain (type))
                {
                    fail (target, "cannot-change",
                          "what '" + getField (target)->name +
                              "' refers to cannot be "
                              "replaced; change its fields");
                }
                if (holdsReferences (type))
                {
                    fail (target, "cannot-change",
                          "'" + type->name +
                              "' refers to other objects, so it is only "
                              "made new and never replaced");
                }
                if (target->kind == NodeKind::Name && root->name == "this")
                {
                    fail (target, "cannot-change",
                          "an object cannot be replaced from inside; change its fields");
                }
                bool isOther =
                    target->kind == NodeKind::Name &&
                    (root->isParameter || root->isElement || root->node->kind == NodeKind::For);
                if (isOpen (type) && (isOther || isReferenceCall (target)))
                {
                    fail (target, "cannot-change",
                          type->symbol->isInterface
                              ? "this can be an object of any class with the interface '" +
                                    type->name + "', so it cannot be replaced"
                              : "this can be an object of a class that inherits from '" +
                                    type->name + "', so it cannot be replaced; change its fields");
                }
                if (node->lexeme.text != "=")
                {
                    if (!type->is (TypeKind::Int) && !type->is (TypeKind::Float))
                    {
                        fail (node, "wrong-type",
                              "'" + std::string (node->lexeme.text) +
                                  "' needs a number, and this is " + type->name);
                    }
                    std::string_view op = getOperator (node);
                    if (type->is (TypeKind::Float) && (op == "%" || isBitOperator (op)))
                    {
                        fail (node, "wrong-type",
                              "'" + std::string (node->lexeme.text) + "' needs an integer");
                    }
                    if (isShift (op))
                    {
                        requireShiftCount (value);
                    }
                    else
                    {
                        expect (value, type);
                    }
                    requireUnused (target, value);
                    return;
                }
                m_target = getOwner (target);
                m_hasTarget = true;
                m_targetArray = findHome (target);
                requireKnownHome (target, m_targetArray, type);
                if (m_targetArray == nullptr && target->kind == NodeKind::Index)
                {
                    m_targetArray = findOther (target->firstChild);
                }
                try
                {
                    if (holdsContext (type))
                    {
                        replaceContext (target, value);
                    }
                    else
                    {
                        expect (value, type);
                    }
                }
                catch (const Mistake&)
                {
                    m_hasTarget = false;
                    throw;
                }
                m_hasTarget = false;
                if (isContextType (type))
                {
                    return;
                }
                if (canHaveLinks (m_target))
                {
                    countLinks (value);
                }
                addDestination (value, Destination{m_target, nullptr, nullptr, m_targetArray});
                requireUnused (target, value);
                requireCopy (value, true);
                if (!holdsPointers (type))
                {
                    return;
                }
                requireLiteralInException (target, value);
                if (holdsSlices (type) && root->isMutable && !isFresh (value) &&
                    !holdsContext (type))
                {
                    fail (value, "missing-copy",
                          "a variable that can change needs elements of its own; use 'copy'");
                }
                requireOutlives (value, target, type);
            }

            /** A copy of links for a place outside has an array of its own, and the same links. */
            void
            countLinks (Node* value)
            {
                value = valueOf (value);
                if (value->kind == NodeKind::Conditional || value->kind == NodeKind::Array)
                {
                    Node* part = value->firstChild;
                    part = value->kind == NodeKind::Array ? part : part->next; // the condition
                    for (; part != nullptr; part = part->next)
                    {
                        countLinks (part);
                    }
                }
                else if (value->kind == NodeKind::Call &&
                         value->symbol->kind == SymbolKind::Builtin &&
                         value->symbol->name == "array")
                {
                    countLinks (value->lastChild); // what each element is a copy of
                }
                else if (value->kind == NodeKind::Call &&
                         value->symbol->kind == SymbolKind::Builtin &&
                         value->symbol->name == "copy" && value->array == nullptr &&
                         getHomeAt (value, value->context) == nullptr)
                {
                    value->isCounting = true;
                }
            }

            /** Nothing is copied, and the old memory goes away as a whole. */
            void
            replaceContext (const Node* target, Node* value)
            {
                requireNoBlock (target);
                expectKept (value, target->type, false);
                if (value->kind != NodeKind::Name)
                {
                    requireNewContext (value);
                    return;
                }
                if (value->symbol == target->symbol)
                {
                    fail (value, "wrong-syntax", "this is '" + value->symbol->name + "' already");
                }
                handContextOver (value);
                leaveName (value);
            }

            /** From now on, nobody can use the name of something that was handed over. */
            void
            leaveName (const Node* value)
            {
                if (m_blockOf.at (value->symbol) != m_blocks.back ())
                {
                    fail (value, "handed-over",
                          "'" + value->symbol->name +
                              "' can only be handed over in the block that it is declared "
                              "in");
                }
                m_gone.insert (value->symbol);
            }

            void
            requireNewOrName (const Node* value)
            {
                if (value->kind != NodeKind::Name)
                {
                    requireNewContext (value);
                    return;
                }
                handContextOver (value);
            }

            /** A Context<T> that nobody has yet: a new one, or the result of a function. */
            void
            requireNewContext (const Node* value)
            {
                value = valueOf (value);
                if (value->kind == NodeKind::Get || isSharedCall (value))
                {
                    return; // a task has made it
                }
                if (value->kind != NodeKind::Call || isReferenceCall (value) ||
                    value->symbol->kind == SymbolKind::Builtin)
                {
                    failSecondName (value, value->type);
                }
            }

            [[noreturn]] void
            failSecondName (const Node* value, const Type* type)
            {
                const std::string what =
                    isContextType (type) || !holdsContext (type) ? "a 'Context'"
                    : isForTasks (type) ? "'" + type->name + "' is for several tasks, so it"
                                        : "'" + type->name + "' has a 'Context', so it";
                fail (value, "cannot-copy",
                      what + " has one name and is not copied; a function can get it as an "
                             "argument, and 'return' and '=' can hand it over");
            }

            /** The variable of a Context<T> gives it away. */
            void
            handContextOver (const Node* name)
            {
                if (isSingletonType (name->symbol->type))
                {
                    fail (name, "handed-over",
                          "'" + name->symbol->name +
                              "' is a singleton, so it cannot be handed over");
                }
                if (name->symbol->isParameter || name->symbol->isElement)
                {
                    fail (name, "handed-over",
                          "'" + name->symbol->name +
                              "' belongs to the caller, so it cannot be handed over");
                }
                requireNoBlock (name);
            }

            /** While a block takes memory in a context, that one has to stay. */
            void
            requireNoBlock (const Node* name)
            {
                for (const NamedBlock* block = m_namedBlock; block != nullptr; block = block->outer)
                {
                    if (arePartsOfEachOther (block->place, name))
                    {
                        fail (name, "still-used",
                              "this block uses '" + describePlace (block->place) +
                                  "', so nobody can replace it or hand it over in it");
                    }
                }
            }

            static const Node*
            getOuterPlace (const Node* place)
            {
                return isReferenceCall (place) ? place->firstChild->next : place->firstChild;
            }

            static const Symbol*
            getField (const Node* member)
            {
                const Type* type = member->firstChild->type;
                return type->is (TypeKind::Class) ? type->symbol->findField (member->lexeme.text)
                                                  : nullptr;
            }

            /** Checks that a statement leaves an object alone of which a part is handed out. */
            void
            requireUnused (const Node* place, const Node* other)
            {
                if (isHandedOut (place) && uses (other, getRoot (place)->symbol) &&
                    !isUsedApart (place, other))
                {
                    fail (other, "still-used",
                          "a part of '" + getRoot (place)->symbol->name +
                              "' is changed in this statement, so nothing else in it can "
                              "use '" +
                              getRoot (place)->symbol->name + "'");
                }
            }

            /** The variable whose memory a place is in, or nothing if somebody else owns it. */
            const Symbol*
            getOwner (const Node* place) const
            {
                while (true)
                {
                    const Node* root = getRoot (place);
                    for (const Node* node = place; node != root;
                         node = isReferenceCall (node) ? node->firstChild->next : node->firstChild)
                    {
                        // the function can hand out what a field with '&' refers to
                        bool isOther = isReferenceCall (node) &&
                                       holdsReferences (node->firstChild->next->type);
                        if (isOther || (node->kind == NodeKind::Member &&
                                        getField (node) != nullptr && getField (node)->isReference))
                        {
                            return nullptr;
                        }
                    }
                    if (root->symbol->source == nullptr)
                    {
                        return root->symbol;
                    }
                    place = root->symbol->source;
                }
            }

            /** Whether a place is inside an exception, also if a loop has another name for it. */
            static bool
            isInException (const Node* place)
            {
                while (true)
                {
                    if (place->kind == NodeKind::Name)
                    {
                        place = place->symbol->source;
                        if (place == nullptr)
                        {
                            return false;
                        }
                        const Type* type = place->type;
                        if (type->is (TypeKind::Class) && type->symbol->isException)
                        {
                            return true;
                        }
                        continue;
                    }
                    if (place->kind == NodeKind::Member || place->kind == NodeKind::Index)
                    {
                        place = place->firstChild;
                    }
                    else if (isReferenceCall (place))
                    {
                        place = place->firstChild->next;
                    }
                    else
                    {
                        return false;
                    }
                    const Type* type = place->type;
                    type = type->is (TypeKind::Optional) ? type->element : type;
                    if (type->is (TypeKind::Class) && type->symbol->isException)
                    {
                        return true;
                    }
                }
            }

            /** Checks that a part of an exception only gets text that is never released. */
            void
            requireLiteralInException (const Node* target, const Node* value)
            {
                if (isInException (target) && regionOf (value) != STATIC_REGION)
                {
                    fail (value, "lives-longer",
                          "an exception outlives the memory of its function, so its text has "
                          "to be a literal");
                }
            }

            /**
             * Checks that an object gets a second place only with 'copy', if one of the two can
             * change. Then the copy and its cost can be seen.
             */
            void
            requireCopy (const Node* node, bool targetChanges)
            {
                const Node* object = findShared (node, targetChanges);
                if (object != nullptr)
                {
                    const Type* type = object->type;
                    type = type->is (TypeKind::Optional) ? type->element : type;
                    if (isSingletonType (type))
                    {
                        fail (object, "cannot-copy",
                              "'" + type->name +
                                  "' is a singleton that can change, so it has no other "
                                  "name; use '" +
                                  type->name + ".getInstance ()' where you need it");
                    }
                    fail (object, "missing-copy",
                          std::string ("this copies an ") + (isFixed (type) ? "array" : "object") +
                              ", so write 'copy (...)'");
                }
            }

            /** Whether a new object only refers to an argument, for a field with '&'. */
            static bool
            isReferenceArgument (const Node* call, std::size_t position)
            {
                return call->kind == NodeKind::Call && call->symbol->kind == SymbolKind::Class &&
                       call->symbol->fields[position]->isReference;
            }

            /** Finds the object that a value would share with a variable, or nothing. */
            const Node*
            findShared (const Node* node, bool targetChanges) const
            {
                node = valueOf (node);
                if (const Node* value = findMoved (node))
                {
                    return findShared (value, targetChanges);
                }
                if (node->isMovedOut)
                {
                    return nullptr;
                }
                if (node->kind == NodeKind::Name &&
                    (node->symbol->isOwner || holdsContext (node->symbol->type)))
                {
                    return nullptr; // it is handed over
                }
                const Node* child = nullptr;
                if (node->kind == NodeKind::Array)
                {
                    child = node->firstChild;
                }
                if (node->kind == NodeKind::Call && node->symbol->kind == SymbolKind::Class)
                {
                    child = node->firstChild->next;
                }
                if (node->kind == NodeKind::Call && node->symbol->name == "array" &&
                    node->symbol->kind == SymbolKind::Builtin)
                {
                    child = node->lastChild; // what each element is a copy of
                }
                std::size_t position = 0;
                for (; child != nullptr; child = child->next)
                {
                    const Node* found = isReferenceArgument (node, position++)
                                            ? nullptr
                                            : findShared (child, targetChanges);
                    if (found != nullptr)
                    {
                        return found;
                    }
                }
                const Type* type = node->type;
                if (type->is (TypeKind::Optional))
                {
                    type = type->element;
                }
                if (isReferenceCall (node))
                {
                    return isInPlace (type) ? node : nullptr;
                }
                bool isPlace = node->kind == NodeKind::Name || node->kind == NodeKind::Member ||
                               node->kind == NodeKind::Index;
                if (!isPlace || !isInPlace (type))
                {
                    return nullptr;
                }
                const Node* root = node;
                while (root->kind == NodeKind::Member || root->kind == NodeKind::Index)
                {
                    root = root->firstChild;
                }
                if (root->kind == NodeKind::Name)
                {
                    //                    // the object that it is a part of can change once nobody
                    //                    uses this name
                    bool isPart = isReferencePlace (node);
                    return targetChanges || root->symbol->isMutable || root->symbol->isOwner ||
                                   isPart
                               ? node
                               : nullptr;
                }
                // a part of a new object has no other name, but the array that a function returns
                // can be that of an argument
                bool isNew = root->kind == NodeKind::Array ||
                             (root->kind == NodeKind::Call && isInPlace (root->type) &&
                              !isReferenceCall (root));
                return isNew ? findShared (root, targetChanges) : node;
            }

            /**
             * Checks that the memory of a value is not released before the place where it goes.
             *
             * @param   kept
             *          the type of what goes there: the value, or each of its elements
             */
            void
            requireOutlives (const Node* value, const Node* place, const Type* kept)
            {
                const int region = regionOf (value);
                const Symbol* owner = getOwner (place);
                const std::string name = getRoot (place)->symbol->name;
                if (const Node* home = findHome (place))
                {
                    if (region != STATIC_REGION)
                    {
                        m_stored.push_back (Stored{value, symbolOf (home), name, home});
                    }
                    return;
                }
                const std::string message = describeLost (region, owner, name);
                const bool isOpen =
                    region == INSIDE_REGION && (m_namedBlock != nullptr || canHaveLinks (owner));
                if (!message.empty () && !isOpen && !canLiveLonger (value))
                {
                    fail (value, "lives-longer",
                          message == INSIDE ? describeInside (value) : message);
                }
                if (owner != nullptr && owner->isParameter && owner->maker == nullptr &&
                    region != STATIC_REGION && holdsSlices (kept) && !isFresh (value))
                {
                    fail (value, "missing-copy",
                          "'" + owner->name +
                              "' belongs to the caller, and others can "
                              "still change this array; use 'copy'");
                }
                if (region != STATIC_REGION)
                {
                    m_stored.push_back (Stored{value, owner, name});
                }
            }

            /** What is wrong if a value of a region goes to a place, or nothing. */
            static std::string
            describeLost (int region, const Symbol* owner, const std::string& name)
            {
                if (region == STATIC_REGION)
                {
                    return "";
                }
                if (region == INSIDE_REGION)
                {
                    return INSIDE;
                }
                if (owner == nullptr)
                {
                    return "this value can be released before '" + name +
                           "', which belongs to somebody else";
                }
                if (owner->maker != nullptr)
                {
                    return "this value can be released before the singleton '" + owner->name +
                           "'; use 'copy' to keep it";
                }
                if (region > owner->depth)
                {
                    return "this value is released at the end of its context, before '" +
                           owner->name + "'; use 'copy' to keep it";
                }
                return "";
            }

            static constexpr const char* INSIDE =
                "this belongs to a 'Context', which can go away sooner; use 'copy' to keep it";

            static std::string
            describeWrongLink (const Symbol* home, const std::string& place)
            {
                return "this is a link of '" + home->name +
                       "' and only leads to objects there, so it cannot be in " + place;
            }

            static std::string
            describeInside (const Node* value)
            {
                return holdsLinks (value->type)
                           ? "a link stays in its context, and this place can be there for longer; "
                             "outside of '@context (...)', only variables for links or arrays of "
                             "them can have one, if they are declared after the context"
                           : INSIDE;
            }

            /** Whether it is a link, or null. */
            static bool
            isLink (const Type* type)
            {
                return type->is (TypeKind::Link) ||
                       (type->is (TypeKind::Optional) && type->element->is (TypeKind::Link));
            }

            struct Origin;

            /** What is wrong with a value that goes into a context, or nothing. */
            std::string
            describeForeign (const Origin& origin, const Node* place, const Type* type)
            {
                const Symbol* home = symbolOf (place);
                for (const Symbol* other : origin.sources)
                {
                    if (other != home && isContextType (other->type))
                    {
                        if (isLink (type))
                        {
                            return describeWrongLink (other, "'" + home->name + "'");
                        }
                        return "this belongs to '" + other->name + "', and not to '" + home->name +
                               "'; use 'copy' to put it there";
                    }
                }
                return origin.region == STATIC_REGION ? ""
                                                      : "this does not belong to '" + home->name +
                                                            "'; use 'copy' to put it there";
            }

            std::string
            describeLostResult (const Node* value)
            {
                if (getEffectiveRegion (value) == INSIDE_REGION)
                {
                    return describeInside (value);
                }
                return std::string ("this value is released at the end of its context, "
                                    "before the caller gets it; ") +
                       (isReleasable (value->type) ? "make it outside of the '@context' block"
                                                   : "use 'copy' to keep it");
            }

            /**
             * An array of which this function does not know the context, since somebody else has
             * it. The array itself knows it. An array with a fixed length has none. The C++ looks
             * for the array once more to ask it, so there must be nothing that is called or
             * checked on the way to it.
             */
            const Node*
            findOther (const Node* array) const
            {
                for (const Node* node = array; node->kind != NodeKind::Name;
                     node = node->firstChild)
                {
                    if (node->kind != NodeKind::Member)
                    {
                        return nullptr;
                    }
                }
                const Symbol* owner = getOwner (array);
                bool isOther = owner == nullptr || (owner->isParameter && owner->maker == nullptr);
                return isOther && array->type->is (TypeKind::Slice) && !isFixed (array->type)
                           ? array
                           : nullptr;
            }

            ////////////////////////////////////////////////////////////////////
            // Where the arguments of calls go, which is only clear when all functions are known
            ////////////////////////////////////////////////////////////////////

            /** Where a value goes: to a variable, to the caller, or to the parameter of a call. */
            struct Destination
            {
                const Symbol* target; // what is assigned to, or nothing for the caller
                const Node* call;     // the call that gets it as an argument, or nothing
                const Symbol* parameter;
                /** What gets it as an element and only knows where, or the context with a name. */
                const Node* array = nullptr;
            };

            /** A 'copy' that is an argument, or a part of a new one. */
            struct CopiedArgument
            {
                Node* copy;
                Destination destination;
                int context; // the current one
            };

            /** A value that stays in a place that was there before. */
            struct Stored
            {
                const Node* value;
                const Symbol* owner; // whose memory the place is in, or nothing if nobody knows
                std::string name;    // what to call the place
                const Node* home = nullptr; // the context that it is in, if that has a name
            };

            struct Result
            {
                const Node* value;
                Symbol* function;
            };

            /** The value of each variable that cannot change, or the array that it is part of. */
            std::map<const Symbol*, const Node*> m_values;

            /** What variables have at first, also those that can change. */
            std::map<const Symbol*, const Node*> m_first;

            /** The names for what an iterator hands out, which go before the next one. */
            std::set<const Node*> m_loopNames;
            /** The calls whose result goes somewhere. All others stay in the current context. */
            std::map<const Node*, Destination> m_destinations;
            std::vector<CopiedArgument> m_copied;
            std::vector<const Node*> m_calls; // what can keep or return its arguments
            std::vector<Stored> m_stored;
            std::vector<Result> m_results;

            /** A value that a variable keeps. */
            struct Named
            {
                const Node* value;
                const Symbol* variable;
            };

            std::vector<Named> m_named;
            std::vector<const Node*> m_linkCopies;

            /** Remembers where a value goes, for the calls and the arguments in it. */
            void
            addDestination (Node* value, const Destination& destination)
            {
                value = valueOf (value);
                while (holdsPointers (value->type) &&
                       (value->kind == NodeKind::Member || value->kind == NodeKind::Index))
                {
                    // a part goes there with what it is a part of
                    Node* field = const_cast<Node*> (findGiven (value));
                    value = field != nullptr ? field : value->firstChild;
                }
                if (!holdsPointers (value->type))
                {
                    return; // a number has no memory, so what it comes from stays here
                }
                Node* child = nullptr;
                if (value->kind == NodeKind::Conditional)
                {
                    child = value->firstChild->next;
                }
                else if (value->kind == NodeKind::Array)
                {
                    child = value->firstChild;
                }
                else if (value->kind != NodeKind::Call)
                {
                    return;
                }
                else if (value->symbol->kind == SymbolKind::Function)
                {
                    m_destinations[value] = destination;
                }
                else if (value->symbol->kind == SymbolKind::Class)
                {
                    child = value->firstChild->next;
                }
                else if (value->symbol->name == "array")
                {
                    child = value->lastChild; // what each element is a copy of
                }
                else if (value->symbol->name == "copy" && destination.call != nullptr)
                {
                    // the others know already where they go
                    m_copied.push_back (CopiedArgument{value, destination, value->context});
                }
                for (; child != nullptr; child = child->next)
                {
                    addDestination (child, destination);
                }
            }

            /** Remembers a call until all functions are known. */
            void
            addHandedOver (Node* call)
            {
                const Symbol* function = call->symbol;
                if (function->isSingleton)
                {
                    return;
                }
                bool isNeeded = holdsPointers (function->type);
                Node* child = call->firstChild->next;
                for (Symbol* parameter : function->parameters)
                {
                    if (canGetMemory (parameter) && getRoot (valueOf (child)) != nullptr)
                    {
                        isNeeded = true;
                        // nobody knows what the others do
                        parameter->getsNewMemory = parameter->getsNewMemory || function->isVirtual;
                    }
                    child = child->next;
                }
                if (!isNeeded)
                {
                    return;
                }
                m_calls.push_back (call);
                child = call->firstChild->next;
                for (const Symbol* parameter : function->parameters)
                {
                    addDestination (child, Destination{nullptr, call, parameter});
                    child = child->next;
                }
            }

            static bool
            canGetMemory (const Symbol* parameter)
            {
                return parameter->isMutable && holdsPointers (parameter->type);
            }

            /** What a function does with the memory of its arguments, for each argument. */
            template <class Action>
            static void
            forEachArgument (const Node* call, Action action)
            {
                const Node* child = call->firstChild->next;
                for (Symbol* parameter : call->symbol->parameters)
                {
                    action (valueOf (child), parameter);
                    child = child->next;
                }
            }

            /** Whether a parameter needs an object that lives in the current context. */
            static bool
            needsCurrentContext (const Node* call, const Symbol* parameter)
            {
                // a task has a context of its own, so nothing of it can stay in an argument
                return parameter->getsNewMemory || (call->isStarted && !parameter->kept.empty ());
            }

            /**
             * The context for a value that goes to a place. If it goes to several, it is the one
             * that stays for longest.
             */
            int
            findContext (const Destination& destination) const
            {
                if (destination.call == nullptr)
                {
                    const Symbol* target = destination.target;
                    return target == nullptr          ? 0
                           : target->maker != nullptr ? STATIC_REGION
                                                      : target->depth;
                }
                const Node* call = destination.call;
                int context = call->context;
                if (call->isStarted || call->symbol->isVirtual)
                {
                    return context;
                }
                forEachArgument (call,
                                 [&] (const Node* value, const Symbol* parameter)
                                 {
                                     if (parameter->kept.count (destination.parameter) == 0 ||
                                         getRoot (value) == nullptr)
                                     {
                                         return;
                                     }
                                     if (const Symbol* owner = getOwner (value))
                                     {
                                         context = std::min (
                                             context,
                                             findContext (Destination{owner, nullptr, nullptr}));
                                     }
                                 });
                auto found = m_destinations.find (call);
                if (found != m_destinations.end () &&
                    call->symbol->returned.count (destination.parameter) != 0)
                {
                    context = std::min (context, findContext (found->second));
                }
                return context;
            }

            bool
            isSameHome (const Node* home, const Node* other)
            {
                return other != nullptr && isContextType (other->type) &&
                       symbolOf (other) == symbolOf (home);
            }

            /** The context with a name in which a call keeps an argument, if there is only one. */
            const Node*
            findHomeOfKept (const Node* call, const Symbol* kept, bool& isKept)
            {
                const Node* home = nullptr;
                bool isOne = true;
                forEachArgument (
                    call,
                    [&] (const Node* value, const Symbol* parameter)
                    {
                        if (parameter->kept.count (kept) == 0)
                        {
                            return;
                        }
                        const Node* other = getRoot (value) == nullptr ? nullptr : findHome (value);
                        isOne = isOne && other != nullptr && (!isKept || isSameHome (home, other));
                        home = other;
                        isKept = true;
                    });
                return isOne && home != nullptr && isContextType (home->type) ? home : nullptr;
            }

            /**
             * The array in whose context a value goes, if only the array knows that. The value must
             * not stay anywhere else.
             */
            const Node*
            findArray (Destination destination)
            {
                while (destination.call != nullptr)
                {
                    const Node* call = destination.call;
                    auto found = m_destinations.find (call);
                    if (!knowsResult (call))
                    {
                        return nullptr;
                    }
                    const bool isReturned =
                        call->symbol->returned.count (destination.parameter) != 0;
                    bool isKept = false;
                    const Node* home = findHomeOfKept (call, destination.parameter, isKept);
                    if (isKept)
                    {
                        if (home != nullptr && isReturned && found != m_destinations.end ())
                        {
                            const Node* other = findArray (found->second);
                            return isSameHome (home, other) ? home : nullptr;
                        }
                        return home;
                    }
                    if (found == m_destinations.end () || !isReturned)
                    {
                        return nullptr;
                    }
                    destination = found->second;
                }
                return destination.array;
            }

            /** What the memory of a value belongs to. */
            struct Origin
            {
                int region = STATIC_REGION; // the innermost context
                /** Whether some of it is no argument, so that it is new, or can be. */
                bool isNew = false;
                std::set<const Symbol*> parameters;
                std::set<const Symbol*> sources; // like Symbol::comesFrom
                /** Whether some of its memory is in a context with a name, and not only links. */
                bool isInNamed = false;

                /** Whether some of it is in a context with a name. */
                bool
                isInside () const
                {
                    return std::any_of (sources.begin (), sources.end (), [] (const Symbol* source)
                                        { return isContextType (source->type); });
                }

                /** The same as regionOf: what is in a context with a name can go at any time. */
                int
                getRegion () const
                {
                    return isInside () ? INSIDE_REGION : region;
                }

                /** Something new has a part of this, which can be from somewhere else. */
                void
                addPart (const Origin& other)
                {
                    sources.insert (other.sources.begin (), other.sources.end ());
                    region = std::max (region, other.region);
                    isInNamed = isInNamed || other.isInNamed;
                }

                void
                add (const Origin& other)
                {
                    addPart (other);
                    isNew = isNew || other.isNew;
                    parameters.insert (other.parameters.begin (), other.parameters.end ());
                }
            };

            std::map<const Symbol*, Origin>
                m_variableOrigins; // of variables, as far as it is known now

            /** What regionOf finds, but with what is known about the functions that are called. */
            Origin
            originOf (const Node* node)
            {
                Origin origin = findOrigin (node);
                const Node* value = valueOf (node);
                if (isLink (value->type))
                {
                    origin.isInNamed = false;
                }
                else if (value->kind == NodeKind::Name)
                {
                    // what a variable in '@context (shop)' gets later can be in 'shop'
                    auto found = m_blocksOfVariables.find (value->symbol);
                    origin.isInNamed = origin.isInNamed || (found != m_blocksOfVariables.end () &&
                                                            found->second != nullptr);
                }
                // a link has no memory in the context of a variable or an array that it is in
                if (isLink (valueOf (node)->type) && origin.region != INSIDE_REGION &&
                    !origin.sources.empty () &&
                    std::all_of (origin.sources.begin (), origin.sources.end (),
                                 [] (const Symbol* source)
                                 { return isContextType (source->type); }))
                {
                    origin.region = STATIC_REGION;
                    origin.isNew = false;
                }
                return origin;
            }

            Origin
            findOrigin (const Node* node)
            {
                node = valueOf (node);
                Origin origin;
                if (!holdsPointers (node->type) && !node->type->is (TypeKind::Range))
                {
                    return origin;
                }
                if (isContextType (node->type))
                {
                    return origin; // it is nowhere else, and no function lets a part of it out
                }
                if (const Node* home = findHomeOfValue (node))
                {
                    origin.sources.insert (symbolOf (home));
                    origin.isInNamed = true;
                    return origin;
                }
                if (node->kind == NodeKind::Name && node->symbol->kind != SymbolKind::Constant)
                {
                    return originOfVariable (node->symbol);
                }
                const bool isCall = node->kind == NodeKind::Call;
                if (isLinkCall (node))
                {
                    addContext (node->firstChild->next, origin);
                    return origin;
                }
                if (node->kind == NodeKind::Member || node->kind == NodeKind::Index)
                {
                    const Node* part = findGiven (node);
                    return originOf (part != nullptr ? part : node->firstChild);
                }
                if (isCall && (isReferenceCall (node) || takesOut (node)))
                {
                    return originOf (node->firstChild->next);
                }
                if (isCall && knowsResult (node))
                {
                    forEachArgument (node,
                                     [&] (const Node* value, const Symbol* parameter)
                                     {
                                         if (node->symbol->returned.count (parameter) != 0)
                                         {
                                             origin.add (originOf (value));
                                         }
                                         else if (node->symbol->comesFrom.count (parameter) != 0 &&
                                                  isContextType (parameter->type))
                                         {
                                             addContext (value, origin); // a link of it
                                         }
                                         else if (node->symbol->comesFrom.count (parameter) != 0)
                                         {
                                             origin.addPart (originOf (value));
                                         }
                                         addContextsOfFields (node, value, parameter, origin);
                                     });
                    if (node->symbol->returnsNewMemory)
                    {
                        origin.add (newAt (node, node->context));
                    }
                    return origin;
                }
                const bool isObject = isCall && node->symbol->kind == SymbolKind::Class;
                const bool isArray = isCall && node->symbol->kind == SymbolKind::Builtin &&
                                     node->symbol->name == "array";
                const bool isValue = isFixed (node->type);
                const Node* child = node->kind == NodeKind::Conditional || isObject
                                        ? node->firstChild->next
                                    : node->kind == NodeKind::Array && isValue ? node->firstChild
                                    : isArray && isValue                       ? node->lastChild
                                                                               : nullptr;
                if (child == nullptr || (isObject && isOpen (node->type)))
                {
                    const int region = regionOf (node);
                    if (region != STATIC_REGION)
                    {
                        // whoever replaces a virtual function can also return a part of a singleton
                        const bool isKnown = !isCall || !node->symbol->isVirtual;
                        origin = isKnown ? newAt (node, region) : Origin{region, true, {}, {}};
                    }
                    addSourcesOfParts (node, origin);
                }
                for (; child != nullptr; child = child->next)
                {
                    origin.add (originOf (child));
                }
                return origin;
            }

            /** The result can have links of contexts in fields of an argument. */
            void
            addContextsOfFields (const Node* call, const Node* value, const Symbol* parameter,
                                 Origin& origin)
            {
                for (const Symbol* source : call->symbol->comesFrom)
                {
                    if (source == parameter || !isContextType (source->type) ||
                        getHolder (source) != parameter)
                    {
                        continue;
                    }
                    if (getRoot (value) == nullptr || !isFieldPlace (source->node))
                    {
                        origin.region = INSIDE_REGION; // it goes away, or nobody knows which one
                        continue;
                    }
                    const Node*& place = m_contextsOfCalls[{call, source}];
                    if (place == nullptr)
                    {
                        place = makePlace (source->node, value);
                    }
                    origin.sources.insert (symbolOf (place));
                }
            }

            /** Where each call finds the contexts of which its result can have links. */
            std::map<std::pair<const Node*, const Symbol*>, const Node*> m_contextsOfCalls;

            /** Whether it is a field of a variable, also through several objects. */
            static bool
            isFieldPlace (const Node* place)
            {
                while (place->kind == NodeKind::Member)
                {
                    place = place->firstChild;
                }
                return place->kind == NodeKind::Name;
            }

            /** The same field as a place in a called function, but of the argument. */
            Node*
            makePlace (const Node* field, const Node* object)
            {
                Node* result = makeNode (object, NodeKind::Member, field->lexeme.text);
                const bool isOfObject = field->kind == NodeKind::Name;
                *result = isOfObject ? *object : *field;
                result->next = nullptr;
                if (!isOfObject)
                {
                    Node* outer = makePlace (field->firstChild, object);
                    result->firstChild = outer;
                    result->lastChild = outer;
                }
                return result;
            }

            /** Something is in a context that a call gets as an argument. */
            void
            addContext (const Node* context, Origin& origin)
            {
                context = valueOf (context);
                if (getRoot (context) != nullptr)
                {
                    origin.sources.insert (symbolOf (context));
                }
                else
                {
                    origin.region = INSIDE_REGION; // it goes away with the statement
                }
            }

            /** The context that an expression finds at a depth, if it is one with a name. */
            const Symbol*
            getHomeAt (const Node* node, int depth) const
            {
                auto found = m_blocksOfNodes.find (node);
                const NamedBlock* block = found != m_blocksOfNodes.end () ? found->second : nullptr;
                while (block != nullptr && block->depth != depth)
                {
                    block = block->outer;
                }
                return block != nullptr ? block->home : nullptr;
            }

            /** What an expression makes in the context at a depth. */
            Origin
            newAt (const Node* node, int depth) const
            {
                const Symbol* home = getHomeAt (node, depth);
                return home != nullptr ? Origin{STATIC_REGION, true, {}, {home}, true}
                                       : Origin{depth, true, {}, {}};
            }

            /**
             * The region of a value for a variable. In an '@context (shop)', the variables are gone
             * before 'shop', so they can have parts of it. Others can only have links.
             */
            int
            getRegion (const Origin& origin, const Symbol* owner) const
            {
                auto found = m_blocksOfVariables.find (owner);
                const NamedBlock* inner =
                    found != m_blocksOfVariables.end () ? found->second : nullptr;
                for (const Symbol* source : origin.sources)
                {
                    const NamedBlock* block = inner;
                    while (block != nullptr && block->home != source)
                    {
                        block = block->outer;
                    }
                    if (isContextType (source->type) && block == nullptr &&
                        (origin.isInNamed || !canHaveLinks (owner, source)))
                    {
                        return INSIDE_REGION;
                    }
                }
                return origin.region;
            }

            /** Whether a variable of this function has links, and no memory of their context. */
            static bool
            canHaveLinks (const Symbol* owner)
            {
                return owner != nullptr && !owner->isParameter && !owner->isElement &&
                       owner->maker == nullptr && owner->type != nullptr &&
                       isOnlyLinks (owner->type);
            }

            /**
             * Whether a variable outside of the block for a context can have links of it. Then it
             * has to be declared after the context, so that it is gone first. Until then, the task
             * checker lets nobody replace the context.
             */
            static bool
            canHaveLinks (const Symbol* owner, const Symbol* context)
            {
                return canHaveLinks (owner) && getHolder (context)->order < owner->order;
            }

            /** What is in a new array, or in the result of a call of which nothing is known. */
            void
            addSourcesOfParts (const Node* node, Origin& origin)
            {
                const bool isCall = node->kind == NodeKind::Call;
                const bool isCopy =
                    isCall && node->symbol->kind == SymbolKind::Builtin &&
                    (node->symbol->name == "copy" || node->symbol->name == "concat");
                if (isCopy)
                {
                    if (node->array != nullptr && isContextType (node->array->type))
                    {
                        origin.sources.insert (symbolOf (node->array));
                    }
                    if (node->isCounting)
                    {
                        const Origin links = originOf (node->lastChild);
                        origin.sources.insert (links.sources.begin (), links.sources.end ());
                        if (links.region == INSIDE_REGION)
                        {
                            origin.region = INSIDE_REGION; // nobody knows for how long they stay
                        }
                    }
                    return;
                }
                if (!isCall && node->kind != NodeKind::Array)
                {
                    return;
                }
                const Node* child = isCall ? node->firstChild->next : node->firstChild;
                for (; child != nullptr; child = child->next)
                {
                    origin.addPart (originOf (child));
                    if (holdsContext (valueOf (child)->type) && holdsLinks (node->type))
                    {
                        origin.region = INSIDE_REGION; // a link of it, and nobody knows more
                    }
                }
            }

            Origin
            originOfVariable (const Symbol* variable)
            {
                if (variable->isParameter && variable->maker == nullptr)
                {
                    Origin origin{variable->region, false, {variable}, variable->comesFrom};
                    origin.sources.insert (variable);
                    return origin;
                }
                auto known = m_variableOrigins.find (variable);
                if (known != m_variableOrigins.end ())
                {
                    return known->second;
                }
                Origin origin;
                auto value = m_values.find (variable);
                if (value != m_values.end ())
                {
                    origin = originOf (value->second);
                }
                else
                {
                    if (variable->region != STATIC_REGION)
                    {
                        origin = Origin{variable->region, true, {}, variable->comesFrom};
                    }
                    auto first = m_first.find (variable);
                    if (first != m_first.end ())
                    {
                        origin.addPart (originOf (first->second));
                    }
                    if (variable->source != nullptr)
                    {
                        origin.addPart (originOf (variable->source)); // an element
                    }
                }
                return m_variableOrigins.emplace (variable, origin).first->second;
            }

            /**
             * Whether it is known what the result of a call has of its arguments. If an argument is
             * a new object that the function changes, nothing else says what it has afterwards.
             */
            static bool
            knowsResult (const Node* call)
            {
                const Symbol* function = call->symbol;
                if (function->kind != SymbolKind::Function || function->isVirtual ||
                    function->isSingleton || function->isReference || call->isStarted ||
                    isMessage (function))
                {
                    return false;
                }
                bool isKnown = true;
                forEachArgument (call,
                                 [&] (const Node* value, const Symbol* parameter)
                                 {
                                     isKnown = isKnown && (!canGetMemory (parameter) ||
                                                           getRoot (value) != nullptr);
                                 });
                return isKnown;
            }

            /**
             * A link can be returned if it is in a context that the caller gave, also in a field.
             * 'comesFrom' tells the caller about it.
             */
            static bool
            isLinkOfParameter (const Result& result, const Origin& origin)
            {
                const std::vector<Symbol*>& parameters = result.function->parameters;
                return isLink (result.value->type) && origin.region <= 0 &&
                       std::all_of (origin.sources.begin (), origin.sources.end (),
                                    [&] (const Symbol* source)
                                    {
                                        const Symbol* holder = getHolder (source);
                                        return !isContextType (source->type) ||
                                               ((source == holder || isFieldPlace (source->node)) &&
                                                std::find (parameters.begin (), parameters.end (),
                                                           holder) != parameters.end ());
                                    });
            }

            std::map<const Symbol*, bool> m_longer; // what canLiveLonger says about variables

            /**
             * Whether a value can turn out to live longer than regionOf says, since it is what a
             * function returns of its arguments.
             */
            bool
            canLiveLonger (const Node* node)
            {
                node = valueOf (node);
                if (!holdsPointers (node->type))
                {
                    return false;
                }
                if (isLink (node->type))
                {
                    return true; // only its context counts, which is known later
                }
                switch (node->kind)
                {
                    case NodeKind::Name:
                    {
                        auto value = m_values.find (node->symbol);
                        if (value == m_values.end ())
                        {
                            return false;
                        }
                        auto known = m_longer.find (node->symbol);
                        if (known == m_longer.end ())
                        {
                            const bool isLonger = canLiveLonger (value->second);
                            known = m_longer.emplace (node->symbol, isLonger).first;
                        }
                        return known->second;
                    }
                    case NodeKind::Member:
                    case NodeKind::Index:
                    {
                        const Node* part = findGiven (node);
                        return canLiveLonger (part != nullptr ? part : node->firstChild);
                    }
                    case NodeKind::Conditional:
                        return canLiveLonger (node->firstChild->next) ||
                               canLiveLonger (node->lastChild);
                    case NodeKind::Array:
                        return isFixed (node->type) && canOneLiveLonger (node->firstChild);
                    case NodeKind::Call:
                        if (node->symbol->kind == SymbolKind::Class)
                        {
                            return canOneLiveLonger (node->firstChild->next);
                        }
                        if (isReferenceCall (node) || takesOut (node))
                        {
                            return canLiveLonger (node->firstChild->next);
                        }
                        if (isFixed (node->type) && node->symbol->kind == SymbolKind::Builtin &&
                            node->symbol->name == "array")
                        {
                            return canLiveLonger (node->lastChild);
                        }
                        return knowsResult (node);
                    default:
                        return false;
                }
            }

            bool
            canOneLiveLonger (const Node* first)
            {
                for (const Node* child = first; child != nullptr; child = child->next)
                {
                    if (canLiveLonger (child))
                    {
                        return true;
                    }
                }
                return false;
            }

            /** Adds what goes into a parameter. Returns whether that is new. */
            static bool
            addKept (Symbol* owner, const Origin& origin)
            {
                const std::size_t count = owner->kept.size ();
                const bool gotMemory = owner->getsNewMemory;
                owner->getsNewMemory = gotMemory || origin.isNew;
                for (const Symbol* parameter : origin.parameters)
                {
                    if (parameter != owner)
                    {
                        owner->kept.insert (parameter);
                    }
                }
                return owner->kept.size () != count || owner->getsNewMemory != gotMemory;
            }

            /** Returns whether there is something new. */
            static bool
            addSources (const Symbol* owner, const Origin& origin)
            {
                if (owner == nullptr)
                {
                    return false; // such a value was rejected, or is a literal
                }
                std::set<const Symbol*>& sources = const_cast<Symbol*> (owner)->comesFrom;
                const std::size_t count = sources.size ();
                sources.insert (origin.sources.begin (), origin.sources.end ());
                return sources.size () != count;
            }

            /** Where all comes from that a call can leave in one of its arguments. */
            Origin
            sourcesOfKept (const Node* call, const Symbol* keeper)
            {
                Origin origin;
                forEachArgument (
                    call,
                    [&] (const Node* value, const Symbol* parameter)
                    {
                        if (parameter != keeper &&
                            (call->symbol->isVirtual || keeper->comesFrom.count (parameter) != 0))
                        {
                            origin.addPart (originOf (value));
                        }
                    });
                return origin;
            }

            static bool
            isOfCaller (const Symbol* owner)
            {
                return owner != nullptr && owner->isParameter && owner->maker == nullptr;
            }

            /**
             * Finds out what each function keeps and returns of its arguments, and where the copies
             * in arguments go because of that. Then it checks all that depends on it.
             */
            void
            findPlaces ()
            {
                std::set<const Symbol*> known; // the functions of which a result is known
                for (const Result& result : m_results)
                {
                    known.insert (result.function);
                }
                for (Symbol* function : m_program.functions)
                {
                    function->returnsNewMemory = known.count (function) == 0;
                }
                // What is found only becomes more, so this ends. What stays where does not depend
                // on what is new, so after the first time all copies have their places.
                while (findKept ())
                {
                }
                // Before that, a copy can have been in a place where it counted as new.
                for (Symbol* function : m_program.functions)
                {
                    function->returnsNewMemory = known.count (function) == 0;
                    for (Symbol* parameter : function->parameters)
                    {
                        parameter->getsNewMemory = parameter->getsNewMemory && function->isVirtual;
                    }
                }
                while (findKept ())
                {
                }
                for (const CopiedArgument& argument : m_copied)
                {
                    if (argument.copy->isOutward && holdsReferences (argument.copy->type))
                    {
                        report (argument.copy, "cannot-copy",
                                describeReferring (argument.copy->type));
                    }
                }
                for (const Stored& stored : m_stored)
                {
                    const Origin origin = originOf (stored.value);
                    const std::string message =
                        stored.home != nullptr
                            ? describeForeign (origin, stored.home, stored.value->type)
                            : describeLost (getRegion (origin, stored.owner), stored.owner,
                                            stored.name);
                    if (!message.empty ())
                    {
                        report (stored.value, "lives-longer",
                                message == INSIDE ? describeInside (stored.value) : message);
                    }
                }
                for (const Node* copy : m_linkCopies)
                {
                    requireSameContext (copy);
                }
                for (const Result& result : m_results)
                {
                    const Origin origin = originOf (result.value);
                    if (origin.getRegion () > 0 && !isLinkOfParameter (result, origin))
                    {
                        report (result.value, "lives-longer", describeLostResult (result.value));
                    }
                }
                for (const Named& named : m_named)
                {
                    if (getRegion (originOf (named.value), named.variable) == INSIDE_REGION)
                    {
                        report (named.value, "lives-longer", describeInside (named.value));
                    }
                }
                for (const Node* call : m_calls)
                {
                    requireContexts (call);
                }
                for (const auto& [variable, value] : m_first)
                {
                    if (variable->node->kind == NodeKind::For &&
                        originOf (value).region == INSIDE_REGION)
                    {
                        report (value, "lives-longer",
                                describeInside (value)); // the loop keeps the array
                    }
                    addSourcesOfLinks (variable, value);
                }
            }

            /** Says of which contexts a variable has links, for the task checker. */
            void
            addSourcesOfLinks (const Symbol* variable, const Node* value)
            {
                // the reference checker knows a 'const' name for an array, which only refers to it
                const bool isName = m_values.count (variable) != 0 && !isPlain (variable->type) &&
                                    getRoot (value) != nullptr && value->type == variable->type;
                const bool isOfLoop = variable->node->kind == NodeKind::For;
                if (isOfLoop || (canHaveLinks (variable) && !isName))
                {
                    addSources (variable, originOfVariable (variable));
                }
            }

            /**
             * Reports a copy of a link that can only fail, since it goes to another place than its
             * context. What nobody knows here is checked when the program runs.
             */
            void
            requireSameContext (const Node* copy)
            {
                if (copy->isCounting)
                {
                    return;
                }
                const Node* target = copy->array;
                const bool isHome = target != nullptr && isContextType (target->type);
                const Symbol* home = isHome              ? symbolOf (target)
                                     : target == nullptr ? getHomeAt (copy, copy->context)
                                                         : nullptr;
                if (home == nullptr && target != nullptr)
                {
                    return; // only the array knows it
                }
                for (const Symbol* source : originOf (copy->lastChild).sources)
                {
                    // what goes to the caller can be for the same context
                    const bool isOfThis =
                        home == nullptr && copy->context == 0 && source->isParameter;
                    if (source != home && isContextType (source->type) && !isOfThis)
                    {
                        report (copy, "lives-longer",
                                describeWrongLink (source, home != nullptr ? "'" + home->name + "'"
                                                                           : "another context"));
                        return;
                    }
                }
            }

            static std::string
            describeReferring (const Type* type)
            {
                return "'" + type->name +
                       "' refers to other objects, which can be gone where the copy goes";
            }

            /** Returns whether there is something new. */
            bool
            findKept ()
            {
                for (const CopiedArgument& argument : m_copied)
                {
                    Node* copy = argument.copy;
                    copy->array = findArray (argument.destination);
                    // with an array, it is there as long as that
                    copy->context =
                        copy->array != nullptr ? STATIC_REGION : findContext (argument.destination);
                    copy->isOutward = copy->context != argument.context;
                }
                m_variableOrigins.clear ();
                bool isNew = false;
                for (const Stored& stored : m_stored)
                {
                    if (isOfCaller (stored.owner) && stored.home == nullptr)
                    {
                        isNew =
                            addKept (const_cast<Symbol*> (stored.owner), originOf (stored.value)) ||
                            isNew;
                    }
                }
                for (const Stored& stored : m_stored)
                {
                    isNew = addSources (stored.owner, originOf (stored.value)) || isNew;
                }
                for (const Result& result : m_results)
                {
                    const Origin origin = originOf (result.value);
                    Symbol* function = result.function;
                    isNew = addSources (function, origin) || isNew;
                    const std::size_t count = function->returned.size ();
                    const bool returnedNew = function->returnsNewMemory;
                    function->returned.insert (origin.parameters.begin (),
                                               origin.parameters.end ());
                    function->returnsNewMemory = returnedNew || origin.isNew;
                    isNew = isNew || function->returned.size () != count ||
                            function->returnsNewMemory != returnedNew;
                }
                for (const Node* call : m_calls)
                {
                    forEachArgument (call,
                                     [&] (const Node* value, const Symbol* parameter)
                                     {
                                         const Symbol* owner =
                                             canGetMemory (parameter) && getRoot (value) != nullptr
                                                 ? getOwner (value)
                                                 : nullptr;
                                         isNew =
                                             addSources (owner, sourcesOfKept (call, parameter)) ||
                                             isNew;
                                         if (isOfCaller (owner) && findHome (value) == nullptr)
                                         {
                                             isNew = addKept (const_cast<Symbol*> (owner),
                                                              originOfKept (call, parameter)) ||
                                                     isNew;
                                         }
                                     });
                }
                return isNew;
            }

            /**
             * What an argument has during the call. A new object that the function changes can have
             * more than it was made with, and no variable says so.
             */
            Origin
            originOfArgument (const Node* call, const Node* value, const Symbol* parameter)
            {
                Origin origin = originOf (value);
                const bool isChanged = parameter->getsNewMemory || !parameter->kept.empty ();
                if (isChanged && getRoot (value) == nullptr)
                {
                    origin.add (newAt (call, call->context));
                }
                return origin;
            }

            /** What a call leaves in one of its arguments. */
            Origin
            originOfKept (const Node* call, const Symbol* keeper)
            {
                Origin origin;
                if (needsCurrentContext (call, keeper))
                {
                    origin.add (newAt (call, call->context));
                }
                forEachArgument (call,
                                 [&] (const Node* value, const Symbol* parameter)
                                 {
                                     if (keeper->kept.count (parameter) != 0)
                                     {
                                         origin.add (originOfArgument (call, value, parameter));
                                     }
                                 });
                return origin;
            }

            /**
             * Checks that an object lives in the current context where a function makes memory for
             * it, and that what it keeps of the other arguments stays as long as the object.
             */
            void
            requireContexts (const Node* call)
            {
                forEachArgument (call,
                                 [&] (const Node* value, const Symbol* parameter)
                                 {
                                     if (canGetMemory (parameter) && getRoot (value) != nullptr)
                                     {
                                         requireContext (call, value, parameter);
                                     }
                                 });
            }

            void
            requireContext (const Node* call, const Node* object, const Symbol* parameter)
            {
                const std::string& function = call->symbol->name;
                const bool makesMemory = needsCurrentContext (call, parameter);
                if ((makesMemory || !parameter->kept.empty ()) && isInException (object))
                {
                    report (object, "lives-longer",
                            "'" + function +
                                "' can put a new text here, and an exception "
                                "outlives the memory of its function");
                    return;
                }
                if (const Node* home = findHome (object))
                {
                    requireHome (call, object, parameter, home);
                    return;
                }
                const Symbol* owner = getOwner (object);
                if (makesMemory &&
                    getRegion (sourcesOfKept (call, parameter), owner) == INSIDE_REGION)
                {
                    report (object, "lives-longer",
                            "'" + function +
                                "' can keep a part of a 'Context' in this, which can go away "
                                "sooner; give it a 'copy'");
                    return;
                }
                if (makesMemory)
                {
                    if (owner == nullptr || owner->maker != nullptr ||
                        owner->depth != call->context)
                    {
                        report (object, "lives-longer", describeKeeping (function, owner));
                    }
                    return;
                }
                forEachArgument (
                    call,
                    [&] (const Node* value, const Symbol* other)
                    {
                        if (parameter->kept.count (other) == 0 ||
                            describeLost (getRegion (originOfArgument (call, value, other), owner),
                                          owner, "")
                                .empty ())
                        {
                            return;
                        }
                        if (other->isCaptured)
                        {
                            report (object, "lives-longer",
                                    describeKeeping (function, owner)); // nobody wrote it
                        }
                        else if (owner == nullptr)
                        {
                            report (value, "lives-longer",
                                    "'" + function +
                                        "' keeps this in an object that belongs to somebody "
                                        "else, which can be there for longer");
                        }
                        else if (isLink (value->type))
                        {
                            report (value, "lives-longer", describeInside (value));
                        }
                        else
                        {
                            report (value, "lives-longer",
                                    "'" + function + "' keeps this in " +
                                        (owner->maker != nullptr ? "the singleton " : "") + "'" +
                                        owner->name + "', which is there for longer; use 'copy'");
                        }
                    });
            }

            /** The same for a part of a context with a name, where nothing else belongs. */
            void
            requireHome (const Node* call, const Node* object, const Symbol* parameter,
                         const Node* home)
            {
                const std::string function = "'" + call->symbol->name + "'";
                const Symbol* homeSymbol = symbolOf (home);
                const std::string& name = homeSymbol->name;
                const bool makesMemory = needsCurrentContext (call, parameter);
                if (makesMemory && isContextType (parameter->type))
                {
                    return; // the function itself has the block
                }
                if (makesMemory && getHomeAt (call, call->context) != homeSymbol)
                {
                    if (!isContextType (home->type))
                    {
                        report (object, "wrong-context",
                                function + " can make memory of this context, and '" +
                                    home->symbol->name +
                                    "' does not tell to which one this belongs; do that in "
                                    "a function of the object");
                        return;
                    }
                    if (const std::size_t end = name.find ('_'); end != std::string::npos)
                    {
                        // a 'synchronized' block with several objects, which only names their
                        // contents
                        const std::string content = name.substr (end + 1);
                        report (object, "wrong-lock",
                                function + " can make memory of this context for a part of '" +
                                    content + "', which has its own; write '" + home->type->name +
                                    " " + content +
                                    "' in the 'synchronized' block, and call it in a block "
                                    "with '@context (" +
                                    content + ")'");
                        return;
                    }
                    report (object, "wrong-context",
                            function + " can make memory of this context for a part of '" + name +
                                "', which has its own; call it in a block with "
                                "'@context (" +
                                name + ")'");
                    return;
                }
                forEachArgument (
                    call,
                    [&] (const Node* value, const Symbol* other)
                    {
                        // something new can have a part of an argument too
                        const bool isKept =
                            parameter->kept.count (other) != 0 ||
                            (makesMemory && other != parameter &&
                             (call->symbol->isVirtual || parameter->comesFrom.count (other) != 0));
                        if (!isKept)
                        {
                            return;
                        }
                        const Origin origin = originOfArgument (call, value, other);
                        const std::string message = describeForeign (origin, home, value->type);
                        if (message.empty ())
                        {
                            return;
                        }
                        if (isLink (value->type) && origin.isInside () && !other->isCaptured)
                        {
                            report (value, "lives-longer", message);
                            return;
                        }
                        if (!isContextType (home->type))
                        {
                            report (object, "wrong-context",
                                    function + " keeps something in this, and '" +
                                        home->symbol->name +
                                        "' does not tell in which context it is; do that "
                                        "in a function of the object");
                            return;
                        }
                        report (other->isCaptured ? object : value, "missing-copy",
                                function + " keeps this in '" + name +
                                    "', to which it does not belong; use 'copy' to put it there");
                    });
            }

            static std::string
            describeKeeping (const std::string& function, const Symbol* owner)
            {
                const std::string what = "'" + function + "' can keep memory of this context in ";
                if (owner == nullptr)
                {
                    return what + "this object, which belongs to somebody else";
                }
                if (owner->maker != nullptr)
                {
                    return what + "the singleton '" + owner->name + "', which is there for longer";
                }
                return what + "'" + owner->name +
                       "', which is there for longer; call it after the '@context' block";
            }

            /** Checks that a result is no part of an array made with 'slice', which has no owner.
             */
            void
            requireNoSlice (const Node* value)
            {
                if (findSlice (value) != nullptr)
                {
                    fail (value, "lives-longer",
                          "this is only a part of an array, made with 'slice', which does not "
                          "keep the array; use 'copy'");
                }
            }

            void
            requireNoSliceInReference (const Node* value)
            {
                if (findSlice (value) != nullptr)
                {
                    fail (value, "lives-longer",
                          "a field with '&' cannot refer to a part of an array made with "
                          "'slice'; refer to the whole array");
                }
            }

            /** Checks what a function with '&' at its result gives back: a part of its object. */
            void
            checkHandedOut (Node* value)
            {
                expect (value, m_function->type);
                requireNoSlice (value);
                bool isMutable = m_function->isMutable;
                if (value->isMarked != isMutable)
                {
                    fail (value, isMutable ? "missing-ampersand" : "unneeded-ampersand",
                          isMutable ? "the caller can change this part, so write '&' in "
                                      "front of it"
                                    : "nobody can change this part, so leave out '&'");
                }
                const Node* root = getRoot (value);
                while (root != nullptr && root->symbol->source != nullptr)
                {
                    root = getRoot (root->symbol->source);
                }
                if (root == nullptr || root->symbol->name != "this" ||
                    !isA (value->type, m_function->type))
                {
                    fail (value, "unneeded-ampersand",
                          "only a part of 'this' can be handed out; without the '&' after "
                          "the type, this is a new value");
                }
                if (isMutable)
                {
                    requireMutable (value);
                    requireNoGuarded (value);
                }
                m_returned.emplace_back (value, root->symbol);
            }

            /** Whether this is the 'Memory.handOn (...)' of a queue. */
            bool
            isHandingOn (const Node* value) const
            {
                const Node* callee = value->firstChild;
                return value->kind == NodeKind::Call && callee->kind == NodeKind::Member &&
                       callee->lexeme.text == "handOn" && m_function->owner != nullptr &&
                       isQueueType (m_function->owner->type);
            }

            /** What a queue returns is a copy of a message, or the context itself. */
            void
            handOn (Node* statement)
            {
                Node* value = statement->firstChild;
                Node* message = value->firstChild->next;
                if (!isContextType (m_function->type))
                {
                    message = makeNode (value, NodeKind::Call, "(",
                                        {makeNode (value, NodeKind::Name, "copy"), message});
                }
                statement->firstChild = message;
                statement->lastChild = message;
            }

            void
            checkReturn (Node* node)
            {
                if (m_inFinally)
                {
                    fail (node, "wrong-jump", "a 'finally' block cannot return");
                }
                if (m_parallel.scope != 0)
                {
                    fail (node, "wrong-jump",
                          "the other rounds of a '@parallel' loop run at the same time, so "
                          "none can return");
                }
                requireNoTransaction (node);
                Node* value = node->firstChild;
                if (value != nullptr && isHandingOn (value))
                {
                    handOn (node);
                    value = node->firstChild;
                }
                if (value == nullptr)
                {
                    if (m_function->type != m_nothing)
                    {
                        fail (node, "wrong-type",
                              "'" + m_function->name + "' returns " + m_function->type->name);
                    }
                    return;
                }
                if (m_function->type == m_nothing)
                {
                    fail (value, "wrong-type", "'" + m_function->name + "' returns nothing");
                }
                if (m_function->isReference)
                {
                    checkHandedOut (value);
                    return;
                }
                if (value->isMarked)
                {
                    fail (value, "unneeded-ampersand",
                          "only a result with '&' after its type is a part that can change, "
                          "so leave out '&'");
                }
                m_instance = m_function->isSingleton ? value : nullptr;
                m_target = nullptr;
                m_hasTarget = true;
                m_targetArray = nullptr;
                std::set<const Symbol*> gone = m_gone; // other ways through the function go on
                try
                {
                    expectKept (value, m_function->type, true);
                    m_gone = gone;
                }
                catch (const Mistake&)
                {
                    m_hasTarget = false;
                    throw;
                }
                m_hasTarget = false;
                if (isContextType (m_function->type))
                {
                    requireNewOrName (valueOf (value));
                    for (const Node* name : getHandedOver (node))
                    {
                        requireInside (name, name->symbol);
                        m_returned.emplace_back (name, name->symbol);
                    }
                    return;
                }
                if (holdsContext (m_function->type))
                {
                    requireNewOrName (valueOf (value));
                }
                addDestination (value, Destination{nullptr, nullptr, nullptr});
                requireNoSlice (value);
                if (holdsPointers (m_function->type))
                {
                    if (regionOf (value) > 0 && !canLiveLonger (value) && !isLink (value->type))
                    {
                        fail (value, "lives-longer", describeLostResult (value));
                    }
                    m_results.push_back (Result{value, m_function});
                }
                // a variable of this function is handed over, and anything else stays where it is
                const Node* place = valueOf (value);
                if (isReleasable (value->type) &&
                    (place->kind != NodeKind::Name || !place->symbol->isOwner))
                {
                    requireOwner (place);
                }
                for (const Node* name : getHandedOver (node))
                {
                    requireInside (name, name->symbol);
                    m_returned.emplace_back (name, name->symbol); // no 'finally' can change it
                }
                if (place->kind != NodeKind::Name ||
                    std::find (m_locals.begin (), m_locals.end (), place->symbol) ==
                        m_locals.end () ||
                    m_sharing.count (place->symbol) != 0)
                {
                    requireCopy (value, true);
                }
                const Symbol* singleton = m_function->singleton;
                if (singleton != nullptr && singleton->isMutable && canChangeOthers (value))
                {
                    fail (value, "missing-copy",
                          "a singleton that can change needs arrays of its own; use 'copy'");
                }
                if (holdsSlices (m_function->type))
                {
                    for (const Symbol* alias : findMutableSlices (value))
                    {
                        if ((alias->isOwner && isReleasable (value->type)) ||
                            holdsContext (value->type))
                        {
                            continue; // it is handed over
                        }
                        if (alias->isParameter)
                        {
                            fail (value, "missing-copy",
                                  "'" + alias->name +
                                      "' belongs to the caller, who can "
                                      "change it; use 'copy'");
                        }
                        if (isReferencePlace (value))
                        {
                            fail (value, "missing-copy",
                                  "this belongs to somebody else, who can change it; use "
                                  "'copy'");
                        }
                        m_returned.emplace_back (value, alias);
                    }
                }
            }

            bool
            checkSwitch (Node* node)
            {
                Node* value = node->firstChild;
                const Type* type = infer (value, nullptr);
                if (!type->is (TypeKind::Int) && !type->is (TypeKind::Enum) && type != m_char)
                {
                    fail (value, "wrong-switch",
                          "'switch' works for integers, characters and enums, and this is " +
                              type->name);
                }
                std::set<std::string> numbers;
                bool ends = false;
                bool canBreak = false;
                Carried carried; // where this ends: after the last case, and at each 'break'
                Carried* atBreak = std::exchange (m_atBreak, &carried);
                for (Node* part = value->next; part != nullptr; part = part->next)
                {
                    for (Node* label = part->firstChild->firstChild; label != nullptr;
                         label = label->next)
                    {
                        attempt ([&] { checkLabel (label, type, numbers); });
                    }
                    ++m_switchDepth;
                    ends = checkBlock (part->lastChild, part->lastChild->firstChild);
                    --m_switchDepth;
                    canBreak = canBreak || hasBreak (part->lastChild);
                }
                m_atBreak = atBreak;
                meet (carried, m_carried); // the other cases go on with the next one
                if (coversAll (node))
                {
                    addCarried (carried);
                }
                return ends && !canBreak && coversAll (node);
            }

            void
            checkLabel (Node* label, const Type* type, std::set<std::string>& numbers)
            {
                std::string number = "default";
                if (label->kind != NodeKind::Default)
                {
                    expect (label, type);
                    if (!findNumber (label, number))
                    {
                        fail (label, "wrong-switch",
                              "a 'case' is a literal, a constant that is one, or the value "
                              "of an enum");
                    }
                }
                if (!numbers.insert (number).second)
                {
                    fail (label, "wrong-switch", "this 'switch' has the same 'case' already");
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
                Carried carried = m_carried;
                m_present = present;

                addPresent (condition, false);
                bool otherwiseEnds = false;
                if (otherwise != nullptr)
                {
                    otherwiseEnds = otherwise->kind == NodeKind::If
                                        ? checkIf (otherwise)
                                        : checkBlock (otherwise, otherwise->firstChild);
                    addCarried (m_carried);
                }
                meet (carried, getCarried (otherwiseEnds));
                // after "if x == none { return }", x is present
                if (!bodyEnds)
                {
                    m_present = present;
                }
                if (otherwiseEnds && !bodyEnds)
                {
                    addPresent (condition, true);
                }
                addCarried (carried);
                m_carried = getCarried (bodyEnds && otherwiseEnds);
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
                const bool isAtOnce = isParallel (node);
                if (isAtOnce)
                {
                    requireParallel (node, type);
                }
                if (!type->is (TypeKind::Slice))
                {
                    if (isQueueType (values->type))
                    {
                        checkQueueLoop (node);
                        return;
                    }
                    checkIteratorLoop (node);
                    return;
                }
                requireElementType (node, type->element);
                bool isMutable = node->declaredType->kind == NodeKind::ReferenceType;
                if (isHandedOut (values))
                {
                    fail (values, "wrong-loop",
                          "a part that can change is only handed out for one statement, and "
                          "a loop is longer; use a result with 'const' and '&' to read it, "
                          "or make the loop in a function of its class");
                }
                std::vector<const Symbol*> changes = findMutableSlices (values);
                const Node* root = getRoot (values);
                while (root != nullptr && root->symbol->source != nullptr &&
                       root->symbol->node->kind == NodeKind::Let)
                {
                    root = getRoot (root->symbol->source);
                }
                if (isFixed (type) && root != nullptr && root->symbol->isMutable)
                {
                    changes = {root->symbol}; // the loop goes through the array itself
                }
                if (isMutable)
                {
                    changes = {requireMutable (values)};
                }
                bool isName = values->kind == NodeKind::Name && !isMutable;
                const bool isSingle = changes.size () == 1;
                m_loops.push_back (Loop{isName ? values->symbol : nullptr, changes,
                                        isSingle ? getFirstField (values) : nullptr,
                                        isSingle ? findContextPart (values) : nullptr});
                m_scopes.emplace_back ();
                m_blocks.push_back (++m_blockCount); // its variable is gone after each round
                // the next element may not exist
                checkInvariants (invariants);
                attempt (
                    [&]
                    {
                        Symbol* element =
                            addVariable (node, type->element, isMutable, regionOf (values));
                        if (!isMutable)
                        {
                            m_values[element] = values;
                        }
                        element->source = getRoot (values) != nullptr ? values : nullptr;
                        if (getRoot (values) == nullptr && holdsLinks (type))
                        {
                            m_first[element] = values; // the loop keeps a new array with them
                        }
                        if (isMutable)
                        {
                            m_locals.push_back (element);
                        }
                    });
                ++m_loopDepth;
                ++m_rounds;
                Carried* atBreak = std::exchange (m_atBreak, nullptr);
                const Parallel parallel = m_parallel;
                if (isAtOnce)
                {
                    m_parallel = {m_scopes.size () - 1, m_loopDepth, m_switchDepth};
                }
                checkBlock (body, body->firstChild);
                m_parallel = parallel;
                --m_loopDepth;
                --m_rounds;
                m_atBreak = atBreak;
                m_blocks.pop_back ();
                m_scopes.pop_back ();
                m_loops.pop_back ();
            }

            /** Each round of a '@parallel' loop changes its own element, in no order. */
            void
            requireParallel (const Node* node, const Type* type)
            {
                const Node* values = node->firstChild->next;
                if (!type->is (TypeKind::Slice))
                {
                    fail (values, "parallel-loop",
                          "'@parallel' stands before a loop through the elements of an "
                          "array");
                }
                if (node->declaredType->kind != NodeKind::ReferenceType)
                {
                    fail (node, "parallel-loop",
                          "a round of a '@parallel' loop can only change its own element, so "
                          "write '&' after the type of '" +
                              std::string (node->lexeme.text) + "'");
                }
                if (const Node* invariant = values->next->firstChild)
                {
                    fail (invariant, "parallel-loop",
                          "the rounds of a '@parallel' loop have no order, so it has no "
                          "'invariant'");
                }
            }

            /** Whether a class has an interface of the module 'system', with any types. */
            static bool
            hasSystemInterface (const Symbol* symbol, const std::string& name)
            {
                std::set<const Symbol*> seen; // many ways can lead to the same one
                return hasSystemInterface (symbol, name, seen);
            }

            static bool
            hasSystemInterface (const Symbol* symbol, const std::string& name,
                                std::set<const Symbol*>& seen)
            {
                std::string full = std::string (SYSTEM_MODULE) + ":" + name;
                std::string start = full + "<";
                for (; symbol != nullptr && seen.insert (symbol).second; symbol = symbol->base)
                {
                    if (symbol->name == full ||
                        symbol->name.compare (0, start.size (), start) == 0 ||
                        std::any_of (symbol->interfaces.begin (), symbol->interfaces.end (),
                                     [&] (const Symbol* other)
                                     { return hasSystemInterface (other, name, seen); }))
                    {
                        return true;
                    }
                }
                return false;
            }

            /** A 'const' variable that nobody wrote. */
            Node*
            makeAddedLet (const Node* place, std::string_view name, const Type* type, Node* value)
            {
                Node* let = makeNode (place, NodeKind::Let, name, {makeType (place, type), value});
                let->isConst = true;
                let->isAdded = true;
                return let;
            }

            /**
             * The variables for the message that the last place to wait has taken out of a queue:
             * the context with its memory, and what is in it, if the queue is not for contexts.
             *
             * @param   node
             *          has the name and the type that the program gives the message
             */
            Node*
            makeTaken (const Node* node, const Node* queue)
            {
                const Type* context =
                    findInherited (getClass (queue->type), "send")->parameters.back ()->type;
                const Symbol* message = getMessage (context);
                const Type* type = message == nullptr ? context : message->fields.front ()->type;
                requireElementType (node, type);
                // the message is there already, so nothing can come between, and nobody waits
                Node* value = makeNode (queue, NodeKind::Call, "(",
                                        {makeNode (queue, NodeKind::Name, "take")});
                value->symbol = m_builtins.at ("memoryTake");
                value->firstChild->symbol = value->symbol;
                value->type = context;
                m_known.insert (value);
                if (message == nullptr)
                {
                    return makeAddedLet (node, node->lexeme.text, context, value);
                }
                // no name in a program has a '_'
                const std::string_view taken =
                    m_program.keepName ("message_" + std::string (node->lexeme.text));
                Node* take = makeAddedLet (node, taken, context, value);
                Node* content = makeNode (queue, NodeKind::Call, "(",
                                          {makeNode (queue, NodeKind::Member, "getContent",
                                                     {makeNode (queue, NodeKind::Name, taken)})});
                Node* part = makeNode (queue, NodeKind::Member, "value", {content});
                part->isAdded = true; // nobody else looks into a message
                Node* let = makeAddedLet (node, node->lexeme.text, type, part);
                m_loopNames.insert (let); // the context is declared before it, and stays
                take->next = let;
                return take;
            }

            /** The queue of a 'case' or a loop, which somebody else has to know. */
            void
            requireKnownQueue (const Node* queue)
            {
                if (getRoot (queue) == nullptr)
                {
                    fail (queue, "wrong-queue",
                          "nobody else has this queue, so nothing can come; give it a name "
                          "first");
                }
            }

            /** A 'break' that would leave a 'case', or the loop around the 'wait'. */
            static const Node*
            findBreak (const Node* code)
            {
                if (code->kind == NodeKind::Break || !hasBreak (code))
                {
                    return code->kind == NodeKind::Break ? code : nullptr;
                }
                const Node* found = nullptr;
                for (const Node* child = code->firstChild; child != nullptr && found == nullptr;
                     child = child->next)
                {
                    found = findBreak (child);
                }
                return found;
            }

            /**
             * 'wait' becomes an 'if' for each 'case', after a call that says which one it is. So
             * nothing after this knows it.
             */
            bool
            checkWait (Node* node)
            {
                const std::string number = std::to_string (m_scopes.size ()); // as for 'within'
                // no name in a program has a '_'
                const std::string_view length = m_program.keepName ("limit_" + number);
                const std::string_view ready = m_program.keepName ("ready_" + number);
                Node* call = makeNode (node, NodeKind::Call, "(",
                                       {makeNode (node, NodeKind::Name, "waitForFirst")});
                call->symbol = m_builtins.at ("memoryWaitFirst");
                call->firstChild->symbol = call->symbol;
                const Type* count = m_program.getBasicType ("int64");
                Node* limit = nullptr;
                std::vector<Node*> bodies;
                bool isWrong = false;
                for (Node* part = node->firstChild; part != nullptr;)
                {
                    Node* next = part->next;
                    bool isRight = false;
                    attempt (
                        [&]
                        {
                            Node* value = part->firstChild;
                            Node* body = part->lastChild;
                            value->next = nullptr;
                            if (const Node* leave = findBreak (body))
                            {
                                fail (leave, "wrong-queue",
                                      "a 'case' of 'wait' ends by itself, so "
                                      "'break' could also mean the loop around "
                                      "it; leave it out, or set a variable for "
                                      "the loop");
                            }
                            if (isLimit (part))
                            {
                                if (next != nullptr)
                                {
                                    fail (next, "wrong-queue",
                                          "'case within' comes last, and only once");
                                }
                                limit = value;
                                m_usesDuration = true;
                            }
                            else
                            {
                                checkWaitCase (part, value, body);
                                addChild (call, value);
                            }
                            bodies.push_back (body);
                            isRight = true;
                        });
                    isWrong = isWrong || !isRight;
                    part = next;
                }
                if (isWrong)
                {
                    throw Mistake ();
                }
                Node* otherwise = nullptr;
                if (limit != nullptr)
                {
                    otherwise = bodies.back ();
                    bodies.pop_back ();
                }
                else
                {
                    const Type* type =
                        m_fullNames.at (std::string (SYSTEM_MODULE) + ":QueueFinishedException")
                            ->type;
                    Node* text =
                        makeNode (node, NodeKind::String, "\"all queues are finished and empty\"");
                    Node* made =
                        makeNode (node, NodeKind::Call, "(", {makeType (node, type), text});
                    Node* thrown = makeNode (node, NodeKind::Throw, "throw", {made});
                    thrown->isAdded = true;
                    otherwise = makeNode (node, NodeKind::Block, "{", {thrown});
                }
                if (bodies.empty ())
                {
                    // without an 'if', it is a statement of its own
                    Node* annotations = makeNode (node, NodeKind::Annotations, "");
                    annotations->next = otherwise->firstChild;
                    otherwise->firstChild = annotations;
                }
                while (!bodies.empty ())
                {
                    Node* body = bodies.back ();
                    bodies.pop_back ();
                    Node* test = makeNode (
                        node, NodeKind::If, "if",
                        {makeNode (
                             node, NodeKind::Compare, "==",
                             {makeNode (node, NodeKind::Name, ready),
                              makeNode (node, NodeKind::Number,
                                        m_program.keepName (std::to_string (bodies.size ())))}),
                         body, otherwise});
                    test->isAdded = true;
                    otherwise = test;
                }
                node->kind = NodeKind::Block;
                node->firstChild = nullptr;
                node->lastChild = nullptr;
                addChild (node, makeNode (node, NodeKind::Annotations, ""));
                if (limit != nullptr)
                {
                    addChild (node, makeAddedLet (limit, length,
                                                  getSystemClass (DURATION_NAME)->type, limit));
                    Node* name = makeNode (limit, NodeKind::Name, length);
                    addChild (call, name);
                }
                addChild (node, makeAddedLet (node, ready, count, call));
                addChild (node, otherwise);
                return checkInnerBlock (node);
            }

            /** Puts the variables for the message in front of what a 'case' does with it. */
            void
            checkWaitCase (const Node* part, Node* queue, Node* body)
            {
                if (!isQueueType (infer (queue, nullptr)))
                {
                    fail (queue, "wrong-queue",
                          "'wait' is for a 'MessageQueue', and this is " + queue->type->name);
                }
                requireKnownQueue (queue);
                const std::string text (part->lexeme.text);
                if (find (text) != nullptr)
                {
                    fail (part, "name-taken",
                          "there is already something named '" + text + "'; choose another name");
                }
                m_known.insert (queue);
                Node* take = makeTaken (part, queue);
                Node* last = take->next == nullptr ? take : take->next;
                last->next = body->firstChild;
                body->firstChild = take;
            }

            /**
             * A loop that receives from a queue takes one message in each round, whose memory goes
             * away at the end of it. This is the 'while' that somebody could write too.
             */
            void
            checkQueueLoop (Node* node)
            {
                Node* annotations = node->firstChild;
                Node* queue = annotations->next;
                Node* invariants = queue->next;
                Node* body = invariants->next;
                const std::string text (node->lexeme.text);
                if (node->declaredType->kind == NodeKind::ReferenceType)
                {
                    fail (node->declaredType, "unneeded-ampersand",
                          "a message is not a part of the queue, so leave out "
                          "'&' and write 'const'");
                }
                requireKnownQueue (queue);
                if (find (text) != nullptr)
                {
                    fail (node, "name-taken",
                          "there is already something named '" + text + "'; choose another name");
                }
                queue->next = nullptr;
                m_known.insert (queue);
                Node* take = makeTaken (node, queue);
                Node* last = take->next == nullptr ? take : take->next;
                // no name in a program has a '_'
                const std::string_view there = m_program.keepName ("isThere_" + text);
                Node* call =
                    makeNode (queue, NodeKind::Call, "(",
                              {makeNode (queue, NodeKind::Member, "waitForMessage", {queue})});
                call->isAdded = true; // nobody else calls it
                Node* wait = makeAddedLet (queue, there, m_bool, call);
                Node* leave = makeNode (queue, NodeKind::Block, "{",
                                        {makeNode (queue, NodeKind::Break, "break")});
                Node* test = makeNode (queue, NodeKind::If, "if",
                                       {makeNode (queue, NodeKind::Unary, "not",
                                                  {makeNode (queue, NodeKind::Name, there)}),
                                        leave});
                test->isAdded = true;
                leave->isAdded = true;
                leave->lastChild->isAdded = true;
                wait->next = test;
                test->next = take;
                last->next = body->firstChild;
                body->lastChild = body->lastChild == nullptr ? last : body->lastChild;
                body->firstChild = wait;
                annotations->next = nullptr;
                invariants->next = nullptr;
                body->next = nullptr;
                node->kind = NodeKind::While;
                node->declaredType = nullptr;
                node->firstChild = nullptr;
                node->lastChild = nullptr;
                for (Node* child :
                     {annotations, makeNode (node, NodeKind::True, "true"), invariants, body})
                {
                    addChild (node, child);
                }
                checkStatement (node);
            }

            /**
             * A loop through an object is the one with 'while' that somebody could write for its
             * iterator. So it becomes that one, and nothing else has to know about it.
             */
            void
            checkIteratorLoop (Node* node)
            {
                Node* annotations = node->firstChild;
                Node* values = annotations->next;
                Node* invariants = values->next;
                Node* body = invariants->next;
                const Type* type = values->type;
                const Symbol* symbol = getClass (type);
                bool isMutable = node->declaredType->kind == NodeKind::ReferenceType;
                std::string start = isMutable ? "Mutable" : "";
                // the elements of what is both are those of a new iterator
                bool isIterator = !hasSystemInterface (symbol, start + "Iterable");
                if (isIterator && !hasSystemInterface (symbol, start + "Iterator"))
                {
                    fail (values, "wrong-loop",
                          "this loop needs an array or an object with the interface '" + start +
                              "Iterable', and this is " + type->name);
                }
                if (isMutable && getRoot (values) != nullptr)
                {
                    requireMutable (values);
                }
                if (isIterator && getRoot (values) != nullptr)
                {
                    fail (values, "wrong-loop",
                          std::string ("the loop would change this iterator; ") +
                              (isMutable ? "" : "use 'while' with 'hasNext' and 'next', or ") +
                              "give the loop what the iterator goes through");
                }
                if (find (std::string (node->lexeme.text)) != nullptr)
                {
                    fail (node, "name-taken",
                          "there is already something named '" + std::string (node->lexeme.text) +
                              "'; choose another name");
                }
                Node* written = values;
                values->next = nullptr;
                m_known.insert (values); // a lambda in it is only made once
                if (!isIterator)
                {
                    std::string_view get = isMutable ? "getMutableIterator" : "getReadIterator";
                    type = findInherited (symbol, std::string (get))->type;
                    written = makeNode (values, NodeKind::Call, "(",
                                        {makeNode (values, NodeKind::Member, get, {written})});
                }
                const Symbol* next = findInherited (getClass (type), "next");
                requireElementType (node, next->type);

                // no name in a program has a '_', and that of the element is there only once
                static std::set<std::string> names;
                std::string_view name =
                    *names.insert ("iterator_" + std::string (node->lexeme.text)).first;
                auto makeCall = [&] (std::string_view function)
                {
                    Node* object = makeNode (values, NodeKind::Name, name);
                    return makeNode (values, NodeKind::Call, "(",
                                     {makeNode (values, NodeKind::Member, function, {object})});
                };
                Node* iterator =
                    makeNode (values, NodeKind::Let, name, {makeType (values, type), written});
                Node* element = makeNode (node, NodeKind::Let, node->lexeme.text,
                                          {makeType (node, next->type), makeCall ("next")});
                element->isConst = !isMutable;
                m_loopNames.insert (element);
                if (isMutable)
                {
                    // the elements are in the memory of the container, if it has all of them itself
                    bool isOwner = getRoot (values) != nullptr && !holdsReferences (values->type);
                    m_steps[element] = isOwner ? values : element->lastChild;
                }
                element->next = body->firstChild;
                body->firstChild = element;
                body->lastChild = body->lastChild == nullptr ? element : body->lastChild;
                annotations->next = nullptr;
                Node* loop = makeNode (node, NodeKind::While, "while",
                                       {makeNode (node, NodeKind::Annotations, "")});
                for (Node* added : {iterator, loop, element})
                {
                    added->isAdded = true;
                }
                invariants->next = nullptr;
                body->next = nullptr;
                for (Node* child : {makeCall ("hasNext"), invariants, body})
                {
                    addChild (loop, child);
                }
                node->kind = NodeKind::Block;
                node->declaredType = nullptr;
                node->firstChild = nullptr;
                node->lastChild = nullptr;
                for (Node* child : {annotations, iterator, loop})
                {
                    addChild (node, child);
                }
                checkInnerBlock (node);
            }

            /** A type that is known, for something that nobody wrote. */
            static Node*
            makeType (const Node* place, const Type* type)
            {
                Node* node = makeNode (place, NodeKind::TypeName, "");
                node->bound = type;
                return node;
            }

            // the type that is written has to be that of the elements
            void
            requireElementType (const Node* node, const Type* element)
            {
                bool isReference = node->declaredType->kind == NodeKind::ReferenceType;
                const Type* type =
                    resolveType (isReference ? node->declaredType->firstChild : node->declaredType);
                if (type != element)
                {
                    fail (node->declaredType, "wrong-type",
                          "the elements are " + element->name + ", and not " + type->name);
                }
            }

            void
            checkCount (Node* node)
            {
                Node* start = node->firstChild->next;
                Node* condition = start->next;
                Node* step = condition->next;
                Node* invariants = step->next;
                Node* body = invariants->next;
                checkAnnotations (node, node->firstChild);
                m_scopes.emplace_back ();
                m_blocks.push_back (++m_blockCount); // its variable is gone after each round
                attempt (
                    [&]
                    {
                        checkLet (start);
                        expect (condition, m_bool);
                        checkInvariants (invariants);
                        ++m_loopDepth;
                        ++m_rounds;
                        Carried* atBreak = std::exchange (m_atBreak, nullptr);
                        std::set<Symbol*> present = m_present;
                        addPresent (condition, true);
                        // other variables can be null again when the step comes
                        Carried carried = getCarried (false);
                        checkBlock (body, body->firstChild);
                        m_present = present;
                        --m_loopDepth;
                        --m_rounds;
                        m_atBreak = atBreak;
                        addCarried (carried);
                        checkAssign (step);
                        m_present = present;
                    });
                m_blocks.pop_back ();
                m_scopes.pop_back ();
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
                ++m_rounds;
                Carried* atBreak = std::exchange (m_atBreak, nullptr);
                checkBlock (body, body->firstChild);
                --m_loopDepth;
                --m_rounds;
                m_atBreak = atBreak;
                m_present = present;
            }

            ////////////////////////////////////////////////////////////////////
            // Transactions
            ////////////////////////////////////////////////////////////////////

            // how many scopes are around the first part of the innermost 'transaction', or 0
            std::size_t m_firstPart = 0;
            bool m_isReserve = false; // what changes now only gets more room
            /** What a 'transaction' has set, by the 'Transaction' that says whether it did. */
            std::map<const Symbol*, std::set<Symbol*>> m_completed;
            std::map<const Symbol*, Symbol*> m_originals; // of copies that have to be released
            std::map<const Symbol*, const Symbol*> m_completing; // what gets each kept value
            std::set<const Symbol*> m_handedOver;         // objects that somebody else releases now
            std::set<const Symbol*> m_setLater;         // of those without a value, which get one
            std::map<const Symbol*, int> m_laterRounds; // the loops around where one is declared
            /** The fields of a 'Transaction' that can be null, for m_present. */
            std::map<std::pair<const Symbol*, std::string>, Symbol*> m_parts;

            /** A variable without a value, which only a 'transaction' can give it. */
            void
            checkLater (Node* node)
            {
                const Type* type = nullptr;
                bool isTransaction = false;
                try
                {
                    type = resolveType (node->firstChild);
                    isTransaction = isTransactionType (type);
                    if (isTransaction)
                    {
                        const std::string name (node->lexeme.text);
                        fail (node, "wrong-transaction",
                              "a 'transaction (" + name + ")' declares '" + name +
                                  "' itself, so leave this line out");
                    }
                    if (!node->isAdded && !(type->is (TypeKind::Class) && holdsContext (type)))
                    {
                        requireNoException (node, type);
                    }
                    if (type->is (TypeKind::Optional) && !node->isAdded)
                    {
                        fail (node, "missing-value",
                              "a variable that can be null gets a value from the start, such "
                              "as '= null'");
                    }
                    if (isSingletonType (type) || holdsReferences (type))
                    {
                        fail (node, "missing-value",
                              "a 'transaction' cannot copy a '" + type->name +
                                  "', so this variable needs a value from the start");
                    }
                }
                catch (const Mistake&)
                {
                    if (!isTransaction) // its block declares it, which would be a mistake too
                    {
                        addVariable (node, nullptr, !node->isConst, 0);
                    }
                    throw;
                }
                Symbol* symbol = addVariable (node, type, !node->isConst, m_context);
                node->lastChild->type = type;
                symbol->isOwner = isReleasable (type);
                if (symbol->isOwner)
                {
                    m_ownerBlocks[symbol] = m_blocks.back ();
                }
                m_laterRounds[symbol] = m_rounds;
                if (!node->isAdded)
                {
                    m_locals.push_back (symbol);
                }
            }

            void
            requireValue (const Node* place, const Symbol* symbol)
            {
                if (m_present.count (const_cast<Symbol*> (symbol)) != 0 || m_isReleasing)
                {
                    return; // it is only released if it has a value
                }
                if (isTransactionType (symbol->type))
                {
                    fail (place, "missing-value",
                          "'" + symbol->name +
                              "' has no value here, since its 'transaction' has not ended "
                              "for certain");
                }
                for (const auto& [transaction, variables] : m_completed)
                {
                    if (variables.count (const_cast<Symbol*> (symbol)) != 0)
                    {
                        fail (place, "missing-value",
                              "'" + symbol->name + "' only has a value where '" +
                                  transaction->name + ".isSuccessful ()' is known to hold");
                    }
                }
                fail (place, "missing-value",
                      "'" + symbol->name +
                          "' has no value yet; only the 'complete' part of a 'transaction' "
                          "gives it one");
            }

            /** What stands for a field of a 'Transaction' in m_present, or nothing. */
            const Symbol*
            findPart (const Node* member)
            {
                const Node* object = member->firstChild;
                if (object->kind != NodeKind::Name || !isTransactionType (object->type) ||
                    object->symbol == nullptr)
                {
                    return nullptr;
                }
                std::string name (member->lexeme.text);
                Symbol*& part = m_parts[{object->symbol, name}];
                if (part == nullptr)
                {
                    part = m_program.addSymbol (SymbolKind::Variable, name, nullptr);
                }
                return part;
            }

            /**
             * Turns 'loading.getException ()' into its field, which nobody else can read. So a
             * test for null counts for the next call too, and nothing gets a second name for an
             * exception. Returns whether it was such a call.
             */
            bool
            isPartOfTransaction (Node* call, const std::string& name)
            {
                Node* callee = call->firstChild;
                Node* object = callee->firstChild;
                const Symbol* transaction =
                    object->kind == NodeKind::Name ? find (object->lexeme.text) : nullptr;
                if (transaction == nullptr || transaction->type == nullptr ||
                    !isTransactionType (transaction->type) || callee->next != nullptr ||
                    (name != "getException" && name != "getError"))
                {
                    return false;
                }
                call->kind = NodeKind::Member;
                call->lexeme = callee->lexeme;
                call->lexeme.text = name == "getError" ? "error" : "exception";
                call->firstChild = object;
                call->lastChild = object;
                call->isAdded = true;
                return true;
            }

            /** After 'loading.isSuccessful ()', the variables of its 'complete' have values. */
            void
            addCompleted (const Node* call)
            {
                const Node* object = call->firstChild->next;
                if (call->symbol == nullptr || call->symbol->kind != SymbolKind::Function ||
                    object == nullptr || object->kind != NodeKind::Name ||
                    !isTransactionType (object->type) ||
                    call->symbol->owner != object->type->symbol || // others can have the name too
                    call->symbol->node->lexeme.text != "isSuccessful")
                {
                    return;
                }
                auto found = m_completed.find (object->symbol);
                if (found != m_completed.end ())
                {
                    m_present.insert (found->second.begin (), found->second.end ());
                }
            }

            /** Whoever leaves the first part by hand would say neither that it worked nor why not.
             */
            void
            requireNoTransaction (const Node* node)
            {
                if (m_firstPart != 0)
                {
                    fail (node, "wrong-transaction",
                          "nothing leaves a 'transaction' halfway but an exception or an "
                          "error; use 'throw' to give up");
                }
            }

            void
            attemptReserve (const Node* slice)
            {
                try
                {
                    requireMutable (slice);
                }
                catch (const Mistake&)
                {
                    m_isReserve = false;
                    throw;
                }
                m_isReserve = false;
            }

            /** Checks that a variable without a value is there for one 'transaction'. */
            void
            requireFirstValue (const Node* place, const Symbol* symbol)
            {
                if (m_setLater.count (symbol) != 0)
                {
                    fail (place, "wrong-transaction",
                          "another 'transaction' sets '" + symbol->name +
                              "' already, and it can only get a value once");
                }
                if (m_laterRounds[symbol] != m_rounds)
                {
                    fail (place, "wrong-loop",
                          "each round of the loop would set '" + symbol->name +
                              "', so declare it in the loop");
                }
                m_setLater.insert (symbol);
            }

            /** A variable of an outer block, which cannot be undone if an outer one fails. */
            void
            requireInFirstPart (const Node* place, const Symbol* symbol)
            {
                if (m_firstPart == 0)
                {
                    return;
                }
                for (std::size_t i = m_firstPart; i < m_scopes.size (); ++i)
                {
                    auto found = m_scopes[i].find (symbol->name);
                    if (found != m_scopes[i].end () && found->second == symbol)
                    {
                        return;
                    }
                }
                fail (place, "wrong-transaction",
                      "'" + symbol->name +
                          "' is from outside of the outer 'transaction', which can still "
                          "fail after this one has set it");
            }

            /**
             * 'transaction (loading)' declares 'loading' in the block around it, in front of its
             * own statement. Only what comes after that statement can use it.
             */
            Symbol*
            declareTransaction (Node* block, Node* statement)
            {
                Node* name = statement->firstChild;
                const Type* type = getSystemClass (TRANSACTION_NAME)->type;
                m_usesTransaction = true;
                Node* unset = makeNode (name, NodeKind::Unset, "");
                unset->type = type;
                Node* declaration = makeNode (name, NodeKind::Let, name->lexeme.text,
                                              {makeType (name, type), unset});
                declaration->isConst = true;
                Symbol* symbol = addVariable (declaration, type, false, m_context);
                m_locals.push_back (symbol);
                name->symbol = symbol;
                declaration->next = statement;
                if (block->firstChild == statement)
                {
                    block->firstChild = declaration;
                    return symbol;
                }
                Node* previous = block->firstChild;
                while (previous->next != statement)
                {
                    previous = previous->next;
                }
                previous->next = declaration;
                return symbol;
            }

            /** A variable that 'complete' sets. */
            Symbol*
            findCompleted (const Node* statement)
            {
                Node* target = statement->firstChild;
                Node* value = statement->lastChild;
                bool isCopied = value != nullptr && value->kind == NodeKind::Call &&
                                value->firstChild->kind == NodeKind::Name &&
                                value->firstChild->lexeme.text == "copy" &&
                                value->firstChild->next != nullptr &&
                                value->firstChild->next == value->lastChild;
                if (statement->kind != NodeKind::Assign || statement->lexeme.text != "=" ||
                    target->kind != NodeKind::Name ||
                    (value->kind != NodeKind::Name &&
                     !(isCopied && value->lastChild->kind == NodeKind::Name)))
                {
                    fail (statement, "wrong-transaction",
                          "'complete' only sets variables to what the first part has "
                          "made, as in 'config = copy (loaded)'; do the rest after "
                          "the block");
                }
                std::string name (target->lexeme.text);
                Symbol* symbol = find (name);
                if (symbol == nullptr)
                {
                    fail (target, "wrong-transaction",
                          "there is nothing named '" + name +
                              "'; what 'complete' sets is declared before the block");
                }
                if (symbol->type == nullptr)
                {
                    throw Mistake (); // reported where it is declared
                }
                if (symbol->kind != SymbolKind::Variable || symbol->isParameter ||
                    symbol->isElement || symbol->isCaptured || symbol->maker != nullptr ||
                    symbol->node->kind != NodeKind::Let || isTransactionType (symbol->type))
                {
                    fail (target, "wrong-transaction",
                          "'complete' only sets variables that the function declares "
                          "itself, and '" +
                              name + "' is none");
                }
                requireInFirstPart (target, symbol);
                if (isLater (symbol))
                {
                    requireFirstValue (target, symbol);
                }
                else
                {
                    if (isReleasable (symbol->type) || holdsReferences (symbol->type))
                    {
                        fail (target, "cannot-change",
                              "'" + symbol->type->name + "' is only made new and never replaced");
                    }
                    // it is set completely or not at all, so a 'try' around it does not matter
                    std::size_t catching = std::exchange (m_catching, 0);
                    std::size_t firstPart = std::exchange (m_firstPart, 0);
                    bool isRight = false;
                    attempt (
                        [&]
                        {
                            infer (target, nullptr);
                            requireMutable (target);
                            requireNoBlock (target);
                            isRight = true;
                        });
                    m_catching = catching;
                    m_firstPart = firstPart;
                    if (!isRight)
                    {
                        throw Mistake ();
                    }
                }
                becomeVariable (target, symbol);
                return symbol;
            }

            static void
            becomeVariable (Node* node, Symbol* symbol)
            {
                node->symbol = symbol;
                node->type = symbol->type;
            }

            bool m_isHandingOver = false; // the copy gets the duty to release it

            /** Only what the first part has to release can be handed over, and only once. */
            void
            requireOwnOwner (const Node* name, const Symbol* copy)
            {
                Symbol* symbol = find (std::string (name->lexeme.text));
                if (symbol == nullptr || symbol->type == nullptr)
                {
                    return; // that is reported for any name
                }
                bool isInside = false;
                for (std::size_t i = m_firstPart; i < m_scopes.size (); ++i)
                {
                    auto found = m_scopes[i].find (symbol->name);
                    isInside = isInside || (found != m_scopes[i].end () && found->second == symbol);
                }
                if (!isInside || !symbol->isOwner)
                {
                    fail (name, "handed-over",
                          "only an object that the first part has made and releases itself can "
                          "be handed over");
                }
                m_originals[copy] = symbol;
                if (!m_handedOver.insert (symbol).second)
                {
                    fail (name, "handed-over",
                          "'" + symbol->name +
                              "' is handed over twice, and only one variable can release it");
                }
            }

            /** 'if (it has to be released) { it.release () }', which only the program knows. */
            Node*
            makeReleaseIfOwned (const Node* place, Symbol* symbol)
            {
                std::string_view name = m_program.keepName (symbol->name);
                Node* object = makeNode (place, NodeKind::Name, name);
                becomeVariable (object, symbol);
                Node* asked = makeNode (place, NodeKind::MustRelease, name);
                asked->symbol = symbol;
                asked->type = m_bool;
                Node* result = makeNode (
                    place, NodeKind::If, "if",
                    {asked, makeNode (place, NodeKind::Block, "{", {makeRelease (place, object)})});
                result->isAdded = true;
                return result;
            }

            /** Comes after the values of 'complete', which say whose copy it is. */
            void
            checkHandOver (Node* node)
            {
                auto original = m_originals.find (node->firstChild->symbol);
                if (original != m_originals.end ())
                {
                    Node* name = makeNode (node, NodeKind::Name,
                                           m_program.keepName (original->second->name));
                    becomeVariable (name, original->second);
                    addChild (node, name);
                }
            }

            Node*
            makeHandOver (const Node* place, std::initializer_list<Symbol*> symbols)
            {
                Node* result = makeNode (place, NodeKind::HandOver, "");
                result->isAdded = true;
                for (Symbol* symbol : symbols)
                {
                    Node* name =
                        makeNode (place, NodeKind::Name, m_program.keepName (symbol->name));
                    becomeVariable (name, symbol);
                    addChild (result, name);
                }
                return result;
            }

            /** Whether an object with a context also has memory that is not in one. */
            static bool
            hasMemoryOutside (const Type* type)
            {
                if (isContextType (type))
                {
                    return false;
                }
                if (!holdsContext (type))
                {
                    return holdsPointers (type);
                }
                const std::vector<Symbol*>& fields = type->symbol->fields;
                return std::any_of (fields.begin (), fields.end (), [] (const Symbol* field)
                                    { return hasMemoryOutside (field->type); });
            }

            /** A value of the first part that 'complete' needs, which goes to a place for it. */
            void
            checkKept (Node* node)
            {
                Node* target = node->firstChild;
                Node* value = node->lastChild;
                becomeVariable (target, find (std::string (target->lexeme.text)));
                const bool isContext = holdsContext (target->type);
                if ((isContext || isReleasable (target->type)) && value->kind == NodeKind::Call)
                {
                    std::string name (value->lastChild->lexeme.text);
                    fail (value, "handed-over",
                          "this is handed over and not copied, so write only '" + name + "'");
                }
                if (isReleasable (target->type) && value->kind == NodeKind::Name)
                {
                    requireOwnOwner (value, target->symbol);
                    // what the object has is in the memory of the block, so that is copied
                    Node* name = makeNode (value, NodeKind::Name, value->lexeme.text);
                    Node* callee = makeNode (value, NodeKind::Name, "copy");
                    value->kind = NodeKind::Call;
                    value->firstChild = callee;
                    value->lastChild = name;
                    callee->next = name;
                    m_isHandingOver = true;
                }
                m_target = target->symbol;
                m_hasTarget = true;
                m_targetArray = nullptr;
                try
                {
                    if (isContext)
                    {
                        replaceContext (target, value); // it moves there, and has its own memory
                    }
                    else
                    {
                        expect (value, target->type);
                    }
                }
                catch (const Mistake&)
                {
                    m_hasTarget = false;
                    m_isHandingOver = false;
                    throw;
                }
                m_hasTarget = false;
                m_isHandingOver = false;
                if (isOnlyLinks (target->type))
                {
                    // they go on to a variable that can be there for longer than this place
                    const Symbol* variable = m_completing.at (target->symbol);
                    countLinks (value);
                    m_stored.push_back (Stored{value, variable, variable->name});
                }
                if (isContext)
                {
                    if (hasMemoryOutside (target->type))
                    {
                        fail (value, "missing-copy",
                              "'" + target->type->name +
                                  "' has a text or an array next to its 'Context', which is "
                                  "in the memory of the block; hand over the 'Context', and "
                                  "make the object after the block");
                    }
                    return;
                }
                const Type* type = value->type;
                const Type* inner = type->is (TypeKind::Optional) ? type->element : type;
                if (value->kind == NodeKind::Name && (holdsPointers (type) || isInPlace (inner)))
                {
                    fail (value, "missing-copy",
                          "the memory of the block goes away, so write 'copy (" +
                              std::string (value->lexeme.text) + ")'");
                }
            }

            const Symbol*
            getSystemClass (const char* name) const
            {
                return m_fullNames.find (std::string (SYSTEM_MODULE) + ":" + name)->second;
            }

            /** The statement 'loading = Transaction (exception: ..., error: ...)'. */
            Node*
            makeOutcome (const Node* place, Symbol* transaction, Node* exception, Node* error)
            {
                Symbol* symbol = const_cast<Symbol*> (transaction->type->symbol);
                Node* call = makeNode (place, NodeKind::Call, "(",
                                       {makeNode (place, NodeKind::Name, TRANSACTION_NAME)});
                std::size_t position = 0;
                for (Node* value : {exception, error})
                {
                    const Type* type = symbol->fields[position++]->type;
                    if (value == nullptr)
                    {
                        value = makeNode (place, NodeKind::None, "null");
                        value->type = type;
                    }
                    addChild (call, value);
                }
                setCallee (call, symbol);
                call->type = symbol->type;
                call->context = m_context;
                return makeCompletion (place, transaction, call);
            }

            Node*
            makeCompletion (const Node* place, Symbol* target, Node* value)
            {
                Node* name = makeNode (place, NodeKind::Name, m_program.keepName (target->name));
                becomeVariable (name, target);
                Node* result = makeNode (place, NodeKind::Assign, "=", {name, value});
                result->isAdded = true;
                return result;
            }

            /** What gets a failure of the first part, and says so in the 'Transaction'. */
            Node*
            makeFailure (const Node* place, Symbol* transaction, const char* name)
            {
                Symbol* symbol = const_cast<Symbol*> (getSystemClass (name));
                Node* type = makeNode (place, NodeKind::TypeName, name);
                type->symbol = symbol;
                type->type = symbol->type;
                Node* handler = makeNode (place, NodeKind::Catch,
                                          m_program.keepName ("failed_" + transaction->name));
                handler->isAdded = true;
                m_scopes.emplace_back ();
                Symbol* failure = addVariable (handler, symbol->type, false,
                                               symbol->isException ? STATIC_REGION : m_context);
                m_scopes.pop_back ();
                Node* value = makeNode (place, NodeKind::Name, handler->lexeme.text);
                becomeVariable (value, failure);
                bool isError = symbol->isError;
                Node* body = makeNode (place, NodeKind::Block, "{",
                                       {makeOutcome (place, transaction, isError ? nullptr : value,
                                                     isError ? value : nullptr)});
                addChild (handler, type);
                addChild (handler, body);
                return handler;
            }

            /**
             * If something in the block ends with an error after the copies got their owners,
             * these release them, the last one of the block first.
             */
            void
            releaseCopies (const Node* place, Node* body, Node* attempted,
                           const std::vector<Node*>& handed)
            {
                std::map<const Symbol*, Symbol*, ByOrder> copies; // by what they are copies of
                for (Node* handing : handed)
                {
                    if (handing->firstChild->next != nullptr)
                    {
                        copies[handing->lastChild->symbol] = handing->firstChild->symbol;
                    }
                }
                Node* inner = body;
                for (auto copy = copies.rbegin (); copy != copies.rend (); ++copy)
                {
                    Symbol* symbol = copy->second;
                    Node* release = makeReleaseIfOwned (place, symbol);
                    checkReleasing ({release});
                    // all went well, so the variable of 'complete' gets it
                    Node* block = makeNode (place, NodeKind::Block, "{",
                                            {inner, makeHandOver (place, {symbol})});
                    inner = makeReleasing (place, block, {release});
                    inner->symbol = symbol;
                }
                attempted->firstChild = inner;
                attempted->lastChild = inner;
            }

            /**
             * Turns a 'transaction' into what somebody could nearly write, so nothing after this
             * knows it: a block with a context of its own in a 'try' that catches everything. The
             * block ends with a copy of each value for 'complete', which goes to a place for it
             * around the 'try'. Only after a success, the variables get these. That cannot fail.
             */
            void
            checkTransaction (Node* node)
            {
                Node* name = node->firstChild;
                Node* body = name->next;
                Node* complete = body->next;
                Symbol* transaction = name->symbol;
                std::vector<std::pair<Node*, Symbol*>> targets;
                std::set<Symbol*> variables;
                std::set<Symbol*> completed; // those that had no value
                for (Node* statement = complete->firstChild; statement != nullptr;
                     statement = statement->next)
                {
                    Symbol* symbol = findCompleted (statement);
                    if (!variables.insert (symbol).second)
                    {
                        fail (statement, "wrong-transaction",
                              "'" + symbol->name + "' is set twice");
                    }
                    targets.emplace_back (statement, symbol);
                    if (isLater (symbol))
                    {
                        completed.insert (symbol);
                    }
                }

                node->kind = NodeKind::Block;
                node->firstChild = nullptr;
                node->lastChild = nullptr;
                addChild (node, makeNode (node, NodeKind::Annotations, ""));
                Node* annotations = makeNode (node, NodeKind::Annotations, "",
                                              {makeNode (node, NodeKind::Annotation, "context")});
                annotations->next = body->firstChild;
                body->lastChild = body->firstChild == nullptr ? annotations : body->lastChild;
                body->firstChild = annotations;
                body->lexeme.line = node->lexeme.line; // for whoever debugs the C++
                body->next = nullptr;
                m_scopes.emplace_back ();
                Node* changes = makeNode (node, NodeKind::Block, "{");
                std::vector<Node*> handed;
                for (const auto& [statement, symbol] : targets)
                {
                    std::string_view kept = m_program.keepName ("kept_" + symbol->name);
                    Node* place = makeNode (statement, NodeKind::Let, kept,
                                            {makeType (statement, symbol->type),
                                             makeNode (statement, NodeKind::Unset, "")});
                    place->isAdded = true;
                    checkLater (place);
                    place->symbol->depth = symbol->depth; // the value goes to its memory
                    place->symbol->region = symbol->depth;
                    m_completing[place->symbol] = symbol;
                    addChild (node, place);
                    Node* value = makeNode (statement, NodeKind::Name, kept);
                    becomeVariable (value, place->symbol);
                    addChild (changes, makeCompletion (statement, symbol, value));
                    Node* copy = statement->lastChild;
                    addChild (body, makeCompletion (statement, place->symbol, copy));
                    if (isReleasable (symbol->type))
                    {
                        // the copies are only memory until all of them are made
                        Node* handing = makeHandOver (statement, {place->symbol});
                        handed.push_back (handing);
                    }
                }
                for (Node* handing : handed)
                {
                    addChild (body, handing);
                }

                std::size_t catching = std::exchange (m_catching, m_scopes.size ());
                std::size_t firstPart = std::exchange (m_firstPart, m_scopes.size ());
                int loopDepth = std::exchange (m_loopDepth, 0);
                int switchDepth = std::exchange (m_switchDepth, 0);
                bool inFinally = std::exchange (m_inFinally, false); // a 'throw' stays in here
                ++m_context;
                checkBlock (body, annotations->next);
                --m_context;
                m_catching = catching;
                m_firstPart = firstPart;
                m_loopDepth = loopDepth;
                m_switchDepth = switchDepth;
                m_inFinally = inFinally;

                Node* attempted = makeNode (node, NodeKind::Block, "{", {body});
                releaseCopies (node, body, attempted, handed);
                addChild (attempted, makeOutcome (node, transaction, nullptr, nullptr));
                Node* statement =
                    makeNode (node, NodeKind::Try, "try",
                              {attempted, makeFailure (node, transaction, EXCEPTION_NAME),
                               makeFailure (node, transaction, ERROR_NAME)});
                statement->isAdded = true;
                addChild (node, statement);
                m_present.insert (transaction);
                if (!targets.empty ())
                {
                    Node* object =
                        makeNode (node, NodeKind::Name, m_program.keepName (transaction->name));
                    Node* asked =
                        makeNode (node, NodeKind::Call, "(",
                                  {makeNode (node, NodeKind::Member, "isSuccessful", {object})});
                    infer (asked, nullptr);
                    Node* choice = makeNode (node, NodeKind::If, "if", {asked, changes});
                    choice->isAdded = true;
                    addChild (node, choice);
                }
                m_scopes.pop_back ();
                m_completed[transaction] = std::move (completed);
            }

            ////////////////////////////////////////////////////////////////////
            // Tasks
            ////////////////////////////////////////////////////////////////////

            /** A 'tasks' block. */
            struct Group
            {
                int context;        // the one of the block
                int block;          // its number
                std::size_t scopes; // how many are around it
            };

            /** What is known about a task that has a name. */
            struct Started
            {
                Group group;
                bool canChange; // something that it was given
            };

            const Group* m_group = nullptr;         // the innermost block around a statement
            std::map<const Symbol*, int> m_blockOf; // where each variable is declared
            std::map<const Symbol*, Started> m_started;

            bool
            isTaskName (const Node* node)
            {
                const Symbol* found = node->kind == NodeKind::TypeName && node->bound == nullptr &&
                                              node->lexeme.text == TASK_NAME
                                          ? findClass (node, TASK_NAME)
                                          : nullptr;
                return found != nullptr &&
                       found->name == std::string (SYSTEM_MODULE) + ":" + TASK_NAME;
            }

            /** The result that a type such as 'Task<int64>' names. */
            const Type*
            resolveTask (Node* node)
            {
                if (!isTaskName (node))
                {
                    fail (node, "wrong-task",
                          "what 'start' gives is a 'Task' from the module 'system', as in "
                          "'const Task<int64> sum = start Main.sum (values)'");
                }
                Node* result = node->firstChild;
                if (result == nullptr || result->next != nullptr || !isTypeNode (result))
                {
                    fail (node, "wrong-task",
                          "write what the function returns, as in 'Task<int64>' or "
                          "'Task<void>'");
                }
                bool isVoid = result->lexeme.text == "void" && result->kind == NodeKind::TypeName;
                return m_program.getTask (isVoid ? m_nothing : resolveType (result));
            }

            /** The variable for a task. */
            void
            checkTask (Node* node)
            {
                Node* start = node->lastChild;
                try
                {
                    const Type* type = resolveTask (node->firstChild);
                    if (start->kind != NodeKind::Start)
                    {
                        fail (start, "wrong-task",
                              "only 'start' makes a task, as in 'start Main.sum (values)'");
                    }
                    checkStart (start);
                    if (start->type != type)
                    {
                        fail (start, "wrong-type",
                              "expected " + type->name + ", but this is " + start->type->name);
                    }
                    if (!node->isConst)
                    {
                        fail (node, "wrong-task", "nobody can change a 'Task', so write 'const'");
                    }
                }
                catch (const Mistake&)
                {
                    addVariable (node, nullptr, !node->isConst, 0);
                    throw;
                }
                Symbol* symbol = addVariable (node, start->type, false, STATIC_REGION);
                m_started[symbol] = Started{*m_group, canChangeArgument (start->firstChild)};
            }

            /** Whether a function gets something of the caller that it can change. */
            static bool
            canChangeArgument (const Node* call)
            {
                const Node* child = call->firstChild->next;
                for (const Symbol* parameter : call->symbol->parameters)
                {
                    if (parameter->isMutable && getRoot (valueOf (child)) != nullptr)
                    {
                        return true;
                    }
                    child = child->next;
                }
                return false;
            }

            /**
             * A call that runs at the same time. What it refers to has to be there until the end of
             * the block, and its result goes to whoever has started it.
             */
            void
            checkStart (Node* node)
            {
                Node* call = node->firstChild;
                if (m_group == nullptr)
                {
                    fail (node, "wrong-task",
                          "a task needs a 'tasks' block around it, which waits for its end");
                }
                if (m_context != m_group->context)
                {
                    fail (node, "wrong-task",
                          "a task can run for longer than the memory of the '@context' or "
                          "'transaction' block around it, so start it outside of that");
                }
                const Type* type = infer (call, nullptr);
                if (call->kind != NodeKind::Call || call->symbol->kind != SymbolKind::Function)
                {
                    fail (node, "wrong-task", "only a call of a function of a class can be a task");
                }
                if (const Node* sent = getSent (call))
                {
                    fail (sent, "wrong-task",
                          "a task cannot hand over what others have, so send '" +
                              sent->symbol->name + "' without 'start'");
                }
                const std::string& name = call->symbol->name;
                if (call->symbol->isReference || holdsReferences (type))
                {
                    fail (node, "wrong-task",
                          "the result of '" + name +
                              "' refers to something else, so it cannot be that of a task");
                }
                if (holdsContext (type) && !isContextType (type))
                {
                    requireNoException (node, type);
                }
                if (isReleasable (type))
                {
                    fail (node, "wrong-task",
                          "'" + name +
                              "' returns something that has to be released, and nobody "
                              "would do that if its task is stopped");
                }
                if (holdsLinks (type) && !isContextType (type))
                {
                    fail (node, "wrong-task",
                          "'" + name +
                              "' returns a link, which cannot leave its task; let it put "
                              "the link into the context");
                }
                const Node* child = call->firstChild->next;
                for (const Symbol* parameter : call->symbol->parameters)
                {
                    checkGiven (valueOf (child), parameter);
                    child = child->next;
                }
                lend (call);
                call->isStarted = true;
                node->type = m_program.getTask (type);
                node->context = m_context;
            }

            /** Marks what is declared in the block itself, which has to be there until the end. */
            void
            lend (const Node* node)
            {
                if (node->kind == NodeKind::Name && node->symbol != nullptr)
                {
                    auto block = m_blockOf.find (node->symbol);
                    if (block != m_blockOf.end () && block->second == m_group->block)
                    {
                        const_cast<Symbol*> (node->symbol)->isLent = true;
                    }
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    lend (child);
                }
            }

            void
            checkGiven (const Node* value, const Symbol* parameter)
            {
                if (isPlain (parameter->type) && !holdsPointers (parameter->type) &&
                    !parameter->isMutable)
                {
                    return; // a copy
                }
                if (isHandedOut (value))
                {
                    fail (value, "still-used",
                          "a part that a function hands out so that it can change is only "
                          "used in this statement, and the task runs for longer");
                }
                const Node* place = value;
                while (isSliceCall (place))
                {
                    place = valueOf (place->firstChild->next);
                }
                const Node* root = getRoot (place);
                if (root == nullptr)
                {
                    if (holdsReferences (value->type))
                    {
                        fail (value, "wrong-task",
                              "this refers to something else, so give it a name first, "
                              "directly in the 'tasks' block or outside of it");
                    }
                    requireNoAlias (value, parameter->type);
                    return;
                }
                if (root->symbol->kind == SymbolKind::Constant)
                {
                    return;
                }
                if (root->symbol->maker != nullptr && root->symbol->isMutable)
                {
                    fail (value, "wrong-task",
                          "a task cannot use the singleton '" + root->symbol->type->name +
                              "', which can change");
                }
                auto block = m_blockOf.find (root->symbol);
                if (block != m_blockOf.end () && block->second > m_group->block)
                {
                    fail (value, "lives-longer",
                          "the task can run for longer than '" + root->symbol->name +
                              "' exists, so declare it directly in the 'tasks' block, or use "
                              "'copy'");
                }
            }

            /** 'left.get ()', which waits for a task and takes its result, or 'left.stop ()'. */
            const Type*
            inferGet (Node* node, Node* callee, Symbol* task)
            {
                std::string_view name = callee->lexeme.text;
                const bool isStop = name == "stop";
                if (name != "get" && !isStop)
                {
                    fail (callee, "wrong-task",
                          "a task has no '" + std::string (name) +
                              "'; 'get ()' waits for its result, and 'stop ()' asks it to "
                              "stop");
                }
                if (callee->next != nullptr)
                {
                    fail (callee->next, "wrong-arguments",
                          "'" + std::string (name) + "' takes no arguments");
                }
                if (m_quantifiers > 0 || m_inInvariant)
                {
                    fail (node, "wrong-task",
                          "a condition of 'forall', 'exists' or 'invariant' can run many times "
                          "or never, and each task has one 'get ()'; give the result a name "
                          "first");
                }
                if (isStop)
                {
                    node->kind = NodeKind::Stop;
                    node->symbol = task;
                    node->firstChild = nullptr;
                    node->lastChild = nullptr;
                    return m_nothing;
                }
                const Started& started = m_started.at (task);
                if (started.canChange && m_catching > started.group.scopes)
                {
                    fail (node, "catches-errors",
                          "this block catches errors, and '" + task->name +
                              "' can change something from outside: an error could stop it "
                              "halfway");
                }
                node->kind = NodeKind::Get;
                node->symbol = task;
                node->firstChild = nullptr;
                node->lastChild = nullptr;
                node->context = started.group.context; // the memory of the task goes with it
                return task->type->element;
            }

            /**
             * Turns a 'tasks' block into an '@context' block with a 'try' in it, whose 'finally'
             * waits for the tasks. So nothing after this has to know another block.
             */
            bool
            checkTasks (Node* node)
            {
                Node* body = node->firstChild;
                Node* limit = std::exchange (body->next, nullptr);
                if (limit != nullptr && !limit->isAdded)
                {
                    return checkLimit (node, body, limit);
                }
                Node* join = makeNode (node, NodeKind::Join, "");
                if (limit != nullptr)
                {
                    infer (limit, nullptr);
                    addChild (join, limit);
                }
                Node* waiting = makeReleasing (node, body, {join});
                node->kind = NodeKind::Block;
                node->firstChild = nullptr;
                node->lastChild = nullptr;
                addChild (node, makeNode (node, NodeKind::Annotations, "",
                                          {makeNode (node, NodeKind::Annotation, "context")}));
                addChild (node, waiting);
                ++m_context;
                m_blocks.push_back (++m_blockCount);
                Group group{m_context, m_blocks.back (), m_scopes.size ()};
                const Group* outer = std::exchange (m_group, &group);
                bool ends = checkStatements (body, body->firstChild);
                m_group = outer;
                m_blocks.pop_back ();
                --m_context;
                addCarried (m_carried);
                return ends;
            }

            /**
             * 'tasks within ...' has a 'try' around it that nobody wrote. When the time is over,
             * the end of the inner block throws an error that only this one catches, and it makes
             * an exception of it. So all rules for a block that an error can stop halfway hold.
             */
            bool
            checkLimit (Node* node, Node* body, Node* limit)
            {
                m_usesLimit = true;
                // the depth of the block is enough to tell it from those around this, and changes
                // nothing in other functions, whose C++ and proofs are kept
                const std::string_view name =
                    m_program.keepName ("limit_" + std::to_string (m_scopes.size ()));
                Node* length =
                    makeNode (limit, NodeKind::Let, name,
                              {makeType (limit, getSystemClass (DURATION_NAME)->type), limit});
                length->isConst = true;
                length->isAdded = true;
                Node* used = makeNode (limit, NodeKind::Name, name);
                used->isAdded = true;
                Node* tasks = makeNode (node, NodeKind::Tasks, "tasks", {body, used});

                Node* text =
                    makeNode (node, NodeKind::String, "\"the time of this block is over\"");
                Node* made = makeNode (
                    node, NodeKind::Call, "(",
                    {makeType (node, getSystemClass (TIMEOUT_EXCEPTION_NAME)->type), text});
                Node* thrown = makeNode (node, NodeKind::Throw, "throw", {made});
                thrown->isAdded = true;
                Node* handler =
                    makeNode (node, NodeKind::Catch, "",
                              {makeType (node, getSystemClass (TIMEOUT_ERROR_NAME)->type),
                               makeNode (node, NodeKind::Block, "{", {thrown})});
                handler->isAdded = true;
                Node* around = makeNode (node, NodeKind::Try, "try",
                                         {makeNode (node, NodeKind::Block, "{", {tasks}), handler});
                around->isAdded = true;
                node->kind = NodeKind::Block;
                node->firstChild = nullptr;
                node->lastChild = nullptr;
                addChild (node, makeNode (node, NodeKind::Annotations, ""));
                addChild (node, length);
                addChild (node, around);
                return checkInnerBlock (node);
            }

            ////////////////////////////////////////////////////////////////////
            // Locks
            ////////////////////////////////////////////////////////////////////

            /**
             * Turns a 'synchronized' block into a block with a variable for the Context<T> that it
             * takes, and an
             * '@context' block for it with a name for its content. So all rules for contexts hold
             * for it, and nothing gets out without a 'copy'. What is in there is new for each
             * block, since others can have changed it. A 'when' is a small block of its own before
             * that, and looks at the object without being able to change it. With more than one
             * object, each has such a variable, and there is no '@context' block.
             */
            bool
            checkLock (Node* node)
            {
                Node* body = node->firstChild->next;
                Node* when = body->next;
                std::vector<Lock> locks;
                for (Node* part = node->firstChild->firstChild; part != nullptr; part = part->next)
                {
                    locks.push_back (resolveLock (part, node, locks));
                }
                body->next = nullptr;

                Node* waiting = nullptr;
                if (when != nullptr)
                {
                    requireLook (when->firstChild, locks);
                    for (const Lock& lock : locks)
                    {
                        if (isVersion (lock.taken->lastChild) &&
                            hasName (when->firstChild, lock.name))
                        {
                            fail (lock.place, "unneeded-const",
                                  "who only reads a 'PublishedContext' never waits, so "
                                  "there is no 'when'; leave out 'const' to wait for a "
                                  "change");
                        }
                    }
                    waiting = makeNode (when, NodeKind::Block, "{",
                                        {makeNode (when, NodeKind::Annotations, "")});
                    waiting->isAdded = true;
                    for (const Lock& lock : locks)
                    {
                        if (!lock.isWhole && hasName (when->firstChild, lock.name))
                        {
                            addChild (waiting, makeContentLet (lock, false));
                        }
                    }
                    when->isAdded = true;
                    addChild (waiting, when);
                }
                // there is only one current context, so with more than one lock it stays as it was
                Node* marks = makeNode (node, NodeKind::Annotations, "");
                if (locks.size () == 1 && !locks.front ().taken->isConst)
                {
                    addChild (marks, makeNode (node, NodeKind::Annotation, "context",
                                               {makeNode (node, NodeKind::Name,
                                                          locks.front ().taken->lexeme.text)}));
                }
                Node* inner = makeNode (node, NodeKind::Block, "{", {marks});
                for (const Lock& lock : locks)
                {
                    if (!lock.isWhole)
                    {
                        addChild (inner, makeContentLet (lock, !lock.taken->isConst));
                    }
                }
                for (Node* statement = body->firstChild; statement != nullptr;)
                {
                    Node* next = std::exchange (statement->next, nullptr);
                    addChild (inner, statement);
                    statement = next;
                }
                node->kind = NodeKind::Block;
                node->firstChild = nullptr;
                node->lastChild = nullptr;
                addChild (node, makeNode (node, NodeKind::Annotations, ""));
                for (const Lock& lock : locks)
                {
                    addChild (node, lock.taken);
                }
                if (waiting != nullptr)
                {
                    addChild (node, waiting);
                }
                addChild (node, inner);
                return checkInnerBlock (node);
            }

            /** Whether two places are the same for sure. The program finds the others. */
            static bool
            isSameObject (const Node* left, const Node* right)
            {
                if (left->kind == NodeKind::Member && right->kind == NodeKind::Member)
                {
                    const Symbol* field = getField (left);
                    return field != nullptr && field == getField (right) &&
                           isSameObject (left->firstChild, right->firstChild);
                }
                return left->kind == NodeKind::Name && right->kind == NodeKind::Name &&
                       left->symbol != nullptr && left->symbol == right->symbol;
            }

            /** One of the objects that a 'synchronized' block takes. */
            struct Lock
            {
                std::string name;
                Node* place;         // where the name is
                Node* written;       // its type
                const Type* content; // of what is in the context
                bool isWhole;        // whether the name is for the whole context
                Node* taken;         // what declares the context
            };

            Lock
            resolveLock (Node* part, Node* node, const std::vector<Lock>& others)
            {
                Node* written = part->firstChild;
                Node* name = written->next;
                Node* shared = name->next;
                const std::string text (name->lexeme.text);
                written->next = nullptr;
                name->next = nullptr;
                const Type* type = infer (shared, nullptr);
                m_known.insert (shared);
                if (!isSharedType (type))
                {
                    fail (shared, "wrong-lock",
                          "only a 'SharedContext' or a context such as 'ReadWriteContext' "
                          "can be locked, "
                          "and this is " +
                              type->name);
                }
                if (getRoot (shared) == nullptr)
                {
                    fail (shared, "wrong-lock",
                          "nobody else has this object, so there is nothing to lock; give "
                          "it a name first");
                }
                bool isTaken = find (text) != nullptr;
                for (const Lock& other : others)
                {
                    isTaken = isTaken || other.name == text;
                    if (isSameObject (other.taken->lastChild->firstChild, shared))
                    {
                        fail (shared, "wrong-lock",
                              "this is the same object as '" + other.name +
                                  "', and each object is locked once");
                    }
                }
                if (isTaken)
                {
                    fail (name, "name-taken",
                          "there is already something named '" + text + "'; choose another name");
                }
                const Type* context = type->symbol->fields.front ()->type;
                const Type* content = context->symbol->fields.front ()->type;
                const Type* declared = resolveType (written);
                if (declared != context && declared != content)
                {
                    fail (written, "wrong-type",
                          "expected " + content->name + " or " + context->name + ", but this is " +
                              declared->name);
                }
                const bool isWhole = declared == context;
                const std::string_view kept =
                    isWhole ? name->lexeme.text : m_program.keepName ("locked_" + text);
                Node* taken = makeNode (
                    isWhole ? name : node, NodeKind::Let, kept,
                    {makeType (node, context), makeNode (shared, NodeKind::Locked, "", {shared})});
                taken->isConst = part->isConst;
                taken->lastChild->isConst = part->isConst;
                taken->isAdded = true;
                return Lock{text, name, written, content, isWhole, taken};
            }

            /** What a 'when' waits for has to be something that others can change meanwhile. */
            void
            requireLook (const Node* condition, const std::vector<Lock>& locks)
            {
                for (const Lock& lock : locks)
                {
                    if (hasName (condition, lock.name))
                    {
                        return;
                    }
                }
                fail (condition, "wrong-lock",
                      "this does not look at '" + locks.front ().name +
                          (locks.size () == 1 ? "'" : "' or another locked object") +
                          ", so nobody can change what it waits for");
            }

            /** The name of what is in a context that a 'synchronized' block has taken. */
            Node*
            makeContentLet (const Lock& lock, bool isMutable)
            {
                Node* name = lock.place;
                Node* get = makeNode (
                    name, NodeKind::Call, "(",
                    {makeNode (name, NodeKind::Member,
                               isMutable ? "getMutableContent" : "getContent",
                               {makeNode (name, NodeKind::Name, lock.taken->lexeme.text)})});
                Node* let = makeNode (name, NodeKind::Let, name->lexeme.text,
                                      {makeType (lock.written, lock.content), get});
                let->isConst = !isMutable;
                let->isAdded = true;
                if (isMutable)
                {
                    m_steps[let] = get;
                }
                return let;
            }

            /** Whether some code has a name in it. Nothing else can have the same one. */
            static bool
            hasName (const Node* node, const std::string& name)
            {
                if (node->kind == NodeKind::Name && node->lexeme.text == name)
                {
                    return true;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (hasName (child, name))
                    {
                        return true;
                    }
                }
                return false;
            }

            /** The context that a 'synchronized' block has taken. It belongs to nobody here. */
            void
            checkLocked (Node* node)
            {
                const Type* type = resolveType (node->firstChild);
                node->lastChild->type = type;
                infer (node->lastChild->firstChild, nullptr);
                Symbol* context = addVariable (node, type, !node->isConst, m_context);
                context->isElement = true;
                if (!node->isConst && node->lexeme.text.find ('_') == std::string_view::npos)
                {
                    m_locals.push_back (context); // somebody wrote it, so it has to change
                }
            }

            // how many scopes are around the innermost block whose errors are caught, or 0
            std::size_t m_catching = 0;
            bool m_isLimited = false; // whether that block is a 'tasks within ...'

            /** The class of what a 'catch' is for: an exception, or the one for errors. */
            Symbol*
            resolveCaught (Node* name)
            {
                const Type* type = resolveType (name);
                return isErrorType (type) ? type->symbol : resolveException (name);
            }

            /** Whether a variable is in one of the innermost scopes, from one on. */
            bool
            isDeclaredSince (std::size_t scope, const Symbol* symbol) const
            {
                for (std::size_t i = scope; i < m_scopes.size (); ++i)
                {
                    auto found = m_scopes[i].find (symbol->name);
                    if (found != m_scopes[i].end () && found->second == symbol)
                    {
                        return true;
                    }
                }
                return false;
            }

            /**
             * After an error, nobody knows how far a block came. So it cannot change anything that
             * is still there then, but for singletons.
             */
            void
            requireInside (const Node* place, const Symbol* symbol)
            {
                if (m_firstPart != 0 && m_isReserve)
                {
                    return; // the elements and the length stay the same
                }
                if (m_firstPart != 0 && symbol->maker != nullptr)
                {
                    fail (place, "wrong-transaction",
                          "a 'transaction' only reads what is outside, so it cannot change "
                          "the singleton '" +
                              symbol->type->name + "'");
                }
                if (symbol->maker != nullptr)
                {
                    return;
                }
                std::string what = symbol->name == "this" ? "the object" : "'" + symbol->name + "'";
                if (m_parallel.scope != 0 && !isDeclaredSince (m_parallel.scope, symbol))
                {
                    fail (place, "parallel-loop",
                          "the rounds of a '@parallel' loop run at the same time, so they "
                          "cannot change " +
                              what + " from outside");
                }
                if (m_catching == 0 || isDeclaredSince (m_catching, symbol))
                {
                    return;
                }
                if (m_firstPart == m_catching)
                {
                    fail (place, "wrong-transaction",
                          "a 'transaction' only reads what is outside, so it cannot change " +
                              what + "; change a copy, and set variables in 'complete'");
                }
                if (m_isLimited)
                {
                    fail (place, "catches-errors",
                          "this block stops halfway when its time is over, so it cannot "
                          "change " +
                              what + " from outside; use 'return' to get a result out");
                }
                fail (place, "catches-errors",
                      "this block catches errors, so it cannot change " + what +
                          " from outside: an error could stop it halfway");
            }

            bool
            checkTry (Node* node)
            {
                Node* body = node->firstChild;
                std::size_t returned = m_returned.size ();
                std::set<Symbol*> caught;
                std::size_t catching = m_catching;
                const bool isLimited = m_isLimited;
                for (Node* child = body->next; child != nullptr; child = child->next)
                {
                    if (child->kind == NodeKind::Catch)
                    {
                        Node* name = child->firstChild;
                        attempt ([&] { name->symbol = resolveCaught (name); });
                        if (catchesErrors (child))
                        {
                            m_catching = m_scopes.size ();
                            m_isLimited = getErrorKinds (name->symbol) == TIMEOUT_ERROR;
                        }
                    }
                }
                bool ends = checkBlock (body, body->firstChild);
                Carried carried = m_carried;
                Carried cleaned; // in the 'finally', which each path takes
                m_catching = catching;
                m_isLimited = isLimited;
                for (Node* child = body->next; child != nullptr; child = child->next)
                {
                    if (child->kind == NodeKind::Finally)
                    {
                        Node* cleanup = child->firstChild;
                        bool inFinally = m_inFinally;
                        int loopDepth = m_loopDepth;
                        int switchDepth = m_switchDepth;
                        m_switchDepth = 0;
                        m_inFinally = true;
                        m_loopDepth = 0;
                        checkBlock (cleanup, cleanup->firstChild);
                        cleaned = m_carried;
                        m_inFinally = inFinally;
                        m_loopDepth = loopDepth;
                        m_switchDepth = switchDepth;
                        for (std::size_t i = returned; i < m_returned.size (); ++i)
                        {
                            const auto& [value, symbol] = m_returned[i];
                            if (holdsContext (value->type) && uses (cleanup, symbol))
                            {
                                report (value, "handed-over",
                                        "the 'finally' block uses '" + symbol->name +
                                            "' after it is handed over");
                            }
                            else if (changes (cleanup, symbol))
                            {
                                report (value, "missing-copy",
                                        "the 'finally' block changes '" + symbol->name +
                                            (isReleasable (value->type)
                                                 ? "' after it is handed over"
                                                 : "' after it is returned; use 'copy'"));
                            }
                        }
                        continue;
                    }
                    Node* exception = child->firstChild;
                    if (exception->symbol == nullptr)
                    {
                        throw Mistake (); // that is reported above
                    }
                    for (const Symbol* other : caught)
                    {
                        if (isA (exception->symbol, other))
                        {
                            fail (exception, "never-thrown",
                                  "'" + exception->symbol->name + "' is already caught above" +
                                      (exception->symbol == other
                                           ? ""
                                           : ", since it inherits from '" + other->name + "'"));
                        }
                    }
                    caught.insert (exception->symbol);
                    m_scopes.emplace_back ();
                    m_blocks.push_back (++m_blockCount);
                    m_caught.push_back (nullptr);
                    if (!child->lexeme.text.empty ())
                    {
                        attempt (
                            [&]
                            {
                                // the text of an error is made here
                                m_caught.back () = addVariable (
                                    child, exception->symbol->type, false,
                                    exception->symbol->isException ? STATIC_REGION : m_context);
                            });
                    }
                    Node* handler = exception->next;
                    child->alwaysLeaves = checkBlock (handler, handler->firstChild);
                    ends = child->alwaysLeaves && ends;
                    meet (carried, m_carried);
                    m_caught.pop_back ();
                    m_blocks.pop_back ();
                    m_scopes.pop_back ();
                }
                addCarried (carried);
                addCarried (cleaned);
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
                const NamedBlock* outer = m_namedBlock;
                if (const Node* name = getNamedContext (node))
                {
                    m_namedBlocks.push_back (NamedBlock{outer, m_context, name, symbolOf (name)});
                    m_namedBlock = &m_namedBlocks.back ();
                }
                bool ends = checkBlock (node, annotations->next);
                m_namedBlock = outer;
                m_context -= hasContext;
                addCarried (m_carried);
                return ends;
            }

            ////////////////////////////////////////////////////////////////////
            // Memory: regions, copies and changes
            ////////////////////////////////////////////////////////////////////

            const Symbol* m_target = nullptr; // what is assigned to, or nothing for a return
            bool m_hasTarget = false;
            const Node* m_targetArray = nullptr; // what gets the value as an element

            /** The region of what is in a context with a name. It can go sooner than all others. */
            static constexpr int INSIDE_REGION = 1000000;

            /**
             * The Context<T> that a place is in: a variable, a field, or what a function hands out
             * if that can be in a context of its object. Then nobody knows in which one.
             */
            const Node*
            findHome (const Node* place) const
            {
                while (place != nullptr)
                {
                    if (getRoot (place) == nullptr)
                    {
                        return nullptr;
                    }
                    place = valueOf (place);
                    for (; place->kind != NodeKind::Name; place = getOuterPlace (place))
                    {
                        if (isContextType (place->type) ||
                            (isReferenceCall (place) && findInside (place) != nullptr))
                        {
                            return place;
                        }
                    }
                    if (isContextType (place->type))
                    {
                        return place;
                    }
                    place = place->symbol->source;
                }
                return nullptr;
            }

            /** Checks that a 'copy' can find its way into the context that it goes to. */
            void
            requireKnownHome (const Node* place, const Node* home, const Type* type)
            {
                if (home != nullptr && !isContextType (home->type) && holdsPointers (type))
                {
                    fail (place, "wrong-context",
                          "'" + home->symbol->name +
                              "' does not tell in which context this is, so nothing with a "
                              "text or an array can be put into it; do that in a function "
                              "of the object");
                }
            }

            /**
             * Whether an object that a link leads to can have a part of a type. Each link gets its
             * type where somebody writes it, such as at the variable for the result of 'add'.
             */
            bool
            canBeLinked (const Type* part) const
            {
                if (!m_isLinkedKnown)
                {
                    m_isLinkedKnown = true;
                    for (const SyntaxTree* tree : m_program.getTrees ())
                    {
                        if (tree->getName () != std::string (SYSTEM_MODULE) + ":" + CONTEXT_NAME)
                        {
                            findLinked (tree->getRoot ());
                        }
                    }
                }
                std::set<const Type*> seen;
                return m_isAnyLinked ||
                       std::any_of (m_linked.begin (), m_linked.end (),
                                    [&] (const Type* type) { return canHave (type, part, seen); });
            }

            static bool
            isLinkClass (const Symbol* symbol)
            {
                return symbol != nullptr &&
                       symbol->name == std::string (SYSTEM_MODULE) + ":" + LINK_NAME;
            }

            /** Whether all in a written type is a class or a basic type, and no parameter. */
            bool
            namesAll (const Node* node) const
            {
                if (node->kind != NodeKind::TypeName)
                {
                    return false;
                }
                const Symbol* symbol =
                    const_cast<TypeChecker*> (this)->findClass (node, node->lexeme.text);
                if (symbol == nullptr)
                {
                    return m_program.getBasicType (node->lexeme.text) != nullptr;
                }
                const Node* parameter =
                    symbol->isTemplate ? getTemplate (symbol->node)->firstChild : nullptr;
                const Node* child = node->firstChild;
                for (; child != nullptr && parameter != nullptr; child = child->next)
                {
                    if (!namesAll (child))
                    {
                        return false;
                    }
                    parameter = parameter->next;
                }
                return child == nullptr && parameter == nullptr;
            }

            void
            findLinked (const Node* node) const
            {
                TypeChecker& checker = *const_cast<TypeChecker*> (this);
                // an import can give it another name
                if (node->kind == NodeKind::TypeName && node->firstChild != nullptr &&
                    isLinkClass (checker.findClass (node, node->lexeme.text)))
                {
                    const Type* object =
                        namesAll (node->firstChild) ? checker.findType (node->firstChild) : nullptr;
                    if (object != nullptr)
                    {
                        m_linked.insert (object);
                    }
                    else
                    {
                        m_isAnyLinked = true; // in a template, whose types nobody knows here
                    }
                }
                if (node->declaredType != nullptr)
                {
                    findLinked (node->declaredType);
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    findLinked (child);
                }
            }

            mutable std::set<const Type*> m_linked;
            mutable bool m_isAnyLinked = false;
            mutable bool m_isLinkedKnown = false;

            /** A context of an object in which the part that its function hands out can be. */
            const Type*
            findInside (const Node* call) const
            {
                const Type* object = call->firstChild->next->type;
                return isContextType (object) ? nullptr : findContextWith (object, call->type);
            }

            const Type*
            findContextWith (const Type* type, const Type* part) const
            {
                if (isContextType (type))
                {
                    if (canBeLinked (part))
                    {
                        return type;
                    }
                    std::set<const Type*> seen;
                    return canHave (type->symbol->fields.front ()->type, part, seen) ? type
                                                                                     : nullptr;
                }
                if (!type->is (TypeKind::Class))
                {
                    return nullptr;
                }
                for (const Symbol* field : type->symbol->fields)
                {
                    const Type* found = findContextWith (field->type, part);
                    if (found != nullptr)
                    {
                        return found;
                    }
                }
                return nullptr;
            }

            /** Whether a value of a type can have one of another type in it, or is one. */
            static bool
            canHave (const Type* type, const Type* part, std::set<const Type*>& seen)
            {
                if (type == nullptr || !seen.insert (type).second)
                {
                    return false;
                }
                if (type == part || canHave (type->element, part, seen))
                {
                    return true;
                }
                if (!type->is (TypeKind::Class))
                {
                    return false;
                }
                const std::vector<Symbol*>& fields = type->symbol->fields;
                // what inherits from an open class can have anything
                return type->symbol->isOpen ||
                       std::any_of (fields.begin (), fields.end (), [&] (const Symbol* field)
                                    { return canHave (field->type, part, seen); });
            }

            /** Stands for each context that is no variable, with its path as the key. */
            std::map<std::vector<const void*>, Symbol*> m_homes;

            /** The variable with a context, or something that stands for the field. */
            const Symbol*
            symbolOf (const Node* home)
            {
                if (home->kind == NodeKind::Name)
                {
                    return home->symbol;
                }
                std::vector<const void*> key;
                const Node* place = home;
                for (; place->kind == NodeKind::Member; place = place->firstChild)
                {
                    key.push_back (getField (place));
                }
                // what a function hands out can be another one each time
                key.push_back (place->kind == NodeKind::Name
                                   ? static_cast<const void*> (place->symbol)
                                   : place);
                Symbol*& symbol = m_homes[key];
                if (symbol == nullptr)
                {
                    symbol = m_program.addSymbol (SymbolKind::Variable, describePlace (home),
                                                  const_cast<Node*> (home));
                    symbol->type = isContextType (home->type) ? home->type : findInside (home);
                }
                return symbol;
            }

            /** The same for a value, which can be new. */
            const Node*
            findHomeOfValue (const Node* value) const
            {
                value = valueOf (value);
                return getRoot (value) == nullptr ? nullptr : findHome (value);
            }

            int
            getEffectiveRegion (const Node* value)
            {
                return std::max (regionOf (value), originOf (value).getRegion ());
            }

            /** What a new object gets for a field, if only that field of it is used. */
            const Node*
            findGiven (const Node* member) const
            {
                const Node* object = member->firstChild;
                if (member->kind != NodeKind::Member || object->kind != NodeKind::Call ||
                    object->symbol->kind != SymbolKind::Class || isOpen (object->type))
                {
                    return nullptr;
                }
                const Node* child = object->firstChild->next;
                for (const Symbol* field : object->symbol->fields)
                {
                    if (field->name == member->lexeme.text)
                    {
                        return valueOf (child);
                    }
                    child = child->next;
                }
                return nullptr;
            }

            /** The innermost context whose memory a value can point into. */
            int
            regionOf (const Node* node)
            {
                if (!holdsPointers (node->type) && !node->type->is (TypeKind::Range))
                {
                    return STATIC_REGION;
                }
                if (isContextType (node->type))
                {
                    return STATIC_REGION;
                }
                if (findHomeOfValue (node) != nullptr)
                {
                    return INSIDE_REGION;
                }
                if (isFixed (node->type) && node->kind == NodeKind::Array)
                {
                    int region = STATIC_REGION;
                    for (const Node* child = node->firstChild; child != nullptr;
                         child = child->next)
                    {
                        region = std::max (region, regionOf (child));
                    }
                    return region;
                }
                if (isFixed (node->type) && node->kind == NodeKind::Call &&
                    node->symbol->kind == SymbolKind::Builtin && node->symbol->name == "array")
                {
                    return regionOf (node->lastChild);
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
                    {
                        const Node* part = findGiven (node);
                        return regionOf (part != nullptr ? part : node->firstChild);
                    }
                    case NodeKind::Conditional:
                        return std::max (regionOf (node->firstChild->next),
                                         regionOf (node->lastChild));
                    case NodeKind::Call:
                        if (node->symbol->kind == SymbolKind::Class)
                        {
                            int region = isOpen (node->type) ? node->context : STATIC_REGION;
                            for (const Node* child = node->firstChild->next; child != nullptr;
                                 child = child->next)
                            {
                                region = std::max (region, regionOf (valueOf (child)));
                            }
                            return region;
                        }
                        if (isMessage (node->symbol))
                        {
                            return STATIC_REGION; // it is always a literal
                        }
                        // a part of the object that the function belongs to
                        return isReferenceCall (node) || takesOut (node)
                                   ? regionOf (node->firstChild->next)
                                   : node->context;
                    default:
                        return node->context;
                }
            }

            /** Whether a function is the one that returns the message of an exception. */
            static bool
            isMessage (const Symbol* function)
            {
                return function->kind == SymbolKind::Function && function->node != nullptr &&
                       function->node->lexeme.text == "getMessage" &&
                       function->node->tree->getName () ==
                           std::string (SYSTEM_MODULE) + ":" + EXCEPTION_NAME;
            }

            static Node*
            valueOf (Node* node)
            {
                return node->kind == NodeKind::Argument ? node->firstChild : node;
            }

            static const Node*
            valueOf (const Node* node)
            {
                return levain::valueOf (node);
            }

            /**
             * The value of a 'const' field that an object takes over from a variable, or nothing.
             * It could still be a part of something else.
             */
            const Node*
            findMoved (const Node* node) const
            {
                if (!node->isMovedOut || node->kind != NodeKind::Name || node->symbol->isMutable)
                {
                    return nullptr;
                }
                auto found = m_values.find (node->symbol);
                return found == m_values.end () ? nullptr : valueOf (found->second);
            }

            /**
             * Whether a constructor makes this object. Then it has all of its arrays for itself,
             * since the variable 'this' of the constructor can change, and so needs that.
             */
            static bool
            isConstructed (const Node* node)
            {
                return node->kind == NodeKind::Call && node->symbol->node != nullptr &&
                       node->symbol->node->isConstructor;
            }

            /** Whether nothing else points to the slices of a value. */
            bool
            isFresh (const Node* node)
            {
                if (const Node* value = findMoved (node))
                {
                    return isFresh (value);
                }
                if (node->isMovedOut || isConstructed (node))
                {
                    return true;
                }
                if (node->kind == NodeKind::Name &&
                    (node->symbol->isOwner || holdsContext (node->symbol->type)))
                {
                    return true; // it is handed over
                }
                if (!holdsSlices (node->type) || node->kind == NodeKind::None ||
                    node->kind == NodeKind::Get)
                {
                    return true;
                }
                if (node->kind == NodeKind::Array)
                {
                    return areFresh (node, node->firstChild);
                }
                if (node->kind != NodeKind::Call)
                {
                    return false;
                }
                if (node->symbol->kind == SymbolKind::Class)
                {
                    return areFresh (node, node->firstChild->next);
                }
                if (hasOwnArrays (node->type) && !isReferenceCall (node))
                {
                    return true; // only what cannot change has other names, and is never returned
                }
                // what is taken out of an array was only in there
                return node->symbol->kind == SymbolKind::Builtin && !isSliceCall (node) &&
                       node->symbol->name != "visited";
            }

            /**
             * Whether changing a new value can change an array that something else has too. What is
             * in a 'const' field never changes, so it can be shared.
             */
            bool
            canChangeOthers (const Node* node)
            {
                node = valueOf (node);
                if (!hasChangingSlices (node->type) || isFresh (node))
                {
                    return false;
                }
                if (node->kind == NodeKind::Name)
                {
                    // the arrays of a variable that can change are its own
                    return (!node->symbol->isMutable && !node->symbol->isOwner) ||
                           node->symbol->isParameter;
                }
                bool isObject =
                    node->kind == NodeKind::Call && node->symbol->kind == SymbolKind::Class;
                if (!isObject && node->kind != NodeKind::Array)
                {
                    return true;
                }
                std::size_t position = 0;
                for (const Node* child = isObject ? node->firstChild->next : node->firstChild;
                     child != nullptr; child = child->next)
                {
                    const Symbol* field = isObject ? node->symbol->fields[position++] : nullptr;
                    bool isFixed = field != nullptr && (field->isReference || !field->isMutable);
                    if (!isFixed && canChangeOthers (child))
                    {
                        return true;
                    }
                }
                return false;
            }

            bool
            areFresh (const Node* whole, const Node* first)
            {
                std::size_t position = 0;
                for (const Node* node = first; node != nullptr; node = node->next)
                {
                    if (!isReferenceArgument (whole, position++) && !isFresh (valueOf (node)))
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
                if (const Node* value = findMoved (node))
                {
                    return findMutableSlices (value);
                }
                if (node->type == nullptr || !holdsSlices (node->type) || node->isMovedOut ||
                    isConstructed (node))
                {
                    return {};
                }
                if (node->kind == NodeKind::Name)
                {
                    if (node->symbol->source != nullptr &&
                        node->symbol->node->kind == NodeKind::Let)
                    {
                        return findMutableSlices (node->symbol->source);
                    }
                    // releasing it can change it too
                    return node->symbol->isMutable || node->symbol->isOwner
                               ? std::vector<const Symbol*>{node->symbol}
                               : std::vector<const Symbol*> ();
                }
                if (node->kind == NodeKind::Call && node->symbol->kind == SymbolKind::Builtin &&
                    !isSliceCall (node))
                {
                    return {};
                }
                if (node->kind == NodeKind::Call && hasOwnArrays (node->type) &&
                    !isReferenceCall (node))
                {
                    return {}; // such an object only has arrays of its own
                }
                const Node* root = getRoot (node);
                if (root != nullptr && isReferencePlace (node))
                {
                    return {root->symbol};
                }
                std::vector<const Symbol*> symbols;
                const Node* child = node->firstChild;
                if (node->kind == NodeKind::Call)
                {
                    child = child->next;
                }
                std::size_t position = 0;
                for (; child != nullptr; child = child->next)
                {
                    if (isReferenceArgument (node, position++))
                    {
                        continue; // the checker of references looks at these
                    }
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
                bool isChangingLoop = node->kind == NodeKind::For &&
                                      node->declaredType->kind == NodeKind::ReferenceType;
                if ((node->kind == NodeKind::Assign && isRootOf (first, symbol)) ||
                    (isChangingLoop && isRootOf (first->next, symbol)))
                {
                    return true;
                }
                if (node->kind == NodeKind::Call && node->symbol != nullptr)
                {
                    const Node* argument = first->next;
                    if (getChangedArray (node) != nullptr && isRootOf (argument, symbol))
                    {
                        return true;
                    }
                    bool isFunction = node->symbol->kind == SymbolKind::Function;
                    if (isFunction || node->symbol->kind == SymbolKind::Class)
                    {
                        for (const Symbol* parameter :
                             isFunction ? node->symbol->parameters : node->symbol->fields)
                        {
                            if (argument == nullptr)
                            {
                                break; // a mistake, which is reported already
                            }
                            bool canChange =
                                parameter->isMutable && (isFunction || parameter->isReference);
                            if (canChange && isRootOf (valueOf (argument), symbol))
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

            static bool
            isRootOf (const Node* place, const Symbol* symbol)
            {
                const Node* root = place == nullptr ? nullptr : getRoot (place);
                return root != nullptr && root->symbol == symbol;
            }

            static bool
            hasSlice (const Node* node)
            {
                if (findSlice (node) != nullptr)
                {
                    return true;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (hasSlice (child))
                    {
                        return true;
                    }
                }
                return false;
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
                    fail (value, "missing-copy",
                          "'" + symbol->name +
                              (symbol->isOwner && !symbol->isMutable
                                   ? "' changes when it is released, so another name for its "
                                     "elements is not allowed; use 'copy'"
                               : symbol->isMutable || !hasSlice (value)
                                   ? "' can change, so another name for its elements is not "
                                     "allowed; use 'copy'"
                                   : "' has these elements, and nothing else can keep a "
                                     "part of it; use 'copy'"));
                }
            }

            /** Whether an expression is a variable or what a function hands out, or a field of it.
             */
            static bool
            isPath (const Node* node)
            {
                while (node->kind == NodeKind::Member)
                {
                    node = node->firstChild;
                }
                return node->kind == NodeKind::Name || isHandedOut (node);
            }

            /**
             * Checks that a place can be assigned to, and returns its variable. A call that gets it
             * as its object can change less of it.
             */
            Symbol*
            requireMutable (const Node* place, const Node* call = nullptr)
            {
                if (m_isReleasing)
                {
                    return getRoot (place)->symbol; // 'const' is for what somebody writes
                }
                const Node* node = place;
                std::vector<const Symbol*> path;
                while (node->kind == NodeKind::Member || node->kind == NodeKind::Index ||
                       isReferenceCall (node))
                {
                    if (isReferenceCall (node))
                    {
                        if (!node->symbol->isMutable)
                        {
                            fail (place, "cannot-change",
                                  "'" + node->symbol->name +
                                      "' hands this out as 'const', "
                                      "so it cannot change");
                        }
                        node = node->firstChild->next;
                        continue;
                    }
                    if (node->kind == NodeKind::Index)
                    {
                        if (node->firstChild->type->is (TypeKind::Str))
                        {
                            fail (place, "cannot-change", "a text cannot change");
                        }
                        if (isSliceCall (node->firstChild))
                        {
                            fail (place, "cannot-change",
                                  "a part made with 'slice' is only for reading");
                        }
                    }
                    else if (!node->firstChild->type->is (TypeKind::Class))
                    {
                        fail (place, "cannot-change", "this cannot change");
                    }
                    else
                    {
                        const Symbol* field =
                            node->firstChild->type->symbol->findField (node->lexeme.text);
                        if (!field->isMutable)
                        {
                            fail (place, "cannot-change",
                                  "'" + field->name + "' cannot change, since it is 'const'");
                        }
                        path.push_back (field);
                    }
                    node = node->firstChild;
                }
                if (node->kind != NodeKind::Name || node->symbol->kind != SymbolKind::Variable)
                {
                    fail (place, "cannot-change", "this cannot change");
                }
                if (node->symbol->isCaptured)
                {
                    fail (place, "wrong-lambda",
                          "a lambda can use '" + node->symbol->name + "', but not change it");
                }
                if (isPartOfNew (node->symbol))
                {
                    fail (place, "wrong-constructor",
                          "nothing of the object can change before all of its fields have a value");
                }
                if (!node->symbol->isMutable)
                {
                    fail (place, "cannot-change",
                          node->symbol->name == "this"
                              ? "'" + m_function->name +
                                    "' cannot change its object, since "
                                    "it has 'const' after the ')'"
                              : "'" + node->symbol->name + "' cannot change, since it is 'const'");
                }
                requireOwnChange (place);
                // what only tests change is still 'const' in the program
                path.push_back (node->symbol);
                for (const Symbol* changed : path)
                {
                    if (!m_function->node->tree->isTest () || changed->node == nullptr ||
                        changed->node->tree->isTest ())
                    {
                        m_changed.insert (changed);
                    }
                }
                requireInside (place, node->symbol);
                const Node* part = findContextPart (place);
                if (part == nullptr && call != nullptr)
                {
                    part = findContextPart (call);
                }
                for (const Loop& loop : m_loops)
                {
                    const Symbol* field = getFirstField (place);
                    bool isOther = field != nullptr && loop.field != nullptr && field != loop.field;
                    // what links lead to is no part of the content, in whatever context
                    isOther = isOther || (part != nullptr && loop.part != nullptr &&
                                          isLinkedPart (part) != isLinkedPart (loop.part));
                    if (!isOther &&
                        (loop.values == node->symbol || isIn (loop.changes, node->symbol)))
                    {
                        fail (place, "wrong-loop",
                              "'" + node->symbol->name + "' cannot change in a loop over it");
                    }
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
                if (holds && condition->kind == NodeKind::Call)
                {
                    addCompleted (condition);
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
                if (right->kind == NodeKind::None && left->kind == NodeKind::Member)
                {
                    if (const Symbol* part = findPart (left))
                    {
                        m_present.insert (const_cast<Symbol*> (part));
                    }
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
                // an object stays what it is, also where only its base class is known
                if (isA (actual, type) ||
                    (type->is (TypeKind::Optional) && isA (actual, type->element)))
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
                const Type* wanted = type->is (TypeKind::Optional) ? type->element : type;
                if (wanted->is (TypeKind::Class) && wanted->symbol->isInterface &&
                    actual->is (TypeKind::Class) && hasInterface (actual->symbol, wanted->symbol))
                {
                    message += ", which only has it with '@implements'; write '" + wanted->name +
                               "' after the ':' of the class";
                }
                if (type->is (TypeKind::Int) &&
                    (actual->is (TypeKind::Int) || actual->is (TypeKind::Float)))
                {
                    message += "; convert it with '" + type->name + " (...)'";
                }
                if (type->is (TypeKind::Float) &&
                    (actual->is (TypeKind::Int) || actual->is (TypeKind::Float)))
                {
                    message += "; convert it with '" + type->name + " (...)'";
                }
                if (actual->is (TypeKind::Slice) && type->is (TypeKind::Slice) &&
                    actual->element == type->element && !isFixed (type))
                {
                    message += type->isCapped ? "; make one with 'array (max: ...)', and add the "
                                                "elements with 'appendAll'"
                                              : "; 'slice' gives a part of it for reading";
                }
                if (actual->is (TypeKind::Optional) && actual->element == type)
                {
                    fail (node, "may-be-null", message + "; check that it is not null first");
                }
                fail (node, "wrong-type", message);
            }

            std::set<const Node*> m_known; // expressions that move after they got their types

            /** Finds the type of an expression. The hint gives a literal its type. */
            const Type*
            infer (Node* node, const Type* hint)
            {
                if (m_known.count (node) != 0)
                {
                    return node->type;
                }
                node->context = m_context;
                if (m_namedBlock != nullptr)
                {
                    m_blocksOfNodes[node] = m_namedBlock;
                }
                if (node->kind == NodeKind::Call && node->symbol == m_builtins["memoryWaitFirst"])
                {
                    // the queues have their types, and the limit is declared in front of it
                    for (Node* part = node->firstChild->next; part != nullptr; part = part->next)
                    {
                        infer (part, nullptr);
                    }
                    node->type = m_program.getBasicType ("int64");
                    return node->type;
                }
                // what only works on a value does not take it to the place of the result
                struct Reset
                {
                    bool& hasTarget;
                    bool before;

                    ~Reset ()
                    {
                        hasTarget = before;
                    }
                } reset{m_hasTarget, m_hasTarget};
                m_hasTarget = m_hasTarget && handsOn (node);
                node->type = inferKind (node, hint);
                return node->type;
            }

            /** Whether a 'copy' in an expression goes where the value of the expression goes. */
            static bool
            handsOn (const Node* node)
            {
                if (node->kind != NodeKind::Call)
                {
                    return node->kind == NodeKind::Conditional || node->kind == NodeKind::Array;
                }
                const Node* callee = node->firstChild;
                return callee->kind == NodeKind::TypeName ||
                       (callee->kind == NodeKind::Name &&
                        (callee->lexeme.text == "copy" || callee->lexeme.text == "array"));
            }

            const Type*
            inferKind (Node* node, const Type* hint)
            {
                if (node->kind == NodeKind::Conditional)
                {
                    return inferConditional (node, hint);
                }
                if (hint != nullptr && hint->is (TypeKind::Optional) &&
                    node->kind != NodeKind::None && node->kind != NodeKind::Name)
                {
                    hint = hint->element;
                }
                switch (node->kind)
                {
                    case NodeKind::MustRelease:
                        return node->type;
                    case NodeKind::Number:
                        return inferNumber (node, hint, false);
                    case NodeKind::Character:
                        return inferCharacter (node, hint);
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
                    case NodeKind::ForAll:
                    case NodeKind::Exists:
                        return inferQuantifier (node);
                    case NodeKind::Call:
                        return inferCall (node, hint);
                    case NodeKind::Get:
                    case NodeKind::Stop:
                        return node->type;
                    case NodeKind::TypeName:
                        fail (node, "not-a-value",
                              "'" + describeType (node, findType (node)) +
                                  "' is a type, and not a value");
                    case NodeKind::Lambda:
                        fail (node, "not-a-value",
                              "a lambda cannot be stored; it is only an argument for a "
                              "parameter that is a function");
                    case NodeKind::Size:
                        fail (node, "wrong-context", "a size can only be the limit of a context");
                    case NodeKind::Duration:
                        fail (node, "wrong-test", "a time can only be the limit of a test");
                    default:
                        fail (node, "not-a-value", "this is not a value");
                }
            }

            static bool
            isShift (std::string_view op)
            {
                return op == "<<" || op == ">>";
            }

            static bool
            isLiteral (const Node* node)
            {
                if (node->kind == NodeKind::Number || node->kind == NodeKind::Character)
                {
                    return true;
                }
                if (node->kind == NodeKind::Unary)
                {
                    return isLiteral (node->firstChild);
                }
                if (node->kind == NodeKind::Binary && isShift (node->lexeme.text))
                {
                    return isLiteral (node->firstChild); // the other side can have any type
                }
                if (node->kind == NodeKind::Conditional)
                {
                    return isLiteral (node->firstChild->next) && isLiteral (node->lastChild);
                }
                return node->kind == NodeKind::Binary && isLiteral (node->firstChild) &&
                       isLiteral (node->lastChild);
            }

            /** Where a byte is expected, a character is one, if it has only one in UTF-8. */
            const Type*
            inferCharacter (const Node* node, const Type* hint)
            {
                if (hint == nullptr || !hint->is (TypeKind::Int) || hint->isSigned ||
                    hint->bits != 8)
                {
                    return m_char;
                }
                if (*getCharacter (node->lexeme.text) >= 0x80)
                {
                    fail (node, "number-too-large",
                          std::string (node->lexeme.text) +
                              " has several bytes in UTF-8, so it does not fit into uint8");
                }
                return hint;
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
                        fail (node, "wrong-type", "a hexadecimal number is an integer");
                    }
                    const Type* type = hint != nullptr && hint->is (TypeKind::Float) ? hint : m_f64;
                    bool fits = type->bits == 16 ? roundNumber (digits, type).has_value ()
                                : type->bits == 32
                                    ? std::isfinite (std::strtof (digits.c_str (), nullptr))
                                    : std::isfinite (std::strtod (digits.c_str (), nullptr));
                    if (!fits)
                    {
                        fail (node, "number-too-large",
                              (isNegative ? "-" : "") + std::string (node->lexeme.text) +
                                  " does not fit into " + type->name);
                    }
                    return type;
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
                    fail (node, "number-too-large",
                          std::string (isNegative ? "-" : "") + std::string (node->lexeme.text) +
                              " does not fit into " + type->name);
                }
                return type;
            }

            const Type*
            inferName (Node* node)
            {
                if (node->symbol != nullptr && node->symbol->maker != nullptr)
                {
                    return node->symbol->type; // a singleton, which has no name to look up
                }
                std::string_view name = node->lexeme.text;
                if (node->symbol != nullptr)
                {
                    return node->type; // a constant of a class, which is known already
                }
                Symbol* symbol = find (name);
                auto member = m_class->members.find (name);
                if (symbol == nullptr && member != m_class->members.end () &&
                    member->second->kind == SymbolKind::Constant)
                {
                    symbol = member->second;
                }
                if (symbol == nullptr)
                {
                    std::string hint =
                        m_class->findField (name) != nullptr
                            ? "; a field is written as 'this." + std::string (name) + "'"
                        : name == "this"
                            ? "; a 'static' function has no object"
                            : "";
                    fail (node, "unknown-name",
                          "there is nothing named '" + std::string (name) + "'" + hint);
                }
                if (isFunction (symbol))
                {
                    fail (node, "not-a-value",
                          "'" + symbol->name +
                              "' is a function, so it can only be called or handed on");
                }
                node->symbol = symbol;
                if (m_gone.count (symbol) != 0)
                {
                    fail (node, "handed-over",
                          "'" + symbol->name + "' is handed over above, so it is gone");
                }
                if (symbol->kind == SymbolKind::Constant)
                {
                    requireKnownConstant (node, symbol);
                }
                if (symbol->type == nullptr)
                {
                    throw Mistake (); // reported where it is declared
                }
                if (symbol->type->is (TypeKind::Task))
                {
                    fail (node, "wrong-task",
                          "a task stays in its block, and '" + symbol->name +
                              ".get ()' is all that can be done with it");
                }
                if (isLater (symbol) && !symbol->node->isAdded)
                {
                    requireValue (node, symbol);
                    return symbol->type;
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
                    fail (node, "wrong-type",
                          "the type is not clear; write it, as in 'int64[] values = []'");
                }
                for (Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (child->kind == NodeKind::Argument)
                    {
                        fail (child, "wrong-type", "the elements of an array have no names");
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
                    requireNoReferences (child, m_program.getSlice (element));
                    requireNoAlias (child, element);
                    requireCopy (child, false);
                    requireNoSlice (child);
                }
                if (hint != nullptr && isFixed (hint))
                {
                    std::int64_t count = std::int64_t (countChildren (node));
                    if (count != hint->length)
                    {
                        fail (node, "wrong-type",
                              hint->name + " has " + std::to_string (hint->length) +
                                  " elements, and these are " + std::to_string (count) +
                                  "; 'array (" + std::to_string (hint->length) +
                                  ", value)' makes all the same");
                    }
                    return hint;
                }
                return hint != nullptr && hint->isCapped ? m_program.getCapped (element)
                                                         : m_program.getSlice (element);
            }

            void
            requireElement (const Node* node, const Type* type)
            {
                if (type == m_nothing || type == m_none || type->is (TypeKind::Range))
                {
                    fail (node, "wrong-type",
                          "this cannot be an element, since it is " + type->name);
                }
            }

            const Type*
            inferMember (Node* node)
            {
                Node* object = node->firstChild;
                std::string name (node->lexeme.text);
                if (object->kind == NodeKind::TypeName)
                {
                    return inferConstant (node, object, name);
                }
                const Type* type = infer (object, nullptr);
                if (isReleasable (type))
                {
                    requireName (object);
                }
                if (type->is (TypeKind::Optional))
                {
                    fail (object, "may-be-null",
                          "this may be null; check that it is not before using '." + name + "'");
                }
                if (type->is (TypeKind::Class))
                {
                    Symbol* field = type->symbol->findField (name);
                    if (field == nullptr)
                    {
                        fail (node, "unknown-name",
                              "'" + type->name + "' has no field named '" + name + "'" +
                                  (type->symbol->members.count (name) != 0
                                       ? "; a function is called with '()'"
                                       : ""));
                    }
                    if (field->isReference && getRoot (object) == nullptr)
                    {
                        fail (object, "lives-longer",
                              "this object refers to another one, so give it a name before "
                              "using '." +
                                  name + "'");
                    }
                    const Symbol* part = findPart (node);
                    if (part != nullptr && m_present.count (const_cast<Symbol*> (part)) != 0)
                    {
                        node->present = true;
                        return field->type->element;
                    }
                    return field->type;
                }
                if (type->is (TypeKind::Enum) && name == "index")
                {
                    return m_i64;
                }
                if (type == m_str && name == "length")
                {
                    fail (node, "wrong-type", "a text has a length in bytes, '.byteLength'");
                }
                if (type->is (TypeKind::Slice) && !isFixed (type) &&
                    name == (type->isCapped ? "maxLength" : "capacity"))
                {
                    return m_i64;
                }
                if (name == (type->is (TypeKind::Slice) ? "length" : "byteLength") &&
                    (type->is (TypeKind::Slice) || type == m_str))
                {
                    return m_i64;
                }
                fail (node, "unknown-name", type->name + " has no '" + name + "'");
            }

            /** A constant of a class, as in Account.MAX_BALANCE. It is a plain name afterwards. */
            const Type*
            inferConstant (Node* node, Node* object, const std::string& name)
            {
                const Type* type = findType (object);
                std::string className = describeType (object, type);
                const Symbol* owner = getClass (type);
                if (owner == nullptr)
                {
                    fail (object, "unknown-name",
                          "there is no class named '" + className + "'" +
                              proposeImport (object, className));
                }
                auto member = owner->members.find (name);
                if (member == owner->members.end () ||
                    (member->second->kind != SymbolKind::Constant &&
                     member->second->kind != SymbolKind::EnumValue))
                {
                    bool isEnum = owner->kind == SymbolKind::Enum;
                    fail (node, "unknown-name",
                          "'" + className + "' has no " + (isEnum ? "value" : "constant") +
                              " named '" + name + "'");
                }
                requireKnownConstant (node, member->second);
                becomeName (node, member->second);
                return member->second->type;
            }

            static void
            becomeName (Node* node, Symbol* symbol)
            {
                node->kind = NodeKind::Name;
                node->symbol = symbol;
                node->firstChild = nullptr;
                node->lastChild = nullptr;
            }

            const Type*
            inferIndex (Node* node)
            {
                const Type* type = infer (node->firstChild, nullptr);
                if (type == m_str)
                {
                    expect (node->lastChild, m_i64);
                    return m_program.getBasicType ("uint8");
                }
                if (!type->is (TypeKind::Slice))
                {
                    fail (node, "wrong-type",
                          "only an array has elements, and this is " + type->name);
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
                if (node->lexeme.text == "~")
                {
                    const Type* type = infer (operand, hint);
                    if (!type->is (TypeKind::Int))
                    {
                        fail (node, "wrong-type",
                              "'~' needs an integer, and this is " + type->name);
                    }
                    return type;
                }
                if (operand->kind == NodeKind::Number)
                {
                    operand->type = inferNumber (operand, hint, true);
                    return operand->type;
                }
                const Type* type = infer (operand, hint);
                if (!type->is (TypeKind::Float) && !(type->is (TypeKind::Int) && type->isSigned))
                {
                    fail (node, "wrong-type",
                          "'-' needs a signed number, and this is " + type->name);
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

            const Type*
            inferConditional (Node* node, const Type* hint)
            {
                Node* first = node->firstChild->next;
                Node* second = node->lastChild;
                expect (node->firstChild, m_bool);
                std::set<Symbol*> present = m_present;
                const Type* type = hint;
                if (hint != nullptr && hint->is (TypeKind::Optional))
                {
                    addPresent (node->firstChild, true);
                    expect (first, type);
                    m_present = present;
                    addPresent (node->firstChild, false);
                    expect (second, type);
                }
                else
                {
                    // a literal takes the type of the other side, and so does 'null'
                    bool isSwapped = first->kind == NodeKind::None ||
                                     (isLiteral (first) && !isLiteral (second) &&
                                      second->kind != NodeKind::None);
                    addPresent (node->firstChild, !isSwapped);
                    type = infer (isSwapped ? second : first, hint);
                    m_present = present;
                    addPresent (node->firstChild, isSwapped);
                    Node* last = isSwapped ? first : second;
                    if (last->kind == NodeKind::None && isPlain (type) && type != m_none &&
                        type != m_nothing && !type->is (TypeKind::Optional))
                    {
                        type = m_program.getOptional (type);
                    }
                    const Type* other = infer (last, type);
                    requireSame (isSwapped ? other : type, isSwapped ? type : other, node);
                }
                m_present = present;
                if (!isPlain (type) || type == m_none || type == m_nothing)
                {
                    fail (node, "wrong-type",
                          "'?:' is for numbers, bool, enums and text, and this is " + type->name +
                              "; use 'if'");
                }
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
                        message += "; convert one, as in '" + left->name + " (...)'";
                    }
                    fail (place, "wrong-type", message);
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
                bool isBits = isBitOperator (op);
                const Type* type = nullptr;
                if (isShift (op))
                {
                    type = infer (left, hint);
                    requireShiftCount (right);
                }
                else
                {
                    type = inferPair (left, right, hint, node);
                }
                if (isBits && type == m_bool && !isShift (op))
                {
                    fail (node, "wrong-word",
                          "'" + std::string (op) + "' works on bits; write '" +
                              (op == "&"   ? "and"
                               : op == "|" ? "or"
                                           : "!=") +
                              "'");
                }
                if (isBits && !type->is (TypeKind::Int))
                {
                    fail (node, "wrong-type",
                          "'" + std::string (op) + "' needs integers, and this is " + type->name);
                }
                if (type == m_str && op == "+")
                {
                    fail (node, "wrong-word",
                          "write 'String.concat (a, b)', since it allocates memory");
                }
                if (!type->is (TypeKind::Int) && !type->is (TypeKind::Float))
                {
                    fail (node, "wrong-type",
                          "'" + std::string (op) + "' needs numbers, and these are " + type->name);
                }
                if (op == "%" && !type->is (TypeKind::Int))
                {
                    fail (node, "wrong-type", "'%' needs integers");
                }
                return type;
            }

            void
            requireShiftCount (Node* count)
            {
                const Type* type = infer (count, nullptr);
                if (!type->is (TypeKind::Int))
                {
                    fail (count, "wrong-type",
                          "this is how many bits to shift, so it is an integer and not " +
                              type->name);
                }
            }

            void
            requireComparable (const Node* place, const Type* type, std::string_view op)
            {
                bool isOrder = op != "==" && op != "!=";
                bool isNumber = type->is (TypeKind::Int) || type->is (TypeKind::Float);
                if (!isNumber &&
                    (isOrder || (type != m_bool && type != m_str && type != m_char &&
                                 !type->is (TypeKind::Enum) && !type->is (TypeKind::Link))))
                {
                    if (isOrder && type == m_char)
                    {
                        fail (place, "wrong-type",
                              "'" + std::string (op) +
                                  "' is only for numbers; 'uint32 (...)' is the number of a "
                                  "character");
                    }
                    fail (place, "wrong-type",
                          "'" + std::string (op) + "' does not work for " + type->name);
                }
            }

            const Type*
            inferCompare (Node* node)
            {
                std::string_view op = node->lexeme.text;
                Node* left = node->firstChild;
                Node* right = node->lastChild;
                bool leftIsNone = left->kind == NodeKind::None;
                if (leftIsNone || right->kind == NodeKind::None)
                {
                    Node* value = leftIsNone ? right : left;
                    Node* none = leftIsNone ? left : right;
                    const Type* type = infer (value, nullptr);
                    none->type = m_none;
                    if (!type->is (TypeKind::Optional))
                    {
                        fail (value, "wrong-type", "this is " + type->name + " and never null");
                    }
                    if (op != "==" && op != "!=")
                    {
                        fail (node, "wrong-type", "null can only be compared with '==' and '!='");
                    }
                    return m_bool;
                }
                requireComparable (node, inferPair (left, right, nullptr, node), op);
                return m_bool;
            }

            int m_quantifiers = 0; // whose conditions are around an expression

            const Type*
            inferQuantifier (Node* node)
            {
                Node* values = node->firstChild;
                const Type* type = nullptr;
                if (values->kind == NodeKind::Range)
                {
                    const Type* counted = resolveType (node->declaredType);
                    if (!counted->is (TypeKind::Int))
                    {
                        fail (node->declaredType, "wrong-loop",
                              "this counts integers, and not " + counted->name);
                    }
                    expect (values->firstChild, counted);
                    expect (values->lastChild, counted);
                    type = m_program.getRange (counted);
                    values->type = type;
                }
                else
                {
                    type = infer (values, nullptr);
                    if (!type->is (TypeKind::Slice))
                    {
                        fail (values, "wrong-type", "this needs an array, and is " + type->name);
                    }
                    requireElementType (node, type->element);
                }
                const int quantifiers = m_quantifiers;
                m_scopes.emplace_back ();
                try
                {
                    Symbol* symbol = addVariable (node, type->element, false, regionOf (values));
                    m_bound.insert (symbol);
                    ++m_quantifiers;
                    expect (node->lastChild, m_bool);
                    --m_quantifiers;
                }
                catch (const Mistake&)
                {
                    m_quantifiers = quantifiers;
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
                if (callee->symbol != nullptr)
                {
                    return node->type; // the object of a call, which is known already
                }
                std::string name (callee->lexeme.text);
                if (callee->kind == NodeKind::TypeName)
                {
                    return inferConstruction (node, callee);
                }
                if (callee->kind == NodeKind::Member)
                {
                    const Node* object = callee->firstChild;
                    Symbol* task = object->kind == NodeKind::Name && object->symbol == nullptr
                                       ? find (object->lexeme.text)
                                       : nullptr;
                    if (task != nullptr && task->type != nullptr && task->type->is (TypeKind::Task))
                    {
                        return inferGet (node, callee, task);
                    }
                    if (isPartOfTransaction (node, name))
                    {
                        return infer (node, hint);
                    }
                    return callee->firstChild->kind == NodeKind::TypeName
                               ? inferStaticCall (node, callee, name)
                               : inferMethodCall (node, callee, name);
                }
                if (callee->kind != NodeKind::Name)
                {
                    unsupported (callee, "a call of anything but a named function");
                }
                const Symbol* function = find (name);
                if (function != nullptr && isFunction (function))
                {
                    return inferLambdaCall (node, function);
                }
                if (!isPlainCall (name))
                {
                    auto member = m_class->members.find (name);
                    std::string hint;
                    if (member != m_class->members.end () &&
                        member->second->kind == SymbolKind::Function)
                    {
                        hint = "; write '" +
                               (member->second->node->isStatic
                                    ? std::string (m_class->node->lexeme.text)
                                    : "this") +
                               "." + name + " (...)'";
                    }
                    fail (callee, "unknown-name",
                          "there is no function named '" + name + "'" + hint);
                }
                setCallee (node, m_builtins[name]);
                requireNoMarks (node);
                return inferBuiltin (node, name, hint);
            }

            /** Makes a call of a known function. An object goes in front of the arguments. */
            void
            setCallee (Node* node, Symbol* symbol, Node* object = nullptr)
            {
                Node* callee = node->firstChild;
                becomeName (callee, symbol);
                node->symbol = symbol;
                if (object != nullptr)
                {
                    object->next = callee->next;
                    callee->next = object;
                    if (node->lastChild == callee)
                    {
                        node->lastChild = object;
                    }
                }
            }

            /** The function that makes the objects of a class, or nothing if it has none. */
            static Symbol*
            getConstructor (const Symbol* symbol)
            {
                for (const auto& [name, member] : symbol->members)
                {
                    if (member->node != nullptr && member->node->isConstructor)
                    {
                        return member;
                    }
                }
                return nullptr;
            }

            /** A constructor is a static function of its class. */
            const Type*
            inferConstructor (Node* node, Symbol* found)
            {
                Symbol* constructor = chooseInstance (node, getConstructor (found));
                setCallee (node, constructor);
                checkArguments (node, constructor->parameters, true);
                return constructor->type;
            }

            /** Checks that a class is one that can have a constructor. */
            void
            requireConstructed (const Symbol* symbol, const Node* node)
            {
                const char* what = symbol->isException   ? "a constructor of an exception"
                                   : symbol->isSingleton ? "a constructor of a singleton"
                                                         : nullptr;
                if (what != nullptr)
                {
                    unsupported (node, what);
                }
                for (const Node* field = symbol->node->firstChild->next; field != nullptr;
                     field = field->next)
                {
                    if (field->kind == NodeKind::Field &&
                        field->firstChild->next->kind == NodeKind::ReferenceType)
                    {
                        unsupported (node, "a constructor of a class that has a field with '&'");
                    }
                }
            }

            /**
             * Others can inherit from the class, and have not set their own fields yet. So a
             * virtual function of the object could not work.
             */
            void
            requireOnlyFields (const Node* node)
            {
                const bool isCall = node->kind == NodeKind::Call &&
                                    node->firstChild->kind == NodeKind::Member &&
                                    isThis (node->firstChild->firstChild);
                if (isThis (node) || isCall)
                {
                    fail (isCall ? node->firstChild->firstChild : node, "wrong-constructor",
                          "a constructor can only use the fields of 'this', since a class that "
                          "inherits from '" +
                              m_class->name + "' has not set its own ones yet");
                }
                const bool isField = node->kind == NodeKind::Member && isThis (node->firstChild);
                if (isField || (node->kind == NodeKind::Return && node->isAdded))
                {
                    return;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    requireOnlyFields (child);
                }
            }

            /**
             * The same for what a constructor ensures, which can use all other functions of the
             * object. So it is only checked when everybody knows what these call.
             */
            void
            requireNoVirtual (const Symbol* constructor)
            {
                if (!constructor->node->isConstructor || !hasVirtual (constructor->owner))
                {
                    return;
                }
                const Node* contracts = constructor->node->firstChild->next->next->next;
                for (const Node* node = contracts->firstChild; node != nullptr; node = node->next)
                {
                    Names names;
                    addResult (node, Hold::Itself, names);
                    Search search{constructor->owner};
                    const Symbol* found = node->kind == NodeKind::Ensures
                                              ? findVirtual (node, names, search)
                                              : nullptr;
                    if (found != nullptr)
                    {
                        report (
                            node, "wrong-constructor",
                            "this calls '" + found->name +
                                "', which others can replace, and a class that inherits from '" +
                                constructor->owner->name + "' has not set its own fields yet");
                    }
                }
            }

            /**
             * If something fails, a part that only a base class has made is released. So its
             * 'release' cannot need what only the class that inherits from it has.
             */
            void
            requireRelease (const Symbol* constructor)
            {
                if (!constructor->node->isConstructor)
                {
                    return;
                }
                for (const Symbol* owner : {constructor->owner, constructor->owner->base})
                {
                    // if each function has a body, no harm is done
                    if (owner == nullptr || owner->release == nullptr ||
                        findMissing (owner) == nullptr)
                    {
                        continue;
                    }
                    auto asked = owner;
                    while (asked->members.count (std::string (IS_RELEASED_NAME)) == 0)
                    {
                        asked = asked->base;
                    }
                    for (const Symbol* function :
                         {owner->release, asked->members.at (std::string (IS_RELEASED_NAME))})
                    {
                        Search search{owner, true};
                        const Symbol* found =
                            function->isAbstract
                                ? function
                                : findVirtual (function->node,
                                               {{function->parameters[0], Hold::Itself}}, search);
                        if (found != nullptr)
                        {
                            unsupported (
                                constructor->node,
                                "a constructor here, since releasing a '" + owner->name +
                                    "' needs '" + found->name + "', which " +
                                    (found->isAbstract ? "has no body," : "others can replace,"));
                        }
                    }
                }
            }

            static bool
            hasVirtual (const Symbol* owner)
            {
                return std::any_of (owner->members.begin (), owner->members.end (),
                                    [] (const auto& entry) { return entry.second->isVirtual; }) ||
                       (owner->base != nullptr && hasVirtual (owner->base));
            }

            /** How a value can have an object that is not complete. */
            enum class Hold
            {
                Nothing,
                Itself, // it is the object, or a copy of it
                Inside  // it can also have the object in a field or as an element
            };

            /** Names that can stand for such an object, or for something that has it. */
            using Names = std::map<const Symbol*, Hold>;

            /** Notes what a name can have, next to what is known about it. */
            static void
            hold (Names& names, const Symbol* symbol, Hold value)
            {
                Hold& known = names.emplace (symbol, Hold::Nothing).first->second;
                known = std::max (known, value);
            }

            /** How a value can have such an object. The fields of the object itself are complete.
             */
            Hold
            findHold (const Node* node, const Symbol* owner, const Names& names)
            {
                if (node->type != nullptr && isPlain (node->type))
                {
                    return Hold::Nothing;
                }
                if (node->kind == NodeKind::Name)
                {
                    const auto found = names.find (node->symbol);
                    return found == names.end () ? Hold::Nothing : found->second;
                }
                const Symbol* called = getCalled (node);
                if (called != nullptr && node->kind == NodeKind::Call)
                {
                    const Names inner = getHeld (node, called, owner, names);
                    return inner.empty () ? Hold::Nothing : findReturned (called, owner, inner);
                }
                Hold result = Hold::Nothing;
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    result = std::max (result, findHold (child, owner, names));
                }
                if (result == Hold::Nothing)
                {
                    return result;
                }
                if (node->kind == NodeKind::Member)
                {
                    const Type* type = node->firstChild->type;
                    const bool isComplete = result == Hold::Itself && type->is (TypeKind::Class) &&
                                            isA (owner, type->symbol);
                    return isComplete ? Hold::Nothing : Hold::Inside;
                }
                const bool isCopy = node->kind == NodeKind::Call && node->symbol != nullptr &&
                                    node->symbol->kind == SymbolKind::Builtin &&
                                    node->symbol->name == "copy";
                const bool isSame = isCopy || node->kind == NodeKind::Argument ||
                                    node->kind == NodeKind::Conditional;
                return isSame ? result : Hold::Inside;
            }

            /** The parameters of a function that get such an object in a call. */
            Names
            getHeld (const Node* call, const Symbol* called, const Symbol* owner,
                     const Names& names)
            {
                Names result;
                const Node* argument = call->firstChild->next;
                for (const Symbol* parameter : called->parameters)
                {
                    const Hold held =
                        argument == nullptr ? Hold::Inside : findHold (argument, owner, names);
                    if (held != Hold::Nothing)
                    {
                        hold (result, parameter, held);
                    }
                    argument = argument == nullptr ? nullptr : argument->next;
                }
                return result;
            }

            std::set<const Symbol*> m_asked; // the functions that findReturned is looking at
            std::map<std::tuple<const Symbol*, const Symbol*, Names>, Hold>
                m_holds; // what it found

            /** How a function can return such an object, if it is in these parameters. */
            Hold
            findReturned (const Symbol* function, const Symbol* owner, Names names)
            {
                const auto key = std::make_tuple (function, owner, names);
                if (const auto known = m_holds.find (key); known != m_holds.end ())
                {
                    return known->second;
                }
                const Node* body = function->node->lastChild;
                if (function->isVirtual || function->owner->isInterface ||
                    body->kind != NodeKind::Block || !m_asked.insert (function).second)
                {
                    return Hold::Inside;
                }
                addAllNames (body, owner, names);
                const Hold result = findReturn (body, owner, names);
                m_asked.erase (function);
                m_holds.emplace (key, result);
                return result;
            }

            Hold
            findReturn (const Node* node, const Symbol* owner, const Names& names)
            {
                if (node->kind == NodeKind::Return)
                {
                    return node->firstChild == nullptr ? Hold::Nothing
                                                       : findHold (node->firstChild, owner, names);
                }
                Hold result = Hold::Nothing;
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    result = std::max (result, findReturn (child, owner, names));
                }
                return result;
            }

            /** The same as addNames, until there are no more. */
            void
            addAllNames (const Node* node, const Symbol* owner, Names& names)
            {
                Names before;
                do
                {
                    before = names;
                    addNames (node, owner, names);
                } while (before != names);
            }

            /** Adds the variables that get such an object, in whatever way. */
            void
            addNames (const Node* node, const Symbol* owner, Names& names)
            {
                const auto add = [&] (const Node* place, Hold held)
                {
                    while (place->kind != NodeKind::Name && place->firstChild != nullptr)
                    {
                        // an object that a call hands out is a part of its first argument
                        const bool isCall = place->kind == NodeKind::Call;
                        const Node* object = isCall ? place->firstChild->next : nullptr;
                        place = object != nullptr ? object : place->firstChild;
                        held = Hold::Inside;
                    }
                    if (place->symbol != nullptr)
                    {
                        hold (names, place->symbol, held);
                    }
                };
                Hold held = Hold::Nothing;
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (child->kind != NodeKind::Block)
                    {
                        held = std::max (held, findHold (child, owner, names));
                    }
                }
                switch (held != Hold::Nothing ? node->kind : NodeKind::Block)
                {
                    case NodeKind::Let:
                    case NodeKind::For:
                    case NodeKind::ForAll:
                    case NodeKind::Exists:
                        hold (names, node->symbol, held);
                        break;
                    case NodeKind::Assign:
                        add (node->firstChild, held);
                        break;
                    case NodeKind::Call:
                    {
                        // what the call can change can get it too
                        const Node* first = node->firstChild->next;
                        if (node->symbol->kind == SymbolKind::Builtin)
                        {
                            // such as 'append', which puts the others into the first one
                            for (const Node* argument = first == nullptr ? nullptr : first->next;
                                 argument != nullptr; argument = argument->next)
                            {
                                if (findHold (argument, owner, names) != Hold::Nothing)
                                {
                                    add (first, Hold::Inside);
                                }
                            }
                            break;
                        }
                        const Node* argument = first;
                        for (const Symbol* parameter : node->symbol->parameters)
                        {
                            if (argument == nullptr)
                            {
                                break;
                            }
                            if (parameter->isMutable)
                            {
                                add (argument, Hold::Inside);
                            }
                            argument = argument->next;
                        }
                        break;
                    }
                    default:
                        break;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    addNames (child, owner, names);
                }
            }

            /** What to look for in findVirtual. */
            struct Search
            {
                const Symbol* owner;       // the class of the object that is not complete
                bool isForRelease = false; // it can use its own functions, if they have a body
                std::set<std::pair<const Symbol*, Names>> seen = {};
            };

            /**
             * A function that others can replace, and that gets an object which is not complete.
             * Nobody knows all that can replace it, so it does not matter what it does. All objects
             * without these names are complete.
             */
            const Symbol*
            findVirtual (const Node* node, Names names, Search& search)
            {
                addAllNames (node, search.owner, names);
                return findCall (node, names, search);
            }

            const Symbol*
            findCall (const Node* node, const Names& names, Search& search)
            {
                const Symbol* called = getCalled (node);
                if (called != nullptr && node->kind == NodeKind::Call)
                {
                    Names inner = getHeld (node, called, search.owner, names);
                    if (!inner.empty ())
                    {
                        if (called->isVirtual || called->owner->isInterface)
                        {
                            const Node* object = node->firstChild->next;
                            const bool isOwn = inner.count (called->parameters.front ()) != 0 &&
                                               isA (search.owner, called->owner);
                            const Symbol* own = isOwn ? findOwn (search.owner, called) : called;
                            const bool isThisOne = isOwn && isThis (object);
                            if (!search.isForRelease || !isThisOne || own->isAbstract)
                            {
                                return own;
                            }
                            called = own; // the object has exactly this class
                            inner = getHeld (node, called, search.owner, names);
                        }
                        const Hold returned = isPlain (called->type)
                                                  ? Hold::Nothing
                                                  : findReturned (called, search.owner, inner);
                        if (returned != Hold::Nothing)
                        {
                            // it can be a part of an argument
                            addResult (called->node->firstChild->next->next->next, returned, inner);
                        }
                        if (search.seen.emplace (called, inner).second)
                        {
                            if (const Symbol* found = findVirtual (called->node, inner, search))
                            {
                                return found;
                            }
                        }
                    }
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (const Symbol* found = findCall (child, names, search))
                    {
                        return found;
                    }
                }
                return nullptr;
            }

            /** Adds the name of the result in contracts. */
            static void
            addResult (const Node* node, Hold held, Names& names)
            {
                if (node->kind == NodeKind::Name && node->lexeme.text == "result")
                {
                    hold (names, node->symbol, held);
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    addResult (child, held, names);
                }
            }

            /** What runs for an object of exactly this class if a function is called. */
            static const Symbol*
            findOwn (const Symbol* owner, const Symbol* called)
            {
                const std::string name (called->node->lexeme.text);
                for (; owner != nullptr; owner = owner->base)
                {
                    auto found = owner->members.find (name);
                    if (found != owner->members.end ())
                    {
                        return found->second;
                    }
                }
                return called;
            }

            /** The constructor of a base class has to run for each object. */
            void
            requireNoConstructor (const Symbol* symbol)
            {
                if (getConstructor (symbol) != nullptr)
                {
                    return;
                }
                for (const Symbol* base = symbol->base; base != nullptr; base = base->base)
                {
                    if (getConstructor (base) != nullptr)
                    {
                        fail (symbol->node, "wrong-constructor",
                              "'" + base->name + "' has a constructor, so '" + symbol->name +
                                  "' needs one too, which calls it");
                    }
                }
            }

            /** The object of a base class is only there to give its fields to the whole one. */
            void
            takeFromBase (Node* node, const Symbol* symbol)
            {
                Node* name = node->firstChild->next;
                const bool isCalled = name != nullptr && name->kind == NodeKind::Name;
                if (isCalled && find (name->lexeme.text)->type == nullptr)
                {
                    throw Mistake (); // reported at the call of the base class
                }
                if (isCalled && (symbol->base == nullptr ||
                                 find (name->lexeme.text)->type != symbol->base->type))
                {
                    fail (m_function->node, "wrong-constructor",
                          symbol->base == nullptr
                              ? "'" + symbol->name + "' has no base class, so leave out the ': ...'"
                              : "the constructor has to make the part of '" + symbol->base->name +
                                    "', and not of another class");
                }
                if (symbol->base == nullptr)
                {
                    return;
                }
                if (!isCalled)
                {
                    bool isNeeded = !symbol->base->fields.empty ();
                    for (const Symbol* base = symbol->base; base != nullptr; base = base->base)
                    {
                        isNeeded = isNeeded || getConstructor (base) != nullptr;
                    }
                    if (isNeeded)
                    {
                        fail (m_function->node, "wrong-constructor",
                              "the constructor has to make the part of '" + symbol->base->name +
                                  "' too, as in '" + std::string (symbol->node->lexeme.text) +
                                  " (...) : " + std::string (symbol->base->node->lexeme.text) +
                                  " (...)'");
                    }
                    return;
                }
                Node* rest = std::exchange (name->next, nullptr);
                name->symbol = find (name->lexeme.text);
                name->type = name->symbol->type;
                node->declaredType = name;
                node->firstChild->next = nullptr;
                node->lastChild = node->firstChild;
                for (const Symbol* field : symbol->base->fields)
                {
                    std::string_view text = m_program.keepName (field->name);
                    Node* value = makeNode (node, NodeKind::Member, text,
                                            {makeNode (node, NodeKind::Name, BASE_NAME)});
                    value->isMovedOut = true;
                    value->isAdded = true; // a field that only the base class can see
                    addChild (node, makeNode (node, NodeKind::Argument, text, {value}));
                }
                while (rest != nullptr)
                {
                    Node* next = std::exchange (rest->next, nullptr);
                    addChild (node, rest);
                    rest = next;
                }
            }

            const Type*
            inferConstruction (Node* node, Node* callee)
            {
                const Type* basic = findType (callee);
                std::string name = describeType (callee, basic);
                Symbol* found = getClass (basic);
                if (basic != nullptr && found == nullptr)
                {
                    if (!basic->is (TypeKind::Int) && !basic->is (TypeKind::Float) &&
                        basic != m_char)
                    {
                        fail (callee, "wrong-type", "nothing converts to " + name);
                    }
                    setCallee (node, m_builtins["convert"]);
                    return inferConversion (node, basic);
                }
                if (found == nullptr)
                {
                    fail (callee, "unknown-name",
                          "there is no class named '" + name + "'" + proposeImport (callee, name));
                }
                if (found->kind == SymbolKind::Enum)
                {
                    fail (callee, "cannot-make",
                          "an enum has only the values that are listed" +
                              std::string (found->type->element != nullptr
                                               ? "; use '" + name + ".fromNumber (...)'"
                                               : ""));
                }
                if (found->isInterface)
                {
                    fail (callee, "cannot-make",
                          "'" + found->name +
                              "' is an interface; make an object of a class "
                              "that has it");
                }
                const Symbol* constructor = getConstructor (found);
                const Symbol* missing = findMissing (found);
                if (missing != nullptr && !node->isBase && !node->isWhole)
                {
                    fail (callee, "cannot-make",
                          "nobody can make a '" + found->name + "', since '" + missing->name +
                              "' has no body; make one of a class that "
                              "inherits from it");
                }
                if (isTaskName (callee))
                {
                    fail (callee, "wrong-task",
                          "only 'start' makes a task, as in 'start Main.sum (values)'");
                }
                if (isTransactionType (found->type))
                {
                    fail (callee, "wrong-transaction",
                          "only a 'transaction' block makes a 'Transaction', as in "
                          "'transaction (loading)'");
                }
                if (isAnyException (found))
                {
                    fail (callee, "cannot-make",
                          "nobody can make an 'Exception' itself, since it would not say "
                          "what happened; make one of a class that inherits from it");
                }
                if (found->isError)
                {
                    fail (callee, "cannot-make",
                          "only a check that fails makes an error, such as 'check (...)'");
                }
                if (found->isSingleton && node != m_instance)
                {
                    fail (callee, "wrong-singleton",
                          "'" + found->name +
                              "' is a singleton, so only the 'return' of its 'getInstance' "
                              "makes one; use '" +
                              found->name + ".getInstance ()'");
                }
                if (constructor != nullptr && !node->isWhole)
                {
                    return inferConstructor (node, found);
                }
                if (node->isWhole)
                {
                    takeFromBase (node, found);
                }
                setCallee (node, found);
                if (isSharedType (found->type))
                {
                    requirePublished (node, found->type);
                    // its one field is a new context for what is written here
                    const Type* inner = found->fields.front ()->type;
                    const Node* written = node->firstChild->next;
                    const Symbol* given = written != nullptr && written->kind == NodeKind::Name
                                              ? find (written->lexeme.text)
                                              : nullptr;
                    if (given != nullptr && isContextType (given->type))
                    {
                        fail (written, "wrong-context",
                              "this is a 'Context' already; use '" + getSharedName (found->type) +
                                  ".from (" + given->name + ")' to hand it over");
                    }
                    Node* made = makeNode (node, NodeKind::Call, "(", {makeType (node, inner)});
                    Node* callee = node->firstChild;
                    made->firstChild->next = callee->next;
                    made->lastChild = callee->next == nullptr ? made->firstChild : node->lastChild;
                    callee->next = made;
                    node->lastChild = made;
                }
                if (isContextType (found->type))
                {
                    checkContent (node, found);
                    return found->type;
                }
                checkArguments (node, found->fields, false);
                return found->type;
            }

            /** Checks that an object can be in a context. */
            void
            requireInContext (const Node* node, const Type* type)
            {
                if (!type->is (TypeKind::Class) || canBeOpen (type) || holdsOpen (type) ||
                    isReleasable (type) || holdsContext (type) || holdsReferences (type) ||
                    type->symbol->isException || type->symbol->isError || isSingletonType (type))
                {
                    unsupported (node, "a 'Context' for " + type->name);
                }
            }

            /**
             * The content of a new Context<T> is made in its memory, as in an '@context' block. That
             * nothing in it belongs to others is checked later, by src/task_checker.cpp.
             */
            void
            checkContent (Node* node, Symbol* context)
            {
                const Type* type = context->fields.front ()->type;
                requireInContext (node->firstChild, type);
                Node* content = node->firstChild->next;
                if (content != nullptr && content->next != nullptr)
                {
                    const Node* limit = content->next;
                    if (limit->next != nullptr || limit->kind != NodeKind::Argument ||
                        limit->lexeme.text != "limit" || limit->firstChild->kind != NodeKind::Size)
                    {
                        fail (limit, "wrong-context",
                              "after its content, a context only has a limit, such as "
                              "'limit: 64MB'");
                    }
                    requireLimit (limit);
                    node->limit = limit->firstChild;
                    content->next = nullptr; // it is no field
                    node->lastChild = content;
                }
                // a 'copy' in it goes into the new context, wherever that one goes
                const Symbol* target = std::exchange (m_target, nullptr);
                const bool hasTarget = std::exchange (m_hasTarget, false);
                const Node* array = std::exchange (m_targetArray, nullptr);
                auto reset = [&]
                {
                    --m_context;
                    m_target = target;
                    m_hasTarget = hasTarget;
                    m_targetArray = array;
                };
                ++m_context;
                try
                {
                    checkArguments (node, context->fields, false);
                }
                catch (const Mistake&)
                {
                    reset ();
                    throw;
                }
                reset ();
            }

            /** The class in 'SharedContext.from', or nothing if this is something else. */
            const Symbol*
            findShared (const Node* callee)
            {
                const Node* name = callee->firstChild;
                if (callee->kind != NodeKind::Member || callee->lexeme.text != "from" ||
                    name->kind != NodeKind::TypeName || name->bound != nullptr ||
                    name->firstChild != nullptr)
                {
                    return nullptr;
                }
                const Symbol* found = findClass (name, name->lexeme.text);
                const std::string start = std::string (SYSTEM_MODULE) + ":";
                return found != nullptr && (found->name == start + SHARED_CONTEXT_NAME ||
                                            found->name == start + READ_WRITE_CONTEXT_NAME ||
                                            found->name == start + PUBLISHED_CONTEXT_NAME)
                           ? found
                           : nullptr;
            }

            static std::string
            getSharedName (const Type* type)
            {
                return isReadWriteType (type)   ? READ_WRITE_CONTEXT_NAME
                       : isPublishedType (type) ? PUBLISHED_CONTEXT_NAME
                                                : SHARED_CONTEXT_NAME;
            }

            /** The links of a copy would still lead to the version from before. */
            void
            requirePublished (const Node* node, const Type* type)
            {
                const Type* content = type->symbol->instance->types.front ();
                if (isPublishedType (type) && holdsLinks (content))
                {
                    fail (node, "wrong-context",
                          "a 'PublishedContext' copies what is in it, and cannot have links, "
                          "as " +
                              content->name + " has");
                }
            }

            /** 'SharedContext.from (shop)', a new object that takes the context over as its field.
             */
            const Type*
            inferShared (Node* node, const Symbol* shared)
            {
                Node* context = node->firstChild->next;
                const std::string name = "'" + getSimpleName (shared->name) + ".from'";
                if (context == nullptr || context->next != nullptr ||
                    context->kind == NodeKind::Argument)
                {
                    fail (node, "wrong-arguments", name + " takes one argument, without a name");
                }
                const Type* type = infer (context, nullptr);
                if (!isContextType (type))
                {
                    fail (context, "wrong-type",
                          name + " takes a 'Context', and this is " + type->name);
                }
                m_known.insert (context);
                Symbol* made = instantiate (shared, {type->symbol->fields.front ()->type}, node);
                setCallee (node, made);
                requirePublished (node, made->type);
                checkArguments (node, made->fields, false);
                return made->type;
            }

            // Account.open (...), int64.wrappingAdd (...), String.concat (...) and Memory.used ()
            const Type*
            inferStaticCall (Node* node, Node* callee, const std::string& name)
            {
                if (const Symbol* shared = findShared (callee))
                {
                    return inferShared (node, shared);
                }
                const Type* named = findType (callee->firstChild);
                std::string owner = describeType (callee->firstChild, named);
                Symbol* found = getClass (named);
                const Type* basic = found == nullptr ? named : nullptr;
                if (basic != nullptr && basic->is (TypeKind::Int) && name == "truncate")
                {
                    setCallee (node, m_builtins[name]);
                    const Type* type = inferConversion (node, basic);
                    if (!node->lastChild->type->is (TypeKind::Int))
                    {
                        fail (node, "wrong-type", "'truncate' needs an integer");
                    }
                    return type;
                }
                if (basic != nullptr && basic->is (TypeKind::Int) && isSystemNumberFunction (name))
                {
                    return inferNumberCall (node, basic, name);
                }
                bool isWrapping = name == "wrappingAdd" || name == "wrappingSub" ||
                                  name == "wrappingMul" || name == "saturatingAdd" ||
                                  name == "saturatingSub" || name == "saturatingMul";
                if (basic != nullptr && basic->is (TypeKind::Float) && name == "multiplyAdd")
                {
                    setCallee (node, m_builtins[name]);
                    requireNoMarks (node);
                    int count = 0;
                    for (Node* child = node->firstChild->next; child != nullptr;
                         child = child->next)
                    {
                        count += child->kind == NodeKind::Argument ? 4 : 1;
                    }
                    if (count != 3)
                    {
                        fail (node, "wrong-arguments",
                              "'" + owner +
                                  ".multiplyAdd' takes three arguments, without "
                                  "names");
                    }
                    for (Node* child = node->firstChild->next; child != nullptr;
                         child = child->next)
                    {
                        expect (child, basic);
                    }
                    return basic;
                }
                if ((basic != nullptr && basic->is (TypeKind::Int) && isWrapping) ||
                    (basic == m_str && name == "concat"))
                {
                    setCallee (node, m_builtins[name]);
                    requireNoMarks (node);
                    Node* left = node->firstChild->next;
                    if (left == nullptr || left->next == nullptr || left->next->next != nullptr ||
                        left->kind == NodeKind::Argument ||
                        left->next->kind == NodeKind::Argument)
                    {
                        fail (node, "wrong-arguments",
                              "'" + owner + "." + name + "' takes two arguments, without names");
                    }
                    expect (left, basic);
                    expect (left->next, basic);
                    return basic;
                }
                if (owner == "Memory" && name == "used")
                {
                    // 'getUsed' of a Context<T> asks for its own memory
                    if (callee->next != nullptr && callee->next->kind == NodeKind::Name &&
                        isContextType (m_function->owner->type))
                    {
                        infer (callee->next, nullptr);
                    }
                    else if (callee->next != nullptr)
                    {
                        fail (node, "wrong-arguments", "'Memory.used' takes no arguments");
                    }
                    setCallee (node, m_builtins["memoryUsed"]);
                    return m_i64;
                }
                if (owner == "Memory" && m_function->owner != nullptr &&
                    isQueueType (m_function->owner->type))
                {
                    return inferQueueCall (node, name);
                }
                if (owner == "Memory" && m_function->owner != nullptr &&
                    isAtomicType (m_function->owner->type))
                {
                    return inferAtomicCall (node, name);
                }
                if (owner == "Memory" && m_function->owner != nullptr &&
                    isContextType (m_function->owner->type))
                {
                    return inferMemoryCall (node, name);
                }
                if (name == "isStopped" && isTaskName (callee->firstChild))
                {
                    if (callee->next != nullptr)
                    {
                        fail (node, "wrong-task", "'Task.isStopped' takes no arguments");
                    }
                    setCallee (node, m_builtins[name]);
                    return m_bool;
                }
                if (found != nullptr && found->kind == SymbolKind::Enum && name == "fromNumber")
                {
                    const Type* type = found->type;
                    if (type->element == nullptr)
                    {
                        fail (callee, "wrong-type", "'" + owner + "' has no numbers");
                    }
                    setCallee (node, m_builtins[name]);
                    requireNoMarks (node);
                    expect (requireOneArgument (node), type->element);
                    return m_program.getOptional (type);
                }
                if (found == nullptr && basic == nullptr && owner != "Memory")
                {
                    fail (callee, "unknown-name",
                          "there is no class named '" + owner + "'" +
                              proposeImport (callee, owner));
                }
                Symbol* function = found == nullptr ? nullptr : findFunction (found, name);
                if (function == nullptr)
                {
                    fail (callee, "unknown-name",
                          "'" + owner + "' has no function named '" + name + "'");
                }
                if (!function->node->isStatic)
                {
                    fail (callee, "wrong-call",
                          "'" + function->name + "' needs an object in front of the dot");
                }
                if (function->isTest)
                {
                    fail (callee, "wrong-test",
                          "'" + function->name + "' is a test, and only 'levain test' calls those");
                }
                function = chooseInstance (node, function);
                setCallee (node, function);
                checkArguments (node, function->parameters, true);
                if (function->isSingleton)
                {
                    node->kind = NodeKind::Name;
                    node->symbol = function->singleton;
                    node->firstChild = nullptr;
                    node->lastChild = nullptr;
                }
                return function->type;
            }

            /** What the functions of MessageQueue<T> are made of. */
            const Type*
            inferQueueCall (Node* node, std::string name)
            {
                name[0] = char (std::toupper (name[0]));
                setCallee (node, m_builtins.at ("memory" + name));
                Node* queue = node->firstChild->next;
                infer (queue, nullptr);
                if (name == "Send")
                {
                    infer (queue->next, nullptr);
                }
                return name == "Finish" ? m_nothing : m_bool;
            }

            /** What the functions of Atomic<T> are made of. */
            const Type*
            inferAtomicCall (Node* node, std::string name)
            {
                name[0] = char (std::toupper (name[0]));
                setCallee (node, m_builtins.at ("atomic" + name));
                for (Node* part = node->firstChild->next; part != nullptr; part = part->next)
                {
                    infer (part, nullptr);
                }
                return name == "Set" ? m_nothing
                       : name == "CanAdd" || name == "CompareAndSet"
                           ? m_bool
                           : m_function->owner->fields.front ()->type;
            }

            /** The class Message<T> for what a queue hands over, or nothing if it is a context. */
            static const Symbol*
            getMessage (const Type* context)
            {
                const Symbol* content = context->symbol->fields.front ()->type->symbol;
                static const std::string START =
                    std::string (SYSTEM_MODULE) + ":" + MESSAGE_NAME + "<";
                const bool isMessage =
                    content != nullptr && content->name.compare (0, START.size (), START) == 0;
                return isMessage ? content : nullptr;
            }

            /** What is written in 'queue.send (...)' is made in memory of its own. */
            void
            wrapMessage (Node* node, const Symbol* send)
            {
                Node* queue = node->firstChild->next; // the name of the function is in front of it
                Node* value = queue->next;
                if (value == nullptr || value->next != nullptr || value->kind == NodeKind::Argument)
                {
                    fail (node, "wrong-queue", "'send' takes one message, without a name");
                }
                if (value->isMarked)
                {
                    fail (value, "unneeded-ampersand",
                          "'send' does not change this, so leave out '&'");
                }
                const Type* context = send->parameters.back ()->type;
                const Symbol* message = getMessage (context);
                if (message == nullptr)
                {
                    return; // it is one already
                }
                Node* made =
                    makeNode (value, NodeKind::Call, "(", {makeType (value, message->type), value});
                made->isAdded = true; // nobody else makes one
                Node* wrapped =
                    makeNode (value, NodeKind::Call, "(", {makeType (value, context), made});
                queue->next = wrapped;
                node->lastChild = wrapped;
            }

            /** What the functions of Context<T> for links are made of. */
            const Type*
            inferMemoryCall (Node* node, std::string name)
            {
                name[0] = char (std::toupper (name[0]));
                setCallee (node, m_builtins.at ("memory" + name));
                Node* context = node->firstChild->next;
                infer (context, nullptr);
                const Node* value = context->next;
                const Type* type = value == nullptr ? m_nothing : infer (context->next, nullptr);
                if (name == "Add")
                {
                    // the object goes there as it is, which each call of 'add' is checked for
                    context->symbol->kept.insert (value->symbol);
                    return m_program.getLink (type);
                }
                return name == "Contains" ? m_bool : name == "Clean" ? m_nothing : type->element;
            }

            /** Checks the object that a context gets with 'add'. */
            void
            checkAdded (const Node* object)
            {
                requireInContext (object, object->type);
                requireNoAlias (object, object->type);
                requireCopy (object, true);
                requireNoSlice (object);
                if (!isFresh (object))
                {
                    fail (object, "missing-copy",
                          "an object in a context needs elements of its own; use 'copy'");
                }
            }

            const Type*
            inferMethodCall (Node* node, Node* callee, const std::string& name)
            {
                Node* object = callee->firstChild;
                const Type* type = infer (object, nullptr);
                if (isReleasable (type))
                {
                    requireName (object);
                }
                if (type->is (TypeKind::Optional))
                {
                    fail (object, "may-be-null",
                          "this may be null; check that it is not before using '." + name + "'");
                }
                if (type->is (TypeKind::Slice) && name == "slice")
                {
                    setCallee (node, m_builtins[name], object);
                    requireNoMarks (node);
                    takeArguments (node, {"from", "to"});
                    expect (object->next, m_i64);
                    expect (object->next->next, m_i64);
                    if (getRoot (object) == nullptr)
                    {
                        fail (object, "lives-longer",
                              "this array is gone after this line, so give it a name before "
                              "using a part of it");
                    }
                    return m_program.getSlice (type->element);
                }
                bool isRoom = name == "reserve" || name == "shrinkToFit";
                if (type->is (TypeKind::Slice) &&
                    (type->isCapped ? isRoom : name == "setMaxLength"))
                {
                    fail (callee, "wrong-type",
                          type->isCapped ? "all of the room of an " + type->name +
                                               " is there from the start; use 'setMaxLength'"
                                         : "only a T[max] has a largest length");
                }
                bool isElements = name == "fill" || name == "swap" || name == "reverse";
                if (isFixed (type) && !isElements && getArrayFunctions ().count (name) != 0)
                {
                    fail (callee, "cannot-change",
                          "the length of " + type->name + " never changes");
                }
                if (type->is (TypeKind::Slice) && isSystemArrayFunction (name))
                {
                    if (isFixed (type) && name == "removeIf")
                    {
                        fail (callee, "cannot-change",
                              "the length of " + type->name + " never changes");
                    }
                    return inferSystemCall (node, name);
                }
                bool isSearch = name == "contains" || name == "indexOf";
                if (type->is (TypeKind::Slice) &&
                    (isSearch || getArrayFunctions ().count (name) != 0))
                {
                    setCallee (node, m_builtins[name], object);
                    requireNoMarks (node);
                    return isSearch ? inferSearch (node) : inferArrayChange (node, name);
                }
                if (type == m_str && name == "characterAt" &&
                    node->tree->getName () == std::string (SYSTEM_MODULE) + ":Characters")
                {
                    setCallee (node, m_builtins[name], object);
                    requireNoMarks (node);
                    expect (node->lastChild, m_i64);
                    return m_char;
                }
                if (hasOrder (type) && name == "compareTo")
                {
                    return inferComparison (node, type);
                }
                if (type == m_str && isSystemTextFunction (name))
                {
                    return inferTextCall (node, name);
                }
                if ((name == "writeTrace" || name == "readName") && type->is (TypeKind::Class) &&
                    hasOrigin (type->symbol) && node->tree->getName () == type->symbol->name)
                {
                    setCallee (node, m_builtins[name], object);
                    requireNoMarks (node);
                    requireCount (node, name, countChildren (node) - 1, 1);
                    return name == "readName" ? m_str : m_nothing;
                }
                Symbol* function = nullptr;
                if (type->is (TypeKind::Class))
                {
                    function = findFunction (type->symbol, name);
                    function = function != nullptr ? function : findInherited (type->symbol, name);
                }
                if (function == nullptr)
                {
                    fail (callee, "unknown-name",
                          "'" + type->name + "' has no function named '" + name + "'");
                }
                if (function->node->isStatic)
                {
                    fail (callee, "wrong-call",
                          "'" + function->name + "' is static, so call it with its class");
                }
                if (function->isStep && node != m_step)
                {
                    fail (callee, "wrong-loop",
                          "'" + function->name +
                              "' moves on and hands out a part that can change, so only a "
                              "loop calls it, as in 'for (" +
                              function->type->name + "& element in elements)'");
                }
                function = chooseInstance (node, function);
                setCallee (node, function, object);
                object->isMarked = function->parameters[0]->isMutable;
                const bool isSend = isQueueType (type) && name == "send";
                if (isAtomicType (type) && type->symbol->fields.front ()->type == m_bool &&
                    (name == "add" || name == "getAndAdd"))
                {
                    fail (callee, "wrong-type",
                          "only a number has '" + name + "', and this is for a 'bool'");
                }
                if (isSend)
                {
                    wrapMessage (node, function);
                }
                checkArguments (node, function->parameters, true);
                if (isSend)
                {
                    requireNewOrName (valueOf (node->lastChild));
                    if (const Node* sent = getSent (node))
                    {
                        leaveName (sent);
                    }
                }
                if (isContextType (type) && name == "add")
                {
                    checkAdded (valueOf (object->next));
                }
                return function->type;
            }

            /** Calls a function of system:Arrays for an array, as in 'values.sort (less)'. */
            bool m_usesCharacters = false;
            bool m_usesIntegers = false;
            bool m_usesComparisons = false;
            bool m_usesLimit = false;       // in a 'tasks within ...'
            bool m_usesDuration = false;    // in a 'case within ...'
            bool m_usesTransaction = false; // also in a file that does not import the class

            /** Calls a function of the module 'system' for a text, as in text.chars (). */
            const Type*
            inferTextCall (Node* node, const std::string& name)
            {
                Node* callee = node->firstChild;
                Node* text = callee->firstChild;
                Symbol* function =
                    m_fullNames.at (std::string (SYSTEM_MODULE) + ":Characters")->members.at (name);
                requireCount (node, name, countChildren (node) - 1, 0);
                m_usesCharacters = true;
                text->next = nullptr;
                callee->next = text;
                node->lastChild = text;
                setCallee (node, function);
                checkArguments (node, function->parameters, true);
                return function->type;
            }

            /** Calls a function of system:Comparisons, as in 'a.compareTo (b)' for numbers. */
            const Type*
            inferComparison (Node* node, const Type* type)
            {
                Node* callee = node->firstChild;
                Node* value = callee->firstChild;
                Symbol* owner = m_fullNames.at (std::string (SYSTEM_MODULE) + ":Comparisons");
                Symbol* function = owner->members.at (type == m_str    ? "compareTexts"
                                                      : type == m_char ? "compareCharacters"
                                                                       : "compareNumbers");
                requireCount (node, type->name + ".compareTo", countChildren (node) - 1, 1);
                Node* other = callee->next;
                if (other->kind == NodeKind::Argument && other->lexeme.text != "other")
                {
                    fail (other, "wrong-arguments", "expected the argument 'other' here");
                }
                m_usesComparisons = true;
                value->next = nullptr;
                callee->next = makeNode (node, NodeKind::Argument, "a", {value});
                node->lastChild = makeNode (other, NodeKind::Argument, "b", {valueOf (other)});
                callee->next->next = node->lastChild;
                function = chooseInstance (node, function, {{"T", type}});
                setCallee (node, function);
                checkArguments (node, function->parameters, true);
                return function->type;
            }

            /** Calls a function of the module 'system' for a type, as in int64.parse (text). */
            const Type*
            inferNumberCall (Node* node, const Type* type, const std::string& name)
            {
                // int8.tryParse is Integers.tryParseInt8, and uint8.parse is Integers.parseUInt8
                std::string owner = type->name;
                std::string suffix =
                    owner[0] == 'u' ? "UI" + owner.substr (2) : "I" + owner.substr (1);
                Symbol* function = m_fullNames.at (std::string (SYSTEM_MODULE) + ":Integers")
                                       ->members.at (name + suffix);
                requireCount (node, owner + "." + name, countChildren (node) - 1, 1);
                m_usesIntegers = true;
                setCallee (node, function);
                checkArguments (node, function->parameters, true);
                return function->type;
            }

            const Type*
            inferSystemCall (Node* node, const std::string& name)
            {
                Node* callee = node->firstChild;
                Node* array = callee->firstChild;
                Symbol* function =
                    m_fullNames.at (std::string (SYSTEM_MODULE) + ":Arrays")->members.at (name);
                requireCount (node, name, countChildren (node) - 1,
                              countChildren (function->node->firstChild->next) - 1);
                Bindings bindings;
                const Node* parameter = getFirstType (function->node);
                bindings[parameter->lexeme.text] = array->type;
                bindings[parameter->next->lexeme.text] = array->type->element;
                array->next = callee->next;
                callee->next = array;
                array->isMarked = !function->node->firstChild->next->firstChild->isConst;
                function = chooseInstance (node, function, bindings);
                setCallee (node, function);
                checkArguments (node, function->parameters, true);
                return function->type;
            }

            static Symbol*
            findFunction (const Symbol* owner, const std::string& name)
            {
                auto found = owner->members.find (name);
                bool isFunction =
                    found != owner->members.end () && found->second->kind == SymbolKind::Function;
                return isFunction ? found->second : nullptr;
            }

            const Type*
            inferSearch (Node* node)
            {
                Node* values = node->firstChild->next;
                Node* value = values->next;
                if (value == nullptr || value->next != nullptr ||
                    value->kind == NodeKind::Argument)
                {
                    fail (node, "wrong-arguments",
                          "'" + node->symbol->name + "' takes one argument, without a name");
                }
                const Type* element = values->type->element;
                requireComparable (node, element, "==");
                expect (value, element);
                if (value->type->is (TypeKind::Optional))
                {
                    fail (value, "may-be-null", "this may be null; check that it is not first");
                }
                return node->symbol->name == "contains" ? m_bool : m_program.getOptional (m_i64);
            }

            void
            requireCount (const Node* call, const std::string& name, std::size_t count,
                          std::size_t expected)
            {
                if (count != expected)
                {
                    fail (call, "wrong-arguments",
                          "'" + name + "' takes " + std::to_string (expected) +
                              (expected == 1 ? " argument" : " arguments") + ", not " +
                              std::to_string (count));
                }
            }

            const Type*
            inferConversion (Node* node, const Type* type)
            {
                requireNoMarks (node);
                Node* argument = requireOneArgument (node);
                const Type* from = infer (argument, nullptr);
                if (from->is (TypeKind::Enum) && type->is (TypeKind::Int))
                {
                    if (from->element == nullptr)
                    {
                        fail (argument, "wrong-type",
                              "'" + from->name +
                                  "' has no numbers; '.index' is the "
                                  "position of a value");
                    }
                    return type;
                }
                if (type == m_char && !from->is (TypeKind::Int))
                {
                    fail (argument, "wrong-type",
                          "only the number of a character converts to char, and this is " +
                              from->name);
                }
                if (from == m_char && type->is (TypeKind::Int))
                {
                    return type;
                }
                if (!from->is (TypeKind::Int) && !from->is (TypeKind::Float))
                {
                    fail (argument, "wrong-type",
                          "only a number converts to " + type->name + ", and this is " +
                              from->name);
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
                    fail (node, "wrong-arguments",
                          "'" + std::string (node->firstChild->lexeme.text) +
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
                    fail (value, "missing-ampersand",
                          "'" + name + "' can change this, so write '&' in front of it");
                }
            }

            void
            requireNoMark (const Node* value, const std::string& name)
            {
                if (value->isMarked)
                {
                    fail (value, "unneeded-ampersand",
                          "'" + name + "' does not change this, so leave out '&'");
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
                const bool isConstructor = isFunction && node->symbol->node->isConstructor;
                std::string name = isConstructor ? node->symbol->owner->name : node->symbol->name;
                // the object is an argument too, but nobody writes it as one
                std::size_t objects = isFunction && !node->symbol->node->isStatic;
                requireCount (node, name, countChildren (node) - 1 - objects,
                              parameters.size () - objects);
                Node* child = node->firstChild->next;
                for (Symbol* parameter : parameters)
                {
                    if (!parameter->isCaptured && node->symbol->enclosing == nullptr)
                    {
                        checkArgumentName (child, name, parameter, parameters);
                    }
                    Node* value = valueOf (child);
                    expect (value, parameter->type);
                    if (isReleasable (value->type) && !isFunction && !parameter->isReference)
                    {
                        requireNoMark (value, name);
                        takeOver (value, node);
                        child->type = value->type;
                        child = child->next;
                        continue;
                    }
                    if (holdsContext (parameter->type) && !isFunction && !parameter->isReference)
                    {
                        requireNoMark (value, name);
                        giveContext (value, node);
                        child->type = value->type;
                        child = child->next;
                        continue;
                    }
                    if (isReleasable (value->type))
                    {
                        requireName (value);
                    }
                    if (parameter->name == "this" && isFunction && getRoot (value) == nullptr)
                    {
                        checkNewObject (value, node->symbol);
                    }
                    else if (!isFunction && parameter->isReference)
                    {
                        checkReferenceField (value, name, parameter);
                        requireNoSliceInReference (value);
                    }
                    else if (isFunction && parameter->isMutable)
                    {
                        requireMutable (value, parameter->name == "this" ? node : nullptr);
                        if (!isA (value->type, parameter->type))
                        {
                            fail (value, "wrong-type",
                                  "'" + parameter->name +
                                      "' can change this, so it has "
                                      "to be " +
                                      parameter->type->name + " exactly");
                        }
                        requireMark (value, name);
                    }
                    else
                    {
                        requireNoMark (value, name);
                        if (value->type != parameter->type &&
                            parameter->type->is (TypeKind::Optional))
                        {
                            requireCopy (value, false); // it goes into a new place
                        }
                    }
                    if (!isFunction && !parameter->isReference)
                    {
                        requireOwn (value, node->symbol, parameter->type);
                        requireNoAlias (value, parameter->type);
                        requireCopy (value, false);
                        requireNoSlice (value);
                        if (node->symbol->isException && holdsPointers (parameter->type) &&
                            regionOf (value) != STATIC_REGION)
                        {
                            fail (value, "lives-longer",
                                  "an exception outlives the memory of its function, so its "
                                  "text has to be a literal");
                        }
                    }
                    if (isFunction && holdsReferences (node->symbol->type))
                    {
                        requireNoSliceInReference (value); // the result could refer to it
                    }
                    child->type = value->type;
                    child = child->next;
                }
                if (isFunction)
                {
                    checkSeparate (node, parameters);
                    addHandedOver (node);
                }
            }

            /**
             * Checks that an object which others can inherit from shares nothing with another name.
             * Nobody sees what is in it, so nobody could tell what changes with it.
             */
            void
            requireOwn (const Node* value, const Symbol* symbol, const Type* type)
            {
                bool isInOpen = hasOwnArrays (symbol->type) && !isContextType (symbol->type) &&
                                holdsSlices (type);
                if ((isInOpen || holdsOpen (type)) && !isFresh (value))
                {
                    fail (value, "missing-copy",
                          isInOpen ? "a '" + symbol->name +
                                         "' needs arrays and objects of its own; use 'copy'"
                                   : "this needs an object of its own; use 'copy'");
                }
            }

            /** Checks the call of a function of an object that nobody has a name for. */
            void
            checkNewObject (const Node* value, const Symbol* function)
            {
                if (function->isReference)
                {
                    fail (value, "lives-longer",
                          "the result of '" + function->name +
                              "' refers to this object, "
                              "which is gone after this line; give it a name first");
                }
                if (!function->parameters[0]->isMutable)
                {
                    return;
                }
                const Node* object = value;
                if (object->kind != NodeKind::Call)
                {
                    fail (value, "cannot-change", "this cannot change");
                }
                if (function->type == m_nothing)
                {
                    fail (value, "unused-result",
                          "'" + function->name +
                              "' changes an object that nobody keeps, so "
                              "the change is lost; give it a name first");
                }
                if (canChangeOthers (object))
                {
                    fail (value, "missing-copy",
                          "'" + function->name +
                              "' changes this object, which can share its arrays with "
                              "others; use 'copy'");
                }
            }

            /** Checks what a field with '&' gets: an object that has a name. */
            void
            checkReferenceField (const Node* value, const std::string& name, const Symbol* field)
            {
                if (getRoot (value) == nullptr)
                {
                    fail (value, "lives-longer",
                          "'" + field->name +
                              "' refers to this object, which is gone after "
                              "this line; give it a name first");
                }
                if (isHandedOut (value))
                {
                    fail (value, "still-used",
                          "a part that a function hands out so that it can change is only "
                          "used in this statement, so nothing can refer to it");
                }
                if (value->type != field->type)
                {
                    fail (value, "wrong-type",
                          "'" + field->name + "' refers to this, so it has to be " +
                              field->type->name + " exactly");
                }
                if (field->isMutable)
                {
                    requireMutable (value);
                    requireNoGuarded (value);
                    requireMark (value, name);
                }
                else
                {
                    requireNoMark (value, name);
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
                        fail (argument, "wrong-arguments",
                              "expected the argument '" + parameter->name + "' of '" + function +
                                  "' here");
                    }
                    return;
                }
                if (parameter->name == "this" ||
                    (argument->kind == NodeKind::Name && argument->lexeme.text == parameter->name))
                {
                    return;
                }
                for (const Symbol* other : parameters)
                {
                    if (other != parameter && other->type == parameter->type &&
                        !other->isCaptured && other->name != "this")
                    {
                        fail (argument, "wrong-arguments",
                              "'" + parameter->name + "' and '" + other->name + "' of '" +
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
                    const Node* root = getRoot (values[i]);
                    if (root == nullptr)
                    {
                        continue; // a new object, which has no other name
                    }
                    for (std::size_t j = 0; j < values.size (); ++j)
                    {
                        if (i == j)
                        {
                            continue;
                        }
                        // two elements of an array are compared when the program runs
                        bool bothElements = parameters[j]->isMutable &&
                                            values[i]->kind == NodeKind::Index &&
                                            values[j]->kind == NodeKind::Index &&
                                            (getRoot (values[j]) == nullptr ||
                                             getRoot (values[j])->symbol != root->symbol ||
                                             getOverlap (values[i], values[j]) != Overlap::Unknown);
                        requireUnused (values[i], values[j]);
                        const Type* type = parameters[j]->type;
                        // a lambda would still see a number as it was before
                        bool isShared = parameters[j]->isMutable || holdsSlices (type) ||
                                        parameters[j]->isCaptured ||
                                        (!isPlain (type) && getRoot (values[j]) != nullptr);
                        // findLinkPairs () has the links to compare
                        bool areApart = isHandedOut (values[i]) && getRoot (values[j]) != nullptr &&
                                        !isSliceCall (values[j]) &&
                                        isUsedApart (values[i], values[j]);
                        if (!bothElements && !areApart && isShared &&
                            uses (values[j], root->symbol))
                        {
                            if (parameters[j]->isCaptured)
                            {
                                fail (values[i], "still-used",
                                      "a lambda of this call uses '" + root->symbol->name +
                                          "', so '" + node->symbol->instance->source->name +
                                          "' cannot change it");
                            }
                            fail (values[j], "still-used",
                                  "'" + root->symbol->name + "' is also changed through '" +
                                      parameters[i]->name + "'");
                        }
                    }
                }
                for (const auto& [first, second] : findLinkPairs (node))
                {
                    if (first->kind == NodeKind::Name && second->kind == NodeKind::Name &&
                        first->symbol == second->symbol)
                    {
                        fail (second, "still-used",
                              "what '" + first->symbol->name +
                                  "' leads to is also in another argument, and '" +
                                  node->symbol->name + "' changes one of them");
                    }
                    for (const Node* link : {first, second})
                    {
                        if (hasCall (link))
                        {
                            fail (link, "still-used",
                                  "the program checks that two links here are not the same; "
                                  "give this one a name first");
                        }
                    }
                }
            }

            /** Whether an expression calls more than what gives a part of a Context to read it. */
            static bool
            hasCall (const Node* node)
            {
                if (node->kind == NodeKind::Call && findContextPart (node) != node)
                {
                    return true;
                }
                const Node* child = node->firstChild;
                if (node->kind == NodeKind::Call)
                {
                    child = child->next; // the name of the function
                }
                for (; child != nullptr; child = child->next)
                {
                    if (hasCall (child))
                    {
                        return true;
                    }
                }
                return false;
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
                if (name == "check")
                {
                    Node* condition = node->firstChild->next;
                    if (condition != nullptr && condition->kind != NodeKind::Argument &&
                        condition->next != nullptr && condition->next->next == nullptr &&
                        condition->next->kind == NodeKind::Argument &&
                        condition->next->firstChild->kind == NodeKind::TypeName)
                    {
                        takeErrorKind (node, condition);
                    }
                    Node* argument = requireOneArgument (node);
                    if (infer (argument, m_bool) != m_bool)
                    {
                        fail (argument, "wrong-type", "'check' needs a bool");
                    }
                    return m_nothing;
                }
                if (name == "copy")
                {
                    Node* argument = requireOneArgument (node);
                    const bool hasTarget = std::exchange (m_hasTarget, false);
                    const Type* type = infer (argument, hint);
                    if (holdsContext (type))
                    {
                        failSecondName (node, type);
                    }
                    requireNoException (node, type);
                    bool isObject =
                        isInPlace (type->is (TypeKind::Optional) ? type->element : type);
                    if (!holdsPointers (type) && !isObject && node->instance != nullptr &&
                        !isReleasable (type))
                    {
                        // other types need it, and here it is the value itself
                        Node* next = node->next;
                        *node = *argument;
                        node->next = next;
                        return type;
                    }
                    if (!holdsPointers (type) && !isObject)
                    {
                        fail (node, "cannot-copy",
                              type->name + " is always copied, so '" + name + "' does nothing");
                    }
                    if (isSingletonType (type))
                    {
                        fail (node, "cannot-copy",
                              "'" + type->name +
                                  "' is a singleton, so there is no second one; copy what you "
                                  "need of it");
                    }
                    if (holdsMutableReferences (type))
                    {
                        fail (node, "cannot-copy",
                              "'" + type->name +
                                  "' can change what it refers to, and only "
                                  "one object may do that, so it cannot be copied");
                    }
                    if (isOnlyLinks (type))
                    {
                        m_linkCopies.push_back (node);
                    }
                    if (isReleasable (type) && !m_isHandingOver)
                    {
                        fail (node, "cannot-copy",
                              "'" + type->name +
                                  "' is released by its owner, and each copy would release the "
                                  "same thing");
                    }
                    if (hasTarget && m_targetArray != nullptr && !holdsReferences (type))
                    {
                        node->array = m_targetArray;
                        node->context = STATIC_REGION; // it is there as long as the array
                        node->isOutward = true;
                    }
                    else if (hasTarget)
                    {
                        // to where the value goes, and not into the current context
                        node->context = m_target == nullptr          ? 0
                                        : m_target->maker != nullptr ? STATIC_REGION
                                                                     : m_target->depth;
                        node->isOutward = node->context != m_context;
                    }
                    if (node->isOutward && holdsReferences (type))
                    {
                        fail (node, "cannot-copy", describeReferring (type));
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
                                return m_program.getSlice (type->element); // not a T[max]
                            }
                        }
                    }
                    fail (node, "wrong-contract",
                          "'visited' only works in an 'invariant', with the array that its "
                          "loop goes through");
                }
                if (name == "array")
                {
                    Node* count = node->firstChild->next;
                    if (count != nullptr && count->next == nullptr &&
                        count->kind == NodeKind::Argument && count->lexeme.text == "max")
                    {
                        if (hint == nullptr || !hint->isCapped)
                        {
                            fail (node, "wrong-type",
                                  "this makes a T[max], so write the type, as in 'int64[max] "
                                  "values = array (max: 10)'");
                        }
                        Node* maximum = count->firstChild;
                        node->firstChild->next = maximum;
                        node->lastChild = maximum;
                        expect (maximum, m_i64);
                        return hint;
                    }
                    if (count == nullptr || count->next == nullptr ||
                        count->next->next != nullptr || count->kind == NodeKind::Argument ||
                        count->next->kind == NodeKind::Argument)
                    {
                        fail (node, "wrong-type",
                              "write 'array (count, value)' or 'array (max: ...)'");
                    }
                    expect (count, m_i64);
                    if (hint != nullptr && isFixed (hint) && computeLength (count) != hint->length)
                    {
                        fail (count, "wrong-type",
                              hint->name + " has " + std::to_string (hint->length) + " elements");
                    }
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
                    requireNoReferences (value, m_program.getSlice (element));
                    requireOneEach (value, element, false); // it makes a copy for each
                    requireNoAlias (value, element);
                    requireNoSlice (value);
                    requireCopy (value, false);
                    return hint != nullptr && isFixed (hint) ? hint : m_program.getSlice (element);
                }
                fail (node, "number-too-large", "'" + name + "' does not work here");
            }

            /** The functions that change an array, with their parameters. */
            static const std::map<std::string, std::vector<std::string>>&
            getArrayFunctions ()
            {
                static const std::map<std::string, std::vector<std::string>> PARAMETERS = {
                    {"append", {"value"}},
                    {"appendAll", {"others"}},
                    {"insert", {"index", "value"}},
                    {"removeLast", {}},
                    {"removeAt", {"index"}},
                    {"removeSwap", {"index"}},
                    {"removeRange", {"from", "to"}},
                    {"truncate", {"length"}},
                    {"clear", {}},
                    {"resize", {"length", "value"}},
                    {"fill", {"value"}},
                    {"swap", {"i", "j"}},
                    {"reverse", {}},
                    {"reserve", {"count"}},
                    {"shrinkToFit", {}},
                    {"setMaxLength", {"count"}}};
                return PARAMETERS;
            }

            /** A function that changes an array, such as values.insert (index: 0, value: x). */
            const Type*
            inferArrayChange (Node* node, const std::string& name)
            {
                Node* slice = node->firstChild->next;
                const Type* type = slice->type;
                const std::vector<std::string>& parameters = getArrayFunctions ().at (name);
                takeArguments (node, parameters);
                if (isSliceCall (slice))
                {
                    fail (slice, "cannot-change", "a part made with 'slice' is only for reading");
                }
                m_isReserve = name == "reserve";
                attemptReserve (slice);
                Node* argument = slice->next;
                for (const std::string& parameter : parameters)
                {
                    if (parameter == "value" || parameter == "others")
                    {
                        if (name == "fill" || name == "resize")
                        {
                            requireOneEach (argument, type->element,
                                            hasChangingSlices (type->element));
                        }
                        if (name == "appendAll")
                        {
                            requireOneEach (argument, type->element, false);
                        }
                        checkNewElement (slice, argument,
                                         parameter == "value" ? type->element : type);
                    }
                    else
                    {
                        expect (argument, m_i64);
                    }
                    argument = argument->next;
                }
                return takesOut (node) ? type->element : m_nothing;
            }

            /**
             * Checks that the elements of an array do not all become the same object, or share an
             * array that can change.
             */
            void
            requireOneEach (const Node* value, const Type* element, bool isShared)
            {
                if (holdsOpen (element) || isShared)
                {
                    fail (value, "wrong-type",
                          std::string ("each element needs an ") + (isShared ? "array" : "object") +
                              " of its own, so add them one by one");
                }
            }

            /** Checks what an array gets: one element, or an array whose elements are copied. */
            void
            checkNewElement (Node* slice, Node* value, const Type* type)
            {
                const Type* element = slice->type->element;
                m_target = getOwner (slice);
                m_hasTarget = true;
                m_targetArray = findHome (slice);
                requireKnownHome (slice, m_targetArray, slice->type->element);
                m_targetArray = m_targetArray != nullptr ? m_targetArray : findOther (slice);
                try
                {
                    if (type == element)
                    {
                        expect (value, type);
                    }
                    else
                    {
                        // the elements are copied, so it can be a T[] or a T[max]
                        const Type* plain = m_program.getSlice (element);
                        const Type* actual = infer (value, plain);
                        if (!actual->is (TypeKind::Slice) || actual->element != element)
                        {
                            fail (value, "wrong-type",
                                  "expected " + plain->name + ", but this is " + actual->name);
                        }
                    }
                }
                catch (const Mistake&)
                {
                    m_hasTarget = false;
                    throw;
                }
                m_hasTarget = false;
                if (canHaveLinks (m_target))
                {
                    countLinks (value);
                }
                addDestination (value, Destination{m_target, nullptr, nullptr, m_targetArray});
                requireNoAlias (value, element);
                // so nothing else has the arrays in an array that can change
                if (hasChangingSlices (element) && canChangeOthers (value))
                {
                    fail (value, "missing-copy",
                          "an array that can change needs elements of its own; use 'copy'");
                }
                if (type == element)
                {
                    requireCopy (value, true);
                    requireNoSlice (value);
                }
                if (holdsPointers (element))
                {
                    requireLiteralInException (slice, value);
                    requireOutlives (value, slice, element);
                }
            }

            /**
             * Checks the number of arguments and their names. Several have names, but for 'swap',
             * where their order does not matter. Afterwards only the values are there.
             */
            void
            takeArguments (Node* node, const std::vector<std::string>& parameters)
            {
                bool isNamed = parameters.size () == 2 && parameters[0] != "i";
                std::string form;
                for (const std::string& parameter : parameters)
                {
                    form += (form.empty () ? "" : ", ") + parameter + (isNamed ? ": ..." : "");
                }
                form = "write '" + node->symbol->name + " (" + form + ")'";
                Node* before = node->firstChild->next;
                for (const std::string& parameter : parameters)
                {
                    Node* argument = before->next;
                    if (argument == nullptr)
                    {
                        fail (node, "wrong-arguments", form);
                    }
                    bool hasName = argument->kind == NodeKind::Argument;
                    bool isSame = argument->lexeme.text == parameter &&
                                  (hasName || argument->kind == NodeKind::Name);
                    if (isNamed ? !isSame : hasName)
                    {
                        fail (argument, "wrong-arguments", form);
                    }
                    if (hasName)
                    {
                        Node* value = argument->firstChild;
                        value->next = argument->next;
                        before->next = value;
                        if (node->lastChild == argument)
                        {
                            node->lastChild = value;
                        }
                        argument = value;
                    }
                    before = argument;
                }
                if (before->next != nullptr)
                {
                    fail (before->next, "wrong-arguments", form);
                }
            }

            const Type*
            inferPrint (Node* node)
            {
                for (Node* child = node->firstChild->next; child != nullptr; child = child->next)
                {
                    if (child->kind == NodeKind::Argument)
                    {
                        fail (child, "wrong-arguments", "the arguments of 'print' have no names");
                    }
                    const Type* type = infer (child, nullptr);
                    if (!type->is (TypeKind::Int) && !type->is (TypeKind::Float) &&
                        type != m_bool && type != m_char && type != m_str)
                    {
                        fail (child, "wrong-type",
                              "'print' cannot write " + type->name +
                                  (type->is (TypeKind::Enum)
                                       ? "; '.index' is the position of a value"
                                       : ""));
                    }
                }
                return m_nothing;
            }

            const Type*
            inferOld (Node* node, const Type* hint)
            {
                if (!m_inEnsures || m_inOld)
                {
                    fail (node, "wrong-contract", "'old' only works in 'ensures'");
                }
                Node* argument = requireOneArgument (node);
                m_inOld = true;
                const Type* type = nullptr;
                // it is evaluated before the call, whatever the rest of the contract asks first
                std::set<Symbol*> present;
                std::swap (present, m_present);
                try
                {
                    type = infer (argument, hint);
                    std::swap (present, m_present);
                }
                catch (const Mistake&)
                {
                    m_inOld = false;
                    throw;
                }
                m_inOld = false;
                requireBeforeCall (argument);
                if (isReleasable (type))
                {
                    fail (node, "wrong-release",
                          "'old' cannot keep an object that is released; use single values");
                }
                if (holdsReferences (type))
                {
                    fail (node, "wrong-contract",
                          "'old' cannot keep what an object refers to; use single values");
                }
                if (holdsSlices (type))
                {
                    fail (node, "wrong-contract",
                          std::string ("'old' cannot keep ") +
                              (isOpen (type) ? "an object that others inherit from"
                                             : "the elements of an array") +
                              "; use single values");
                }
                return type;
            }

            void
            requireBeforeCall (const Node* node)
            {
                if (node->kind == NodeKind::Name && node->symbol != nullptr &&
                    (node->symbol->name == "result" || m_bound.count (node->symbol) != 0))
                {
                    fail (node, "wrong-contract",
                          "'" + node->symbol->name + "' does not exist before the call");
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
