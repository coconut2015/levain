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

/**
 * @file
 * What the C++ that levain generates needs at run time.
 *
 * Memory comes from CookMem contexts. A thread has a current context; an @context block puts a new
 * one in its place and releases it at the end, all at once.
 */

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cookmem_mt.h>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <functional>
#include <initializer_list>
#include <levain_float.hpp>
#include <levain_trace.hpp>
#include <limits>
#include <list>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <pthread.h>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

// Of a function that only one C++ file knows. GCC writes the whole name of a function for debuggers
// only if it is not 'static', so 'levain' leaves that out where it tells GCC the same with an
// option.
#ifndef LV_STATIC
#define LV_STATIC static
#endif

namespace lv
{
    /** The Levain file of a program that is only one, for messages. */
    extern const char* const fileName;

    /** A line of a file. A program that is only one file just has the number. */
    struct Place
    {
        constexpr Place (int line, const char* file = nullptr)
            : line (line)
            , file (file)
        {
        }

        const char*
        getFile () const
        {
            return file == nullptr ? fileName : file;
        }

        int line;
        const char* file;
    };

    ////////////////////////////////////////////////////////////////////////////
    // Errors
    ////////////////////////////////////////////////////////////////////////////

    /** Unwinds the task after an error, up to a 'catch' for errors or to the end of the program. */
    struct Unwind
    {
        const char* message = "";
        std::string detail = {}; // comes after the message, if there is one
        const char* file = "";
        int line = 0;
        std::shared_ptr<const Trace> trace = nullptr; // only if somebody can ask for it later
        const char* name = "";                        // of its class, with the module
        int number = 0;                               // the kind of its class
    };

    // Each check makes one of these. They are the classes of the module 'system' with these names.

    struct CheckError : Unwind
    {
        static constexpr const char* fullName = "system:CheckError";
        static constexpr int kind = 0;
    };

    struct ContractError : Unwind
    {
        static constexpr const char* fullName = "system:ContractError";
        static constexpr int kind = 1;
    };

    struct IndexError : Unwind
    {
        static constexpr const char* fullName = "system:IndexError";
        static constexpr int kind = 2;
    };

    struct ArithmeticError : Unwind
    {
        static constexpr const char* fullName = "system:ArithmeticError";
        static constexpr int kind = 3;
    };

    struct BrokenObjectError : Unwind
    {
        static constexpr const char* fullName = "system:BrokenObjectError";
        static constexpr int kind = 4;
    };

    struct OutOfMemoryError : Unwind
    {
        static constexpr const char* fullName = "system:OutOfMemoryError";
        static constexpr int kind = 5;
    };

    /** The time of a 'tasks' block is over. The block around it makes an exception of this. */
    struct TimeoutError : Unwind
    {
        static constexpr const char* fullName = "system:TimeoutError";
        static constexpr int kind = 6;
    };

    /**
     * Stops a task, or the block of 'tasks', at a place where it waits. It is no error for the
     * program, but leaves objects as one does, and no 'catch' of the program gets it.
     */
    struct Stop : Unwind
    {
    };

    /** Who gets to know what an error says. */
    enum class Report
    {
        Print,  // the one who runs the program
        Keep,   // the one who catches it
        Defer,  // the one who waits for the task, if nobody catches it there
        Nobody, // that there was one is enough
    };

    typedef std::array<Report, 7> Reports; // for each kind

    /** What is known about errors in some code, and the stop that was on its way at its start. */
    struct Reporting
    {
        Reports kinds = {}; // print all
        std::size_t stop = 0;
    };

    inline Reporting&
    reporting ()
    {
        thread_local Reporting current;
        return current;
    }

    /** The stop that is on its way in this thread. Each has a number of its own. */
    struct Stopping
    {
        std::size_t stop = 0;
        Reports outside = {}; // who gets to know of errors where it goes to
    };

    inline Stopping&
    stopping ()
    {
        thread_local Stopping current;
        return current;
    }

    /**
     * Who gets to know of errors here. Whoever wanted to catch some does not get them any more once
     * a stop has passed by.
     */
    inline const Reports&
    reports ()
    {
        const Reporting& current = reporting ();
        return current.stop == stopping ().stop ? current.kinds : stopping ().outside;
    }

    inline void
    setReports (const Reports& kinds)
    {
        reporting () = {kinds, stopping ().stop};
    }

    /**
     * Whether a stop came by in the block of a 'try', so its 'catch' gets nothing.
     *
     * @param   before
     *          the number of the one that was on its way at the start of the block
     */
    inline bool
    isPassedByStop (std::size_t before)
    {
        return stopping ().stop != before;
    }

    typedef std::list<std::exception_ptr> Errors;

    /** The errors of this task that 'Report::Print' would have written. */
    inline Errors*&
    deferredErrors ()
    {
        thread_local Errors* errors = nullptr;
        return errors;
    }

    /** Lets the errors of a block write nothing, since somebody catches them. */
    class QuietScope
    {
    public:
        /** For errors of all kinds. */
        explicit QuietScope (Report current)
            : m_before (reporting ())
        {
            Reports kinds;
            kinds.fill (current);
            setReports (kinds);
        }

        /** Only for one kind. The others go on, so somebody else has to know what they say. */
        QuietScope (Report current, int kind)
            : m_before (reporting ())
        {
            Reports kinds = reports ();
            kinds[std::size_t (kind)] = current;
            setReports (kinds);
        }

        QuietScope (const QuietScope&) = delete;
        QuietScope& operator= (const QuietScope&) = delete;

        ~QuietScope ()
        {
            reporting () = m_before;
        }

    private:
        Reporting m_before;
    };

    /** Where the copy is that is made just now, since what it calls does not know that. */
    inline Place&
    placeOfCopy ()
    {
        thread_local Place place (0);
        return place;
    }

    /**
     * Whether a copy keeps the room that arrays have for more elements. That of a PublishedContext
     * does, since it takes the place of what it is a copy of.
     */
    inline bool&
    keepsRoom ()
    {
        thread_local bool isKept = false;
        return isKept;
    }

    /** Needs no memory, since there can be none left. */
    inline void
    printError (const char* file, int line, const char* message, const std::string& detail)
    {
        std::fflush (stdout);
        std::fprintf (stderr, "%s:%d: error: %s", file, line, message);
        if (!detail.empty ())
        {
            std::fputs (": ", stderr);
            std::fwrite (detail.data (), 1, detail.size (), stderr);
        }
        std::fputc ('\n', stderr);
    }

    inline void
    printError (const Unwind& error)
    {
        printError (error.file, error.line, error.message, error.detail);
        if (error.trace != nullptr)
        {
            printTrace (*error.trace);
        }
    }

    /**
     * Unwinds the task. The detail is only made if somebody reads it. If there is no memory for it,
     * the error goes on without.
     */
    template <class Kind, class Detail>
    [[noreturn]] void
    unwind (Place line, const char* message, Detail getDetail)
    {
        const Report report = reports ()[std::size_t (Kind::kind)];
        line = line.line == 0 ? placeOfCopy () : line;
        std::string detail;
        if (report != Report::Nobody)
        {
            try
            {
                detail = getDetail ();
            }
            catch (const std::bad_alloc&)
            {
                detail.clear ();
            }
        }
        if (report == Report::Print)
        {
            printError (line.getFile (), line.line, message, detail);
            if (TraceSetting::get ().hasErrors ())
            {
                Trace trace;
                collect (trace);
                printTrace (trace);
            }
        }
        std::shared_ptr<const Trace> trace;
        if ((report == Report::Keep || report == Report::Defer) &&
            TraceSetting::get ().hasErrors ())
        {
            trace = keepTrace ();
        }
        Kind error{{message, std::move (detail), line.getFile (), line.line, std::move (trace),
                    Kind::fullName, Kind::kind}};
        if (report == Report::Defer)
        {
            try
            {
                throw std::move (error); // a copy would need memory
            }
            catch (...)
            {
                try
                {
                    deferredErrors ()->push_back (std::current_exception ());
                }
                catch (const std::bad_alloc&)
                {
                    // the one that ends the task is added there, without new memory
                }
                throw;
            }
        }
        throw error;
    }

    template <class Kind>
    [[noreturn]] void
    error (Place line, const char* message, const char* detail = nullptr)
    {
        unwind<Kind> (line, message, [&] { return std::string (detail == nullptr ? "" : detail); });
    }

    template <class Kind>
    void
    check (bool condition, Place line, const char* contract)
    {
        if (!condition)
        {
            error<Kind> (line, "this does not hold", contract);
        }
    }

    /** An error for the one who catches it, who can ask for its trace. */
    template <class T>
    T
    caught (T error, const Unwind& from)
    {
        error.origin = {from.name, from.file, from.line, from.trace, true};
        return error;
    }

    /**
     * An exception where it is thrown, with its trace if the setting asks for one. The names are
     * those of its class and of all that it inherits from.
     */
    template <class T>
    T
    thrown (T exception, Place place, std::initializer_list<const char*> names)
    {
        // it can be a copy of one that was thrown before
        exception.origin = {*names.begin (), place.getFile (), place.line,
                            TraceSetting::get ().hasOne (names) ? keepTrace () : nullptr};
        return exception;
    }

    /** Unwinds a test after the exception that it has to end with. */
    struct ExpectedException : Unwind
    {
    };

    /** Unwinds the task after an exception that nobody catches. */
    struct UncaughtException : Unwind
    {
    };

    [[noreturn]] inline void
    uncaught (const char* exception, Place place, const char* function, std::string_view message,
              const Trace* trace)
    {
        std::fflush (stdout);
        std::fprintf (stderr, "%s: '%s' threw '%s': ", place.getFile (), function, exception);
        std::fwrite (message.data (), 1, message.size (), stderr);
        std::fputc ('\n', stderr);
        if (trace != nullptr)
        {
            printTrace (*trace);
        }
        throw UncaughtException ();
    }

    ////////////////////////////////////////////////////////////////////////////
    // Memory
    ////////////////////////////////////////////////////////////////////////////

    /**
     * Memory that several threads can use at the same time. Most programs never need it, and it
     * takes some hundred kilobytes, so it is only made at its first use.
     */
    class SharedMemory
    {
    public:
        using Pool = cookmem::SimpleGeneralMemContext<>;

        SharedMemory () = default;
        SharedMemory (const SharedMemory&) = delete;
        SharedMemory& operator= (const SharedMemory&) = delete;

        Pool&
        get ()
        {
            Pool* pool = m_pool.load (std::memory_order_acquire);
            return pool != nullptr ? *pool : makeOnce ();
        }

        std::size_t
        getFootprint () const
        {
            const Pool* pool = m_pool.load (std::memory_order_acquire);
            return pool != nullptr ? pool->getFootprint () : 0;
        }

    private:
        std::atomic<Pool*> m_pool{nullptr};
        std::mutex m_mutex; // one thread makes it, and the others wait
        std::optional<Pool> m_made;

        Pool&
        makeOnce ()
        {
            std::lock_guard<std::mutex> lock (m_mutex);
            if (!m_made)
            {
                m_pool.store (&m_made.emplace (), std::memory_order_release);
            }
            return *m_made;
        }
    };

    /**
     * The segments that contexts have released, by their size. CookMem takes the smallest one that
     * is large enough. With a limit it must not be too large either, since a context would fail
     * then although a new segment fits.
     */
    class KeptSegments : public cookmem::PtrRBTree
    {
    public:
        /** The size that is too large for the context that is looking for one now. */
        static std::size_t&
        tooLarge ()
        {
            thread_local std::size_t size = ~std::size_t (0);
            return size;
        }

        void*
        remove (std::size_t& size)
        {
            const bool isReleased = size == 0; // it goes back to the system
            return isReleased ? cookmem::PtrRBTree::remove (size)
                              : cookmem::PtrRBTree::remove (size, tooLarge ());
        }
    };

    /** Where a context gets its segments: from those that are kept, or else from the system. */
    class Segments
    {
    public:
        using Kept = cookmem::CachedArena<cookmem::MmapArena, KeptSegments>;

        explicit Segments (Kept& kept)
            : m_kept (kept)
        {
        }

        void
        setLimit (std::size_t limit)
        {
            m_limit = limit;
        }

        /** Takes small pieces from malloc, since there can be many contexts, or little in one. */
        void
        useSmall ()
        {
            m_isSmall = true;
        }

        Kept&
        getKept () const
        {
            return m_kept;
        }

        void*
        getSegment (std::size_t& size)
        {
            void* segment = nullptr;
            if (m_isSmall)
            {
                const std::size_t most = m_limit == 0 ? SMALL_SIZE : m_limit - m_used;
                size = std::max (size, std::min (most, SMALL_SIZE));
                segment = std::malloc (size);
            }
            else if (m_limit == 0)
            {
                segment = m_kept.getSegment (size);
            }
            else
            {
                // CookMem only asks for what fits
                std::size_t& tooLarge = KeptSegments::tooLarge ();
                const std::size_t before = std::exchange (tooLarge, m_limit - m_used + 1);
                segment = m_kept.getSegment (size);
                tooLarge = before;
            }
            m_used += segment != nullptr ? size : 0;
            return segment;
        }

        bool
        freeSegment (void* segment, std::size_t size)
        {
            m_used -= size;
            if (m_isSmall)
            {
                std::free (segment);
                return true;
            }
            return m_kept.freeSegment (segment, size);
        }

        void*
        resizeSegment (void* segment, std::size_t oldSize, std::size_t newSize)
        {
            void* resized = m_isSmall ? nullptr : m_kept.resizeSegment (segment, oldSize, newSize);
            m_used += resized != nullptr ? newSize - oldSize : 0;
            return resized;
        }

        void
        releaseAll ()
        {
            m_kept.releaseAll ();
        }

    private:
        static constexpr std::size_t SMALL_SIZE = 1024;

        Kept& m_kept; // often that of the context around it
        bool m_isSmall = false;
        std::size_t m_limit = 0;
        std::size_t m_used = 0;
    };
}

namespace cookmem
{
    template <> struct ArenaTraits<lv::Segments> : ArenaTraits<lv::Segments::Kept>
    {
    };
}

namespace lv
{
    struct LinkedBase;

    /** What a context needs before CookMem can make it. */
    struct ContextParts
    {
        cookmem::MmapArena system;
        Segments::Kept kept{system};
        Segments segments;
        cookmem::NoActionMemLogger logger;

        explicit ContextParts (Segments::Kept* shared)
            : segments (shared != nullptr ? *shared : kept)
        {
        }
    };

    class Context : private ContextParts,
                    public cookmem::MemContext<Segments, cookmem::NoActionMemLogger>
    {
    public:
        Context ()
            : Context (nullptr)
        {
        }

        /** One with a name, which has nothing in common with others. */
        struct Named
        {
        };

        explicit Context (Named)
            : Context (nullptr)
        {
            segments.useSmall ();
        }

        /** With 'isSharing', both keep the segments that they release for each other. */
        Context (Context& outer, bool isSharing)
            : Context (isSharing ? &outer.segments.getKept () : nullptr)
        {
        }

        Context (const Context&) = delete;
        Context& operator= (const Context&) = delete;

        void
        setFootprintLimit (std::size_t limit)
        {
            segments.setLimit (limit);
            Base::setFootprintLimit (limit);
        }

        /** The objects to which no link leads any more. The next change of the context frees them.
         */
        LinkedBase* unlinked = nullptr;

        /** Whether the next thing that happens to it is that all of its memory is released. */
        bool isEnding = false;

#ifdef LEVAIN_CHECK_FREED
        std::atomic<std::int64_t> inUse{0}; // texts and arrays that are not freed yet
        std::set<LinkedBase*> linked;       // all objects that came with 'add'
#endif

        /** Whether several threads use it, as the one of the singletons. */
        bool
        isShared () const
        {
            return m_shared != nullptr;
        }

        void*
        allocate (std::size_t size)
        {
            constexpr std::size_t ALIGNMENT = alignof (std::max_align_t);
            return isShared () ? m_shared->get ().allocateAligned (size, ALIGNMENT)
                               : Base::allocateAligned (size, ALIGNMENT);
        }

        void*
        reallocate (void* memory, std::size_t size)
        {
            return isShared () ? m_shared->get ().reallocate (memory, size)
                               : Base::reallocate (memory, size);
        }

        void
        deallocate (void* memory)
        {
            isShared () ? m_shared->get ().deallocate (memory) : Base::deallocate (memory);
        }

        /** How much memory it has from the system. */
        std::int64_t
        getUsed () const
        {
            return std::int64_t (isShared () ? m_shared->getFootprint () : Base::getFootprint ());
        }

    protected:
        explicit Context (SharedMemory& shared)
            : Context (nullptr)
        {
            m_shared = &shared;
        }

    private:
        using Base = cookmem::MemContext<Segments, cookmem::NoActionMemLogger>;

        explicit Context (Segments::Kept* kept)
            : ContextParts (kept)
            , Base (ContextParts::segments, ContextParts::logger)
        {
        }

        SharedMemory* m_shared = nullptr; // where all of its memory comes from, or nothing
    };

    /** A context that several threads can use at the same time. All others belong to one thread. */
    class GlobalContext : private SharedMemory, public Context
    {
    public:
        GlobalContext ()
            : Context (static_cast<SharedMemory&> (*this))
        {
        }
    };

    inline Context*&
    currentPointer ()
    {
        thread_local Context* pointer = nullptr;
        return pointer;
    }

    inline Context&
    current ()
    {
        return *currentPointer ();
    }

    /**
     * The context of the singletons. It exists as long as the program, and no '@context' block
     * takes its place.
     */
    inline Context*&
    globalPointer ()
    {
        static Context* pointer = nullptr;
        return pointer;
    }

    inline Context&
    global ()
    {
        return *globalPointer ();
    }

    inline std::int64_t
    memoryUsed (const Context& context)
    {
        return context.getUsed ();
    }

    /** Makes the global context the current one, while a singleton is made. */
    class GlobalScope
    {
    public:
        GlobalScope ()
            : m_outer (currentPointer ())
        {
            currentPointer () = globalPointer ();
        }

        GlobalScope (const GlobalScope&) = delete;
        GlobalScope& operator= (const GlobalScope&) = delete;

        ~GlobalScope ()
        {
            currentPointer () = m_outer;
        }

    private:
        Context* m_outer;
    };

    class Waiter;

    /**
     * Lets only one thread run at a time, and chooses by a number which one is next. So the same
     * number gives the same order again, for 'levain test --schedule'. Otherwise it does nothing.
     *
     * Each step that others can see, such as a lock, a message or an Atomic, has a 'pass ()' in
     * front of it, where another thread can go on. What happens between two of them is only known
     * to the thread itself, so all orders that matter can come. Only who has the turn uses what is
     * in here, and nobody gives the turn away with a mutex of the runtime. Time is a number too: it
     * goes on with each step, and when all wait, until the first time limit.
     */
    class Turns
    {
    public:
        typedef std::chrono::steady_clock Clock;

        /** What it knows about a thread. */
        struct Turn
        {
            std::condition_variable hasCome;
            bool canGoOn = true;
            std::optional<Clock::time_point> end; // when it can go on in any case
            const void* place = nullptr;          // a lock that it waits for
            std::int64_t rank = 0;
        };

        static bool
        isOn ()
        {
            return s_isOn;
        }

        /** From here on, the thread of 'main' has the turn. */
        static void begin (std::uint64_t number);

        /** Another thread can go on here. */
        static void
        pass ()
        {
            if (s_isOn)
            {
                passTurn ();
            }
        }

        /** Waits until 'wake', or until a time is over. */
        static void sleep (Waiter& waiter, const std::optional<Clock::time_point>& end);
        static void wake (Waiter& waiter);

