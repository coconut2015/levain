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
#include "builder.hpp"

#include "hash.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

namespace fs = std::filesystem;

namespace levain
{
    namespace
    {
        /** The runtime, with CookMem, which comes with levain. */
        fs::path
        getIncludeDirectory ()
        {
            fs::path executable;
#if defined(__APPLE__)
            char buffer[4096];
            std::uint32_t size = sizeof (buffer);
            if (_NSGetExecutablePath (buffer, &size) == 0)
            {
                executable = fs::canonical (buffer);
            }
#else
            executable = fs::canonical ("/proc/self/exe");
#endif
            for (const char* place : {"include/levain", "../include/levain"})
            {
                fs::path directory = executable.parent_path () / place;
                if (fs::exists (directory / "levain_runtime.hpp"))
                {
                    return directory;
                }
            }
            throw std::runtime_error ("the directory include/levain is missing next to levain");
        }

        /** The C++ compiler with its options, but without files. */
        std::string
        getCompiler (bool isRelease)
        {
            std::string command = getSetting ("CXX", LEVAIN_CXX);
            command += isRelease ? " -O2" : " -O0 -g";
            command += " -std=c++17 -fno-strict-aliasing -w";
            // a * b + c is rounded twice everywhere, and a loop that never ends really does not end
            command += " -ffp-contract=off -fno-finite-loops";
            return command + " -I" + quote (getIncludeDirectory ().string ());
        }

        int
        reportFailure ()
        {
            std::cerr << "levain: the C++ compiler failed; this is a bug in levain\n";
            return 2;
        }

        void
        writeFile (const fs::path& path, const std::string& text)
        {
            std::ofstream file (path, std::ios::binary);
            file << text;
            if (!file.flush ())
            {
                throw std::runtime_error (path.string () + ": cannot write the file");
            }
        }

        std::string
        readFile (const fs::path& path)
        {
            std::ifstream file (path, std::ios::binary);
            std::ostringstream text;
            text << file.rdbuf ();
            if (!file)
            {
                throw std::runtime_error (path.string () + ": cannot read the file");
            }
            return text.str ();
        }

        /** What a command writes. */
        std::string
        getOutput (const std::string& command)
        {
            std::string result;
            FILE* pipe = popen (command.c_str (), "r");
            if (pipe == nullptr)
            {
                return result;
            }
            char buffer[4096];
            for (std::size_t count; (count = fread (buffer, 1, sizeof (buffer), pipe)) > 0;)
            {
                result.append (buffer, count);
            }
            pclose (pipe);
            return result;
        }

        /** Compiles files that are not compiled yet, and keeps the objects. */
        class Builder
        {
        public:
            explicit Builder (const fs::path& directory)
                : m_directory (fs::absolute (directory))
                , m_include (getIncludeDirectory ())
                , m_compiler (getCompiler (false))
            {
                m_version = getOutput (getSetting ("CXX", LEVAIN_CXX) + " --version 2>/dev/null");
                addToKey (m_compiler);
                addToKey (m_version);
                for (const char* name : {"CPATH", "CPLUS_INCLUDE_PATH", "GCC_EXEC_PREFIX",
                                         "SDKROOT", "MACOSX_DEPLOYMENT_TARGET"})
                {
                    addToKey (getSetting (name, ""));
                }
                for (const fs::directory_entry& entry :
                     fs::recursive_directory_iterator (m_include))
                {
                    if (entry.is_regular_file ())
                    {
                        m_headers.push_back (entry.path ());
                    }
                }
                std::sort (m_headers.begin (), m_headers.end ());
                for (const fs::path& header : m_headers)
                {
                    addToKey (header.lexically_relative (m_include).string ());
                    addToKey (readFile (header));
                }
                m_key = getHash (m_key);
            }

