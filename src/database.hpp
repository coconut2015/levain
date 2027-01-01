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

#include <cstdint>
#include <filesystem>
#include <iosfwd>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

struct sqlite3;

namespace levain
{
    /** What the module files of a program say. */
    struct ModuleEntry
    {
        std::string name;
        std::string version;
        std::string path; // of the module file
        std::vector<std::string> dependencies;
    };

    /**
     * A question of 'levain query', and the name that it is about, if any. 'module' without one is
     * about the module itself.
     */
    struct Question
    {
        std::string kind;
        std::string name;
    };

    /**
     * What is known about a program, so that a question needs no reading of its files. It is only a
     * cache: without the file, the next check makes it again.
     */
    class Database : public KeptProofs
    {
    public:
        /**
         * Opens the database, or makes it.
         *
         * @param   path
         *          the file, or nothing for a database that is only kept in memory
         * @throw   std::runtime_error
         *          if the file is something else, or cannot be used
         */
        explicit Database (const std::filesystem::path& path, bool isReadOnly = false);

        /**
         * Whether it was made from the same sources by the same compiler.
         *
         * @param   stamp
         *          a hash of all of them
         * @param   hasProofs
         *          whether it also has to know what is proved
         */
        bool isCurrent (const std::string& stamp, bool hasProofs) const;

        /** Whether it has no entries that this levain can read. */
        bool isEmpty () const;

        /**
         * Replaces all entries at once, so nobody sees half of them. Without proofs, entries that
         * are current stay as they are.
         *
         * @return  for each enum that got new values, what each 'switch' over it does with them
         */
        std::string update (const Program& program, const std::vector<ModuleEntry>& modules,
                            const std::string& stamp, bool hasProofs);

        std::optional<std::string> findProof (const std::string& question) override;

        /** Keeps new answers of the solver, and removes those that nobody used for long. */
        void keepProofs (const std::map<std::string, std::string>& answers);

        struct Answer
        {
            bool isCurrent = false; // otherwise there is no answer
            bool isFound = false;   // whether what the question asks about exists
            std::string text;
            std::string errors;
        };

        /**
         * Answers a question.
         *
         * @param   isJson
         *          whether to write an array of objects instead of text for people
         * @param   stamp
         *          what the entries have to be made from, as for isCurrent (), or nothing if old
         *          ones are right too
         */
        Answer answer (const Question& question, bool isJson,
                       const std::optional<std::string>& stamp, bool hasProofs) const;

        /** Whether there is such a question, with a name or without one. */
        static bool isQuestion (const Question& question);

    private:
        struct Releaser
        {
            void operator() (sqlite3* database) const;
        };

        std::unique_ptr<sqlite3, Releaser> m_database;
        bool m_isReadOnly;
        std::vector<std::string> m_usedProofs; // for the first time today

        bool hasTables () const;
        void makeTables ();

        std::int64_t getPragma (const std::string& name) const;
        bool find (std::ostream& out, std::ostream& errors, const Question& question,
                   bool isJson) const;
        std::string
        describeNewValues (const Program& program,
                           const std::map<std::string, std::set<std::string>>& before) const;
    };
}
