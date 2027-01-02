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
#include "module.hpp"

#include "system.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <toml.hpp>
#include <tuple>
#include <utility>

namespace levain
{
    namespace
    {
        namespace fs = std::filesystem;

        constexpr const char* MODULE_FILE = "module.toml";

        bool
        isLower (char c)
        {
            return c >= 'a' && c <= 'z';
        }

        bool
        isUpper (char c)
        {
            return c >= 'A' && c <= 'Z';
        }

        bool
        isDigit (char c)
        {
            return c >= '0' && c <= '9';
        }

        bool
        hasOnlyLettersAndDigits (std::string_view name)
        {
            return std::all_of (name.begin (), name.end (),
                                [] (char c) { return isLower (c) || isUpper (c) || isDigit (c); });
        }

        /** Whether a name looks like that of a variable, as 'transferLimits' does. */
        bool
        isVariableName (std::string_view name)
        {
            return !name.empty () && isLower (name[0]) && hasOnlyLettersAndDigits (name);
        }

        /** Whether a name looks like that of a class. With only capitals, it is a constant. */
        bool
        isClassName (std::string_view name)
        {
            return !name.empty () && isUpper (name[0]) && hasOnlyLettersAndDigits (name) &&
                   (name.size () == 1 || std::any_of (name.begin (), name.end (), isLower));
        }

        std::string
        toLower (std::string text)
        {
            for (char& c : text)
            {
                c = isUpper (c) ? char (c - 'A' + 'a') : c;
            }
            return text;
        }

        /** Whether it is three numbers with dots, such as 0.3.0. */
        bool
        isVersion (std::string_view version)
        {
            int count = 0;
            while (true)
            {
                std::size_t length = 0;
                while (length < version.size () && isDigit (version[length]))
                {
                    ++length;
                }
                if (length == 0 || (length > 1 && version[0] == '0'))
                {
                    return false;
                }
                ++count;
                version.remove_prefix (length);
                if (version.empty ())
                {
                    return count == 3;
                }
                if (version[0] != '.')
                {
                    return false;
                }
                version.remove_prefix (1);
            }
        }

        /** The path without links. An empty one is the current directory. */
        fs::path
        resolve (const fs::path& path)
        {
            return fs::canonical (path.empty () ? fs::path (".") : path);
        }

        /** A path from the current directory, for messages. */
        fs::path
        shorten (const fs::path& path)
        {
            return fs::proximate (path, resolve (""));
        }

        /** Whether a file is in a directory, or below it. Both paths are normal. */
        bool
        isBelow (const fs::path& path, const fs::path& directory)
        {
            auto [end, rest] =
                std::mismatch (directory.begin (), directory.end (), path.begin (), path.end ());
            (void)rest;
            return end == directory.end ();
        }

        /** Reads a module file, and goes on after a mistake where it can. */
        class ModuleReader
        {
        public:
            ModuleReader (const fs::path& file, std::vector<Diagnostic>& diagnostics)
                : m_file (file)
                , m_diagnostics (diagnostics)
            {
            }

            Module
            read ()
            {
                m_module.directory = m_file.parent_path ();
                toml::table table;
                try
                {
                    table = toml::parse_file (m_file.string ());
                }
                catch (const toml::parse_error& error)
                {
                    report (error.source ().begin, "wrong-module",
                            std::string (error.description ()));
                    return m_module;
                }
                readText (table, "name", m_module.name);
                if (!m_module.name.empty () && !isVariableName (m_module.name))
                {
                    report (table.get ("name")->source ().begin, "wrong-module",
                            "'" + m_module.name +
                                "' is not a name of a module; write it like a variable, as in "
                                "'transferLimits'");
                }
                if (m_module.name == SYSTEM_MODULE)
                {
                    report (table.get ("name")->source ().begin, "wrong-module",
                            "'system' is the module that belongs to Levain; choose another name");
                }
                readText (table, "version", m_module.version);
                if (!m_module.version.empty () && !isVersion (m_module.version))
                {
                    report (table.get ("version")->source ().begin, "wrong-module",
                            "a version is three numbers, as in \"0.3.0\"");
                }
                readDirectories (table, "source", "src", m_module.source);
                readDirectories (table, "test", "test", m_module.test);
                for (auto&& [key, value] : std::as_const (table))
                {
                    std::string name (key.str ());
                    if (name == "dependencies")
                    {
                        readDependencies (value, name, m_module.dependencies);
                    }
                    else if (name == "test_dependencies")
                    {
                        readDependencies (value, name, m_module.testDependencies);
                    }
                    else if (name != "name" && name != "version" && name != "source" &&
                             name != "test")
                    {
                        report (key.source ().begin, "wrong-module",
                                "a module file has no '" + name + "'");
                    }
                }
                for (const Dependency& dependency : m_module.testDependencies)
                {
                    for (const Dependency& other : m_module.dependencies)
                    {
                        if (other.name == dependency.name)
                        {
                            Diagnostic place = dependency.place;
                            place.message = "'" + other.name +
                                            "' is in 'dependencies' already, so the tests can "
                                            "use it";
                            m_diagnostics.push_back (place);
                        }
                    }
                }
                std::stable_sort (
                    m_diagnostics.begin (), m_diagnostics.end (),
                    [] (const Diagnostic& a, const Diagnostic& b)
                    { return std::tie (a.line, a.column) < std::tie (b.line, b.column); });
                return m_module;
            }