            int
            build (const std::vector<CppFile>& files, const fs::path& output)
            {
                std::vector<std::string> objects;
                std::vector<std::string> missing;
                for (const CppFile& file : files)
                {
                    std::string name = file.name + "-" + getHash (m_key + file.code).substr (0, 32);
                    objects.push_back (name);
                    if (!fs::exists (m_directory / (name + ".o")))
                    {
                        replace (m_directory / (name + ".cpp"), file.code);
                        missing.push_back (name);
                    }
                }
                if (!missing.empty () && !compileAll (missing))
                {
                    return reportFailure ();
                }
                std::string list;
                for (const std::string& name : objects)
                {
                    list += quoteForList ((m_directory / (name + ".o")).string ()) + "\n";
                }
                fs::path listFile = getTemporary ("objects");
                writeFile (listFile, list);
                int status = runCommand (m_compiler + " " + quote ("@" + listFile.string ()) +
                                         " -o " + quote (output.string ()));
                fs::remove (listFile);
                if (status != 0)
                {
                    return reportFailure ();
                }
                removeOld ();
                return 0;
            }

        private:
            fs::path m_directory;
            fs::path m_include;
            std::string m_compiler;
            std::string m_version;
            std::vector<fs::path> m_headers;
            /** What each object is made from besides its own C++. */
            std::string m_key;

            void
            addToKey (const std::string& text)
            {
                m_key += std::to_string (text.size ()) + ":" + text;
            }

            /** Two builds can run at once, so a file gets its name when it is complete. */
            fs::path
            getTemporary (const std::string& name) const
            {
                return m_directory / (name + "." + std::to_string (getpid ()) + ".tmp");
            }

            void
            replace (const fs::path& path, const std::string& text) const
            {
                fs::path temporary = getTemporary (path.filename ().string ());
                writeFile (temporary, text);
                fs::rename (temporary, path);
            }

            static std::string
            quoteForList (const std::string& path)
            {
                std::string result = "\"";
                for (char c : path)
                {
                    result += c == '"' || c == '\\' ? std::string ("\\") + c : std::string (1, c);
                }
                return result + "\"";
            }

            /**
             * Reading the runtime takes most of the time for a small file, so it is compiled once.
             * The compilers want headers that were not touched since then, so here their times
             * count.
             *
             * @return  the option that uses it, or nothing if that did not work
             */
            std::string
            prepareRuntime ()
            {
                std::string key = m_key;
                for (const fs::path& header : m_headers)
                {
                    key += header.string () + ":" +
                           std::to_string (std::int64_t (
                               fs::last_write_time (header).time_since_epoch ().count ())) +
                           ";";
                }
                std::string name = "runtime-" + getHash (key).substr (0, 32) + ".hpp";
                bool isClang = m_version.find ("clang") != std::string::npos;
                fs::path header = m_directory / name;
                fs::path compiled = header.string () + (isClang ? ".pch" : ".gch");
                if (!fs::exists (compiled))
                {
                    replace (header, "#include <levain_runtime.hpp>\n");
                    fs::path temporary = getTemporary (compiled.filename ().string ());
                    if (runCommand (m_compiler + " -x c++-header " + quote (header.string ()) +
                                    " -o " + quote (temporary.string ()) + " 2>/dev/null") != 0)
                    {
                        std::error_code error;
                        fs::remove (temporary, error);
                        return "";
                    }
                    fs::rename (temporary, compiled);
                }
                return " -include " + quote (header.string ());
            }

            std::string
            getCommand (const std::string& name, const std::string& options) const
            {
                return m_compiler + options + " -c " +
                       quote ((m_directory / (name + ".cpp")).string ()) + " -o " +
                       quote (getTemporary (name + ".o").string ());
            }

