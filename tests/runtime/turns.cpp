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
// Threads that take turns, for 'levain test --schedule', keep what the runtime promises otherwise.
// usage: turns <number of the order>
#include <algorithm>
#include <cstdlib>
#include <levain_runtime.hpp>
#include <string>

const char* const lv::fileName = "turns";

namespace
{
    /** Starts a task that nobody waits for before the end of the block. */
    template <class Action>
    void
    start (lv::Tasks& tasks, const Action& action)
    {
        tasks.start<void> (0, [&] (lv::Context&) { return action; }, false);
    }

    /** A loop that starts many short tasks never has the threads of all of them. */
    bool
    endsTasks ()
    {
        constexpr int COUNT = 3000;
        int ended = 0; // only one thread at a time runs, so nothing protects it
        int most = 0;
        lv::Tasks tasks (0);
        for (int i = 0; i < COUNT; ++i)
        {
            start (tasks, [&ended] { ++ended; });
            most = std::max (most, i + 1 - ended);
        }
        tasks.wait ();
        tasks.finish ();
        if (ended != COUNT || most > COUNT / 4)
        {
            std::printf ("%d of %d tasks ended, and %d were there at once\n", ended, COUNT, most);
            return false;
        }
        return true;
    }

    /** The same as in read_write_order.cpp, but with turns. */
    bool
    keepsOrder ()
    {
        lv::ReadWriteMonitor monitor{0};
        std::string order;
        lv::Tasks tasks (0);
        {
            lv::Locked lock (monitor, true);
            lv::take (0, lock);
            for (const char name : {'a', 'r', 'b', 'r', 'c'})
            {
                const std::uint64_t count = monitor.countLine ();
                start (tasks,
                       [&monitor, &order, name]
                       {
                           lv::Locked own (monitor, name == 'r');
                           lv::take (0, own);
                           order += name;
                       });
                while (monitor.countLine () == count) // until it waits
                {
                    lv::Turns::pass ();
                }
            }
        }
        tasks.wait ();
        tasks.finish ();
        if (order != "arrbc")
        {
            std::printf ("the order is %s\n", order.c_str ());
            return false;
        }
        return true;
    }

    /** After the longest limit, the time stays at its end. */
    bool
    keepsTime ()
    {
        const auto last = lv::Waiter::Clock::time_point::max ();
        lv::Waiter::current ()->waitUntil ("nothing", [] { return false; }, last);
        lv::Turns::pass ();
        if (lv::Turns::now () != last)
        {
            std::printf ("the time goes back\n");
            return false;
        }
        return true;
    }
}

int
main (int, char** arguments)
{
    lv::Turns::begin (std::strtoull (arguments[1], nullptr, 10));
    if (!endsTasks () || !keepsOrder () || !keepsTime ())
    {
        return 1;
    }
    std::printf ("ok\n");
    return 0;
}