        private:
            fs::path m_file;
            std::vector<Diagnostic>& m_diagnostics;
            Module m_module;
            std::map<std::string, std::string> m_directories; // and which list each is in

            void
            report (const toml::source_position& place, const char* name,
                    const std::string& message)
            {
                m_diagnostics.push_back (
                    Diagnostic{m_file.string (), std::max (1, int (place.line)),
                               std::max (1, int (place.column)), name, message});
            }

            void
            readText (const toml::table& table, const char* key, std::string& result)
            {
                const toml::node* node = table.get (key);
                if (node == nullptr)
                {
                    report ({}, "wrong-module", std::string ("the module needs a '") + key + "'");
                }
                else if (const toml::value<std::string>* text = node->as_string ())
                {
                    result = text->get ();
                    if (result.empty ())
                    {
                        report (node->source ().begin, "wrong-module",
                                std::string ("'") + key + "' cannot be empty");
                    }
                }
                else
                {
                    report (node->source ().begin, "wrong-module",
                            std::string ("'") + key + "' is a text");
                }
            }

            void
            readDependencies (const toml::node& node, const std::string& section,
                              std::vector<Dependency>& result)
            {
                const toml::table* table = node.as_table ();
                if (table == nullptr)
                {
                    report (node.source ().begin, "wrong-module",
                            "'" + section + "' is a section, as in [" + section + "]");
                    return;
                }
                for (auto&& [key, value] : *table)
                {
                    readDependency (std::string (key.str ()), key.source ().begin, value, result);
                }
            }

            void
            readDependency (const std::string& name, const toml::source_position& place,
                            const toml::node& node, std::vector<Dependency>& result)
            {
                static const std::set<std::string> TEXTS{"path", "git", "commit", "hash"};
                const toml::table* table = node.as_table ();
                std::map<std::string, std::string> texts;
                std::map<std::string, toml::source_position> places;
                if (table != nullptr)
                {
                    for (auto&& [key, value] : *table)
                    {
                        std::string word (key.str ());
                        if (word == "library")
                        {
                            report (key.source ().begin, "wrong-module",
                                    "a dependency with 'library' is not supported yet");
                            return;
                        }
                        if (TEXTS.count (word) == 0)
                        {
                            report (key.source ().begin, "wrong-module",
                                    "a dependency has no '" + word + "'");
                            return;
                        }
                        if (!value.is_string ())
                        {
                            report (value.source ().begin, "wrong-module",
                                    "write '" + word + "' as a text in quotes");
                            return;
                        }
                        texts[word] = value.as_string ()->get ();
                        places[word] = value.source ().begin;
                    }
                }
                bool isInGit = texts.count ("git") != 0;
                bool hasPath = texts.count ("path") != 0;
                if (!isInGit && !hasPath)
                {
                    report (place, "wrong-module",
                            "write where '" + name + "' is, as in " + name + " = { path = \"../" +
                                name + "\" }");
                    return;
                }
                fs::path directory (hasPath ? texts["path"] : "");
                Diagnostic message{m_file.string (), std::max (1, int (place.line)),
                                   std::max (1, int (place.column)), "wrong-module", ""};
                if (isInGit)
                {
                    if (checkGit (name, place, texts, places))
                    {
                        result.push_back (
                            Dependency{name, directory, message,
                                       GitSource{texts["git"], texts["commit"], texts["hash"]}});
                    }
                    return;
                }
                for (const char* word : {"commit", "hash"})
                {
                    if (texts.count (word) != 0)
                    {
                        report (places[word], "wrong-module",
                                std::string ("only a dependency with 'git' has a '") + word + "'");
                        return;
                    }
                }
                if (directory.empty () || directory.is_absolute ())
                {
                    report (places["path"], "wrong-module",
                            "the path of a dependency starts at this file, as in \"../" + name +
                                "\"");
                    return;
                }
                result.push_back (
                    Dependency{name, m_module.directory / directory, message, std::nullopt});
            }

