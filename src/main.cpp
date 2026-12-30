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
#include "module.hpp"
#include "parser.hpp"
#include "program.hpp"

#include <algorithm>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <sys/wait.h>
#include <unistd.h>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

namespace
{
    const char* const USAGE =
        "usage: levain <command> [<file.lev>] [options]\n"
        "\n"
        "Without a file, it is about the module that the current directory is in.\n"
        "\n"
        "commands:\n"
        "  check       look for mistakes, and list what is not proved\n"
        "  run         build and run the program\n"
        "  test        build and run its tests\n"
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
        if (words.empty () || words.size () > 2 || (options.isStrict && !options.hasProofs))
        {
            return false;
        }
        options.command = words[0];
        options.path = words.size () == 2 ? words[1] : "";
        if (options.path.empty () && (words.size () == 2 || options.command == "parse"))
        {
            return false; // only one file has a syntax tree
        }
        for (const char* command : {"parse", "facts", "check", "emit", "build", "run", "test"})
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
        if (WIFSIGNALED (status))
        {
            return 128 + WTERMSIG (status); // as a shell says it
        }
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
    report (const std::vector<levain::Diagnostic>& diagnostics)
    {
        for (const levain::Diagnostic& diagnostic : diagnostics)
        {
            std::cerr << diagnostic.path << ":" << diagnostic.line << ":" << diagnostic.column
                      << ": error: " << diagnostic.message << '\n';
        }
        return diagnostics.empty () ? 0 : 1;
    }

