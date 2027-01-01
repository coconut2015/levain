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
// Who waits for a ReadWriteContext gets a turn: writers in their order, no new reader before a
// writer that waits, and all readers that wait before the next writer.
#include <levain_runtime.hpp>
#include <string>
#include <thread>
#include <vector>

const char* const lv::fileName = "read_write_order";

namespace
{
    /** Threads that wait for the same object, and the order in which they got it. */
    class Line
    {
    public:
        lv::ReadWriteMonitor monitor{0};
        std::string order;

        void
        add (char name, bool isReading)
        {
            const std::uint64_t count = monitor.countLine ();
            m_threads.emplace_back ([this, name, isReading] { enter (name, isReading); });
            while (monitor.countLine () == count) // until it waits, so the next one is behind it
            {
                std::this_thread::yield ();
            }
        }

        void
        enter (char name, bool isReading)
        {
            lv::Locked lock (monitor, isReading);
            lv::take (0, lock);
            std::lock_guard<std::mutex> guard (m_mutex);
            order += name;
        }

        void
        finish ()
        {
            for (std::thread& thread : m_threads)
            {
                thread.join ();
            }
        }

    private:
        std::mutex m_mutex; // for the order
        std::vector<std::thread> m_threads;
    };

    bool
    isRight (const std::string& what, const std::string& order, const std::string& expected)
    {
        if (order != expected)
        {
            std::printf ("%s: %s and not %s\n", what.c_str (), order.c_str (), expected.c_str ());
        }
        return order == expected;
    }

    /** Somebody who comes again at once is behind all that wait already. */
    bool
    checkWriters ()
    {
        Line line;
        {
            lv::Locked lock (line.monitor);
            lv::take (0, lock);
            for (char name : {'a', 'b', 'c', 'd'})
            {
                line.add (name, false);
            }
        }
        line.enter ('e', false);
        line.finish ();
        return isRight ("writers", line.order, "abcde");
    }

    /** One that reads comes after a writer that waits, and before the writer after that one. */
    bool
    checkReaders ()
    {
        Line line;
        {
            lv::Locked lock (line.monitor, true);
            lv::take (0, lock);
            line.add ('a', false);
            line.add ('r', true);
            line.add ('b', false);
            line.add ('r', true);
        }
        line.finish ();
        return isRight ("readers", line.order, "arrb");
    }
}

int
main ()
{
    const bool areRight = checkWriters ();
    if (!checkReaders () || !areRight)
    {
        return 1;
    }
    std::printf ("ok\n");
    return 0;
}
