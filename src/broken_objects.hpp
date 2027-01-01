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

#include "facts.hpp"

namespace levain
{
    /**
     * Where an object can turn up that an earlier error has left in the middle of a change.
     *
     * A function can expect that the objects which it gets are whole, if it needs that. So a broken
     * one can only come from a singleton, or from a function that uses one. All of this looks only
     * at types. The classes are those that keep the mark in C++: of all that inherit from each
     * other, the highest one with an invariant.
     */
    class BrokenObjects
    {
    public:
        typedef std::set<const Symbol*, ByName> Classes;

        /** Finds what each function needs whole, which does not depend on proofs. */
        explicit BrokenObjects (Program& program);

        /**
         * Finds more classes that an error can break, and more functions that hand out such an
         * object. It uses the errors of the functions that are known so far.
         *
         * @return  whether there was something new
         */
        bool update ();

        /** Keeps only the facts about classes that an error can break. */
        void finish ();

        bool
        isEmpty () const
        {
            return m_broken.empty ();
        }

        /** The classes of which a function can meet a broken object that nobody warned about. */
        Classes findSources (const Symbol* function);

        void addLent (const Node* code, Classes& sources);

        /** The same for all that a piece of code can have changed before an error. */
        void addChanged (const Node* code, Classes& sources);

        /** A class that one node needs whole, without what is below it, or nothing. */
        const Symbol* findNeeded (const Node* node, const Classes& sources) const;

        /** The same for the end of a function, where the invariants of its object are checked. */
        const Symbol* findNeededAtEnd (const Symbol* function, const Classes& sources) const;

        /** For messages: which function can have broken an object of a class. */
        std::string describe (const Symbol* symbol) const;

    private:
        Program& m_program;
        std::map<const Symbol*, const Symbol*, ByName> m_broken; // and the function that does it
        std::map<const Symbol*, Classes> m_contained;            // by class or interface

        const Classes& getContained (const Symbol* symbol);
        void addContained (const Type* type, Classes& classes);
        void addInside (const Symbol* symbol, Classes& classes);
        std::vector<const Symbol*> getKinds (const Symbol* symbol) const;
        Classes findExpected (const Symbol* function);
        bool canBreak (const Symbol* function, const Symbol* highest);
        bool canHaveError (const Symbol* function) const;
        const Symbol* findBroken (const Classes& needed, const Classes& sources) const;
    };
}
