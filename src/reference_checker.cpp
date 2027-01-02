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

#include <algorithm>

namespace levain
{
    namespace
    {
        /** A variable, or only one of its fields. */
        struct Path
        {
            const Symbol* variable;
            const Symbol* field;
            const Node* part = nullptr; // what gives the part of a Context that it is in

            bool
            overlaps (const Path& other) const
            {
                return variable == other.variable &&
                       (field == nullptr || other.field == nullptr || field == other.field) &&
                       (part == nullptr || other.part == nullptr ||
                        isLinkedPart (part) == isLinkedPart (other.part));
            }
        };

        /** The path of a place that belongs to a variable. */
        Path
        makePath (const Node* place)
        {
            return {getRoot (place)->symbol, getFirstField (place), findContextPart (place)};
        }

        /** What a name refers to. */
        struct Reference
        {
            Path path;
            bool canChange; // through the name, so that nobody else may even read it
        };

        typedef std::vector<Reference> References;

        /**
         * Checks that nothing changes or goes away while another name refers to it.
         *
         * It goes through a function once and gives each use of a variable a position, in the order
         * in which the code runs. A name is needed up to its last use, or up to the end of a loop
         * around that if it comes from outside the loop. Until then, nobody else may change what it
         * refers to.
         */
        class ReferenceChecker
        {
        public:
            ReferenceChecker (Program& program, const Symbol* function)
                : m_program (program)
                , m_function (function)
            {
            }

            void
            check ()
            {
                if (m_function->isSingleton)
                {
                    checkMaking ();
                }
                visit (m_function->node->lastChild);
                checkGets ();
                for (const Event& event : m_events)
                {
                    checkEvent (event);
                }
            }

        private:
            /** The branches around a piece of code: which 'if' or 'try', and which part of it. */
            typedef std::vector<std::pair<const Node*, int>> Branches;

            struct Use
            {
                int position;
                Branches branches;
            };

            /** A use or a change of a variable. */
            struct Event
            {
                const Node* node;
                Path path;
                int position;
                bool isChange;
                Branches branches;
                std::set<std::size_t> left; // the loops that have no other round after it
            };

            struct Loop
            {
                int begin;
                int end;
            };

            /** A variable that refers to others. */
            struct Name
            {
                const Symbol* symbol; // or nothing for what the function returns
                References references;
                int position;
                int end; // of its loop, or 0 if it is needed up to its last use
            };

            /** A piece of code that does not have to run to its end, or at all. */
            struct Region
            {
                int begin;
                int end;       // or 0 as long as this is in it
                bool isCaught; // whether the code goes on after an exception or an error in it
            };

            /** A place where a task has ended for certain, or where nobody wants its result. */
            struct End
            {
                const Node* node;
                int position;
                Branches branches;
                std::vector<std::size_t> regions; // those around it
                bool isTaken; // after a 'get ()', which hands on its exception, or a 'stop ()'
                bool isOver;  // whether it has ended, which 'stop ()' does not wait for
                bool isReturn = false; // nothing of the function comes after its part
            };

            /** What a task was given, which it uses until its end. */
            struct Task
            {
                const Symbol* symbol; // or nothing if it has no name
                References references;
                int position;
                Branches branches;
                std::vector<std::size_t> regions;
                std::size_t loops; // how many are around it
                int round;         // where the next round of a loop in the block begins, or 0
                std::size_t loop;  // that loop
                int tries;         // around its block, of those that somebody wrote
                bool isRepeated;   // that round can begin before the end of this one
                std::vector<End> ends;
                int end;           // of its block, or 0 as long as this is in it
                const Node* start; // the call
                std::size_t depth; // how many blocks are around its name
                bool isNamed;      // whether its name is still known
                // each 'catch' that always throws, and can leave out the 'get ()'
                std::vector<Branches> leftOut;
            };

            /** A 'break' or a 'continue'. */
            struct Jump
            {
                int position;
                std::size_t loops; // how many are around it
                std::size_t loop;  // the innermost one
                bool isLeft;       // it is over then
            };

            /** A loop or a 'switch' around a piece of code. */
            struct Target
            {
                int number;
                bool isLoop;
                std::size_t depth; // how many blocks are around it
            };

            /** A 'break' or a 'continue', and what it is for. */
            struct Exit
            {
                int position;
                int target;
            };

            /** A 'tasks' block around a piece of code. */
            struct Group
            {
                std::size_t firstTask;
                std::size_t loops; // how many are around it
                int tries;         // the same, of those that somebody wrote
            };

            /** A place where an exception can come from. */
            struct Throw
            {
                int position;
                std::set<std::size_t> ended; // the tasks that have ended on each way to it
                std::set<std::size_t> taken; // those of which nobody can lose an exception
            };

            Program& m_program;
            const Symbol* m_function;
            int m_position = 0;
            std::vector<Region> m_regions;
            std::vector<std::size_t> m_openRegions;
            std::vector<Task> m_tasks;
            std::vector<Group> m_groups;
            std::vector<Jump> m_jumps;
            std::vector<Target> m_openTargets;
            std::vector<Exit> m_exits;
            int m_targets = 0;                                  // how many there were so far
            std::size_t m_depth = 0;                            // how many blocks are around this
            std::vector<const Node*> m_openBlocks;              // of each 'try' around this
            std::map<const Node*, std::vector<Throw>> m_throws; // that lead to each 'catch'
            std::set<std::tuple<const SyntaxTree*, int, int>> m_reported;
            std::vector<Event> m_events;
            std::vector<Loop> m_loops;
            std::vector<Name> m_names;
            std::vector<References> m_returned;
            std::map<const Symbol*, std::vector<Use>> m_uses;
            Branches m_branches;
            std::vector<std::size_t> m_openLoops;
            std::set<std::size_t> m_left;
            std::vector<std::size_t> m_openSwitches; // how many loops were open before each
            std::vector<std::size_t> m_openTries;    // how many loops were open at each 'try'
            int m_writtenTries = 0;                  // those of them that somebody wrote

            /**
             * Any use of a singleton can be the one that makes it, also in the middle of an
             * expression. So nobody would expect that it changes something else.
             */
            void
            checkMaking ()
            {
                for (const auto& change : m_function->facts.changes)
                {
                    if (change.first->maker != nullptr)
                    {
                        report (m_function->node, "wrong-singleton",
                                "making this singleton changes '" + change.first->name +
                                    "', and its first use can be anywhere; change it in a function "
                                    "of its own");
                    }
                }
            }

            void
            report (const Node* node, const char* name, const std::string& message)
            {
                while (node->lexeme.line == 0 && node->firstChild != nullptr)
                {
                    node = node->firstChild;
                }
                // one call can change several fields, and one mistake for it is enough
                std::tuple<const SyntaxTree*, int, int> place (node->tree, node->lexeme.line,
                                                               node->lexeme.column);
                if (m_reported.insert (place).second)
                {
                    m_program.diagnostics.push_back (diagnose (node, name, message));
                }
            }

            static std::string
            describe (const Path& path)
            {
                if (path.field != nullptr && path.variable->type->is (TypeKind::Class) &&
                    path.field == path.variable->type->symbol->linked)
                {
                    return "what the links of '" + path.variable->name + "' lead to";
                }
                return "'" + path.variable->name +
                       (path.field == nullptr ? "" : "." + path.field->name) + "'";
            }

            ////////////////////////////////////////////////////////////////////
            // What values refer to
            ////////////////////////////////////////////////////////////////////

