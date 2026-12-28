cmake_minimum_required (VERSION 3.20)

project (levain LANGUAGES CXX)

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

add_executable (levain src/main.cpp src/node.cpp)
target_link_libraries (levain PRIVATE cookmem::cookmem)
if (NOT MSVC)
    target_compile_options (levain PRIVATE -Wall -Wextra -fno-strict-aliasing)
endif ()

# writes src/levain_parser.hpp, which src/grammar.hpp names and includes
cookcc_generate (TARGET levain GRAMMAR src/grammar.hpp)

enable_testing ()
add_subdirectory (tests)
