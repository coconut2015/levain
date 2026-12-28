# Runs levain on NAME.lev. With LEVAIN_UPDATE_GOLDEN=1, writes NAME.expected instead of comparing.
execute_process (COMMAND "${LEVAIN}" ${COMMAND} "${NAME}.lev"
    OUTPUT_VARIABLE output ERROR_VARIABLE output RESULT_VARIABLE result)

if (KIND STREQUAL "accept" AND NOT result EQUAL 0)
    message (FATAL_ERROR "should parse, but levain returned ${result}:\n${output}")
endif ()
if (KIND MATCHES "reject|wrong" AND NOT result EQUAL 1)
    message (FATAL_ERROR "should be an error, but levain returned ${result}:\n${output}")
endif ()
if (KIND STREQUAL "run")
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
