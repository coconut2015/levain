cmake_minimum_required (VERSION 3.20)

project (levain VERSION 0.1.0 LANGUAGES C CXX)

# without optimization, levain takes several times as long
if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set (CMAKE_BUILD_TYPE Release CACHE STRING "Debug, Release or RelWithDebInfo" FORCE)
endif ()

set (CMAKE_CXX_STANDARD 17)
set (CMAKE_CXX_STANDARD_REQUIRED ON)
set (CMAKE_CXX_EXTENSIONS OFF)

# cookcc-cpp, installed: -DCMAKE_PREFIX_PATH=<dir>. It also needs -DCOOKCC_JAR=<jar>.
find_package (cookcc-cpp REQUIRED)

# CookMem, header-only: from -DCOOKMEM_DIR=<checkout>, or else from GitHub
set (COOKMEM_DIR "" CACHE PATH "A checkout of CookMem")
include (FetchContent)
if (COOKMEM_DIR)
    FetchContent_Declare (cookmem SOURCE_DIR "${COOKMEM_DIR}")
else ()
    FetchContent_Declare (cookmem
        GIT_REPOSITORY https://github.com/coconut2015/cookmem
        GIT_TAG a31e554160be6cc3c83f770324dabb2fff732b86)
endif ()
FetchContent_MakeAvailable (cookmem)

add_executable (levain
    src/builder.cpp
    src/test_runner.cpp
    src/trace.cpp
    src/coverage.cpp
    src/database.cpp
    src/messages.cpp
    src/effect_checker.cpp
    src/emitter.cpp
    src/facts.cpp
    src/broken_objects.cpp
    src/git.cpp
    src/hash.cpp
    src/main.cpp
    src/module.cpp
    src/node.cpp
    src/constructors.cpp
    src/parser.cpp
    src/program.cpp
    src/prover.cpp
    src/public_checker.cpp
    src/reference_checker.cpp
    src/borrow_finder.cpp
    src/style.cpp
    src/system.cpp
    src/task_checker.cpp
    src/transaction_checker.cpp
    src/type_checker.cpp)
target_link_libraries (levain PRIVATE cookmem::cookmem)

# what is a part of Levain, but written in it, is built into the compiler
set (SYSTEM_SOURCES "")
foreach (name ArithmeticError Arrays Atomic BrokenObjectError Characters CheckError Comparable Comparisons Context ContractError Duration Error Exception IndexError Integers Iterable Iterator Link Message MessageQueue MutableIterable MutableIterator NumberFormatException OutOfMemoryError PublishedContext QueueFinishedException ReadWriteContext Releasable SharedContext Task TimeoutError TimeoutException Transaction)
    file (READ library/system/src/${name}.lev source)
    string (APPEND SYSTEM_SOURCES "        {\"${name}\", R\"levain(${source})levain\"},\n")
    set_property (DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
                  library/system/src/${name}.lev)
endforeach ()
configure_file (src/system_sources.hpp.in generated/system_sources.hpp @ONLY)

# the pages of 'levain guide', which an agent without a compiler reads as files, in the order of the
# list on the first one
foreach (name overview mistakes syntax types contracts exceptions memory generic tasks sharing system modules tests messages install)
    file (READ skills/levain/guide/${name}.md page)
    string (APPEND GUIDE_PAGES "        {\"${name}\", R\"levain(${page})levain\"},\n")
    set_property (DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
                  skills/levain/guide/${name}.md)
endforeach ()
# the examples too, by the names of their files
file (READ skills/levain/examples/README.md page)
string (APPEND GUIDE_PAGES "        {\"examples\", R\"levain(${page})levain\"},\n")
set_property (DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS skills/levain/examples/README.md)
file (GLOB examples CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/skills/levain/examples/*.lev")
foreach (example ${examples})
    get_filename_component (name "${example}" NAME)
    file (READ "${example}" page)
    string (APPEND GUIDE_PAGES "        {\"${name}\", R\"levain(${page})levain\"},\n")
    set_property (DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${example}")
endforeach ()
configure_file (src/guide_pages.hpp.in generated/guide_pages.hpp @ONLY)
target_include_directories (levain PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")

# toml++ 3.4.0 reads module files; only src/module.cpp includes it
target_include_directories (levain SYSTEM PRIVATE third_party/tomlplusplus)

# SQLite 3.55.0 keeps the database of a module. Only the two files of it that are needed are here.
add_library (sqlite STATIC third_party/sqlite/sqlite3.c)
target_include_directories (sqlite SYSTEM PUBLIC third_party/sqlite)
target_compile_definitions (sqlite PRIVATE
    SQLITE_DEFAULT_MEMSTATUS=0
    SQLITE_DQS=0
    SQLITE_OMIT_DEPRECATED
    SQLITE_OMIT_LOAD_EXTENSION
    SQLITE_THREADSAFE=0)
if (NOT MSVC)
    target_compile_options (sqlite PRIVATE -w)
endif ()
target_link_libraries (levain PRIVATE sqlite)

# the compiler that "levain build" uses, unless the environment variable CXX names another
target_compile_definitions (levain PRIVATE
    LEVAIN_CXX="${CMAKE_CXX_COMPILER}"
    LEVAIN_VERSION="${PROJECT_VERSION}")

# The programs that levain makes need its runtime, which has CookMem built in. The headers are kept
# next to levain, so that it works without the sources of either.
add_custom_command (TARGET levain POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/runtime"
            "$<TARGET_FILE_DIR:levain>/include/levain"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${cookmem_SOURCE_DIR}/include"
            "$<TARGET_FILE_DIR:levain>/include/levain")
set_property (TARGET levain APPEND PROPERTY LINK_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/runtime/levain_coverage.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/runtime/levain_float.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/runtime/levain_runtime.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/runtime/levain_trace.hpp")
install (TARGETS levain DESTINATION bin)
install (DIRECTORY runtime/ "${cookmem_SOURCE_DIR}/include/" DESTINATION include/levain)
install (FILES third_party/tomlplusplus/LICENSE DESTINATION share/doc/levain
         RENAME LICENSE.tomlplusplus)
if (NOT MSVC)
    target_compile_options (levain PRIVATE -Wall -Wextra -fno-strict-aliasing)
endif ()

# writes src/levain_parser.hpp, which src/grammar.hpp names and includes
cookcc_generate (TARGET levain GRAMMAR src/grammar.hpp SOURCES src/parser.cpp)

# the same compiler, but its module 'system' also has the classes in tests/system, for what only
# that module can do. The object of system.cpp is called system.cpp.o, system.o or system.obj.
foreach (name Shelf Shelved)
    file (READ tests/system/${name}.lev source)
    string (APPEND SYSTEM_SOURCES "        {\"${name}\", R\"levain(${source})levain\"},\n")
    set_property (DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS tests/system/${name}.lev)
endforeach ()
configure_file (src/system_sources.hpp.in generated_for_tests/system_sources.hpp @ONLY)
add_executable (levain_for_tests src/system.cpp
    "$<FILTER:$<TARGET_OBJECTS:levain>,EXCLUDE,[/\\\\]system(\\.cpp)?\\.o(bj)?$>")
target_include_directories (levain_for_tests PRIVATE
    "${CMAKE_CURRENT_BINARY_DIR}/generated_for_tests")
target_link_libraries (levain_for_tests PRIVATE cookmem::cookmem sqlite)

enable_testing ()
add_subdirectory (tests)
