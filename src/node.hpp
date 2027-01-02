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

#include <cstdint>
#include <optional>
#include <ostream>
#include <string_view>

namespace levain
{
    /** A piece of the source text, and where it starts. Lines and columns count from 1. */
    struct Lexeme
    {
        std::string_view text;
        int line = 0;
        int column = 0;
    };

    // clang-format off
#define LEVAIN_NODE_KINDS(X)                                                                       \
    X (File) X (Import) X (Function) X (Class) X (Const) X (Field) X (Doc) X (Annotations)                   \
    X (Annotation) X (Template) X (Enum) X (EnumValue) X (Switch) X (Case) X (Default)                                                                  \
    X (Parameters) X (Parameter) X (Result)                                            \
    X (Contracts) X (Requires) X (Ensures) X (EnsuresThrown) X (ThrowsOnly) X (ChangesOnly) X (Never) X (Invariants) X (Invariant)    \
    X (TypeName) X (FunctionType) X (SliceType) X (OptionalType) X (ReferenceType)                                  \
    X (Block) X (Let) X (Assign) X (CallStatement) X (Return) X (Throw) X (Break)           \
    X (Continue)                                                                                   \
    X (If) X (For) X (Count) X (While) X (Transaction) X (Tasks) X (Wait) X (Lock) X (Locked) X (When) X (Join) X (HandOver) X (Try) X (Catch) X (Finally)                               \
    X (Lambda) X (ForAll) X (Exists) X (Binary) X (Unary) X (Compare) X (Conditional)              \
    X (Range) X (Assembly) X (Operands) X (Instruction)                                \
    X (Start) X (Get) X (Stop) X (Call) X (Argument) X (Operator) X (Index) X (Member) X (Array)                              \
    X (Name) X (Number) X (Character) X (Size) X (Duration) X (String) X (True) X (False) X (None) X (Unset) X (MustRelease)
    // clang-format on

    /** The name of the function that has the invariants of a class. Nobody can write it. */
    inline constexpr std::string_view INVARIANT_NAME = "invariant";

    /** The functions of a 'Releasable'. */
    inline constexpr std::string_view RELEASE_NAME = "release";
    inline constexpr std::string_view IS_RELEASED_NAME = "isReleased";
    inline constexpr std::string_view OVERRIDES_NAME =
        "overrides"; // as the annotation '@overrides'

    /** The class that 'Task<int64>' is written with. */
    inline constexpr const char* TASK_NAME = "Task";
    /** The classes for 'tasks within ...'. */
    inline constexpr const char* DURATION_NAME = "Duration";
    inline constexpr const char* TIMEOUT_ERROR_NAME = "TimeoutError";
    inline constexpr const char* TIMEOUT_EXCEPTION_NAME = "TimeoutException";
    /** The class that says what became of a 'transaction'. */
    inline constexpr const char* TRANSACTION_NAME = "Transaction";
    inline constexpr const char* CONTEXT_NAME = "Context"; // memory with a name
    inline constexpr const char* MESSAGE_NAME = "Message";
    inline constexpr const char* ATOMIC_NAME = "Atomic";
    inline constexpr const char* MESSAGE_QUEUE_NAME = "MessageQueue";
    inline constexpr const char* PUBLISHED_CONTEXT_NAME =
        "PublishedContext"; // nobody waits to read
    inline constexpr const char* READ_WRITE_CONTEXT_NAME = "ReadWriteContext"; // and many read it
    inline constexpr const char* SHARED_CONTEXT_NAME = "SharedContext"; // the same with a lock
    inline constexpr const char* LINK_NAME = "Link";       // leads to an object in such memory

    /** The function that makes the object of a singleton. */
    inline constexpr std::string_view INSTANCE_NAME = "getInstance";

    /** How the names of all exceptions end, and only those. It is their base class too. */
    inline constexpr const char* EXCEPTION_NAME = "Exception";

    /** How the names of all errors end, and only those. */
    inline constexpr const char* ERROR_NAME = "Error";

    class SyntaxTree;
    struct Instance;
    struct Symbol;
    struct Type;

    enum class NodeKind
    {
#define LEVAIN_KIND(name) name,
        LEVAIN_NODE_KINDS (LEVAIN_KIND)
#undef LEVAIN_KIND
    };