        /** Waits for 'free' for the same place. */
        static void waitFor (const void* place, const char* what);
        static void free (const void* place);

        static void add (Waiter& waiter);    // before its thread starts
        static void enter (Waiter& waiter);  // its thread waits for its first turn
        static void remove (Waiter& waiter); // if there is no thread for it
        static void leave (Waiter& waiter);  // its thread does nothing any more

        static Clock::time_point
        now ()
        {
            return s_isOn ? s_time : Clock::now ();
        }

        /** A number for a lock, since its address is another one in each run. */
        static std::uint64_t
        getNumber ()
        {
            return s_isOn ? ++s_count : 0;
        }

    private:
        static inline bool s_isOn = false;      // it only changes before there are other threads
        static inline std::mutex s_mutex;       // for the next one
        static inline Waiter* s_next = nullptr; // or the one that runs
        static inline std::vector<Waiter*> s_all;
        static inline std::uint64_t s_kind = 0;
        static inline std::uint64_t s_random = 0;
        static inline std::int64_t s_lowest = 0;
        static inline std::uint64_t s_count = 0;
        static inline Clock::time_point s_time{std::chrono::hours (1)};

        static void passTurn ();
        static std::uint64_t getRandom ();
        static Waiter* choose (Waiter* self);
        static void give (Waiter& next);
        static void giveAndWait (Waiter& self);
    };

    /** A mutex that knows whose turn it is. */
    class TurnMutex
    {
    public:
        explicit constexpr TurnMutex (const char* what)
            : m_what (what)
        {
        }

        void
        lock ()
        {
            if (!Turns::isOn ())
            {
                m_mutex.lock ();
                return;
            }
            Turns::pass ();
            while (m_isTaken)
            {
                Turns::waitFor (this, m_what);
            }
            m_isTaken = true;
        }

        void
        unlock ()
        {
            if (!Turns::isOn ())
            {
                m_mutex.unlock ();
                return;
            }
            m_isTaken = false;
            Turns::free (this);
        }

    private:
        std::mutex m_mutex;
        const char* const m_what; // somebody waits for, if nobody can go on
        bool m_isTaken = false;
    };

    /** A singleton that is released when the program ends. */
    struct Releaser
    {
        void (*release) (void*) = nullptr;
        void* singleton = nullptr;
        Releaser* next = nullptr; // the one that was finished before it
    };

    /** The singletons to release, with the last one first. */
    class Releasers
    {
    public:
        static void
        add (Releaser& releaser)
        {
            std::lock_guard<std::mutex> lock (s_mutex);
            releaser.next = s_first;
            s_first = &releaser;
        }

        /** Releases all of them. Gives the exit code for the last one that fails, or 0. */
        template <class Expected> static int releaseAll ();

    private:
        static inline std::mutex s_mutex;
        static inline Releaser* s_first = nullptr;
    };

    /**
     * The one object of a kind in the whole program, made at its first use. It is never destroyed:
     * what it has is released with the global context.
     *
     * Another thread must not see the address of the object before what is in it. So the address is
     * published last, with a release, and read with an acquire.
     */
    template <class T> class Singleton
    {
    public:
        constexpr Singleton () = default;

        Singleton (const Singleton&) = delete;
        Singleton& operator= (const Singleton&) = delete;

        /** If making it ends with an exception, the next one who comes here tries again. */
        template <class Make>
        T&
        get (Make make)
        {
            T* object = m_object.load (std::memory_order_acquire);
            return object != nullptr ? *object : makeOnce (make);
        }

        /** The same for one that is released when the program ends. */
        template <class Make>
        T&
        get (Make make, void (*release) (T&))
        {
            T* object = m_object.load (std::memory_order_acquire);
            return object != nullptr ? *object : makeOnce (make, release);
        }

    private:
        std::atomic<T*> m_object{nullptr};
        void (*m_close) (T&) = nullptr;
        Releaser m_releaser;
        TurnMutex m_mutex{"a singleton"}; // one thread makes it, and the others wait
        alignas (T) unsigned char m_memory[sizeof (T)] = {};

        template <class Make>
        T&
        makeOnce (Make make, void (*release) (T&) = nullptr)
        {
            std::lock_guard<TurnMutex> lock (m_mutex);
            T* object = m_object.load (std::memory_order_relaxed);
            if (object == nullptr)
            {
                GlobalScope scope;
                object = new (m_memory) T (make ());
                if (release != nullptr)
                {
                    m_close = release;
                    m_releaser.singleton = this;
                    m_releaser.release = [] (void* singleton)
                    {
                        Singleton* self = static_cast<Singleton*> (singleton);
                        self->m_close (*self->m_object.load (std::memory_order_acquire));
                    };
                    Releasers::add (m_releaser);
                }
                m_object.store (object, std::memory_order_release);
            }
            return *object;
        }
    };

    /** Makes a context the current one, for the length of a block. */
    class ContextScope
    {
    public:
        explicit ContextScope (std::size_t limit)
            : context (current (), !current ().isShared ()) // other threads use its arena too
            , m_outer (currentPointer ())
        {
            context.setFootprintLimit (limit);
            currentPointer () = &context;
        }

        ContextScope (const ContextScope&) = delete;
        ContextScope& operator= (const ContextScope&) = delete;

        ~ContextScope ()
        {
            currentPointer () = m_outer;
        }

        Context context;

    private:
        Context* m_outer;
    };

    [[noreturn]] inline void
    outOfMemory (Context& context, Place line)
    {
        error<OutOfMemoryError> (line, context.getFootprintLimit () != 0
                                           ? "the context reached its limit"
                                           : "out of memory");
    }

#ifdef LEVAIN_CHECK_FREED
    void endLinked (Context& context);
#endif

    /** The memory of a Context<T>. It stays at its address, since arrays know it. */
    class NamedMemory
    {
    public:
        explicit NamedMemory (Place line, std::size_t limit = 0)
            : m_context (new (std::nothrow) Context (Context::Named ()))
        {
            if (m_context == nullptr)
            {
                error<OutOfMemoryError> (line, "out of memory");
            }
            m_context->setFootprintLimit (limit);
        }

        NamedMemory (NamedMemory&&) = default;

        ~NamedMemory ()
        {
#ifdef LEVAIN_CHECK_FREED
            if (m_context != nullptr)
            {
                endLinked (*m_context);
            }
            if (m_context != nullptr && m_context->inUse != 0)
            {
                std::fputs ("something of a Context is kept after its end\n", stderr);
                std::abort ();
            }
#endif
        }

        Context&
        operator* () const
        {
            return *m_context;
        }

    private:
        std::unique_ptr<Context> m_context;
    };

    /** Stands after the content of a Context<T>, so that it is not freed piece by piece. */
    class NamedEnding
    {
    public:
        explicit NamedEnding (Context& context)
            : m_context (&context)
        {
        }

        NamedEnding (NamedEnding&& other) noexcept
            : m_context (std::exchange (other.m_context, nullptr))
        {
        }

        NamedEnding& operator= (const NamedEnding&) = delete;

        ~NamedEnding ()
        {
            if (m_context != nullptr)
            {
                m_context->isEnding = true;
            }
        }

    private:
        Context* m_context;
    };

    /** Puts a Context<T> in the place of another one, whose content goes away before its memory. */
    template <class T>
    void
    replace (T& place, T&& value)
    {
        static_assert (std::is_nothrow_move_constructible<T>::value, "nothing can fail in between");
        place.~T ();
        new (&place) T (std::move (value));
    }

    /** Makes the memory of a Context<T> the current one. */
    class NamedScope
    {
    public:
        explicit NamedScope (Context& context)
            : m_outer (std::exchange (currentPointer (), &context))
        {
        }

        NamedScope (const NamedScope&) = delete;
        NamedScope& operator= (const NamedScope&) = delete;

        ~NamedScope ()
        {
            currentPointer () = m_outer;
        }

    private:
        Context* m_outer;
    };

    /**
     * Stands after a variable of an '@context' block. It is destroyed first, so what the variable
     * has is not freed piece by piece just before the context releases everything.
     */
    class Ending
    {
    public:
        explicit Ending (Context& context)
            : m_context (context)
        {
        }

        Ending (const Ending&) = delete;
        Ending& operator= (const Ending&) = delete;

        ~Ending ()
        {
            m_context.isEnding = true;
        }

    private:
        Context& m_context;
    };

    /**
     * The place of a variable that gets its value later, and only once. Before that there is no
     * object, so nothing is freed.
     */
    template <class T> class Later
    {
    public:
        Later () {}

        Later (const Later&) = delete;
        Later& operator= (const Later&) = delete;

        ~Later ()
        {
            if (m_isSet)
            {
                value.~T ();
            }
        }

        void
        set (T other)
        {
            new (&value) T (std::move (other));
            m_isSet = true;
        }

        /** From now on, whoever has this place releases the object. */
        void
        own ()
        {
            m_mustRelease = true;
        }

        bool
        mustRelease () const
        {
            return m_mustRelease;
        }

        union
        {
            T value;
        };

    private:
        bool m_isSet = false;
        bool m_mustRelease = false;
    };

    /** What stands in front of each text and array in memory. */
    struct Header
    {
        Context* context;
        std::int64_t count; // how many texts or arrays refer to it, all in one thread
    };

    static_assert (sizeof (Header) == 16, "what follows has to be aligned");

    /** Memory for a number of elements, which one text or array refers to. */
    template <class T>
    T*
    allocate (Context& context, std::int64_t count, Place line)
    {
        static_assert (alignof (T) <= alignof (std::max_align_t), "the header keeps no other one");
        std::int64_t most = std::numeric_limits<std::int64_t>::max () - sizeof (Header);
        if (count > most / std::int64_t (sizeof (T)))
        {
            error<OutOfMemoryError> (line, "out of memory");
        }
        std::size_t size = sizeof (Header) + std::size_t (count) * sizeof (T);
#ifdef LEVAIN_CHECK_FREED
        // for AddressSanitizer, which cannot see who uses memory of CookMem after it is freed
        void* memory = std::malloc (size);
        context.inUse += memory != nullptr;
#else
        void* memory = context.allocate (size);
#endif
        if (memory == nullptr)
        {
            outOfMemory (context, line);
        }
        return reinterpret_cast<T*> (new (memory) Header{&context, 1} + 1);
    }

    inline Header*
    headerOf (const void* data)
    {
        return static_cast<Header*> (const_cast<void*> (data)) - 1;
    }

    inline void
    deallocate (Header* header)
    {
#ifdef LEVAIN_CHECK_FREED
        --header->context->inUse;
        std::free (header);
#else
        if (!header->context->isEnding)
        {
            header->context->deallocate (header);
        }
#endif
    }

    ////////////////////////////////////////////////////////////////////////////
    // Links
    ////////////////////////////////////////////////////////////////////////////

    /**
     * What stands in front of an object that links lead to, after the header. That one counts the
     * links. When there is none any more, it says instead which of these objects is the next one.
     */
    struct LinkedBase
    {
        void (*end) (LinkedBase* linked); // frees what the object has
    };

    template <class T> struct Linked : LinkedBase
    {
        Linked (T value)
            : LinkedBase{[] (LinkedBase* linked) { static_cast<Linked*> (linked)->object.~T (); }}
            , object (std::move (value))
        {
        }

        T object;
    };

    /**
     * Frees all objects to which no link leads any more, one after the other, however long the
     * list is in which they linked to each other. Only what changes the context calls it, so
     * nobody uses a part of them any more.
     */
    inline void
    freeUnlinked (Context& context)
    {
        while (context.unlinked != nullptr)
        {
            LinkedBase* linked = context.unlinked;
            context.unlinked = reinterpret_cast<LinkedBase*> (headerOf (linked)->count);
            linked->end (linked); // others can lose their last link by that
#ifdef LEVAIN_CHECK_FREED
            context.linked.erase (linked);
#endif
            deallocate (headerOf (linked));
        }
    }

#ifdef LEVAIN_CHECK_FREED
    /** The context goes away with all objects in it, so there must be no link from outside. */
    inline void
    endLinked (Context& context)
    {
        freeUnlinked (context);
        for (LinkedBase* linked : context.linked)
        {
            linked->end (linked);
        }
        while (context.unlinked != nullptr)
        {
            LinkedBase* linked = context.unlinked;
            context.unlinked = reinterpret_cast<LinkedBase*> (headerOf (linked)->count);
            context.linked.erase (linked);
            deallocate (headerOf (linked));
        }
        if (!context.linked.empty ())
        {
            std::fputs ("a link is kept after the end of its Context\n", stderr);
            std::abort ();
        }
    }
#endif

    /** Leads to an object in a Context<T>, and counts it. */
    template <class T> class Link
    {
    public:
        /** Only for the elements of a Fixed, which get their values right after it. */
        Link () = default;

        explicit Link (Linked<T>* linked)
            : m_linked (linked)
        {
        }

        Link (const Link& other)
            : m_linked (other.m_linked)
        {
            if (m_linked != nullptr)
            {
                ++headerOf (m_linked)->count;
            }
        }

        Link (Link&& other) noexcept
            : m_linked (std::exchange (other.m_linked, nullptr))
        {
        }

        Link&
        operator= (Link other) noexcept
        {
            std::swap (m_linked, other.m_linked);
            return *this;
        }

        ~Link ()
        {
            if (m_linked != nullptr && --headerOf (m_linked)->count == 0)
            {
                Header* header = headerOf (m_linked);
                header->count = reinterpret_cast<std::intptr_t> (header->context->unlinked);
                header->context->unlinked = m_linked;
            }
        }

        bool
        isIn (const Context& context) const
        {
            return headerOf (m_linked)->context == &context;
        }

        T&
        get () const
        {
            return m_linked->object;
        }

        /** Only its own context can have another link to the object. */
        Link
        copyTo (Context& context) const
        {
            if (!isIn (context))
            {
                error<ContractError> (placeOfCopy (), "this link belongs to another context");
            }
            return *this;
        }

        friend bool
        operator== (const Link& left, const Link& right)
        {
            return left.m_linked == right.m_linked;
        }

        friend bool
        operator!= (const Link& left, const Link& right)
        {
            return left.m_linked != right.m_linked;
        }

    private:
        Linked<T>* m_linked =
            nullptr; // nothing only after it was moved, and before its first value
    };

    /** Puts an object into a Context<T>, and gives the first link to it. */
    template <class T>
    Link<T>
    addLinked (Context& context, const T& object, Place line)
    {
        static_assert (alignof (Linked<T>) <= sizeof (Header), "the header keeps no other one");
        static_assert (std::is_nothrow_move_constructible<T>::value, "nothing can fail in between");
        T value = object; // the caller made it for this, so nobody else has its arrays
        Linked<T>* linked =
            new (allocate<Linked<T>> (context, 1, line)) Linked<T> (std::move (value));
#ifdef LEVAIN_CHECK_FREED
        context.linked.insert (linked);
#endif
        return Link<T> (linked);
    }

    ////////////////////////////////////////////////////////////////////////////
    // Values
    ////////////////////////////////////////////////////////////////////////////

    /**
     * A text, which never changes. All copies refer to the same bytes, which are freed with the
     * last of them. A literal is not counted.
     */
    class Str
    {
    public:
        constexpr Str ()
            : m_data (nullptr)
            , m_size (0)
            , m_isCounted (false)
        {
        }

        /** A literal. */
        constexpr Str (const char* data, std::size_t size)
            : m_data (data)
            , m_size (size)
            , m_isCounted (false)
        {
        }

        /** Takes over what allocate () returned. */
        static Str
        take (const char* data, std::size_t size)
        {
            Str text (data, size);
            text.m_isCounted = true;
            return text;
        }

        Str (const Str& other)
            : m_data (other.m_data)
            , m_size (other.m_size)
            , m_isCounted (other.m_isCounted)
        {
            if (m_isCounted)
            {
                ++headerOf (m_data)->count;
            }
        }

        Str (Str&& other) noexcept
            : m_data (other.m_data)
            , m_size (other.m_size)
            , m_isCounted (other.m_isCounted)
        {
            other.m_isCounted = false;
        }

        Str&
        operator= (Str other) noexcept
        {
            const char* data = m_data;
            std::size_t size = m_size;
            bool isCounted = m_isCounted;
            m_data = other.m_data;
            m_size = other.m_size;
            m_isCounted = other.m_isCounted;
            other.m_data = data;
            other.m_size = size;
            other.m_isCounted = isCounted;
            return *this;
        }

        ~Str ()
        {
            if (m_isCounted && --headerOf (m_data)->count == 0)
            {
                deallocate (headerOf (m_data));
            }
        }

        const char*
        data () const
        {
            return m_data;
        }

        std::size_t
        size () const
        {
            return m_size;
        }

        std::string_view
        view () const
        {
            return std::string_view (m_data, m_size);
        }

        char
        operator[] (std::size_t index) const
        {
            return m_data[index];
        }

        /** Whether it is a literal or in this context, so that it can be shared there. */
        bool
        isIn (const Context& context) const
        {
            return !m_isCounted || headerOf (m_data)->context == &context;
        }

        /** Whether it has a counter, as all but literals. */
        bool
        isCounted () const
        {
            return m_isCounted;
        }

        friend bool
        operator== (const Str& left, const Str& right)
        {
            return left.view () == right.view ();
        }

        friend bool
        operator!= (const Str& left, const Str& right)
        {
            return left.view () != right.view ();
        }

        friend bool
        operator< (const Str& left, const Str& right)
        {
            return left.view () < right.view ();
        }

        friend bool
        operator<= (const Str& left, const Str& right)
        {
            return left.view () <= right.view ();
        }

        friend bool
        operator> (const Str& left, const Str& right)
        {
            return left.view () > right.view ();
        }

        friend bool
        operator>= (const Str& left, const Str& right)
        {
            return left.view () >= right.view ();
        }

    private:
        const char* m_data;
        std::size_t m_size : 63;
        std::size_t m_isCounted : 1;
    };

    /**
     * Elements next to each other in memory, which are freed with the last slice of them.
     *
     * Only one variable that can change points to its elements, which the checker makes sure of. So
     * append () can move them. Those that cannot change can be shared.
     */
    template <class T>
    class Slice
    {
    public:
        Slice () = default;

        /** Without elements. It grows in the context. */
        explicit Slice (Context& context)
            : m_context (&context)
        {
        }

        /** Takes over what allocate () returned, with all elements in it. */
        Slice (T* data, std::int64_t length, Context& context)
            : m_data (data)
            , m_length (length)
            , m_capacity (length)
            , m_context (&context)
        {
        }

        Slice (const Slice& other)
            : m_data (other.m_data)
            , m_length (other.m_length)
            , m_capacity (other.m_capacity)
            , m_context (other.m_context)
        {
            if (m_data != nullptr && m_capacity != PART)
            {
                ++headerOf (m_data)->count;
            }
        }

        Slice (Slice&& other) noexcept
            : m_data (other.m_data)
            , m_length (other.m_length)
            , m_capacity (other.m_capacity)
            , m_context (other.m_context)
        {
            other.m_data = nullptr;
            other.m_length = 0;
            other.m_capacity = 0;
        }

        Slice&
        operator= (Slice other) noexcept
        {
            std::swap (m_data, other.m_data);
            std::swap (m_length, other.m_length);
            std::swap (m_capacity, other.m_capacity);
            std::swap (m_context, other.m_context);
            return *this;
        }

        ~Slice ()
        {
            if (m_data == nullptr || m_capacity == PART || --headerOf (m_data)->count != 0)
            {
                return;
            }
            if constexpr (!std::is_trivially_destructible<T>::value)
            {
                for (std::int64_t i = 0; i < m_length; ++i)
                {
                    m_data[i].~T ();
                }
            }
            deallocate (headerOf (m_data));
        }

