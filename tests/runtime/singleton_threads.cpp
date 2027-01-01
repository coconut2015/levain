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
// Many threads use a singleton for the first time at once. All of them must see a finished object,
// and only one may make it. The thread sanitizer reports it if one could see less on another
// computer, where writes arrive in another order.
#include <levain_runtime.hpp>
#include <thread>
#include <vector>

const char* const lv::fileName = "singleton_threads";

namespace
{
    constexpr int THREADS = 8;
    constexpr int ROUNDS = 200;
    constexpr int SIZE = 64;

    struct Object
    {
        std::int64_t values[SIZE];
    };

    lv::Singleton<Object> singletons[ROUNDS];
    int madeCount = 0; // no atomic, since only one thread at a time may be here

    Object
    make (int round)
    {
        ++madeCount;
        if (round % 5 == 0 && madeCount % 2 == 0)
        {
            throw lv::Unwind (); // the next thread tries again
        }
        Object object;
        for (int i = 0; i < SIZE; ++i)
        {
            object.values[i] = round + i;
        }
        return object;
    }

    bool
    isRight (int round)
    {
        while (true)
        {
            try
            {
                const Object& object = singletons[round].get ([round] { return make (round); });
                for (int i = 0; i < SIZE; ++i)
                {
                    if (object.values[i] != round + i)
                    {
                        return false;
                    }
                }
                return true;
            }
            catch (const lv::Unwind&)
            {
            }
        }
    }
}

int
main ()
{
    lv::GlobalContext global;
    lv::globalPointer () = &global;
    for (int round = 0; round < ROUNDS; ++round)
    {
        std::atomic<bool> canStart{false};
        std::atomic<int> wrongCount{0};
        std::vector<std::thread> threads;
        for (int i = 0; i < THREADS; ++i)
        {
            threads.emplace_back (
                [&]
                {
                    while (!canStart)
                    {
                    }
                    wrongCount += !isRight (round);
                });
        }
        canStart = true;
        for (std::thread& thread : threads)
        {
            thread.join ();
        }
        if (wrongCount != 0)
        {
            std::printf ("a thread saw an object that was not finished\n");
            return 1;
        }
    }
    std::printf ("ok\n");
    return 0;
}
