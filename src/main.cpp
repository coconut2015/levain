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
#include "facts.hpp"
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
    const char* const USAGE =
        "usage: levain <command> <file.lev> [options]\n"
        "\n"
        "commands:\n"
        "  check       look for mistakes, and list what is not proved\n"
        "  run         build and run the program\n"
        "  build       make an executable\n"
        "  emit        print the program as C++\n"
        "  facts       print what callers know about each function\n"
        "  parse       print the syntax tree\n"
        "\n"
        "proofs:\n"
        "  --proof     prove what can be proved, and check the rest at run time (default)\n"
        "  --no-proof  prove nothing and check everything at run time, for quick tries\n"
        "  --strict    make it an error if something is not proved\n"
        "\n"
        "builds, with the same checks in both:\n"
        "  --debug     compile fast, for a debugger (default)\n"
        "  --release   make the program fast\n"
        "\n"
        "  -o <file>   where build puts the executable\n";

    struct Options
    {
        std::string command;
        std::string path;
        std::string output;
        bool hasProofs = true;
        bool isStrict = false;
        bool isRelease = false;
    };

    /** Reads the command line. Returns whether it makes sense. */
    bool
    readOptions (int argc, char* argv[], Options& options)
    {
        std::vector<std::string> words;
        for (int i = 1; i < argc; ++i)
        {
            std::string word = argv[i];
            if (word == "-o" && i + 1 < argc)
            {
                ++i;
                options.output = argv[i];
            }
            else if (word == "--proof" || word == "--no-proof")
            {
                options.hasProofs = word == "--proof";
            }
            else if (word == "--strict")
            {
                options.isStrict = true;
            }
            else if (word == "--debug" || word == "--release")
            {
                options.isRelease = word == "--release";
            }
            else if (word[0] == '-')
            {
                return false;
            }
            else
            {
                words.push_back (word);
            }
        }
        if (words.size () != 2 || (options.isStrict && !options.hasProofs))
        {
            return false;
        }
        options.command = words[0];
        options.path = words[1];
        for (const char* command : {"parse", "facts", "check", "emit", "build", "run"})
        {
            if (options.command == command)
            {
                return options.output.empty () || options.command == "build";
            }
        }
        return false;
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
    compile (const std::string& code, const std::filesystem::path& output, bool isRelease)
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
        command += isRelease ? " -O2" : " -O0 -g";
        command += " -std=c++17 -fno-strict-aliasing -w";
        // a * b + c is rounded twice everywhere, and a loop that never ends really does not end
        command += " -ffp-contract=off -fno-finite-loops";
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

    /** Runs the prover, and tells what it could not prove. */
    int
    prove (levain::Program& program, const Options& options)
    {
        std::string solver = getSetting ("LEVAIN_Z3", "z3");
        if (runCommand (solver + " --version >/dev/null 2>&1") != 0)
        {
            std::cerr << "levain: proofs need the solver Z3, and '" << solver
                      << "' does not start. Install it, or use --no-proof.\n";
            return 2;
        }
        try
        {
            levain::prove (program, solver);
        }
        catch (const std::exception& error)
        {
            std::cerr << "levain: " << error.what ()
                      << "\nThis is a bug in levain. Use --no-proof to go on without proofs.\n";
            return 2;
        }
        if (report (options.path, program.diagnostics) != 0)
        {
            return 1;
        }
        std::size_t unproved = program.unproved.size ();
        if (options.command == "check" || options.isStrict)
        {
            for (const levain::Diagnostic& check : program.unproved)
            {
                std::cerr << options.path << ":" << check.line << ":" << check.column << ": "
                          << (options.isStrict ? "error: " : "note: ") << check.message << '\n';
            }
        }
        if (options.isStrict && unproved != 0)
        {
            return 1;
        }
        if (options.command == "check" || (unproved != 0 && options.command != "facts"))
        {
            std::cerr << options.path << ": proved " << program.provedCount << " of "
                      << program.provedCount + unproved << " checks";
            if (unproved != 0)
            {
                std::cerr << "; the program makes the other " << unproved << " when it runs";
            }
            std::cerr << '\n';
        }
        return 0;
    }

    void
    warnAboutPromises (const levain::Program& program, const std::string& path)
    {
        for (const levain::Symbol* function : program.functions)
        {
            const levain::Node* contracts = function->node->firstChild->next->next->next;
            for (const levain::Node* node = contracts->firstChild; node != nullptr;
                 node = node->next)
            {
                if (node->kind == levain::NodeKind::Never && node->lexeme.text == "faults")
                {
                    std::cerr << path << ":" << node->lexeme.line << ":" << node->lexeme.column
                              << ": note: 'never faults' is not checked without proofs\n";
                }
            }
        }
    }

    int
    process (const Options& options)
    {
        const std::string& command = options.command;
        const std::string& path = options.path;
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
        levain::findFacts (program);
        levain::checkReferences (program);
        if (report (path, program.diagnostics) != 0)
        {
            return 1;
        }
        levain::findReleases (program);
        if (options.hasProofs)
        {
            int status = prove (program, options);
            if (status != 0)
            {
                return status;
            }
        }
        else
        {
            warnAboutPromises (program, path);
        }
        if (command == "facts")
        {
            levain::printFacts (std::cout, program, options.hasProofs);
            return 0;
        }
        if (command == "check")
        {
            return 0;
        }

        std::string code = levain::emit (program, path, !options.isRelease);
        if (command == "emit")
        {
            std::cout << code;
            return 0;
        }
        bool hasMain = false;
        for (const levain::Symbol* function : program.functions)
        {
            hasMain = hasMain || function->isMain;
        }
        if (!hasMain)
        {
            std::cerr << path << ": error: there is no 'static void main ()' to start with\n";
            return 1;
        }
        if (command == "build")
        {
            std::string output = options.output;
            if (output.empty ())
            {
                output = std::filesystem::path (path).stem ().string ();
            }
            return compile (code, output, options.isRelease);
        }
        TemporaryDirectory directory;
        std::filesystem::path executable = directory.path / "program";
        int status = compile (code, executable, options.isRelease);
        return status != 0 ? status : runCommand (quote (executable.string ()));
    }
}

int
main (int argc, char* argv[])
{
    if (argc == 2 && std::string (argv[1]) == "--version")
    {
        std::cout << "levain " << LEVAIN_VERSION << '\n';
        return 0;
    }
    Options options;
    if (!readOptions (argc, argv, options))
    {
        std::cerr << USAGE;
        return 2;
    }
    try
    {
        return process (options);
    }
    catch (const std::exception& error)
    {
        std::cerr << "levain: " << error.what () << '\n';
        return 2;
    }
}
