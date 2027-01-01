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
// Many threads make, resize and free memory in the global context at once, also memory that came
// from another thread, and that of a thread that has ended.
#include <levain_runtime.hpp>
#include <thread>
#include <vector>

const char* const lv::fileName = "shared_context";

namespace
{
    constexpr int THREADS = 8;
    constexpr int ROUNDS = 40;
    constexpr int COUNT = 200;

    struct Block
    {
        std::int64_t* data = nullptr;
        std::int64_t size = 0;
    };

    std::int64_t
    sizeOf (int round, int index)
    {
        // mostly small ones, and some that are larger than all that is kept for a thread
        return index % 50 == 0 ? 20000 + round : 1 + (round * 7 + index) % 100;
    }

    void
    fill (Block& block, std::int64_t from, std::int64_t value)
    {
        for (std::int64_t i = from; i < block.size; ++i)
        {
            block.data[i] = value + i;
        }
    }

    bool
    isRight (const Block& block, std::int64_t value)
    {
        for (std::int64_t i = 0; i < block.size; ++i)
        {
            if (block.data[i] != value + i)
            {
                return false;
            }
        }
        return true;
    }

    /** Checks and frees what another thread has made in the round before, and makes new blocks. */
    int
    work (std::vector<Block>& blocks, int round)
    {
        int wrongCount = 0;
        for (int i = 0; i < COUNT; ++i)
        {
            Block& block = blocks[i];
            if (round != 0)
            {
                wrongCount += !isRight (block, (round - 1) * 1000 + i);
                lv::deallocate (lv::headerOf (block.data));
            }
            const std::int64_t value = round * 1000 + i;
            block.size = sizeOf (round, i);
            block.data = lv::allocate<std::int64_t> (lv::global (), block.size, 0);
            fill (block, 0, value);
            if (i % 3 == 0)
            {
                const std::int64_t old = block.size;
                block.size = old * 2;
                void* memory = lv::global ().reallocate (
                    lv::headerOf (block.data),
                    sizeof (lv::Header) + std::size_t (block.size) * sizeof (std::int64_t));
                block.data =
                    reinterpret_cast<std::int64_t*> (static_cast<lv::Header*> (memory) + 1);
                fill (block, old, value);
            }
        }
        return wrongCount;
    }
}

int
main ()
{
    lv::GlobalContext global;
    lv::globalPointer () = &global;
    if (lv::memoryUsed (global) != 0)
    {
        std::printf ("the context took memory before its first use\n");
        return 1;
    }
    std::vector<std::vector<Block>> blocks (THREADS, std::vector<Block> (COUNT));
    std::atomic<int> wrongCount{0};
    for (int round = 0; round < ROUNDS; ++round)
    {
        std::vector<std::thread> threads;
        for (int i = 0; i < THREADS; ++i)
        {
            // each round, a thread gets the blocks of another one
            threads.emplace_back ([&, i]
                                  { wrongCount += work (blocks[(i + round) % THREADS], round); });
        }
        for (std::thread& thread : threads)
        {
            thread.join ();
        }
    }
    if (wrongCount != 0)
    {
        std::printf ("a block changed while a thread had it\n");
        return 1;
    }
    std::printf ("ok\n");
    return 0;
}
