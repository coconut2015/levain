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
#include "coverage.hpp"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <ostream>
#include <set>
#include <stdexcept>

namespace levain
{
    namespace
    {
        bool
        isBranch (const CoveragePoint& point)
        {
            return point.kind != CoveragePoint::Function && point.kind != CoveragePoint::Statement;
        }

        /** What decides whether a program comes to a branch: an 'if', a '?:' or a 'switch'. */
        const Node*
        getDecision (const CoveragePoint& point)
        {
            return point.decision == nullptr ? point.node : point.decision;
        }

        int
        lineOf (const CoveragePoint& point)
        {
            return point.node->lexeme.line;
        }

        /** Whether the lines in a branch say already that nobody came by. */
        bool
        hasStatements (const CoveragePoint& point)
        {
            const Node* node = point.node;
            const Node* block = nullptr;
            if (point.kind == CoveragePoint::Case)
            {
                return true; // each part ends with one, such as 'break'
            }
            if (node->kind == NodeKind::If)
            {
                block = node->firstChild->next;
                if (point.kind == CoveragePoint::False)
                {
                    block = block->next;
                }
                if (block != nullptr && block->kind == NodeKind::If)
                {
                    return true;
                }
            }
            return block != nullptr && block->firstChild != nullptr;
        }

        std::string
        describe (const CoveragePoint& point)
        {
            if (point.node->kind == NodeKind::Switch)
            {
                return "no test where no 'case' of this 'switch' fits";
            }
            return std::string ("no test where the condition of this ") +
                   (point.node->kind == NodeKind::If ? "'if'" : "'?:'") + " is " +
                   (point.kind == CoveragePoint::True ? "true" : "false");
        }

        /** The same for each way to write the path of a file. */
        std::filesystem::path
        getPlace (const std::string& path)
        {
            std::error_code error;
            return std::filesystem::weakly_canonical (
                std::filesystem::absolute (path.empty () ? "." : path), error);
        }

        /** What a reader has to know about a function that no test looks at. */
        std::string
        describeProof (const Symbol* function, bool hasProofs)
        {
            if (!hasProofs || !function->facts.error.empty () || function->facts.mayNotEnd)
            {
                return "";
            }
            const Node* contracts = function->node->firstChild->next->next->next;
            for (const Node* node = contracts->firstChild; node != nullptr; node = node->next)
            {
                if (node->kind == NodeKind::Ensures || node->kind == NodeKind::EnsuresThrown)
                {
                    return " (proved: it never errors, and keeps its 'ensures')";
                }
            }
            return " (proved: it never errors)";
        }

        /** Whether two pieces of code are the same in the source, so that both are one template. */
        bool
        isSame (const Node* a, const Node* b)
        {
            return a->tree == b->tree && a->lexeme.line == b->lexeme.line &&
                   a->lexeme.column == b->lexeme.column;
        }

        /** The name of a function. That of a template is without types, since they share it. */
        std::string
        getName (const Symbol* function)
        {
            std::string name (function->node->lexeme.text);
            if (function->enclosing != nullptr)
            {
                return getName (function->enclosing) +
                       function->name.substr (function->name.rfind ('.'));
            }
            const Symbol* owner = function->owner;
            if (function->node->instance == nullptr)
            {
                return function->name;
            }
            return (owner->instance == nullptr ? owner : owner->instance->source)->name + "." +
                   name;
        }

        void
        printShare (std::ostream& out, std::size_t reached, std::size_t all, const char* what)
        {
            out << reached << " of " << all << ' ' << what;
        }
    }

