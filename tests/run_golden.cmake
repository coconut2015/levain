# Runs levain on NAME.lev. With LEVAIN_UPDATE_GOLDEN=1, writes NAME.expected instead of comparing.
# A module is a directory, and levain runs inside it.
if (KIND MATCHES "modules")
    set (place WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/${NAME}")
    set (file)
else ()
    set (place)
    set (file "${NAME}.lev")
endif ()
execute_process (COMMAND "${LEVAIN}" ${COMMAND} ${file} ${place}
    OUTPUT_VARIABLE output ERROR_VARIABLE output RESULT_VARIABLE result)

# examples depend on the version of the solver
string (REGEX REPLACE "\n    it could fail with [^\n]*" "" output "${output}")

if (KIND STREQUAL "accept" AND NOT result EQUAL 0)
    message (FATAL_ERROR "should parse, but levain returned ${result}:\n${output}")
endif ()
if (KIND MATCHES "reject|wrong" AND NOT result EQUAL 1)
    message (FATAL_ERROR "should be an error, but levain returned ${result}:\n${output}")
endif ()
if (KIND MATCHES "test_files|schedules|coverage" AND NOT result EQUAL 1)
    message (FATAL_ERROR "some tests should fail, but levain returned ${result}:\n${output}")
endif ()
if (KIND MATCHES "run|docs|^modules")
    # how much was proved is not a part of what the program does
    string (REGEX REPLACE "[^\n]*: proved [^\n]*\n" "" output "${output}")
    if (NOT result MATCHES "^[01]$")
        message (FATAL_ERROR "should run, but levain returned ${result}:\n${output}")
    endif ()
    string (APPEND output "exit code ${result}\n")
endif ()

if ("$ENV{LEVAIN_UPDATE_GOLDEN}")
    file (WRITE "${NAME}.expected" "${output}")
    return ()
endif ()

file (READ "${NAME}.expected" expected)
if (NOT output STREQUAL expected)
    message (FATAL_ERROR "expected:\n${expected}\ngot:\n${output}")
endif ()
