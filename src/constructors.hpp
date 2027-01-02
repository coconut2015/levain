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
    /** The variable for the part of an object that its base class has made. No program has it. */
    constexpr const char* BASE_NAME = "base_part";

    /**
     * Turns each constructor into a static function that returns the object, or throws a SyntaxError.
     *
     * Each field is a variable until all of them have a value. Then the object is made of them, and
     * from there on it is the variable 'this'. So nothing after the parser knows objects that are
     * not finished.
     */
    void rewriteConstructors (SyntaxTree& tree);
}
