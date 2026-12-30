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

#include "git.hpp"

#include "builder.hpp"
#include "hash.hpp"

#include <algorithm>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;

namespace levain
{
    namespace
    {
        constexpr const char* HASH_START = "sha256:";

        typedef std::map<std::string, std::string> Files; // the text of each, by its path

        bool
        isHex (const std::string& text, std::size_t length)
        {
            return text.size () == length &&
                   text.find_first_not_of ("0123456789abcdef") == std::string::npos;
        }

        bool
        startsWith (const std::string& text, const std::string& start)
        {
            return text.compare (0, start.size (), start) == 0;
        }

        /** A directory next to where the files go, so that they can move there at once. */
        class WorkDirectory
        {
        public:
            explicit WorkDirectory (const fs::path& parent)
            {
                std::string name = (parent / ".tmp-XXXXXX").string ();
                if (mkdtemp (name.data ()) == nullptr)
                {
                    throw std::runtime_error (parent.string () + ": cannot write here");
                }
                path = name;
            }

            WorkDirectory (const WorkDirectory&) = delete;
            WorkDirectory& operator= (const WorkDirectory&) = delete;

            ~WorkDirectory ()
            {
                std::error_code error;
                fs::remove_all (path, error);
            }

            fs::path path;
        };

        /** Runs Git in a repository, and returns what it writes. */
        std::string
        runGit (const fs::path& repository, const std::string& arguments)
        {
            // a hook that runs levain has variables for its own repository, and nobody may be there
            // to answer a question
            fs::path mistakes = repository / "levain-mistakes";
            std::string output;
            int status = readCommand (
                "env -u GIT_DIR -u GIT_WORK_TREE -u GIT_INDEX_FILE -u GIT_OBJECT_DIRECTORY "
                "GIT_TERMINAL_PROMPT=0 GIT_ALLOW_PROTOCOL=https:http:ssh:git:file git --git-dir=" +
                    quote (repository.string ()) + " " + arguments + " 2>" +
                    quote (mistakes.string ()),
                output);
            if (status != 0)
            {
                std::ifstream in (mistakes);
                std::string line;
                std::string last = "Git does not start";
                while (std::getline (in, line))
                {
                    last = line.empty () ? last : line;
                }
                throw std::runtime_error (last);
            }
            return output;
        }

        /** Gets a commit into an empty repository. Returns its number. */
        std::string
        fetch (const fs::path& repository, const std::string& url, const std::string& version)
        {
            fs::create_directory (repository);
            runGit (repository, "init -q --bare --template= " + quote (repository.string ()));
            std::string wanted = version.empty () ? "HEAD" : version;
            std::string command = "fetch -q --no-tags --no-recurse-submodules ";
            try
            {
                runGit (repository, command + "--depth 1 -- " + quote (url) + " " + quote (wanted));
            }
            catch (const std::exception&)
            {
                if (!isCommit (wanted))
                {
                    throw;
                }
                // some servers only give what has a name
                runGit (repository, command + "-- " + quote (url) + " '+refs/*:refs/levain/*'");
                return wanted;
            }
            std::string commit = runGit (repository, "rev-parse --verify 'FETCH_HEAD^{commit}'");
            return commit.substr (0, commit.find ('\n'));
        }

        /** Whether a path stays below its directory. Nobody has checked what is in a repository. */
        bool
        isInside (const std::string& path)
        {
            std::istringstream parts (path + "/");
            std::string part;
            while (std::getline (parts, part, '/'))
            {
                if (part.empty () || part == "." || part == "..")
                {
                    return false;
                }
            }
            return true;
        }

        /** macOS writes these into each directory that somebody looks at, so they never count. */
        bool
        isOfFinder (const std::string& path)
        {
            return fs::path (path).filename () == ".DS_Store";
        }

        /** Reads files as they are in the repository. A checkout could change them. */
        Files
        readCommit (const fs::path& repository, const std::string& commit)
        {
            std::istringstream entries (
                runGit (repository, "ls-tree -r -z --full-tree " + quote (commit)));
            std::vector<std::string> paths;
            fs::path list = repository / "levain-list";
            {
                std::ofstream out (list);
                std::string entry;
                while (std::getline (entries, entry, '\0'))
                {
                    // such as "100644 blob 5a86...<tab>src/Table.lev"
                    std::size_t tab = entry.find ('\t');
                    if (tab == std::string::npos || !startsWith (entry, "100"))
                    {
                        continue; // a link or a submodule
                    }
                    std::string path = entry.substr (tab + 1);
                    if (isOfFinder (path))
                    {
                        continue;
                    }
                    if (!isInside (path))
                    {
                        throw std::runtime_error ("'" + path + "' is not a path in a repository");
                    }
                    std::size_t start = entry.rfind (' ', tab) + 1;
                    out << entry.substr (start, tab - start) << '\n';
                    paths.push_back (path);
                }
            }
            std::string output =
                runGit (repository, "cat-file --batch < " + quote (list.string ()));
            Files files;
            std::size_t place = 0;
            for (const std::string& path : paths)
            {
                // such as "5a86... blob 120", the text, and the end of a line
                std::size_t end = output.find ('\n', place);
                std::string start = output.substr (place, end - place);
                if (end == std::string::npos || start.find (" blob ") == std::string::npos)
                {
                    throw std::runtime_error ("Git does not have '" + path + "'");
                }
                std::size_t size = std::stoull (start.substr (start.rfind (' ') + 1));
                files[path] = output.substr (end + 1, size);
                place = end + size + 2;
            }
            return files;
        }

