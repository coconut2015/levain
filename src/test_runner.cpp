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
#include "test_runner.hpp"

#include "builder.hpp"
#include "trace.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

namespace fs = std::filesystem;

namespace levain
{
    namespace
    {
        using Clock = std::chrono::steady_clock;

        /** The signal that stops the tests, such as that of Ctrl-C. */
        volatile std::sig_atomic_t stoppedBy = 0;

        void
        stop (int signal)
        {
            stoppedBy = signal;
        }

        /** Remembers a signal while the tests run, so that none of them is left behind. */
        class SignalCatcher
        {
        public:
            explicit SignalCatcher (int signal)
                : m_signal (signal)
            {
                struct sigaction action = {};
                action.sa_handler = stop;
                sigemptyset (&action.sa_mask);
                sigaction (signal, nullptr, &m_before);
                if (m_before.sa_handler != SIG_IGN)
                {
                    sigaction (signal, &action, nullptr);
                }
            }

            SignalCatcher (const SignalCatcher&) = delete;
            SignalCatcher& operator= (const SignalCatcher&) = delete;

            ~SignalCatcher ()
            {
                sigaction (m_signal, &m_before, nullptr);
            }

        private:
            int m_signal;
            struct sigaction m_before = {};
        };

        std::string
        describe (int milliseconds)
        {
            return milliseconds % 1000 == 0 ? std::to_string (milliseconds / 1000) + "s"
                                            : std::to_string (milliseconds) + "ms";
        }

        /** What is wrong with how a test ended, or nothing. The runtime chooses the numbers. */
        std::string
        findFailure (const Symbol* test, int status)
        {
            int code = WIFEXITED (status) ? WEXITSTATUS (status) : -1;
            std::string found = code == 0   ? "without an error"
                                : code == 1 ? "with an error"
                                : code == 3 ? "with an exception"
                                            : "";
            if (code == 4)
            {
                return ""; // only a test that expects this one ends so
            }
            if (code == 5)
            {
                return "all of its tasks waited for each other";
            }
            if (found.empty ())
            {
                return "it crashed";
            }
            if (test->expectedException != nullptr)
            {
                const std::string& exception = test->expectedException->symbol->name;
                return "it ended " + (code == 0 ? "without '" + exception + "'"
                                      : code == 3
                                          ? "with another exception than '" + exception + "'"
                                          : found + " and not with '" + exception + "'");
            }
            if (test->expectedError != nullptr)
            {
                const std::string& error = test->expectedError->symbol->name;
                return "it ended " + (code == 1 ? "with another error than '" + error + "'"
                                                : found + " and not with '" + error + "'");
            }
            return code == (test->expectsError ? 1 : 0) ? "" : "it ended " + found;
        }

        class Runner
        {
        public:
            Runner (std::vector<Test>& tests, const fs::path& executable, const fs::path& directory,
                    const Schedules& schedules, bool isQuiet)
                : m_tests (tests)
                , m_isQuiet (isQuiet)
                , m_executable (executable.string ())
                , m_directory (directory)
                , m_schedules (schedules)
                , m_progress (tests.size ())
            {
                for (std::size_t i = 0; i < tests.size (); ++i)
                {
                    const bool isSkipped = !tests[i].function->skipReason.empty ();
                    // the order cannot matter if there is only one
                    const std::uint64_t most = tests[i].canWait ? schedules.count : 1;
                    m_progress[i].end =
                        isSkipped ? 0
                                  : std::max (std::uint64_t (1), std::min (most, schedules.count));
                }
            }

            ~Runner ()
            {
                for (const auto& [process, run] : m_running)
                {
                    kill (process, SIGKILL);
                }
                for (const auto& [process, run] : m_running)
                {
                    while (waitpid (process, nullptr, 0) < 0 && errno == EINTR)
                    {
                    }
                }
            }

