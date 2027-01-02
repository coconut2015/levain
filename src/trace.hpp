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

#include <filesystem>
#include <iosfwd>
#include <string>
#include <vector>

namespace levain
{
    /**
     * Puts names and lines into the traces of a text that programs wrote. The rest stays.
     *
     * @param program  where the program is now, or nothing if it is still where it ran
     */
    void nameTraces (std::istream& in, std::ostream& out, const std::filesystem::path& program);

    std::string nameTraces (const std::string& text);

    /** Runs a program, with names and lines in its traces if LEVAIN_TRACE asks for some. */
    int runTraced (const std::filesystem::path& program, const std::vector<std::string>& arguments);
}