        std::string
        getHash (const Files& files)
        {
            std::string all;
            for (const auto& [path, text] : files)
            {
                all += path + '\0' + std::to_string (text.size ()) + '\0' + text;
            }
            return HASH_START + levain::getHash (all);
        }

        /** Reads what was written before. Whatever was added counts too. */
        Files
        readDirectory (const fs::path& directory)
        {
            Files files;
            for (const fs::directory_entry& entry : fs::recursive_directory_iterator (directory))
            {
                if ((entry.is_directory () && !entry.is_symlink ()) ||
                    isOfFinder (entry.path ().generic_string ()))
                {
                    continue;
                }
                std::ifstream in (entry.path (), std::ios::binary);
                std::ostringstream text;
                text << in.rdbuf ();
                files[entry.path ().lexically_relative (directory).generic_string ()] = text.str ();
            }
            return files;
        }

        void
        writeDirectory (const Files& files, const fs::path& directory)
        {
            fs::create_directory (directory);
            for (const auto& [path, text] : files)
            {
                fs::path file = directory / path;
                fs::create_directories (file.parent_path ());
                if (fs::exists (file))
                {
                    throw std::runtime_error ("'" + path +
                                              "' and another file have the same name "
                                              "on this computer");
                }
                std::ofstream out (file, std::ios::binary);
                out << text;
                if (!out.flush ())
                {
                    throw std::runtime_error (file.string () + ": cannot write this");
                }
                out.close ();
                // so that nobody changes it by mistake
                fs::permissions (file, fs::perms::owner_read | fs::perms::group_read |
                                           fs::perms::others_read);
            }
        }

        fs::path
        getPlace (const GitSource& source, const fs::path& directory)
        {
            return directory / (source.commit.substr (0, 12) + "-" +
                                source.hash.substr (std::string (HASH_START).size (), 16));
        }

        void
        prepare (const fs::path& directory)
        {
            std::error_code error;
            fs::create_directories (directory, error);
            if (!fs::exists (directory / ".gitignore", error))
            {
                std::ofstream (directory / ".gitignore")
                    << "# levain can get all of this again\n*\n";
            }
        }

        /** Moves the files to their place, unless another build was faster. */
        void
        keep (const Files& files, const fs::path& work, const fs::path& place)
        {
            writeDirectory (files, work / "files");
            std::error_code error;
            fs::rename (work / "files", place, error);
            if (error && !fs::is_directory (place))
            {
                throw std::runtime_error (place.string () + ": cannot write this");
            }
        }
    }

    bool
    isGitUrl (const std::string& url)
    {
        for (const char* start : {"https://", "http://", "ssh://", "git://", "file://"})
        {
            if (startsWith (url, start))
            {
                return url.size () > std::string (start).size ();
            }
        }
        // such as git@example.com:tables/table.git
        std::size_t at = url.find ('@');
        std::size_t colon = url.find (':');
        return url[0] != '-' && at != 0 && at != std::string::npos && colon != std::string::npos &&
               at < colon && url.find ('/') > colon && url.find ("::") == std::string::npos;
    }

    bool
    isCommit (const std::string& commit)
    {
        return isHex (commit, 40);
    }

    bool
    isFilesHash (const std::string& hash)
    {
        std::string start = HASH_START;
        return startsWith (hash, start) && isHex (hash.substr (start.size ()), 64);
    }

    fs::path
    getFiles (const GitSource& source, const fs::path& directory)
    {
        fs::path place = getPlace (source, directory);
        if (!fs::is_directory (place))
        {
            prepare (directory);
            WorkDirectory work (directory);
            fetch (work.path / "git", source.url, source.commit);
            Files files = readCommit (work.path / "git", source.commit);
            std::string hash = getHash (files);
            if (hash != source.hash)
            {
                throw std::runtime_error ("these are not the files that the hash stands for; "
                                          "theirs is " +
                                          hash);
            }
            keep (files, work.path, place);
        }
        if (getHash (readDirectory (place)) != source.hash)
        {
            throw std::runtime_error ("somebody changed the files in " + place.string () +
                                      "; if nobody needs that, remove the directory");
        }
        return place;
    }

    GitSource
    getVersion (const std::string& url, const std::string& version, const fs::path& directory)
    {
        prepare (directory);
        WorkDirectory work (directory);
        GitSource source{url, fetch (work.path / "git", url, version), ""};
        Files files = readCommit (work.path / "git", source.commit);
        source.hash = getHash (files);
        fs::path place = getPlace (source, directory);
        if (!fs::is_directory (place))
        {
            keep (files, work.path, place);
        }
        return source;
    }
}
