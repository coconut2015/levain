# Each .lev file is given to levain, and what comes out is compared with the .expected file next to it:
#   accept/  has to parse; the output is the syntax tree
#   reject/  has a syntax error
#   wrong/   parses, but has mistakes that "levain check" finds
#   run/     is built and run; the output ends with the exit code
#   docs/    is the same, and the documentation shows it
#   prove/   is given to the prover, which tells what it cannot prove
#   facts/   shows what the callers of each function know about it
#   test_files/ has tests, some of which fail
#   schedules/  has tests whose tasks go on in many orders, and some fail in one of them
#   coverage/   has tests that do not reach everything
#   system_run/ and system_prove/ are like run/ and prove/, with the classes in system/ as a part of
#               the module 'system'
# runtime/ is C++, and tests what a Levain program cannot do yet
set (accept_command parse)
set (reject_command parse)
set (wrong_command check --no-proof)
set (run_command run --no-proof --debug)
set (docs_command run --no-proof --debug)
set (prove_command check --proof)
set (facts_command facts --proof)
set (test_files_command test --proof)
set (schedules_command test --proof --schedules 100)
set (coverage_command test --proof --coverage)
set (system_run_command run --no-proof --debug)
set (system_prove_command check --proof)

function (add_golden_test name kind file)
    if (kind MATCHES "^system")
        set (compiler levain_for_tests)
    else ()
        set (compiler levain)
    endif ()
    add_test (NAME ${name}
        COMMAND "${CMAKE_COMMAND}" -DLEVAIN=$<TARGET_FILE:${compiler}> -DKIND=${kind}
                "-DCOMMAND=${ARGN}" -DNAME=${file}
                -P "${CMAKE_CURRENT_SOURCE_DIR}/run_golden.cmake"
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/${kind}")
    set_tests_properties (${name} PROPERTIES TIMEOUT 200)
endfunction ()

foreach (kind accept reject wrong run docs prove facts test_files schedules coverage system_run system_prove)
    file (GLOB sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${kind}/*.lev")
    foreach (source ${sources})
        get_filename_component (name "${source}" NAME_WE)
        add_golden_test (${kind}/${name} ${kind} ${name} ${${kind}_command})
        # a program does the same with proofs, although it makes fewer checks then
        if (kind MATCHES "run|docs")
            add_golden_test (${kind}_proved/${name} ${kind} ${name} run --proof --release)
        endif ()
    endforeach ()
endforeach ()

# These are whole modules, each with a module.toml:
#   modules/        is built and run, also with proofs
#   wrong_modules/  has mistakes that "levain check" finds
#   test_modules/   has tests, some of which fail
#   prove_modules/  is given to the prover, which tells what it cannot prove
# They use those in dependencies/, which are tested with them.
foreach (kind modules wrong_modules test_modules prove_modules)
    file (GLOB files CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${kind}/*/module.toml")
    foreach (file ${files})
        get_filename_component (directory "${file}" DIRECTORY)
        get_filename_component (name "${directory}" NAME)
        if (kind STREQUAL "modules")
            add_golden_test (${kind}/${name} ${kind} ${name} run --no-proof --debug)
            add_golden_test (${kind}_proved/${name} ${kind} ${name} run --proof --release)
        elseif (kind STREQUAL "test_modules")
            add_golden_test (${kind}/${name} ${kind} ${name} test --proof --release)
        elseif (kind STREQUAL "prove_modules")
            add_golden_test (${kind}/${name} ${kind} ${name} check --proof)
        else ()
            add_golden_test (${kind}/${name} ${kind} ${name} check --no-proof)
        endif ()
    endforeach ()
endforeach ()

# a file of a module does not stand for itself, and a directory below a module is in it too
add_test (NAME module/file COMMAND levain check --no-proof modules/bank/src/Account.lev
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
set_tests_properties (module/file PROPERTIES
    PASS_REGULAR_EXPRESSION "this file is a part of the module 'bank'")
add_test (NAME module/below COMMAND levain check --strict
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/modules/bank/src/transfer")
set_tests_properties (module/below PROPERTIES TIMEOUT 200
    PASS_REGULAR_EXPRESSION "[.][.]/[.][.]/src/Main[.]lev:36:23: error: not proved")

# without proofs the same tests pass
add_test (NAME test/no_proof COMMAND levain test --no-proof
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/test_modules/safe")
set_tests_properties (test/no_proof PROPERTIES PASS_REGULAR_EXPRESSION "safe: 4 of 6 tests passed")
add_test (NAME test/none COMMAND levain test --no-proof
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/modules/shop")
set_tests_properties (test/none PROPERTIES
    PASS_REGULAR_EXPRESSION "shop: error: there is no function with '@test'")
# what only the tests use does not have to be proved
foreach (command check test)
    add_test (NAME test/strict_${command} COMMAND levain ${command} --strict
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/test_modules/strict")
    set_tests_properties (test/strict_${command} PROPERTIES TIMEOUT 200)
endforeach ()
add_test (NAME test/missing COMMAND levain run --no-proof
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/wrong_modules/tests_missing")
# a mistake in a test does not keep the program from running
add_test (NAME test/not_built COMMAND levain run --no-proof
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/test_modules/safe")

# the options, and stopping it
add_test (NAME test/command COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/test_command.sh" $<TARGET_FILE:levain>)
set_tests_properties (test/command PROPERTIES TIMEOUT 600)

# the database, and the questions that it answers
add_test (NAME module/query COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/query.sh" $<TARGET_FILE:levain>)
set_tests_properties (module/query PROPERTIES TIMEOUT 200)

add_test (NAME module/catches COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/catches.sh" $<TARGET_FILE:levain>)
set_tests_properties (module/catches PROPERTIES TIMEOUT 200)

# the colors of the documentation, for each word of the language; this needs Python with Pygments
find_package (Python3 COMPONENTS Interpreter)
if (Python3_Interpreter_FOUND)
    add_test (NAME docs/highlighter COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/highlighter.py"
              "${PROJECT_SOURCE_DIR}")
    set_tests_properties (docs/highlighter PROPERTIES SKIP_RETURN_CODE 77)
    # what the messages are called, and how they look as JSON
    add_test (NAME messages/names COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/messages.py"
              $<TARGET_FILE:levain> "${PROJECT_SOURCE_DIR}")
    add_test (NAME messages/json COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/json_output.py"
              $<TARGET_FILE:levain>)
    set_tests_properties (messages/json PROPERTIES TIMEOUT 200)
    # the programs in the guide and the skill file
    file (GLOB pages CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/skills/levain/guide/*.md")
    foreach (page ${pages} "${PROJECT_SOURCE_DIR}/skills/levain/SKILL.md")
        get_filename_component (name "${page}" NAME_WE)
        add_test (NAME guide/${name} COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/guide.py"
                  $<TARGET_FILE:levain> "${page}")
        set_tests_properties (guide/${name} PROPERTIES TIMEOUT 200)
    endforeach ()
    # the examples next to it
    file (GLOB examples CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/skills/levain/examples/*.lev")
    foreach (example ${examples})
        get_filename_component (name "${example}" NAME_WE)
        add_test (NAME examples/${name} COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/guide.py"
                  $<TARGET_FILE:levain> "${example}")
        set_tests_properties (examples/${name} PROPERTIES TIMEOUT 200)
    endforeach ()
endif ()

# modules from Git
add_test (NAME module/git COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/git_dependencies.sh" $<TARGET_FILE:levain>)
set_tests_properties (module/git PROPERTIES TIMEOUT 200)

# the calls that led to an error or an exception
add_test (NAME test/trace COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/trace.sh" $<TARGET_FILE:levain>)
set_tests_properties (test/trace PROPERTIES TIMEOUT 200)

# what a program gets from the command line, and its exit code
add_test (NAME test/arguments COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/arguments.sh" $<TARGET_FILE:levain>)
set_tests_properties (test/arguments PROPERTIES TIMEOUT 200)

# what is proved again after a change
add_test (NAME module/kept_proofs COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/kept_proofs.sh" $<TARGET_FILE:levain>)
set_tests_properties (module/kept_proofs PROPERTIES TIMEOUT 200)

# what is compiled again after a change
add_test (NAME module/incremental COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/incremental.sh" $<TARGET_FILE:levain>)
set_tests_properties (module/incremental PROPERTIES TIMEOUT 600)
add_executable (hashes runtime/hashes.cpp ../src/hash.cpp)
add_test (NAME runtime/hashes COMMAND hashes)

# links, pipes and hidden files are made when the test runs
add_test (NAME module/files COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/module_files.sh" $<TARGET_FILE:levain>)
set_tests_properties (module/files PROPERTIES TIMEOUT 60)
# a debugger finds the contracts in the right file too
add_test (NAME module/lines COMMAND levain emit --no-proof
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/modules/shop")
set_tests_properties (module/lines PROPERTIES
    PASS_REGULAR_EXPRESSION "#line 6 .src/prices/Discount.lev.\n[^\n]*requires price")
add_test (NAME module/none COMMAND levain check WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
set_tests_properties (module/none PROPERTIES
    PASS_REGULAR_EXPRESSION "there is no module.toml in this directory or above it")

# a proved contract that may never end has to stay in the program, or the rest would rely on what a
# function ensures that never returned; running it would take forever, so this looks at the C++
add_test (NAME emit/endless
    COMMAND levain emit --proof "${CMAKE_CURRENT_SOURCE_DIR}/prove/endless.lev")
set_tests_properties (emit/endless PROPERTIES TIMEOUT 200
    PASS_REGULAR_EXPRESSION "lv::check<lv::ContractError> \\(\\(fn_Endless_spin")

add_test (NAME emit/endless_count
    COMMAND levain emit --proof "${CMAKE_CURRENT_SOURCE_DIR}/prove/endless_count.lev")
set_tests_properties (emit/endless_count PROPERTIES TIMEOUT 200
    PASS_REGULAR_EXPRESSION "lv::check<lv::ContractError> \\(\\(fn_EndlessCount_spin")

# a copy of which only a number is used stays in its block, which makes no difference to what it writes
add_test (NAME emit/copy_arguments
    COMMAND levain emit "${CMAKE_CURRENT_SOURCE_DIR}/run/copy_arguments.lev")
set_tests_properties (emit/copy_arguments PROPERTIES
    PASS_REGULAR_EXPRESSION "= lv::length \\(fn_Main_pick \\(lv::copyAt \\([0-9]+, context1, v_inner\\)")

# optimizing hides the crash that a wrong order of evaluation leads to
add_golden_test (run_proved_debug/order_in run order_in run --proof --debug)

# whoever uses memory after it is freed is reported by AddressSanitizer, which needs malloc for that
foreach (name atomic_numbers atomic_shared inner_arrays constructors constructors_bases constructors_changes constructors_classes constructors_interfaces constructors_values immutable_classes immutable_kinds immutable_tasks read_write_contexts published_contexts borrowed_texts message_queues message_queues_contexts message_queues_stopped tasks_all_wait tasks_all_wait_conditions tasks_all_wait_failed tasks_all_wait_inside tasks_all_wait_lent tasks_all_wait_limit tasks_all_wait_many tasks_all_wait_same tasks_all_wait_two parallel_contexts parallel_loops parallel_errors parallel_stopped time_limits wait wait_priority shared_contexts shared_contexts_from shared_contexts_two shared_contexts_when tasks_lent_contexts contexts context_block context_completed context_handed_over context_lengths context_in_objects context_links context_links_fields context_links_outside context_links_two context_links_types copy_arguments copy_into_arrays conditional_arguments conditional_texts finally_result order_in references releases releases_contracts releases_loops
         releases_objects releases_results releases_second_names releases_shared releases_texts switches array_functions array_owners array_parts array_self
         singletons singleton_exception small_floats tasks tasks_kinds tasks_locals tasks_many tasks_order)
    add_golden_test (freed/${name} run ${name} run --no-proof --debug)
    set_tests_properties (freed/${name} PROPERTIES ENVIRONMENT
        "CXX=${CMAKE_CXX_COMPILER} -fsanitize=address -DLEVAIN_CHECK_FREED;ASAN_OPTIONS=detect_leaks=0")
endforeach ()

# whatever two tasks use at once without waiting for each other is reported by ThreadSanitizer
foreach (name atomic_numbers atomic_shared inner_arrays constructors constructors_bases constructors_classes constructors_interfaces constructors_values immutable_tasks read_write_contexts published_contexts context_in_objects context_links message_queues message_queues_contexts message_queues_stopped tasks_all_wait tasks_all_wait_conditions tasks_all_wait_failed tasks_all_wait_inside tasks_all_wait_lent tasks_all_wait_limit tasks_all_wait_many tasks_all_wait_same tasks_all_wait_two parallel_contexts parallel_loops parallel_errors parallel_stopped time_limits wait wait_priority shared_contexts shared_classes shared_contexts_from shared_contexts_two shared_contexts_when singletons tasks tasks_contexts tasks_copy_rows tasks_kinds tasks_lent_contexts tasks_locals tasks_many tasks_order tasks_singletons tasks_stop
         tasks_stop_checks)
    add_golden_test (threads/${name} run ${name} run --no-proof --debug)
    set_tests_properties (threads/${name} PROPERTIES ENVIRONMENT "CXX=${CMAKE_CXX_COMPILER} -fsanitize=thread")
endforeach ()
# a program whose tasks all wait ends without them, and that is no leak
set_tests_properties (threads/tasks_all_wait threads/tasks_all_wait_conditions threads/tasks_all_wait_failed threads/tasks_all_wait_inside threads/tasks_all_wait_lent threads/tasks_all_wait_limit threads/tasks_all_wait_many threads/tasks_all_wait_same threads/tasks_all_wait_two PROPERTIES ENVIRONMENT
                      "CXX=${CMAKE_CXX_COMPILER} -fsanitize=thread;TSAN_OPTIONS=report_thread_leaks=0")

# threads that use a singleton for the first time at once, which is C++ to get them there together
find_package (Threads REQUIRED)
add_executable (singleton_threads runtime/singleton_threads.cpp)
target_compile_options (singleton_threads PRIVATE -fsanitize=thread)
target_link_libraries (singleton_threads PRIVATE cookmem::cookmem Threads::Threads -fsanitize=thread)
target_include_directories (singleton_threads PRIVATE "${PROJECT_SOURCE_DIR}/runtime")
add_test (NAME runtime/singleton_threads COMMAND singleton_threads)
set_tests_properties (runtime/singleton_threads PROPERTIES TIMEOUT 200)

# threads that make, resize and free memory of each other in the global context
add_executable (shared_context runtime/shared_context.cpp)
target_compile_options (shared_context PRIVATE -O1 -fsanitize=thread)
target_link_libraries (shared_context PRIVATE cookmem::cookmem Threads::Threads -fsanitize=thread)
target_include_directories (shared_context PRIVATE "${PROJECT_SOURCE_DIR}/runtime")
add_test (NAME runtime/shared_context COMMAND shared_context)
set_tests_properties (runtime/shared_context PROPERTIES TIMEOUT 200)

# who waits for a ReadWriteContext, in the order that the runtime promises
add_executable (read_write_order runtime/read_write_order.cpp)
target_compile_options (read_write_order PRIVATE -fsanitize=thread)
target_link_libraries (read_write_order PRIVATE cookmem::cookmem Threads::Threads -fsanitize=thread)
target_include_directories (read_write_order PRIVATE "${PROJECT_SOURCE_DIR}/runtime")
add_test (NAME runtime/read_write_order COMMAND read_write_order)

# threads that take turns, in each of the three ways to choose the next one
add_executable (turns runtime/turns.cpp)
target_compile_options (turns PRIVATE -fsanitize=undefined -fno-sanitize-recover=undefined)
target_link_libraries (turns PRIVATE cookmem::cookmem Threads::Threads -fsanitize=undefined)
target_include_directories (turns PRIVATE "${PROJECT_SOURCE_DIR}/runtime")
foreach (number 3 4 5)
    add_test (NAME runtime/turns_${number} COMMAND turns ${number})
endforeach ()

# what tasks that fail leave behind, which a program of Levain cannot see
add_executable (tasks_memory runtime/tasks_memory.cpp)
target_compile_options (tasks_memory PRIVATE -fsanitize=address)
target_link_libraries (tasks_memory PRIVATE cookmem::cookmem Threads::Threads -fsanitize=address)
target_include_directories (tasks_memory PRIVATE "${PROJECT_SOURCE_DIR}/runtime")
add_test (NAME runtime/tasks_memory COMMAND tasks_memory)

# float16 and bfloat16 against whole numbers of 128 bits, and against the processor where C++ can use it
add_executable (small_floats runtime/small_floats.cpp)
target_compile_options (small_floats PRIVATE -O2 -ffp-contract=off)
target_include_directories (small_floats PRIVATE "${PROJECT_SOURCE_DIR}/runtime")
add_test (NAME runtime/small_floats COMMAND small_floats)
