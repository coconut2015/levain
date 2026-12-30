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
#ifndef LEVAIN_COVERAGE_HPP
#define LEVAIN_COVERAGE_HPP

#include "program.hpp"
#include "test_runner.hpp"

#include <filesystem>
#include <iosfwd>
#include <map>
#include <string>
#include <vector>

namespace levain
{
    /** What the tests reach in a program that the emitter gave its places. */
    class Coverage
    {
    public:
        explicit Coverage (const Program& program);

        /**
         * Finds what somebody asks for.
         *
         * @param   place
         *          a function or a class, or a line such as 'src/Safe.lev:20'
         * @return  whether there is something that can be reached
         */
        bool isKnown (const std::string& place) const;

        /** Adds where the tests came by. */
        void add (const std::vector<Test>& tests);

        /**
         * Writes how much the tests reach, and each place that they do not.
         *
         * @param   hasProofs
         *          whether to say what is proved about it
         */
        void print (std::ostream& out, bool hasProofs) const;

        /** Writes the tests that come by at a place. */
        void printTests (std::ostream& out, const std::string& place) const;

        /** Writes a file in the format of LCOV, which editors and other tools read. */
        void write (const std::filesystem::path& path) const;

    private:
        /** A place, and the tests that came by. */
        struct Point : CoveragePoint
        {
            std::vector<const Symbol*> tests;
            /** The same place of a template with other types: the function, and its number there.
             */
            std::vector<std::pair<const Symbol*, int>> others;
        };

        struct File
        {
            std::string path;
            std::vector<std::vector<Point>> functions; // each begins with the function itself
        };

        std::vector<File> m_files;

        std::vector<const Point*> find (const std::string& place) const;
        void printFunction (std::ostream& out, const std::vector<Point>& points,
                            bool hasProofs) const;
    };
}

#endif
