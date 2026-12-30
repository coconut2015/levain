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

#include <filesystem>
#include <string>

namespace levain
{
    /** A module in a repository of Git, as a module file names it. */
    struct GitSource
    {
        std::string url;
        std::string commit; // all 40 digits
        std::string hash;   // of the files, as in "sha256:..."
    };

    /** Whether it is an address that Git can get something from, without running anything else. */
    bool isGitUrl (const std::string& url);

    /** Whether it is all of a commit, since the beginning of one can mean another one later. */
    bool isCommit (const std::string& commit);

    /** Whether it is written like a hash of files. */
    bool isFilesHash (const std::string& hash);

    /**
     * Finds the files of a commit, or gets them if they are not there. No script of the repository
     * runs, and links and submodules are left out.
     *
     * @param   directory
     *          where all of these modules are kept
     * @return  the directory with the files
     * @throw   std::runtime_error
     *          if they cannot be found, or are not those that the hash stands for
     */
    std::filesystem::path getFiles (const GitSource& source,
                                    const std::filesystem::path& directory);

    /**
     * Gets the files of a branch, a tag or a commit, always from the network.
     *
     * @param   version
     *          one of these, or nothing for what the repository has as its newest
     * @return  with the commit and the hash that belong to it
     */
    GitSource getVersion (const std::string& url, const std::string& version,
                          const std::filesystem::path& directory);
}
