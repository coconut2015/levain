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
#include "trace.hpp"

#include "builder.hpp"
#include "program.hpp"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <regex>
#include <sstream>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;

namespace levain
{
    namespace
    {
        /** A line of a trace as the runtime writes it. */
        struct Position
        {
            std::string line;
            std::string program;
            std::string build;
            std::string offset; // in hexadecimal digits
        };

        /** A function that is called there. There can be several, since C++ puts them together. */
        struct Call
        {
            std::string id;
            std::string file;
            std::string line;
        };

        std::optional<Position>
        readPosition (const std::string& line)
        {
            static const std::string START = "    at ";
            std::size_t offset = line.rfind (" +0x");
            if (line.compare (0, START.size (), START) != 0 || offset == std::string::npos ||
                offset <= START.size ())
            {
                return std::nullopt;
            }
            std::size_t build = line.rfind (' ', offset - 1);
            Position result{line, "", line.substr (build + 1, offset - build - 1),
                            line.substr (offset + 4)};
            if (build <= START.size () || result.offset.empty () || result.offset.size () > 15 ||
                result.offset.find_first_not_of ("0123456789abcdef") != std::string::npos)
            {
                return std::nullopt;
            }
            result.program = line.substr (START.size (), build - START.size ());
            return result;
        }

        /** Whether a file is the build that wrote the trace. Another one has other positions. */
        bool
        isBuild (const fs::path& program, const std::string& build)
        {
            std::string bytes;
            for (std::size_t i = 0; i + 1 < build.size (); i += 2)
            {
                if (build.find_first_not_of ("0123456789abcdef") != std::string::npos)
                {
                    return false;
                }
                bytes += static_cast<char> (std::stoi (build.substr (i, 2), nullptr, 16));
            }
            std::error_code error;
            if (bytes.size () < 8 || !fs::is_regular_file (program, error))
            {
                return false;
            }
            std::ostringstream content;
            content << std::ifstream (program, std::ios::binary).rdbuf ();
            return content.str ().find (bytes) != std::string::npos;
        }

        /** The path of a file as somebody in this directory would write it. */
        std::string
        getShortPath (const std::string& file)
        {
            std::error_code error;
            fs::path here = fs::current_path (error);
            fs::path path = fs::path (file).lexically_normal ();
            if (error || path.is_relative ())
            {
                return path.string ();
            }
            fs::path result = path.lexically_relative (here);
            return result.empty () || *result.begin () == ".." ? path.string () : result.string ();
        }

        /**
         * The function of Levain that a function in C++ is, or nothing. The lambdas inside of one
         * have its name too, as in "fn_Main_main()::$_0::operator()() const", but nobody wrote them.
         */
        std::string
        getId (const std::string& function)
        {
            std::smatch parts;
            static const std::regex FUNCTION ("fn_([A-Za-z0-9_]+)(\\(.*)?");
            bool isInside = function.find (")::") != std::string::npos ||
                            function.find (") const::") != std::string::npos;
            return !isInside && std::regex_match (function, parts, FUNCTION) ? parts[1].str () : "";
        }

