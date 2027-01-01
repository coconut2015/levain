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
// Tasks that end with an error only leave the error behind, not their arguments. A program of
// Levain cannot see how many arguments there still are, so this is C++.
#include <atomic>
#include <cstring>
#include <levain_runtime.hpp>
#include <new>

const char* const lv::fileName = "tasks_memory";

namespace
{
    thread_local int leftCount = -1; // how often this thread still gets memory, or always
}

void*
operator new (std::size_t size)
{
    void* memory = leftCount == 0 ? nullptr : std::malloc (size == 0 ? 1 : size);
    leftCount -= leftCount > 0;
    if (memory == nullptr)
    {
        throw std::bad_alloc ();
    }
    return memory;
}

void
operator delete (void* memory) noexcept
{
    std::free (memory);
}

void
operator delete (void* memory, std::size_t) noexcept
{
    std::free (memory);
}

namespace
{
    constexpr int TASKS = 100;

    int liveCount = 0; // only the thread of the block makes and frees arguments

    struct Argument
    {
        Argument ()
        {
            ++liveCount;
        }
        Argument (const Argument&)
        {
            ++liveCount;
        }
        ~Argument ()
        {
            --liveCount;
        }
    };

    /** Nobody asks for these, and all but the first one fail. */
    bool
    ignored ()
    {
        bool isFirst = false;
        {
            lv::Tasks tasks (0);
            for (int i = 0; i < TASKS; ++i)
            {
                tasks.start<void> (
                    1,
                    [i] (lv::Context&)
                    {
                        return [i, argument = Argument ()]
                        {
                            if (i > 0)
                            {
                                throw lv::Unwind{i == 1 ? "first" : "later"};
                            }
                        };
                    },
                    false);
                tasks.wait (); // so all before the next one are over
                if (liveCount > 16)
                {
                    std::printf ("%d arguments are left\n", liveCount);
                    return false;
                }
            }
            try
            {
                tasks.finish ();
            }
            catch (const lv::Unwind& unwind)
            {
                isFirst = std::strcmp (unwind.message, "first") == 0;
            }
        }
        return isFirst && liveCount == 0;
    }

    /** The first one fails after the others, and its error is still the one that goes on. */
    bool
    ordered ()
    {
        std::atomic<bool> canEnd{false};
        lv::Tasks tasks (0);
        for (int i = 0; i < TASKS; ++i)
        {
            tasks.start<void> (
                1,
                [i, &canEnd] (lv::Context&)
                {
                    return [i, &canEnd]
                    {
                        while (i == 0 && !canEnd)
                        {
                        }
                        throw lv::Unwind{i == 0 ? "first" : "later"};
                    };
                },
                false);
        }
        canEnd = true;
        try
        {
            tasks.finish ();
        }
        catch (const lv::Unwind& unwind)
        {
            return std::strcmp (unwind.message, "first") == 0;
        }
        return false;
    }

    /** Somebody catches the error of each, so nothing is left of them. */
    bool
    caught ()
    {
        lv::Tasks tasks (0);
        for (int i = 0; i < TASKS; ++i)
        {
            auto& task = tasks.start<std::string> (
                1,
                [] (lv::Context&)
                {
                    return [argument = Argument ()] () -> std::string
                    {
                        throw lv::Unwind{"small"};
                    };
                },
                true);
            try
            {
                lv::NamedTask<std::string> name (task);
                name.get ();
                return false;
            }
            catch (const lv::Unwind&)
            {
            }
            if (liveCount > 16)
            {
                std::printf ("%d arguments are left\n", liveCount);
                return false;
            }
        }
        tasks.finish ();
        return true;
    }

    /** Results that stay do not keep others from being released. */
    bool
    kept ()
    {
        lv::Tasks tasks (0);
        for (int i = 0; i < TASKS; ++i)
        {
            auto& task = tasks.start<std::string> (
                1,
                [] (lv::Context&)
                {
                    return [argument = Argument ()]
                    {
                        return std::string ("result");
                    };
                },
                true);
            lv::NamedTask<std::string> name (task);
            name.get ();
        }
        const int keptCount = liveCount;
        for (int i = 0; i < TASKS; ++i)
        {
            tasks.start<void> (
                1,
                [] (lv::Context&)
                {
                    return [argument = Argument ()] {};
                },
                false);
            tasks.wait ();
            if (liveCount > keptCount + 16)
            {
                std::printf ("%d arguments are left\n", liveCount - keptCount);
                return false;
            }
        }
        tasks.finish ();
        return keptCount == TASKS;
    }

    /** Wherever the memory ends while a task makes its error, the error still arrives. */
    bool
    withoutMemory ()
    {
        for (int count = 0; count < 8; ++count)
        {
            lv::Tasks tasks (0);
            tasks.start<void> (
                1,
                [count] (lv::Context&)
                {
                    return [count]
                    {
                        leftCount = count;
                        lv::error<lv::CheckError> (1, "small",
                                                   "a text that is too long to be in the object");
                    };
                },
                false);
            try
            {
                tasks.finish ();
                return false;
            }
            catch (const lv::CheckError& error)
            {
                if (std::strcmp (error.message, "small") != 0)
                {
                    return false;
                }
            }
        }
        return true;
    }
}

int
main ()
{
    lv::Context context;
    lv::currentPointer () = &context;
    lv::QuietScope quiet (lv::Report::Nobody);
    if (!ignored () || !ordered () || !caught () || !kept () || !withoutMemory () || liveCount != 0)
    {
        std::printf ("not right\n");
        return 1;
    }
    std::printf ("ok\n");
    return 0;
}
