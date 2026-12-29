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

#include <charconv>
#include <cookmem.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <new>
#include <optional>
#include <string_view>
#include <type_traits>
#include <utility>

namespace lv
{
    /** The Levain file, for messages. */
    extern const char* const fileName;

    ////////////////////////////////////////////////////////////////////////////
    // Faults
    ////////////////////////////////////////////////////////////////////////////

    /** Unwinds the task after a fault. No Levain code can catch it. */
    struct Unwind
    {
    };

    [[noreturn]] inline void
    fault (int line, const char* message, const char* detail = nullptr)
    {
        std::fflush (stdout);
        std::fprintf (stderr, "%s:%d: fault: %s", fileName, line, message);
        if (detail != nullptr)
        {
            std::fprintf (stderr, ": %s", detail);
        }
        std::fputc ('\n', stderr);
        throw Unwind ();
    }

    inline void
    check (bool condition, int line, const char* contract)
    {
        if (!condition)
        {
            fault (line, "this does not hold", contract);
        }
    }

    [[noreturn]] inline void
    uncaught (const char* error)
    {
        std::fflush (stdout);
        std::fprintf (stderr, "%s: 'main' failed with '%s'\n", fileName, error);
        throw Unwind ();
    }

    ////////////////////////////////////////////////////////////////////////////
    // Memory
    ////////////////////////////////////////////////////////////////////////////

    typedef cookmem::CachedMemContext<> Context;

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

    /** Makes a context the current one, for the length of a block. */
    class ContextScope
    {
    public:
        explicit ContextScope (std::size_t limit)
            : context (current (), true)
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
    outOfMemory (Context& context, int line)
    {
        fault (line, context.getFootprintLimit () != 0 ? "the context reached its limit"
                                                       : "out of memory");
    }

    template <class T>
    T*
    allocate (Context& context, std::int64_t count, int line)
    {
        static_assert (std::is_trivially_destructible<T>::value,
                       "a context releases memory without calling destructors");
        if (count > std::numeric_limits<std::int64_t>::max () / std::int64_t (sizeof (T)))
        {
            fault (line, "out of memory");
        }
#ifdef LEVAIN_CHECK_FREED
        // for AddressSanitizer, which cannot see who uses memory of CookMem after it is freed
        void* memory = std::malloc (std::size_t (count) * sizeof (T));
#else
        void* memory = context.allocateAligned (std::size_t (count) * sizeof (T), alignof (T));
#endif
        if (memory == nullptr)
        {
            outOfMemory (context, line);
        }
        return static_cast<T*> (memory);
    }

    /** Frees memory before its context ends. */
    inline void
    deallocate (Context& context, void* memory)
    {
#ifdef LEVAIN_CHECK_FREED
        (void)context;
        std::free (memory);
#else
        context.deallocate (memory);
#endif
    }

    ////////////////////////////////////////////////////////////////////////////
    // Values
    ////////////////////////////////////////////////////////////////////////////

    typedef std::string_view Str;

    /**
     * Elements next to each other in memory.
     *
     * Only one variable that can change points to its elements, which the checker makes sure of. So
     * append () can move them and free the memory that they were in.
     */
    template <class T>
    class Slice
    {
    public:
        Slice () = default;

        /** A slice of all elements in a piece of memory, which grows in the same context. */
        Slice (T* data, std::int64_t length, Context& context)
            : m_data (data)
            , m_length (length)
            , m_capacity (length)
            , m_context (&context)
        {
        }

        std::int64_t
        length () const
        {
            return m_length;
        }

