cmake_minimum_required (VERSION 3.20)

project (levain VERSION 0.1.0 LANGUAGES CXX)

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
        GIT_TAG 2b45135884a1457d59dd15d73ad99e285c340b11)
endif ()
FetchContent_MakeAvailable (cookmem)

add_executable (levain
    src/builder.cpp
    src/test_runner.cpp
    src/coverage.cpp
    src/effect_checker.cpp
    src/emitter.cpp
    src/facts.cpp
    src/hash.cpp
    src/main.cpp
    src/module.cpp
    src/node.cpp
    src/parser.cpp
    src/program.cpp
    src/prover.cpp
    src/public_checker.cpp
    src/reference_checker.cpp
    src/borrow_finder.cpp
    src/style.cpp
    src/type_checker.cpp)
target_link_libraries (levain PRIVATE cookmem::cookmem)

# toml++ 3.4.0 reads module files; only src/module.cpp includes it
target_include_directories (levain SYSTEM PRIVATE third_party/tomlplusplus)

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
    "${CMAKE_CURRENT_SOURCE_DIR}/runtime/levain_runtime.hpp")
install (TARGETS levain DESTINATION bin)
install (DIRECTORY runtime/ "${cookmem_SOURCE_DIR}/include/" DESTINATION include/levain)
install (FILES third_party/tomlplusplus/LICENSE DESTINATION share/doc/levain
         RENAME LICENSE.tomlplusplus)
if (NOT MSVC)
    target_compile_options (levain PRIVATE -Wall -Wextra -fno-strict-aliasing)
endif ()

# writes src/levain_parser.hpp, which src/grammar.hpp names and includes
cookcc_generate (TARGET levain GRAMMAR src/grammar.hpp SOURCES src/parser.cpp)

enable_testing ()
add_subdirectory (tests)