    Coverage::Coverage (const Program& program)
    {
        std::map<const Symbol*, std::pair<std::size_t, std::size_t>> places;
        std::map<const SyntaxTree*, std::size_t> files;
        for (const CoveragePoint& point : program.points)
        {
            const SyntaxTree* tree = point.function->node->tree;
            auto [file, isNewFile] = files.emplace (tree, m_files.size ());
            if (isNewFile)
            {
                m_files.push_back (File{tree->getPath (), {}});
            }
            std::vector<std::vector<Point>>& functions = m_files[file->second].functions;
            auto [place, isNew] =
                places.emplace (point.function, std::pair (file->second, functions.size ()));
            if (isNew && point.function->node->instance != nullptr)
            {
                for (std::size_t i = 0; i < functions.size (); ++i)
                {
                    if (isSame (functions[i][0].function->node, point.function->node))
                    {
                        place->second.second = i;
                    }
                }
            }
            if (place->second.second == functions.size ())
            {
                functions.emplace_back ();
            }
            // a place in a template counts once, for whatever types a test comes by
            std::vector<Point>& points = functions[place->second.second];
            auto same = std::find_if (points.begin (), points.end (),
                                      [&] (const Point& other)
                                      {
                                          return other.function != point.function &&
                                                 other.kind == point.kind &&
                                                 other.node->kind == point.node->kind &&
                                                 isSame (other.node, point.node);
                                      });
            if (same == points.end ())
            {
                points.push_back (Point{point, {}, {}});
            }
            else
            {
                same->others.emplace_back (point.function, point.id);
            }
        }
        std::sort (m_files.begin (), m_files.end (),
                   [] (const File& a, const File& b) { return a.path < b.path; });
        for (File& file : m_files)
        {
            for (std::vector<Point>& points : file.functions)
            {
                // the function first, and then in the order of the source
                std::stable_sort (points.begin () + 1, points.end (),
                                  [] (const Point& a, const Point& b)
                                  { return lineOf (a) < lineOf (b); });
            }
            std::sort (file.functions.begin (), file.functions.end (),
                       [] (const std::vector<Point>& a, const std::vector<Point>& b)
                       { return lineOf (a[0]) < lineOf (b[0]); });
        }
    }

    void
    Coverage::add (const std::vector<Test>& tests)
    {
        for (File& file : m_files)
        {
            for (std::vector<Point>& points : file.functions)
            {
                for (Point& point : points)
                {
                    for (const Test& test : tests)
                    {
                        bool isReached = test.reached.count ({point.function->name, point.id}) != 0;
                        for (const auto& [function, id] : point.others)
                        {
                            isReached = isReached || test.reached.count ({function->name, id}) != 0;
                        }
                        if (isReached)
                        {
                            point.tests.push_back (test.function);
                        }
                    }
                }
            }
        }
    }

    std::vector<const Coverage::Point*>
    Coverage::find (const std::string& place) const
    {
        std::vector<const Point*> result;
        std::size_t colon = place.rfind (':');
        int line = 0;
        if (colon != std::string::npos)
        {
            const char* end = place.data () + place.size ();
            std::from_chars_result number = std::from_chars (place.data () + colon + 1, end, line);
            if (number.ec != std::errc () || number.ptr != end)
            {
                line = 0;
            }
        }
        std::filesystem::path path = getPlace (line == 0 ? "." : place.substr (0, colon));
        for (const File& file : m_files)
        {
            bool isFile = getPlace (file.path) == path;
            for (const std::vector<Point>& points : file.functions)
            {
                for (const Point& point : points)
                {
                    bool isFunction = point.kind == CoveragePoint::Function;
                    if (line == 0 ? isFunction && fits (getName (point.function), place)
                                  : isFile && lineOf (point) == line)
                    {
                        result.push_back (&point);
                    }
                }
            }
        }
        return result;
    }

    bool
    Coverage::isKnown (const std::string& place) const
    {
        return !find (place).empty ();
    }

    void
    Coverage::printTests (std::ostream& out, const std::string& place) const
    {
        std::set<std::string> names;
        for (const Point* point : find (place))
        {
            for (const Symbol* test : point->tests)
            {
                names.insert (test->name);
            }
        }
        out << place << ": " << (names.empty () ? "no test comes by here" : "reached by") << '\n';
        for (const std::string& name : names)
        {
            out << "    " << name << '\n';
        }
    }

    void
    Coverage::print (std::ostream& out, bool hasProofs) const
    {
        std::size_t reached[3] = {}; // functions, lines and branches
        std::size_t all[3] = {};
        for (const File& file : m_files)
        {
            for (const std::vector<Point>& points : file.functions)
            {
                printFunction (out, points, hasProofs);
                for (const Point& point : points)
                {
                    int kind = isBranch (point) ? 2 : point.kind == CoveragePoint::Statement;
                    ++all[kind];
                    reached[kind] += !point.tests.empty ();
                }
            }
        }
        out << "the tests reach ";
        printShare (out, reached[1], all[1], "statements, ");
        printShare (out, reached[2], all[2], "branches and ");
        printShare (out, reached[0], all[0], "functions\n");
    }