            /** Returns whether nobody stopped it. */
            bool
            run ()
            {
                std::size_t limit = std::max (1u, std::thread::hardware_concurrency ());
                std::size_t next = 0;
                std::size_t shown = 0;
                while (shown < m_tests.size ())
                {
                    if (stoppedBy != 0)
                    {
                        return false;
                    }
                    bool hasNews = false;
                    while (next < m_tests.size () && m_progress[next].next >= m_progress[next].end)
                    {
                        ++next;
                    }
                    if (next < m_tests.size () && m_running.size () < limit)
                    {
                        start (next, m_progress[next].next++);
                        hasNews = true;
                    }
                    hasNews = finishSome () || hasNews;
                    for (; shown < m_tests.size () && m_progress[shown].isDone (); ++shown)
                    {
                        takeResults (shown);
                        show (m_tests[shown]);
                    }
                    if (!hasNews)
                    {
                        std::this_thread::sleep_for (std::chrono::milliseconds (1));
                    }
                }
                return true;
            }

        private:
            struct Run
            {
                std::size_t test;
                std::uint64_t order; // from 0, among those of the test
                Clock::time_point start;
                bool isLate = false;
            };

            /** Which orders of tasks a test still has to run in. */
            struct Progress
            {
                std::uint64_t next = 0;
                std::uint64_t end = 1; // it ends with the first one that failed
                std::uint64_t running = 0;
                /** Where the test came by, and in which order first. */
                std::map<std::pair<std::string, int>, std::uint64_t> reached;
                std::vector<std::pair<std::uint64_t, double>> seconds; // of each order

                bool
                isDone () const
                {
                    return next >= end && running == 0;
                }
            };

            std::vector<Test>& m_tests;
            bool m_isQuiet;
            std::string m_executable;
            fs::path m_directory;
            Schedules m_schedules;
            std::vector<Progress> m_progress;
            std::map<pid_t, Run> m_running;

            fs::path
            getOutput (const Run& run) const
            {
                return m_directory / ("output" + getName (run));
            }

            fs::path
            getCoverage (const Run& run) const
            {
                return m_directory / ("coverage" + getName (run));
            }

            static std::string
            getName (const Run& run)
            {
                return std::to_string (run.test) + "-" + std::to_string (run.order);
            }

            void
            readCoverage (const Run& run)
            {
                std::ifstream file (getCoverage (run));
                for (std::string text; std::getline (file, text) && !file.eof ();)
                {
                    // a line without an end is not complete
                    std::size_t space = text.rfind (' ');
                    auto [place, isNew] = m_progress[run.test].reached.try_emplace (
                        {text.substr (0, space), std::atoi (text.c_str () + space + 1)}, run.order);
                    place->second = std::min (place->second, run.order);
                }
            }

            /**
             * Only orders up to the one that failed count. Some after it have run too, but how many
             * depends on which was faster.
             */
            void
            takeResults (std::size_t index)
            {
                Progress& progress = m_progress[index];
                for (const auto& [place, order] : progress.reached)
                {
                    if (order <= progress.end)
                    {
                        m_tests[index].reached.insert (place);
                    }
                }
                for (const auto& [order, seconds] : std::exchange (progress.seconds, {}))
                {
                    if (order <= progress.end)
                    {
                        m_tests[index].seconds += seconds;
                    }
                }
                progress.reached.clear ();
            }

            void
            start (std::size_t index, std::uint64_t order)
            {
                const Run run{index, order, Clock::now ()};
                std::string position = std::to_string (m_tests[index].position);
                std::string output = getOutput (run).string ();
                std::string schedule = std::to_string (m_schedules.first + order);
                char* arguments[] = {m_executable.data (), position.data (), nullptr};
                std::string coverage = getCoverage (run).string ();
                pid_t process = fork ();
                if (process < 0)
                {
                    throw std::runtime_error ("cannot start a test");
                }
                if (process == 0)
                {
                    int input = open ("/dev/null", O_RDONLY);
                    int file = open (output.c_str (), O_WRONLY | O_CREAT | O_TRUNC, 0600);
                    if (input >= 0 && file >= 0 && dup2 (input, 0) >= 0 && dup2 (file, 1) >= 0 &&
                        dup2 (file, 2) >= 0 &&
                        setenv ("LEVAIN_COVERAGE", coverage.c_str (), 1) == 0 &&
                        (m_schedules.count == 0
                             ? unsetenv ("LEVAIN_SCHEDULE")
                             : setenv ("LEVAIN_SCHEDULE", schedule.c_str (), 1)) == 0)
                    {
                        for (int opened : {input, file})
                        {
                            if (opened > 2)
                            {
                                close (opened);
                            }
                        }
                        execv (m_executable.c_str (), arguments);
                    }
                    _exit (127);
                }
                m_running[process] = run;
                ++m_progress[index].running;
            }