        std::int64_t
        length () const
        {
            return m_length;
        }

        T&
        at (std::int64_t index, Place line) const
        {
            if (index < 0 || index >= m_length)
            {
                failAt (index, line);
            }
            return m_data[index];
        }

        /** An element that is proved to exist. */
        T&
        proved (std::int64_t index) const
        {
            return m_data[index];
        }

        // the value is a copy, since it can be an element of this slice
        void
        append (T value, Place line)
        {
            makeRoom (1, line);
            new (m_data + m_length) T (std::move (value));
            ++m_length;
        }

        /** Adds copies of all elements of another array, which can be this one. */
        void
        appendAll (const Slice& others, Place line)
        {
            if (others.m_length == 0)
            {
                return;
            }
            // its own elements, or a part of them, can move to new memory while it gets longer
            std::int64_t count = others.m_length;
            bool isOwn = m_data != nullptr && !std::less<const T*> () (others.m_data, m_data) &&
                         !std::less<const T*> () (m_data + m_length, others.m_data + count);
            std::int64_t first = isOwn ? others.m_data - m_data : 0;
            makeRoom (count, line);
            const T* data = isOwn ? m_data + first : others.m_data;
            for (std::int64_t i = 0; i < count; ++i)
            {
                new (m_data + m_length) T (data[i]);
                ++m_length;
            }
        }

        /** Makes the elements of a new array, one after the other. There is room for all. */
        template <class Make>
        void
        fillWith (std::int64_t count, Make make, std::int64_t room = 0)
        {
            for (; m_length < count; ++m_length)
            {
                new (m_data + m_length) T (make (m_length));
            }
            m_capacity = std::max (count, room);
        }

        void
        insert (std::int64_t index, T value, Place line)
        {
            if (index < 0 || index > m_length)
            {
                failAt (index, line);
            }
            makeRoom (1, line);
            // as in grow (), elements can be moved as bytes
            std::memmove (static_cast<void*> (m_data + index + 1), m_data + index,
                          std::size_t (m_length - index) * sizeof (T));
            new (m_data + index) T (std::move (value));
            ++m_length;
        }

        T
        removeLast (Place line)
        {
            if (m_length == 0)
            {
                error<IndexError> (line, "the array is empty");
            }
            T value = std::move (m_data[m_length - 1]);
            drop (m_length - 1);
            return value;
        }

        T
        removeAt (std::int64_t index, Place line)
        {
            T value = std::move (at (index, line));
            close (index, index + 1);
            return value;
        }

        T
        removeSwap (std::int64_t index, Place line)
        {
            T value = std::move (at (index, line));
            if (index != m_length - 1)
            {
                m_data[index] = std::move (m_data[m_length - 1]);
            }
            drop (m_length - 1);
            return value;
        }

        void
        removeRange (std::int64_t from, std::int64_t to, Place line)
        {
            if (from < 0 || from > to || to > m_length)
            {
                failRange (from, to, line);
            }
            close (from, to);
        }

        void
        truncate (std::int64_t length, Place line)
        {
            if (length < 0 || length > m_length)
            {
                char text[64];
                std::snprintf (text, sizeof (text), "from %lld to %lld", (long long)m_length,
                               (long long)length);
                error<IndexError> (line, "'truncate' cannot make an array longer or negative",
                                   text);
            }
            drop (length);
        }

        void
        clear (int)
        {
            drop (0);
        }

        void
        resize (std::int64_t length, T value, Place line)
        {
            if (length < 0)
            {
                error<IndexError> (line, "an array cannot have a negative length");
            }
            if (length <= m_length)
            {
                drop (length);
                return;
            }
            makeRoom (length - m_length, line);
            while (m_length < length)
            {
                new (m_data + m_length) T (value);
                ++m_length;
            }
        }

        void
        fill (T value, int)
        {
            for (std::int64_t i = 0; i < m_length; ++i)
            {
                m_data[i] = value;
            }
        }

        void
        swap (std::int64_t i, std::int64_t j, Place line)
        {
            T& first = at (i, line);
            T& second = at (j, line);
            if (i != j)
            {
                std::swap (first, second);
            }
        }

        void
        reverse (int)
        {
            for (std::int64_t i = 0, j = m_length - 1; i < j; ++i, --j)
            {
                std::swap (m_data[i], m_data[j]);
            }
        }

        std::int64_t
        capacity () const
        {
            return m_capacity == PART ? m_length : m_capacity;
        }

        void
        reserve (std::int64_t count, Place line)
        {
            if (count < 0)
            {
                error<IndexError> (line, "an array cannot have a negative length");
            }
            if (count > m_capacity)
            {
                setCapacity (count, line);
            }
        }

        void
        shrinkToFit (Place line)
        {
            // a second name that nobody uses any more can still have the elements
            if (m_length == m_capacity || headerOf (m_data)->count != 1)
            {
                return;
            }
            if (m_length == 0)
            {
                *this = Slice (*m_context);
                return;
            }
            setCapacity (m_length, line);
        }

        bool
        isEnd (std::int64_t index) const
        {
            return index >= m_length;
        }

        const T&
        get (std::int64_t index) const
        {
            return m_data[index];
        }

        /**
         * A part of the elements, without a copy. It does not count, since the checker makes sure
         * that this slice stays as it is while the part is used.
         */
        Slice
        slice (std::int64_t from, std::int64_t to, Place line) const
        {
            if (from < 0 || from > to || to > m_length)
            {
                failRange (from, to, line);
            }
            Slice part;
            part.m_context = m_context;
            if (from != to)
            {
                part.m_data = m_data + from;
                part.m_length = to - from;
                part.m_capacity = PART;
            }
            return part;
        }

        /** Elements that somebody else has, for as long as they are there. */
        static Slice
        ofPart (T* data, std::int64_t length)
        {
            Slice part;
            part.m_data = data;
            part.m_length = length;
            part.m_capacity = PART;
            return part;
        }

        /** The first elements, which it does not count either. */
        Slice
        first (std::int64_t count) const
        {
            Slice part = ofPart (m_data, count);
            part.m_context = m_context;
            return part;
        }

        bool
        contains (const T& value) const
        {
            for (std::int64_t i = 0; i < m_length; ++i)
            {
                if (m_data[i] == value)
                {
                    return true;
                }
            }
            return false;
        }

        std::optional<std::int64_t>
        indexOf (const T& value) const
        {
            for (std::int64_t i = 0; i < m_length; ++i)
            {
                if (m_data[i] == value)
                {
                    return i;
                }
            }
            return std::nullopt;
        }

        /** Where the array is, and where it grows. */
        Context&
        context () const
        {
            return *m_context;
        }

        /** Whether a name in the context can have the same elements, if nobody changes them. */
        bool
        canShareIn (const Context& context) const
        {
            return m_data != nullptr && m_capacity != PART &&
                   headerOf (m_data)->context == &context && !context.isShared ();
        }

        /** Whether nothing else has these elements, and they are in the context. */
        bool
        isOnlyOneIn (const Context& context) const
        {
            return m_context == &context && m_capacity != PART &&
                   (m_data == nullptr || headerOf (m_data)->count == 1);
        }

    protected:
        static constexpr std::int64_t PART = -1; // the capacity of a part of another slice

        T* m_data = nullptr;
        std::int64_t m_length = 0;
        std::int64_t m_capacity = 0;
        Context* m_context = nullptr;

        [[noreturn]] void
        failRange (std::int64_t from, std::int64_t to, Place line) const
        {
            char text[96];
            std::snprintf (text, sizeof (text), "from %lld to %lld, length %lld", (long long)from,
                           (long long)to, (long long)m_length);
            error<IndexError> (line, "there are no such elements", text);
        }

        [[noreturn]] void
        failAt (std::int64_t index, Place line) const
        {
            char text[64];
            std::snprintf (text, sizeof (text), "index %lld, length %lld", (long long)index,
                           (long long)m_length);
            error<IndexError> (line, "there is no such element", text);
        }

        /**
         * Takes off all elements from an index on. Something else can still have them, although
         * nobody looks at them any more. Then it is the one that ends them, so they become empty.
         */
        void
        drop (std::int64_t length)
        {
            if constexpr (!std::is_trivially_destructible<T>::value)
            {
                bool isShared = m_data != nullptr && headerOf (m_data)->count != 1;
                for (std::int64_t i = length; i < m_length; ++i)
                {
                    if (!isShared)
                    {
                        m_data[i].~T ();
                    }
                    else if constexpr (std::is_default_constructible<T>::value)
                    {
                        m_data[i] = T ();
                    }
                }
            }
            m_length = length;
        }

        /** Takes out the elements of a range, and moves those after it to its place. */
        void
        close (std::int64_t from, std::int64_t to)
        {
            if (from != to)
            {
                for (std::int64_t i = to; i < m_length; ++i)
                {
                    m_data[from + i - to] = std::move (m_data[i]);
                }
                drop (m_length - (to - from));
            }
        }

        /** Makes sure that there is room for more elements, and that nothing else has these. */
        void
        makeRoom (std::int64_t count, Place line)
        {
            if (count <= m_capacity - m_length && headerOf (m_data)->count == 1)
            {
                return;
            }
            std::int64_t most = std::numeric_limits<std::int64_t>::max ();
            if (count > most - m_length || m_capacity > most / 2)
            {
                error<OutOfMemoryError> (line, "out of memory");
            }
            std::int64_t capacity = m_capacity < 4 ? 8 : m_capacity * 2;
            std::int64_t needed = m_length + count;
            setCapacity (needed > capacity ? needed : capacity, line);
        }

        void
        setCapacity (std::int64_t capacity, Place line)
        {
            if (m_data == nullptr)
            {
                m_data = allocate<T> (*m_context, capacity, line);
            }
            else if (headerOf (m_data)->count != 1)
            {
                // something else still has the elements, although nobody looks at them any more
                Slice more (allocate<T> (*m_context, capacity, line), 0, *m_context);
                for (; more.m_length < m_length; ++more.m_length)
                {
                    new (more.m_data + more.m_length) T (m_data[more.m_length]);
                }
                *this = std::move (more);
            }
            else
            {
                std::int64_t most = std::numeric_limits<std::int64_t>::max () - sizeof (Header);
                if (capacity > most / std::int64_t (sizeof (T)))
                {
                    error<OutOfMemoryError> (line, "out of memory");
                }
                // no text, array or object knows where it is itself, so all can be moved as bytes
                std::size_t size = sizeof (Header) + std::size_t (capacity) * sizeof (T);
#ifdef LEVAIN_CHECK_FREED
                void* memory = std::realloc (static_cast<void*> (headerOf (m_data)), size);
#else
                // CookMem grows it in place when the memory after it is free
                void* memory = m_context->reallocate (headerOf (m_data), size);
#endif
                if (memory == nullptr)
                {
                    outOfMemory (*m_context, line);
                }
                m_data = reinterpret_cast<T*> (static_cast<Header*> (memory) + 1);
            }
            m_capacity = capacity;
        }
    };

    /** An array that never gets longer than its room, which is made at once. */
    template <class T> class Capped : public Slice<T>
    {
    public:
        Capped () = default;

        Capped (Context& context, std::int64_t count, Place line)
            : Slice<T> (context)
        {
            if (count < 0)
            {
                error<IndexError> (line, "an array cannot have a negative length");
            }
            if (count > 0)
            {
                this->setCapacity (count, line);
            }
        }

        /** Without room for more elements than these. */
        explicit Capped (Slice<T> elements)
            : Slice<T> (std::move (elements))
        {
        }

        void
        append (T value, Place line)
        {
            requireRoom (1, line);
            Slice<T>::append (std::move (value), line);
        }

        void
        appendAll (const Slice<T>& others, Place line)
        {
            requireRoom (others.length (), line);
            Slice<T>::appendAll (others, line);
        }

        void
        insert (std::int64_t index, T value, Place line)
        {
            if (index < 0 || index > this->m_length)
            {
                this->failAt (index, line);
            }
            requireRoom (1, line);
            Slice<T>::insert (index, std::move (value), line);
        }

        void
        resize (std::int64_t length, T value, Place line)
        {
            if (length > this->m_length)
            {
                requireRoom (length - this->m_length, line);
            }
            Slice<T>::resize (length, std::move (value), line);
        }

        void
        setMaxLength (std::int64_t count, Place line)
        {
            if (count < this->m_length)
            {
                char text[64];
                std::snprintf (text, sizeof (text), "from %lld to %lld", (long long)this->m_length,
                               (long long)count);
                error<IndexError> (line, "'setMaxLength' cannot make an array shorter", text);
            }
            if (count == 0)
            {
                *this = Capped (*this->m_context, 0, line);
            }
            else if (count != this->m_capacity)
            {
                this->setCapacity (count, line);
            }
        }

    private:
        void
        requireRoom (std::int64_t count, Place line)
        {
            if (count > this->m_capacity - this->m_length)
            {
                char text[96];
                std::snprintf (text, sizeof (text), "length %lld, largest length %lld",
                               (long long)this->m_length, (long long)this->m_capacity);
                error<IndexError> (line, "the array has no room for this", text);
            }
            if (count > 0 && headerOf (this->m_data)->count != 1)
            {
                this->setCapacity (this->m_capacity, line); // as large as before
            }
        }
    };

    /**
     * An array whose length is a part of its type, in the variable itself. As in a Slice, 'const'
     * is not about the elements, since the checker knows who can change them.
     */
    template <class T, std::int64_t LENGTH> struct Fixed
    {
        mutable T data[LENGTH];

        static Fixed
        of (Context& context, const T& value, Place line)
        {
            Fixed result;
            for (T& element : result.data)
            {
                element = duplicate (context, value, line);
            }
            return result;
        }

        /** All elements, for as long as this array is there. */
        Slice<T>
        all () const
        {
            return Slice<T>::ofPart (data, LENGTH);
        }

        operator Slice<T> () const
        {
            return all ();
        }

        std::int64_t
        length () const
        {
            return LENGTH;
        }

        T&
        at (std::int64_t index, Place line) const
        {
            return index >= 0 && index < LENGTH ? data[index] : all ().at (index, line);
        }

        T&
        proved (std::int64_t index) const
        {
            return data[index];
        }

        const T&
        get (std::int64_t index) const
        {
            return data[index];
        }

        bool
        isEnd (std::int64_t index) const
        {
            return index >= LENGTH;
        }

        Slice<T>
        slice (std::int64_t from, std::int64_t to, Place line) const
        {
            return all ().slice (from, to, line);
        }

        Slice<T>
        first (std::int64_t count) const
        {
            return all ().first (count);
        }

        void
        fill (T value, int)
        {
            all ().fill (std::move (value), 0);
        }

        void
        swap (std::int64_t i, std::int64_t j, Place line)
        {
            all ().swap (i, j, line);
        }

        void
        reverse (int)
        {
            all ().reverse (0);
        }

        bool
        contains (const T& value) const
        {
            return all ().contains (value);
        }

        std::optional<std::int64_t>
        indexOf (const T& value) const
        {
            return all ().indexOf (value);
        }

        Fixed
        copyTo (Context& context) const
        {
            Fixed result;
            for (std::int64_t i = 0; i < LENGTH; ++i)
            {
                result.data[i] = copy (context, data[i]);
            }
            return result;
        }

        /** The same for an '@immutable' object, where the arrays in it can be the same ones. */
        Fixed
        shareTo (Context& context) const
        {
            Fixed result;
            for (std::int64_t i = 0; i < LENGTH; ++i)
            {
                result.data[i] = share (context, data[i]);
            }
            return result;
        }
    };

    /** The integers from begin up to end, for forall and exists. */
    template <class T>
    struct Range
    {
        T begin;
        T end;
        bool hasEnd; // whether the end is one of them

        bool
        isEnd (std::int64_t index) const
        {
            if (begin > end || (begin == end && !hasEnd))
            {
                return true;
            }
            std::uint64_t last = std::uint64_t (end) - std::uint64_t (begin) - !hasEnd;
            return std::uint64_t (index) > last;
        }

        T
        get (std::int64_t index) const
        {
            return static_cast<T> (std::uint64_t (begin) + std::uint64_t (index));
        }
    };

    template <class T, std::int64_t LENGTH>
    std::int64_t
    length (const Fixed<T, LENGTH>&)
    {
        return LENGTH;
    }

    template <class T>
    std::int64_t
    length (const Slice<T>& slice)
    {
        return slice.length ();
    }

    inline std::int64_t
    length (const Str& text)
    {
        return std::int64_t (text.size ());
    }

    /** A byte of a text. */
    inline std::uint8_t
    byteAt (const Str& text, std::int64_t index, Place line)
    {
        if (index < 0 || index >= length (text))
        {
            char detail[64];
            std::snprintf (detail, sizeof (detail), "index %lld, length %lld", (long long)index,
                           (long long)length (text));
            error<IndexError> (line, "there is no such byte", detail);
        }
        return static_cast<std::uint8_t> (text[std::size_t (index)]);
    }

    /**
     * An array of the values in braces, which are evaluated from left to right. It takes them over,
     * so a new text is not counted twice. An std::initializer_list only lets them be copied.
     */
    template <class T> class Array
    {
    public:
        template <class... Values> Array (Context& context, Place line, Values&&... values)
        {
            T* data = allocate<T> (context, sizeof...(values), line);
            T* next = data;
            ((new (next) T (std::forward<Values> (values)), ++next), ...);
            slice = Slice<T> (data, sizeof...(values), context);
        }

        Slice<T> slice;
    };

    /** The same for numbers and literals, of which there can be many. */
    template <class T>
    Slice<T>
    array (Context& context, std::initializer_list<T> elements, Place line)
    {
        T* data = allocate<T> (context, std::int64_t (elements.size ()), line);
        T* next = data;
        for (const T& element : elements)
        {
            new (next) T (element);
            ++next;
        }
        return Slice<T> (data, std::int64_t (elements.size ()), context);
    }

    template <class T>
    Slice<T>
    fill (Context& context, std::int64_t count, const T& value, Place line)
    {
        if (count < 0)
        {
            error<IndexError> (line, "an array cannot have a negative length");
        }
        if (count == 0)
        {
            return Slice<T> (context);
        }
        // if there is no memory for all of it, what is there already is freed
        Slice<T> result (allocate<T> (context, count, line), 0, context);
        result.fillWith (count, [&] (std::int64_t) { return duplicate (context, value, line); });
        return result;
    }

    inline Str
    join (Context& context, const Str& left, const Str& right, Place line)
    {
        std::size_t size = left.size () + right.size ();
        if (size == 0)
        {
            return Str ();
        }
        char* data = allocate<char> (context, std::int64_t (size), line);
        if (left.size () != 0)
        {
            std::memcpy (data, left.data (), left.size ());
        }
        if (right.size () != 0)
        {
            std::memcpy (data + left.size (), right.data (), right.size ());
        }
        return Str::take (data, size);
    }

    ////////////////////////////////////////////////////////////////////////////
    // Objects of which only a base class is known
    ////////////////////////////////////////////////////////////////////////////

    /**
     * What each class with 'virtual' functions starts with. Its objects are only made in memory of
     * their own, with a header in front that counts who has them.
     */
    class Object
    {
    public:
        Object () = default;
        Object (const Object&) = delete; // that would cut off what other classes add
        Object& operator= (const Object&) = delete;
        virtual ~Object () = default;

        /** A copy of the whole object, and of everything that it points to. */
        virtual Object* copyTo (Context& context) const = 0;
    };