            bool
            checkGit (const std::string& name, const toml::source_position& place,
                      const std::map<std::string, std::string>& texts,
                      std::map<std::string, toml::source_position>& places)
            {
                if (!isGitUrl (texts.at ("git")))
                {
                    report (places["git"], "wrong-module",
                            "this is not an address for Git, such as "
                            "\"https://example.com/" +
                                name + "\"");
                    return false;
                }
                for (const char* word : {"commit", "hash"})
                {
                    if (texts.count (word) == 0)
                    {
                        report (place, "wrong-module",
                                "'" + name + "' needs a '" + word +
                                    "', so that it is the same next year; 'levain add' "
                                    "writes it");
                        return false;
                    }
                }
                if (!isCommit (texts.at ("commit")))
                {
                    report (places["commit"], "wrong-module",
                            "write all 40 digits of the commit; a branch or a "
                            "tag can become another one");
                    return false;
                }
                if (!isFilesHash (texts.at ("hash")))
                {
                    report (places["hash"], "wrong-module",
                            "a hash is \"sha256:\" and 64 digits; 'levain add' writes it");
                    return false;
                }
                auto path = texts.find ("path");
                if (path != texts.end () && !isInRepository (path->second))
                {
                    report (places["path"], "wrong-module",
                            "with 'git', this is a directory of the repository, "
                            "as in \"modules/" +
                                name + "\"");
                    return false;
                }
                return true;
            }

            void
            readDirectories (const toml::table& table, const char* key, const char* fallback,
                             std::vector<std::string>& result)
            {
                const toml::node* node = table.get (key);
                if (node == nullptr)
                {
                    bool isNeeded = std::string_view (key) == "source";
                    if (isNeeded || fs::is_directory (m_module.directory / fallback))
                    {
                        addDirectory ({}, fallback, key, result);
                    }
                    return;
                }
                const toml::array* list = node->as_array ();
                if (list == nullptr)
                {
                    report (node->source ().begin, "wrong-module",
                            std::string ("'") + key + "' is a list of directories, as in [\"" +
                                fallback + "\"]");
                    return;
                }
                if (list->empty () && std::string_view (key) == "source")
                {
                    report (node->source ().begin, "wrong-module",
                            "a module needs a directory with its source");
                }
                for (const toml::node& item : *list)
                {
                    if (const toml::value<std::string>* text = item.as_string ())
                    {
                        addDirectory (item.source ().begin, text->get (), key, result);
                    }
                    else
                    {
                        report (item.source ().begin, "wrong-module", "a directory is a text");
                    }
                }
            }

            /** A module without its tests is still right for all who do not want to run them. */
            void
            reportDirectory (std::string_view key, const toml::source_position& place,
                             const std::string& message)
            {
                report (place, "wrong-module", message);
                if (key == "test")
                {
                    m_module.testMistakes.push_back (m_diagnostics.back ());
                    m_diagnostics.pop_back ();
                }
            }

            void
            addDirectory (const toml::source_position& place, const std::string& text,
                          const char* key, std::vector<std::string>& result)
            {
                fs::path path (text);
                bool isInside = !text.empty () && path.is_relative ();
                std::string normal;
                for (const fs::path& part : path)
                {
                    std::string name = part.string ();
                    isInside = isInside && !name.empty () && name != "." && name != "..";
                    normal += (normal.empty () ? "" : "/") + name;
                }
                if (!isInside || normal != text)
                {
                    report (place, "wrong-module",
                            "'" + text +
                                "' is not a directory below this file; write it as in "
                                "\"src\" or \"generated/src\"");
                    return;
                }
                if (!fs::is_directory (m_module.directory / path))
                {
                    reportDirectory (key, place, "there is no directory '" + text + "'");
                    return;
                }
                fs::path expected = resolve (m_module.directory) / path;
                fs::path real = resolve (m_module.directory / path);
                if (real != expected)
                {
                    bool isSame = toLower (real.string ()) == toLower (expected.string ());
                    reportDirectory (key, place,
                                     "'" + text + "' " +
                                         (isSame
                                              ? "has other capitals than the directory"
                                              : "is a link, and a file is only at one place in a "
                                                "module"));
                    return;
                }
                for (const auto& [other, otherKey] : m_directories)
                {
                    if (isBelow (path, other) || isBelow (other, path))
                    {
                        report (place, "wrong-module",
                                "'" + text + "' and '" + other +
                                    "' have files in common, and each file is only in "
                                    "one directory of a module");
                        return;
                    }
                }
                m_directories[text] = key;
                result.push_back (text);
            }
        };