            /** Returns whether a test ended. */
            bool
            finishSome ()
            {
                bool hasNews = false;
                for (auto entry = m_running.begin (); entry != m_running.end ();)
                {
                    auto& [process, run] = *entry;
                    Test& test = m_tests[run.test];
                    Progress& progress = m_progress[run.test];
                    const bool isNeeded = run.order < progress.end; // no earlier one has failed
                    std::chrono::duration<double> time = Clock::now () - run.start;
                    int status = 0;
                    pid_t ended = waitpid (process, &status, WNOHANG);
                    if (ended == 0 || (ended < 0 && errno == EINTR))
                    {
                        if (!isNeeded)
                        {
                            kill (process, SIGKILL);
                        }
                        else if (!run.isLate && time.count () * 1000 > test.function->timeLimit)
                        {
                            run.isLate = true;
                            kill (process, SIGKILL);
                        }
                        ++entry;
                        continue;
                    }
                    if (ended < 0)
                    {
                        throw std::runtime_error ("cannot find out how a test ended");
                    }
                    std::error_code error;
                    --progress.running;
                    if (!isNeeded)
                    {
                        fs::remove (getOutput (run), error);
                        entry = m_running.erase (entry);
                        hasNews = true;
                        continue;
                    }
                    progress.seconds.emplace_back (run.order, time.count ());
                    const std::string failure =
                        run.isLate && WIFSIGNALED (status) && WTERMSIG (status) == SIGKILL
                            ? "it took longer than " + describe (test.function->timeLimit)
                            : findFailure (test.function, status);
                    if (!failure.empty ())
                    {
                        progress.end = run.order; // only earlier ones can take its place
                        test.failure = failure;
                        if (m_schedules.count != 0)
                        {
                            test.schedule = m_schedules.first + run.order;
                            test.failure += " in order " + std::to_string (*test.schedule);
                        }
                        // nobody reads what the others write
                        std::ostringstream text;
                        text << std::ifstream (getOutput (run), std::ios::binary).rdbuf ();
                        test.output = nameTraces (text.str ());
                    }
                    readCoverage (run);
                    fs::remove (getOutput (run), error);
                    fs::remove (getCoverage (run), error);
                    entry = m_running.erase (entry);
                    hasNews = true;
                }
                return hasNews;
            }

            void
            show (const Test& test) const
            {
                if (m_isQuiet)
                {
                    return;
                }
                const std::string& name = test.function->name;
                if (!test.function->skipReason.empty ())
                {
                    std::cout << "skipped " << name << ": " << test.function->skipReason
                              << std::endl;
                    return;
                }
                if (test.failure.empty ())
                {
                    // nobody needs to read what it wrote, or about an error that has to be there
                    std::cout << (test.isProved ? "proved " : "passed ") << name;
                    if (test.canWait && m_schedules.count > 1)
                    {
                        std::cout << " in " << m_schedules.count << " orders";
                    }
                    std::cout << std::endl;
                    return;
                }
                std::cout << test.output;
                if (!test.output.empty () && test.output.back () != '\n')
                {
                    std::cout << '\n';
                }
                std::cout << "FAILED " << name << ": " << test.failure << std::endl;
            }
        };

        /**
         * Whether a singleton that a test can make waits when it is released, after the test. That
         * is not in the facts of the test. Releasing one can make others.
         */
        bool
        canEndWaiting (const Symbol* test)
        {
            std::vector<const Symbol*> found (test->singletons.begin (), test->singletons.end ());
            std::set<const Symbol*> seen (found.begin (), found.end ());
            for (std::size_t i = 0; i < found.size (); ++i)
            {
                const Symbol* release = found[i]->type->symbol->release;
                if (release == nullptr)
                {
                    continue;
                }
                if (release->facts.waits)
                {
                    return true;
                }
                for (const Symbol* singleton : release->singletons)
                {
                    if (seen.insert (singleton).second)
                    {
                        found.push_back (singleton);
                    }
                }
            }
            return false;
        }

