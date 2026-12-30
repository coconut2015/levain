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
#ifndef LEVAIN_BUILDER_HPP
#define LEVAIN_BUILDER_HPP

#include "program.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace levain
{
    /** Quotes a word for the shell. */
    std::string quote (const std::string& text);

    /** An environment variable, or something else if it is not there or empty. */
    std::string getSetting (const char* name, const char* fallback);

    /** The file that levain itself is. */
    std::filesystem::path getExecutable ();

    /**
     * Runs a command and reads what it writes. Several threads can do that at once, unlike with
     * runCommand (), which waits for others on some systems.
     *
     * @return  0 if it succeeded
     */
    int readCommand (const std::string& command, std::string& output);

    /** Runs a command of the shell. Returns its exit code, or 128 and the signal that ended it. */
    int runCommand (const std::string& command);

    /**
     * Compiles a program that is one C++ file, which is kept next to the executable.
     *
     * @return  an exit code
     */
    int compile (const std::string& code, const std::filesystem::path& output, bool isRelease);

    /**
     * Compiles a program that is many C++ files, several at once, for a debugger. An object is
     * kept, and used again as long as nothing changes that it was made from. That is known by
     * hashes and never by the time of a file.
     *
     * @param   directory
     *          where the objects are, which can be removed at any time
     * @return  an exit code, or nothing if the compiler does not tell what it uses, so that nobody
     *          can know whether an object is still right
     */
    std::optional<int> compile (const std::vector<CppFile>& files,
                                const std::filesystem::path& directory,
                                const std::filesystem::path& output);
}

#endif