    /** What each interface starts with. It has no data, and is a part of an object. */
    class Interface
    {
    public:
        Interface () = default;
        Interface (const Interface&) = delete;
        Interface& operator= (const Interface&) = delete;
        virtual ~Interface () = default;

        /** The whole object that has this interface. */
        virtual const Object& getObject () const = 0;
    };

    /** The object that something is, or that it is only a part of. */
    template <class T>
    const Object&
    wholeOf (const T& value)
    {
        if constexpr (std::is_base_of<Object, T>::value)
        {
            return value;
        }
        else
        {
            return value.getObject ();
        }
    }

    /**
     * Keeps an object that can be one of any class which inherits from T. Names for the same object
     * share it, which only happens where nobody can change it.
     */
    template <class T> class Box
    {
    public:
        /** Takes over a new object. */
        static Box
        take (T* object)
        {
            Box box;
            box.m_object = object;
            return box;
        }

        /** Another name for an object, which is in the memory of a box. */
        Box (const T& object)
            : m_object (const_cast<T*> (&object))
        {
            ++headerOf (getStart ())->count;
        }

        Box (const Box& other)
            : Box (*other.m_object)
        {
        }

        Box (Box&& other) noexcept
            : m_object (other.release ())
        {
        }

        template <class Other, class = std::enable_if_t<std::is_convertible<Other*, T*>::value>>
        Box (const Box<Other>& other)
            : Box (static_cast<const T&> (*other))
        {
        }

        template <class Other, class = std::enable_if_t<std::is_convertible<Other*, T*>::value>>
        Box (Box<Other>&& other) noexcept
            : m_object (other.release ())
        {
        }

        Box&
        operator= (Box other) noexcept
        {
            std::swap (m_object, other.m_object);
            return *this;
        }

        ~Box ()
        {
            if (m_object == nullptr)
            {
                return;
            }
            Header* header = headerOf (getStart ());
            if (--header->count == 0)
            {
                m_object->~T ();
                deallocate (header);
            }
        }

        T&
        operator* ()
        {
            return *m_object;
        }

        const T&
        operator* () const
        {
            return *m_object;
        }

        operator T&()
        {
            return *m_object;
        }

        operator const T&() const
        {
            return *m_object;
        }

        /** Gives the object away. */
        T*
        release ()
        {
            return std::exchange (m_object, nullptr);
        }

    private:
        T* m_object = nullptr;

        Box () = default;

        const void*
        getStart () const
        {
            return &wholeOf (*m_object); // where every object begins
        }
    };

    /** The object that a box or a reference stands for. */
    template <class T>
    T&
    object (T& value)
    {
        return value;
    }

    template <class T>
    T&
    object (Box<T>& box)
    {
        return *box;
    }

    template <class T>
    const T&
    object (const Box<T>& box)
    {
        return *box;
    }

    /** One that is gone at the end of the statement. */
    template <class T>
    const T&
    object (const Box<T>&& box)
    {
        return *box;
    }

    template <class T> class New
    {
    public:
        /** The braces of the caller keep the order of the values. */
        template <class... Values>
        New (Context& context, Place line, Values&&... values)
            : box (Box<T>::take (new (allocate<T> (context, 1, line))
                                     T (std::forward<Values> (values)...)))
        {
        }

        Box<T> box;
    };

    /** A new object that a function can change, until the end of the statement. */
    template <class T>
    T&
    keep (T&& object)
    {
        return object;
    }

    ////////////////////////////////////////////////////////////////////////////
    // Copies of a value and everything that it points to
    ////////////////////////////////////////////////////////////////////////////

    /** Whether objects of a class are only made in memory of their own. */
    template <class T>
    constexpr bool IS_WHOLE =
        std::is_base_of<Object, T>::value || std::is_base_of<Interface, T>::value;

    template <class T>
    Slice<T> copy (Context& context, const Slice<T>& slice);

    template <class T> Slice<T> copy (Context& context, Slice<T>&& slice);

    template <class T> Box<T> copy (Context& context, const Box<T>& value);

    template <class T>
    std::enable_if_t<IS_WHOLE<T>, Box<T>> copy (Context& context, const T& value);

    template <class T> Capped<T> copy (Context& context, const Capped<T>& values);

    template <class T>
    std::optional<T> copy (Context& context, const std::optional<T>& value);

    /** In a context that several threads use, one more name would change a counter of others. */
    inline Str
    copy (Context& context, const Str& text)
    {
        const bool canCount = text.isIn (context) && !(text.isCounted () && context.isShared ());
        return canCount ? text : join (context, text, Str (), 0);
    }

    /** Whether memory with a header can get one more name in a context. */
    inline bool
    canCount (const Context& context, const void* data)
    {
        return headerOf (data)->context == &context && !context.isShared ();
    }

    /** A new name for an object of an '@immutable' class, or nothing if that needs a copy. */
    template <class T>
    Object*
    countObject (Context& context, const T& object)
    {
        const Object& whole = object;
        if (!canCount (context, &whole))
        {
            return nullptr;
        }
        ++headerOf (&whole)->count;
        return const_cast<Object*> (&whole);
    }

    /** Whether an object is a part of others and has arrays, which a copy of these can share. */
    template <class T, class = void> struct HasShareTo : std::false_type
    {
    };

    template <class T>
    struct HasShareTo<
        T, std::void_t<decltype (std::declval<const T&> ().shareTo (std::declval<Context&> ()))>>
        : std::true_type
    {
    };

    /** Whether a value has arrays that can change, so that each element needs its own. */
    template <class T, class = void> struct HasArrays : std::false_type
    {
    };

    /** A class says so itself, since only the compiler knows what is 'const' in it. */
    template <class T> struct HasArrays<T, typename T::HasOwnArrays> : std::true_type
    {
    };

    template <class T> struct HasArrays<Slice<T>> : std::true_type
    {
    };

    template <class T> struct HasArrays<Capped<T>> : std::true_type
    {
    };

    template <class T> struct HasArrays<std::optional<T>> : HasArrays<T>
    {
    };

    template <class T, std::int64_t LENGTH> struct HasArrays<Fixed<T, LENGTH>> : HasArrays<T>
    {
    };

    /** One more value for an array whose elements are all the same at first. */
    template <class T>
    T
    duplicate (Context& context, const T& value, Place line)
    {
        if constexpr (HasArrays<T>::value)
        {
            return copyAt (line, context, value);
        }
        else
        {
            return value;
        }
    }

    /** A field of an '@immutable' object for a copy of it. An array can be the same one. */
    template <class T>
    T
    share (Context& context, const T& value)
    {
        if constexpr (HasShareTo<T>::value)
        {
            return value.shareTo (context);
        }
        else
        {
            return copy (context, value);
        }
    }

    /** The object can be of a class that is not '@immutable', but nobody can change it here. */
    template <class T>
    Box<T>
    share (Context& context, const Box<T>& value)
    {
        return canCount (context, &wholeOf (*value)) ? value : copy (context, value);
    }

    template <class T>
    Slice<T>
    share (Context& context, const Slice<T>& slice)
    {
        return slice.canShareIn (context) ? slice : copy (context, slice);
    }

    template <class T>
    Capped<T>
    share (Context& context, const Capped<T>& values)
    {
        return values.canShareIn (context) ? values : copy (context, values);
    }

    template <class T>
    std::optional<T>
    share (Context& context, const std::optional<T>& value)
    {
        return value.has_value () ? std::optional<T> (share (context, *value)) : std::nullopt;
    }

    template <class T>
    Box<T>
    copy (Context& context, const Box<T>& value)
    {
        const T& object = *value;
        return copy (context, object);
    }

    template <class T>
    std::enable_if_t<IS_WHOLE<T>, Box<T>>
    copy (Context& context, const T& value)
    {
        Object* object = wholeOf (value).copyTo (context);
        if constexpr (std::is_base_of<Object, T>::value)
        {
            return Box<T>::take (static_cast<T*> (object));
        }
        else
        {
            return Box<T>::take (dynamic_cast<T*> (object)); // only that finds an interface
        }
    }

    template <class T>
    std::enable_if_t<!IS_WHOLE<T>, T>
    copy (Context& context, const T& value)
    {
        if constexpr (std::is_arithmetic<T>::value || IsFloat<T>::value)
        {
            (void)context;
            return value;
        }
        else
        {
            return value.copyTo (context);
        }
    }

    template <class T>
    std::optional<T>
    copy (Context& context, const std::optional<T>& value)
    {
        return value.has_value () ? std::optional<T> (copy (context, *value)) : std::nullopt;
    }

    template <class T>
    Slice<T>
    copy (Context& context, const Slice<T>& slice)
    {
        const std::int64_t room = keepsRoom () ? slice.capacity () : slice.length ();
        if (room == 0)
        {
            return Slice<T> (context);
        }
        // if there is no memory for all of it, what is there already is freed
        Slice<T> result (allocate<T> (context, room, 0), 0, context);
        result.fillWith (
            slice.length (), [&] (std::int64_t i) { return copy (context, slice.get (i)); }, room);
        return result;
    }

    /**
     * Counts links once more, for a variable that can be outside of their context. An array of them
     * is made anew.
     */
    template <class T>
    T
    copyLinks (Context&, const T& links)
    {
        return links;
    }

    template <class T>
    Slice<T>
    copyLinks (Context& context, const Slice<T>& links)
    {
        if (links.length () == 0)
        {
            return Slice<T> (context);
        }
        Slice<T> result (allocate<T> (context, links.length (), 0), 0, context);
        result.fillWith (links.length (),
                         [&] (std::int64_t i) { return copyLinks (context, links.get (i)); });
        return result;
    }

    template <class T>
    Capped<T>
    copyLinks (Context& context, const Capped<T>& links)
    {
        Capped<T> result (context, links.capacity (), 0);
        for (std::int64_t i = 0; i < links.length (); ++i)
        {
            result.append (copyLinks (context, links.get (i)), 0);
        }
        return result;
    }

    template <class T, std::int64_t LENGTH>
    Fixed<T, LENGTH>
    copyLinks (Context& context, const Fixed<T, LENGTH>& links)
    {
        Fixed<T, LENGTH> result;
        for (std::int64_t i = 0; i < LENGTH; ++i)
        {
            result.data[i] = copyLinks (context, links.data[i]);
        }
        return result;
    }

    template <class T>
    std::optional<T>
    copyLinks (Context& context, const std::optional<T>& links)
    {
        return links.has_value () ? std::optional<T> (copyLinks (context, *links)) : std::nullopt;
    }

    /** The copy has as much room. */
    template <class T>
    Capped<T>
    copy (Context& context, const Capped<T>& values)
    {
        Capped<T> result (context, values.capacity (), 0);
        for (std::int64_t i = 0; i < values.length (); ++i)
        {
            result.append (copy (context, values.get (i)), 0);
        }
        return result;
    }

    /** An array without a name is only copied if something else has it too. */
    template <class T>
    Slice<T>
    copy (Context& context, Slice<T>&& slice)
    {
        if (std::is_trivially_copyable<T>::value && slice.isOnlyOneIn (context))
        {
            return std::move (slice);
        }
        return copy (context, static_cast<const Slice<T>&> (slice));
    }

    /** A copy that somebody wrote in the program, at this place. */
    template <class T>
    auto
    copyAt (Place place, Context& context, T&& value)
    {
        Place before = std::exchange (placeOfCopy (), place);
        struct Restore
        {
            Place place;
            ~Restore ()
            {
                placeOfCopy () = place;
            }
        } restore{before};
        return copy (context, std::forward<T> (value));
    }

    ////////////////////////////////////////////////////////////////////////////
    // Arithmetic that never overflows silently
    ////////////////////////////////////////////////////////////////////////////

    template <class T>
    T
    add (T left, T right, Place line)
    {
        T result;
        if (__builtin_add_overflow (left, right, &result))
        {
            error<ArithmeticError> (line, "the result of '+' does not fit");
        }
        return result;
    }

    template <class T>
    T
    subtract (T left, T right, Place line)
    {
        T result;
        if (__builtin_sub_overflow (left, right, &result))
        {
            error<ArithmeticError> (line, "the result of '-' does not fit");
        }
        return result;
    }

    template <class T>
    T
    multiply (T left, T right, Place line)
    {
        T result;
        if (__builtin_mul_overflow (left, right, &result))
        {
            error<ArithmeticError> (line, "the result of '*' does not fit");
        }
        return result;
    }

    template <class T>
    T
    divide (T left, T right, Place line)
    {
        if (right == 0)
        {
            error<ArithmeticError> (line, "division by zero");
        }
        if (std::is_signed<T>::value && right == T (-1))
        {
            return subtract<T> (0, left, line);
        }
        return static_cast<T> (left / right);
    }

    /** A remainder, where the right side is proved not to be 0. */
    template <class T>
    T
    remainder (T left, T right)
    {
        if (std::is_signed<T>::value && right == T (-1))
        {
            return 0;
        }
        return static_cast<T> (left % right);
    }

    template <class T>
    T
    remainder (T left, T right, Place line)
    {
        if (right == 0)
        {
            error<ArithmeticError> (line, "division by zero");
        }
        return remainder<T> (left, right);
    }

    template <class T>
    T
    negate (T value, Place line)
    {
        return subtract<T> (0, value, line);
    }

    /** Shifts to the left, where the count is proved to be right. Bits that do not fit are dropped.
     */
    template <class T, class Count>
    T
    shiftLeft (T value, Count count)
    {
        return static_cast<T> (std::uint64_t (value) << count);
    }

    /** Shifts to the right, which keeps the sign. */
    template <class T, class Count>
    T
    shiftRight (T value, Count count)
    {
        return static_cast<T> (value >> count);
    }

    template <class T, class Count>
    void
    checkShift (Count count, Place line)
    {
        if (count < Count (0) || std::uint64_t (count) >= sizeof (T) * 8)
        {
            error<ArithmeticError> (line, "there are not so many bits to shift");
        }
    }

    template <class T, class Count>
    T
    shiftLeft (T value, Count count, Place line)
    {
        checkShift<T> (count, line);
        return shiftLeft<T> (value, count);
    }

    template <class T, class Count>
    T
    shiftRight (T value, Count count, Place line)
    {
        checkShift<T> (count, line);
        return shiftRight<T> (value, count);
    }

    /** The highest or the lowest value of a type. */
    template <class T>
    T
    getLimit (bool isHigh)
    {
        return isHigh ? std::numeric_limits<T>::max () : std::numeric_limits<T>::min ();
    }

    template <class T>
    T
    saturatingAdd (T left, T right)
    {
        T result;
        return __builtin_add_overflow (left, right, &result) ? getLimit<T> (right >= T (0))
                                                             : result;
    }

    template <class T>
    T
    saturatingSub (T left, T right)
    {
        T result;
        return __builtin_sub_overflow (left, right, &result) ? getLimit<T> (right < T (0)) : result;
    }

    template <class T>
    T
    saturatingMul (T left, T right)
    {
        T result;
        return __builtin_mul_overflow (left, right, &result)
                   ? getLimit<T> ((left < T (0)) == (right < T (0)))
                   : result;
    }

    /** The character that starts at a position of some bytes, if they are UTF-8 there. */
    inline std::optional<char32_t>
    decode (std::string_view text, std::size_t position)
    {
        const std::uint8_t first = std::uint8_t (text[position]);
        if (first < 0x80)
        {
            return first;
        }
        const int more = first < 0xe0 ? 1 : first < 0xf0 ? 2 : 3; // the bytes after the first
        bool isValid =
            first >= 0xc2 && first < 0xf5 && std::size_t (more) < text.size () - position;
        char32_t number = first & (0x3f >> more);
        for (int i = 1; isValid && i <= more; ++i)
        {
            const std::uint8_t byte = std::uint8_t (text[position + std::size_t (i)]);
            isValid = (byte & 0xc0) == 0x80;
            number = number << 6 | (byte & 0x3f);
        }
        bool isTooShort = number < (more == 1 ? 0x80u : more == 2 ? 0x800u : 0x10000u);
        if (!isValid || isTooShort || number > 0x10ffff || (number >= 0xd800 && number < 0xe000))
        {
            return std::nullopt;
        }
        return number;
    }

    /** The character whose 1 to 4 bytes of UTF-8 start at a position. */
    inline char32_t
    characterAt (const Str& text, std::int64_t position, Place line)
    {
        const std::uint8_t first = byteAt (text, position, line);
        if (first < 0x80)
        {
            return first;
        }
        const std::optional<char32_t> character = decode (text.view (), std::size_t (position));
        if (!character)
        {
            error<ContractError> (line, "this text is not UTF-8"); // each text should be
        }
        return *character;
    }

    /** The character with a number. The halves of a pair in UTF-16 are none. */
    template <class From>
    char32_t
    toCharacter (From value, Place line)
    {
        std::uint32_t number;
        bool isTooLong = __builtin_add_overflow (value, From (0), &number);
        if (isTooLong || number > 0x10ffff || (number >= 0xd800 && number < 0xe000))
        {
            error<ArithmeticError> (line, "there is no character with this number");
        }
        return char32_t (number);
    }

    template <class To, class From>
    To
    convert (From value, Place line)
    {
        if constexpr (IsFloat<To>::value)
        {
            (void)line;
            return static_cast<To> (value);
        }
        else if constexpr (IsFloat<From>::value && !std::is_floating_point<From>::value)
        {
            return convert<To> (float (value), line);
        }
        else if constexpr (std::is_floating_point<From>::value)
        {
            // 2 to the power of the bits is exact, but the largest integer may not be
            From end = From (2) * From (std::numeric_limits<To>::max () / 2 + 1);
            value = std::trunc (value); // what is after the point does not count
            bool fits = value >= (std::is_signed<To>::value ? -end : From (0)) && value < end;
            if (!fits)
            {
                error<ArithmeticError> (line, "the number does not fit into the type");
            }
            return static_cast<To> (value);
        }
        else
        {
            To result;
            if (__builtin_add_overflow (value, From (0), &result))
            {
                error<ArithmeticError> (line, "the number does not fit into the type");
            }
            return result;
        }
    }

    ////////////////////////////////////////////////////////////////////////////
    // Everything else
    ////////////////////////////////////////////////////////////////////////////

    template <class Values, class Condition>
    bool
    forAll (const Values& values, Condition condition)
    {
        for (std::int64_t i = 0; !values.isEnd (i); ++i)
        {
            if (!condition (values.get (i)))
            {
                return false;
            }
        }
        return true;
    }

    template <class Values, class Condition>
    bool
    exists (const Values& values, Condition condition)
    {
        return !forAll (values, [&] (const auto& value) { return !condition (value); });
    }

    inline void
    checkSeparate (std::initializer_list<const void*> places, Place line)
    {
        for (const void* const* i = places.begin (); i != places.end (); ++i)
        {
            for (const void* const* j = places.begin (); j != i; ++j)
            {
                if (*i == *j)
                {
                    error<ContractError> (line,
                                          "the same element is changed through two parameters");
                }
            }
        }
    }

    /** A function changes one of these two objects, so they must not be the same. */
    template <class First, class Second>
    void
    requireOtherLink (const First& first, const Second& second, Place line)
    {
        if (static_cast<const void*> (&first.get ()) == static_cast<const void*> (&second.get ()))
        {
            error<ContractError> (line, "two links here lead to the same object, which changes");
        }
    }

    /**
     * Runs a finally block at the end of the block that it is in.
     *
     * The destructor runs it when the block ends in a normal way, also with return, break or
     * continue. An error can leave it then. C++ allows no exception to leave a destructor that runs
     * because of another one, so for exceptions and errors the block has to catch them and call run
     * ().
     */
    template <class Action>
    class Finally
    {
    public:
        explicit Finally (Action action)
            : m_action (std::move (action))
        {
        }