        /** The same for each way to write a path that begins at a directory. */
        fs::path
        resolve (const fs::path& directory, const fs::path& path)
        {
            std::error_code error;
            fs::path result = fs::weakly_canonical (fs::absolute (directory / path), error);
            return result.has_filename () ? result : result.parent_path ();
        }

        /**
         * Whether a test is in a directory or a file such as 'test/fast', from the current
         * directory or from the one of the module.
         */
        bool
        isBelow (const Symbol* test, const std::string& name, const fs::path& module)
        {
            if (name.empty ())
            {
                return false;
            }
            fs::path file = resolve (".", test->node->tree->getPath ());
            for (const fs::path& directory : {fs::path ("."), module})
            {
                fs::path path = resolve (directory, name);
                auto [end, place] =
                    std::mismatch (path.begin (), path.end (), file.begin (), file.end ());
                if (end == path.end ())
                {
                    return true;
                }
            }
            return false;
        }

        /** Text for XML, which has no way to write most control characters. */
        std::string
        escape (const std::string& text)
        {
            std::string result;
            for (std::size_t i = 0; i < text.size ();)
            {
                std::size_t length = getLength (text, i);
                unsigned char c = (unsigned char)text[i];
                if (length == 0 || (c < 32 && c != '\n' && c != '\t'))
                {
                    result += '?';
                    ++i;
                    continue;
                }
                result += c == '&'    ? "&amp;"
                          : c == '<'  ? "&lt;"
                          : c == '>'  ? "&gt;"
                          : c == '"'  ? "&quot;"
                          : c == '\n' ? "&#10;"
                          : c == '\t' ? "&#9;"
                                      : text.substr (i, length);
                i += length;
            }
            return result;
        }
    }

    std::size_t
    getLength (const std::string& text, std::size_t start)
    {
        unsigned char first = (unsigned char)text[start];
        std::size_t length = first < 0x80                    ? 1
                             : first >= 0xC2 && first < 0xE0 ? 2
                             : first >= 0xE0 && first < 0xF0 ? 3
                             : first >= 0xF0 && first < 0xF5 ? 4
                                                             : 0;
        if (length < 2 || start + length > text.size ())
        {
            return length == 1 ? 1 : 0;
        }
        std::uint32_t code = first & (0x7F >> length);
        for (std::size_t i = 1; i < length; ++i)
        {
            unsigned char next = (unsigned char)text[start + i];
            if ((next & 0xC0) != 0x80)
            {
                return 0;
            }
            code = code << 6 | (next & 0x3F);
        }
        bool isTooLong = (length == 3 && code < 0x800) || (length == 4 && code < 0x10000);
        bool isNone = (code >= 0xD800 && code < 0xE000) || code > 0x10FFFF || code == 0xFFFE ||
                      code == 0xFFFF;
        return isTooLong || isNone ? 0 : length;
    }

    bool
    fits (const std::string& function, const std::string& name)
    {
        for (std::size_t start = function.find (name); start != std::string::npos;
             start = function.find (name, start + 1))
        {
            std::size_t end = start + name.size ();
            if ((start == 0 || std::strchr (":/.", function[start - 1]) != nullptr) &&
                (end == function.size () || std::strchr (":/.", function[end]) != nullptr))
            {
                return true;
            }
        }
        return false;
    }

    std::vector<Test>
    findTests (const Program& program, const std::vector<std::string>& only, const fs::path& module,
               bool hasProofs, std::vector<std::string>& unknown)
    {
        std::vector<Test> tests;
        std::vector<bool> isKnown (only.size ());
        std::size_t position = 0;
        for (const Symbol* function : program.functions)
        {
            if (!function->isTest)
            {
                continue;
            }
            bool isChosen = only.empty ();
            for (std::size_t i = 0; i < only.size (); ++i)
            {
                if (fits (function->name, only[i]) || isBelow (function, only[i], module))
                {
                    isChosen = true;
                    isKnown[i] = true;
                }
            }
            if (isChosen)
            {
                bool isProved = hasProofs && !function->expectsError &&
                                function->exceptions.empty () && function->facts.error.empty () &&
                                !function->facts.mayNotEnd;
                Test test;
                test.function = function;
                test.position = position;
                test.isProved = isProved;
                test.canWait = function->facts.waits || canEndWaiting (function);
                tests.push_back (test);
            }
            ++position;
        }
        for (std::size_t i = 0; i < only.size (); ++i)
        {
            if (!isKnown[i])
            {
                unknown.push_back (only[i]);
            }
        }
        return tests;
    }

