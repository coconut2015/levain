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
#pragma once

#include "git.hpp"
#include "program.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace levain
{
    /** Another module that a module uses. */
    struct Dependency
    {
        std::string name;
        std::filesystem::path directory; // of the module, or below the repository
        Diagnostic place;                // where the module file says so, for messages
        std::optional<GitSource> git;    // the repository, if it is in one
    };

    /** What a module file says. */
    struct Module
    {
        std::string name;
        std::string version;
        std::filesystem::path directory; // where the module file is
        std::vector<std::string> source; // directories below that one
        std::vector<std::string> test;
        std::vector<Diagnostic> testMistakes; // directories with tests that are not there
        std::vector<Dependency> dependencies;
        std::vector<Dependency> testDependencies; // those that only the tests can use
    };

    /** A file of a module. */
    struct SourceFile
    {
        std::filesystem::path path;
        std::string name; // such as bank:transfer/Limits
        bool isTest = false;
    };

    /** The module file that a directory belongs to, which is in it or above it. */
    std::optional<std::filesystem::path> findModuleFile (const std::filesystem::path& directory);

    /** Reads a module file. What is wrong with it goes to the diagnostics. */
    Module readModule (const std::filesystem::path& file, std::vector<Diagnostic>& diagnostics);

    /**
     * Reads a module, and those that it depends on.
     *
     * @param   hasTests
     *          whether to read those that only its tests use too
     * @return  all of them, each after those that it depends on
     */
    std::vector<Module> readModules (const std::filesystem::path& file, bool hasTests,
                                     std::vector<Diagnostic>& diagnostics);

    /** The source files of a module, and maybe its tests, in the order of their names. */
    std::vector<SourceFile> findSources (const Module& module, bool hasTests,
                                         std::vector<Diagnostic>& diagnostics);

    /** Whether a path can be that of a module in a repository, and so leads nowhere else. */
    bool isInRepository (const std::filesystem::path& path);

    /** Where a module keeps those that it gets from Git. */
    std::filesystem::path getModulesDirectory (const std::filesystem::path& module);

    /**
     * Adds a dependency to the text of a module file, and changes nothing else in it.
     *
     * @param   isForTests
     *          whether only the tests can use it
     * @throw   std::runtime_error
     *          if the file is written in a way in which this does not work
     */
    std::string addDependency (const std::string& text, const Dependency& dependency,
                               bool isForTests);

    /** Writes another commit and hash of a dependency into the text of a module file. */
    std::string updateDependency (const std::string& text, const Dependency& before,
                                  const GitSource& after);

    /** Whether a file is below one of the directories of a module. */
    bool belongsTo (const std::filesystem::path& file, const Module& module);
}
