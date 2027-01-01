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
#include <cmath>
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
#include <mutex>
#include <new>
#include <optional>
#include <pthread.h>
#include <string>
#include <string_view>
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

    /** Who gets to know what an error says. */
    enum class Report
    {
        Print,  // the one who runs the program
        Keep,   // the one who catches it
        Defer,  // the one who waits for the task, if nobody catches it there
        Nobody, // that there was one is enough
    };

    typedef std::array<Report, 6> Reports; // for each kind

    inline Reports&
    reports ()
    {
        thread_local Reports current = {}; // print all
        return current;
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
            : m_before (reports ())
        {
            reports ().fill (current);
        }

        /** Only for one kind. The others go on, so somebody else has to know what they say. */
        QuietScope (Report current, int kind)
            : m_before (reports ())
        {
            reports ()[std::size_t (kind)] = current;
        }

        QuietScope (const QuietScope&) = delete;
        QuietScope& operator= (const QuietScope&) = delete;

        ~QuietScope ()
        {
            reports () = m_before;
        }

    private:
        Reports m_before;
    };

    /** Where the copy is that is made just now, since what it calls does not know that. */
    inline Place&
    placeOfCopy ()
    {
        thread_local Place place (0);
        return place;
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

        Kept&
        getKept () const
        {
            return m_kept;
        }

        void*
        getSegment (std::size_t& size)
        {
            void* segment = nullptr;
            if (m_limit == 0)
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
            return m_kept.freeSegment (segment, size);
        }

        void*
        resizeSegment (void* segment, std::size_t oldSize, std::size_t newSize)
        {
            void* resized = m_kept.resizeSegment (segment, oldSize, newSize);
            m_used += resized != nullptr ? newSize - oldSize : 0;
            return resized;
        }

        void
        releaseAll ()
        {
            m_kept.releaseAll ();
        }

    private:
        Kept& m_kept; // often that of the context around it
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

        /** Whether the next thing that happens to it is that all of its memory is released. */
        bool isEnding = false;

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
    class SharedContext : private SharedMemory, public Context
    {
    public:
        SharedContext ()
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

    /** A singleton that is closed when the program ends. */
    struct Closer
    {
        void (*close) (void*) = nullptr;
        void* singleton = nullptr;
        Closer* next = nullptr; // the one that was finished before it
    };

    /** The singletons to close, with the last one first. */
    class Closers
    {
    public:
        static void
        add (Closer& closer)
        {
            std::lock_guard<std::mutex> lock (s_mutex);
            closer.next = s_first;
            s_first = &closer;
        }

        /** Closes all of them. Gives the exit code for the last one that fails, or 0. */
        template <class Expected> static int closeAll ();

    private:
        static inline std::mutex s_mutex;
        static inline Closer* s_first = nullptr;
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

        /** The same for one that is closed when the program ends. */
        template <class Make>
        T&
        get (Make make, void (*close) (T&))
        {
            T* object = m_object.load (std::memory_order_acquire);
            return object != nullptr ? *object : makeOnce (make, close);
        }

    private:
        std::atomic<T*> m_object{nullptr};
        void (*m_close) (T&) = nullptr;
        Closer m_closer;
        std::mutex m_mutex; // one thread makes it, and the others wait
        alignas (T) unsigned char m_memory[sizeof (T)] = {};

        template <class Make>
        T&
        makeOnce (Make make, void (*close) (T&) = nullptr)
        {
            std::lock_guard<std::mutex> lock (m_mutex);
            T* object = m_object.load (std::memory_order_relaxed);
            if (object == nullptr)
            {
                GlobalScope scope;
                object = new (m_memory) T (make ());
                if (close != nullptr)
                {
                    m_close = close;
                    m_closer.singleton = this;
                    m_closer.close = [] (void* singleton)
                    {
                        Singleton* self = static_cast<Singleton*> (singleton);
                        self->m_close (*self->m_object.load (std::memory_order_acquire));
                    };
                    Closers::add (m_closer);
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

        /** From now on, whoever has this place closes the object. */
        void
        own ()
        {
            m_mustClose = true;
        }

        bool
        mustClose () const
        {
            return m_mustClose;
        }

        union
        {
            T value;
        };

    private:
        bool m_isSet = false;
        bool m_mustClose = false;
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
        std::free (header);
#else
        if (!header->context->isEnding)
        {
            header->context->deallocate (header);
        }
#endif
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
        fillWith (std::int64_t count, Make make)
        {
            for (; m_length < count; ++m_length)
            {
                new (m_data + m_length) T (make (m_length));
            }
            m_capacity = count;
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
        of (const T& value)
        {
            Fixed result;
            for (T& element : result.data)
            {
                element = value;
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
        T* data = allocate<T> (context, count, line);
        for (std::int64_t i = 0; i < count; ++i)
        {
            new (data + i) T (value);
        }
        return Slice<T> (data, count, context);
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
        if (slice.length () == 0)
        {
            return Slice<T> (context);
        }
        // if there is no memory for all of it, what is there already is freed
        Slice<T> result (allocate<T> (context, slice.length (), 0), 0, context);
        result.fillWith (slice.length (),
                         [&] (std::int64_t i) { return copy (context, slice.get (i)); });
        return result;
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

    /** The character whose 1 to 4 bytes of UTF-8 start at a position. */
    inline char32_t
    characterAt (const Str& text, std::int64_t position, Place line)
    {
        const std::uint8_t first = byteAt (text, position, line);
        if (first < 0x80)
        {
            return first;
        }
        const int more = first < 0xe0 ? 1 : first < 0xf0 ? 2 : 3; // the bytes after the first
        const std::uint8_t* bytes =
            reinterpret_cast<const std::uint8_t*> (text.data ()) + std::size_t (position);
        bool isValid = first >= 0xc2 && first < 0xf5 && more < text.size () - position;
        char32_t number = first & (0x3f >> more);
        for (int i = 1; isValid && i <= more; ++i)
        {
            isValid = (bytes[i] & 0xc0) == 0x80;
            number = number << 6 | (bytes[i] & 0x3f);
        }
        bool isTooShort = number < (more == 1 ? 0x80u : more == 2 ? 0x800u : 0x10000u);
        if (!isValid || isTooShort || number > 0x10ffff || (number >= 0xd800 && number < 0xe000))
        {
            error<ContractError> (line, "this text is not UTF-8"); // each text should be
        }
        return number;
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

        /** The object that it closes has another owner now. */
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

    /** A call that runs in a thread of its own, with a context of its own. */
    class AnyTask
    {
    public:
        AnyTask () = default;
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
                isStarted = pthread_create (&m_thread, &options, &AnyTask::runThread, this) == 0;
                pthread_attr_destroy (&options);
            }
            if (!isStarted)
            {
                error<OutOfMemoryError> (line, "there is no room for one more task");
            }
            m_isRunning = true;
        }

        /** Waits for the end. After that, all that the task has done can be seen here. */
        void
        wait ()
        {
            if (m_isRunning)
            {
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
            [[maybe_unused]] bool isSecond = std::exchange (m_isTaken, true);
#ifdef LEVAIN_CHECK_FREED
            if (isSecond)
            {
                std::abort ();
            }
#endif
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
            if (report == Report::Defer)
            {
                deferredErrors ()->splice (deferredErrors ()->end (), m_errors);
            }
            else if (report == Report::Print)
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
            m_errors.clear ();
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
            std::rethrow_exception (std::exchange (m_error, nullptr));
        }

    protected:
        virtual void run () = 0;

    private:
        pthread_t m_thread = {};
        bool m_isRunning = false; // or nobody has waited for it yet
        std::atomic<bool> m_hasEnded{false};
        std::exception_ptr m_error;  // or its exception
        bool m_isException = false;  // which only 'get ()' hands on
        Errors m_errors;             // all to write, if nobody catches 'm_error'
        Errors m_place = Errors (1); // for 'm_error', when there is no memory left
        bool m_isTaken = false; // whether its 'get ()' has come by

        static void*
        runThread (void* pointer)
        {
            AnyTask& task = *static_cast<AnyTask*> (pointer);
            currentPointer () = &*task.context;
            reports ().fill (Report::Defer);
            deferredErrors () = &task.m_errors;
            try
            {
                task.run ();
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
            task.m_hasEnded.store (true, std::memory_order_release);
            return nullptr;
        }
    };

    template <class T> class Task : public AnyTask
    {
    public:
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

    private:
        Task<T>& m_task;
    };

    /** A task with its arguments. Whoever has started it makes them, and frees them. */
    template <class T, class Action> class StartedTask final : public Task<T>
    {
    public:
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
        Tasks () = default;
        Tasks (const Tasks&) = delete;
        Tasks& operator= (const Tasks&) = delete;

        ~Tasks ()
        {
            wait ();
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
                auto task = std::make_unique<Started> ();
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
                try
                {
                    result.start (line);
                }
                catch (...)
                {
                    m_tasks.pop_back ();
                    throw;
                }
                return result;
            }
            catch (const std::bad_alloc&)
            {
                error<OutOfMemoryError> (line, "out of memory");
            }
        }

        void
        wait ()
        {
            if (m_isWaitedFor)
            {
                return; // each name that a task was lent waits too
            }
            for (const auto& task : m_tasks)
            {
                task->wait ();
            }
            m_isWaitedFor = true;
        }

        /**
         * Waits for all, and lets the first error go on that nobody has got yet. Of the others,
         * only the messages are left, if nobody catches the first one.
         */
        void
        finish ()
        {
            wait ();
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
        }

    private:
        std::list<std::unique_ptr<AnyTask>> m_tasks;
        std::list<std::unique_ptr<AnyTask>> m_done; // over, but their errors or results are needed
        bool m_isWaitedFor = true;                  // whether all have ended
        std::size_t m_count = 0;                      // how many have started
        std::size_t m_limit = 16; // how many there can be before it looks for those that ended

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

    /** Waits before what was declared in front of it goes away. */
    class TasksGuard
    {
    public:
        explicit TasksGuard (Tasks& tasks)
            : m_tasks (tasks)
        {
        }

        TasksGuard (const TasksGuard&) = delete;
        TasksGuard& operator= (const TasksGuard&) = delete;

        ~TasksGuard ()
        {
            m_tasks.wait ();
        }

    private:
        Tasks& m_tasks;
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

    /** Whether all of the checks hold. */
    template <class Check>
    bool
    holds (Check check)
    {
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

    /** While an object is closed: whatever an error has left there, it can be whole again. */
    template <class Object, class Check>
    void
    mend (Object& object, Check check)
    {
        if (object.isBroken && holds (check))
        {
            object.isBroken = false;
        }
    }

    /** For results that nobody has to close when the caller does not get them. */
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
                    if (!object.isBroken) // closing one that was broken before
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
    Closers::closeAll ()
    {
        GlobalScope scope;
        int code = 0;
        while (s_first != nullptr) // no other thread is left
        {
            Closer* closer = s_first;
            s_first = closer->next;
            try
            {
                try
                {
                    closer->close (closer->singleton);
                }
                catch (const Expected&)
                {
                    code = 4;
                }
            }
            catch (const Unwind&)
            {
                code = 1; // the others are closed all the same
            }
        }
        return code;
    }

    /** Runs 'main', and gives the exit code of the program. */
    template <class Main>
    int
    runMain (Main main, bool isTest)
    {
        try
        {
            main ();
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
        return 0;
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

    /** A test can expect an error of one kind, also when the singletons are closed. */
    template <class Expected = ExpectedException, class Main>
    int
    run (Main main, bool isTest = false)
    {
        if (isTest)
        {
            // what it writes is still there after a crash, and in the right order
            std::setvbuf (stdout, nullptr, _IOLBF, BUFSIZ);
        }
        TraceSetting::get (); // what the program does later does not change it
        SharedContext global; // it is released last
        globalPointer () = &global;
        Context context;
        currentPointer () = &context;
        int code = runMain (main, isTest);
        int closing = Closers::closeAll<Expected> ();
        return code == 0 ? closing : code;
    }
}