    int
    runTests (std::vector<Test>& tests, const fs::path& executable, const fs::path& directory,
              const std::string& name, const std::string& command, const Schedules& schedules,
              bool isQuiet)
    {
        stoppedBy = 0;
        SignalCatcher interrupt (SIGINT);
        SignalCatcher quit (SIGQUIT);
        SignalCatcher terminate (SIGTERM);
        SignalCatcher hangUp (SIGHUP);
        SignalCatcher closedPipe (SIGPIPE); // as after 'levain test | head'
        if (!Runner (tests, executable, directory, schedules, isQuiet).run ())
        {
            (isQuiet ? std::cerr : std::cout)
                << name << ": stopped before all tests were done" << std::endl;
            return 128 + stoppedBy;
        }
        std::size_t failed = 0;
        std::size_t skipped = 0;
        for (const Test& test : tests)
        {
            failed += !test.failure.empty ();
            skipped += !test.function->skipReason.empty ();
        }
        if (isQuiet)
        {
            return stoppedBy != 0 ? 128 + stoppedBy : failed == 0 ? 0 : 1;
        }
        std::size_t count = tests.size () - skipped;
        std::cout << name << ": " << count - failed << " of " << count << " tests passed";
        if (skipped != 0)
        {
            std::cout << ", " << skipped << " skipped";
        }
        std::cout << std::endl;
        const auto first = std::find_if (tests.begin (), tests.end (), [] (const Test& test)
                                         { return test.schedule.has_value (); });
        if (first != tests.end () && schedules.count > 1)
        {
            std::cout << "to repeat that order: " << command << " --schedule " << *first->schedule
                      << " --only " << first->function->name << std::endl;
        }
        if (failed != 0 && getSetting ("LEVAIN_TRACE", "").empty ())
        {
            std::cout << "LEVAIN_TRACE=errors shows the calls that led to each error" << std::endl;
        }
        if (stoppedBy != 0)
        {
            return 128 + stoppedBy; // while the last lines were written
        }
        return failed == 0 ? 0 : 1;
    }

    void
    writeReport (const std::vector<Test>& tests, const fs::path& path, const std::string& name)
    {
        std::ostringstream cases;
        cases << std::fixed;
        cases.precision (3);
        std::size_t failed = 0;
        std::size_t skipped = 0;
        double seconds = 0;
        for (const Test& test : tests)
        {
            const Symbol* function = test.function;
            std::size_t dot = function->name.rfind ('.');
            cases << "    <testcase classname=\"" << escape (function->name.substr (0, dot))
                  << "\" name=\"" << escape (function->name.substr (dot + 1)) << "\" file=\""
                  << escape (function->node->tree->getPath ()) << "\" line=\""
                  << function->node->lexeme.line << "\" time=\"" << test.seconds << "\"";
            seconds += test.seconds;
            if (!function->skipReason.empty ())
            {
                ++skipped;
                cases << ">\n      <skipped message=\"" << escape (function->skipReason)
                      << "\"/>\n    </testcase>\n";
            }
            else if (!test.failure.empty ())
            {
                ++failed;
                cases << ">\n      <failure message=\"" << escape (test.failure) << "\">"
                      << escape (test.output) << "</failure>\n    </testcase>\n";
            }
            else
            {
                cases << "/>\n";
            }
        }
        std::ofstream file (path, std::ios::binary);
        file << std::fixed;
        file.precision (3);
        file << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<testsuites>\n  <testsuite name=\""
             << escape (name) << "\" tests=\"" << tests.size () << "\" failures=\"" << failed
             << "\" errors=\"0\" skipped=\"" << skipped << "\" time=\"" << seconds << "\">\n"
             << cases.str () << "  </testsuite>\n</testsuites>\n";
        if (!file.flush ())
        {
            throw std::runtime_error (path.string () + ": cannot write the report");
        }
    }
}