            /** Returns whether all of them could be compiled. */
            bool
            compileAll (const std::vector<std::string>& names)
            {
                std::string runtime = prepareRuntime ();
                std::size_t limit = std::max (1u, std::thread::hardware_concurrency ());
                std::map<pid_t, std::string> running;
                bool isRight = true;
                std::size_t next = 0;
                while (!running.empty () || (isRight && next < names.size ()))
                {
                    if (isRight && next < names.size () && running.size () < limit)
                    {
                        // a second try tells what is wrong
                        std::string command = getCommand (names[next], runtime);
                        if (!runtime.empty ())
                        {
                            command += " 2>/dev/null || " + getCommand (names[next], "");
                        }
                        running[start (command)] = names[next];
                        ++next;
                        continue;
                    }
                    int status = 0;
                    pid_t process = waitpid (-1, &status, 0);
                    auto found = running.find (process);
                    if (process < 0)
                    {
                        throw std::runtime_error ("cannot wait for the C++ compiler");
                    }
                    if (found == running.end ())
                    {
                        continue;
                    }
                    if (WIFEXITED (status) && WEXITSTATUS (status) == 0)
                    {
                        fs::rename (getTemporary (found->second + ".o"),
                                    m_directory / (found->second + ".o"));
                    }
                    else
                    {
                        isRight = false;
                    }
                    running.erase (found);
                }
                return isRight;
            }

            static pid_t
            start (const std::string& command)
            {
                pid_t process = fork ();
                if (process < 0)
                {
                    throw std::runtime_error ("cannot start the C++ compiler");
                }
                if (process == 0)
                {
                    execl ("/bin/sh", "sh", "-c", command.c_str (), nullptr);
                    _exit (127);
                }
                return process;
            }

            /**
             * Removes what is older than a day, but for the last versions of each file. If somebody
             * needs one of the others, it is only compiled again.
             */
            void
            removeOld () const
            {
                static const std::size_t KEPT = 8;
                std::error_code error; // another build can remove the same
                std::map<std::string, std::vector<fs::directory_entry>> versions;
                auto now = fs::file_time_type::clock::now ();
                for (const fs::directory_entry& entry : fs::directory_iterator (m_directory, error))
                {
                    std::string name = entry.path ().filename ().string ();
                    std::string ending = entry.path ().extension ().string ();
                    versions[name.substr (0, name.rfind ('-')) + ending].push_back (entry);
                }
                for (auto& [name, entries] : versions)
                {
                    bool isTemporary = name.find (".tmp") != std::string::npos;
                    std::map<fs::path, fs::file_time_type> times;
                    for (const fs::directory_entry& entry : entries)
                    {
                        times[entry.path ()] = fs::last_write_time (entry.path (), error);
                    }
                    std::sort (entries.begin (), entries.end (),
                               [&] (const fs::directory_entry& a, const fs::directory_entry& b)
                               { return times[a.path ()] > times[b.path ()]; });
                    for (std::size_t i = isTemporary ? 0 : KEPT; i < entries.size (); ++i)
                    {
                        if (now - times[entries[i].path ()] > std::chrono::hours (24))
                        {
                            fs::remove (entries[i].path (), error);
                        }
                    }
                }
            }
        };
    }

    std::string
    quote (const std::string& text)
    {
        std::string result = "'";
        for (char c : text)
        {
            result += c == '\'' ? "'\\''" : std::string (1, c);
        }
        return result + "'";
    }

    std::string
    getSetting (const char* name, const char* fallback)
    {
        const char* value = std::getenv (name);
        return value != nullptr && *value != 0 ? value : fallback;
    }

    int
    runCommand (const std::string& command)
    {
        int status = std::system (command.c_str ());
        if (WIFSIGNALED (status))
        {
            return 128 + WTERMSIG (status); // as a shell says it
        }
        return WIFEXITED (status) ? WEXITSTATUS (status) : 2;
    }

    int
    compile (const std::string& code, const fs::path& output, bool isRelease)
    {
        fs::path source = output;
        source += ".cpp";
        writeFile (source, code);
        int status = runCommand (getCompiler (isRelease) + " " + quote (source.string ()) + " -o " +
                                 quote (output.string ()));
        return status == 0 ? 0 : reportFailure ();
    }

    int
    compile (const std::vector<CppFile>& files, const fs::path& directory, const fs::path& output)
    {
        return Builder (directory).build (files, output);
    }
}