    void
    Coverage::printFunction (std::ostream& out, const std::vector<Point>& points,
                             bool hasProofs) const
    {
        const Symbol* function = points[0].function;
        const std::string& path = function->node->tree->getPath ();
        std::string proof = describeProof (function, hasProofs);
        for (const auto& [other, id] : points[0].others)
        {
            proof = describeProof (other, hasProofs).empty () ? "" : proof;
        }
        if (points[0].tests.empty ())
        {
            out << path << ':' << lineOf (points[0]) << ": no test calls " << getName (function)
                << proof << '\n';
            return;
        }
        std::set<const Node*> reached;
        std::set<const Node*> skipped;   // decisions that are in the list already
        std::set<const Node*> evaluated; // whose condition some test came to
        for (const Point& point : points)
        {
            if (!point.tests.empty ())
            {
                (isBranch (point) ? evaluated : reached).insert (getDecision (point));
            }
        }
        for (std::size_t i = 1; i < points.size (); ++i)
        {
            const Point& point = points[i];
            if (!point.tests.empty ())
            {
                continue;
            }
            if (isBranch (point))
            {
                const Node* decision = getDecision (point);
                bool isEvaluated = evaluated.count (decision) != 0;
                if (isEvaluated && !hasStatements (point))
                {
                    out << path << ':' << lineOf (point) << ": " << describe (point) << proof
                        << '\n';
                }
                // what is no statement itself is in one, such as in 'a and (b ? c : d)'
                bool isConditional = point.node->kind == NodeKind::Conditional;
                bool isBegun = reached.count (isConditional ? point.statement : decision) != 0;
                if (!isEvaluated && isBegun && skipped.insert (decision).second)
                {
                    out << path << ':' << decision->lexeme.line << ": no test "
                        << (isConditional ? "evaluates this '?:'"
                            : decision->kind == NodeKind::If
                                ? "gets past the condition of this 'if'"
                                : "gets past the value of this 'switch'")
                        << proof << '\n';
                }
                continue;
            }
            // all that follow each other are one place
            int last = lineOf (point);
            while (i + 1 < points.size () && points[i + 1].tests.empty () &&
                   evaluated.count (points[i + 1].node) == 0)
            {
                ++i;
                last = std::max (last, lineOf (points[i]));
            }
            out << path << ':' << lineOf (point);
            if (last != lineOf (point))
            {
                out << '-' << last;
            }
            out << ": no test comes by here" << proof << '\n';
        }
    }

    void
    Coverage::write (const std::filesystem::path& path) const
    {
        std::ofstream out (path, std::ios::binary);
        for (const File& file : m_files)
        {
            out << "TN:\nSF:" << file.path << '\n';
            std::map<int, std::size_t> lines;
            std::map<const Node*, std::size_t> blocks;
            std::map<const Node*, int> counts; // of the branches in each block
            std::set<const Node*> evaluated;
            std::vector<const Point*> branches;
            std::size_t functions = 0;
            for (const std::vector<Point>& points : file.functions)
            {
                functions += !points[0].tests.empty ();
                out << "FN:" << lineOf (points[0]) << ',' << points[0].function->name
                    << "\nFNDA:" << points[0].tests.size () << ',' << points[0].function->name
                    << '\n';
                for (const Point& point : points)
                {
                    if (isBranch (point))
                    {
                        branches.push_back (&point);
                        if (!point.tests.empty ())
                        {
                            evaluated.insert (getDecision (point));
                        }
                    }
                    else if (point.kind == CoveragePoint::Statement)
                    {
                        std::size_t& count = lines[lineOf (point)];
                        count = std::max (count, point.tests.size ());
                    }
                }
            }
            out << "FNF:" << file.functions.size () << "\nFNH:" << functions << '\n';
            std::size_t reached = 0;
            for (const Point* point : branches)
            {
                const Node* decision = getDecision (*point);
                std::size_t block = blocks.emplace (decision, blocks.size ()).first->second;
                reached += !point->tests.empty ();
                out << "BRDA:" << lineOf (*point) << ',' << block << ',' << counts[decision]++
                    << ',';
                if (evaluated.count (decision) == 0)
                {
                    out << "-\n"; // nobody came to the condition
                }
                else
                {
                    out << point->tests.size () << '\n';
                }
            }
            out << "BRF:" << branches.size () << "\nBRH:" << reached << '\n';
            std::size_t covered = 0;
            for (const auto& [line, count] : lines)
            {
                covered += count != 0;
                out << "DA:" << line << ',' << count << '\n';
            }
            out << "LF:" << lines.size () << "\nLH:" << covered << "\nend_of_record\n";
        }
        if (!out.flush ())
        {
            throw std::runtime_error (path.string () + ": cannot write the coverage");
        }
    }
}
