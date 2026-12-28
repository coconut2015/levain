# Each .lev file is given to levain, and what comes out is compared with the .expected file next to it:
#   accept/  has to parse; the output is the syntax tree
#   reject/  has a syntax error
#   wrong/   parses, but has mistakes that "levain check" finds
#   run/     is built and run; the output ends with the exit code
set (accept_command parse)
set (reject_command parse)
set (wrong_command check)
set (run_command run)
foreach (kind accept reject wrong run)
    file (GLOB sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${kind}/*.lev")
    foreach (source ${sources})
        get_filename_component (name "${source}" NAME_WE)
        add_test (NAME ${kind}/${name}
            COMMAND "${CMAKE_COMMAND}" -DLEVAIN=$<TARGET_FILE:levain> -DKIND=${kind}
                    -DCOMMAND=${${kind}_command} -DNAME=${name}
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/run_golden.cmake"
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/${kind}")
        set_tests_properties (${kind}/${name} PROPERTIES TIMEOUT 120)
    endforeach ()
endforeach ()
