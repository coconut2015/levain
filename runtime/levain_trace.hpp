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
 * The calls that led to an error or an exception, if LEVAIN_TRACE asks for them.
 *
 * A program only writes positions. 'levain trace' finds their names and lines with the information
 * for debuggers, and so do 'levain run' and 'levain test'. Nothing here fails: a trace that cannot
 * be made is shorter or missing.
 */

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <memory>
#include <string_view>

#if __has_include(<execinfo.h>)
#include <execinfo.h>
#define LEVAIN_HAS_TRACES 1
#if defined(__APPLE__)
#include <dlfcn.h>
#include <mach-o/loader.h>
#else
#include <elf.h>
#include <link.h>
#include <unistd.h>
#endif
#endif

namespace lv
{
    /** What the environment variable LEVAIN_TRACE says, such as "errors,bank:BankException". */
    class TraceSetting
    {
    public:
        static const TraceSetting&
        get ()
        {
            static const TraceSetting setting (std::getenv ("LEVAIN_TRACE"));
            return setting;
        }

        bool
        hasErrors () const
        {
            return m_hasErrors;
        }

        /** Whether it is about a class of exceptions, by its names and those of its base classes. */
        bool
        hasOne (std::initializer_list<const char*> names) const
        {
            if (m_isEmpty || m_hasAll)
            {
                return m_hasAll;
            }
            for (const char* name : names)
            {
                if (hasWord (name))
                {
                    return true;
                }
            }
            return false;
        }

    private:
        explicit TraceSetting (const char* text)
            : m_text (text == nullptr ? "" : text)
            , m_isEmpty (*m_text == 0)
            , m_hasAll (hasWord ("all"))
            , m_hasErrors (m_hasAll || hasWord ("errors"))
        {
        }

        bool
        hasWord (std::string_view word) const
        {
            std::string_view rest = m_text;
            while (!rest.empty ())
            {
                std::size_t end = rest.find (',');
                if (rest.substr (0, end) == word)
                {
                    return true;
                }
                rest = end == std::string_view::npos ? "" : rest.substr (end + 1);
            }
            return false;
        }

        const char* m_text; // of the environment, which nobody changes
        bool m_isEmpty;
        bool m_hasAll;
        bool m_hasErrors;
    };

    /** The innermost calls at one moment, as positions in the program. */
    struct Trace
    {
        static constexpr int SIZE = 64; // some of them belong to the runtime

        void* calls[SIZE];
        int count = 0;
    };

#if defined(LEVAIN_HAS_TRACES)
    /** The program, where it is in memory, and the number that its build has. */
    struct Image
    {
        char path[1024] = "?";
        char build[65] = "";
        std::uintptr_t start = 0; // what the positions are relative to
        std::uintptr_t first = 0;
        std::uintptr_t end = 0;

        void
        setBuild (const unsigned char* bytes, std::size_t size)
        {
            for (std::size_t i = 0; i < size && i < 32; ++i)
            {
                std::snprintf (build + 2 * i, 3, "%02x", bytes[i]);
            }
        }