        /** Goes through the source directories of a module. */
        class SourceFinder
        {
        public:
            SourceFinder (const Module& module, std::vector<Diagnostic>& diagnostics)
                : m_module (module)
                , m_diagnostics (diagnostics)
            {
            }

            std::vector<SourceFile>
            find (bool hasTests)
            {
                for (const std::string& directory : m_module.source)
                {
                    search (m_module.directory / directory, m_module.name + ":");
                }
                m_isTest = true;
                for (const std::string& directory : m_module.test)
                {
                    if (hasTests)
                    {
                        search (m_module.directory / directory, m_module.name + ":");
                    }
                }
                std::sort (m_files.begin (), m_files.end (),
                           [] (const SourceFile& a, const SourceFile& b)
                           { return a.name < b.name; });
                return std::move (m_files);
            }

        private:
            const Module& m_module;
            std::vector<Diagnostic>& m_diagnostics;
            std::vector<SourceFile> m_files;
            bool m_isTest = false; // whether this is a test directory
            /** The names of files and directories, by the same without capitals. */
            std::map<std::string, SourceFile> m_names;

            void
            report (const fs::path& path, const char* name, const std::string& message)
            {
                m_diagnostics.push_back (Diagnostic{path.string (), 1, 1, name, message});
            }

            /** Looks into a directory. Returns whether there is source below it. */
            bool
            search (const fs::path& directory, const std::string& prefix)
            {
                std::vector<fs::directory_entry> entries;
                for (const fs::directory_entry& entry : fs::directory_iterator (directory))
                {
                    entries.push_back (entry);
                }
                std::sort (entries.begin (), entries.end ());
                bool hasSource = false;
                for (const fs::directory_entry& entry : entries)
                {
                    std::string name = entry.path ().filename ().string ();
                    if (name[0] == '.')
                    {
                        continue; // hidden
                    }
                    if (name == MODULE_FILE)
                    {
                        report (entry.path (), "wrong-module",
                                "this module is inside the source of '" + m_module.name +
                                    "', and a file belongs to only one module");
                    }
                    else if (entry.is_symlink ())
                    {
                        report (entry.path (), "wrong-module",
                                "this is a link, and a file is only at one place in a module");
                    }
                    else if (entry.is_directory ())
                    {
                        if (search (entry.path (), prefix + name + "/"))
                        {
                            hasSource = true;
                            addDirectory (entry.path (), name, prefix);
                        }
                    }
                    else if (entry.path ().extension () == ".lev")
                    {
                        if (entry.is_regular_file ())
                        {
                            hasSource = true;
                            addFile (entry.path (), prefix);
                        }
                        else
                        {
                            report (entry.path (), "wrong-module", "this is not a file");
                        }
                    }
                }
                return hasSource;
            }

            void
            addDirectory (const fs::path& path, const std::string& name, const std::string& prefix)
            {
                if (!isVariableName (name))
                {
                    report (path, "wrong-module",
                            "'" + name +
                                "' is a part of names, so write it like a variable, as in "
                                "'transferLimits'");
                    return;
                }
                // the same directory can be in several source directories
                addName (SourceFile{path, prefix + name + "/", m_isTest}, true);
            }

            void
            addFile (const fs::path& path, const std::string& prefix)
            {
                std::string name = path.stem ().string ();
                if (!isClassName (name))
                {
                    report (path, "wrong-module",
                            "a file has the name of its class, as in 'Account.lev'");
                    return;
                }
                SourceFile file{path, prefix + name, m_isTest};
                if (addName (file, false))
                {
                    m_files.push_back (file);
                }
            }