            References
            getReferences (const Symbol* symbol) const
            {
                for (const Name& name : m_names)
                {
                    if (name.symbol == symbol)
                    {
                        return name.references;
                    }
                }
                return {};
            }

            static void
            add (References& references, const References& more)
            {
                references.insert (references.end (), more.begin (), more.end ());
            }

            /** What a name for a place refers to: the place, and what its variable refers to. */
            References
            referTo (const Node* place, bool canChange) const
            {
                const Node* root = getRoot (place);
                if (root == nullptr)
                {
                    return {};
                }
                References references{{makePath (place), canChange}};
                add (references, getReferences (root->symbol));
                return references;
            }

            /** What a part of a new object refers to: the place that it shares its arrays with. */
            References
            findShared (const Node* value) const
            {
                value = valueOf (value);
                return getRoot (value) != nullptr && holdsSlices (value->type)
                           ? referTo (value, false)
                           : findReferences (value);
            }

            /** What an object refers to with its fields, and what it shares its arrays with. */
            References
            findReferences (const Node* value) const
            {
                value = valueOf (value);
                const Node* root = getRoot (value);
                if (root != nullptr)
                {
                    return getReferences (root->symbol);
                }
                References references;
                if (isPlain (value->type))
                {
                    return references; // a copy
                }
                if (value->kind == NodeKind::Member || value->kind == NodeKind::Index)
                {
                    return findReferences (value->firstChild); // a part of a new object
                }
                if (value->kind == NodeKind::Array)
                {
                    for (const Node* child = value->firstChild; child != nullptr;
                         child = child->next)
                    {
                        add (references, findShared (child));
                    }
                    return references;
                }
                if (value->kind != NodeKind::Call)
                {
                    return references;
                }
                const Node* argument = value->firstChild->next;
                if (value->symbol->kind == SymbolKind::Builtin)
                {
                    // all others make new arrays
                    bool isPart = isSliceCall (value) || holdsReferences (value->type);
                    return argument == nullptr || !isPart ? references : findReferences (argument);
                }
                bool isClass = value->symbol->kind == SymbolKind::Class;
                const Facts& facts = value->symbol->facts;
                bool canChange = holdsMutableReferences (value->type);
                for (const Symbol* parameter :
                     isClass ? value->symbol->fields : value->symbol->parameters)
                {
                    const Node* place = valueOf (argument);
                    if (isClass && parameter->isReference)
                    {
                        add (references, referTo (place, parameter->isMutable));
                    }
                    else if (isClass)
                    {
                        add (references, findShared (place));
                    }
                    bool isCopied = isPlain (parameter->type) && !parameter->isMutable;
                    if (!isClass && !isCopied && facts.resultOrigins.count (parameter) != 0)
                    {
                        add (references, getRoot (place) == nullptr
                                             ? findReferences (place)
                                             : referTo (place, parameter->isMutable && canChange));
                    }
                    argument = argument->next;
                }
                return references;
            }

            ////////////////////////////////////////////////////////////////////
            // Going through the code
            ////////////////////////////////////////////////////////////////////

            void
            visitChildren (const Node* node)
            {
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    visit (child);
                }
            }

            void
            visit (const Node* node)
            {
                switch (node->kind)
                {
                    case NodeKind::Name:
                        use (node, nullptr);
                        run (node);
                        break;
                    case NodeKind::Binary:
                    case NodeKind::Conditional:
                        if (node->kind == NodeKind::Binary && node->lexeme.text != "and" &&
                            node->lexeme.text != "or")
                        {
                            visitChildren (node);
                            break;
                        }
                        // all but the first one can be skipped
                        visit (node->firstChild);
                        for (const Node* child = node->firstChild->next; child != nullptr;
                             child = child->next)
                        {
                            m_branches.emplace_back (node, child == node->lastChild);
                            visit (child);
                            m_branches.pop_back ();
                        }
                        if (node->kind == NodeKind::Conditional)
                        {
                            joinWays (node, false, false);
                        }
                        break;
                    case NodeKind::Member:
                        if (node->firstChild->kind == NodeKind::Name)
                        {
                            use (node->firstChild, getFirstField (node));
                            run (node->firstChild);
                            break;
                        }
                        visitChildren (node);
                        break;
                    case NodeKind::Let:
                        if (node->lastChild->kind == NodeKind::Start)
                        {
                            visitChildren (node->lastChild);
                            addTask (node->lastChild, node->symbol);
                            break;
                        }
                        visit (node->lastChild);
                        handOver (node);
                        addName (node);
                        break;
                    case NodeKind::Assign:
                        visit (node->lastChild);
                        visit (node->firstChild);
                        change (node->firstChild);
                        handOver (node); // what 'complete' sets, or a context
                        break;
                    case NodeKind::CallStatement:
                        visitChildren (node);
                        handOver (node); // what goes into a queue
                        break;
                    case NodeKind::Return:
                        visitChildren (node);
                        requireGets (node, 0);
                        handOver (node);
                        checkReturn (node);
                        break;
                    case NodeKind::Call:
                        visitCall (node);
                        break;
                    case NodeKind::Start:
                        visitChildren (node);
                        addTask (node, nullptr);
                        break;
                    case NodeKind::Break:
                    case NodeKind::Continue:
                        addJump (node);
                        break;
                    case NodeKind::Get:
                    case NodeKind::Stop:
                        visitGet (node);
                        break;
                    case NodeKind::Join:
                        for (std::size_t i = m_groups.back ().firstTask; i < m_tasks.size (); ++i)
                        {
                            addEnd (m_tasks[i], node, false);
                        }
                        break;
                    case NodeKind::Block:
                        visitBlock (node);
                        break;
                    case NodeKind::If:
                        visitIf (node);
                        break;
                    case NodeKind::Switch:
                        visitSwitch (node);
                        break;
                    case NodeKind::Try:
                        visitTry (node);
                        break;
                    case NodeKind::For:
                        visitFor (node);
                        break;
                    case NodeKind::Count:
                    {
                        const Node* start = node->firstChild->next;
                        visit (start);
                        visitLoop (start->next);
                        break;
                    }
                    case NodeKind::While:
                        visitLoop (node->firstChild->next);
                        break;
                    default:
                        visitChildren (node);
                        break;
                }
                addThrow (node);
            }

            /** Whether nothing gets to the end of a block. */
            static bool
            isLeft (const Node* block)
            {
                return block->alwaysLeaves || leavesCase (block);
            }

            void
            visitBlock (const Node* node)
            {
                std::set<std::size_t> left = m_left;
                addLeft (node);
                ++m_depth;
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    checkStatement (child);
                    visit (child);
                }
                for (const Node* locked : getLocks (node))
                {
                    // the lock is given back here, so until then it has to be there
                    m_uses[locked->symbol].push_back (Use{++m_position, m_branches});
                }
                if (!isLeft (node))
                {
                    requireGets (node, m_depth);
                }
                for (Task& task : m_tasks)
                {
                    task.isNamed = task.isNamed && task.depth < m_depth;
                }
                --m_depth;
                m_left = left;
            }