        T&
        at (std::int64_t index, int line) const
        {
            if (index < 0 || index >= m_length)
            {
                char text[64];
                std::snprintf (text, sizeof (text), "index %lld, length %lld", (long long)index,
                               (long long)m_length);
                fault (line, "there is no such element", text);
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
        append (T value, int line)
        {
            if (m_length == m_capacity)
            {
                grow (line);
            }
            new (m_data + m_length) T (value);
            ++m_length;
        }

        bool
        isEnd (std::int64_t index) const
        {
            return index >= m_length;
        }

        /** Frees the elements, but not what they point to. */
        void
        release () const
        {
            if (m_data != nullptr)
            {
                deallocate (*m_context, m_data);
            }
        }

        const T&
        get (std::int64_t index) const
        {
            return m_data[index];
        }

        Slice
        first (std::int64_t count) const
        {
            Slice slice = *this;
            slice.m_length = count;
            return slice;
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

    private:
        T* m_data = nullptr;
        std::int64_t m_length = 0;
        std::int64_t m_capacity = 0;
        Context* m_context = nullptr;

        void
        grow (int line)
        {
            static_assert (std::is_trivially_copyable<T>::value, "the elements are moved as bytes");
            std::int64_t capacity = m_capacity < 4 ? 8 : m_capacity * 2;
            if (m_data == nullptr)
            {
                m_data = allocate<T> (*m_context, capacity, line);
            }
            else
            {
#ifdef LEVAIN_CHECK_FREED
                void* data = std::realloc (m_data, std::size_t (capacity) * sizeof (T));
#else
                // CookMem grows it in place when the memory after it is free
                void* data = m_context->reallocate (m_data, std::size_t (capacity) * sizeof (T));
#endif
                if (data == nullptr)
                {
                    outOfMemory (*m_context, line);
                }
                m_data = static_cast<T*> (data);
            }
            m_capacity = capacity;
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

    template <class T>
    std::int64_t
    length (const Slice<T>& slice)
    {
        return slice.length ();
    }

    inline std::int64_t
    length (Str text)
    {
        return std::int64_t (text.size ());
    }

    /** A byte of a text. */
    inline std::uint8_t
    byteAt (Str text, std::int64_t index, int line)
    {
        if (index < 0 || index >= length (text))
        {
            char detail[64];
            std::snprintf (detail, sizeof (detail), "index %lld, length %lld", (long long)index,
                           (long long)length (text));
            fault (line, "there is no such byte", detail);
        }
        return static_cast<std::uint8_t> (text[std::size_t (index)]);
    }

    template <class T>
    Slice<T>
    array (Context& context, std::initializer_list<T> elements, int line)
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
    fill (Context& context, std::int64_t count, const T& value, int line)
    {
        if (count < 0)
        {
            fault (line, "an array cannot have a negative length");
        }
        if (count == 0)
        {
            return Slice<T> (nullptr, 0, context);
        }
        T* data = allocate<T> (context, count, line);
        for (std::int64_t i = 0; i < count; ++i)
        {
            new (data + i) T (value);
        }
        return Slice<T> (data, count, context);
    }

    inline Str
    join (Context& context, Str left, Str right, int line)
    {
        std::size_t size = left.size () + right.size ();
        if (size == 0)
        {
            return Str ();
        }
        char* data = allocate<char> (context, std::int64_t (size), line);
        if (!left.empty ())
        {
            std::memcpy (data, left.data (), left.size ());
        }
        if (!right.empty ())
        {
            std::memcpy (data + left.size (), right.data (), right.size ());
        }
        return Str (data, size);
    }

    ////////////////////////////////////////////////////////////////////////////
    // Memory that is freed before its context ends
    ////////////////////////////////////////////////////////////////////////////

    template <class T>
    void
    release (const std::optional<T>& value)
    {
        if (value.has_value ())
        {
            value->release ();
        }
    }

    /** Frees the arrays of an array or an object. */
    template <class T>
    void
    release (const T& value)
    {
        value.release ();
    }

    /** Has a text that nobody else has, or nothing. */
    class Text
    {
    public:
        Text () = default;
        Text (const Text&) = delete;
        Text& operator= (const Text&) = delete;

        ~Text ()
        {
            release ();
        }

        /** Takes a new text, and frees the one before it. */
        Str
        keep (Context& context, Str text)
        {
            release ();
            m_context = &context;
            // an empty text has no memory, but it can point to a literal
            m_data = text.empty () ? nullptr : const_cast<char*> (text.data ());
            return text;
        }

        std::optional<Str>
        keep (Context& context, const std::optional<Str>& text)
        {
            keep (context, text.value_or (Str ()));
            return text;
        }

        /** Frees the text, since a variable gets one that others can have too. */
        template <class T>
        T
        replace (const T& text)
        {
            release ();
            return text;
        }

        void
        handOver ()
        {
            m_data = nullptr;
        }

        void
        release ()
        {
            if (m_data != nullptr)
            {
                deallocate (*m_context, m_data);
                m_data = nullptr;
            }
        }

    private:
        Context* m_context = nullptr;
        char* m_data = nullptr;
    };

    /** Has a new array or object without a name, until the end of a statement. */
    template <class T> class Temporary
    {
    public:
        Temporary () = default;
        Temporary (const Temporary&) = delete;
        Temporary& operator= (const Temporary&) = delete;

        ~Temporary ()
        {
            release ();
        }

        const T&
        keep (const T& value)
        {
            release ();
            m_value.emplace (value);
            return *m_value;
        }

        void
        release ()
        {
            if (m_value.has_value ())
            {
                lv::release (*m_value);
                m_value.reset ();
            }
        }

    private:
        std::optional<T> m_value;
    };

    /** Frees the arrays of a variable at the end of its block, unless they are handed over. */
    template <class T> class Owner
    {
    public:
        explicit Owner (const T& variable)
            : m_variable (&variable)
        {
        }

        Owner (const Owner&) = delete;
        Owner& operator= (const Owner&) = delete;

        ~Owner ()
        {
            if (m_variable != nullptr)
            {
                lv::release (*m_variable);
            }
        }

        void
        handOver ()
        {
            m_variable = nullptr;
        }

    private:
        const T* m_variable;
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

    template <class T>
    Slice<T> copy (Context& context, const Slice<T>& slice);

    template <class T>
    std::optional<T> copy (Context& context, const std::optional<T>& value);

    inline Str
    copy (Context& context, Str text)
    {
        return join (context, text, Str (), 0);
    }

    template <class T>
    T
    copy (Context& context, const T& value)
    {
        if constexpr (std::is_arithmetic<T>::value)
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
            return Slice<T> (nullptr, 0, context);
        }
        T* data = allocate<T> (context, slice.length (), 0);
        for (std::int64_t i = 0; i < slice.length (); ++i)
        {
            new (data + i) T (copy (context, slice.get (i)));
        }
        return Slice<T> (data, slice.length (), context);
    }

    ////////////////////////////////////////////////////////////////////////////
    // Arithmetic that never overflows silently
    ////////////////////////////////////////////////////////////////////////////

    template <class T>
    T
    add (T left, T right, int line)
    {
        T result;
        if (__builtin_add_overflow (left, right, &result))
        {
            fault (line, "the result of '+' does not fit");
        }
        return result;
    }

    template <class T>
    T
    subtract (T left, T right, int line)
    {
        T result;
        if (__builtin_sub_overflow (left, right, &result))
        {
            fault (line, "the result of '-' does not fit");
        }
        return result;
    }

    template <class T>
    T
    multiply (T left, T right, int line)
    {
        T result;
        if (__builtin_mul_overflow (left, right, &result))
        {
            fault (line, "the result of '*' does not fit");
        }
        return result;
    }

    template <class T>
    T
    divide (T left, T right, int line)
    {
        if (right == 0)
        {
            fault (line, "division by zero");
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
    remainder (T left, T right, int line)
    {
        if (right == 0)
        {
            fault (line, "division by zero");
        }
        return remainder<T> (left, right);
    }

    template <class T>
    T
    negate (T value, int line)
    {
        return subtract<T> (0, value, line);
    }

    template <class To, class From>
    To
    convert (From value, int line)
    {
        if constexpr (std::is_floating_point<To>::value)
        {
            (void)line;
            return static_cast<To> (value);
        }
        else if constexpr (std::is_floating_point<From>::value)
        {
            // 2 to the power of the bits is exact, but the largest integer may not be
            From end = From (2) * From (std::numeric_limits<To>::max () / 2 + 1);
            bool fits = std::is_signed<To>::value ? value >= -end && value < end
                                                  : value > From (-1) && value < end;
            if (!fits)
            {
                fault (line, "the number does not fit into the type");
            }
            return static_cast<To> (value);
        }
        else
        {
            To result;
            if (__builtin_add_overflow (value, From (0), &result))
            {
                fault (line, "the number does not fit into the type");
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
    checkSeparate (std::initializer_list<const void*> places, int line)
    {
        for (const void* const* i = places.begin (); i != places.end (); ++i)
        {
            for (const void* const* j = places.begin (); j != i; ++j)
            {
                if (*i == *j)
                {
                    fault (line, "the same element is changed through two parameters");
                }
            }
        }
    }

    /**
     * Runs a finally block at the end of the block that it is in.
     *
     * The destructor runs it when the block ends in a normal way, also with return, break or
     * continue. A fault can leave it then. C++ allows no exception to leave a destructor that runs
     * because of another one, so for errors and faults the block has to catch them and call run ().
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
            m_hasRun = true;
            m_action ();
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

    template <class T>
    void
    printOne (const T& value)
    {
        if constexpr (std::is_same<T, bool>::value)
        {
            std::fputs (value ? "true" : "false", stdout);
        }
        else if constexpr (std::is_same<T, Str>::value)
        {
            std::fwrite (value.data (), 1, value.size (), stdout);
        }
        else if constexpr (std::is_floating_point<T>::value)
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

    /** Writes values with spaces between them, and a new line. */
    template <class... T>
    void
    print (const T&... values)
    {
        bool isFirst = true;
        (void)isFirst;
        ((isFirst ? void () : void (std::fputc (' ', stdout)), isFirst = false, printOne (values)),
         ...);
        std::fputc ('\n', stdout);
    }

    template <class Main>
    int
    run (Main main)
    {
        Context context;
        currentPointer () = &context;
        try
        {
            main ();
        }
        catch (const Unwind&)
        {
            return 1;
        }
        return 0;
    }
}
