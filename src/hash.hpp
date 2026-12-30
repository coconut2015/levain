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
#ifndef LEVAIN_HASH_HPP
#define LEVAIN_HASH_HPP

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace levain
{
    /** The SHA-256 of a text, as 64 hexadecimal digits. */
    std::string getHash (std::string_view text);

    /** The same for a text that comes in pieces, and is too long to have at once. */
    class Hasher
    {
    public:
        void add (std::string_view text);

        /** The hash of everything that was added. Nothing can be added afterwards. */
        std::string finish ();

    private:
        // the first 32 bits of the fractions of the square roots of the first 8 primes
        std::array<std::uint32_t, 8> m_state = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                                0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
        std::uint64_t m_size = 0;
        std::string m_rest; // less than a block
    };
}

#endif
