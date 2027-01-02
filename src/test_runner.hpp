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
#ifndef LEVAIN_TEST_RUNNER_HPP
#define LEVAIN_TEST_RUNNER_HPP

#include "program.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace levain
{
    /** Something to run, and what came out. */
    struct Test
    {
        const Symbol* function = nullptr;
        std::size_t position = 0; // which test it is for the executable
        bool isProved = false;    // it could only fail for want of memory
        bool canWait = false;     // so its tasks can go on in several orders

        // after it ran
        std::string failure; // nothing if it passed
        std::string output;  // all that it wrote
        std::optional<std::uint64_t> schedule; // the number of the order in which it failed
        double seconds = 0;
        /** Where it came by: functions, and the numbers of places in them. */
        std::set<std::pair<std::string, int>> reached;
    };

    /** The orders of tasks in which each test runs, as numbers. Without any, nobody chooses one. */
    struct Schedules
    {
        std::uint64_t first = 1;
        std::uint64_t count = 0;
    };

    /** Whether a name such as 'Safe' or 'Safe.put' means a function, maybe among others. */
    bool fits (const std::string& function, const std::string& name);

    /** How many bytes a character of UTF-8 has, or 0 if it is none that XML can have. */
    std::size_t getLength (const std::string& text, std::size_t start);

    /**
     * Finds the tests of a program.
     *
     * @param   only
     *          names, each of a test, a class or a directory. Without any, all tests are chosen.
     * @param   module
     *          the directory of the module, where the names of directories can begin
     * @param   unknown
     *          gets the names that fit no test
     */
    std::vector<Test> findTests (const Program& program, const std::vector<std::string>& only,
                                 const std::filesystem::path& module, bool hasProofs,
                                 std::vector<std::string>& unknown);

    /**
     * Runs each test in a process of its own, several at once, and writes what comes out in the
     * order of the tests. With several orders of tasks, a test fails with the first one that fails.
     *
     * @param   directory
     *          for the output of the tests, and for where they come by if the program tells it
     * @param   command
     *          what runs these tests again, for one that failed in some order
     * @param   isQuiet
     *          whether somebody else writes what comes out
     * @return  0 if none failed, or 128 and the signal that stopped them
     */
    int runTests (std::vector<Test>& tests, const std::filesystem::path& executable,
                  const std::filesystem::path& directory, const std::string& name,
                  const std::string& command, const Schedules& schedules, bool isQuiet);

    /** Writes what came out as the XML of JUnit, which tools for continuous integration read. */
    void writeReport (const std::vector<Test>& tests, const std::filesystem::path& path,
                      const std::string& name);
}

#endif
