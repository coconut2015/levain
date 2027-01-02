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
#pragma once

#include "node.hpp"
#include "syntax_tree.hpp"
#include "system.hpp"

#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace levain
{
    enum class TypeKind
    {
        Nothing, // of a call without a result
        Bool,
        Int,
        Float,
        Char, // of Unicode, but for the halves of a pair in UTF-16
        Str,
        Enum, // with the bits of what it is stored in
        Class,
        Slice,
        Optional,
        Range,
        None,     // of the value null, before it is known what is missing
        Function, // of a parameter that is a function: the one lambda that it stands for
        Constant, // no type, but a value in the place of one, as in Grid<int64, 8>
        Task,     // a call that runs at the same time, with the type of its result
        Link, // to an object in a Context<T>, which has the type 'element'; counted as a text is
    };

    /** A type. Each type exists once, so types are compared by their addresses. */
    struct Type
    {
        TypeKind kind;
        std::string name;
        int bits = 0;
        bool isSigned = false;
        bool isCapped = false;         // of a slice: a T[max], which never gets longer than that
        std::int64_t length = -1;      // of a slice: that of a T[SIZE], which is kept in place
        // of a slice, an optional, a range, a constant, a task or a link; the numbers of an enum
        const Type* element = nullptr;
        Symbol* symbol = nullptr; // of a class, an enum, a constant or a lambda

        bool
        is (TypeKind other) const
        {
            return kind == other;
        }
    };

    enum class SymbolKind
    {
        Variable,
        Constant,
        Function,
        Class,
        Enum,
        EnumValue,
        Builtin,
    };

    /** The region of memory that is never released, such as that of string literals. */
    constexpr int STATIC_REGION = -1;

    /** How much of an array changes. */
    enum class Extent
    {
        Elements,
        Length,  // and the elements
        Maximum, // all of it, also the largest length of a T[max]
    };

    /** Keeps symbols in the order in which they were made, so not by their places in memory. */
    struct ByOrder
    {
        bool operator() (const Symbol* left, const Symbol* right) const;
    };

    /** What is changed of a variable. */
    struct Change
    {
        bool isWhole = false;            // any part of it
        Extent extent = Extent::Elements; // of an array
        /** Only these, of an object, and how much of them if they are arrays. */
        std::map<const Symbol*, Extent, ByOrder> fields;

        /** Returns whether there was something new in it. */
        bool add (const Change& other);
    };

    /** Keeps symbols in the order of their names, which is the same each time. */
    struct ByName
    {
        bool operator() (const Symbol* left, const Symbol* right) const;
    };

    /** Some of the exceptions that a piece of code can throw. */
    struct Thrown
    {
        Symbol* symbol = nullptr;
        /** Whether each class that inherits from it is meant too, also one that comes later. */
        bool isOpen = false;
        /** Of an open one: the classes without which it is, with all that inherit from them. */
        std::set<const Symbol*, ByName> without;

        bool operator< (const Thrown& other) const;

        /** Whether it has all that another one has. */
        bool covers (const Thrown& other) const;

        /** Its name for messages. */
        std::string describe () const;
    };

    /** The exceptions that a piece of code can throw, and the way that each takes. */
    typedef std::map<Thrown, std::string> Exceptions;

    /**
     * Adds some, unless they are there already. There is only one open entry for each class, so
     * there are never many.
     */
    bool addThrown (Exceptions& exceptions, const Thrown& thrown, const std::string& way);

    /** What a 'catch' for a class gets of some exceptions, and what gets past it. */
    std::optional<Thrown> getCaught (const Thrown& thrown, const Symbol* handler);
    std::optional<Thrown> getUncaught (const Thrown& thrown, const Symbol* handler);

    /** Whether an 'ensures (throws ...)' can be about some exceptions. */
    bool canFit (const Node* promise, const Thrown& thrown);

    /** Whether a class is the one that all exceptions inherit from. */
    bool isAnyException (const Symbol* symbol);

    /**
     * Whether this is the 'try' that a 'tasks' block becomes, whose 'finally' waits for the tasks.
     */
    bool isTasks (const Node* statement);

    /** Whether it is a loop with '@parallel', whose rounds run in several tasks. */
    bool isParallel (const Node* statement);

    /** Whether a 'case' of a 'wait' is for a time, and not for a queue. */
    bool isLimit (const Node* part);

    /** Whether this is the 'try' that a 'tasks within ...' has around it. */
    bool isLimited (const Node* statement);

    /** The tasks that a piece of code starts, but for those of other 'tasks' blocks in it. */
    std::vector<const Node*> findStarts (const Node* code);

    /** Whether a 'finally' waits for the tasks of the block around it before all else. */
    bool startsWithJoin (const Node* last);

    /** Whether some code can wait for a task, also in what it calls. 'findFacts' comes first. */
    bool canWait (const Node* code);

    /** Whether a function can wait, also in an invariant that it checks at its end. */
    bool canWait (const Symbol* function);

    /** The same for what it does itself, and not for the parts in it. */
    bool canWaitItself (const Node* code);

    /** Whether a type is the class that says what became of a 'transaction'. */
    bool isTransactionType (const Type* type);

    /** Whether it is a Context<T>, which has memory of its own. */
    bool isContextType (const Type* type);

    /** Whether a class or an interface says '@shared'. */
    bool isMarkedShared (const Symbol* symbol);

    /** Whether a class or an interface says '@immutable', so that a copy can share its arrays. */
    bool isImmutable (const Symbol* symbol);

    /** What can change in a field of an '@immutable' class, though it is 'const', or nothing. */
    std::string getChanging (const Symbol* field);

    /**
     * Why several tasks cannot use an object of a class at once, or nothing if they can. What is in
     * a 'const' field can never change, so only the fields of the class itself have to be 'const'.
     */
    std::string getUnshared (const Symbol* symbol);

    /** The same for one of its fields. */
    std::string getUnsharedField (const Symbol* field);

    /** Whether this is a MessageQueue<T>. */
    bool isQueueType (const Type* type);

    /** Whether this is an Atomic<T>. */
    bool isAtomicType (const Type* type);

    /** Whether several tasks can change an object at once, although it is 'const'. */
    bool isForTasks (const Type* type);

    /** Whether this is what the functions of a MessageQueue<T> or an Atomic<T> are made of. */
    bool isSharedCall (const Node* node);

    /** Whether such a call looks into one of them, and is not only a 'wait' for some time. */
    bool usesShared (const Node* node);

    /** The name of a context that a 'send' of a MessageQueue<T> hands over, or nothing. */
    const Node* getSent (const Node* call);

    /** Whether this is a SharedContext<T> or a ReadWriteContext<T>. Only a 'synchronized' block
     * looks into it. */
    bool isSharedType (const Type* type);

    /** Whether this is a ReadWriteContext<T>, which several tasks can read at the same time. */
    bool isReadWriteType (const Type* type);

    /** Whether this is a PublishedContext<T>, whose readers have a version and no lock. */
    bool isPublishedType (const Type* type);

    /** Whether a 'synchronized' block takes this only to read a version of it, without a lock. */
    bool isVersion (const Node* locked);

    /** What a 'synchronized' block declares for each context that it has locked. Others have none.
     */
    std::vector<const Node*> getLocks (const Node* block);

    /** Whether a 'synchronized' block can change something that it has locked. */
    bool changesLocked (const Node* block);

    /**
     * Whether this is what the functions of Context<T> for links are made of, such as
     * 'Memory.get (this, link)'. The linked objects are no part of the content, so the result
     * depends on more than the arguments.
     */
    bool isLinkCall (const Node* node);

    /**
     * Whether a value has a Context<T> of its own, or is one. So it has one owner. Can leave out
     * those that only a 'synchronized' block reaches.
     */
    bool holdsContext (const Type* type, bool countsShared = true);

    /** Whether one place is the other one, or has it in one of its fields. */
    bool arePartsOfEachOther (const Node* first, const Node* second);

    /** How a program writes a place, as 'this.shop'. */
    std::string describePlace (const Node* place);

    /** The name in '@context (shop)' if a block or its annotation has one, or nothing. */
    const Node* getNamedContext (const Node* node);

    /** Whether a variable is declared without a value, which a 'transaction' gives it. */
    bool isLater (const Symbol* symbol);

    /** Whether it is the class 'Error' or 'Exception', whose objects know where they are from. */
    bool hasOrigin (const Symbol* symbol);

    /** The kinds of errors that a check can make. Each has a class in the module 'system'. */
    enum ErrorKind : unsigned
    {
        CHECK_ERROR = 1,
        CONTRACT_ERROR = 2,
        INDEX_ERROR = 4,
        ARITHMETIC_ERROR = 8,
        BROKEN_OBJECT_ERROR = 16,
        OUT_OF_MEMORY_ERROR = 32,
        TIMEOUT_ERROR = 64, // no program sees it
        /** What 'never errors' is about. */
        PROVABLE_ERRORS = 31,
        ALL_ERRORS = 63
    };

    /** The kinds that a class for errors stands for: all for 'Error', and else one. */
    unsigned getErrorKinds (const Symbol* symbol);

    /** The kind of error of a contract, or of a call of 'check', if it does not hold. */
    ErrorKind getErrorKind (const Node* condition);

    /** What a caller has to know about a function besides its contract. */
    struct Facts
    {
        std::map<const Symbol*, Change, ByOrder> changes; // by parameter
        std::map<const Symbol*, Change, ByOrder> changesBeforeException;
        std::map<const Symbol*, Change, ByOrder>
            handedOut;                         // what others can change through the result
        std::set<const Symbol*> resultOrigins; // the parameters whose memory the result can use
        /**
         * The parameters and singletons of which it can count a text or an array, since it keeps or
         * returns a part of them. The counters have no locks.
         */
        std::set<const Symbol*> counted;
        /** Those for which it can get or free memory, which belongs to somebody else. */
        std::set<const Symbol*> refilled;
        /**
         * Those of both for which that is not only in contexts that they have. Such a context has
         * memory and counters of its own.
         */
        std::set<const Symbol*> outside;
        /** The parameters with a Context<T> in which it lets a task get or free memory. */
        std::set<const Symbol*> lent;
        /** The parameters with a Context<T> that it can replace as a whole. */
        std::set<const Symbol*> replaced;
        bool looksAround = false; // its result depends on more than its arguments
        bool mayNotEnd = false;
        /** Whether it can wait for a task, so that the one it runs in can stop there. */
        bool waits = false;
        /** Whether it calls a function of another object that an error can have left broken. */
        bool needsWhole = false;
        /** The classes whose objects it expects to be whole, of those that it gets. */
        std::set<const Symbol*, ByName> needed;
        /** The classes of which it can hand out an object that an error has left broken. */
        std::set<const Symbol*, ByName> handsOutBroken;
        /**
         * What it returns, if it does nothing else and that is simple, as in 'return this.balance'.
         * Only its own module knows this.
         */
        const Node* value = nullptr;
        std::string error; // the first check that is not proved, set by the prover
        std::map<unsigned, std::string> errorsByKind; // the same for the checks of each kind
        /** The same for what it can end with while it stops, which no 'catch' gets. */
        std::map<unsigned, std::string> errorsInStop;
    };

    /** A template with the types that it is used with. It has code of its own. */
    struct Instance
    {
        const Symbol* source = nullptr; // the template
        std::vector<const Type*> types;
        Symbol* symbol = nullptr;  // the class or function that it is
        const Node* use = nullptr; // where it was needed first
        std::vector<const Node*> uses; // one for each module and each template that needs it

        void addUse (const Node* node);

        /** Whether a class or an enum is one of the types, or a part of them. */
        bool has (const Symbol* symbol) const;
    };

    /** Something with a name. */
    struct Symbol
    {
        SymbolKind kind;
        std::size_t order = 0; // how many symbols were made before it
        std::string name; // with the class in front, as in Account.withdraw
        Node* node = nullptr;
        Symbol* owner = nullptr; // the class of a function or a constant
        const Type* type = nullptr; // of a variable or a class; the result of a function
        bool isTemplate = false;    // a class or a function that needs types first
        const Instance* instance = nullptr; // of a class or a function that comes from a template

        // variables
        bool isMutable = false; // also of a result with '&'
        bool isReference = false; // a field or a result that is a part of somebody else's object
        const Node* source = nullptr; // of a variable that is only another name for something
        /** The function that makes the object, if this variable stands for a singleton. */
        Symbol* maker = nullptr;
        bool isParameter = false;
        bool isCaptured = false; // a parameter that nobody wrote, for what a lambda uses
        /**
         * Whether the function can leave something in this parameter that it made in the current
         * context, so that the object has to live there too.
         */
        bool getsNewMemory = false;
        /** The other parameters of which the function can leave something in this one. */
        std::set<const Symbol*> kept;
        /**
         * The parameters and the variables with a Context<T> that some of what a variable or a
         * result has can come from, also if that is in something new.
         */
        std::set<const Symbol*> comesFrom;
        int depth = 0;  // how many context blocks enclose the declaration
        int region = 0; // the innermost context that its value can point into
        bool isBorrowed = false;   // a text that somebody else keeps as long as it is needed
        bool isHandedOver = false; // a text that its last use takes
        bool isLent = false;       // a variable in a 'tasks' block that one of its tasks can use
        /** Whether its object is released at the end of the block, unless it is handed over. */
        bool isOwner = false;

        // functions
        std::vector<Symbol*> parameters;
        /** Whether the result can have something that was made in the current context. */
        bool returnsNewMemory = false;
        /** The parameters of which the result can have something, without a copy. */
        std::set<const Symbol*> returned;
        /** The function that a lambda is written in. A lambda is a function of its own. */
        Symbol* enclosing = nullptr;
        int lambdaCount = 0; // how many are written in this one
        /** The parameters that are functions. The others are all that is left when running. */
        std::vector<Symbol*> functions;
        /**
         * Of a lambda: the parameters that hold what it uses of the function around it. Of a
         * parameter that is a function: the ones that hold the same for its lambda.
         */
        std::vector<Symbol*> captures;
        /** Of a lambda: the variables of the function around it that these are. */
        std::vector<const Symbol*> sources;
        /** For a function that others can replace, what is written. Of what a 'catch' has caught:
           what it can be. */
        Exceptions exceptions;
        /** The same for what the program has now, whatever is written. */
        Exceptions exceptionsNow;
        bool allocates = false;
        bool prints = false;
        bool isMain = false;
        bool isTest = false;         // 'levain test' runs it
        bool expectsError = false;   // a test that has to end with an error
        const Node* expectedError = nullptr; // its kind, if it has to be of one
        const Node* expectedException =
            nullptr; // the class of the exception that a test has to end with
        std::string skipReason;              // why a test is not run, or nothing
        int timeLimit = 60000;               // how many milliseconds a test can take
        bool isVirtual = false;              // other classes can replace it
        bool isAbstract = false;             // and have to, since it has no body
        Symbol* overridden = nullptr;        // the function of the base class that it replaces
        bool isPromised = false;             // an interface asks for it
        /** Whether it is 'next' of a MutableIterator, which only a loop calls. */
        bool isStep = false;
        /** Whether a variable is an element itself, which 'next' of an iterator has handed out. */
        bool isElement = false;
        /** The functions of interfaces that call this one, if only the interface is known. */
        std::vector<Symbol*> callers;
        /** A class that has one object in the whole program, or its 'getInstance', which makes it.
         */
        bool isSingleton = false;
        Symbol* singleton = nullptr; // the variable for that object
        /** The singletons that it uses, also through other functions. */
        std::set<const Symbol*, ByName> singletons;
        bool changesSingletons = false;
        bool locks = false;         // whether it looks into a SharedContext, also through others
        bool changesLocked = false; // and can change what is in there
        Facts facts;

        // classes
        std::vector<Symbol*> fields;
        /** The functions and constants, by their names without the class. */
        std::map<std::string, Symbol*, std::less<>> members;
        bool isException = false;
        /** Whether this is the class 'Error', or one that inherits from it. */
        bool isError = false;
        Symbol* base = nullptr; // the class that it inherits from, whose fields come first
        /** Whether it is an interface, so only a promise about other classes. */
        bool isInterface = false;
        /** The interfaces that it has itself, without those of its base class and of these. */
        std::vector<Symbol*> interfaces;
        /** Those of them whose name can stand for an object of this class. */
        std::vector<Symbol*> open;
        /** Whether values can have this interface as their type, so that it is in the C++ too. */
        bool isUsed = false;
        /** The function with the invariants that the class has itself, or nothing. */
        Symbol* invariant = nullptr;
        /**
         * Of a Context<T>: stands for all objects that links lead to, as if they were in a field.
         * It is not in 'fields', and only says what changes and what a name refers to.
         */
        Symbol* linked = nullptr;
        /** What releases an object of this class, if somebody has to. */
        Symbol* release = nullptr;
        /** For each function of these interfaces, also of theirs, the one of this class. */
        std::vector<std::pair<Symbol*, Symbol*>> entries;
        /** Whether others can inherit from it. Then its objects have a piece of memory each. */
        bool isOpen = false;

        // enums
        std::vector<Symbol*> values;
        /** Of a value: what it is stored as, such as "-1". Of a constant: its number, if known. */
        std::string number;
        int index = 0;      // of a value: its position

        Symbol*
        findField (std::string_view fieldName) const
        {
            for (Symbol* field : fields)
            {
                if (field->name == fieldName)
                {
                    return field;
                }
            }
            return nullptr;
        }

        /** Whether the result is a part of the object that the caller can change. */
        bool
        handsOut () const
        {
            return kind == SymbolKind::Function && isReference && isMutable;
        }

        // one that hands out a part changes nothing itself, but for an iterator that moves on
        bool
        changesArguments () const
        {
            if (handsOut () && !isStep)
            {
                return false;
            }
            for (const Symbol* parameter : parameters)
            {
                if (parameter->isMutable)
                {
                    return true;
                }
            }
            return false;
        }
    };

    /** A mistake in a program, at a place in the source. */
    struct Diagnostic
    {
        std::string path;
        int line;
        int column;
        const char* name; // the same for all mistakes of a kind, also if the message gets better
        std::string message;
        const Instance* instance = nullptr; // the types that it is about, if it is in a template
        std::string example = ""; // values for which a check could fail, if it is not proved
    };

    /** A message about something in a file. */
    Diagnostic diagnose (const Node* node, const char* name, std::string message);

    /** The same, but for the code of a template it names the place there, and not its use. */
    Diagnostic diagnoseInside (const Node* node, const char* name, std::string message);

    /** A full name in a form that C++ and Z3 allow in a name: bank_transfer_Limits.checkAmount. */
    std::string getId (std::string name);

    /** The name again that getId () got, for a function with '_' in place of the dots too. */
    std::string getNameOfId (const std::string& id);

    /** A place in the source where the tests can come by, or not. */
    struct CoveragePoint
    {
        enum Kind
        {
            Function,
            Statement,
            True,  // the condition of an 'if' or '?:' holds
            False, // or not
            Case   // a part of a 'switch'
        };

        const Symbol* function;
        const Node* node; // the statement, the '?:', or the part of the switch
        Kind kind;
        int id; // within the function
        const Node* decision = nullptr;  // the 'switch' of a part
        const Node* statement = nullptr; // the one that it is in, or itself
    };

    /** The meaning of the files of a program: its symbols and types. */
    class Program
    {
    public:
        /** The modules that each module can use, by their names. */
        typedef std::map<std::string, std::set<std::string>> Dependencies;

        /**
         * @param   module
         *          the module that has the 'main' of the program, or nothing if it is only one file
         * @param   testDependencies
         *          the modules that only the tests of that module can use
         */
        Program (const std::vector<SyntaxTree*>& trees, std::string module,
                 Dependencies dependencies, std::set<std::string> testDependencies)
            : m_trees (trees)
            , m_module (std::move (module))
            , m_dependencies (std::move (dependencies))
            , m_testDependencies (std::move (testDependencies))
        {
        }

        Program (const Program&) = delete;
        Program& operator= (const Program&) = delete;

        /** The files, in the order of their names. */
        const std::vector<SyntaxTree*>&
        getTrees () const
        {
            return m_trees;
        }

        const std::string&
        getModule () const
        {
            return m_module;
        }

        /** Whether a file can import those of a module. */
        bool
        canUse (const SyntaxTree* file, const std::string& other) const
        {
            std::string module = file->getModule ();
            auto found = m_dependencies.find (module);
            return module == other || other == SYSTEM_MODULE ||
                   (file->isTest () && m_testDependencies.count (other) != 0) ||
                   (found != m_dependencies.end () && found->second.count (other) != 0);
        }

        /** The modules that the program itself needs, and not only its tests. */
        std::set<std::string>
        getNeededModules () const
        {
            std::set<std::string> needed{SYSTEM_MODULE}; // if there is something of it
            std::vector<std::string> open{m_module};
            while (!open.empty ())
            {
                std::string module = open.back ();
                open.pop_back ();
                auto found = m_dependencies.find (module);
                if (needed.insert (module).second && found != m_dependencies.end ())
                {
                    open.insert (open.end (), found->second.begin (), found->second.end ());
                }
            }
            return needed;
        }

        /** Where something is, for the middle of a message. */
        std::string getPlace (const Node* node) const;

        /**
         * The text of the line where something is, for messages. If a bracket is still open at its
         * end, the next lines belong to it.
         */
        static std::string getSourceLine (const Node* node);

        /** Where a lambda starts and ends in the source of its file. */
        static std::pair<std::size_t, std::size_t> findLambda (const Symbol* lambda);

        /** The text of a lambda in one line. */
        static std::string getLambdaText (const Symbol* lambda);

        /** Leaves out all other files, and what is in them. */
        void keepOnly (const std::set<const SyntaxTree*>& used);

        /** Constants in the order of the source. */
        std::vector<Symbol*> constants;
        /** Classes, each after those that it contains. */
        std::vector<Symbol*> classes;
        std::vector<Symbol*> functions;
        /** The classes and functions that need types. Those above have the ones with types. */
        std::vector<Symbol*> templates;
        /** The values that templates get. The tree does not keep them all. */
        std::vector<const Node*> arguments;
        /** Whether the program writes down where it comes by. */
        bool hasCoverage = false;
        /** The class 'Exception', or what stands for it if the program has none. */
        Symbol* anyException = nullptr;
        /** All the places where it could, set by the emitter. */
        std::vector<CoveragePoint> points;
        std::vector<Symbol*> enums;
        std::vector<Diagnostic> diagnostics;

        /** Checks that the prover could not remove. The program makes them when it runs. */
        std::vector<Diagnostic> unproved;

        /** What each 'catch' for exceptions gets. */
        std::map<const Node*, Exceptions> caught;
        int provedCount = 0;

        /** Makes a place for a template with its types. */
        Instance* addInstance (Instance instance);
        Symbol* addSymbol (SymbolKind kind, std::string name, Node* node);
        const Type* getType (Type type);
        /** Keeps a name that is in no file. */
        std::string_view keepName (std::string name);
        const Type* getBasicType (std::string_view name);
        const Type* getSlice (const Type* element);
        const Type* getCapped (const Type* element);
        const Type* getFixed (const Type* element, std::int64_t length);

        /**
         * A constant that a template gets.
         *
         * @param   value
         *          what it is as text: a number, 'true', or the name of a value of an enum
         * @param   use
         *          the node that needs it
         */
        const Type* getConstant (const Type* type, const std::string& value,
                                 const Symbol* enumValue, const Node* use);
        /** Stands for a lambda, where a template has a type. */
        const Type* getFunction (Symbol* lambda);
        const Type* getOptional (const Type* element);
        const Type* getTask (const Type* result);
        const Type* getLink (const Type* object);

        /** The classes of all objects that links lead to. */
        std::vector<const Symbol*> getLinked () const;
        const Type* getRange (const Type* element);

    private:
        std::vector<SyntaxTree*> m_trees;
        std::string m_module;
        Dependencies m_dependencies;
        std::set<std::string> m_testDependencies;
        std::deque<Symbol> m_symbols;
        std::deque<Instance> m_instances;
        std::deque<std::string> m_names;
        std::map<std::string, Type> m_types;
    };

    /** Whether an object of the type can be one of a class that inherits from it. */
    bool isOpen (const Type* type);

    /** The same for an object that may be missing. */
    bool canBeOpen (const Type* type);

    /**
     * Whether an object of a type can have another one as its type too: that of a base class, or of
     * an interface after the ':'.
     */
    bool isA (const Type* type, const Type* base);
    bool isA (const Symbol* symbol, const Symbol* base);

    /**
     * The place that a node belongs to. That is the node itself, or the '@implements' of a class
     * if the node is from the contract of an interface.
     */
    const Node* getWriter (const Node* node);

    /** Whether a class has an interface, also through its base class or another interface. */
    bool hasInterface (const Symbol* symbol, const Symbol* interface);

    /** The fields of a class without those that it inherits. */
    std::vector<Symbol*> getOwnFields (const Symbol* symbol);

    /** The functions with the invariants of a class: first those of its base classes. */
    std::vector<const Symbol*> getInvariants (const Symbol* symbol);

    /** Whether a function only has the invariants of its class, so that nobody wrote it. */
    bool isInvariant (const Symbol* function);

    /**
     * Whether a function can break the invariants of its object while it runs. They hold when it
     * starts and have to hold when it ends.
     */
    bool canBreakInvariant (const Symbol* function);

    /** Whether a function releases its object, which has to work even after an error. */
    bool isReleasing (const Symbol* function);

    /**
     * Whether a function can be called for an object that an error has left in the middle of a
     * change. Those are 'release' and 'isReleased'. They cannot rely on the invariants of the
     * object.
     */
    bool worksIfBroken (const Symbol* function);

    /** Whether a value of the type has an object in it for which isOpen () holds. */
    bool holdsOpen (const Type* type);

    /**
     * All that is written about what a function requires and promises. For one that replaces
     * another one, this starts with what the other one says.
     */
    std::vector<Node*> getContracts (const Symbol* function);

    /** Whether a function, or one that it replaces, says 'never throws' or the like. */
    bool isLimited (const Symbol* function, std::string_view what);

    /**
     * Whether a function that others can replace only looks at something: it returns a value and
     * cannot change its arguments. So it never prints, and a call of it can be a part of a value.
     */
    bool isQuestion (const Symbol* function);

    /** Whether a value of the type points into a memory context. */
    bool holdsPointers (const Type* type);

    /** Whether a value of the type contains a slice, whose elements can change. */
    bool holdsSlices (const Type* type);

    /**
     * Whether something in a value can change without replacing it: an array, at any depth. What is
     * in a 'const' field never changes, and so nothing in an '@immutable' object.
     */
    bool hasChangingSlices (const Type* type);

    /** Whether a value has a link in it, which has to stay in its context. */
    bool holdsLinks (const Type* type);

    /** Whether it is a link, or an array of them, as a variable outside of a context can have. */
    bool isOnlyLinks (const Type* type);

    /** The variable that a Context<T> in Symbol::comesFrom is in, or is. */
    const Symbol* getHolder (const Symbol* context);

    /** Whether a Context<T> in Symbol::comesFrom is in a place, or the place is in it. */
    bool isContextAt (const Symbol* context, const Node* place);

    /** Whether it is an array with a length that is a part of its type, a T[SIZE]. */
    bool isFixed (const Type* type);

    /** Whether another place for a value needs a copy: an object, or a T[SIZE]. */
    bool isInPlace (const Type* type);

    /** Whether a type has no parts that could change, such as a number or a text. */
    bool isPlain (const Type* type);

    /** Whether an object refers to others that are not a part of it. */
    bool holdsReferences (const Type* type);

    /** Whether it can also change one of them. */
    bool holdsMutableReferences (const Type* type);

    /**
     * The function that may run when a node is evaluated: the one that it calls, or the one that
     * makes the singleton that it stands for. Or nothing.
     */
    const Symbol* getCalled (const Node* node);

    /**
     * The function whose exceptions come out at a node, or nothing. That is the one which is called
     * there, but for a task: its exceptions come out of its 'get ()', and not where it starts.
     */
    const Symbol* getThrowing (const Node* node);

    /** The value of an argument, which can have a name. */
    const Node* valueOf (const Node* argument);

    /** How two elements that a function changes can be the same place. */
    enum class Overlap
    {
        Never,     // they are in different fields
        SameIndex, // elements of the same array, so only with the same index
        Unknown,
    };

    /** Compares two elements of the same variable. */
    Overlap getOverlap (const Node* first, const Node* second);

    /** Whether a node is the call of a function whose result has '&'. */
    bool isReferenceCall (const Node* node);

    /**
     * The name of the variable that a place belongs to, also through the results of functions with
     * '&'. Nothing if it is a new value that belongs to no variable.
     */
    const Node* getRoot (const Node* place);

    /** Whether a value is passed on and named by a reference in C++, if it has a place. */
    bool isLarge (const Type* type);

    /** Whether a call can replace a text that is passed to it, where that comes from. */
    bool canReplaceTexts (const Symbol* function);

    /** Whether a new variable is only a reference in C++, so it counts nothing. */
    bool isReferenceInCpp (const Node* let);

    /** Whether a place is a part that a function handed out so that it can change. */
    bool isHandedOut (const Node* place);

    /**
     * The field of the variable that a place is in, or nothing if it is not only in one. What a
     * link leads to is in Symbol::linked of its context.
     */
    const Symbol* getFirstField (const Node* place);

    /**
     * The call of 'getContent', 'getMutableContent', 'get' or 'getMutable' of a Context that a
     * place is in, or nothing. No context is in another one, so there is only one such call.
     */
    const Node* findContextPart (const Node* place);

    /** Whether a place is a Context, or a part of one. */
    bool isInContext (const Node* place);

    /** Whether such a call gives what a link leads to, and not the content. */
    bool isLinkedPart (const Node* call);

    /**
     * Whether everything that an expression uses of a variable is apart from a place of it that a
     * Context has handed out: its content next to what a link leads to, or what another link leads
     * to. findLinkPairs () has the links that must not be the same.
     */
    bool isUsedApart (const Node* handedOut, const Node* expression);

    /** The same for one other place of this variable. */
    bool isApart (const Node* handedOut, const Node* place);

    /** All places in an expression or a statement, without the blocks in it, and the larger ones
     * only. */
    std::vector<const Node*> findPlacesIn (const Node* node);

    /**
     * The links in the arguments of a call that lead to two objects, of which the function changes
     * one. They must not be the same.
     */
    std::vector<std::pair<const Node*, const Node*>> findLinkPairs (const Node* call);

    /**
     * The array that a call of a built-in function changes, as in values.append (x), or nothing.
     * Then the call is a statement or a whole value, since it changes something.
     */
    const Node* getChangedArray (const Node* call);

    /** How much of the array such a call changes. */
    Extent getExtent (const Node* call);

    /** Whether a value is a part of an array, as in values.slice (from: 0, to: 2). */
    bool isSliceCall (const Node* node);

    /** The call of 'slice' that a value or its name comes from, or nothing. */
    const Node* findSlice (const Node* node);

    /** The bits of a number without a sign, as a float16 or bfloat16, or nothing if it is too
     * large. */
    std::optional<std::uint16_t> roundNumber (const std::string& digits, const Type* type);

    /** Whether it gives back the element that it takes out. */
    bool takesOut (const Node* call);

    /**
     * Finds the number that an integer literal, a constant or the value of an enum stands for.
     *
     * @return  whether it is one of them
     */
    bool findNumber (const Node* node, std::string& number);

    /** Whether a 'switch' has a 'default', or a 'case' for each value of its enum. */
    bool coversAll (const Node* statement);

    /** Whether a 'break' in a piece of code leaves what is around it, and not a loop inside. */
    bool hasBreak (const Node* code);

    /** Whether the code after the last statement of a 'case' is never reached. */
    bool leavesCase (const Node* body);

    /** Whether a function starts with a check that no error has left its object broken. */
    bool checksWhole (const Symbol* function);

    /** Whether a part of a 'try' is a 'catch' for errors, and not for an exception. */
    bool catchesErrors (const Node* handler);

    /** Whether nobody outside of the block of a 'try' notices an error in it. */
    bool keepsErrors (const Node* statement);

    /**
     * The names in a 'return', or in what a new variable gets, whose objects are handed over. Their
     * variables do not release them any more.
     */
    std::vector<const Node*> getHandedOver (const Node* statement);

    /** The bytes that a string literal stands for. */
    std::string getBytes (const Node* string);

    /**
     * The first expression that allocates memory, or nothing. What functions do is known after
     * checkEffects ().
     */
    const Node* findAllocation (const Node* node);

    /**
     * Checks that the first part of each 'transaction' changes nothing from outside, also in what
     * it calls. This needs the facts of all functions.
     */
    void checkTransactions (Program& program);

    /**
     * Checks that no task changes a counter or gets memory that belongs to somebody else, and that
     * none uses a singleton that can change. It needs what findCounted finds.
     */
    void checkTasks (Program& program);

    /**
     * Checks that nothing changes or goes away while another name refers to it. This needs the facts
     * of all functions.
     */
    void checkReferences (Program& program);

    /**
     * Finds the names for texts that do not have to count them: those that only look at a text
     * which somebody else keeps, and those that hand it over when they are used for the last time.
     */
    void findBorrows (Program& program);

    /** Finds what the names of a program mean and checks its types. */
    void checkTypes (Program& program);

    /** Finds the exceptions that each function can throw and checks the limits on them. */
    void checkEffects (Program& program);

    /**
     * Checks that modules use only what is public of each other, and that what is public only
     * speaks of what is public. This needs the exceptions of all functions.
     */
    void checkPublic (Program& program);

    /** Answers of the solver from before. */
    class KeptProofs
    {
    public:
        virtual ~KeptProofs () = default;

        /** The answer to a question with this hash, if it is known. */
        virtual std::optional<std::string> findProof (const std::string& question) = 0;
    };

    /**
     * Proves that checks can never fail, so that the program does not have to make them.
     *
     * @param   solver
     *          the command that starts Z3
     * @param   version
     *          what Z3 says about itself, since another version can have other answers
     * @param   kept
     *          answers from before, or nullptr
     * @return  the new answers, by a hash of everything that Z3 was asked
     */
    std::map<std::string, std::string> prove (Program& program, const std::string& solver,
                                              const std::string& version, KeptProofs* kept);

    /**
     * Writes a program without mistakes as C++.
     *
     * @param   hasLines
     *          whether a debugger should show the lines of the Levain file
     */
    std::string emit (Program& program, bool hasLines, bool isForTests);

    /** A part of a program in C++. */
    struct CppFile
    {
        std::string name; // the first file in it, such as bank_transfer_Limits
        std::string code;
    };

    /**
     * Writes the C++ of a module as a file for each few of its own, and one that starts it. A file
     * stays the same if nothing changes that it has or uses.
     */
    std::vector<CppFile> emitFiles (Program& program, bool isForTests);
}
