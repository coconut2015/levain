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
#ifndef LEVAIN_MESSAGES_HPP
#define LEVAIN_MESSAGES_HPP

#include "program.hpp"
#include "test_runner.hpp"

#include <cstddef>
#include <iosfwd>
#include <optional>
#include <string>
#include <vector>

namespace levain
{
    /** What came out of 'levain check' or 'levain test'. */
    struct Results
    {
        std::vector<Diagnostic> errors; // without a line if they are about the command itself
        std::vector<Diagnostic> notes;
        std::optional<std::vector<Diagnostic>> unproved; // only if somebody asked for them
        std::optional<std::size_t> proved;               // nothing if the prover did not run
        std::size_t checks = 0;                          // all that there are to prove
        std::optional<std::vector<std::string>> tests;   // each as an object of JSON
    };

    /** A text as a value of JSON. */
    std::string quoteJson (const std::string& text);

    /** What a message says, with the values for which a check could fail. */
    std::string describe (const Diagnostic& diagnostic);

    /**
     * Writes a message in the form for people. The first line of an error ends with its name, as
     * in 'this is never used [unused-result]'.
     */
    void write (std::ostream& out, const Diagnostic& diagnostic, bool isError = true);

    /**
     * Adds tests that ran, which are only there as long as their program.
     *
     * @param   command
     *          what runs these tests again
     */
    void addTests (Results& results, const std::vector<Test>& tests, const std::string& command);

    /** Writes the results as one object of JSON. */
    void writeJson (std::ostream& out, const Results& results);
}

#endif