            bool
            addName (const SourceFile& file, bool canRepeat)
            {
                auto [found, isNew] = m_names.emplace (toLower (file.name), file);
                const SourceFile& other = found->second;
                if (isNew || (canRepeat && other.name == file.name))
                {
                    return true;
                }
                report (file.path, "wrong-module",
                        other.name == file.name
                            ? "'" + file.name + "' is also in " + other.path.string ()
                            : "'" + file.name + "' and '" + other.name +
                                  "' differ only in capitals, which some computers do not see");
                return false;
            }
        };
    }

    bool
    isInRepository (const fs::path& path)
    {
        return !path.empty () && path.is_relative () &&
               std::none_of (path.begin (), path.end (), [] (const fs::path& part)
                             { return part.empty () || part == "." || part == ".."; });
    }

    std::optional<fs::path>
    findModuleFile (const fs::path& directory)
    {
        fs::path place = resolve (directory);
        while (true)
        {
            fs::path file = place / MODULE_FILE;
            if (fs::is_regular_file (file))
            {
                return shorten (file);
            }
            if (place == place.root_path ())
            {
                return std::nullopt;
            }
            place = place.parent_path ();
        }
    }

    Module
    readModule (const fs::path& file, std::vector<Diagnostic>& diagnostics)
    {
        return ModuleReader (file, diagnostics).read ();
    }

    namespace
    {
        /** Reads modules, each before the one that depends on it. */
        class DependencyReader
        {
        public:
            DependencyReader (bool hasTests, std::vector<Diagnostic>& diagnostics)
                : m_hasTests (hasTests)
                , m_diagnostics (diagnostics)
            {
            }

            /** Reads a module that is not read yet. Returns its name. */
            std::string
            read (const fs::path& file)
            {
                fs::path place = resolve (file.parent_path ());
                m_users[place] = m_way.empty () ? "" : m_names[m_way.back ()];
                if (m_way.empty ())
                {
                    m_downloads = getModulesDirectory (file.parent_path ());
                }
                std::vector<Diagnostic> mistakes;
                Module module = readModule (file, mistakes);
                if (m_hasTests && m_way.empty ())
                {
                    mistakes.insert (mistakes.end (), module.testMistakes.begin (),
                                     module.testMistakes.end ());
                }
                m_diagnostics.insert (m_diagnostics.end (), mistakes.begin (), mistakes.end ());
                m_names[place] = module.name;
                m_way.push_back (place);
                for (const Dependency& dependency : module.dependencies)
                {
                    readDependency (dependency);
                }
                // nobody runs the tests of the others
                for (const Dependency& dependency : module.testDependencies)
                {
                    if (m_hasTests && m_way.size () == 1)
                    {
                        readDependency (dependency);
                    }
                }
                m_way.pop_back ();
                if (!module.name.empty ())
                {
                    auto [other, isNew] = m_places.emplace (toLower (module.name), place);
                    if (!isNew)
                    {
                        const std::string& name = m_names[other->second];
                        report (Diagnostic{file.string (), 1, 1, "", ""}, "wrong-module",
                                "there is another module named '" + name + "' in " +
                                    shorten (other->second).string () +
                                    (name == module.name
                                         ? ""
                                         : ", and names cannot differ only in capitals") +
                                    describeUsers (other->second, place));
                    }
                }
                m_modules.push_back (std::move (module));
                return m_names[place];
            }

            std::vector<Module>
            take ()
            {
                return std::move (m_modules);
            }

        private:
            bool m_hasTests;
            std::vector<Diagnostic>& m_diagnostics;
            std::vector<Module> m_modules;
            fs::path m_downloads; // where modules from Git are, also those that others need
            std::map<fs::path, std::string> m_names; // of the modules that are read, by their place
            std::map<fs::path, std::string> m_users; // the first module that needs each
            std::map<std::string, fs::path> m_places; // by their names in small letters
            std::vector<fs::path> m_way; // from the first module to the one that is read now

            void
            report (Diagnostic place, const char* name, const std::string& message)
            {
                place.name = name;
                place.message = message;
                m_diagnostics.push_back (std::move (place));
            }

            /** Who has to agree on one of two modules. */
            std::string
            describeUsers (const fs::path& first, const fs::path& second)
            {
                const std::string& user = m_users[first];
                const std::string& other = m_users[second];
                return user.empty () || other.empty () || user == other
                           ? ""
                           : "; '" + user + "' needs that one, and '" + other + "' this one";
            }

