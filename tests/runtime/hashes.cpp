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
#include "../../src/hash.hpp"

#include <cstdio>
#include <string>

/** Compares with what another program gives, at the lengths where the last blocks change. */
int
main ()
{
    struct Example
    {
        std::size_t length;
        const char* hash;
    };
    const Example EXAMPLES[] = {
        {0, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
        {1, "ca978112ca1bbdcafac231b39a23dc4da786eff8147c4e72b9807785afee48bb"},
        {55, "9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318"},
        {56, "b35439a4ac6f0948b6d6f9e3c6af0f5f590ce20f1bde7090ef7970686ec6738a"},
        {63, "7d3e74a05d7db15bce4ad9ec0658ea98e3f06eeecf16b4c6fff2da457ddc2f34"},
        {64, "ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb"},
        {65, "635361c48bb9eab14198e76ea8ab7f1a41685d6ad62aa9146d301d4f17eb0ae0"},
        {119, "31eba51c313a5c08226adf18d4a359cfdfd8d2e816b13f4af952f7ea6584dcfb"},
        {120, "2f3d335432c70b580af0e8e1b3674a7c020d683aa5f73aaaedfdc55af904c21c"},
        {1000000, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"},
    };
    int failed = 0;
    for (const Example& example : EXAMPLES)
    {
        if (levain::getHash (std::string (example.length, 'a')) != example.hash)
        {
            std::printf ("wrong for %zu bytes\n", example.length);
            ++failed;
        }
        for (std::size_t piece : {1, 7, 63, 64, 65, 1000})
        {
            levain::Hasher hasher;
            for (std::size_t i = 0; i < example.length; i += piece)
            {
                hasher.add (std::string (std::min<std::size_t> (piece, example.length - i), 'a'));
            }
            if (hasher.finish () != example.hash)
            {
                std::printf ("wrong for %zu bytes in pieces of %zu\n", example.length, piece);
                ++failed;
            }
        }
    }
    // from FIPS 180-2
    if (levain::getHash ("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") !=
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1")
    {
        std::puts ("wrong for the example of the standard");
        ++failed;
    }
    return failed;
}