        /**
         * Asks the tool of the system for the calls at some positions, the innermost ones first.
         * It reads what the C++ compiler has written for debuggers.
         */
        std::vector<std::vector<Call>>
        findCalls (const fs::path& program, const std::vector<const Position*>& positions)
        {
            std::vector<std::vector<Call>> calls (positions.size ());
            std::string path = quote (fs::absolute (program).string ());
            std::string output;
#if defined(__APPLE__)
            std::string command = "atos -i -fullPath -o " + path + " -l 0x100000000";
            for (const Position* position : positions)
            {
                std::ostringstream address;
                address << std::hex << 0x100000000ull + std::stoull (position->offset, nullptr, 16);
                command += " 0x" + address.str ();
            }
            readCommand (command + " 2>/dev/null", output);
            // a block for each position, with an empty line after it
            std::istringstream lines (output);
            std::size_t index = 0;
            for (std::string line; index < calls.size () && std::getline (lines, line);)
            {
                if (line.empty ())
                {
                    ++index;
                    continue;
                }
                static const std::regex CALL ("(.*) \\(in .*\\) \\((.*):([0-9]+)\\)");
                std::smatch parts;
                if (std::regex_match (line, parts, CALL))
                {
                    calls[index].push_back (Call{getId (parts[1]), parts[2], parts[3]});
                }
            }
#else
            std::string arguments = " -a -C -f -i -e " + path;
            for (const Position* position : positions)
            {
                arguments += " 0x" + position->offset;
            }
            readCommand ("if command -v addr2line >/dev/null 2>&1; then addr2line" + arguments +
                             "; else llvm-addr2line" + arguments + "; fi 2>/dev/null",
                         output);
            // the address, and then two lines for each call
            std::istringstream lines (output);
            std::size_t next = 0;
            for (std::string line; std::getline (lines, line);)
            {
                if (line.compare (0, 2, "0x") == 0)
                {
                    ++next;
                    continue;
                }
                std::string place;
                if (next == 0 || next > calls.size () || !std::getline (lines, place))
                {
                    break;
                }
                static const std::regex PLACE ("(.*):([0-9]+)(?: \\(discriminator [0-9]+\\))?");
                std::smatch parts;
                if (std::regex_match (place, parts, PLACE))
                {
                    calls[next - 1].push_back (Call{getId (line), parts[1], parts[2]});
                }
            }
#endif
            return calls;
        }

        /** Writes lines that follow each other in a trace. */
        void
        write (std::ostream& out, const std::vector<Position>& trace, const fs::path& moved)
        {
            const fs::path program = moved.empty () ? fs::path (trace[0].program) : moved;
            std::vector<std::vector<Call>> calls;
            if (isBuild (program, trace[0].build))
            {
                std::vector<const Position*> positions;
                for (const Position& position : trace)
                {
                    positions.push_back (&position);
                }
                calls = findCalls (program, positions);
            }
            bool isKnown = false;
            for (const std::vector<Call>& some : calls)
            {
                // without the information for debuggers, there can be calls that have no names
                isKnown = isKnown || std::any_of (some.begin (), some.end (),
                                                  [] (const Call& call) { return !call.id.empty (); });
            }
            if (!isKnown)
            {
                for (const Position& position : trace)
                {
                    out << position.line << '\n'; // somebody else can have what is missing here
                }
                return;
            }
            constexpr int LIMIT = 32;
            int count = 0;
            std::string inner; // the function of the line before
            for (const std::vector<Call>& some : calls)
            {
                for (const Call& call : some)
                {
                    static const std::string KNOWN = "_known";
                    std::size_t length = call.id.size ();
                    bool isKnownEntry = length > KNOWN.size () &&
                                        call.id.compare (length - KNOWN.size (), KNOWN.size (),
                                                         KNOWN) == 0;
                    // the entry of a function that checks what is required, and calls the rest
                    bool isEntry = !isKnownEntry && inner == call.id + KNOWN;
                    inner = call.id;
                    if (call.id.empty () || isEntry || count == LIMIT)
                    {
                        continue;
                    }
                    ++count;
                    std::string id =
                        isKnownEntry ? call.id.substr (0, length - KNOWN.size ()) : call.id;
                    out << "    at " << getNameOfId (id) << " (" << getShortPath (call.file) << ':'
                        << call.line << ")\n";
                }
            }
        }

        /** Puts lines together that belong to the same trace. */
        class TraceWriter
        {
        public:
            TraceWriter (std::ostream& out, fs::path program)
                : m_out (out)
                , m_program (std::move (program))
            {
            }

            void
            add (const std::string& text)
            {
                m_rest += text;
                std::size_t start = 0;
                for (std::size_t end; (end = m_rest.find ('\n', start)) != std::string::npos;
                     start = end + 1)
                {
                    addLine (m_rest.substr (start, end - start));
                }
                m_rest.erase (0, start);
                m_out.flush ();
            }

            void
            finish ()
            {
                writeTrace ();
                m_out << m_rest;
                m_rest.clear ();
                m_out.flush ();
            }

        private:
            std::ostream& m_out;
            fs::path m_program;
            std::string m_rest; // of a line that is not complete
            std::vector<Position> m_trace;