        bool
        has (const void* call) const
        {
            std::uintptr_t position = reinterpret_cast<std::uintptr_t> (call);
            return position > first && position <= end;
        }
    };

#if defined(__APPLE__)
    inline Image
    findImage ()
    {
        Image image;
        Dl_info info;
        if (dladdr (reinterpret_cast<const void*> (&findImage), &info) == 0)
        {
            return image;
        }
        std::snprintf (image.path, sizeof (image.path), "%s", info.dli_fname);
        const auto* header = static_cast<const mach_header_64*> (info.dli_fbase);
        image.start = reinterpret_cast<std::uintptr_t> (header);
        const char* place = reinterpret_cast<const char*> (header + 1);
        for (std::uint32_t i = 0; i < header->ncmds; ++i)
        {
            const auto* command = reinterpret_cast<const load_command*> (place);
            if (command->cmd == LC_UUID)
            {
                image.setBuild (reinterpret_cast<const uuid_command*> (command)->uuid, 16);
            }
            else if (command->cmd == LC_SEGMENT_64)
            {
                const auto* segment = reinterpret_cast<const segment_command_64*> (command);
                if (std::strcmp (segment->segname, "__TEXT") == 0)
                {
                    image.first = image.start;
                    image.end = image.start + segment->vmsize;
                }
            }
            place += command->cmdsize;
        }
        return image;
    }
#else
    inline int
    readImage (dl_phdr_info* info, std::size_t, void* result)
    {
        Image& image = *static_cast<Image*> (result);
        const std::uintptr_t here = reinterpret_cast<std::uintptr_t> (&readImage);
        for (int i = 0; i < info->dlpi_phnum; ++i)
        {
            const ElfW (Phdr)& part = info->dlpi_phdr[i];
            const std::uintptr_t first = info->dlpi_addr + part.p_vaddr;
            if (part.p_type == PT_LOAD && here >= first && here < first + part.p_memsz)
            {
                image.start = info->dlpi_addr;
                image.first = first;
                image.end = first + part.p_memsz;
            }
        }
        if (image.end == 0)
        {
            return 0; // this is a library
        }
        for (int i = 0; i < info->dlpi_phnum; ++i)
        {
            const ElfW (Phdr)& part = info->dlpi_phdr[i];
            if (part.p_type != PT_NOTE)
            {
                continue;
            }
            const char* place = reinterpret_cast<const char*> (info->dlpi_addr + part.p_vaddr);
            const char* end = place + part.p_memsz;
            while (place + sizeof (ElfW (Nhdr)) <= end)
            {
                const auto* note = reinterpret_cast<const ElfW (Nhdr)*> (place);
                const char* name = place + sizeof (*note);
                const char* bytes = name + (note->n_namesz + 3) / 4 * 4;
                if (note->n_type == NT_GNU_BUILD_ID && note->n_namesz == 4 &&
                    std::memcmp (name, "GNU", 4) == 0)
                {
                    image.setBuild (reinterpret_cast<const unsigned char*> (bytes), note->n_descsz);
                }
                place = bytes + (note->n_descsz + 3) / 4 * 4;
            }
        }
        if (info->dlpi_name != nullptr && *info->dlpi_name != 0)
        {
            std::snprintf (image.path, sizeof (image.path), "%s", info->dlpi_name);
        }
        else
        {
            ssize_t size = readlink ("/proc/self/exe", image.path, sizeof (image.path) - 1);
            image.path[size < 0 ? 0 : size] = 0;
        }
        return 1;
    }

    inline Image
    findImage ()
    {
        Image image;
        dl_iterate_phdr (readImage, &image);
        return image;
    }
#endif

    inline void
    collect (Trace& trace)
    {
        trace.count = backtrace (trace.calls, Trace::SIZE);
    }

    /** Writes a line for each call that is in the program, the innermost one first. */
    inline void
    printTrace (const Trace& trace)
    {
        static const Image image = findImage ();
        for (int i = 0; i < trace.count; ++i)
        {
            if (image.has (trace.calls[i]))
            {
                // a call goes on after itself, which can be the next line
                std::uintptr_t position = reinterpret_cast<std::uintptr_t> (trace.calls[i]) - 1;
                std::fprintf (stderr, "    at %s %s +0x%llx\n", image.path,
                              image.build[0] == 0 ? "?" : image.build,
                              static_cast<unsigned long long> (position - image.start));
            }
        }
    }
#else
    inline void
    collect (Trace&)
    {
    }

    inline void
    printTrace (const Trace&)
    {
    }
#endif

    /** A trace for later, or nothing if there is no memory for it. */
    inline std::shared_ptr<const Trace>
    keepTrace ()
    {
        try
        {
            auto trace = std::make_shared<Trace> ();
            collect (*trace);
            return trace;
        }
        catch (const std::bad_alloc&)
        {
            return nullptr;
        }
    }

    /** What an error or an exception is, and where it is from. One that was only made has no file. */
    struct Origin
    {
        const char* name = ""; // of its class, with the module
        const char* file = "";
        int line = 0;
        std::shared_ptr<const Trace> trace = nullptr;
        bool isError = false;
    };

    /** What 'printTrace ()' of the classes 'Error' and 'Exception' does. */
    inline void
    printTrace (const Origin& origin, std::string_view message)
    {
        std::fflush (stdout);
        if (*origin.file != 0)
        {
            std::fprintf (stderr, "%s:%d: %s: ", origin.file, origin.line,
                          origin.isError ? "error" : origin.name);
        }
        std::fwrite (message.data (), 1, message.size (), stderr);
        std::fputc ('\n', stderr);
        if (origin.trace != nullptr)
        {
            printTrace (*origin.trace);
        }
    }
}
