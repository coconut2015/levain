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

#include "syntax_tree.hpp"

namespace levain
{
    /** The module with what is a part of Levain, but written in it. No other one has this name. */
    constexpr const char* SYSTEM_MODULE = "system";

    /** Whether the module has a class or interface, such as 'Iterator'. */
    bool isSystemClass (std::string_view name);

    /** The source of a class of the module, which is built into the compiler. */
    std::string_view getSystemSource (std::string_view name);

    /** The names of the classes of the module that a file needs itself, some of them twice. */
    std::vector<std::string> getSystemClasses (const SyntaxTree& tree);

    /** Whether 'values.sort (...)' and the like is one of the functions of system:Arrays. */
    bool isSystemArrayFunction (std::string_view name);

    /** Whether a function of a String is written in Levain, in system:Characters. */
    bool isSystemTextFunction (std::string_view name);

    /** Whether a function of an integer type, such as int64, is written in Levain, in
     * system:Integers. */
    bool isSystemNumberFunction (std::string_view name);
}
