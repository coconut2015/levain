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

#include "program.hpp"

namespace levain
{
    /** What a piece of code changes: for each variable, which parts of it. */
    typedef std::map<const Symbol*, Change, ByOrder> Changes;

    /** Adds what one node changes itself, without what is below it. */
    void collectOwnChanges (const Node* node, Changes& changes);

    /** Adds everything that a piece of code can change. */
    void collectChanges (const Node* code, Changes& changes);

    /** What a piece of code can have changed at the moment when an exception leaves it. */
    Changes findChangesBeforeException (const Node* code);

    /**
     * The comparison that ends a loop which counts by one to an end that stays the same. Nothing if
     * it is not such a loop.
     */
    const Node* findEnd (const Node* loop);

    /** Whether running a piece of code may take forever. */
    bool mayNotEnd (const Node* code);

    /**
     * Whether a piece of code calls a function that ends with an error if its object is broken. The
     * own object is whole in most functions, but not in 'release'.
     */
    bool needsWhole (const Node* code, bool isOwnWhole);

    /** Whether the value of a piece of code can depend on more than the variables in it. */
    bool looksAround (const Node* code);

    /**
     * Finds the facts of each function. Whoever calls a function asks for these and never looks
     * into its body, which another module may not even have.
     */
    void findFacts (Program& program);

    /**
     * Finds which functions count what they were given, and which need its memory. That depends on
     * what findBorrows () finds.
     */
    void findCounted (Program& program);

    /** What a block does with what was there before it, as if it were a function. */
    struct BlockFacts
    {
        std::set<const Symbol*> counted;  // it can count one more name for a part of these
        std::set<const Symbol*> refilled; // it gets or frees memory of these
    };

    /**
     * For a round of a '@parallel' loop, where the element counts as something from outside too,
     * and for a block that reads something together with others. Needs what findCounted finds.
     */
    BlockFacts findBlockFacts (const Symbol* function, const Node* block);

    /**
     * The facts of a function, each on a line.
     *
     * @param   isForOthers
     *          whether to leave out what only its own module knows
     */
    std::string describeFacts (const Symbol* function, bool hasProofs, bool isForOthers = false);

    /** Says whether several tasks can use an object of a class at once. Other modules do not get
     * the reason. */
    std::string describeClass (const Symbol* symbol, bool isForOthers = false);

    /** Writes the facts of all functions. */
    void printFacts (std::ostream& out, const Program& program, bool hasProofs);
}