    /** Runs the prover, and tells what it could not prove. */
    int
    prove (levain::Program& program, const Options& options, const std::string& name)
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
        if (report (program.diagnostics) != 0)
        {
            return 1;
        }
        std::size_t unproved = program.unproved.size ();
        if (options.command == "check" || options.isStrict)
        {
            for (const levain::Diagnostic& check : program.unproved)
            {
                std::cerr << check.path << ":" << check.line << ":" << check.column << ": "
                          << (options.isStrict ? "error: " : "note: ") << check.message << '\n';
            }
        }
        if (options.isStrict && unproved != 0)
        {
            return 1;
        }
        if (options.command == "check" || (unproved != 0 && options.command != "facts"))
        {
            std::cerr << name << ": proved " << program.provedCount << " of "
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
    warnAboutPromises (const levain::Program& program)
    {
        for (const levain::Symbol* function : program.functions)
        {
            const levain::Node* contracts = function->node->firstChild->next->next->next;
            for (const levain::Node* node = contracts->firstChild; node != nullptr;
                 node = node->next)
            {
                if (node->kind == levain::NodeKind::Never && node->lexeme.text == "faults")
                {
                    std::cerr << node->tree->getPath () << ":" << node->lexeme.line << ":"
                              << node->lexeme.column
                              << ": note: 'never faults' is not checked without proofs\n";
                }
            }
        }
    }

    /** What a command is about: one file, or all those of a module. */
    struct Sources
    {
        std::string name;   // for messages
        std::string output; // what the executable is called
        std::string module; // or nothing for one file
        levain::Program::Dependencies dependencies;
        std::set<std::string> testDependencies;
        std::vector<levain::SourceFile> files;
        std::vector<levain::Diagnostic> diagnostics;
    };

    Sources
    findSources (const Options& options)
    {
        namespace fs = std::filesystem;
        Sources result;
        bool isModule = options.path.empty ();
        if (!isModule)
        {
            result.name = options.path;
            result.output = fs::path (options.path).stem ().string ();
            result.files.push_back (levain::SourceFile{options.path, ""});
            if (options.command == "parse" || !fs::exists (options.path))
            {
                return result;
            }
        }
        std::optional<fs::path> file =
            levain::findModuleFile (isModule ? "." : fs::canonical (options.path).parent_path ());
        if (!file)
        {
            if (isModule)
            {
                throw std::runtime_error ("there is no module.toml in this directory or above it; "
                                          "write the name of a file for a program that is only "
                                          "one");
            }
            return result;
        }
        if (!isModule)
        {
            levain::Module module = levain::readModule (*file, result.diagnostics);
            // what is wrong with the module does not matter for a file that only stands near it
            result.diagnostics.clear ();
            if (levain::belongsTo (options.path, module))
            {
                result.diagnostics.push_back (
                    levain::Diagnostic{options.path, 1, 1,
                                       "this file is a part of the module '" + module.name +
                                           "'; leave out its name, and the whole module is meant"});
            }
            return result;
        }
        // a mistake in a test does not keep the program from running
        bool hasTests = options.command == "check" || options.command == "test";
        std::vector<levain::Module> modules =
            levain::readModules (*file, hasTests, result.diagnostics);
        if (!result.diagnostics.empty ())
        {
            return result;
        }
        for (const levain::Module& module : modules)
        {
            std::set<std::string>& dependencies = result.dependencies[module.name];
            for (const levain::Dependency& dependency : module.dependencies)
            {
                dependencies.insert (dependency.name);
            }
            bool isOwn = &module == &modules.back ();
            std::size_t mistakes = result.diagnostics.size ();
            std::vector<levain::SourceFile> files =
                levain::findSources (module, isOwn && hasTests, result.diagnostics);
            bool hasSource =
                std::any_of (files.begin (), files.end (),
                             [] (const levain::SourceFile& source) { return !source.isTest; });
            if (!hasSource && result.diagnostics.size () == mistakes)
            {
                result.diagnostics.push_back (
                    levain::Diagnostic{(module.directory / file->filename ()).string (), 1, 1,
                                       "this module has no source files"});
            }
            result.files.insert (result.files.end (), files.begin (), files.end ());
        }
        std::sort (result.files.begin (), result.files.end (),
                   [] (const levain::SourceFile& a, const levain::SourceFile& b)
                   { return a.name < b.name; });
        for (const levain::Dependency& dependency : modules.back ().testDependencies)
        {
            result.testDependencies.insert (dependency.name);
        }
        result.module = modules.back ().name;
        result.name = result.module;
        result.output = result.module;
        return result;
    }

    /** What is wrong with how a test ended, or nothing. The runtime chooses the numbers. */
    std::string
    findFailure (const levain::Symbol* test, int status)
    {
        if (status == 0)
        {
            return test->expectsFault ? "it ended without a fault" : "";
        }
        if (status == 1)
        {
            return test->expectsFault ? "" : "it ended with a fault";
        }
        return status == 3 ? "it ended with an error" : "it crashed";
    }

    /**
     * Runs each test in a process of its own, so that none can disturb the others.
     *
     * @return  0 if none failed
     */
    int
    runTests (const levain::Program& program, const std::string& code, const std::string& name,
              const Options& options)
    {
        std::vector<const levain::Symbol*> tests;
        for (const levain::Symbol* function : program.functions)
        {
            if (function->isTest)
            {
                tests.push_back (function);
            }
        }
        if (tests.empty ())
        {
            std::cerr << name << ": error: there is no function with '@test'\n";
            return 1;
        }
        TemporaryDirectory directory;
        std::filesystem::path executable = directory.path / "tests";
        int status = compile (code, executable, options.isRelease);
        if (status != 0)
        {
            return status;
        }
        std::filesystem::path output = directory.path / "output";
        std::size_t failed = 0;
        for (std::size_t i = 0; i < tests.size (); ++i)
        {
            const levain::Symbol* test = tests[i];
            status = runCommand ("exec " + quote (executable.string ()) + " " + std::to_string (i) +
                                 " >" + quote (output.string ()) + " 2>&1");
            bool isStopped = status == 128 + SIGINT || status == 128 + SIGQUIT;
            std::string failure = findFailure (test, status);
            // nobody needs to read what the others write, or about a fault that has to be there
            if (!failure.empty ())
            {
                ++failed;
                std::cout << std::ifstream (output).rdbuf ();
                std::cout.clear (); // nothing to write counts as a mistake
            }
            if (isStopped)
            {
                std::cout << "stopped in " << test->name << std::endl;
                return status;
            }
            bool isProved = options.hasProofs && !test->expectsFault && test->errors.empty () &&
                            test->facts.fault.empty () && !test->facts.mayNotEnd;
            std::cout << (failure.empty () ? isProved ? "proved " : "passed " : "FAILED ")
                      << test->name << (failure.empty () ? "" : ": " + failure) << std::endl;
        }
        std::cout << name << ": " << tests.size () - failed << " of " << tests.size ()
                  << " tests passed" << std::endl;
        return failed == 0 ? 0 : 1;
    }

    int
    process (const Options& options)
    {
        const std::string& command = options.command;
        Sources sources = findSources (options);
        std::deque<levain::SyntaxTree> trees;
        std::vector<levain::SyntaxTree*> pointers;
        for (const levain::SourceFile& source : sources.files)
        {
            std::string path = source.path.string ();
            std::ifstream file (path, std::ios::binary);
            if (!file)
            {
                std::cerr << path << ": cannot open the file\n";
                return 2;
            }
            std::ostringstream text;
            text << file.rdbuf ();
            pointers.push_back (&trees.emplace_back (text.str (), path, source.name));
            trees.back ().setTest (source.isTest);
            try
            {
                levain::parse (trees.back ());
            }
            catch (const levain::SyntaxError& error)
            {
                sources.diagnostics.push_back (
                    levain::Diagnostic{path, error.getLine (), error.getColumn (), error.what ()});
            }
        }
        if (report (sources.diagnostics) != 0)
        {
            return 1;
        }
        if (command == "parse")
        {
            levain::print (std::cout, trees.front ().getRoot ());
            return 0;
        }

        levain::Program program (pointers, sources.module, sources.dependencies,
                                 sources.testDependencies);
        levain::checkTypes (program);
        if (program.diagnostics.empty ())
        {
            levain::checkEffects (program);
        }
        if (program.diagnostics.empty ())
        {
            levain::checkPublic (program);
        }
        if (report (program.diagnostics) != 0)
        {
            return 1;
        }
        levain::findFacts (program);
        levain::checkReferences (program);
        if (report (program.diagnostics) != 0)
        {
            return 1;
        }
        if (options.hasProofs)
        {
            int status = prove (program, options, sources.name);
            if (status != 0)
            {
                return status;
            }
        }
        else
        {
            warnAboutPromises (program);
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

        levain::findBorrows (program);
        std::string code = levain::emit (program, !options.isRelease, command == "test");
        if (command == "emit")
        {
            std::cout << code;
            return 0;
        }
        if (command == "test")
        {
            return runTests (program, code, sources.name, options);
        }
        bool hasMain = false;
        for (const levain::Symbol* function : program.functions)
        {
            hasMain = hasMain || function->isMain;
        }
        if (!hasMain)
        {
            std::cerr << sources.name
                      << ": error: there is no 'static void main ()' to start with\n";
            return 1;
        }
        if (command == "build")
        {
            std::string output = options.output;
            if (output.empty ())
            {
                output = sources.output;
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
