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
#include "parser.hpp"
#include "program.hpp"

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

#include <sys/wait.h>
#include <unistd.h>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

namespace
{
    const char* const USAGE = "usage: levain <command> <file.lev>\n"
                              "\n"
                              "  parse <file.lev>              print the syntax tree\n"
                              "  check <file.lev>              look for mistakes\n"
                              "  emit <file.lev>               print the program as C++\n"
                              "  build <file.lev> [-o <file>]  make an executable\n"
                              "  run <file.lev>                build and run it\n";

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
        return WIFEXITED (status) ? WEXITSTATUS (status) : 2;
    }

    /** The runtime, with CookMem, which comes with levain. */
    std::filesystem::path
    getIncludeDirectory ()
    {
        std::filesystem::path executable;
#if defined(__APPLE__)
        char buffer[4096];
        std::uint32_t size = sizeof (buffer);
        if (_NSGetExecutablePath (buffer, &size) == 0)
        {
            executable = std::filesystem::canonical (buffer);
        }
#else
        executable = std::filesystem::canonical ("/proc/self/exe");
#endif
        for (const char* place : {"include/levain", "../include/levain"})
        {
            std::filesystem::path directory = executable.parent_path () / place;
            if (std::filesystem::exists (directory / "levain_runtime.hpp"))
            {
                return directory;
            }
        }
        throw std::runtime_error ("the directory include/levain is missing next to levain");
    }

    /** Compiles the C++ of a program. */
    int
    compile (const std::string& code, const std::filesystem::path& output)
    {
        std::filesystem::path source = output;
        source += ".cpp";
        {
            std::ofstream file (source, std::ios::binary);
            file << code;
            if (!file.flush ())
            {
                std::cerr << source.string () << ": cannot write the file\n";
                return 2;
            }
        }
        std::string command = getSetting ("CXX", LEVAIN_CXX);
        command += " -std=c++17 -O2 -fno-strict-aliasing -w";
        command += " -I" + quote (getIncludeDirectory ().string ());
        command += " " + quote (source.string ()) + " -o " + quote (output.string ());
        int status = runCommand (command);
        if (status != 0)
        {
            std::cerr << "levain: the C++ compiler failed; this is a bug in levain\n";
            return 2;
        }
        return 0;
    }

    /** A directory that is removed with what is in it. */
    class TemporaryDirectory
    {
    public:
        TemporaryDirectory ()
        {
            std::string name = (std::filesystem::temp_directory_path () / "levain-XXXXXX").string ();
            if (mkdtemp (name.data ()) == nullptr)
            {
                throw std::runtime_error ("cannot make a temporary directory");
            }
            path = name;
        }

        TemporaryDirectory (const TemporaryDirectory&) = delete;
        TemporaryDirectory& operator= (const TemporaryDirectory&) = delete;

        ~TemporaryDirectory ()
        {
            std::error_code error;
            std::filesystem::remove_all (path, error);
        }

        std::filesystem::path path;
    };

    int
    report (const std::string& path, const std::vector<levain::Diagnostic>& diagnostics)
    {
        for (const levain::Diagnostic& diagnostic : diagnostics)
        {
            std::cerr << path << ":" << diagnostic.line << ":" << diagnostic.column
                      << ": error: " << diagnostic.message << '\n';
        }
        return diagnostics.empty () ? 0 : 1;
    }

    int
    process (const std::string& command, const std::string& path, std::string output)
    {
        std::ifstream file (path, std::ios::binary);
        if (!file)
        {
            std::cerr << path << ": cannot open the file\n";
            return 2;
        }
        std::ostringstream text;
        text << file.rdbuf ();

        levain::SyntaxTree tree (text.str ());
        try
        {
            levain::parse (tree);
        }
        catch (const levain::SyntaxError& error)
        {
            return report (path, {{error.getLine (), error.getColumn (), error.what ()}});
        }
        if (command == "parse")
        {
            levain::print (std::cout, tree.getRoot ());
            return 0;
        }

        levain::Program program (tree);
        levain::checkTypes (program);
        if (program.diagnostics.empty ())
        {
            levain::checkEffects (program);
        }
        if (report (path, program.diagnostics) != 0)
        {
            return 1;
        }
        if (command == "check")
        {
            return 0;
        }

        std::string code = levain::emit (program, path);
        if (command == "emit")
        {
            std::cout << code;
            return 0;
        }
        bool hasMain = false;
        for (const levain::Symbol* function : program.functions)
        {
            hasMain = hasMain || function->name == "main";
        }
        if (!hasMain)
        {
            std::cerr << path << ": error: there is no function 'main' to start with\n";
            return 1;
        }
        if (command == "build")
        {
            if (output.empty ())
            {
                output = std::filesystem::path (path).stem ().string ();
            }
            return compile (code, output);
        }
        TemporaryDirectory directory;
        std::filesystem::path executable = directory.path / "program";
        int status = compile (code, executable);
        return status != 0 ? status : runCommand (quote (executable.string ()));
    }
}

int
main (int argc, char* argv[])
{
    std::string command = argc >= 3 ? argv[1] : "";
    std::string output;
    bool isValid = argc == 3 && (command == "parse" || command == "check" || command == "emit" ||
                                 command == "build" || command == "run");
    if (argc == 5 && command == "build" && std::string (argv[3]) == "-o")
    {
        isValid = true;
        output = argv[4];
    }
    if (!isValid)
    {
        std::cerr << USAGE;
        return 2;
    }
    try
    {
        return process (command, argv[2], output);
    }
    catch (const std::exception& error)
    {
        std::cerr << "levain: " << error.what () << '\n';
        return 2;
    }
}