        Finally (const Finally&) = delete;
        Finally& operator= (const Finally&) = delete;

        ~Finally () noexcept (false)
        {
            if (!m_hasRun)
            {
                run ();
            }
        }

        void
        run ()
        {
            if (!m_hasRun)
            {
                m_hasRun = true;
                m_action ();
            }
        }

        /** The object that it releases has another owner now. */
        void
        dismiss ()
        {
            m_hasRun = true;
        }

    private:
        Action m_action;
        bool m_hasRun = false;
    };

    template <class Action>
    Finally<Action>
    finally (Action action)
    {
        return Finally<Action> (std::move (action));
    }

    ////////////////////////////////////////////////////////////////////////////
    // Tasks
    ////////////////////////////////////////////////////////////////////////////

    class Tasks;
    class AnyTask;

    /** Something in a queue, with memory of its own. */
    struct AnyMessage
    {
        virtual ~AnyMessage () = default;

        std::unique_ptr<AnyMessage> next;
    };

    class Waiter;

    /**
     * Notices when all threads wait for each other. It counts those that can go on by themselves,
     * also since a time will be over. Whoever wakes another one counts it again, and not that one
     * itself, which can need a moment for that. So nobody can go on any more when there are none.
     */
    class Awake
    {
    public:
        /** Whether a test runs, which never expects this. */
        static bool&
        isTest ()
        {
            static bool isIt = false;
            return isIt;
        }

        static void
        add ()
        {
            s_count.fetch_add (1, std::memory_order_acq_rel); // 'fail' reads what all have done
        }

        /** The last one ends the program. What it waits for is known by then. */
        static void
        remove ()
        {
            if (s_count.fetch_sub (1, std::memory_order_acq_rel) == 1)
            {
                fail ();
            }
        }

        static void addWaiter (Waiter& waiter);
        static void removeWaiter (Waiter& waiter);

    private:
        static inline std::atomic<std::int64_t> s_count{1}; // 'main' is there from the start
        static inline std::mutex s_mutex;                   // for the list
        static inline Waiter* s_first = nullptr;            // the tasks, and not 'main'
        static inline Waiter* s_last = nullptr;

        typedef std::vector<std::pair<std::size_t, std::size_t>> Path;

        static Path findPath (const Waiter& waiter);
        static void writeErrors (const Waiter& waiter);
        [[noreturn]] static void fail ();

        friend class Turns;
    };

    /** What a thread waits with. Others wake it up, or ask it to stop. */
    class Waiter
    {
    public:
        Waiter () = default;
        Waiter (const Waiter&) = delete;
        Waiter& operator= (const Waiter&) = delete;

        Tasks* block = nullptr; // the innermost one of this thread
        int protection = 0;     // how many 'finally' and 'release ()' are around this
        std::unique_ptr<AnyMessage> message; // from a queue, until the next line takes it
        Place line = 0;                      // the last one of the program that could wait
        Place start = 0;                     // where the task was started
        const AnyTask* task = nullptr;       // whose thread it is, and none for 'main'
        Turns::Turn turn;

        static Waiter*&
        current ()
        {
            thread_local Waiter own;
            thread_local Waiter* waiter = &own;
            return waiter;
        }

        /** The one of the thread that runs 'main', once that has asked for it. */
        static Waiter&
        ofMain ()
        {
            static Waiter& waiter = *current ();
            return waiter;
        }

        /** Can come from any thread. */
        void
        ask ()
        {
            m_isAsked.store (true, std::memory_order_release);
            wake ();
        }

        void
        wake ()
        {
            wake ([] {});
        }

        /** Makes a change that who waits here sees as a whole, or not at all. */
        template <class Change>
        void
        wake (Change change)
        {
            std::lock_guard<std::mutex> lock (m_mutex); // who waits has looked already, or will
            change ();
            setAsleep (false);
            if (Turns::isOn ())
            {
                Turns::wake (*this);
                return;
            }
            m_changed.notify_one ();
        }

        bool
        isAsked () const
        {
            return m_isAsked.load (std::memory_order_acquire);
        }

        typedef std::chrono::steady_clock Clock; // it never goes back

        /**
         * Waits until a condition holds, or a time is over, if there is one.
         *
         * @param   what
         *          what it waits for, if all others wait too
         * @param   canStop
         *          whether the condition also holds if the time of a block is over. If not, that
         *          time does not help, and who waits cannot go on without others
         */
        template <class Until>
        void
        waitUntil (const char* what, Until until,
                   const std::optional<Clock::time_point>& limit = std::nullopt,
                   bool canStop = true)
        {
            Turns::pass ();
            std::unique_lock<std::mutex> lock (m_mutex);
            m_what = what; // only here, since others can look at it while this one sleeps
            for (;;)
            {
                // before the question, so that no end can come by unnoticed between the two
                std::optional<Clock::time_point> end = canStop ? findEnd () : std::nullopt;
                if (until () || (limit.has_value () && Turns::now () >= *limit))
                {
                    setAsleep (false);
                    return;
                }
                if (limit.has_value () && (!end.has_value () || *limit < *end))
                {
                    end = limit;
                }
                setAsleep (!end.has_value ());
                if (Turns::isOn ())
                {
                    lock.unlock (); // nobody else runs before this sleeps
                    Turns::sleep (*this, end);
                    lock.lock ();
                }
                else if (end.has_value ())
                {
                    m_changed.wait_until (lock, *end);
                }
                else
                {
                    m_changed.wait (lock);
                }
            }
        }

        /** When a time is over that starts now. */
        static Clock::time_point
        getEnd (std::chrono::nanoseconds limit)
        {
            const Clock::time_point now = Turns::now ();
            if (limit <= std::chrono::nanoseconds::zero ())
            {
                return now;
            }
            const Clock::time_point last = Clock::time_point::max ();
            return limit > last - now ? last : now + limit;
        }

        /**
         * When the next time is over of a block that a stop could go to. One that is over already
         * does not count: who waits knows that, and can still have to wait for tasks to end.
         */
        std::optional<Clock::time_point> findEnd () const;

        /** What has to end at a place where the thread waits. */
        struct Target
        {
            bool isFound = false;
            Tasks* block = nullptr; // or the task itself
        };

        Target findTarget (const AnyTask* awaited = nullptr) const;

        /** From here on a stop is on its way. Whoever calls this throws it, or an error instead. */
        void startStop (const Target& target);

        [[noreturn]] void
        stop (const Target& target)
        {
            startStop (target);
            throw Stop ();
        }

        /** Whether the thread stops at the next place where it can. */
        bool mustStop () const;

    private:
        friend class Awake;
        friend class Turns;

        std::mutex m_mutex;
        std::condition_variable m_changed;
        std::atomic<bool> m_isAsked{false};
        bool m_isAsleep = false;      // whether only others can wake it
        const char* m_what = nullptr; // it waits for
        Waiter* m_before = nullptr;   // in the list of Awake
        Waiter* m_next = nullptr;

        /** The caller has the lock. */
        void
        setAsleep (bool isAsleep)
        {
            if (m_isAsleep == isAsleep)
            {
                return;
            }
            m_isAsleep = isAsleep;
            if (isAsleep)
            {
                Awake::remove ();
            }
            else
            {
                Awake::add ();
            }
        }
    };

    inline void
    Awake::addWaiter (Waiter& waiter)
    {
        std::lock_guard<std::mutex> lock (s_mutex);
        waiter.m_before = s_last;
        (s_last == nullptr ? s_first : s_last->m_next) = &waiter;
        s_last = &waiter;
    }

    inline void
    Awake::removeWaiter (Waiter& waiter)
    {
        std::lock_guard<std::mutex> lock (s_mutex);
        (waiter.m_before == nullptr ? s_first : waiter.m_before->m_next) = waiter.m_next;
        (waiter.m_next == nullptr ? s_last : waiter.m_next->m_before) = waiter.m_before;
    }

    /** All others sleep and nobody wakes them, so this can look at them. */
    inline void
    Turns::begin (std::uint64_t number)
    {
        s_isOn = true;
        s_kind = number % 3;
        s_random = number;
        s_next = &Waiter::ofMain ();
        add (*s_next);
    }

    /** The same on each computer, which the classes of C++ do not promise. This is SplitMix64. */
    inline std::uint64_t
    Turns::getRandom ()
    {
        s_random += 0x9e3779b97f4a7c15u;
        std::uint64_t result = s_random;
        result = (result ^ (result >> 30)) * 0xbf58476d1ce4e5b9u;
        result = (result ^ (result >> 27)) * 0x94d049bb133111ebu;
        return result ^ (result >> 31);
    }

    /**
     * Chooses who is next, or nobody if all wait for each other. There are three ways to do that,
     * since each finds mistakes that the others hardly ever find: each step goes to anybody, or the
     * same one goes on for a while, or the one with the highest rank does, until it gets the lowest
     * one. So with the last, one can be far behind all others.
     *
     * @param   self
     *          who has the turn, if it can go on
     */
    inline Waiter*
    Turns::choose (Waiter* self)
    {
        constexpr std::uint64_t STEPS = 16; // about so many until somebody else goes on
        std::size_t count = 0;
        for (;;)
        {
            std::optional<Clock::time_point> first;
            for (Waiter* waiter : s_all)
            {
                Turn& turn = waiter->turn;
                if (!turn.canGoOn && turn.end.has_value ())
                {
                    turn.canGoOn = *turn.end <= s_time;
                    first = first.has_value () ? std::min (*first, *turn.end) : *turn.end;
                }
                count += turn.canGoOn;
            }
            if (count > 0)
            {
                break;
            }
            if (!first.has_value ())
            {
                return nullptr;
            }
            s_time = *first;
        }
        if (count == 1 && self != nullptr)
        {
            return self;
        }
        const bool isLonger = s_kind != 0 && self != nullptr;
        const bool hasChange = !isLonger || getRandom () % STEPS == 0;
        if (s_kind == 1 && !hasChange)
        {
            return self;
        }
        if (s_kind == 2 && isLonger && hasChange)
        {
            self->turn.rank = --s_lowest;
        }
        std::uint64_t position = s_kind == 2 ? 0 : getRandom () % count;
        Waiter* result = nullptr;
        for (Waiter* waiter : s_all)
        {
            if (!waiter->turn.canGoOn)
            {
                continue;
            }
            if (s_kind == 2)
            {
                result =
                    result == nullptr || waiter->turn.rank > result->turn.rank ? waiter : result;
            }
            else if (position-- == 0)
            {
                return waiter;
            }
        }
        return result;
    }

    inline void
    Turns::give (Waiter& next)
    {
        std::lock_guard<std::mutex> lock (s_mutex);
        s_next = &next;
        next.turn.hasCome.notify_one ();
    }

    /** For a thread that cannot go on before somebody lets it. */
    inline void
    Turns::giveAndWait (Waiter& self)
    {
        self.turn.canGoOn = false;
        Waiter* next = choose (nullptr);
        if (next == nullptr)
        {
            Awake::fail ();
        }
        if (next != &self)
        {
            give (*next);
            enter (self);
        }
        self.turn.end.reset ();
        self.turn.place = nullptr;
    }

    inline void
    Turns::passTurn ()
    {
        constexpr Clock::duration STEP = std::chrono::microseconds (10);
        // the time can be at its end, after a wait with a limit that is as long as possible
        s_time += std::min (STEP, Clock::time_point::max () - s_time);
        Waiter& self = *Waiter::current ();
        Waiter* next = choose (&self);
        if (next != &self)
        {
            give (*next);
            enter (self);
        }
    }

    inline void
    Turns::enter (Waiter& waiter)
    {
        std::unique_lock<std::mutex> lock (s_mutex);
        waiter.turn.hasCome.wait (lock, [&] { return s_next == &waiter; });
    }

    inline void
    Turns::sleep (Waiter& waiter, const std::optional<Clock::time_point>& end)
    {
        waiter.turn.end = end;
        giveAndWait (waiter);
    }

    inline void
    Turns::wake (Waiter& waiter)
    {
        // what it waits for in a 'waitFor' is not this
        waiter.turn.canGoOn = waiter.turn.canGoOn || waiter.turn.place == nullptr;
    }

    inline void
    Turns::waitFor (const void* place, const char* what)
    {
        Waiter& self = *Waiter::current ();
        self.m_what = what;
        self.turn.place = place;
        giveAndWait (self);
    }

    inline void
    Turns::free (const void* place)
    {
        for (Waiter* waiter : s_all)
        {
            waiter->turn.canGoOn = waiter->turn.canGoOn || waiter->turn.place == place;
        }
    }

    inline void
    Turns::add (Waiter& waiter)
    {
        if (s_isOn)
        {
            waiter.turn.rank = std::int64_t (getRandom () >> 2);
            s_all.push_back (&waiter);
        }
    }

    inline void
    Turns::remove (Waiter& waiter)
    {
        if (s_isOn) // or several threads could be here at once
        {
            s_all.erase (std::remove (s_all.begin (), s_all.end (), &waiter), s_all.end ());
        }
    }

    inline void
    Turns::leave (Waiter& waiter)
    {
        if (!s_isOn)
        {
            return;
        }
        remove (waiter);
        Waiter* next = choose (nullptr);
        if (next == nullptr)
        {
            Awake::fail ();
        }
        give (*next); // after this, who waits for the thread can free all that it has
    }

    /** Remembers the line of the program, before something in it that can wait. */
    inline void
    waitsAt (Place line)
    {
        Waiter::current ()->line = line;
    }

    /** A function that can wait. After it, the line of its caller counts again. */
    class WaitingCall
    {
    public:
        WaitingCall ()
            : m_waiter (*Waiter::current ())
            , m_line (m_waiter.line)
        {
        }

        WaitingCall (const WaitingCall&) = delete;
        WaitingCall& operator= (const WaitingCall&) = delete;

        ~WaitingCall ()
        {
            m_waiter.line = m_line;
        }

    private:
        Waiter& m_waiter;
        const Place m_line;
    };

    /** In a 'finally' or a 'release ()', a wait ends as if nobody had asked for a stop. */
    class Protected
    {
    public:
        Protected ()
            : m_waiter (*Waiter::current ())
        {
            ++m_waiter.protection;
        }

        Protected (const Protected&) = delete;
        Protected& operator= (const Protected&) = delete;

        ~Protected ()
        {
            --m_waiter.protection;
        }

    private:
        Waiter& m_waiter;
    };

    /** What 'Task.isStopped ()' returns. */
    inline bool
    isStopped ()
    {
        Turns::pass ();
        return Waiter::current ()->mustStop ();
    }

    /** A call that runs in a thread of its own, with a context of its own. */
    class AnyTask
    {
    public:
        explicit AnyTask (Tasks& block)
            : m_block (block)
        {
        }

        AnyTask (const AnyTask&) = delete;
        AnyTask& operator= (const AnyTask&) = delete;

        virtual ~AnyTask () = default;

        std::optional<Context> context{std::in_place}; // until only its error is left
        std::size_t number = 0; // when it has started, among those of its block
        bool isNamed = false;   // whether a 'get ()' can still come
        bool hasMemory = false; // whether its result can have memory of its context

        /** Frees the arguments and the result. They can have memory of other tasks. */
        virtual void clear () = 0;

        /** Frees all but its error, which has no memory of a context. It has to be over. */
        void
        keepError ()
        {
            clear ();
            context.reset ();
        }

        /** Whether nothing refers to it or its memory any more. */
        bool
        isOver () const
        {
            return !isNamed && (m_isTaken ? !hasMemory : hasEnded ());
        }

        void
        start (Place line)
        {
            // as large as the stack of 'main' usually is, since other threads can get much less
            constexpr std::size_t STACK = std::size_t (8) << 20;
            pthread_attr_t options;
            bool isStarted = pthread_attr_init (&options) == 0;
            if (isStarted)
            {
                pthread_attr_setstacksize (&options, STACK);
                m_waiter.task = this;
                m_waiter.start = line;
                m_waiter.line = line;
                Turns::add (m_waiter);
                Awake::addWaiter (m_waiter);
                Awake::add ();
                isStarted = pthread_create (&m_thread, &options, &AnyTask::runThread, this) == 0;
                pthread_attr_destroy (&options);
                if (!isStarted)
                {
                    Awake::remove ();
                    Awake::removeWaiter (m_waiter);
                    Turns::remove (m_waiter);
                }
            }
            if (!isStarted)
            {
                error<OutOfMemoryError> (line, "there is no room for one more task");
            }
            m_isRunning = true;
            // or a loop that starts many would have all their threads before the first one can end
            Turns::pass ();
        }

        /** Asks the task to stop, and does not wait for that. */
        void
        stop ()
        {
            Turns::pass ();
            m_waiter.ask ();
        }

        /** Waits for the end. After that, all that the task has done can be seen here. */
        void
        wait ()
        {
            if (m_isRunning)
            {
                // no time limit ends this. The thread still has to end after it, but that waits for
                // nobody any more
                Waiter::current ()->waitUntil (
                    "the end of its tasks", [&] { return hasEnded (); }, std::nullopt, false);
                pthread_join (m_thread, nullptr);
                m_isRunning = false;
                if (!hasError ())
                {
                    reportErrors (Report::Print); // others took their place, and were caught
                }
            }
        }

        /** Whether only the memory of its result is still needed, which others have now. */
        bool
        isKept () const
        {
            return m_isTaken && hasMemory;
        }

        bool
        hasEnded () const
        {
            return m_hasEnded.load (std::memory_order_acquire);
        }

        bool
        hasError () const
        {
            return m_error != nullptr && !m_isException;
        }

        /** Tests want to know if the compiler has let a second 'get ()' through. */
        void
        take ()
        {
#ifdef LEVAIN_CHECK_FREED
            if (m_isTaken || m_waiter.isAsked ())
            {
                std::abort ();
            }
#endif
            Waiter& waiter = *Waiter::current ();
            Waiter::Target target;
            waiter.waitUntil ("the result of a task",
                              [&]
                              {
                                  target = waiter.findTarget (this);
                                  return target.isFound || hasEnded ();
                              });
            if (target.isFound)
            {
                waiter.stop (target); // the task still runs
            }
            m_isTaken = true;
            wait ();
            passError ();
        }

        /** Whether somebody here gets to know what the error says. */
        Report
        getReport () const
        {
            try
            {
                std::rethrow_exception (m_error);
            }
            catch (const Unwind& unwind)
            {
                return reports ()[std::size_t (unwind.number)];
            }
        }

        /** Writes the errors of the task, or lets the one do it who waits for this one. */
        void
        reportErrors (Report report)
        {
            if (isNeeded () && report != Report::Print && report != Report::Defer)
            {
                return; // the block gets the error too
            }
            if (report == Report::Defer)
            {
                deferredErrors ()->splice (deferredErrors ()->end (), m_errors);
            }
            else if (report == Report::Print)
            {
                writeErrors ();
            }
            m_errors.clear ();
        }

        void
        writeErrors () const
        {
            for (const std::exception_ptr& error : m_errors)
            {
                try
                {
                    std::rethrow_exception (error);
                }
                catch (const Unwind& unwind)
                {
                    printError (unwind);
                }
            }
        }

        /** Lets an error or an exception of the task go on here. Only one gets it. */
        void
        passError ()
        {
            if (m_error == nullptr)
            {
                return;
            }
            if (!m_isException)
            {
                // the task did not know whether somebody catches it here
                reportErrors (getReport ());
            }
            hasMemory = false; // there is no result
            if (isNeeded ())
            {
                std::rethrow_exception (m_error);
            }
            noteTaken ();
            std::rethrow_exception (std::exchange (m_error, nullptr));
        }

