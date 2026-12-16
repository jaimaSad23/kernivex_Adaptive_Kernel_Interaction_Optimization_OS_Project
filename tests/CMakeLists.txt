# =============================================================================
# KERNIVEX - M01 tests, run with:  ctest --test-dir build --output-on-failure
#
# Labels:
#   unit        pure logic, no Windows I/O
#   capability  one real Windows capability probe per test (must be supported)
#   optional    the optional I/O ring probe (passes if supported OR unsupported)
#   cli         runs kernivex_bench.exe / kernivex_demo.exe and checks exit
#               codes, stdout and stderr
# =============================================================================

add_executable(kernivex_tests
    test_main.cpp
    test_unit.cpp
    test_probes.cpp)
target_link_libraries(kernivex_tests PRIVATE kernivex)

# --- Unit and capability tests: one CTest test per registered test name -----
set(KX_UNIT_TESTS
    unit_json_escape
    unit_json_writer_structure
    unit_json_writer_nonfinite_is_null
    unit_cli_supported_flags
    unit_cli_unknown_option_rejected
    unit_cli_planned_option_rejected
    unit_cli_value_and_stray_word_rejected
    unit_utf8_round_trip
    unit_win32_error_text
    unit_probe_status_names)

set(KX_CAPABILITY_TESTS
    probe_process_creation
    probe_named_pipe
    probe_loopback_socket
    probe_shared_memory
    probe_named_event
    probe_named_semaphore
    probe_qpc
    probe_waitable_timer
    probe_overlapped_io
    probe_cancel_io
    probe_iocp
    probe_report_has_all_probes)

foreach(test_name IN LISTS KX_UNIT_TESTS)
    add_test(NAME ${test_name} COMMAND kernivex_tests ${test_name})
    set_tests_properties(${test_name} PROPERTIES LABELS "unit" TIMEOUT 30)
endforeach()

foreach(test_name IN LISTS KX_CAPABILITY_TESTS)
    add_test(NAME ${test_name} COMMAND kernivex_tests ${test_name})
    set_tests_properties(${test_name} PROPERTIES LABELS "capability" TIMEOUT 90)
endforeach()

add_test(NAME probe_ioring_optional COMMAND kernivex_tests probe_ioring_optional)
set_tests_properties(probe_ioring_optional PROPERTIES LABELS "capability;optional" TIMEOUT 90)

# Guard against a test written in C++ but never registered here, or listed
# here but missing in C++: the program compares both lists.
set(KX_ALL_REGISTERED ${KX_UNIT_TESTS} ${KX_CAPABILITY_TESTS} probe_ioring_optional)
list(JOIN KX_ALL_REGISTERED "," KX_ALL_REGISTERED_CSV)
add_test(NAME unit_test_list_matches
    COMMAND kernivex_tests --check-registered "${KX_ALL_REGISTERED_CSV}")
set_tests_properties(unit_test_list_matches PROPERTIES LABELS "unit" TIMEOUT 30)

# --- Command-line contract tests ---------------------------------------------
set(KX_CLI_SCRIPT "${CMAKE_SOURCE_DIR}/cmake/run_cli_test.cmake")

# kx_add_cli_test(<name> <target> <args separated by |> <expected exit>
#                 [STDOUT regex] [STDERR regex] [JSON kind] [STDOUT_EMPTY])
function(kx_add_cli_test name target args expect_exit)
    cmake_parse_arguments(PARSE_ARGV 4 KX "STDOUT_EMPTY" "STDOUT;STDERR;JSON" "")
    add_test(NAME ${name}
        COMMAND "${CMAKE_COMMAND}"
            "-DEXE=$<TARGET_FILE:${target}>"
            "-DARGS=${args}"
            "-DEXPECT_EXIT=${expect_exit}"
            "-DSTDOUT_REGEX=${KX_STDOUT}"
            "-DSTDERR_REGEX=${KX_STDERR}"
            "-DJSON_CHECK=${KX_JSON}"
            "-DSTDOUT_EMPTY=${KX_STDOUT_EMPTY}"
            -P "${KX_CLI_SCRIPT}")
    set_tests_properties(${name} PROPERTIES LABELS "cli" TIMEOUT 150)
endfunction()

kx_add_cli_test(cli_bench_help kernivex_bench "--help" 0
    STDOUT "Usage: kernivex_bench")
kx_add_cli_test(cli_bench_help_short kernivex_bench "-h" 0
    STDOUT "Usage: kernivex_bench")
kx_add_cli_test(cli_bench_version kernivex_bench "--version" 0
    STDOUT "kernivex_bench 0\\.1\\.0 \\(milestone M01")
kx_add_cli_test(cli_bench_no_action kernivex_bench "" 2
    STDERR "not implemented in M01" STDOUT_EMPTY)
kx_add_cli_test(cli_bench_unknown_option kernivex_bench "--bogus" 2
    STDERR "unknown option '--bogus'" STDOUT_EMPTY)
kx_add_cli_test(cli_bench_planned_option kernivex_bench "--mode|drab" 2
    STDERR "not implemented yet" STDOUT_EMPTY)
kx_add_cli_test(cli_bench_value_on_flag kernivex_bench "--json=1" 2
    STDERR "does not take a value" STDOUT_EMPTY)
kx_add_cli_test(cli_bench_json_without_probe kernivex_bench "--json" 2
    STDERR "need --probe-capabilities" STDOUT_EMPTY)
kx_add_cli_test(cli_bench_probe_text kernivex_bench "--probe-capabilities" 0
    STDOUT "11/11 core capabilities supported")
kx_add_cli_test(cli_bench_probe_json kernivex_bench "--probe-capabilities|--json" 0
    JSON capabilities)

kx_add_cli_test(cli_demo_help kernivex_demo "--help" 0
    STDOUT "Usage: kernivex_demo")
kx_add_cli_test(cli_demo_version kernivex_demo "--version" 0
    STDOUT "kernivex_demo 0\\.1\\.0 \\(milestone M01")
kx_add_cli_test(cli_demo_no_action kernivex_demo "" 2
    STDERR "not implemented in M01" STDOUT_EMPTY)
kx_add_cli_test(cli_demo_unknown_option kernivex_demo "--bogus" 2
    STDERR "unknown option '--bogus'" STDOUT_EMPTY)
kx_add_cli_test(cli_demo_planned_option kernivex_demo "--input|logs.txt" 2
    STDERR "planned for milestone M11" STDOUT_EMPTY)
