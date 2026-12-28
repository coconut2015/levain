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
#include "grammar.hpp"

#include <fstream>
#include <iostream>
#include <sstream>

namespace
{
    int
    parse (const char* path)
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
            std::cerr << path << ":" << error.getLine () << ":" << error.getColumn ()
                      << ": error: " << error.what () << '\n';
            return 1;
        }
        levain::print (std::cout, tree.getRoot ());
        return 0;
    }
}

int
main (int argc, char* argv[])
{
    if (argc != 3 || std::string_view (argv[1]) != "parse")
    {
        std::cerr << "usage: levain parse <file.lev>\n";
        return 2;
    }
    return parse (argv[2]);
}