        Tasks&
        getBlock () const
        {
            return m_block;
        }

    protected:
        virtual void run () = 0;

    private:
        Tasks& m_block;
        Waiter m_waiter; // of its thread
        pthread_t m_thread = {};
        bool m_isRunning = false; // or nobody has waited for it yet
        std::atomic<bool> m_hasEnded{false};
        std::exception_ptr m_error;  // or its exception
        bool m_isException = false;  // which only 'get ()' hands on
        Errors m_errors;             // all to write, if nobody catches 'm_error'
        Errors m_place = Errors (1); // for 'm_error', when there is no memory left
        bool m_isTaken = false; // whether its 'get ()' has come by

        /** Whether its error is the reason for a stop, so that it goes on at the end of the block.
         */
        bool isNeeded () const;

        /** Somebody has its error now, so the block does not end because of it. */
        void noteTaken ();

        /** Lets the thread of the block know that it has ended. */
        void noteEnd ();

        static void*
        runThread (void* pointer)
        {
            AnyTask& task = *static_cast<AnyTask*> (pointer);
            currentPointer () = &*task.context;
            Waiter::current () = &task.m_waiter;
            Reports kinds;
            kinds.fill (Report::Defer);
            setReports (kinds);
            deferredErrors () = &task.m_errors;
            if (Turns::isOn ())
            {
                Turns::enter (task.m_waiter);
            }
            try
            {
                task.run ();
            }
            catch (const Stop&)
            {
                // nobody wants its result
            }
            catch (const Unwind&)
            {
                task.m_error = std::current_exception ();
                if (std::find (task.m_errors.rbegin (), task.m_errors.rend (), task.m_error) ==
                    task.m_errors.rend ())
                {
                    task.m_place.front () = task.m_error;
                    task.m_errors.splice (task.m_errors.end (), task.m_place);
                }
            }
            catch (...)
            {
                task.m_error = std::current_exception ();
                task.m_isException = true;
            }
            Turns::pass ();
            Awake::removeWaiter (task.m_waiter);
            task.noteEnd ();
            if (Turns::isOn ())
            {
                Awake::remove ();
                Turns::leave (task.m_waiter); // only now can another one go on
                return nullptr;
            }
            Awake::remove (); // the one that has started it can sleep again already
            return nullptr;
        }
    };

    template <class T> class Task : public AnyTask
    {
    public:
        using AnyTask::AnyTask;

        T
        get ()
        {
            take ();
            return std::move (*m_result);
        }

    protected:
        std::optional<T> m_result;
    };

    template <> class Task<void> : public AnyTask
    {
    public:
        using AnyTask::AnyTask;

        void
        get ()
        {
            take ();
        }
    };

    /** The name of a task. When it goes away, nobody can ask for the result any more. */
    template <class T> class NamedTask
    {
    public:
        explicit NamedTask (Task<T>& task)
            : m_task (task)
        {
        }

        NamedTask (const NamedTask&) = delete;
        NamedTask& operator= (const NamedTask&) = delete;

        ~NamedTask ()
        {
            m_task.isNamed = false;
        }

        T
        get ()
        {
            return m_task.get ();
        }

        void
        stop ()
        {
            m_task.stop ();
        }

    private:
        Task<T>& m_task;
    };

    /** A task with its arguments. Whoever has started it makes them, and frees them. */
    template <class T, class Action> class StartedTask final : public Task<T>
    {
    public:
        using Task<T>::Task;

        std::optional<Action> action;

        void
        clear () override
        {
            action.reset ();
            if constexpr (!std::is_void<T>::value)
            {
                this->m_result.reset ();
            }
        }

    protected:
        void
        run () override
        {
            if constexpr (std::is_void<T>::value)
            {
                (*action) ();
            }
            else
            {
                this->m_result.emplace ((*action) ());
            }
        }
    };

    /** The tasks of a 'tasks' block. All of this runs in the thread of the block. */
    class Tasks
    {
    public:
        explicit Tasks (Place line, std::optional<std::chrono::nanoseconds> limit = std::nullopt)
            : m_line (line)
            , m_end (limit.has_value () ? std::optional (Waiter::getEnd (*limit)) : std::nullopt)
            , m_waiter (*Waiter::current ())
            , m_outer (std::exchange (m_waiter.block, this))
            , m_protection (m_waiter.protection)
            , m_before (stopping ())
            , m_reports (reports ())
        {
        }

        Tasks (const Tasks&) = delete;
        Tasks& operator= (const Tasks&) = delete;

        ~Tasks ()
        {
            wait ();
            m_waiter.block = m_outer;
            m_tasks.splice (m_tasks.end (), m_done);
            for (const auto& task : m_tasks)
            {
                task->clear ();
            }
            m_tasks.clear ();
        }

        /** 'make' gets the context of the task, and returns the call with its arguments. */
        template <class T, class Make>
        Task<T>&
        start (Place line, Make make, bool isNamed)
        {
            typedef StartedTask<T, decltype (make (std::declval<Context&> ()))> Started;
            release ();
            try
            {
                auto task = std::make_unique<Started> (*this);
                task->number = m_count++;
                task->isNamed = isNamed;
                task->hasMemory =
                    !std::is_void<T>::value && !std::is_trivially_destructible<T>::value;
                {
                    Context* outer = std::exchange (currentPointer (), &*task->context);
                    struct Reset
                    {
                        Context* outer;

                        ~Reset ()
                        {
                            currentPointer () = outer;
                        }
                    } reset{outer};
                    task->action.emplace (make (*task->context));
                }
                Started& result = *task;
                m_tasks.push_back (std::move (task));
                m_isWaitedFor = false;
                m_running.fetch_add (1, std::memory_order_relaxed);
                try
                {
                    result.start (line);
                }
                catch (...)
                {
                    m_running.fetch_sub (1, std::memory_order_relaxed);
                    m_tasks.pop_back ();
                    throw;
                }
                if (m_isAsked)
                {
                    result.stop ();
                }
                return result;
            }
            catch (const std::bad_alloc&)
            {
                error<OutOfMemoryError> (line, "out of memory");
            }
        }

        /** Whether its tasks had to stop. */
        bool
        isAsked () const
        {
            return m_isAsked;
        }

        /** Something leaves the block before its end, so nobody wants the results any more. */
        void
        leave ()
        {
            m_isLeft = true;
            ask ();
        }

        /**
         * Waits for all. If this thread has to stop, or one of the tasks has failed, it asks the
         * others to stop too. It leaves the block only after that, in 'finish'.
         */
        void
        wait ()
        {
            if (m_isWaitedFor)
            {
                return; // each name that a task was lent waits too
            }
            m_waiter.line = m_line; // nothing in the program says that it waits here
            auto haveEnded = [&]
            {
                return m_running.load (std::memory_order_acquire) == 0;
            };
            if (!m_isAsked)
            {
                // what has ended this wait counts, also if the last task ends a moment later
                Waiter::Target target;
                m_waiter.waitUntil ("the end of its tasks",
                                    [&]
                                    {
                                        if (haveEnded ())
                                        {
                                            return true;
                                        }
                                        target = m_waiter.findTarget ();
                                        return target.isFound;
                                    });
                if (target.isFound)
                {
                    m_isTimedOut = target.block == this && m_failed.load () == 0;
                    ask ();
                }
                startOuterStop (); // what is released after this is a part of it
            }
            for (const auto& task : m_tasks)
            {
                task->wait ();
            }
            m_isWaitedFor = true;
        }

        /**
         * Waits for all, and lets the first error go on that nobody has got yet. Of the others,
         * only the messages are left, if nobody catches the first one. Without one, this is a place
         * where the thread can stop.
         */
        void
        finish ()
        {
            wait ();
            startOuterStop (); // an error of a task takes its place
            if (m_isTarget)
            {
                stopping () = m_before; // it came as far as it had to
            }
            m_tasks.splice (m_tasks.end (), m_done);
            m_tasks.sort ([] (const auto& left, const auto& right)
                          { return left->number < right->number; });
            AnyTask* first = nullptr;
            Report report = Report::Nobody;
            for (const auto& task : m_tasks)
            {
                if (!task->hasError ())
                {
                    continue;
                }
                if (first == nullptr)
                {
                    first = task.get ();
                    report = first->getReport ();
                }
                else
                {
                    task->reportErrors (report); // if nobody catches the first one, all are written
                }
            }
            if (first != nullptr)
            {
                first->passError ();
            }
            if (m_isStopping && !m_isLeft)
            {
                throw Stop ();
            }
            if (m_isTimedOut && !m_isStopping && (!m_isLeft || isLeftByStop ()))
            {
                throw TimeoutError ();
            }
        }

    private:
        friend class Awake;
        friend class Waiter;
        friend class AnyTask;

        const Place m_line;
        const std::optional<Waiter::Clock::time_point> m_end; // when its time is over
        Waiter& m_waiter; // of the thread that runs the block
        Tasks* m_outer;   // the next one around this in the same thread
        int m_protection; // how many 'finally' and 'release ()' are around it
        const Stopping m_before;
        const Reports m_reports; // who gets to know of an error that leaves it
        std::atomic<std::size_t> m_running{0};
        std::atomic<std::size_t> m_failed{0}; // those with an error that nobody has got yet
        bool m_isAsked = false;               // whether its tasks have to stop
        bool m_isTimedOut = false;            // whether that is since its time is over
        bool m_isLeft = false;                // whether something else is on its way out of it
        bool m_isTarget = false;              // whether a stop goes up to its end
        bool m_isStopping = false; // whether its end is where a stop has started that goes further

        std::list<std::unique_ptr<AnyTask>> m_tasks;
        std::list<std::unique_ptr<AnyTask>> m_done; // over, but their errors or results are needed
        bool m_isWaitedFor = true;                  // whether all have ended
        std::size_t m_count = 0;                      // how many have started
        std::size_t m_limit = 16; // how many there can be before it looks for those that ended

        /**
         * Whether the time of this block is over.
         *
         * @param   now
         *          the time, if somebody has looked already. Who compares several blocks has to look
         *          only once, since more of them can be over a moment later
         */
        bool
        isOver (std::optional<Waiter::Clock::time_point>& now) const
        {
            if (!m_end.has_value ())
            {
                return false;
            }
            now = now.has_value () ? now : Turns::now ();
            return *now >= *m_end;
        }

        /** Whether what leaves the block is the stop that its time limit has started. */
        bool
        isLeftByStop () const
        {
            try
            {
                std::rethrow_exception (std::current_exception ()); // it is there if it is left
            }
            catch (const Stop&)
            {
                return true;
            }
            catch (...)
            {
                return false; // an error has taken its place
            }
        }

        /** If the thread has to stop here, and not only because one of these tasks has failed. */
        void
        startOuterStop ()
        {
            const Waiter::Target target =
                m_isLeft || m_isStopping ? Waiter::Target () : m_waiter.findTarget ();
            if (target.isFound && target.block != this)
            {
                m_isStopping = true;
                m_waiter.startStop (target);
            }
        }

        void
        ask ()
        {
            m_isAsked = true;
            for (const auto& task : m_tasks)
            {
                task->stop ();
            }
        }

        /**
         * Releases the tasks that are over, so that a server can start one for each request. An
         * error stays until the end of the block, without the arguments and the memory of its task.
         * The memory of a result stays too.
         */
        void
        release ()
        {
            if (m_tasks.size () < m_limit)
            {
                return;
            }
            for (auto i = m_tasks.begin (); i != m_tasks.end ();)
            {
                const auto place = i++;
                AnyTask& task = **place;
                if (task.isKept ())
                {
                    m_done.splice (m_done.end (), m_tasks, place);
                    continue;
                }
                if (!task.isOver ())
                {
                    continue;
                }
                task.wait ();
                if (task.hasError ())
                {
                    task.keepError ();
                    m_done.splice (m_done.end (), m_tasks, place);
                }
                else
                {
                    m_tasks.erase (place);
                }
            }
            m_limit = std::max (std::size_t (16), 2 * m_tasks.size ());
        }
    };

    inline bool
    AnyTask::isNeeded () const
    {
        return m_block.m_isTarget;
    }

    inline void
    AnyTask::noteTaken ()
    {
        if (!m_isException)
        {
            m_block.m_failed.fetch_sub (1, std::memory_order_relaxed);
        }
    }

    inline void
    AnyTask::noteEnd ()
    {
        Tasks& block = m_block;
        const bool hasFailed = hasError ();
        // the block waits for the end of the thread before all of this goes away
        block.m_waiter.wake (
            [&]
            {
                m_hasEnded.store (true, std::memory_order_release);
                if (hasFailed)
                {
                    block.m_failed.fetch_add (1, std::memory_order_release);
                }
                block.m_running.fetch_sub (1, std::memory_order_release);
            });
    }

    /**
     * What has to end: the task if somebody asked for it, or the outermost block in which a task has
     * failed, or else the block whose time was over first.
     *
     * @param   awaited
     *          the task whose 'get ()' this is, which hands on its own error
     */
    inline Waiter::Target
    Waiter::findTarget (const AnyTask* awaited) const
    {
        if (protection == 0 && isAsked ())
        {
            return {true, nullptr};
        }
        Tasks* failed = nullptr;
        Tasks* over = nullptr; // the one whose time was over first, whenever this is asked
        std::optional<Clock::time_point> now; // most blocks have no limit
        for (Tasks* next = block; next != nullptr; next = next->m_outer)
        {
            if (next->m_protection != protection)
            {
                continue;
            }
            const bool isOwn = awaited != nullptr && &awaited->getBlock () == next &&
                               awaited->hasEnded () && awaited->hasError ();
            const std::size_t own = isOwn ? 1 : 0; // others can have failed too
            if (next->m_failed.load (std::memory_order_acquire) > own)
            {
                failed = next;
            }
            if (next->isOver (now) && (over == nullptr || *next->m_end <= *over->m_end))
            {
                over = next;
            }
        }
        Tasks* const target = failed != nullptr ? failed : over; // an error says more
        return {target != nullptr, target};
    }

    inline std::optional<Waiter::Clock::time_point>
    Waiter::findEnd () const
    {
        std::optional<Clock::time_point> first;
        std::optional<Clock::time_point> now; // most blocks have no limit
        for (const Tasks* next = block; next != nullptr; next = next->m_outer)
        {
            if (next->m_protection != protection || !next->m_end.has_value ())
            {
                continue;
            }
            now = now.has_value () ? now : Turns::now ();
            if (*next->m_end > *now && (!first.has_value () || *next->m_end < *first))
            {
                first = next->m_end;
            }
        }
        return first;
    }

    inline bool
    Waiter::mustStop () const
    {
        bool hasFailed = false;
        std::optional<Clock::time_point> now;
        for (const Tasks* next = block; next != nullptr; next = next->m_outer)
        {
            hasFailed = hasFailed || next->m_failed.load (std::memory_order_acquire) != 0 ||
                        next->isOver (now);
        }
        return hasFailed || isAsked ();
    }

    inline void
    Waiter::startStop (const Target& target)
    {
        static std::atomic<std::size_t> count{0};
        Reports outside;
        outside.fill (Report::Defer); // a task leaves its errors to the one who waits for it
        if (target.block != nullptr)
        {
            target.block->m_isTarget = true;
            target.block->m_isTimedOut =
                target.block->m_failed.load (std::memory_order_acquire) == 0;
            outside = target.block->m_reports;
        }
        stopping () = {count.fetch_add (1, std::memory_order_relaxed) + 1, outside};
    }

    /** Which task it is, from 'main' on: for each one the depth of its block, and its number there.
     */
    inline Awake::Path
    Awake::findPath (const Waiter& waiter)
    {
        Path path;
        for (const AnyTask* task = waiter.task; task != nullptr;)
        {
            const Tasks& block = task->getBlock ();
            std::size_t depth = 0;
            for (const Tasks* outer = block.m_outer; outer != nullptr; outer = outer->m_outer)
            {
                ++depth;
            }
            path.emplace_back (depth, task->number);
            task = block.m_waiter.task;
        }
        std::reverse (path.begin (), path.end ());
        return path;
    }

    /** The errors of all tasks in the blocks of a thread that waits. */
    inline void
    Awake::writeErrors (const Waiter& waiter)
    {
        for (const Tasks* block = waiter.block; block != nullptr; block = block->m_outer)
        {
            std::vector<const AnyTask*> tasks; // those that are over can be in any order
            for (const auto* some : {&block->m_done, &block->m_tasks})
            {
                for (const std::unique_ptr<AnyTask>& task : *some)
                {
                    tasks.push_back (task.get ());
                }
            }
            std::sort (tasks.begin (), tasks.end (), [] (const AnyTask* left, const AnyTask* right)
                       { return left->number < right->number; });
            for (const AnyTask* task : tasks)
            {
                task->writeErrors ();
            }
        }
    }

    inline void
    Awake::fail ()
    {
        std::lock_guard<std::mutex> lock (s_mutex);
        const Waiter& main = Waiter::ofMain ();
        // tasks of several threads come in any order, and the same mistake should look the same
        std::vector<const Waiter*> waiters;
        for (const Waiter* waiter = s_first; waiter != nullptr; waiter = waiter->m_next)
        {
            waiters.push_back (waiter);
        }
        const auto getOrder = [] (const Waiter* waiter)
        {
            return std::make_tuple (std::string (waiter->start.getFile ()), waiter->start.line,
                                    std::string (waiter->line.getFile ()), waiter->line.line,
                                    std::string (waiter->m_what), findPath (*waiter));
        };
        std::sort (waiters.begin (), waiters.end (), [&] (const Waiter* left, const Waiter* right)
                   { return getOrder (left) < getOrder (right); });
        // what has gone wrong before is the reason more often than not
        writeErrors (main);
        for (const Waiter* waiter : waiters)
        {
            writeErrors (*waiter);
        }
        printError (main.line.getFile (), main.line.line,
                    "all tasks wait for each other, so none of them can go on", "");
        std::fprintf (stderr, "    %s:%d: %s waits for %s\n", main.line.getFile (), main.line.line,
                      isTest () ? "the test" : "'main'", main.m_what);
        for (const Waiter* waiter : waiters)
        {
            std::fprintf (stderr, "    %s:%d: the task that was started at %s:%d waits for %s\n",
                          waiter->line.getFile (), waiter->line.line, waiter->start.getFile (),
                          waiter->start.line, waiter->m_what);
        }
        std::fflush (stderr);
        std::_Exit (isTest () ? 5 : 1); // what is left cannot be released without waiting
    }

    /**
     * Runs the rounds of a '@parallel' loop. The array is divided into the same parts on each
     * computer, and each of them is a task. A part ends with its first exception, and the others go
     * on, so it does not depend on timing either what is done then. Of several exceptions, the one
     * of the first part goes on.
     *
     * @param   rounds
     *          runs a part, and gets the context for it, its first index, and the one after it
     */
    template <class Rounds>
    void
    runRounds (Place line, std::int64_t length, const Rounds& rounds)
    {
        constexpr std::int64_t PARTS = 16;
        if (length <= 0)
        {
            return;
        }
        Waiter::current ()->line = line;
        Tasks tasks (line);
        std::array<Task<void>*, std::size_t (PARTS)> parts{};
        const std::int64_t count = std::min (PARTS, length);
        for (std::int64_t i = 0; i < count; ++i)
        {
            // the first ones have one more, if the length cannot be divided
            const std::int64_t first = i * (length / count) + std::min (i, length % count);
            const std::int64_t end = first + length / count + (i < length % count ? 1 : 0);
            parts[std::size_t (i)] = &tasks.start<void> (
                line,
                [&] (Context& context)
                {
                    return [&rounds, own = &context, first, end] () -> void
                    {
                        rounds (*own, first, end);
                    };
                },
                true);
        }
        tasks.wait (); // so an error comes before any exception, whatever was faster
        const auto end = parts.begin () + count;
        // nobody gets the results of tasks that had to stop, and 'finish' lets the stop go on
        if (!tasks.isAsked () &&
            std::none_of (parts.begin (), end, [] (const auto* part) { return part->hasError (); }))
        {
            try
            {
                std::for_each (parts.begin (), end, [] (auto* part) { part->get (); });
            }
            catch (...)
            {
                tasks.leave ();
                tasks.finish ();
                throw;
            }
        }
        tasks.finish ();
    }