    /**
     * A node of the syntax tree.
     *
     * Nodes are allocated from the memory context of a SyntaxTree and are released with it all at
     * once, without calling destructors. So a node only holds pointers into the same tree.
     */
    struct Node
    {
        NodeKind kind;
        Lexeme lexeme;
        Node* firstChild = nullptr;
        Node* lastChild = nullptr;
        Node* next = nullptr;
        /** The file that it is in. */
        const SyntaxTree* tree = nullptr;
        /** Whether '&' is in front of this argument, since the function can change it. */
        bool isMarked = false;
        /** Whether this 'copy' goes out of the '@context' block that it is in. */
        bool isOutward = false;
        /** Whether this 'copy' of links is for a variable outside of '@context', so only counts. */
        bool isCounting = false;

        /** The array that gets this 'copy', if only the array knows in which context it is. */
        const Node* array = nullptr;
        /**
         * Whether nobody wrote it: a statement that is a part of another one, or a function. Of a
         * 'Join': whether it is before something in a 'tasks' block is released, and not at its
         * end.
         */
        bool isAdded = false;
        /** Of a function: whether it is the constructor of its class. */
        bool isConstructor = false;
        /** Of a call: whether a constructor makes its object here, of all fields at once. */
        bool isWhole = false;
        /** Of a call: whether it makes the part of an object that its base class has. */
        bool isBase = false;
        // a variable of a constructor for a field, or for the part of the base class
        bool isPartOfNew = false;
        /** Whether nothing uses this name or field any more, so that an object can take it over. */
        bool isMovedOut = false;
        bool isPublic = false;
        bool isStatic = false;
        bool isConst = false;
        /** Whether there are parentheses around an expression. */
        bool isInParentheses = false;
        /**
         * The type of the variable of a 'for', 'forall' or 'exists'. Also the base class of a
         * class, and for the whole object of a constructor (isWhole) the name of the part of it
         * that the base class has made. For a type that a template takes, it is the interface that
         * the type needs.
         */
        Node* declaredType = nullptr;

        // set for the code of a template with its types

        /** What the parameter of a template stands for here. */
        const Type* bound = nullptr;
        /** The template with its types that this is a part of. */
        const Instance* instance = nullptr;

        // set by the checker

        /** The type of an expression. */
        const Type* type = nullptr;
        /** What a name stands for, or the function of a call. */
        Symbol* symbol = nullptr;
        /** How many context blocks enclose the memory that this expression allocates. */
        int context = 0;
        /** Of a new Context<T>: the most memory that it can take, or nothing. */
        const Node* limit = nullptr;
        /** Whether a name is used for the last time here, so that it can hand over its text. */
        bool isLastUse = false;
        /** Whether an optional value is known to be present here. */
        bool present = false;
        /** Of a call: whether it is a task, so that its exceptions come out of the 'get ()'. */
        bool isStarted = false;
        /** Of a 'throw': whether it throws what the 'catch' around it has caught. */
        bool isRethrown = false;
        /** Of a block or a 'catch': whether nothing gets to the end of it. */
        bool alwaysLeaves = false;
        /** Of a 'requires' or a 'check': the class of its error, if the code names it. */
        const Symbol* error = nullptr;

        // set by the prover

        /** Whether the check that belongs to this node can never fail. */
        bool isProved = false;
        /** Whether all that a function requires is proved for this call of it. */
        bool keepsRequired = false;
        /** Whether this is the whole object of a function that can change it, for others to use. */
        bool isWholeObject = false;
        /** Whether this is the object of a function that only asks whether it is released, or a
         * new one that is released since its constructor did not get to its end. */
        bool isAskedIfReleased = false;
        /** Whether the invariants of an object are proved here, where others could rely on them. */
        bool keepsInvariant = false;
        /** Of a function: the same for each exception that leaves it. */
        bool keepsInvariantIfThrown = false;
        bool isVirtual = false;  // of a function, also with 'override'
        bool isOverride = false;
        bool isAbstract = false; // a function without a body, or an interface
        /** Whether a proved contract still has to be evaluated, since that could stop the program. */
        bool mustRun = false;
    };

    std::string_view getKindName (NodeKind kind);

    /** The number of a character that is written as in 'A', or nothing if it is not one. */
    std::optional<std::uint32_t> getCharacter (std::string_view literal);

    /** Whether an operator with two sides works on bits: '&', '|', '^', '<<' or '>>'. */
    bool isBitOperator (std::string_view op);

    /** The operator of an assignment without its '=', such as '<<' for '<<=' and '+' for '++'. */
    std::string_view getOperator (const Node* assignment);

    /** Writes a node and everything below it, one node per line. */
    void print (std::ostream& out, const Node* node, int depth = 0);
}