            /**
             * Finds the loops that end with a block, since its last statement is a 'break' or a
             * 'return'. Then nothing in the block comes before another round, unless a 'continue'
             * or a caught exception goes around the end of the block.
             */
            void
            addLeft (const Node* block)
            {
                const Node* last = block->lastChild;
                bool isReturn = last != nullptr && last->kind == NodeKind::Return;
                bool isBreak = last != nullptr && last->kind == NodeKind::Break;
                // a 'break' before the 'return' leaves less than that
                bool canBreak = isBreak || (isReturn && hasBreak (block));
                if (canBreak && !m_openSwitches.empty () &&
                    m_openSwitches.back () == m_openLoops.size ())
                {
                    return; // it only leaves the 'switch'
                }
                if ((!isReturn && !isBreak) || m_openLoops.empty () || hasContinue (block))
                {
                    return;
                }
                std::size_t caught = m_openTries.empty () ? 0 : m_openTries.back ();
                std::size_t first = canBreak ? std::max (caught, m_openLoops.size () - 1) : caught;
                for (std::size_t i = first; i < m_openLoops.size (); ++i)
                {
                    m_left.insert (m_openLoops[i]);
                }
            }

            static bool
            hasContinue (const Node* node)
            {
                if (node->kind == NodeKind::Continue)
                {
                    return true;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (hasContinue (child))
                    {
                        return true;
                    }
                }
                return false;
            }

