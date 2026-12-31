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

#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <unistd.h>

namespace lv
{
    /**
     * Says that a place in the source was reached. It is written at once and only the first time, so
     * it is not lost if the test crashes later or takes too long.
     */
    inline void
    reach (bool& isReached, const char* function, int place)
    {
        // several tasks can come here at once
        if (__atomic_load_n (&isReached, __ATOMIC_RELAXED) ||
            __atomic_exchange_n (&isReached, true, __ATOMIC_RELAXED))
        {
            return;
        }
        static const char* const path = std::getenv ("LEVAIN_COVERAGE");
        static const int file =
            path == nullptr ? -1 : open (path, O_WRONLY | O_CREAT | O_APPEND, 0600);
        if (path != nullptr && (file < 0 || dprintf (file, "%s %d\n", function, place) < 0))
        {
            // a place that is missing in the report would look as if no test reached it
            std::fputs ("cannot write what this test reaches\n", stderr);
            std::_Exit (5);
        }
    }
}

#endif