            /** Whether the module that is read now is from Git, and a place is not next to it. */
            bool
            leavesRepository (const fs::path& place) const
            {
                std::error_code error;
                fs::path downloads = fs::canonical (m_downloads, error);
                if (error || !isBelow (m_way.back (), downloads))
                {
                    return false;
                }
                fs::path repository =
                    downloads / *m_way.back ().lexically_relative (downloads).begin ();
                return !isBelow (place, repository);
            }

            void
            readDependency (const Dependency& dependency)
            {
                // the path is used as it is written, since '..' after a link goes somewhere else
                fs::path directory = dependency.directory;
                if (dependency.git)
                {
                    try
                    {
                        directory = getFiles (*dependency.git, m_downloads) / directory;
                    }
                    catch (const std::exception& error)
                    {
                        report (dependency.place, "wrong-module",
                                "cannot get '" + dependency.name + "' from " + dependency.git->url +
                                    ": " + error.what ());
                        return;
                    }
                }
                fs::path file = directory / MODULE_FILE;
                if (!fs::is_regular_file (file))
                {
                    report (dependency.place, "wrong-module", "there is no " + file.string ());
                    return;
                }
                fs::path place = resolve (directory);
                if (!dependency.git && leavesRepository (place))
                {
                    report (dependency.place, "wrong-module",
                            "a module from Git cannot use what is outside its "
                            "repository; others do not have that");
                    return;
                }
                auto start = std::find (m_way.begin (), m_way.end (), place);
                if (start != m_way.end ())
                {
                    std::string circle;
                    for (; start != m_way.end (); ++start)
                    {
                        circle += "'" + m_names[*start] + "' needs ";
                    }
                    report (dependency.place, "wrong-module",
                            "modules cannot depend on each other in a circle: " + circle + "'" +
                                m_names[place] + "'");
                    return;
                }
                auto found = m_names.find (place);
                std::string name =
                    found != m_names.end () ? found->second : read (shorten (place) / MODULE_FILE);
                if (!name.empty () && name != dependency.name)
                {
                    report (dependency.place, "wrong-module",
                            "this module is named '" + name + "', and not '" + dependency.name +
                                "'");
                }
            }
        };
    }

    std::vector<Module>
    readModules (const fs::path& file, bool hasTests, std::vector<Diagnostic>& diagnostics)
    {
        DependencyReader reader (hasTests, diagnostics);
        reader.read (file);
        return reader.take ();
    }

    std::vector<SourceFile>
    findSources (const Module& module, bool hasTests, std::vector<Diagnostic>& diagnostics)
    {
        return SourceFinder (module, diagnostics).find (hasTests);
    }

    fs::path
    getModulesDirectory (const fs::path& module)
    {
        return module / "build" / "modules";
    }

    namespace
    {
        /** A text of TOML. */
        std::string
        quoteText (const std::string& text)
        {
            std::ostringstream out;
            out << toml::toml_formatter (toml::value<std::string> (text), toml::format_flags::none);
            return out.str ();
        }

        std::string
        write (const Dependency& dependency)
        {
            std::string result = dependency.name + " = { ";
            if (dependency.git)
            {
                result += "git = " + quoteText (dependency.git->url) +
                          ", commit = " + quoteText (dependency.git->commit) +
                          ", hash = " + quoteText (dependency.git->hash);
            }
            if (!dependency.directory.empty ())
            {
                result += std::string (dependency.git ? ", " : "") +
                          "path = " + quoteText (dependency.directory.generic_string ());
            }
            return result + " }";
        }

        /** The place of a line in a text, or its end. Lines count from 1. */
        std::size_t
        findLine (const std::string& text, std::size_t line)
        {
            std::size_t place = 0;
            for (; line > 1 && place < text.size (); --line)
            {
                std::size_t end = text.find ('\n', place);
                place = end == std::string::npos ? text.size () : end + 1;
            }
            return place;
        }

        /** The place of a character in a text. The columns of toml++ count characters. */
        std::size_t
        findPlace (const std::string& text, const toml::source_position& position)
        {
            std::size_t place = findLine (text, position.line);
            for (std::size_t column = 1; column < position.column && place < text.size ();)
            {
                ++place;
                bool isInCharacter =
                    place < text.size () && (static_cast<unsigned char> (text[place]) >> 6) == 2;
                column += isInCharacter ? 0 : 1;
            }
            return place;
        }