            /** Whether something in a piece of code can leave out the rest of it. */
            static bool
            hasJump (const Node* node)
            {
                if (node->kind == NodeKind::Continue || node->kind == NodeKind::Break)
                {
                    return true;
                }
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (hasJump (child))
                    {
                        return true;
                    }
                }
                return false;
            }

            /** Notes a 'break' or a 'continue', and the loop that it is for. */
            void
            addJump (const Node* node)
            {
                const bool isForSwitch = node->kind == NodeKind::Break &&
                                         !m_openSwitches.empty () &&
                                         m_openSwitches.back () == m_openLoops.size ();
                for (std::size_t i = m_openTargets.size (); i-- > 0;)
                {
                    if (node->kind == NodeKind::Break || m_openTargets[i].isLoop)
                    {
                        m_exits.push_back (Exit{++m_position, m_openTargets[i].number});
                        requireGets (node, m_openTargets[i].depth + 1);
                        break;
                    }
                }
                if (!m_openLoops.empty ())
                {
                    m_jumps.push_back (Jump{++m_position, m_openLoops.size (), m_openLoops.back (),
                                            node->kind == NodeKind::Break && !isForSwitch});
                }
            }

            /**
             * Whether the next round of the outermost loop can begin although a task has not come
             * to one of its ends, since a jump goes around that.
             */
            bool
            canSkip (const Task& task, const End& end) const
            {
                return std::any_of (m_jumps.begin (), m_jumps.end (),
                                    [&] (const Jump& jump)
                                    {
                                        // one for a loop between both comes back before the end
                                        return jump.position > task.position &&
                                               jump.position < end.position &&
                                               jump.loops <= task.loops &&
                                               !(jump.isLeft && jump.loop == task.loop);
                                    });
            }

            void
            visitLoop (const Node* first)
            {
                std::size_t number = m_loops.size ();
                std::size_t region = openRegion ();
                const int target = ++m_targets;
                const int begin = ++m_position;
                m_openLoops.push_back (number);
                m_openTargets.push_back (Target{target, true, m_depth});
                m_loops.push_back (Loop{begin, 0});
                for (const Node* node = first; node != nullptr; node = node->next)
                {
                    visit (node);
                }
                m_loops[number].end = ++m_position;
                m_openLoops.pop_back ();
                m_openTargets.pop_back ();
                closeRegion (region);
                passEnds (begin, target, region, m_branches);
            }

            std::size_t
            openRegion (bool isCaught = false)
            {
                m_regions.push_back (Region{m_position + 1, 0, isCaught});
                m_openRegions.push_back (m_regions.size () - 1);
                return m_regions.size () - 1;
            }

            void
            closeRegion (std::size_t region)
            {
                m_regions[region].end = ++m_position;
                m_openRegions.pop_back ();
            }

            ////////////////////////////////////////////////////////////////////
            // Tasks
            ////////////////////////////////////////////////////////////////////

            /** Adds a task with all that it was given, but for copies. */
            void
            addTask (const Node* start, const Symbol* symbol)
            {
                References references;
                const Node* call = start->firstChild;
                const Node* argument = call->firstChild->next;
                for (const Symbol* parameter : call->symbol->parameters)
                {
                    const Node* value = valueOf (argument);
                    argument = argument->next;
                    if (isPlain (parameter->type) && !holdsPointers (parameter->type) &&
                        !parameter->isMutable)
                    {
                        continue;
                    }
                    while (isSliceCall (value))
                    {
                        value = valueOf (value->firstChild->next);
                    }
                    add (references, getRoot (value) != nullptr
                                         ? referTo (value, parameter->isMutable)
                                         : findShared (value));
                }
                const std::size_t outer = m_groups.back ().loops;
                bool isInLoop = m_openLoops.size () > outer;
                const int round = isInLoop ? m_loops[m_openLoops[outer]].begin : 0;
                bool isRepeated = false;
                for (std::size_t region : m_openRegions)
                {
                    // what is caught outside of the loop ends the loop, and waits for the tasks
                    isRepeated = isRepeated ||
                                 (m_regions[region].isCaught && m_regions[region].begin > round);
                }
                m_tasks.push_back (Task{symbol,
                                        references,
                                        ++m_position,
                                        m_branches,
                                        m_openRegions,
                                        m_openLoops.size (),
                                        round,
                                        isInLoop ? m_openLoops[outer] : 0,
                                        m_groups.back ().tries,
                                        isRepeated,
                                        {},
                                        0,
                                        call,
                                        m_depth,
                                        symbol != nullptr,
                                        {}});
            }

            void
            addEnd (Task& task, const Node* node, bool isTaken, bool isOver = true)
            {
                task.ends.push_back (
                    End{node, ++m_position, m_branches, m_openRegions, isTaken, isOver, false});
            }

            /**
             * Adds an end that follows from others.
             *
             * @param   follows
             *          whether it does, from those that fit what it is given
             */
            template <class Follows>
            void
            addEndIf (Task& task, const Node* node, Follows follows)
            {
                const bool isTaken = follows ([] (const End& end) { return end.isTaken; });
                const bool isOver = follows ([] (const End& end) { return end.isOver; });
                if (isTaken || isOver)
                {
                    addEnd (task, node, isTaken, isOver);
                }
            }

            /**
             * After a piece of code that does not have to run: a task that was started in it has
             * ended if it always does so there. But a 'break' or a 'continue' can go around that
             * and still come here. The region is the one of the code itself.
             */
            void
            passEnds (int begin, int target, std::size_t region, const Branches& branches)
            {
                std::vector<std::size_t> regions = m_openRegions;
                regions.push_back (region);
                for (Task& task : m_tasks)
                {
                    addEndIf (task, m_function->node,
                              [&] (auto fits)
                              {
                                  return task.position > begin &&
                                         std::any_of (task.ends.begin (), task.ends.end (),
                                                      [&] (const End& end)
                                                      {
                                                          return fits (end) &&
                                                                 end.regions == regions &&
                                                                 end.branches == branches &&
                                                                 !hasExit (target, task.position,
                                                                           end.position);
                                                      });
                              });
                }
            }

            bool
            hasExit (int target, int from, int to) const
            {
                return std::any_of (m_exits.begin (), m_exits.end (),
                                    [&] (const Exit& exit)
                                    {
                                        return exit.target == target && exit.position > from &&
                                               exit.position < to;
                                    });
            }

            /** Which part of a node a task was started in, or -1. */
            int
            findPart (const Task& task, const Node* node) const
            {
                const std::size_t depth = m_branches.size ();
                const bool isInside = task.branches.size () > depth &&
                                      startsWith (task.branches, m_branches) &&
                                      task.branches[depth].first == node;
                return isInside ? task.branches[depth].second : -1;
            }

            /**
             * After two ways of which the program takes one: a task has ended if it has in both, or
             * if the other one never comes here or does not start it. The ways are the parts 0 and
             * 1 of a node.
             */
            void
            joinWays (const Node* node, bool isFirstLeft, bool isSecondLeft)
            {
                for (Task& task : m_tasks)
                {
                    const int part = findPart (task, node);
                    addEndIf (task, node,
                              [&] (auto fits)
                              {
                                  bool hasEnded[2] = {isFirstLeft, isSecondLeft};
                                  bool isNew = false;
                                  if (part != -1)
                                  {
                                      hasEnded[1 - part] = true;
                                  }
                                  for (const End& end : task.ends)
                                  {
                                      if (fits (end) &&
                                          end.branches.size () == m_branches.size () + 1 &&
                                          end.branches.back ().first == node &&
                                          startsWith (end.branches, m_branches) &&
                                          startsWith (m_openRegions, end.regions))
                                      {
                                          hasEnded[end.branches.back ().second] = true;
                                          isNew = true;
                                      }
                                  }
                                  return isNew && hasEnded[0] && hasEnded[1];
                              });
                }
            }

            /** Whether a task has ended in the block of a 'try' and in each 'catch' that goes on.
             */
            template <class Fits>
            bool
            hasEndedInAll (const Task& task, const Node* node,
                           const std::vector<std::size_t>& regions, Fits fits) const
            {
                const auto hasEndIn =
                    [&] (const std::vector<std::size_t>& around, const Branches& branches)
                {
                    return std::any_of (task.ends.begin (), task.ends.end (),
                                        [&] (const End& end)
                                        {
                                            return fits (end) && end.regions == around &&
                                                   end.branches == branches;
                                        });
                };
                int number = 0;
                bool isInCatch = false;
                for (const Node* part = node->firstChild->next; part != nullptr; part = part->next)
                {
                    if (part->kind != NodeKind::Catch)
                    {
                        continue;
                    }
                    Branches branches = m_branches;
                    branches.emplace_back (node, ++number);
                    if (!part->alwaysLeaves)
                    {
                        if (!hasEndIn (m_openRegions, branches))
                        {
                            return false;
                        }
                        isInCatch = true;
                    }
                }
                return node->firstChild->alwaysLeaves ? isInCatch : hasEndIn (regions, m_branches);
            }

            /**
             * The code after a block runs if all of the block has, or all of a 'catch'. So a task
             * has ended if it has in the block and in each 'catch' that goes on.
             */
            void
            passTry (const Node* node, std::size_t region)
            {
                std::vector<std::size_t> regions = m_openRegions;
                regions.push_back (region);
                for (Task& task : m_tasks)
                {
                    addEndIf (task, node, [&] (auto fits)
                              { return hasEndedInAll (task, node, regions, fits); });
                }
            }

            /** The same after a 'catch' for the tasks that it has started. */
            void
            passCatches (const Node* node)
            {
                for (Task& task : m_tasks)
                {
                    const int part = findPart (task, node);
                    Branches branches = m_branches;
                    branches.emplace_back (node, part);
                    addEndIf (task, node,
                              [&] (auto fits)
                              {
                                  return part != -1 &&
                                         std::any_of (task.ends.begin (), task.ends.end (),
                                                      [&] (const End& end)
                                                      {
                                                          return fits (end) &&
                                                                 end.regions == m_openRegions &&
                                                                 end.branches == branches;
                                                      });
                              });
                }
            }

            /** Notes that the function ends after a part, unless something leads around its
             * 'return'. */
            void
            endWith (const Node* part, int position)
            {
                const Node* last = part->lastChild;
                if (last == nullptr || last->kind != NodeKind::Return || hasJump (part))
                {
                    return;
                }
                for (Task& task : m_tasks)
                {
                    if (task.tries != m_writtenTries)
                    {
                        continue; // a 'finally' can come after the 'return', and use the task
                    }
                    for (End& end : task.ends)
                    {
                        end.isReturn = end.isReturn || end.position > position;
                    }
                }
            }

            void
            visitGet (const Node* node)
            {
                for (Task& task : m_tasks)
                {
                    if (task.symbol != node->symbol)
                    {
                        continue;
                    }
                    for (std::size_t i = task.loops; i < m_openLoops.size (); ++i)
                    {
                        if (m_left.count (m_openLoops[i]) == 0)
                        {
                            report (node, "wrong-task",
                                    "each task has one 'get ()' or 'stop ()', and the next "
                                    "round of this "
                                    "loop would need another one for '" +
                                        task.symbol->name + "'");
                            break;
                        }
                    }
                    addEnd (task, node, true, node->kind == NodeKind::Get);
                }
            }

            /**
             * Checks that somebody gets the exceptions of each task whose name ends here, since
             * they would be lost without a word. If an exception leaves the block, it is the one
             * that counts.
             *
             * @param   depth
             *          how many blocks are at least around the names that end
             */
            void
            requireGets (const Node* node, std::size_t depth)
            {
                const Event event{node, {}, ++m_position, false, m_branches, {}};
                for (const Task& task : m_tasks)
                {
                    if (!task.isNamed || task.depth < depth ||
                        task.start->symbol->exceptions.empty () ||
                        areApart (event.branches, task.branches) || hasEnded (task, event, true))
                    {
                        continue;
                    }
                    const bool isJump = node->kind != NodeKind::Block;
                    report (isJump ? node : task.start, "lost-exception",
                            "'" + task.start->symbol->name +
                                "' can throw, and nobody would get that exception " +
                                (isJump ? "here" : "if the block ends without a 'get ()'") +
                                "; call '" + task.symbol->name + ".get ()' on each way " +
                                (isJump ? "before this" : "through the block"));
                }
            }

            /** The first task whose block can still be open. All before it have ended. */
            std::size_t
            getFirstOpen () const
            {
                return m_groups.empty () ? m_tasks.size () : m_groups.front ().firstTask;
            }

            /** Notes that an exception can come from a place, and where it can go from there. */
            void
            addThrow (const Node* node)
            {
                std::vector<Thrown> thrown;
                const Symbol* source = getThrowing (node);
                if (node->kind == NodeKind::Throw && !node->isRethrown)
                {
                    thrown.push_back (Thrown{node->firstChild->type->symbol, false, {}});
                }
                else if (node->kind == NodeKind::Throw)
                {
                    source = node->firstChild->symbol; // what was caught
                }
                if (source != nullptr)
                {
                    for (const auto& [exception, way] : source->exceptions)
                    {
                        thrown.push_back (exception);
                    }
                }
                std::set<const Node*> handlers;
                for (auto block = m_openBlocks.rbegin (); block != m_openBlocks.rend (); ++block)
                {
                    for (const Node* handler = (*block)->firstChild->next; handler != nullptr;
                         handler = handler->next)
                    {
                        if (handler->kind != NodeKind::Catch)
                        {
                            continue;
                        }
                        std::vector<Thrown> rest;
                        for (const Thrown& exception : thrown)
                        {
                            const Symbol* caught = handler->firstChild->symbol;
                            if (getCaught (exception, caught))
                            {
                                handlers.insert (handler);
                            }
                            if (auto other = getUncaught (exception, caught))
                            {
                                rest.push_back (*other);
                            }
                        }
                        thrown = rest;
                    }
                }
                if (!handlers.empty ())
                {
                    Throw place{++m_position, {}, {}};
                    const Event event{node, {}, m_position, false, m_branches, {}};
                    for (std::size_t i = getFirstOpen (); i < m_tasks.size (); ++i)
                    {
                        const Task& task = m_tasks[i];
                        const bool isApart = areApart (event.branches, task.branches);
                        const bool isLeftOut =
                            std::any_of (task.leftOut.begin (), task.leftOut.end (),
                                         [&] (const Branches& handler)
                                         { return startsWith (m_branches, handler); });
                        if (isApart || hasEnded (task, event, false))
                        {
                            place.ended.insert (i);
                        }
                        // when its name ends, somebody has its exception, or it is left out
                        if (!isLeftOut &&
                            (isApart || !task.isNamed || hasEnded (task, event, true)))
                        {
                            place.taken.insert (i);
                        }
                    }
                    for (const Node* handler : handlers)
                    {
                        m_throws[handler].push_back (place);
                    }
                }
            }

            /** The 'get ()' that is the whole next statement, or its value. */
            static const Node*
            findNextGet (const Node* statement)
            {
                while (statement != nullptr && (statement->kind == NodeKind::Block ||
                                                statement->kind == NodeKind::Annotations))
                {
                    // the first part of a 'transaction' is a block of its own
                    statement = statement->kind == NodeKind::Block ? statement->firstChild
                                                                   : statement->next;
                }
                // finding the place for the value can only fail if it is more than a name
                const bool isAssigned = statement != nullptr &&
                                        statement->kind == NodeKind::Assign &&
                                        statement->firstChild->kind == NodeKind::Name;
                if (statement == nullptr || (statement->kind != NodeKind::Let &&
                                             statement->kind != NodeKind::CallStatement &&
                                             statement->kind != NodeKind::Return && !isAssigned))
                {
                    return nullptr;
                }
                const Node* value = statement->lastChild;
                return value != nullptr && isLast (value) ? value : nullptr;
            }

            /**
             * Whether a task has ended on each way to a 'catch' for exceptions.
             *
             * @param   from
             *          the position after which something can lead to it
             * @param   isTaken
             *          whether it has to be with a 'get ()', see hasEnded
             */
            bool
            hasEndedBefore (std::size_t task, const Node* handler, int from, bool isTaken) const
            {
                const auto places = m_throws.find (handler);
                return places == m_throws.end () ||
                       std::all_of (places->second.begin (), places->second.end (),
                                    [&] (const Throw& place)
                                    {
                                        return place.position <= from ||
                                               (isTaken ? place.taken : place.ended).count (task) !=
                                                   0;
                                    });
            }

            /**
             * At the start of a 'catch': a task has ended if it has at each place from which an
             * exception gets here, where its own 'get ()' can be one. An error can come from
             * anywhere, so for a 'catch' that gets errors nothing at all can come before that.
             *
             * @param   begin
             *          the position of the block
             * @param   region
             *          that of the block
             */
            void
            passException (const Node* node, const Node* handler, int begin, std::size_t region)
            {
                const Node* get = findNextGet (node->firstChild->firstChild);
                std::vector<std::size_t> regions = m_openRegions;
                regions.push_back (region);
                Branches branches = m_branches;
                branches.pop_back (); // that of the 'catch'
                for (std::size_t i = getFirstOpen (); i < m_tasks.size (); ++i)
                {
                    Task& task = m_tasks[i];
                    const int first = std::max (begin, task.position);
                    const bool isWaited = get != nullptr && get->kind == NodeKind::Get;
                    const bool isFirst = std::any_of (task.ends.begin (), task.ends.end (),
                                                      [&] (const End& end)
                                                      {
                                                          return end.node == get &&
                                                                 end.regions == regions &&
                                                                 end.branches == branches;
                                                      });
                    const bool isForErrors = catchesErrors (handler);
                    const bool isOver = isForErrors ? isFirst && isWaited
                                                    : hasEndedBefore (i, handler, first, false);
                    const bool isTaken =
                        isFirst || (!isForErrors && hasEndedBefore (i, handler, first, true));
                    if (isOver || isTaken)
                    {
                        addEnd (task, handler, isTaken, isOver);
                    }
                    const bool isInCatch = task.branches.size () > branches.size () &&
                                           task.branches[branches.size ()].first == node;
                    if (task.position > begin && task.end == 0 && !isInCatch)
                    {
                        requireGetBefore (i, handler);
                    }
                }
            }

            /**
             * Whether a piece of code can be left without an exception or an error.
             *
             * @param   isInLoop
             *          whether a loop in it is around this, so that a jump stays inside
             * @param   isInSwitch
             *          whether a 'switch' in it is, which only a 'break' is for
             */
            static bool
            hasOtherExit (const Node* node, bool isInLoop = false, bool isInSwitch = false)
            {
                if (node->kind == NodeKind::Return ||
                    (node->kind == NodeKind::Continue && !isInLoop) ||
                    (node->kind == NodeKind::Break && !isInLoop && !isInSwitch))
                {
                    return true;
                }
                isInLoop = isInLoop || node->kind == NodeKind::For ||
                           node->kind == NodeKind::Count || node->kind == NodeKind::While;
                isInSwitch = isInSwitch || node->kind == NodeKind::Switch;
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    if (hasOtherExit (child, isInLoop, isInSwitch))
                    {
                        return true;
                    }
                }
                return false;
            }

            /**
             * Checks that a 'catch' does not go on in the 'tasks' block although it has left out
             * the 'get ()' of a task that was started in its block and can throw.
             */
            void
            requireGetBefore (std::size_t number, const Node* handler)
            {
                Task& task = m_tasks[number];
                if (task.symbol == nullptr || task.start->symbol->exceptions.empty ())
                {
                    return;
                }
                const Node* get = findNextGet (task.symbol->node->next);
                const bool isTaken = catchesErrors (handler)
                                         ? std::any_of (task.ends.begin (), task.ends.end (),
                                                        [&] (const End& end)
                                                        {
                                                            return end.isTaken && end.node == get &&
                                                                   end.regions == task.regions &&
                                                                   end.branches == task.branches;
                                                        })
                                         : hasEndedBefore (number, handler, task.position, true);
                if (!isTaken && handler->alwaysLeaves && !hasOtherExit (handler))
                {
                    task.leftOut.push_back (m_branches); // what it throws counts, if it gets out
                }
                else if (!isTaken)
                {
                    report (handler->firstChild, "lost-exception",
                            "'" + task.start->symbol->name +
                                "' can throw, and nobody would get that exception if this 'catch' "
                                "gets something else first; call '" +
                                task.symbol->name +
                                ".get ()' before anything else can fail, or put the whole 'tasks' "
                                "block into the 'try'");
                }
            }

            /** Whether it is the one 'get ()' or 'stop ()' of a task. */
            static bool
            isLast (const Node* node)
            {
                return node->kind == NodeKind::Get || node->kind == NodeKind::Stop;
            }

            /** Checks that no way through the code takes the result of a task twice. */
            void
            checkGets ()
            {
                for (const Task& task : m_tasks)
                {
                    for (std::size_t i = 0; i < task.ends.size (); ++i)
                    {
                        for (std::size_t j = 0; j < i; ++j)
                        {
                            if (isLast (task.ends[i].node) && isLast (task.ends[j].node) &&
                                !task.ends[j].isReturn &&
                                !areApart (task.ends[i].branches, task.ends[j].branches))
                            {
                                const bool isStop = task.ends[j].node->kind == NodeKind::Stop;
                                report (task.ends[i].node, "wrong-task",
                                        "'" + task.symbol->name +
                                            (isStop ? ".stop ()' is above already, so nobody can "
                                                      "ask for the result or stop it again"
                                             : task.ends[i].node->kind == NodeKind::Stop
                                                 ? ".get ()' is above already, so the task has "
                                                   "ended and cannot be stopped"
                                                 : ".get ()' is above already, and each "
                                                   "task has only one; give the result "
                                                   "a name"));
                            }
                        }
                    }
                }
            }

            template <class T>
            static bool
            startsWith (const std::vector<T>& branches, const std::vector<T>& first)
            {
                return first.size () <= branches.size () &&
                       std::equal (first.begin (), first.end (), branches.begin ());
            }

            /** Whether a task can still run at a position. */
            bool
            isRunning (const Task& task, const Event& event) const
            {
                if (event.position > task.end)
                {
                    return false;
                }
                // the one of the round before is another task, also after the 'get ()' of this
                // round
                const bool isEarlier =
                    task.round != 0 && event.position >= task.round &&
                    event.position <= m_loops[task.loop].end &&
                    (task.isRepeated ||
                     std::none_of (task.ends.begin (), task.ends.end (),
                                   [&] (const End& end)
                                   {
                                       return startsWith (task.branches, end.branches) &&
                                              end.isOver && end.regions == task.regions &&
                                              !canSkip (task, end);
                                   }));
                if (isEarlier || event.position < task.position ||
                    areApart (event.branches, task.branches))
                {
                    return isEarlier;
                }
                return !hasEnded (task, event, false);
            }

            /**
             * Whether a task of this round has ended for certain.
             *
             * @param   isTaken
             *          whether nobody can miss its exception instead, since there was a 'get ()' or
             * a 'stop ()'. A block that only waits for the task drops it.
             */
            bool
            hasEnded (const Task& task, const Event& event, bool isTaken) const
            {
                for (const End& end : task.ends)
                {
                    bool isCertain = (isTaken ? end.isTaken : end.isOver) &&
                                     end.position < event.position &&
                                     startsWith (event.branches, end.branches);
                    for (std::size_t region : end.regions)
                    {
                        // one that is still open has no end yet
                        isCertain = isCertain && (m_regions[region].end == 0 ||
                                                  event.position <= m_regions[region].end);
                    }
                    if (isCertain)
                    {
                        return true;
                    }
                }
                return false;
            }

            bool
            checkTasksAt (const Event& event)
            {
                for (const Task& task : m_tasks)
                {
                    for (const Reference& reference : task.references)
                    {
                        if (!(event.isChange || reference.canChange) ||
                            !reference.path.overlaps (event.path) || !isRunning (task, event))
                        {
                            continue;
                        }
                        const std::string who = task.symbol == nullptr
                                                    ? "a task without a name"
                                                    : "the task '" + task.symbol->name + "'";
                        report (event.node, "still-used",
                                describe (event.path) +
                                    (reference.canChange ? " cannot be used here, since " + who +
                                                               " can change it until its end"
                                                         : " cannot change here, since " + who +
                                                               " uses it until its end"));
                        return true;
                    }
                }
                return false;
            }

            /** Whether an 'else' never comes to its end, which can be an 'if' again. */
            static bool
            leaves (const Node* part)
            {
                if (part->kind != NodeKind::If)
                {
                    return isLeft (part);
                }
                const Node* first = part->firstChild->next;
                return isLeft (first) && first->next != nullptr && leaves (first->next);
            }

            void
            visitIf (const Node* node)
            {
                const Node* body = node->firstChild->next;
                visit (node->firstChild);
                m_branches.emplace_back (node, 0);
                const int position = m_position;
                visit (body);
                endWith (body, position);
                m_branches.back ().second = 1;
                if (body->next != nullptr)
                {
                    if (body->next->kind == NodeKind::If)
                    {
                        checkStatement (body->next);
                    }
                    const int start = m_position;
                    visit (body->next);
                    endWith (body->next, start);
                }
                m_branches.pop_back ();
                joinWays (node, isLeft (body), body->next != nullptr && leaves (body->next));
            }

            void
            visitSwitch (const Node* node)
            {
                visit (node->firstChild);
                m_openSwitches.push_back (m_openLoops.size ());
                const int target = ++m_targets;
                const int begin = ++m_position;
                m_openTargets.push_back (Target{target, false, m_depth});
                std::vector<std::pair<std::size_t, int>> parts;
                int number = 0;
                for (const Node* part = node->firstChild->next; part != nullptr; part = part->next)
                {
                    // a part that goes on into the next one is not an alternative to it
                    m_branches.emplace_back (node, number);
                    std::size_t region = openRegion (); // the switch can begin at a later part
                    visit (part->lastChild);
                    closeRegion (region);
                    m_branches.pop_back ();
                    parts.emplace_back (region, number);
                    number += isLeft (part->lastChild);
                }
                m_openSwitches.pop_back ();
                m_openTargets.pop_back ();
                for (const auto& [region, part] : parts)
                {
                    Branches branches = m_branches;
                    branches.emplace_back (node, part);
                    passEnds (begin, target, region, branches);
                }
            }

            /** What refers to an object that goes to another owner refers to the old place. */
            void
            handOver (const Node* node)
            {
                for (const Node* name : getHandedOver (node))
                {
                    change (name);
                }
                if (node->kind != NodeKind::Let || !node->lastChild->isWhole)
                {
                    return;
                }
                // a constructor moves its fields into the object
                for (const Node* argument = node->lastChild->firstChild->next; argument != nullptr;
                     argument = argument->next)
                {
                    const Node* field = valueOf (argument);
                    if (field->isMovedOut && !isPlain (field->type))
                    {
                        change (field);
                    }
                }
            }

            // a 'finally' block runs after the result is made and before the caller gets it
            void
            visitTry (const Node* node)
            {
                std::size_t returned = m_returned.size ();
                int number = 0;
                const bool hasTasks = isTasks (node);
                if (hasTasks)
                {
                    m_groups.push_back (
                        Group{m_tasks.size (), m_openLoops.size (), m_writtenTries});
                }
                m_writtenTries += hasTasks ? 0 : 1;
                m_openTries.push_back (m_openLoops.size ());
                const std::size_t body = m_regions.size ();
                const int begin = ++m_position;
                for (const Node* child = node->firstChild; child != nullptr; child = child->next)
                {
                    std::size_t first = m_names.size ();
                    if (child->kind == NodeKind::Finally)
                    {
                        for (std::size_t i = returned; i < m_returned.size (); ++i)
                        {
                            m_names.push_back (Name{nullptr, m_returned[i], ++m_position, 0});
                        }
                    }
                    std::size_t last = m_names.size ();
                    // only one 'catch' runs, but all of them come after the block
                    bool isCatch = child->kind == NodeKind::Catch;
                    if (isCatch)
                    {
                        m_branches.emplace_back (node, ++number);
                        passException (node, child, begin, body);
                    }
                    if (child == node->firstChild)
                    {
                        const Node* next = child->next;
                        std::size_t region =
                            openRegion (next != nullptr && next->kind == NodeKind::Catch);
                        m_openBlocks.push_back (node);
                        visit (child);
                        m_openBlocks.pop_back ();
                        closeRegion (region);
                    }
                    else
                    {
                        visit (child);
                    }
                    if (isCatch)
                    {
                        m_branches.pop_back ();
                    }
                    for (std::size_t i = first; i < last; ++i)
                    {
                        m_names[i].end = m_position;
                    }
                }
                m_openTries.pop_back ();
                m_writtenTries -= hasTasks ? 0 : 1;
                passTry (node, body);
                passCatches (node);
                if (hasTasks)
                {
                    ++m_position;
                    for (std::size_t i = m_groups.back ().firstTask; i < m_tasks.size (); ++i)
                    {
                        // those of a block in this one have ended there
                        m_tasks[i].end = m_tasks[i].end == 0 ? m_position : m_tasks[i].end;
                    }
                    m_groups.pop_back ();
                }
            }

            void
            visitFor (const Node* node)
            {
                const Node* values = node->firstChild->next;
                bool canChange = node->symbol->isMutable;
                visit (values);
                if (canChange)
                {
                    change (values);
                }
                std::size_t number = m_names.size ();
                m_names.push_back (Name{node->symbol,
                                        getRoot (values) != nullptr ? referTo (values, canChange)
                                                                    : findReferences (values),
                                        ++m_position, 0});
                visitLoop (values->next);
                m_names[number].end = m_position;
            }

            void
            use (const Node* name, const Symbol* field)
            {
                if (name->symbol == nullptr || name->symbol->kind != SymbolKind::Variable)
                {
                    return;
                }
                ++m_position;
                m_uses[name->symbol].push_back (Use{m_position, m_branches});
                m_events.push_back (
                    Event{name, {name->symbol, field}, m_position, false, m_branches, m_left});
            }

            void
            change (const Node* place)
            {
                const Node* root = getRoot (place);
                if (root != nullptr)
                {
                    change (place, makePath (place));
                }
            }

            void
            change (const Node* place, Path path)
            {
                m_events.push_back (Event{place, path, ++m_position, true, m_branches, m_left});
            }

            void
            addName (const Node* node)
            {
                const Symbol* symbol = node->symbol;
                References references =
                    symbol->source != nullptr ? referTo (symbol->source, false) : References ();
                if (holdsReferences (symbol->type))
                {
                    add (references, findReferences (node->lastChild));
                }
                if (node->lastChild->kind == NodeKind::Locked)
                {
                    add (references, referTo (node->lastChild->firstChild, false));
                }
                if (!references.empty ())
                {
                    m_names.push_back (Name{symbol, references, ++m_position, 0});
                }
            }

            void
            visitCall (const Node* node)
            {
                const Symbol* symbol = node->symbol;
                const Node* first = node->firstChild->next;
                for (const Node* child = first; child != nullptr; child = child->next)
                {
                    visit (child);
                }
                if (symbol->kind == SymbolKind::Builtin)
                {
                    if (getChangedArray (node) != nullptr)
                    {
                        change (first);
                    }
                    return;
                }
                // all of them are still needed when the function runs
                for (const Node* child = first; child != nullptr; child = child->next)
                {
                    const Node* root = getRoot (valueOf (child));
                    bool isCopied = isPlain (valueOf (child)->type) && !valueOf (child)->isMarked;
                    if (root != nullptr && !isCopied)
                    {
                        m_uses[root->symbol].push_back (Use{++m_position, m_branches});
                    }
                }
                checkArguments (node);
                if (symbol->kind == SymbolKind::Function)
                {
                    checkSingletons (node);
                }
                run (node);
            }

            /** Adds what a call does, or making a singleton at the first use of its name. */
            void
            run (const Node* node)
            {
                if (const Symbol* called = getCalled (node))
                {
                    for (const Symbol* singleton : called->singletons)
                    {
                        m_events.push_back (Event{
                            node, {singleton, nullptr}, ++m_position, false, m_branches, m_left});
                    }
                }
                if (const Node* context =
                        node->kind == NodeKind::Annotation ? getNamedContext (node) : nullptr)
                {
                    change (context); // a task can have it
                }
                if (node->kind == NodeKind::Call && findContextPart (node) == node)
                {
                    if (node->symbol->isMutable)
                    {
                        change (node); // and nothing else in the context
                    }
                    return;
                }
                Changes changes;
                collectOwnChanges (node, changes);
                for (const auto& [variable, change] : changes)
                {
                    if (change.isWhole)
                    {
                        this->change (node, {variable, nullptr});
                    }
                    for (const auto& [field, extent] : change.fields)
                    {
                        (void)extent;
                        this->change (node, {variable, field});
                    }
                }
            }

            ////////////////////////////////////////////////////////////////////
            // Checks
            ////////////////////////////////////////////////////////////////////

            /** Checks that nothing else in a statement uses what it hands out a part of. */
            void
            checkStatement (const Node* node)
            {
                if (node->kind == NodeKind::Block)
                {
                    return; // visitBlock () checks each statement in it
                }
                const std::vector<const Node*> places = findPlacesIn (node);
                for (const Node* place : places)
                {
                    for (const Node* other : places)
                    {
                        const Node* root = getRoot (other);
                        if (isHandedOut (other) && place != other &&
                            getRoot (place)->symbol == root->symbol && !isApart (other, place))
                        {
                            std::string variable = "'" + root->symbol->name + "'";
                            report (getRoot (place), "still-used",
                                    "a part of " + variable +
                                        " that can change is used in this statement, so nothing "
                                        "else in it can use " +
                                        variable);
                            return;
                        }
                    }
                }
            }

            // what a function changes must not be reachable through another argument
            void
            checkArguments (const Node* node)
            {
                struct Argument
                {
                    const Node* node;
                    References references;
                    bool isPlace;
                };
                bool isClass = node->symbol->kind == SymbolKind::Class;
                std::vector<Argument> arguments;
                const Node* child = node->firstChild->next;
                for (const Symbol* parameter :
                     isClass ? node->symbol->fields : node->symbol->parameters)
                {
                    const Node* value = valueOf (child);
                    bool canChange = parameter->isMutable && (!isClass || parameter->isReference);
                    bool isPlace = getRoot (value) != nullptr;
                    if (canChange || !isPlain (value->type))
                    {
                        arguments.push_back (Argument{
                            value, isPlace ? referTo (value, canChange) : findReferences (value),
                            isPlace});
                    }
                    if (!isClass)
                    {
                        requireName (node, value, parameter);
                        requireNoSlice (node, value, parameter);
                    }
                    child = child->next;
                }
                for (std::size_t i = 0; i < arguments.size (); ++i)
                {
                    for (std::size_t j = i + 1; j < arguments.size (); ++j)
                    {
                        const Argument& a = arguments[i];
                        const Argument& b = arguments[j];
                        for (std::size_t k = 0; k < a.references.size () * b.references.size ();
                             ++k)
                        {
                            std::size_t m = k / b.references.size ();
                            std::size_t n = k % b.references.size ();
                            const Reference& left = a.references[m];
                            const Reference& right = b.references[n];
                            // the checker of types compares the places that a function gets
                            bool areBothPlaces =
                                !isClass && a.isPlace && b.isPlace && m == 0 && n == 0;
                            if (!areBothPlaces && (left.canChange || right.canChange) &&
                                left.path.overlaps (right.path))
                            {
                                report (b.node, "still-used",
                                        "this and another argument both refer to " +
                                            describe (left.path) + ", which can change here");
                                return;
                            }
                        }
                    }
                }
            }

            /** Checks that a function gets no part of a singleton that it finds by itself too. */
            void
            checkSingletons (const Node* call)
            {
                const Symbol* function = call->symbol;
                const Changes& changes = function->facts.changes;
                const Node* child = call->firstChild->next;
                for (const Symbol* parameter : function->parameters)
                {
                    const Node* value = valueOf (child);
                    child = child->next;
                    if (!parameter->isMutable && isPlain (value->type))
                    {
                        continue; // a copy
                    }
                    bool isPlace = getRoot (value) != nullptr;
                    for (const Reference& reference :
                         isPlace ? referTo (value, parameter->isMutable) : findReferences (value))
                    {
                        const Symbol* singleton = reference.path.variable;
                        bool canChange = changes.count (singleton) != 0;
                        if (function->singletons.count (singleton) != 0 &&
                            (canChange || reference.canChange))
                        {
                            report (value, "still-used",
                                    "this is a part of '" + singleton->name + "', which '" +
                                        function->name + "' also " +
                                        (canChange ? "changes" : "uses") + " by itself");
                            return;
                        }
                    }
                }
            }

            /** Checks that no result keeps a part of an array, which does not keep the array. */
            void
            requireNoSlice (const Node* call, const Node* value, const Symbol* parameter)
            {
                if (holdsSlices (call->symbol->type) && findSlice (value) != nullptr &&
                    call->symbol->facts.resultOrigins.count (parameter) != 0)
                {
                    report (value, "lives-longer",
                            "the result of '" + call->symbol->name +
                                "' can keep this part of an array, made with 'slice', which "
                                "does not keep the array; use 'copy'");
                }
            }

            /** Checks that a result does not refer to an argument that is gone after the call. */
            void
            requireName (const Node* call, const Node* value, const Symbol* parameter)
            {
                if (holdsReferences (call->symbol->type) && isHandedOut (value) &&
                    call->symbol->facts.resultOrigins.count (parameter) != 0)
                {
                    report (value, "still-used",
                            "a part that a function hands out so that it can change is only "
                            "used in this statement, but the result of '" +
                                call->symbol->name + "' refers to it");
                    return;
                }
                bool isReferring =
                    call->symbol->isReference || holdsReferences (call->symbol->type);
                if (!isReferring || isPlain (parameter->type) ||
                    call->symbol->facts.resultOrigins.count (parameter) == 0)
                {
                    return;
                }
                if (getRoot (value) == nullptr || !isA (value->type, parameter->type))
                {
                    report (value, "lives-longer",
                            "the result of '" + call->symbol->name +
                                "' refers to this "
                                "value, which is gone after this line; give it a name first");
                }
            }

            void
            checkReturn (const Node* node)
            {
                if (m_function->isReference && node->firstChild != nullptr)
                {
                    m_returned.push_back (referTo (node->firstChild, m_function->isMutable));
                    return;
                }
                if (node->firstChild == nullptr || !holdsReferences (m_function->type))
                {
                    return;
                }
                m_returned.push_back (findReferences (node->firstChild));
                for (const Reference& reference : m_returned.back ())
                {
                    const Symbol* variable = reference.path.variable;
                    if (variable->maker != nullptr)
                    {
                        report (node->firstChild, "lives-longer",
                                "this refers to the singleton '" + variable->name +
                                    "', which the caller would not see");
                        return;
                    }
                    // what another name stands for is in the list too
                    if (!variable->isParameter && variable->source == nullptr)
                    {
                        report (node->firstChild, "lives-longer",
                                "this refers to '" + variable->name +
                                    "', which is gone when the function returns");
                        return;
                    }
                }
            }

            /** Whether two pieces of code are on different sides of an 'if'. */
            static bool
            areApart (const Branches& left, const Branches& right)
            {
                for (std::size_t i = 0; i < left.size () && i < right.size (); ++i)
                {
                    if (left[i] != right[i])
                    {
                        return left[i].first == right[i].first;
                    }
                }
                return false;
            }

            /** Whether a name can still be used after a position. */
            bool
            isNeeded (const Name& name, const Event& event) const
            {
                int position = event.position;
                if (name.end != 0)
                {
                    return position <= name.end;
                }
                auto uses = m_uses.find (name.symbol);
                if (uses == m_uses.end ())
                {
                    return false;
                }
                for (const auto& [use, itsBranches] : uses->second)
                {
                    if (use > position && !areApart (event.branches, itsBranches))
                    {
                        return true;
                    }
                    for (std::size_t i = 0; i < m_loops.size (); ++i)
                    {
                        const Loop& loop = m_loops[i];
                        // the next round comes to the use again
                        if (event.left.count (i) == 0 && name.position < loop.begin &&
                            loop.begin <= position && position <= loop.end && loop.begin <= use &&
                            use <= loop.end)
                        {
                            return true;
                        }
                    }
                }
                return false;
            }

            void
            checkEvent (const Event& event)
            {
                if (checkTasksAt (event))
                {
                    return;
                }
                for (const Name& name : m_names)
                {
                    if (name.position > event.position || name.symbol == event.path.variable)
                    {
                        continue;
                    }
                    for (const Reference& reference : name.references)
                    {
                        if (!(event.isChange || reference.canChange) ||
                            !reference.path.overlaps (event.path) || !isNeeded (name, event))
                        {
                            continue;
                        }
                        std::string what = describe (event.path);
                        if (name.symbol != nullptr && name.symbol->node->kind == NodeKind::Let &&
                            name.symbol->node->lastChild->kind == NodeKind::Locked)
                        {
                            report (event.node, "still-used",
                                    what + " cannot change here, since this block has "
                                           "the lock of something in it");
                            continue;
                        }
                        // the iterator of a loop, which has a name that nobody can write
                        std::size_t end = name.symbol == nullptr ? std::string::npos
                                                                 : name.symbol->name.find ('_');
                        if (end != std::string::npos)
                        {
                            std::string loop = " here, since the loop with '" +
                                               name.symbol->name.substr (end + 1) + "' ";
                            report (event.node, "still-used",
                                    what + (reference.canChange
                                                ? " cannot be used" + loop + "can change it"
                                                : " cannot change" + loop + "goes through it"));
                            continue;
                        }
                        std::string who =
                            name.symbol == nullptr ? "the result" : "'" + name.symbol->name + "'";
                        if (event.node->isMovedOut)
                        {
                            report (event.node, "still-used",
                                    "all fields have a value here, so they move into the object, "
                                    "but " +
                                        who + " refers to " + what +
                                        " and is still needed; get it again after this");
                            return;
                        }
                        report (event.node, "still-used",
                                reference.canChange ? what + " cannot be used here, since " + who +
                                                          " can change it and is still needed"
                                                    : what + " cannot change here, since " + who +
                                                          " refers to it and is still needed");
                        return;
                    }
                }
            }
        };
    }

    void
    checkReferences (Program& program)
    {
        for (const Symbol* function : program.functions)
        {
            if (isInvariant (function) &&
                (function->facts.looksAround || function->facts.mayNotEnd))
            {
                program.diagnostics.push_back (
                    diagnose (function->node, "wrong-contract",
                              function->facts.looksAround
                                  ? "an invariant can only depend on the object, and this "
                                    "depends on more"
                                  : "an invariant has to come to an end, and this one may "
                                    "need itself or run forever"));
            }
            ReferenceChecker (program, function).check ();
        }
    }
}
