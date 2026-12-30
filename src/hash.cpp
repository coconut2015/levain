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
#include "hash.hpp"

#include <algorithm>

namespace levain
{
    namespace
    {
        typedef std::array<std::uint32_t, 8> State;

        // the first 32 bits of the fractions of the cube roots of the first 64 primes
        const std::uint32_t CONSTANTS[64] = {
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4,
            0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe,
            0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f,
            0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7,
            0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc,
            0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
            0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116,
            0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
            0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7,
            0xc67178f2};

        std::uint32_t
        rotate (std::uint32_t value, int count)
        {
            return (value >> count) | (value << (32 - count));
        }

        /** Adds a block of 64 bytes. */
        void
        addBlock (State& state, std::string_view block)
        {
            std::uint32_t words[64];
            for (int i = 0; i < 16; ++i)
            {
                words[i] = 0;
                for (int j = 0; j < 4; ++j)
                {
                    words[i] = (words[i] << 8) | static_cast<unsigned char> (block[i * 4 + j]);
                }
            }
            for (int i = 16; i < 64; ++i)
            {
                std::uint32_t a = words[i - 15];
                std::uint32_t b = words[i - 2];
                words[i] = words[i - 16] + (rotate (a, 7) ^ rotate (a, 18) ^ (a >> 3)) +
                           words[i - 7] + (rotate (b, 17) ^ rotate (b, 19) ^ (b >> 10));
            }
            auto [a, b, c, d, e, f, g, h] = state;
            for (int i = 0; i < 64; ++i)
            {
                std::uint32_t first = h + (rotate (e, 6) ^ rotate (e, 11) ^ rotate (e, 25)) +
                                      ((e & f) ^ (~e & g)) + CONSTANTS[i] + words[i];
                std::uint32_t second = (rotate (a, 2) ^ rotate (a, 13) ^ rotate (a, 22)) +
                                       ((a & b) ^ (a & c) ^ (b & c));
                h = g;
                g = f;
                f = e;
                e = d + first;
                d = c;
                c = b;
                b = a;
                a = first + second;
            }
            State added = {a, b, c, d, e, f, g, h};
            for (std::size_t i = 0; i < state.size (); ++i)
            {
                state[i] += added[i];
            }
        }
    }

    void
    Hasher::add (std::string_view text)
    {
        m_size += text.size ();
        if (!m_rest.empty ())
        {
            std::size_t missing = std::min (64 - m_rest.size (), text.size ());
            m_rest += text.substr (0, missing);
            text.remove_prefix (missing);
            if (m_rest.size () < 64)
            {
                return;
            }
            addBlock (m_state, m_rest);
            m_rest.clear ();
        }
        for (; text.size () >= 64; text.remove_prefix (64))
        {
            addBlock (m_state, text.substr (0, 64));
        }
        m_rest = text;
    }

    std::string
    Hasher::finish ()
    {
        // it ends with a one, zeros, and the number of bits
        std::uint64_t bits = m_size * 8;
        std::string end = "\x80";
        end.append ((119 - m_size % 64) % 64, '\0');
        for (int shift = 56; shift >= 0; shift -= 8)
        {
            end += static_cast<char> (bits >> shift);
        }
        add (end);
        std::string result;
        for (std::uint32_t word : m_state)
        {
            for (int shift = 28; shift >= 0; shift -= 4)
            {
                result += "0123456789abcdef"[(word >> shift) & 15];
            }
        }
        return result;
    }

    std::string
    getHash (std::string_view text)
    {
        Hasher hasher;
        hasher.add (text);
        return hasher.finish ();
    }
}