            void
            addLine (const std::string& line)
            {
                std::optional<Position> position = readPosition (line);
                if (!m_trace.empty () &&
                    (!position || position->program != m_trace[0].program ||
                     position->build != m_trace[0].build))
                {
                    writeTrace ();
                }
                if (position)
                {
                    m_trace.push_back (*position);
                }
                else
                {
                    m_out << line << '\n';
                }
            }

            void
            writeTrace ()
            {
                if (!m_trace.empty ())
                {
                    write (m_out, m_trace, m_program);
                    m_trace.clear ();
                }
            }
        };
    }

    void
    nameTraces (std::istream& in, std::ostream& out, const fs::path& program)
    {
        TraceWriter writer (out, program);
        for (std::string line; std::getline (in, line);)
        {
            writer.add (in.eof () ? line : line + "\n");
        }
        writer.finish ();
    }

    std::string
    nameTraces (const std::string& text)
    {
        std::ostringstream out;
        TraceWriter writer (out, "");
        writer.add (text);
        writer.finish ();
        return out.str ();
    }

    namespace
    {
        /** Gives names to the traces in the error output of a program, until it ends. */
        void
        writeTraces (int input)
        {
            TraceWriter writer (std::cerr, "");
            char buffer[4096];
            for (;;)
            {
                ssize_t count = read (input, buffer, sizeof (buffer));
                if (count > 0)
                {
                    writer.add (std::string (buffer, std::size_t (count)));
                }
                else if (count == 0 || errno != EINTR)
                {
                    break;
                }
            }
            close (input);
            writer.finish ();
        }

        /** Why the other process could not start its program, as an 'errno', or 0 if it did. */
        int
        readFailure (int input)
        {
            int reason = 0;
            ssize_t count = 0;
            do
            {
                count = read (input, &reason, sizeof (reason));
            } while (count < 0 && errno == EINTR);
            close (input);
            return count == ssize_t (sizeof (reason)) ? reason : 0;
        }
    }

    int
    runTraced (const fs::path& program, const std::vector<std::string>& arguments)
    {
        const bool hasTraces = !getSetting ("LEVAIN_TRACE", "").empty ();
        int ends[2] = {-1, -1};
        int failure[2]; // closed when the program starts, and otherwise tells why it does not
        if ((hasTraces && pipe (ends) != 0) || pipe (failure) != 0)
        {
            throw std::runtime_error ("cannot start another program");
        }
        fcntl (failure[0], F_SETFD, FD_CLOEXEC);
        fcntl (failure[1], F_SETFD, FD_CLOEXEC);
        std::cout.flush ();
        pid_t process = fork ();
        if (process < 0)
        {
            throw std::runtime_error ("cannot start another program");
        }
        if (process == 0)
        {
            if (hasTraces)
            {
                dup2 (ends[1], 2);
                close (ends[0]);
                close (ends[1]);
            }
            std::vector<char*> words{const_cast<char*> (program.c_str ())};
            for (const std::string& argument : arguments)
            {
                words.push_back (const_cast<char*> (argument.c_str ()));
            }
            words.push_back (nullptr);
            execv (program.c_str (), words.data ());
            const int reason = errno;
            const ssize_t written = ::write (failure[1], &reason, sizeof (reason));
            _exit (written < 0 ? 126 : 127);
        }
        // the program decides what an interrupt does
        auto* interrupt = std::signal (SIGINT, SIG_IGN);
        auto* quit = std::signal (SIGQUIT, SIG_IGN);
        close (failure[1]);
        const int reason = readFailure (failure[0]);
        if (hasTraces)
        {
            close (ends[1]);
            writeTraces (ends[0]);
        }
        int status = 0;
        while (waitpid (process, &status, 0) < 0 && errno == EINTR)
        {
        }
        std::signal (SIGINT, interrupt);
        std::signal (SIGQUIT, quit);
        if (reason != 0)
        {
            throw std::runtime_error ("cannot start the program: " +
                                      std::string (std::strerror (reason)));
        }
        return WIFSIGNALED (status) ? 128 + WTERMSIG (status) : WEXITSTATUS (status);
    }
}
