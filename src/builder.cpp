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
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <regex>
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
            fs::path executable = getExecutable ();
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

        /**
         * What a trace needs does not change the code. On Linux, the short form of it lacks
         * functions that are a part of others, and 'addr2line' reads version 4 of the format best.
         */
#if defined(__APPLE__)
        const char* const RELEASE_OPTIONS = " -O2 -g1";
#else
        const char* const RELEASE_OPTIONS = " -O2 -g -gdwarf-4";
#endif

        /** The C++ compiler with its options, but without files. */
        std::string
        getCompiler (bool isRelease)
        {
            std::string command = getSetting ("CXX", LEVAIN_CXX);
            command += isRelease ? RELEASE_OPTIONS : " -O0 -g";
            command += " -std=c++17 -pthread -fno-strict-aliasing -w";
            // a * b + c is rounded twice everywhere, and a loop that never ends really does not end
            command += " -ffp-contract=off -fno-finite-loops";
            return command + " -I" + quote (getIncludeDirectory ().string ());
        }

        /** What only the linker needs: a number for each build, which 'levain trace' compares. */
#if defined(__APPLE__)
        const char* const LINK_OPTIONS = "";
#else
        const char* const LINK_OPTIONS = " -Wl,--build-id";
#endif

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

        /** What a command writes, or nothing if it fails. */
        std::optional<std::string>
        getOutput (const std::string& command)
        {
            FILE* pipe = popen (command.c_str (), "r");
            if (pipe == nullptr)
            {
                return std::nullopt;
            }
            std::string result;
            char buffer[65536];
            for (std::size_t count; (count = fread (buffer, 1, sizeof (buffer), pipe)) > 0;)
            {
                result.append (buffer, count);
            }
            bool isComplete = ferror (pipe) == 0;
            int status = pclose (pipe);
            return isComplete && status == 0 ? std::optional (result) : std::nullopt;
        }

        /**
         * 'addr2line' needs the whole name of a function that is a part of another one, or it takes
         * the name of that. GCC does not write it for 'static' functions, so there are none, and
         * '-fwhole-program' says that nobody else uses them. GCC would also use one function for
         * several that are the same, with the name of one of them. Clang does not need this.
         */
        std::string
        getOptionsForNames ()
        {
            std::optional<std::string> macros =
                getOutput (getSetting ("CXX", LEVAIN_CXX) + " -dM -E -x c++ /dev/null 2>/dev/null");
            bool isGcc = macros && macros->find ("__GNUC__") != std::string::npos &&
                         macros->find ("__clang__") == std::string::npos;
            return isGcc ? " -DLV_STATIC= -fwhole-program -fno-ipa-icf" : "";
        }

        /** Where to write an executable, which gets its name when it is complete. */
        fs::path
        getTemporaryOutput (const fs::path& output)
        {
            std::error_code error;
            fs::file_status status = fs::symlink_status (output, error);
            if (fs::exists (status) && !fs::is_regular_file (status))
            {
                return output; // such as /dev/null
            }
            fs::path result = output;
            result += "." + std::to_string (getpid ()) + ".tmp";
            return result;
        }

        /** Gives an executable its name if it could be made. Returns an exit code. */
        int
        finish (int status, const fs::path& temporary, const fs::path& output)
        {
            if (temporary != output)
            {
                std::error_code error;
                if (status == 0)
                {
                    fs::rename (temporary, output);
                }
                else
                {
                    fs::remove (temporary, error);
                }
            }
            return status == 0 ? 0 : reportFailure ();
        }

        /** Whether a directory in another one is there without any link on the way. */
        bool
        isPlainDirectory (fs::path path, const fs::path& inside)
        {
            std::error_code error;
            bool isPlain = fs::is_directory (fs::symlink_status (path, error));
            for (const fs::path& part : inside)
            {
                path /= part;
                isPlain = isPlain && fs::is_directory (fs::symlink_status (path, error));
            }
            return isPlain;
        }

        /**
         * On macOS, what the compiler writes for debuggers is a directory next to the executable,
         * with the name of that in two places. If it cannot move, the program is all the same
         * complete.
         */
        void
        moveDebugInformation (int status, const fs::path& temporary, const fs::path& output)
        {
            std::error_code error;
            const fs::path from = temporary.string () + ".dSYM";
            const fs::path to = output.string () + ".dSYM";
            const fs::path place = "Contents/Resources/DWARF";
            if (temporary == output || !fs::is_directory (from, error))
            {
                return;
            }
            if (status == 0)
            {
                fs::rename (from / place / temporary.filename (), from / place / output.filename (),
                            error);
                if (!fs::exists (fs::symlink_status (to, error)))
                {
                    fs::rename (from, to, error);
                }
                else if (isPlainDirectory (to, place))
                {
                    // only this file is replaced, since the rest can be from somebody else
                    fs::rename (from / place / output.filename (), to / place / output.filename (),
                                error);
                }
            }
            fs::remove_all (from, error); // what is left has the name of this process in it
        }

        /** So that a path never looks like an option or a list of files. */
        fs::path
        getPlainPath (const fs::path& path)
        {
            return path.is_absolute () ? path : "." / path;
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
            }

            /**
             * Finds out what every object is made from besides its own C++. Only the compiler knows
             * all of that: its options can be in files, a script can add some, and headers can come
             * from many places. So it says what it would run, and what is left of the runtime after
             * the preprocessor, with all macros.
             *
             * @return  false if it does not say so. Then no object can be used again.
             */
            bool
            identify ()
            {
                // with '-c' as when it compiles, in case a script looks at that
                std::optional<std::string> steps =
                    getOutput (m_compiler + " '-###' -c -S -x c++ /dev/null -o /dev/null 2>&1");
                std::optional<std::string> runtime =
                    getOutput ("(echo '#include <levain_runtime.hpp>'; "
                               "echo '#include <levain_coverage.hpp>') | " +
                               m_compiler + " -c -E -dD -x c++ - 2>/dev/null");
                if (!steps || steps->empty () || !runtime || runtime->empty ())
                {
                    return false;
                }
                m_isClang = steps->find ("clang version") != std::string::npos;
                // where levain runs does not matter, since all paths are absolute
                static const std::regex PLACE (
                    "\"-f(debug|coverage)-compilation-dir(=|\" \")[^\"]*\"");
                // GCC hands over options from a file in a file with a random name, and writes them
                // too
                static const std::regex HANDED_OVER ("@[^\\s\"']*/cc[0-9A-Za-z]{6}");
                *steps =
                    std::regex_replace (std::regex_replace (*steps, PLACE, ""), HANDED_OVER, "@");
                std::string key;
                for (const std::string& text :
                     {m_directory.string (), m_compiler, *steps, getStamp (findProgram (*steps)),
                      withoutPlace (*runtime)})
                {
                    key += std::to_string (text.size ()) + ":" + text;
                }
                m_key = getHash (key);
                return true;
            }

            int
            build (const std::vector<CppFile>& files, const fs::path& output)
            {
                std::vector<std::string> names;
                std::vector<std::string> missing;
                for (const CppFile& file : files)
                {
                    // the name of a file has to be short
                    std::string name =
                        file.name.substr (0, 100) + "-" +
                        getHash (m_key + file.name + "\n" + file.code).substr (0, 32);
                    names.push_back (name);
                    if (!touch (name + ".o") || !touch (name + ".cpp"))
                    {
                        replace (m_directory / (name + ".cpp"), file.code);
                        missing.push_back (name);
                    }
                }
                if (!compileAll (missing))
                {
                    return reportFailure ();
                }
                fs::path temporary = getTemporaryOutput (output);
                bool areAllNew = missing.size () == names.size ();
                int status = link (names, temporary, areAllNew);
                if (status != 0 && !areAllNew)
                {
                    // an object can be damaged, or another build has removed it
                    for (std::size_t i = 0; i < files.size (); ++i)
                    {
                        replace (m_directory / (names[i] + ".cpp"), files[i].code);
                    }
                    status = compileAll (names) ? link (names, temporary, true) : 2;
                }
                status = finish (status, temporary, output);
                if (status == 0)
                {
                    removeOld ();
                }
                return status;
            }

        private:
            fs::path m_directory;
            fs::path m_include;
            std::string m_compiler;
            bool m_isClang = false;
            /** What each object is made from besides its own C++. */
            std::string m_key;

            /** The compiler itself, which is the first word of the first step that it would run. */
            static std::string
            findProgram (const std::string& steps)
            {
                std::istringstream lines (steps);
                for (std::string line; std::getline (lines, line);)
                {
                    if (line.size () > 2 && line[0] == ' ' && (line[1] == '/' || line[1] == '"'))
                    {
                        std::size_t start = line[1] == '"' ? 2 : 1;
                        return line.substr (start,
                                            line.find (line[1] == '"' ? '"' : ' ', start) - start);
                    }
                }
                return "";
            }

            /** GCC writes near the beginning where it runs, such as '# 1 "/home/bank//"'. */
            static std::string
            withoutPlace (const std::string& text)
            {
                std::size_t start = 0;
                for (int i = 0; i < 5 && start < text.size (); ++i)
                {
                    std::size_t end = std::min (text.find ('\n', start), text.size ());
                    if (end - start > 3 && text.compare (end - 3, 3, "//\"") == 0)
                    {
                        return text.substr (0, start) + text.substr (end);
                    }
                    start = end + 1;
                }
                return text;
            }

            /** Tells whether somebody has replaced a file. */
            static std::string
            getStamp (const fs::path& path)
            {
                std::error_code error;
                std::uintmax_t size = fs::file_size (path, error);
                if (error)
                {
                    return "";
                }
                return std::to_string (size) + ":" +
                       std::to_string (std::int64_t (
                           fs::last_write_time (path, error).time_since_epoch ().count ()));
            }

            /**
             * Says that a file is still used, so that no other build removes it.
             *
             * @return  whether it is there
             */
            bool
            touch (const std::string& name) const
            {
                std::error_code error;
                fs::last_write_time (m_directory / name, fs::file_time_type::clock::now (), error);
                return !error;
            }

            /** Returns the exit code of the compiler. */
            int
            link (const std::vector<std::string>& names, const fs::path& output, bool isLoud) const
            {
                std::string list;
                for (const std::string& name : names)
                {
                    list += quoteForList ((m_directory / (name + ".o")).string ()) + "\n";
                }
                fs::path listFile = getTemporary ("objects");
                writeFile (listFile, list);
                int status = runCommand (m_compiler + " " + quote ("@" + listFile.string ()) +
                                         " -o " + quote (output.string ()) + LINK_OPTIONS +
                                         (isLoud ? "" : " 2>/dev/null"));
                std::error_code error;
                fs::remove (listFile, error);
                return status;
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
             * @return  the header to include, or nothing if that did not work
             */
            std::optional<fs::path>
            prepareRuntime () const
            {
                std::vector<fs::path> headers;
                for (const fs::directory_entry& entry :
                     fs::recursive_directory_iterator (m_include))
                {
                    if (entry.is_regular_file ())
                    {
                        headers.push_back (entry.path ());
                    }
                }
                std::sort (headers.begin (), headers.end ());
                std::string key = m_key;
                for (const fs::path& header : headers)
                {
                    key += header.string () + ":" + getStamp (header) + ";";
                }
                std::string name = "runtime-" + getHash (key).substr (0, 32) + ".hpp";
                fs::path header = m_directory / name;
                fs::path compiled = getCompiled (header);
                bool isThere = fs::exists (header);
                if (!isThere)
                {
                    replace (header, "#include <levain_runtime.hpp>\n");
                }
                if (!touch (compiled.filename ().string ()) || !isThere)
                {
                    fs::path temporary = getTemporary (compiled.filename ().string ());
                    if (runCommand (m_compiler + " -x c++-header " + quote (header.string ()) +
                                    " -o " + quote (temporary.string ()) + " 2>/dev/null") != 0)
                    {
                        std::error_code error;
                        fs::remove (temporary, error);
                        return std::nullopt;
                    }
                    fs::rename (temporary, compiled);
                }
                return header;
            }

            fs::path
            getCompiled (const fs::path& header) const
            {
                return header.string () + (m_isClang ? ".pch" : ".gch");
            }

            std::string
            getStep (const std::string& name, const std::string& options) const
            {
                return m_compiler + options + " -c " +
                       quote ((m_directory / (name + ".cpp")).string ()) + " -o " +
                       quote (getTemporary (name + ".o").string ());
            }

            /** Returns whether all of them could be compiled. */
            bool
            compileAll (const std::vector<std::string>& names) const
            {
                if (names.empty ())
                {
                    return true;
                }
                std::optional<fs::path> runtime = prepareRuntime ();
                std::size_t limit = std::max (1u, std::thread::hardware_concurrency ());
                std::map<pid_t, std::string> running;
                bool isRight = true;
                std::size_t next = 0;
                try
                {
                    while (!running.empty () || (isRight && next < names.size ()))
                    {
                        if (isRight && next < names.size () && running.size () < limit)
                        {
                            running[start (getCommand (names[next], runtime))] = names[next];
                            ++next;
                        }
                        else
                        {
                            isRight = finishOne (running) && isRight;
                        }
                    }
                }
                catch (...)
                {
                    while (waitpid (-1, nullptr, 0) > 0 || errno == EINTR)
                    {
                    }
                    throw;
                }
                return isRight;
            }

            /** Compiles without the prepared runtime if that fails, which also tells what is wrong.
             */
            std::string
            getCommand (const std::string& name, const std::optional<fs::path>& runtime) const
            {
                if (!runtime)
                {
                    return getStep (name, "");
                }
                // it can be damaged, so the next build makes it again
                return getStep (name, " -include " + quote (runtime->string ())) +
                       " 2>/dev/null || { rm -f " + quote (getCompiled (*runtime).string ()) +
                       "; " + getStep (name, "") + "; }";
            }

            /** Waits for a compiler. Returns whether it could do its work. */
            bool
            finishOne (std::map<pid_t, std::string>& running) const
            {
                int status = 0;
                pid_t process = waitpid (-1, &status, 0);
                if (process < 0)
                {
                    if (errno == EINTR)
                    {
                        return true;
                    }
                    throw std::runtime_error ("cannot wait for the C++ compiler");
                }
                auto found = running.find (process);
                if (found == running.end ())
                {
                    return true;
                }
                std::string object = found->second + ".o";
                running.erase (found);
                if (WIFEXITED (status) && WEXITSTATUS (status) == 0)
                {
                    fs::rename (getTemporary (object), m_directory / object);
                    return true;
                }
                std::error_code error;
                fs::remove (getTemporary (object), error);
                return false;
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
             * Removes what nobody used for a day, but for the last versions of each file. If
             * somebody needs one of the others, it is only compiled again. What levain did not make
             * stays.
             */
            void
            removeOld () const
            {
                static const std::size_t KEPT = 8;
                static const std::regex OURS ("(.+)-[0-9a-f]{32}(\\.o|\\.cpp|\\.hpp|\\.hpp\\.pch|"
                                              "\\.hpp\\.gch)(\\.[0-9]+\\.tmp)?");
                static const std::regex LIST ("objects\\.[0-9]+\\.tmp");
                using File = std::pair<fs::file_time_type, fs::path>;
                std::error_code error; // another build can remove the same
                std::map<std::string, std::vector<File>> versions;
                std::vector<File> old;
                for (const fs::directory_entry& entry : fs::directory_iterator (m_directory, error))
                {
                    std::string name = entry.path ().filename ().string ();
                    std::smatch parts;
                    bool isList = std::regex_match (name, LIST);
                    if ((!isList && !std::regex_match (name, parts, OURS)) ||
                        !fs::is_regular_file (entry.symlink_status (error)))
                    {
                        continue;
                    }
                    // the time of a header must not change, so that of its compiled one counts
                    fs::path compiled = getCompiled (entry.path ());
                    bool isHeader = !isList && parts[2] == ".hpp" && fs::exists (compiled, error);
                    File file (fs::last_write_time (isHeader ? compiled : entry.path (), error),
                               entry.path ());
                    if (error)
                    {
                        continue; // another build has removed it
                    }
                    if (isList || parts[3].matched)
                    {
                        old.push_back (file);
                    }
                    else
                    {
                        versions[parts[1].str () + parts[2].str ()].push_back (file);
                    }
                }
                for (auto& [name, files] : versions)
                {
                    std::sort (files.rbegin (), files.rend ());
                    if (files.size () > KEPT)
                    {
                        old.insert (old.end (), files.begin () + KEPT, files.end ());
                    }
                }
                auto now = fs::file_time_type::clock::now ();
                for (const auto& [time, path] : old)
                {
                    if (now - time > std::chrono::hours (24))
                    {
                        fs::remove (path, error);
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

    fs::path
    getExecutable ()
    {
#if defined(__APPLE__)
        char buffer[4096];
        std::uint32_t size = sizeof (buffer);
        if (_NSGetExecutablePath (buffer, &size) != 0)
        {
            throw std::runtime_error ("the path of levain is too long");
        }
        return fs::canonical (buffer);
#else
        return fs::canonical ("/proc/self/exe");
#endif
    }

    std::string
    getSetting (const char* name, const char* fallback)
    {
        const char* value = std::getenv (name);
        return value != nullptr && *value != 0 ? value : fallback;
    }

    int
    readCommand (const std::string& command, std::string& output)
    {
        FILE* pipe = popen (command.c_str (), "r");
        if (pipe == nullptr)
        {
            throw std::runtime_error ("cannot start another program");
        }
        char buffer[4096];
        std::size_t count = 0;
        while ((count = std::fread (buffer, 1, sizeof (buffer), pipe)) > 0)
        {
            output.append (buffer, count);
        }
        return pclose (pipe);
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
        fs::path target = getPlainPath (output);
        fs::path source = target;
        source += ".cpp";
        fs::path temporarySource = getTemporaryOutput (source);
        writeFile (temporarySource, code);
        if (temporarySource != source)
        {
            fs::rename (temporarySource, source);
        }
        // a debugger finds what belongs to the executable by the name that it had first
        fs::path temporary = isRelease ? getTemporaryOutput (target) : target;
        int status = runCommand (
            getCompiler (isRelease) + (isRelease ? getOptionsForNames () : "") + " " +
            quote (source.string ()) + " -o " + quote (temporary.string ()) + LINK_OPTIONS);
        status = finish (status, temporary, target);
        moveDebugInformation (status, temporary, target);
        return status;
    }

    std::optional<int>
    compile (const std::vector<CppFile>& files, const fs::path& directory, const fs::path& output)
    {
        Builder builder (directory);
        if (!builder.identify ())
        {
            return std::nullopt;
        }
        return builder.build (files, getPlainPath (output));
    }
}
