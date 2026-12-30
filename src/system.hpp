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

    /** Whether a file calls a function of arrays that is written in Levain, such as 'sort'. */
    bool needsArrays (const SyntaxTree& tree);

    /** The source of system:Arrays, which is built into the compiler. */
    std::string_view getArraysSource ();

    /** Whether 'values.sort (...)' and the like is one of the functions of system:Arrays. */
    bool isSystemArrayFunction (std::string_view name);
}
