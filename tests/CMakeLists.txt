# Each .lev file is parsed, and what levain prints is compared with the .expected file next to it.
# Files in accept/ have to parse, and files in reject/ have to be errors.
foreach (kind accept reject)
    file (GLOB sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${kind}/*.lev")
    foreach (source ${sources})
        get_filename_component (name "${source}" NAME_WE)
        add_test (NAME ${kind}/${name}
            COMMAND "${CMAKE_COMMAND}" -DLEVAIN=$<TARGET_FILE:levain> -DKIND=${kind}
                    -DNAME=${name} -P "${CMAKE_CURRENT_SOURCE_DIR}/run_golden.cmake"
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/${kind}")
        set_tests_properties (${kind}/${name} PROPERTIES TIMEOUT 10)
    endforeach ()
endforeach ()