    /** Waits before what was declared in front of it goes away. */
    class TasksGuard
    {
    public:
        explicit TasksGuard (Tasks& tasks)
            : m_tasks (tasks)
            , m_count (std::uncaught_exceptions ())
        {
        }

        TasksGuard (const TasksGuard&) = delete;
        TasksGuard& operator= (const TasksGuard&) = delete;

        ~TasksGuard ()
        {
            if (std::uncaught_exceptions () > m_count)
            {
                m_tasks.leave ();
            }
            m_tasks.wait ();
        }

    private:
        Tasks& m_tasks;
        int m_count; // of the exceptions that are on their way already
    };

    /** Whether the exception that a 'catch' has now is of a class, or of one that inherits from it.
     */
    template <class Exception>
    bool
    isThrown ()
    {
        try
        {
            throw;
        }
        catch (const Exception&)
        {
            return true;
        }
        catch (...)
        {
            return false;
        }
    }

    /** Checks that no error has left an object in the middle of a change. */
    inline void
    checkWhole (bool isBroken, Place line, const char* name)
    {
        if (isBroken)
        {
            error<BrokenObjectError> (
                line, "an error has left this object in the middle of a change", name);
        }
    }

    /** The lock of a SharedContext<T>. It stays at its address when that moves. */
    class Monitor
    {
    public:
        explicit Monitor (Place line)
            : m_state (new (std::nothrow) State ())
        {
            if (m_state == nullptr)
            {
                error<OutOfMemoryError> (line, "out of memory");
            }
        }

        /** How many have a number for changing the object, or wait to read it. For tests. */
        std::uint64_t
        countLine () const
        {
            const std::lock_guard<std::mutex> lock (m_state->mutex);
            return m_state->lastWriter - m_state->changes +
                   std::uint64_t (m_state->waitingReaders);
        }

    protected:
        Monitor (Place line, bool isForReaders)
            : Monitor (line)
        {
            m_state->isForReaders = isForReaders;
        }

    private:
        friend class Locked;
        friend class ChangingLock;
        template <class... Locks> friend void wait (Locks&... locks);
        template <class... Locks> friend void take (Place line, Locks&... locks);

        /** A thread whose 'when' does not hold yet. It is in the stack of that thread. */
        struct Waiting
        {
            Waiter& waiter;
            bool isWoken; // only its waiter knows who can look at it
            Waiting* next;
        };

        struct State
        {
            const std::uint64_t number = Turns::getNumber ();
            std::mutex mutex; // the lock itself, or only for the numbers below
            // whoever has the lock can look at this
            bool isBroken = false;
            // needs the mutex too if several can read
            Waiting* waiting = nullptr;

            // For a ReadWriteMonitor. Nobody has to wait forever: who waits to change the object
            // goes before new readers, and after each change, all readers that wait go on. Those
            // who change it have numbers and go in their order.
            bool isForReaders = false;
            std::int64_t readers = 0; // who have the lock
            std::int64_t waitingReaders = 0;
            std::uint64_t lastWriter = 0; // the number that was given out last
            std::uint64_t changes = 0;    // how many have had their turn
            std::condition_variable forReaders;
            std::condition_variable forWriters;
            bool isTaken = false; // only if threads take turns, and then not the mutex

            /** Waits for one of the numbers above, which others change with the mutex. */
            template <class Until>
            void
            waitFor (std::unique_lock<std::mutex>& lock, std::condition_variable& changed,
                     Until until)
            {
                if (!Turns::isOn ())
                {
                    changed.wait (lock, until);
                    return;
                }
                lock.unlock (); // nobody gives the turn away with it, and only who has it changes
                                // them
                while (!until ())
                {
                    Turns::waitFor (this, "a lock");
                }
                lock.lock ();
            }

            void
            lock (bool isReading)
            {
                if (!isForReaders)
                {
                    if (!Turns::isOn ())
                    {
                        mutex.lock ();
                        return;
                    }
                    while (isTaken) // it promises no order, so anybody can get it next
                    {
                        Turns::waitFor (this, "a lock");
                    }
                    isTaken = true;
                    return;
                }
                std::unique_lock<std::mutex> lock (mutex);
                if (!isReading)
                {
                    const std::uint64_t number = ++lastWriter;
                    waitFor (lock, forWriters,
                             [&] { return readers == 0 && number == changes + 1; });
                }
                else if (lastWriter != changes) // somebody changes it, or waits for that
                {
                    ++waitingReaders;
                    waitFor (lock, forReaders, [this, now = changes] { return changes != now; });
                }
                else
                {
                    ++readers;
                }
            }

            void
            unlock (bool isReading)
            {
                if (Turns::isOn ())
                {
                    Turns::free (this); // they look again when it is their turn, which is later
                }
                if (!isForReaders)
                {
                    if (Turns::isOn ())
                    {
                        isTaken = false;
                        return;
                    }
                    mutex.unlock ();
                    return;
                }
                std::lock_guard<std::mutex> lock (mutex);
                if (isReading)
                {
                    --readers;
                }
                else
                {
                    readers = std::exchange (waitingReaders, 0); // they have the lock now
                    ++changes;
                    forReaders.notify_all ();
                }
                if (readers == 0)
                {
                    forWriters.notify_all (); // only one of them is the next
                }
            }

            /** What protects the list of those that wait, for who has the lock already. */
            std::unique_lock<std::mutex>
            keepList ()
            {
                return isForReaders ? std::unique_lock<std::mutex> (mutex)
                                    : std::unique_lock<std::mutex> ();
            }
        };

        std::unique_ptr<State> m_state;
    };

    /** The lock of a ReadWriteContext<T>, which several threads can have for reading. */
    class ReadWriteMonitor : public Monitor
    {
    public:
        explicit ReadWriteMonitor (Place line)
            : Monitor (line, true)
        {
        }
    };

    /**
     * The number of an Atomic<T>. All changes have one order for all threads, which is what C++
     * does if nobody asks for less.
     */
    template <class T> class Atomic
    {
    public:
        Atomic (T value)
            : m_value (value)
        {
        }

        /** Only its owner moves it, when no other task can know it yet. */
        Atomic (Atomic&& other) noexcept
            : m_value (other.m_value.load ())
        {
        }

        T
        get () const
        {
            Turns::pass ();
            return m_value.load ();
        }

        void
        set (T value) const
        {
            Turns::pass ();
            m_value.store (value);
        }

        bool
        compareAndSet (T expected, T value) const
        {
            Turns::pass ();
            return m_value.compare_exchange_strong (expected, value);
        }

        static bool
        canAdd (T value, T number)
        {
            T sum;
            return !addTo (value, number, sum);
        }

        /** Adds it if the sum fits, and returns what was there before. */
        T
        getAndAdd (T number) const
        {
            Turns::pass ();
            T before = m_value.load ();
            T sum;
            while (!addTo (before, number, sum) && !m_value.compare_exchange_weak (before, sum))
            {
            }
            return before;
        }

    private:
        mutable std::atomic<T> m_value; // it is 'const' for all that Levain knows

        static_assert (std::atomic<T>::is_always_lock_free, "the number needs no lock");

        /** Returns whether the sum does not fit. A 'bool' has none, and nobody calls it then. */
        static bool
        addTo (T value, T number, T& sum)
        {
            if constexpr (std::is_same<T, bool>::value)
            {
                sum = value;
                return number;
            }
            else
            {
                return __builtin_add_overflow (value, number, &sum);
            }
        }
    };

    /**
     * Has a lock from 'take' until its block ends. Nothing waits in such a block, so this is only a
     * short time, and a task that has to stop does not do so here, but for a 'when'.
     */
    class Locked
    {
    public:
        explicit Locked (const Monitor& monitor, bool isReading = false)
            : m_state (*monitor.m_state)
            , m_isReading (isReading)
        {
        }

        ~Locked ()
        {
            if (m_isTaken)
            {
                unlock ();
            }
        }

        Locked (const Locked&) = delete;
        Locked& operator= (const Locked&) = delete;

        template <class... Locks> friend void take (Place line, Locks&... locks);
        template <class... Locks> friend void look (Place line, Locks&... locks);
        template <class... Locks> friend void wait (Locks&... locks);

    protected:
        Monitor::State& m_state;

        /** Not if 'take' has ended with an error before that. */
        bool
        isTaken () const
        {
            return m_isTaken;
        }

    private:
        const bool m_isReading;
        bool m_isTaken = false;

        void
        lock ()
        {
            m_state.lock (m_isReading);
            m_isTaken = true;
        }

        void
        unlock ()
        {
            m_isTaken = false;
            m_state.unlock (m_isReading);
        }

        /** Puts the thread in the list of those that wait. */
        void
        enter (Monitor::Waiting& self)
        {
            const std::unique_lock<std::mutex> list = m_state.keepList ();
            self.next = m_state.waiting;
            m_state.waiting = &self;
        }

        void
        requireWhole (Place line) const
        {
            if (m_state.isBroken)
            {
                error<BrokenObjectError> (
                    line, "an error has left what this locks in the middle of a change");
            }
        }

        /** Puts all locks in an order that is the same for each task, so none waits for another. */
        template <std::size_t COUNT>
        static void
        sort (std::array<Locked*, COUNT>& locks)
        {
            std::sort (locks.begin (), locks.end (),
                       [] (const Locked* left, const Locked* right)
                       {
                           // the addresses decide, if nobody needs the same order in each run
                           const std::uint64_t one = left->m_state.number;
                           const std::uint64_t other = right->m_state.number;
                           return one != other ? one < other
                                               : std::less<const Monitor::State*> () (
                                                     &left->m_state, &right->m_state);
                       });
        }

        /** Takes the thread out of the list of those that wait, if nobody has done that. */
        void
        leave (const Monitor::Waiting& self)
        {
            const std::unique_lock<std::mutex> list = m_state.keepList ();
            if (self.isWoken)
            {
                return;
            }
            Monitor::Waiting** place = &m_state.waiting;
            while (*place != &self)
            {
                place = &(*place)->next;
            }
            *place = self.next;
        }
    };

    [[noreturn]] inline void
    failSame (Place line)
    {
        error<ContractError> (line,
                              "two of these are the same object, and each object is locked once");
    }

    /** The same check as in 'take', for a block that only reads a version of some of them. */
    inline void
    requireDifferent (Place line, std::initializer_list<const Monitor*> monitors)
    {
        for (const Monitor* const* one = monitors.begin (); one != monitors.end (); ++one)
        {
            if (std::find (monitors.begin (), one, *one) != one)
            {
                failSame (line);
            }
        }
    }

    template <class... Locks>
    void
    take (Place line, Locks&... locks)
    {
        std::array<Locked*, sizeof...(Locks)> sorted{&locks...};
        Locked::sort (sorted);
        for (std::size_t i = 1; i < sorted.size (); ++i)
        {
            if (&sorted[i - 1]->m_state == &sorted[i]->m_state)
            {
                failSame (line);
            }
        }
        Turns::pass ();
        for (Locked* lock : sorted)
        {
            lock->lock ();
        }
        (locks.requireWhole (line), ...);
    }

    /** Before each look at the condition of a 'when'. This is a place where a task can stop. */
    template <class... Locks>
    void
    look (Place line, Locks&... locks)
    {
        Waiter& waiter = *Waiter::current ();
        const Waiter::Target target = waiter.findTarget ();
        if (target.isFound)
        {
            waiter.stop (target);
        }
        (locks.requireWhole (line), ...);
    }

    /**
     * Gives the locks back until somebody has changed one of the objects, or the task has to stop.
     */
    template <class... Locks>
    void
    wait (Locks&... locks)
    {
        Waiter& waiter = *Waiter::current ();
        std::array<Locked*, sizeof...(Locks)> sorted{&locks...};
        Locked::sort (sorted);
        // one in the list of each lock
        std::array<Monitor::Waiting, sizeof...(Locks)> waiting{
            (static_cast<void> (locks), Monitor::Waiting{waiter, false, nullptr})...};
        for (std::size_t i = 0; i < sorted.size (); ++i)
        {
            sorted[i]->enter (waiting[i]);
        }
        for (Locked* lock : sorted)
        {
            lock->unlock ();
        }
        waiter.waitUntil (
            "a change of what a 'synchronized' block looks at",
            [&]
            {
                return std::any_of (waiting.begin (), waiting.end (),
                                    [] (const Monitor::Waiting& one) { return one.isWoken; }) ||
                       waiter.findTarget ().isFound;
            });
        for (std::size_t i = 0; i < sorted.size (); ++i)
        {
            sorted[i]->lock ();
            sorted[i]->leave (waiting[i]);
        }
    }

    /** A lock whose block can change the object. So at its end, all who wait look again. */
    class ChangingLock : public Locked
    {
    public:
        using Locked::Locked;

        ~ChangingLock ()
        {
            if (!isTaken ())
            {
                return;
            }
            Monitor::Waiting* next = std::exchange (m_state.waiting, nullptr);
            while (next != nullptr)
            {
                // it cannot go on before it has the lock again, so it is still there after this
                Monitor::Waiting& waiting = *next;
                next = waiting.next;
                waiting.waiter.wake ([&] { waiting.isWoken = true; });
            }
        }

        void
        setBroken ()
        {
            m_state.isBroken = true;
        }
    };

    /**
     * What is in a PublishedContext<T>: the lock for those who change it, and the version that
     * readers get. Each version is a context of its own, and stays until nobody has it any more.
     */
    template <class Content> class PublishedMonitor : public Monitor
    {
    public:
        PublishedMonitor (Place line, Content&& content)
            : Monitor (line)
            , m_current (new (std::nothrow) Current ())
        {
            if (m_current != nullptr)
            {
                m_current->version = new (std::nothrow) Kept (std::move (content));
            }
            if (m_current == nullptr || m_current->version == nullptr)
            {
                error<OutOfMemoryError> (line, "out of memory");
            }
        }

    private:
        template <class> friend class Version;
        template <class> friend class PublishingLock;

        struct Kept
        {
            explicit Kept (Content&& content)
                : content (std::move (content))
            {
            }

            Content content;
            std::atomic<std::int64_t> count{1}; // its readers, and one while it is the current one
        };

        struct Current
        {
            std::mutex mutex; // only for a few steps, so nobody waits for a change
            Kept* version = nullptr;

            ~Current ()
            {
                leave (version);
            }

            /** Gives the current one to a reader. */
            Kept*
            enter ()
            {
                Turns::pass ();
                const std::lock_guard<std::mutex> lock (mutex);
                ++version->count;
                return version;
            }

            static void
            leave (Kept* version)
            {
                if (version != nullptr && --version->count == 0)
                {
                    delete version;
                }
            }
        };

        std::unique_ptr<Current> m_current;
    };

    /** A reader of a PublishedContext<T>. It has the version until its block ends. */
    template <class Content> class Version
    {
    public:
        explicit Version (const PublishedMonitor<Content>& monitor)
            : m_version (monitor.m_current->enter ())
        {
        }

        Version (const Version&) = delete;
        Version& operator= (const Version&) = delete;

        ~Version ()
        {
            PublishedMonitor<Content>::Current::leave (m_version);
        }

        Content&
        get () const
        {
            return m_version->content;
        }

    private:
        typename PublishedMonitor<Content>::Kept* m_version;
    };

    /**
     * Who changes a PublishedContext<T>. The block changes a copy, and its end publishes that one,
     * unless an exception, an error or a stop leaves the block.
     */
    template <class Content> class PublishingLock : public ChangingLock
    {
    public:
        explicit PublishingLock (const PublishedMonitor<Content>& monitor)
            : ChangingLock (monitor)
            , m_current (*monitor.m_current)
            , m_exceptions (std::uncaught_exceptions ())
        {
        }

        ~PublishingLock ()
        {
            if (m_change == nullptr || std::uncaught_exceptions () > m_exceptions)
            {
                return;
            }
            Kept* old = nullptr;
            Turns::pass ();
            {
                const std::lock_guard<std::mutex> lock (m_current.mutex);
                old = std::exchange (m_current.version, m_change.release ());
            }
            PublishedMonitor<Content>::Current::leave (old);
        }

        /** What a 'when' looks at. Nobody else can replace it while this has the lock. */
        Content&
        getNow () const
        {
            return m_current.version->content;
        }

        /** Makes the copy that the block changes, with the limit that the other one has. */
        Content&
        startChange (Place line)
        {
            const Content& old = getNow ();
            NamedMemory memory (line, old.context ().getFootprintLimit ());
            Context& context = *memory;
            struct KeepRoom
            {
                bool before = std::exchange (keepsRoom (), true);
                ~KeepRoom ()
                {
                    keepsRoom () = before;
                }
            };
            {
                const NamedScope scope (context);
                const KeepRoom room;
                m_change.reset (new (std::nothrow) Kept (
                    Content{std::move (memory), copyAt (line, context, old.f_content),
                            NamedEnding (context)}));
            }
            if (m_change == nullptr)
            {
                error<OutOfMemoryError> (line, "out of memory");
            }
            return m_change->content;
        }

    private:
        using Kept = typename PublishedMonitor<Content>::Kept;

        typename PublishedMonitor<Content>::Current& m_current;
        const int m_exceptions;
        std::unique_ptr<Kept> m_change;
    };

    /** What is in a MessageQueue<T>. It stays at its address when that moves. */
    class Mailbox
    {
    public:
        explicit Mailbox (Place line)
            : m_state (new (std::nothrow) State ())
        {
            if (m_state == nullptr)
            {
                error<OutOfMemoryError> (line, "out of memory");
            }
        }

        /** Waits for room, and returns false if the queue is finished. */
        template <class Message>
        bool
        send (Place line, std::int64_t max, Message&& message) const
        {
            std::unique_ptr<AnyMessage> item (new (std::nothrow)
                                                  Holder<Message> (std::move (message)));
            if (item == nullptr)
            {
                error<OutOfMemoryError> (line, "out of memory");
            }
            Turns::pass ();
            std::unique_lock<std::mutex> lock (m_state->mutex);
            stopIfAsked ();
            while (!m_state->isFinished && m_state->count >= max)
            {
                wait (lock, m_state->senders, "room in a queue");
            }
            if (m_state->isFinished)
            {
                return false; // and the item is freed
            }
            (m_state->first == nullptr ? m_state->first : m_state->last->next) = std::move (item);
            m_state->last =
                m_state->last == nullptr ? m_state->first.get () : m_state->last->next.get ();
            ++m_state->count;
            m_state->receivers.wakeFirst ();
            return true;
        }

        /** Waits for a message and takes it out for 'take'. False if none comes any more. */
        bool
        waitForMessage () const
        {
            Turns::pass ();
            std::unique_lock<std::mutex> lock (m_state->mutex);
            stopIfAsked ();
            while (!m_state->isFinished && m_state->count == 0)
            {
                wait (lock, m_state->receivers, "a message");
            }
            if (m_state->count == 0)
            {
                return false;
            }
            takeOut ();
            return true;
        }