        /** Whether a line begins a section, such as "[dependencies] # others". */
        bool
        isSection (const std::string& text, std::size_t line, const std::string& name)
        {
            std::string found;
            for (std::size_t i = findLine (text, line); i < text.size () && text[i] != '\n'; ++i)
            {
                if (text[i] == '#')
                {
                    break;
                }
                if (std::string_view (" \t\r\"'").find (text[i]) == std::string_view::npos)
                {
                    found += text[i];
                }
            }
            return found == "[" + name + "]";
        }

        std::optional<toml::table>
        parseText (const std::string& text)
        {
            try
            {
                return toml::parse (text);
            }
            catch (const toml::parse_error&)
            {
                return std::nullopt;
            }
        }
    }

    std::string
    addDependency (const std::string& text, const Dependency& dependency, bool isForTests)
    {
        std::string end = text.find ("\r\n") != std::string::npos ? "\r\n" : "\n";
        std::string section = isForTests ? "test_dependencies" : "dependencies";
        std::string line = write (dependency);
        toml::table before = toml::parse (text);
        const toml::table* others = before[section].as_table ();
        std::size_t place = text.size ();
        std::string added = end + "[" + section + "]" + end + line + end;
        if (others != nullptr && isSection (text, others->source ().begin.line, section))
        {
            // after the last one that is there, or after the name of the section
            std::size_t last = others->source ().begin.line;
            for (auto&& [key, value] : *others)
            {
                // one with a section of its own can be anywhere
                if (!value.is_table () || value.as_table ()->is_inline ())
                {
                    last = std::max (last, std::size_t (value.source ().end.line));
                }
            }
            place = findLine (text, last + 1);
            added = line + end;
        }
        if (place == text.size () && !text.empty () && text.back () != '\n')
        {
            added = end + added;
        }
        std::string result = text.substr (0, place) + added + text.substr (place);
        // there are many ways to write a file of TOML, so this looks at what came out
        std::optional<toml::table> after = parseText (result);
        toml::table* list = after ? (*after)[section].as_table () : nullptr;
        bool isRight = list != nullptr && list->erase (dependency.name) == 1;
        if (isRight && others == nullptr)
        {
            isRight = list->empty ();
            after->erase (section);
        }
        if (!isRight || *after != before)
        {
            throw std::runtime_error (
                "the dependencies in this file are written in another way, so "
                "add this yourself: " +
                line);
        }
        return result;
    }

    std::string
    updateDependency (const std::string& text, const Dependency& before, const GitSource& after)
    {
        std::string result = text;
        for (const auto& [word, now] :
             {std::pair ("commit", after.commit), std::pair ("hash", after.hash)})
        {
            // only this value, since a comment can speak of the old one
            const toml::table table = toml::parse (result);
            for (const char* section : {"dependencies", "test_dependencies"})
            {
                auto value = table[section][before.name][word];
                if (const toml::node* node = value.node ())
                {
                    std::size_t start = findPlace (result, node->source ().begin);
                    std::size_t end = findPlace (result, node->source ().end);
                    result.replace (start, end - start, quoteText (now));
                }
            }
        }
        std::optional<toml::table> changed = parseText (result);
        toml::table wanted = toml::parse (text);
        for (const char* section : {"dependencies", "test_dependencies"})
        {
            if (toml::table* entry = wanted[section][before.name].as_table ())
            {
                entry->insert_or_assign ("commit", after.commit);
                entry->insert_or_assign ("hash", after.hash);
            }
        }
        if (!changed || *changed != wanted)
        {
            throw std::runtime_error ("cannot change '" + before.name + "'; write commit = \"" +
                                      after.commit + "\" and hash = \"" + after.hash +
                                      "\" yourself");
        }
        return result;
    }

    bool
    belongsTo (const fs::path& file, const Module& module)
    {
        fs::path path = resolve (file);
        for (const std::vector<std::string>* directories : {&module.source, &module.test})
        {
            for (const std::string& directory : *directories)
            {
                fs::path top = resolve (module.directory / directory);
                if (isBelow (path, top))
                {
                    // what starts with a dot is skipped, so it can stand for itself
                    fs::path below = path.lexically_relative (top);
                    return std::none_of (below.begin (), below.end (), [] (const fs::path& part)
                                         { return part.string ()[0] == '.'; });
                }
            }
        }
        return false;
    }
}
