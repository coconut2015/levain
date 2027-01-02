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
#include "coverage.hpp"
#include "database.hpp"
#include "facts.hpp"
#include "guide_pages.hpp"
#include "hash.hpp"
#include "messages.hpp"
#include "module.hpp"
#include "parser.hpp"
#include "program.hpp"
#include "system.hpp"
#include "test_runner.hpp"
#include "trace.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <sys/wait.h>
#include <unistd.h>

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
        "  guide       explain the language, a topic such as tasks, or the name of a message\n"
        "  query       answer a question about the module\n"
        "  add         add another module to what this one uses\n"
        "  update      use another version of a module from Git\n"
        "  trace       put names and lines into the traces of a program, from its error output\n"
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
        "  -o <file>   where build puts the executable\n"
        "  -- <argument>...  what run gives the program, always at the end\n"
        "\n"
        "  --json      write what check and test find as JSON\n"
        "\n"
        "tests:\n"
        "  --only <name>    run only a test, or those of a class or directory; can be repeated\n"
        "  --report <file>  write the results as JUnit XML\n"
        "  --schedules <count>     run each test with its tasks in so many orders\n"
        "  --schedule <number>     run the tests in the order with this number, to repeat it\n"
        "  --coverage       list what no test reaches\n"
        "  --coverage-file <file>  write what the tests reach in the format of LCOV\n"
        "  --covers <place>        list the tests that reach a function, a class or a line,\n"
        "                          such as src/Safe.lev:20; can be repeated\n"
        "\n"
        "questions, with a full name or the end of one, such as Account.withdraw:\n"
        "  query show <name>       its declaration, comment and facts, without the body\n"
        "  query module [<name>]   all of that for what is public in a module\n"
        "  query callers <name>    what calls, reads or changes it\n"
        "  query impact <name>     the same, also through others\n"
        "  query exceptions <name> each exception that a function can throw, and its way\n"
        "  query switches <name>   what each 'switch' over an enum does with its values\n"
        "  query inherits          each class that inherits from another one\n"
        "  query unproved          each check that is not proved\n"
        "  query catches           each 'catch' that hides an error or an exception\n"
        "  --json                  write the answer as JSON\n"
        "\n"
        "other modules, which are written into module.toml:\n"
        "  add <directory>           one on this computer\n"
        "  add <address> [<version>] one from Git: a branch, a tag or a commit, or the newest\n"
        "  --path <directory>        where it is in the repository\n"
        "  --for-tests               only the tests can use it\n"
        "  update <name> [<version>] the same for one that is there\n";

    struct Options
    {
        std::string command;
        std::string path;
        std::string output;
        std::string report;
        std::vector<std::string> only;
        levain::Schedules schedules;
        bool hasCoverage = false;
        std::string coverageFile;
        std::vector<std::string> covers;
        bool hasProofs = true;
        bool isStrict = false;
        bool isRelease = false;
        levain::Question question; // of 'query'
        bool isJson = false;
        bool hasBuildOptions = false;
        bool hasProofOption = false;
        std::string version; // of 'add' and 'update'
        std::string directory;
        bool isForTests = false;
        bool hasArguments = false;
        std::vector<std::string> arguments; // of the program, after '--'
    };

    /** Whether there is an option that only 'levain test' has. */
    bool
    hasTestOptions (const Options& options)
    {
        return !options.report.empty () || !options.only.empty () || options.hasCoverage ||
               !options.coverageFile.empty () || !options.covers.empty () ||
               options.schedules.count != 0;
    }

    /** Reads a number without a sign. Returns whether it is one. */
    bool
    readNumber (const std::string& word, std::uint64_t& number)
    {
        const char* end = word.data () + word.size ();
        const auto [last, error] = std::from_chars (word.data (), end, number);
        return error == std::errc () && last == end;
    }

    /** Reads the command line. Returns whether it makes sense. */
    bool
    readOptions (int argc, char* argv[], Options& options)
    {
        std::vector<std::string> words;
        for (int i = 1; i < argc; ++i)
        {
            std::string word = argv[i];
            if (word == "--")
            {
                options.hasArguments = true;
                options.arguments.assign (argv + i + 1, argv + argc);
                break;
            }
            if (word == "-o" && i + 1 < argc)
            {
                options.hasBuildOptions = true;
                ++i;
                options.output = argv[i];
            }
            else if (word == "--only" && i + 1 < argc)
            {
                ++i;
                options.only.push_back (argv[i]);
            }
            else if ((word == "--schedules" || word == "--schedule") && i + 1 < argc)
            {
                ++i;
                const bool isOne = word == "--schedule";
                std::uint64_t& number = isOne ? options.schedules.first : options.schedules.count;
                // only one of the two, and only once
                if (options.schedules.count != 0 || !readNumber (argv[i], number) ||
                    (!isOne && (number == 0 || number > 1000000)))
                {
                    return false;
                }
                if (isOne)
                {
                    options.schedules.count = 1;
                }
            }
            else if (word == "--coverage")
            {
                options.hasCoverage = true;
            }
            else if (word == "--coverage-file" && i + 1 < argc)
            {
                ++i;
                options.coverageFile = argv[i];
                if (options.coverageFile.empty ())
                {
                    return false;
                }
            }
            else if (word == "--covers" && i + 1 < argc)
            {
                ++i;
                options.covers.push_back (argv[i]);
            }
            else if (word == "--report" && i + 1 < argc)
            {
                ++i;
                options.report = argv[i];
                if (options.report.empty ())
                {
                    return false;
                }
            }
            else if (word == "--proof" || word == "--no-proof")
            {
                options.hasProofs = word == "--proof";
                options.hasProofOption = true;
            }
            else if (word == "--json")
            {
                options.isJson = true;
            }
            else if (word == "--path" && i + 1 < argc)
            {
                ++i;
                options.directory = argv[i];
                if (!levain::isInRepository (options.directory))
                {
                    return false;
                }
            }
            else if (word == "--for-tests")
            {
                options.isForTests = true;
            }
            else if (word == "--strict")
            {
                options.isStrict = true;
            }
            else if (word == "--debug" || word == "--release")
            {
                options.isRelease = word == "--release";
                options.hasBuildOptions = true;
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
        if (options.hasArguments && (words.empty () || words[0] != "run"))
        {
            return false; // no other command runs the program
        }
        bool isAdded = !words.empty () && words[0] == "add";
        if (isAdded || (!words.empty () && words[0] == "update"))
        {
            options.command = words[0];
            options.path = words.size () > 1 ? words[1] : "";
            options.version = words.size () > 2 ? words[2] : "";
            // only what these commands know, so nobody waits for something else
            bool hasOthers = options.hasBuildOptions || options.isJson || options.isStrict ||
                             options.hasProofOption || hasTestOptions (options);
            bool isInGit = levain::isGitUrl (options.path);
            return !options.path.empty () && words.size () <= 3 &&
                   !(words.size () == 3 && words[2].empty ()) && !hasOthers &&
                   (isAdded ? isInGit || (words.size () == 2 && options.directory.empty ())
                            : options.directory.empty () && !options.isForTests);
        }
        if (!options.directory.empty () || options.isForTests)
        {
            return false;
        }
        if (!words.empty () && words[0] == "guide")
        {
            options.command = words[0];
            options.path = words.size () > 1 ? words[1] : "overview";
            return words.size () <= 2 && !options.hasBuildOptions && !options.isJson &&
                   !options.isStrict && !options.hasProofOption && !hasTestOptions (options);
        }
        if (!words.empty () && words[0] == "query")
        {
            options.command = words[0];
            options.question.kind = words.size () > 1 ? words[1] : "";
            options.question.name = words.size () > 2 ? words[2] : "";
            return words.size () <= 3 && levain::Database::isQuestion (options.question) &&
                   !(options.question.kind == "unproved" && !options.hasProofs) &&
                   !(words.size () == 3 && words[2].empty ()) && !options.isStrict &&
                   !options.hasBuildOptions && !hasTestOptions (options);
        }
        if (options.isJson && (words.empty () || (words[0] != "check" && words[0] != "test") ||
                               options.hasCoverage || !options.covers.empty ()))
        {
            return false; // the others have no results, and coverage has files of its own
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
                bool isTest = options.command == "test";
                return (options.output.empty () || options.command == "build") &&
                       (!hasTestOptions (options) || isTest);
            }
        }
        return false;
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

    /** What the guide says about the name of a message, or nothing. */
    std::string
    findMessage (const std::string& name)
    {
        for (const levain::GuidePage& page : levain::GUIDE_PAGES)
        {
            const std::string text (page.text);
            const std::size_t start = text.find ("\n- **" + name + "**");
            if (page.topic == std::string_view ("messages") && start != std::string::npos)
            {
                // to the next one, or the next part of the page
                const std::size_t end =
                    std::min ({text.find ("\n- ", start + 1), text.find ("\n\n", start + 1),
                               text.rfind ('\n')});
                return text.substr (start + 1, end - start);
            }
        }
        return "";
    }

    /** Sends the output of this process, and of those that it starts, to the error output. */
    class OutputAsErrors
    {
    public:
        OutputAsErrors ()
        {
            std::cout.flush ();
            m_output = fcntl (STDOUT_FILENO, F_DUPFD_CLOEXEC, 3);
            if (m_output < 0 || dup2 (STDERR_FILENO, STDOUT_FILENO) < 0)
            {
                throw std::runtime_error ("cannot keep the output of the C++ compiler apart");
            }
        }

        OutputAsErrors (const OutputAsErrors&) = delete;
        OutputAsErrors& operator= (const OutputAsErrors&) = delete;

        ~OutputAsErrors ()
        {
            std::cout.flush ();
            dup2 (m_output, STDOUT_FILENO);
            close (m_output);
        }

    private:
        int m_output;
    };

    /** Writes a page of the guide, which is for the version of this compiler. */
    int
    showGuide (const std::string& topic)
    {
        for (const levain::GuidePage& page : levain::GUIDE_PAGES)
        {
            if (page.topic == topic)
            {
                std::cout << page.text;
                return 0;
            }
        }
        if (const std::string message = findMessage (topic); !message.empty ())
        {
            std::cout << message;
            return 0;
        }
        std::cerr << "levain: error: the guide has no topic '" << topic << "', but:";
        for (const levain::GuidePage& page : levain::GUIDE_PAGES)
        {
            std::cerr << ' ' << page.topic;
        }
        std::cerr << '\n';
        return 1;
    }

    /** What came out so far, if it is written as JSON at the end. */
    std::optional<levain::Results> results;

    int
    report (const std::vector<levain::Diagnostic>& diagnostics)
    {
        for (const levain::Diagnostic& diagnostic : diagnostics)
        {
            if (results)
            {
                results->errors.push_back (diagnostic);
            }
            else
            {
                levain::write (std::cerr, diagnostic);
            }
        }
        return diagnostics.empty () ? 0 : 1;
    }

    /** Reports what is wrong with a command and not with a line. */
    int
    report (const std::string& place, const char* name, const std::string& message)
    {
        return report ({levain::Diagnostic{place, 0, 0, name, message}});
    }

    /** That proofs cannot be kept is no mistake of the program. */
    void
    keepProofs (levain::Database& database, const std::map<std::string, std::string>& answers)
    {
        try
        {
            database.keepProofs (answers);
        }
        catch (const std::exception& error)
        {
            std::cerr << "levain: note: " << error.what () << '\n';
        }
    }

    /** Runs the prover, and tells what it could not prove. */
    int
    prove (levain::Program& program, const Options& options, const std::string& name,
           levain::Database* database)
    {
        std::string solver = levain::getSetting ("LEVAIN_Z3", "z3");
        std::string version;
        if (levain::readCommand (solver + " --version 2>&1", version) != 0)
        {
            std::cerr << "levain: proofs need the solver Z3, and '" << solver
                      << "' does not start. Install it, or use --no-proof.\n";
            return 2;
        }
        try
        {
            std::map<std::string, std::string> answers =
                levain::prove (program, solver, version, database);
            if (database != nullptr)
            {
                keepProofs (*database, answers);
            }
        }
        catch (const std::exception& error)
        {
            std::cerr << "levain: " << error.what ()
                      << "\nThis is a bug in levain. Use --no-proof to go on without proofs.\n";
            return 2;
        }
        std::size_t unproved = program.unproved.size ();
        if (results)
        {
            // also if something is wrong that only the prover finds
            results->proved = program.provedCount;
            results->checks = program.provedCount + unproved;
            if (options.command == "check" && !options.isStrict)
            {
                results->unproved = program.unproved;
            }
            const int status = report (program.diagnostics);
            return options.isStrict ? std::max (status, report (program.unproved)) : status;
        }
        if (report (program.diagnostics) != 0)
        {
            return 1;
        }
        if (options.command == "check" || options.isStrict)
        {
            for (const levain::Diagnostic& check : program.unproved)
            {
                levain::write (std::cerr, check, options.isStrict);
            }
        }
        if (options.isStrict && unproved != 0)
        {
            return 1;
        }
        if (options.command == "check" ||
            (unproved != 0 && options.command != "facts" && options.command != "query"))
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
        std::set<std::tuple<std::string, int, int>> known; // several can come from one line
        for (const levain::Symbol* function : program.functions)
        {
            const levain::Node* contracts = function->node->firstChild->next->next->next;
            for (const levain::Node* node = contracts->firstChild; node != nullptr;
                 node = node->next)
            {
                if (node->kind == levain::NodeKind::Never && node->lexeme.text == "errors" &&
                    known.emplace (node->tree->getPath (), node->lexeme.line, node->lexeme.column)
                        .second)
                {
                    const levain::Diagnostic note{node->tree->getPath (), node->lexeme.line,
                                                  node->lexeme.column, "not-proved",
                                                  "'never errors' is not checked without proofs"};
                    if (results)
                    {
                        results->notes.push_back (note);
                    }
                    else
                    {
                        levain::write (std::cerr, note, false);
                    }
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
        std::filesystem::path directory; // of the module
        levain::Program::Dependencies dependencies;
        std::set<std::string> testDependencies;
        std::vector<levain::ModuleEntry> modules;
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
                    levain::Diagnostic{options.path, 1, 1, "wrong-module",
                                       "this file is a part of the module '" + module.name +
                                           "'; leave out its name, and the whole module is meant"});
            }
            return result;
        }
        // a mistake in a test does not keep the program from running
        bool hasTests =
            options.command == "check" || options.command == "test" || options.command == "query";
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
            result.modules.push_back (
                levain::ModuleEntry{module.name,
                                    module.version,
                                    (module.directory / file->filename ()).string (),
                                    {dependencies.begin (), dependencies.end ()}});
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
                                       "wrong-module", "this module has no source files"});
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
        result.directory = modules.back ().directory;
        result.name = result.module;
        result.output = result.module;
        return result;
    }

    /**
     * Makes the directory where a module keeps its objects, 'build/objects' next to its file.
     *
     * @return  nothing if that does not work, as in a directory that cannot change
     */
    std::optional<std::filesystem::path>
    makeObjectDirectory (const std::filesystem::path& module)
    {
        std::error_code error;
        std::filesystem::path build = module / "build";
        std::filesystem::create_directory (build, error);
        std::filesystem::path objects = build / "objects";
        std::filesystem::create_directory (objects, error);
        if (!std::filesystem::is_directory (objects, error) ||
            access (objects.c_str (), R_OK | W_OK | X_OK) != 0)
        {
            return std::nullopt;
        }
        if (!std::filesystem::exists (objects / ".gitignore", error))
        {
            std::ofstream (objects / ".gitignore") << "# levain can make all of this again\n*\n";
        }
        return objects;
    }

    /**
     * Compiles a program. In a debug build of a module, only what changed is compiled again. A
     * release build is one C++ file, so that the compiler can put any function into its caller.
     */
    int
    compileProgram (levain::Program& program, const Sources& sources, const Options& options,
                    const std::filesystem::path& output)
    {
        bool isForTests = options.command == "test";
        if (!sources.module.empty () && !options.isRelease)
        {
            if (std::optional<std::filesystem::path> objects =
                    makeObjectDirectory (sources.directory))
            {
                std::optional<int> status =
                    levain::compile (levain::emitFiles (program, isForTests), *objects, output);
                if (status)
                {
                    return *status;
                }
            }
        }
        return levain::compile (levain::emit (program, true, isForTests), output,
                                options.isRelease);
    }

    /** A path as somebody would write it in a command, so mostly as it is. */
    std::string
    quoteForShell (const std::string& path)
    {
        const bool isPlain = std::all_of (path.begin (), path.end (), [] (unsigned char c)
                                          { return std::isalnum (c) || std::strchr ("/._-", c); });
        if (isPlain)
        {
            return path;
        }
        std::string result = "'";
        for (const char c : path)
        {
            result += c == '\'' ? "'\\''" : std::string (1, c);
        }
        return result + "'";
    }

    /** Compiles and runs the tests. Returns 0 if none failed. */
    int
    test (levain::Program& program, const Sources& sources, const Options& options)
    {
        std::vector<std::string> unknown;
        std::vector<levain::Test> tests = levain::findTests (
            program, options.only, sources.directory, options.hasProofs, unknown);
        for (const std::string& name : unknown)
        {
            report (sources.name, "wrong-option", "no test has the name '" + name + "'");
        }
        if (tests.empty () && unknown.empty ())
        {
            report (sources.name, "no-tests", "there is no function with '@test'");
        }
        if (tests.empty () || !unknown.empty ())
        {
            return 1;
        }
        std::error_code error;
        if (!options.report.empty () && !options.coverageFile.empty () &&
            std::filesystem::weakly_canonical (std::filesystem::absolute (options.report), error) ==
                std::filesystem::weakly_canonical (std::filesystem::absolute (options.coverageFile),
                                                   error))
        {
            return report (options.report, "wrong-option",
                           "two results cannot be in the same file");
        }
        program.hasCoverage =
            options.hasCoverage || !options.coverageFile.empty () || !options.covers.empty ();
        TemporaryDirectory directory;
        std::filesystem::path executable = directory.path / "tests";
        std::optional<OutputAsErrors> others;
        if (results)
        {
            others.emplace (); // the compiler can write something too
        }
        int status = compileProgram (program, sources, options, executable);
        others.reset ();
        if (status != 0)
        {
            return results ? report (sources.name, "compiler-failed", "the C++ compiler failed")
                           : status;
        }
        levain::Coverage coverage (program);
        for (const std::string& place : options.covers)
        {
            if (!coverage.isKnown (place))
            {
                status = report (sources.name, "wrong-option",
                                 "there is no function or statement at '" + place + "'");
            }
        }
        if (status != 0)
        {
            return status;
        }
        const std::string command =
            std::string ("levain test") +
            (options.path.empty () ? "" : " " + quoteForShell (options.path)) +
            (options.hasProofs ? "" : " --no-proof") + (options.isRelease ? " --release" : "");
        status = levain::runTests (tests, executable, directory.path, sources.name, command,
                                   options.schedules, results.has_value ());
        if (results && status < 128)
        {
            levain::addTests (*results, tests, command);
        }
        if (!options.report.empty () && status < 128)
        {
            levain::writeReport (tests, options.report, sources.name);
        }
        if (program.hasCoverage && status < 128)
        {
            coverage.add (tests);
            for (const std::string& place : options.covers)
            {
                coverage.printTests (std::cout, place);
            }
            if (options.hasCoverage)
            {
                coverage.print (std::cout, options.hasProofs);
            }
            if (!options.coverageFile.empty ())
            {
                coverage.write (options.coverageFile);
            }
        }
        return status;
    }

    /** Whether a path is where a module keeps its objects, also if nothing is there yet. */
    bool
    isInBuild (const std::filesystem::path& path, const std::filesystem::path& module)
    {
        std::error_code error;
        std::filesystem::path plain = path.has_filename () ? path : path.parent_path ();
        std::filesystem::path place =
            std::filesystem::weakly_canonical (std::filesystem::absolute (plain), error);
        std::filesystem::path build =
            std::filesystem::weakly_canonical (std::filesystem::absolute (module / "build"), error);
        std::filesystem::path inside = place.lexically_relative (build);
        // SQLite keeps files next to the database, such as levain.db-journal
        return inside == "." || (!inside.empty () &&
                                 (*inside.begin () == "objects" || *inside.begin () == "modules" ||
                                  inside.begin ()->string ().compare (0, 9, "levain.db") == 0));
    }

    /** The text of a file, or nothing if any part of it cannot be read. A stream would not tell. */
    std::optional<std::string>
    readFile (const std::string& path)
    {
        FILE* file = std::fopen (path.c_str (), "rb");
        if (file == nullptr)
        {
            return std::nullopt;
        }
        std::string text;
        char buffer[65536];
        for (std::size_t count; (count = std::fread (buffer, 1, sizeof (buffer), file)) > 0;)
        {
            text.append (buffer, count);
        }
        bool isComplete = std::ferror (file) == 0;
        std::fclose (file);
        return isComplete ? std::optional (text) : std::nullopt;
    }

    /** A hash of all that an answer depends on: the sources, their modules, and levain itself. */
    std::string
    getStamp (const Sources& sources, const std::deque<levain::SyntaxTree>& trees)
    {
        namespace fs = std::filesystem;
        std::string text =
            levain::getHash (readFile (levain::getExecutable ().string ()).value ()) + '\n';
        for (const levain::ModuleEntry& module : sources.modules)
        {
            text += module.name + '\n' + module.version + '\n' + module.path + '\n';
            for (const std::string& dependency : module.dependencies)
            {
                text += "uses " + dependency + '\n';
            }
        }
        for (const std::string& dependency : sources.testDependencies)
        {
            text += "tests use " + dependency + '\n';
        }
        for (const levain::SyntaxTree& tree : trees)
        {
            // the paths are in the answers, and they begin at the current directory
            text += tree.getName () + '\n' + tree.getPath () +
                    (tree.isTest () ? "\ntest\n" : "\n") + levain::getHash (tree.getSource ()) +
                    '\n';
        }
        return levain::getHash (text);
    }

    /** Where a module keeps its database, and whether it can change there. */
    struct DatabasePlace
    {
        std::filesystem::path path;
        bool isWritable;
    };

    /** That is 'build/levain.db' next to its file. The directory is made if that works. */
    DatabasePlace
    getDatabasePlace (const std::filesystem::path& module)
    {
        std::error_code error;
        std::filesystem::path build = module / "build";
        std::filesystem::create_directory (build, error);
        std::filesystem::path path = build / "levain.db";
        bool isThere = std::filesystem::exists (path, error);
        return DatabasePlace{path, std::filesystem::is_directory (build, error) &&
                                       access (build.c_str (), R_OK | W_OK | X_OK) == 0 &&
                                       (!isThere || access (path.c_str (), R_OK | W_OK) == 0)};
    }

    /** Opens the database of a module. Nothing if it is not there and cannot be made. */
    std::optional<levain::Database>
    openDatabase (const std::filesystem::path& module)
    {
        DatabasePlace place = getDatabasePlace (module);
        std::error_code error;
        std::optional<levain::Database> result;
        if (place.isWritable || std::filesystem::exists (place.path, error))
        {
            result.emplace (place.path, !place.isWritable);
            std::filesystem::path ignored = place.path.parent_path () / ".gitignore";
            if (place.isWritable && !std::filesystem::exists (ignored, error))
            {
                std::ofstream (ignored) << "# levain can make this again\n/levain.db*\n";
            }
        }
        return result;
    }

    int
    write (const levain::Database::Answer& answer)
    {
        std::cout << answer.text;
        std::cerr << answer.errors;
        return answer.isFound ? 0 : 1;
    }

    /** Answers as well as possible if the sources have mistakes: with what was right before. */
    void
    answerOld (const Options& options)
    {
        std::optional<std::filesystem::path> file = levain::findModuleFile (".");
        if (!file)
        {
            return;
        }
        try
        {
            std::optional<levain::Database> database = openDatabase (file->parent_path ());
            if (!database)
            {
                return;
            }
            levain::Database::Answer answer =
                database->answer (options.question, options.isJson, std::nullopt, false);
            if (answer.isCurrent)
            {
                std::cerr << "levain: because of these mistakes, this is the answer from before "
                             "them:\n";
                write (answer);
            }
        }
        catch (const std::exception& error)
        {
            std::cerr << "levain: note: " << error.what () << '\n';
        }
    }

    /** Keeps what a check found out. That it cannot be kept is no mistake of the program. */
    void
    keep (levain::Database& database, const levain::Program& program, const Sources& sources,
          const std::string& stamp, const Options& options)
    {
        try
        {
            std::cerr << database.update (program, sources.modules, stamp, options.hasProofs);
        }
        catch (const std::exception& error)
        {
            std::cerr << "levain: note: " << error.what () << '\n';
        }
    }

    /** The module in a directory. What is wrong with it is reported. */
    std::optional<levain::Module>
    readOneModule (const std::filesystem::path& directory)
    {
        std::filesystem::path file = directory / "module.toml";
        if (!std::filesystem::is_regular_file (file))
        {
            throw std::runtime_error ("there is no " + file.string ());
        }
        std::vector<levain::Diagnostic> diagnostics;
        levain::Module module = levain::readModule (file, diagnostics);
        return report (diagnostics) == 0 ? std::optional<levain::Module> (module) : std::nullopt;
    }

    const levain::Dependency*
    findDependency (const levain::Module& module, const std::string& name)
    {
        for (const auto* dependencies : {&module.dependencies, &module.testDependencies})
        {
            for (const levain::Dependency& dependency : *dependencies)
            {
                if (dependency.name == name)
                {
                    return &dependency;
                }
            }
        }
        return nullptr;
    }

    void
    writeFile (const std::filesystem::path& file, const std::string& text)
    {
        std::ofstream out (file, std::ios::binary);
        out << text;
        if (!out.flush ())
        {
            throw std::runtime_error (file.string () + ": cannot write this");
        }
    }

    /**
     * Replaces a module file, if all modules can be read with the new one. It is written next to
     * the old one first, so there is never half of it, and nothing has to be taken back.
     */
    int
    replaceModuleFile (const std::filesystem::path& file, const std::string& text)
    {
        namespace fs = std::filesystem;
        struct Temporary
        {
            fs::path path;

            ~Temporary ()
            {
                std::error_code error;
                fs::remove (path, error);
            }
        };
        fs::path place = fs::canonical (file); // a link stays a link
        // the paths in it start at the directory of the file that is named, also if that is a link
        std::string end = ".tmp-" + std::to_string (getpid ());
        Temporary candidate{file.string () + end};
        std::vector<levain::Diagnostic> diagnostics;
        writeFile (candidate.path, text);
        levain::readModules (candidate.path, true, diagnostics);
        if (!diagnostics.empty ())
        {
            for (levain::Diagnostic& diagnostic : diagnostics)
            {
                for (std::string* words : {&diagnostic.path, &diagnostic.message})
                {
                    std::size_t found = words->find (end);
                    if (found != std::string::npos)
                    {
                        words->erase (found, end.size ());
                    }
                }
            }
            report (diagnostics);
            std::cerr << "levain: so " << file.string () << " stays as it was\n";
            return 1;
        }
        Temporary written{place.string () + end};
        writeFile (written.path, text);
        fs::permissions (written.path, fs::status (place).permissions ());
        fs::rename (written.path, place);
        return 0;
    }

    int
    add (const Options& options, const std::filesystem::path& file, const levain::Module& module)
    {
        namespace fs = std::filesystem;
        levain::Dependency added;
        fs::path place = options.path;
        if (levain::isGitUrl (options.path))
        {
            fs::path modules = levain::getModulesDirectory (module.directory);
            added.git = levain::getVersion (options.path, options.version, modules);
            added.directory = options.directory;
            place = levain::getFiles (*added.git, modules) / added.directory;
        }
        else if (fs::is_directory (place))
        {
            added.directory =
                fs::relative (place, module.directory.empty () ? fs::path (".") : module.directory);
        }
        std::optional<levain::Module> other = readOneModule (place);
        if (!other)
        {
            return 1;
        }
        added.name = other->name;
        if (findDependency (module, added.name) != nullptr)
        {
            std::cerr << file.string () << ": error: '" << added.name << "' is there already"
                      << (added.git ? "; use 'levain update' for another version" : "") << '\n';
            return 1;
        }
        int status =
            replaceModuleFile (file, levain::addDependency (readFile (file.string ()).value (),
                                                            added, options.isForTests));
        if (status == 0)
        {
            std::cout << "added " << added.name << ' ' << other->version;
            if (added.git)
            {
                std::cout << ", commit " << added.git->commit;
            }
            std::cout << '\n';
        }
        return status;
    }

    int
    update (const Options& options, const std::filesystem::path& file, const levain::Module& module)
    {
        const levain::Dependency* old = findDependency (module, options.path);
        if (old == nullptr || !old->git)
        {
            std::cerr << file.string () << ": error: '" << options.path
                      << (old == nullptr ? "' is not in this file\n"
                                         : "' is not from Git, so it is always what is there\n");
            return 1;
        }
        std::filesystem::path modules = levain::getModulesDirectory (module.directory);
        levain::GitSource source = levain::getVersion (old->git->url, options.version, modules);
        std::optional<levain::Module> other =
            readOneModule (levain::getFiles (source, modules) / old->directory);
        if (!other)
        {
            return 1;
        }
        if (source.commit == old->git->commit && source.hash == old->git->hash)
        {
            std::cout << old->name << ' ' << other->version << " is that version already\n";
            return 0;
        }
        int status = replaceModuleFile (
            file, levain::updateDependency (readFile (file.string ()).value (), *old, source));
        if (status == 0)
        {
            std::cout << "updated " << old->name << " to " << other->version << ", commit "
                      << source.commit << '\n';
        }
        return status;
    }

    int
    changeDependencies (const Options& options)
    {
        std::optional<std::filesystem::path> file = levain::findModuleFile (".");
        if (!file)
        {
            std::cerr << "levain: there is no module.toml here or above\n";
            return 1;
        }
        std::vector<levain::Diagnostic> diagnostics;
        levain::Module module = levain::readModule (*file, diagnostics);
        if (report (diagnostics) != 0)
        {
            return 1;
        }
        return options.command == "add" ? add (options, *file, module)
                                        : update (options, *file, module);
    }

    /** Whether the sources were right, so that the answer is what it is. */
    bool isAnswered = false;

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
            std::optional<std::string> text = readFile (path);
            if (!text)
            {
                std::cerr << path << ": cannot read the file\n";
                return 2;
            }
            pointers.push_back (&trees.emplace_back (*text, path, source.name));
            trees.back ().setTest (source.isTest);
            try
            {
                levain::parse (trees.back ());
            }
            catch (const levain::SyntaxError& error)
            {
                sources.diagnostics.push_back (levain::Diagnostic{
                    path, error.getLine (), error.getColumn (), error.getName (), error.what ()});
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
        std::set<std::string> known;
        for (std::size_t i = 0; i < trees.size (); ++i) // those that are added can need others
        {
            for (const std::string& name : levain::getSystemClasses (trees[i]))
            {
                if (known.insert (name).second)
                {
                    pointers.push_back (&trees.emplace_back (
                        std::string (levain::getSystemSource (name)), "system/" + name + ".lev",
                        std::string (levain::SYSTEM_MODULE) + ":" + name));
                    levain::parse (trees.back ());
                }
            }
        }
        std::optional<levain::Database> database;
        std::string stamp;
        if (command == "query")
        {
            database = openDatabase (sources.directory);
            stamp = getStamp (sources, trees);
            if (database)
            {
                levain::Database::Answer answer =
                    database->answer (options.question, options.isJson, stamp, options.hasProofs);
                if (answer.isCurrent)
                {
                    isAnswered = true;
                    return write (answer);
                }
            }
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
        levain::checkTransactions (program);
        levain::checkReferences (program);
        if (report (program.diagnostics) != 0)
        {
            return 1;
        }
        levain::findBorrows (program);
        levain::findCounted (program);
        levain::checkTasks (program);
        if (report (program.diagnostics) != 0)
        {
            return 1;
        }
        if (command != "query" && !sources.module.empty () &&
            (command == "check" || options.hasProofs))
        {
            try
            {
                database = openDatabase (sources.directory);
            }
            catch (const std::exception& error)
            {
                std::cerr << "levain: note: " << error.what () << '\n';
            }
        }
        if (options.hasProofs)
        {
            int status = prove (program, options, sources.name, database ? &*database : nullptr);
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
        if (command == "query")
        {
            isAnswered = true;
            if (database && getDatabasePlace (sources.directory).isWritable)
            {
                keep (*database, program, sources, stamp, options);
                levain::Database::Answer answer =
                    database->answer (options.question, options.isJson, stamp, options.hasProofs);
                if (answer.isCurrent)
                {
                    return write (answer);
                }
            }
            // it cannot be kept, or another command has replaced it already
            levain::Database own ("");
            own.update (program, sources.modules, stamp, options.hasProofs);
            return write (own.answer (options.question, options.isJson, stamp, options.hasProofs));
        }
        if (command == "check")
        {
            if (database && getDatabasePlace (sources.directory).isWritable)
            {
                keep (*database, program, sources, getStamp (sources, trees), options);
            }
            return 0;
        }

        if (command == "emit")
        {
            std::cout << levain::emit (program, !options.isRelease, false);
            return 0;
        }
        if (command == "test")
        {
            return test (program, sources, options);
        }
        bool hasMain = false;
        for (const levain::Symbol* function : program.functions)
        {
            hasMain = hasMain || function->isMain;
        }
        if (!hasMain)
        {
            return report (
                sources.name, "no-main",
                "there is no 'static const int32 main (const String[] arguments)' to start "
                "with");
        }
        if (command == "build")
        {
            std::string output = options.output;
            if (output.empty ())
            {
                output = sources.output;
            }
            bool isForObjects = !sources.module.empty () && isInBuild (output, sources.directory);
            std::error_code error;
            if (isForObjects || std::filesystem::is_directory (output, error))
            {
                std::cerr << output << ": error: "
                          << (isForObjects ? "levain keeps its own files there"
                                           : "this is a directory")
                          << "; write where to put the "
                          << "executable with -o\n";
                return 1;
            }
            return compileProgram (program, sources, options, output);
        }
        TemporaryDirectory directory;
        std::filesystem::path executable = directory.path / "program";
        int status = compileProgram (program, sources, options, executable);
        return status != 0 ? status : levain::runTraced (executable, options.arguments);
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
    if ((argc == 2 || argc == 3) && std::string (argv[1]) == "trace" &&
        (argc == 2 || argv[2][0] != '-'))
    {
        levain::nameTraces (std::cin, std::cout, argc == 3 ? argv[2] : "");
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
        if (options.command == "guide")
        {
            return showGuide (options.path);
        }
        if (options.command == "add" || options.command == "update")
        {
            return changeDependencies (options);
        }
        if (options.isJson && options.command != "query")
        {
            results.emplace ();
        }
        int status = process (options);
        if (results && status <= 1)
        {
            levain::writeJson (std::cout, *results);
        }
        if (status == 1 && options.command == "query" && !isAnswered)
        {
            answerOld (options);
        }
        return status;
    }
    catch (const std::exception& error)
    {
        std::cerr << "levain: " << error.what () << '\n';
        return 2;
    }
}