        /**
         * Waits until one of several queues has a message, and takes that out for 'take'.
         *
         * @return  the number of the first queue that has one, or how many there are if the time is
         *          over, or -1 if all are finished and empty and there is no limit
         */
        template <std::size_t COUNT>
        static std::int64_t
        waitForFirst (const std::array<const Mailbox*, COUNT>& queues,
                      const std::optional<std::chrono::nanoseconds>& limit = std::nullopt)
        {
            Waiter& waiter = *Waiter::current ();
            std::optional<Waiter::Clock::time_point> end;
            if (limit.has_value ())
            {
                end = Waiter::getEnd (*limit);
            }
            Turns::pass ();
            for (;;)
            {
                stopIfAsked ();
                // after the time is over, each queue is looked at once more
                const bool isOver = end.has_value () && Turns::now () >= *end;
                Places<COUNT> places (queues);
                bool isFinished = true;
                {
                    // at once, or a message could come to an earlier one that was empty before
                    const Locks<COUNT> locks (queues);
                    for (std::size_t i = 0; i < COUNT; ++i)
                    {
                        const State& state = *queues[i]->m_state;
                        if (state.count > 0)
                        {
                            queues[i]->takeOut ();
                            return std::int64_t (i);
                        }
                        if (!state.isFinished)
                        {
                            isFinished = false;
                            places.add (i);
                        }
                    }
                }
                if (isOver)
                {
                    return std::int64_t (COUNT);
                }
                if (isFinished && !end.has_value ())
                {
                    return -1;
                }
                waiter.waitUntil (
                    "a message", [&] { return places.isWoken () || waiter.findTarget ().isFound; },
                    end);
            }
        }

        /** What the last 'waitForMessage ()' or 'waitForFirst (...)' of this thread has taken out.
         */
        template <class Message>
        static Message
        take ()
        {
            const std::unique_ptr<AnyMessage> item = std::move (Waiter::current ()->message);
            return std::move (static_cast<Holder<Message>&> (*item).message);
        }

        void
        finish () const
        {
            Turns::pass ();
            std::lock_guard<std::mutex> lock (m_state->mutex);
            m_state->isFinished = true;
            m_state->senders.wakeAll ();
            m_state->receivers.wakeAll ();
        }

    private:
        template <class Message> struct Holder : AnyMessage
        {
            explicit Holder (Message&& from)
                : message (std::move (from))
            {
            }

            Message message;
        };

        /** Takes the first message out, and keeps it for 'take'. The caller has the lock. */
        void
        takeOut () const
        {
            std::unique_ptr<AnyMessage>& item = Waiter::current ()->message;
            item = std::move (m_state->first);
            m_state->first = std::move (item->next);
            if (m_state->first == nullptr)
            {
                m_state->last = nullptr;
            }
            --m_state->count;
            m_state->senders.wakeFirst ();
        }

        /** A thread that waits. It is in the stack of that thread. */
        struct Waiting
        {
            Waiter& waiter = *Waiter::current ();
            bool isWoken = false; // only its waiter knows who can look at it
            Waiting* next = nullptr;
        };

        /** Those that wait for the same, in the order in which they came. */
        class Line
        {
        public:
            void
            add (Waiting& waiting)
            {
                Waiting** place = &m_first;
                while (*place != nullptr)
                {
                    place = &(*place)->next;
                }
                *place = &waiting;
            }

            void
            remove (const Waiting& waiting)
            {
                Waiting** place = &m_first;
                while (*place != &waiting)
                {
                    place = &(*place)->next;
                }
                *place = waiting.next;
            }

            void
            wakeFirst ()
            {
                if (m_first != nullptr)
                {
                    // it cannot go on before it has the lock again, so it is still there after this
                    Waiting& waiting = *m_first;
                    m_first = waiting.next;
                    waiting.waiter.wake ([&] { waiting.isWoken = true; });
                }
            }

            void
            wakeAll ()
            {
                while (m_first != nullptr)
                {
                    wakeFirst ();
                }
            }

        private:
            Waiting* m_first = nullptr;
        };

        struct State
        {
            ~State ()
            {
                while (first != nullptr)
                {
                    // one by one, however many there are
                    const std::unique_ptr<AnyMessage> item = std::move (first);
                    first = std::move (item->next);
                }
            }

            std::mutex mutex;
            std::unique_ptr<AnyMessage> first;
            AnyMessage* last = nullptr;
            std::int64_t count = 0;
            bool isFinished = false;
            Line senders;
            Line receivers;
        };

        std::unique_ptr<State> m_state;

        /**
         * The locks of several queues, some of which can be the same. All take them in the order of
         * their addresses, so that no two threads wait for each other.
         */
        template <std::size_t COUNT> class Locks
        {
        public:
            explicit Locks (const std::array<const Mailbox*, COUNT>& queues)
            {
                for (std::size_t i = 0; i < COUNT; ++i)
                {
                    m_states[i] = queues[i]->m_state.get ();
                }
                std::sort (m_states.begin (), m_states.end (), std::less<State*> ());
                m_end = std::unique (m_states.begin (), m_states.end ());
                std::for_each (m_states.begin (), m_end,
                               [] (State* state) { state->mutex.lock (); });
            }

            Locks (const Locks&) = delete;
            Locks& operator= (const Locks&) = delete;

            ~Locks ()
            {
                std::for_each (m_states.begin (), m_end,
                               [] (State* state) { state->mutex.unlock (); });
            }

        private:
            std::array<State*, COUNT> m_states;
            typename std::array<State*, COUNT>::iterator m_end;
        };

        /** A place in the line of several queues, which is given back at the end. */
        template <std::size_t COUNT> class Places
        {
        public:
            explicit Places (const std::array<const Mailbox*, COUNT>& queues)
                : m_queues (queues)
            {
            }

            Places (const Places&) = delete;
            Places& operator= (const Places&) = delete;

            ~Places ()
            {
                for (std::size_t i = 0; i < COUNT; ++i)
                {
                    if (!m_isIn[i])
                    {
                        continue;
                    }
                    State& state = *m_queues[i]->m_state;
                    std::lock_guard<std::mutex> lock (state.mutex);
                    if (!m_waiting[i].isWoken)
                    {
                        state.receivers.remove (m_waiting[i]);
                    }
                    else if (state.count > 0)
                    {
                        state.receivers.wakeFirst (); // what this was woken for is still there
                    }
                }
            }

            /** The caller has the lock of the queue. */
            void
            add (std::size_t i)
            {
                m_queues[i]->m_state->receivers.add (m_waiting[i]);
                m_isIn[i] = true;
            }

            /** Only for 'Waiter::waitUntil', which has the lock that this needs. */
            bool
            isWoken () const
            {
                return std::any_of (m_waiting.begin (), m_waiting.end (),
                                    [] (const Waiting& waiting) { return waiting.isWoken; });
            }

        private:
            const std::array<const Mailbox*, COUNT>& m_queues;
            std::array<Waiting, COUNT> m_waiting{};
            std::array<bool, COUNT> m_isIn{};
        };

        static void
        stopIfAsked ()
        {
            Waiter& waiter = *Waiter::current ();
            const Waiter::Target target = waiter.findTarget ();
            if (target.isFound)
            {
                waiter.stop (target);
            }
        }

        /** Gives the lock back until somebody wakes this thread. This is a place to stop. */
        static void
        wait (std::unique_lock<std::mutex>& lock, Line& line, const char* what)
        {
            Waiter& waiter = *Waiter::current ();
            Waiting waiting;
            line.add (waiting);
            lock.unlock ();
            waiter.waitUntil (what,
                              [&] { return waiting.isWoken || waiter.findTarget ().isFound; });
            lock.lock ();
            if (!waiting.isWoken)
            {
                line.remove (waiting);
            }
            const Waiter::Target target = waiter.findTarget ();
            if (target.isFound)
            {
                if (waiting.isWoken)
                {
                    line.wakeFirst (); // somebody else can use what this one was woken for
                }
                waiter.stop (target);
            }
        }
    };

    /** Whether all of the checks hold. */
    template <class Check>
    bool
    holds (Check check)
    {
        const Protected whole; // the answer is needed, also while the task is stopped
        QuietScope quiet (Report::Nobody);
        try
        {
            check ();
        }
        catch (const Unwind&)
        {
            return false;
        }
        return true;
    }

    /** For a new object that its constructor has left in the middle of a change. */
    template <class Object, class Check>
    void
    markBroken (Object& object, Check check)
    {
        object.isBroken = object.isBroken || !holds (check);
    }

    /** While an object is released: whatever an error has left there, it can be whole again. */
    template <class Object, class Check>
    void
    mend (Object& object, Check check)
    {
        if (object.isBroken && holds (check))
        {
            object.isBroken = false;
        }
    }

    /** For results that nobody has to release when the caller does not get them. */
    struct LoseNothing
    {
        template <class T>
        void
        operator() (T&) const
        {
        }
    };

    /**
     * Runs the body of a function that can change its object, and checks the invariants when it
     * ends and when an exception leaves it. If an error leaves it, nobody can use an object any
     * more whose invariants do not hold.
     */
    template <class Object, class Body, class AtEnd, class IfThrown, class Check,
              class Lose = LoseNothing>
    decltype (auto)
    keep (Object& object, Body body, AtEnd atEnd, IfThrown ifThrown, Check check, Lose lose = {})
    {
        try
        {
            auto run = [&] () -> decltype (auto)
            {
                try
                {
                    return body ();
                }
                catch (const Unwind&)
                {
                    throw;
                }
                catch (...)
                {
                    if (!object.isBroken) // releasing one that was broken before
                    {
                        ifThrown ();
                    }
                    throw;
                }
            };
            if constexpr (std::is_void_v<decltype (body ())>)
            {
                run ();
                if (!object.isBroken)
                {
                    atEnd ();
                }
            }
            else
            {
                decltype (auto) result = run ();
                if (!object.isBroken)
                {
                    try
                    {
                        atEnd ();
                    }
                    catch (...)
                    {
                        lose (result);
                        throw;
                    }
                }
                return result;
            }
        }
        catch (const Unwind&)
        {
            object.isBroken = object.isBroken || !holds (check);
            throw;
        }
    }

    /** A new object, after a check of its invariants. */
    template <class T, class Check>
    T
    whole (T value, Check check)
    {
        check (object (value));
        return value;
    }

    /** Adds a character in UTF-8. */
    inline void
    addCharacter (std::string& text, char32_t c)
    {
        if (c < 0x80)
        {
            text += char (c);
            return;
        }
        int more = c < 0x800 ? 1 : c < 0x10000 ? 2 : 3; // the bytes after the first
        text += char ((0xff00 >> (more + 1) & 0xff) | c >> (6 * more));
        while (more > 0)
        {
            --more;
            text += char (0x80 | (c >> (6 * more) & 0x3f));
        }
    }

    template <class T>
    void
    printOne (const T& value)
    {
        if constexpr (std::is_same<T, bool>::value)
        {
            std::fputs (value ? "true" : "false", stdout);
        }
        else if constexpr (std::is_same<T, char32_t>::value)
        {
            std::string text;
            addCharacter (text, value);
            std::fwrite (text.data (), 1, text.size (), stdout);
        }
        else if constexpr (std::is_same<T, Str>::value)
        {
            std::fwrite (value.data (), 1, value.size (), stdout);
        }
        else if constexpr (IsFloat<T>::value)
        {
            std::printf ("%g", double (value));
        }
        else if constexpr (std::is_signed<T>::value)
        {
            std::printf ("%lld", (long long)value);
        }
        else
        {
            std::printf ("%llu", (unsigned long long)value);
        }
    }

    /**
     * A value, written so that no other one looks the same, but for the kinds of NaN. Of a text
     * that is longer than the limit it is only the start.
     */
    template <class T>
    std::string
    describe (const T& value, [[maybe_unused]] std::size_t limit)
    {
        std::string text;
        if constexpr (std::is_same<T, Str>::value)
        {
            std::size_t length = std::size_t (value.size ());
            bool isWhole = length <= limit;
            if (!isWhole)
            {
                length = limit;
                while (length > 0 && ((unsigned char)value.data ()[length] & 0xc0) == 0x80)
                {
                    --length; // not in the middle of a character
                }
            }
            text += '"';
            for (std::size_t i = 0; i < length; ++i)
            {
                unsigned char c = (unsigned char)value.data ()[i];
                if (c == '\n')
                {
                    text += "\\n";
                }
                else if (c == '"' || c == '\\')
                {
                    text += '\\';
                    text += char (c);
                }
                else if (c < 32 || c == 127)
                {
                    char number[8];
                    std::snprintf (number, sizeof (number), "\\x%02x", c);
                    text += number;
                }
                else
                {
                    text += char (c);
                }
            }
            text += '"';
            if (!isWhole)
            {
                text += "... (" + std::to_string (value.size ()) + " bytes)";
            }
        }
        else if constexpr (std::is_same<T, bool>::value)
        {
            text = value ? "true" : "false";
        }
        else if constexpr (std::is_same<T, char32_t>::value)
        {
            if (value == '\n')
            {
                text = "'\\n'";
            }
            else if (value < 32 || value == 127)
            {
                text = "char (" + std::to_string (unsigned (value)) + ")";
            }
            else
            {
                text = value == '\'' || value == '\\' ? "'\\" : "'";
                addCharacter (text, value);
                text += '\'';
            }
        }
        else if constexpr (IsFloat<T>::value)
        {
            // the shortest number that is the same again; 17 digits always are
            double number = double (value);
            char digits[64];
            for (int count = 6; count <= 17; ++count)
            {
                std::snprintf (digits, sizeof (digits), "%.*g", count, number);
                if (std::strtod (digits, nullptr) == number)
                {
                    break;
                }
            }
            text = digits;
        }
        else if constexpr (std::is_signed<T>::value)
        {
            text = std::to_string ((long long)value);
        }
        else
        {
            text = std::to_string ((unsigned long long)value);
        }
        return text;
    }

    /** Checks a comparison, and tells both values if it is wrong. */
    template <class Kind, class Left, class Right>
    void
    check (bool condition, const Left& left, const Right& right, Place line, const char* contract)
    {
        if (!condition)
        {
            unwind<Kind> (line, "this does not hold",
                          [&]
                          {
                              // a message that somebody catches must not need much more memory than
                              // its context allows
                              std::size_t limit =
                                  reports ()[std::size_t (Kind::kind)] == Report::Print
                                      ? std::string::npos
                                      : std::size_t (1000);
                              return std::string (contract) +
                                     "\n    left:  " + describe (left, limit) +
                                     "\n    right: " + describe (right, limit);
                          });
        }
    }

    /**
     * What an error says, for the one who catches it. If there is no memory left for all of it, it
     * is only what fits every error of this kind.
     */
    inline Str
    messageOf (const Unwind& error, Context& context)
    {
        Str message (error.message, std::strlen (error.message));
        if (error.detail.empty ())
        {
            return message;
        }
        QuietScope quiet (Report::Nobody);
        try
        {
            std::string detail = ": " + error.detail;
            return join (context, message, Str (detail.data (), detail.size ()), 0);
        }
        catch (const Unwind&)
        {
            return message;
        }
        catch (const std::bad_alloc&)
        {
            return message;
        }
    }

    inline Str
    fileOf (const Unwind& error)
    {
        return Str (error.file, std::strlen (error.file));
    }

    /** What 'getName ()' of the classes 'Error' and 'Exception' returns. */
    inline Str
    nameOf (const Origin& origin)
    {
        return Str (origin.name, std::strlen (origin.name));
    }

    template <class Expected>
    int
    Releasers::releaseAll ()
    {
        GlobalScope scope;
        int code = 0;
        while (s_first != nullptr) // no other thread is left
        {
            Releaser* releaser = s_first;
            s_first = releaser->next;
            try
            {
                try
                {
                    releaser->release (releaser->singleton);
                }
                catch (const Expected&)
                {
                    code = 4;
                }
            }
            catch (const Unwind&)
            {
                code = 1; // the others are released all the same
            }
        }
        return code;
    }

    /** Bytes from outside as UTF-8: each byte that is not becomes U+FFFD. */
    inline std::string
    toUtf8 (std::string_view bytes)
    {
        std::string result;
        for (std::size_t position = 0; position < bytes.size ();)
        {
            const std::optional<char32_t> character = decode (bytes, position);
            if (!character)
            {
                result += "\xef\xbf\xbd";
                ++position;
                continue;
            }
            const std::size_t length = *character < 0x80      ? 1
                                       : *character < 0x800   ? 2
                                       : *character < 0x10000 ? 3
                                                              : 4;
            result += bytes.substr (position, length);
            position += length;
        }
        return result;
    }

    /**
     * The arguments of the program, without its name, in the current context. A text is always
     * UTF-8, which the system does not promise for these.
     */
    inline Slice<Str>
    argumentsOf (int count, char* words[], Place line)
    {
        Context& context = *currentPointer ();
        if (count <= 1)
        {
            return Slice<Str> (context);
        }
        Slice<Str> result (allocate<Str> (context, count - 1, line), 0, context);
        result.fillWith (count - 1,
                         [&] (std::int64_t index)
                         {
                             const std::string text = toUtf8 (words[index + 1]);
                             return join (context, Str (text.data (), text.size ()), Str (), line);
                         });
        return result;
    }

    /** What 'main' returns. The system only keeps 8 bits, so another number would get lost. */
    inline int
    exitCode (std::int32_t code, Place line)
    {
        if (code < 0 || code > 255)
        {
            error<ContractError> (line, "the exit code of a program is a number from 0 to 255");
        }
        return code;
    }

    /** Runs 'main', and gives the exit code of the program. Says whether that is one of its own. */
    template <class Main>
    int
    runMain (Main main, bool isTest, bool& hasEnded)
    {
        try
        {
            const int code = main ();
            hasEnded = true;
            return code;
        }
        catch (const ExpectedException&)
        {
            return 4;
        }
        catch (const UncaughtException&)
        {
            return isTest ? 3 : 1;
        }
        catch (const Unwind&)
        {
            return 1;
        }
    }

    /** Writes values with spaces between them, and a new line. */
    template <class... T>
    void
    print (const T&... values)
    {
        // the lines of several tasks do not mix
        struct Line
        {
            Line ()
            {
                flockfile (stdout);
            }

            ~Line ()
            {
                funlockfile (stdout);
            }
        } line;
        bool isFirst = true;
        (void)isFirst;
        ((isFirst ? void () : void (std::fputc (' ', stdout)), isFirst = false, printOne (values)),
         ...);
        std::fputc ('\n', stdout);
    }

    /** A test can expect an error of one kind, also when the singletons are released. */
    template <class Expected = ExpectedException, class Main>
    int
    run (Main main, bool isTest = false)
    {
        if (isTest)
        {
            // what it writes is still there after a crash, and in the right order
            std::setvbuf (stdout, nullptr, _IOLBF, BUFSIZ);
        }
        Awake::isTest () = isTest;
        Waiter::ofMain ();
        const char* schedule = isTest ? std::getenv ("LEVAIN_SCHEDULE") : nullptr;
        if (schedule != nullptr)
        {
            Turns::begin (std::strtoull (schedule, nullptr, 10));
        }
        TraceSetting::get (); // what the program does later does not change it
        GlobalContext global; // it is released last
        globalPointer () = &global;
        Context context;
        currentPointer () = &context;
        bool hasEnded = false;
        int code = runMain (main, isTest, hasEnded);
        int releasing = Releasers::releaseAll<Expected> ();
        return hasEnded && releasing != 0 ? releasing : code; // what failed first counts
    }
}
