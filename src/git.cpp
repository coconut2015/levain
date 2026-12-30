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
#include <chrono>
#include <fstream>
#include <set>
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
                "-u GIT_COMMON_DIR -u GIT_ALTERNATE_OBJECT_DIRECTORIES -u GIT_SHALLOW_FILE "
                "-u GIT_NAMESPACE "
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
                // some servers only give what has a name. If this one gives nothing, that says why
                runGit (repository, "ls-remote -q -- " + quote (url) + " HEAD");
                runGit (repository, command + "-- " + quote (url) + " '+refs/*:refs/levain/*'");
                try
                {
                    runGit (repository, "cat-file -e " + quote (wanted + "^{commit}"));
                }
                catch (const std::exception&)
                {
                    throw std::runtime_error ("this repository has no commit " + wanted);
                }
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

        /** Copies a part of a stream without having all of it at once. */
        void
        copy (std::istream& in, std::ostream& out, std::uintmax_t size)
        {
            std::vector<char> buffer (1 << 16);
            while (size > 0 && in)
            {
                in.read (buffer.data (),
                         std::streamsize (std::min<std::uintmax_t> (size, buffer.size ())));
                out.write (buffer.data (), in.gcount ());
                size -= std::uintmax_t (in.gcount ());
            }
        }

        void
        writeFile (std::istream& in, std::uintmax_t size, const fs::path& directory,
                   const std::string& path)
        {
            fs::path file = directory / path;
            std::error_code error;
            fs::create_directories (file.parent_path (), error);
            if (!fs::is_directory (file.parent_path ()) || fs::exists (file))
            {
                throw std::runtime_error ("'" + path +
                                          "' and another file have the same name on "
                                          "this computer");
            }
            {
                std::ofstream out (file, std::ios::binary);
                copy (in, out, size);
                if (!in || !out.flush ())
                {
                    throw std::runtime_error (file.string () + ": cannot write this");
                }
            }
            // so that nobody changes it by mistake
            fs::permissions (file, fs::perms::owner_read | fs::perms::group_read |
                                       fs::perms::others_read);
        }

        /** Writes files as they are in the repository. A checkout could change them. */
        void
        writeCommit (const fs::path& repository, const std::string& commit,
                     const fs::path& directory)
        {
            std::istringstream entries (
                runGit (repository, "ls-tree -r -z --full-tree " + quote (commit)));
            std::vector<std::string> paths;
            fs::path list = repository / "levain-list";
            fs::path texts = repository / "levain-texts";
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
            runGit (repository, "cat-file --batch < " + quote (list.string ()) + " > " +
                                    quote (texts.string ()));
            fs::create_directory (directory);
            std::ifstream in (texts, std::ios::binary);
            for (const std::string& path : paths)
            {
                // such as "5a86... blob 120", the text, and the end of a line
                std::string start;
                if (!std::getline (in, start) || start.find (" blob ") == std::string::npos)
                {
                    throw std::runtime_error ("Git does not have '" + path + "'");
                }
                writeFile (in, std::stoull (start.substr (start.rfind (' ') + 1)), directory, path);
                in.get ();
            }
        }

        /** The hash of all files in a directory. Whatever was added counts too. */
        std::string
        getFilesHash (const fs::path& directory)
        {
            std::set<std::string> paths;
            for (const fs::directory_entry& entry : fs::recursive_directory_iterator (directory))
            {
                std::string path = entry.path ().lexically_relative (directory).generic_string ();
                if (entry.is_symlink () || (!entry.is_directory () && !entry.is_regular_file ()))
                {
                    return "a link"; // levain writes none, so this is no hash
                }
                if (!entry.is_directory () && !isOfFinder (path))
                {
                    paths.insert (path);
                }
            }
            Hasher hasher;
            std::vector<char> buffer (1 << 16);
            for (const std::string& path : paths)
            {
                // with the size, so that no text can look like the next file
                std::uintmax_t size = fs::file_size (directory / path);
                hasher.add (path + '\0' + std::to_string (size) + '\0');
                std::ifstream in (directory / path, std::ios::binary);
                if (!in)
                {
                    throw std::runtime_error ((directory / path).string () + ": cannot read this");
                }
                while (in)
                {
                    in.read (buffer.data (), std::streamsize (buffer.size ()));
                    hasher.add (std::string_view (buffer.data (), std::size_t (in.gcount ())));
                }
            }
            return HASH_START + hasher.finish ();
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
            // what a command left that was interrupted
            auto now = fs::file_time_type::clock::now ();
            for (const fs::directory_entry& entry : fs::directory_iterator (directory, error))
            {
                if (startsWith (entry.path ().filename ().string (), ".tmp-") &&
                    now - entry.last_write_time (error) > std::chrono::hours (24) && !error)
                {
                    fs::remove_all (entry.path (), error);
                }
            }
        }

        /** Moves the files to their place, unless another build was faster. */
        void
        keep (const fs::path& files, const fs::path& place)
        {
            std::error_code error;
            fs::rename (files, place, error);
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
            writeCommit (work.path / "git", source.commit, work.path / "files");
            std::string hash = getFilesHash (work.path / "files");
            if (hash != source.hash)
            {
                throw std::runtime_error ("these are not the files that the hash stands for; "
                                          "theirs is " +
                                          hash);
            }
            keep (work.path / "files", place);
        }
        if (getFilesHash (place) != source.hash)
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
        writeCommit (work.path / "git", source.commit, work.path / "files");
        source.hash = getFilesHash (work.path / "files");
        fs::path place = getPlace (source, directory);
        if (!fs::is_directory (place))
        {
            keep (work.path / "files", place);
        }
        return source;
    }
}
