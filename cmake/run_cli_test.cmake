# =============================================================================
# KERNIVEX - command-line test runner, executed by CTest with "cmake -P".
#
# Runs one executable with arguments and checks its exit code, stdout and
# stderr. Variables (passed with -D):
#   EXE            full path of the program to run (required)
#   ARGS           arguments separated by "|" (a "|" is used because CTest
#                  would split a ";" list), may be empty
#   EXPECT_EXIT    required exit code (required)
#   STDOUT_REGEX   optional regular expression stdout must match
#   STDERR_REGEX   optional regular expression stderr must match
#   STDOUT_EMPTY   optional; if TRUE, stdout must be empty
#   JSON_CHECK     optional; "capabilities" = stdout must be exactly one
#                  kernivex.capabilities.v1 JSON document with 11 supported
#                  core probes and an optional ioring entry
# =============================================================================
cmake_minimum_required(VERSION 3.25...4.5)

if(NOT DEFINED EXE OR NOT DEFINED EXPECT_EXIT)
    message(FATAL_ERROR "run_cli_test.cmake needs -DEXE=... and -DEXPECT_EXIT=...")
endif()

set(_args "")
if(DEFINED ARGS AND NOT ARGS STREQUAL "")
    string(REPLACE "|" ";" _args "${ARGS}")
endif()

execute_process(
    COMMAND "${EXE}" ${_args}
    RESULT_VARIABLE _exit
    OUTPUT_VARIABLE _stdout
    ERROR_VARIABLE _stderr
    TIMEOUT 120)

message(STATUS "command : ${EXE} ${_args}")
message(STATUS "exit    : ${_exit} (expected ${EXPECT_EXIT})")
message(STATUS "stdout  :\n${_stdout}")
message(STATUS "stderr  :\n${_stderr}")

if(NOT _exit STREQUAL "${EXPECT_EXIT}")
    message(FATAL_ERROR "FAIL: exit code was '${_exit}', expected '${EXPECT_EXIT}'")
endif()

if(DEFINED STDOUT_REGEX AND NOT STDOUT_REGEX STREQUAL "")
    if(NOT _stdout MATCHES "${STDOUT_REGEX}")
        message(FATAL_ERROR "FAIL: stdout does not match '${STDOUT_REGEX}'")
    endif()
endif()

if(DEFINED STDERR_REGEX AND NOT STDERR_REGEX STREQUAL "")
    if(NOT _stderr MATCHES "${STDERR_REGEX}")
        message(FATAL_ERROR "FAIL: stderr does not match '${STDERR_REGEX}'")
    endif()
endif()

if(STDOUT_EMPTY)
    if(NOT _stdout STREQUAL "")
        message(FATAL_ERROR "FAIL: stdout should be empty (errors belong on stderr)")
    endif()
endif()

if(DEFINED JSON_CHECK AND JSON_CHECK STREQUAL "capabilities")
    string(STRIP "${_stdout}" _json)
    # Exactly one document: must start with { and end with }.
    if(NOT _json MATCHES "^\\{.*\\}$")
        message(FATAL_ERROR "FAIL: stdout is not a single JSON object")
    endif()

    string(JSON _schema ERROR_VARIABLE _err GET "${_json}" schema)
    if(_err)
        message(FATAL_ERROR "FAIL: stdout is not valid JSON: ${_err}")
    endif()
    if(NOT _schema STREQUAL "kernivex.capabilities.v1")
        message(FATAL_ERROR "FAIL: unexpected schema '${_schema}'")
    endif()

    string(JSON _arch GET "${_json}" build target_architecture)
    if(NOT _arch STREQUAL "x64")
        message(FATAL_ERROR "FAIL: build.target_architecture is '${_arch}', expected 'x64'")
    endif()

    string(JSON _core_total GET "${_json}" summary core_total)
    string(JSON _core_supported GET "${_json}" summary core_supported)
    string(JSON _all GET "${_json}" summary core_all_supported)
    message(STATUS "core probes supported: ${_core_supported}/${_core_total} (all: ${_all})")
    if(NOT _core_total EQUAL 11)
        message(FATAL_ERROR "FAIL: expected 11 core probes, found ${_core_total}")
    endif()
    if(NOT _all)
        message(FATAL_ERROR "FAIL: not all core capabilities are supported")
    endif()

    string(JSON _count LENGTH "${_json}" probes)
    set(_found_ioring FALSE)
    math(EXPR _last "${_count} - 1")
    foreach(_i RANGE 0 ${_last})
        string(JSON _id GET "${_json}" probes ${_i} id)
        string(JSON _status GET "${_json}" probes ${_i} status)
        string(JSON _optional GET "${_json}" probes ${_i} optional)
        message(STATUS "  probe ${_id}: ${_status}")
        if(_id STREQUAL "ioring")
            set(_found_ioring TRUE)
            if(NOT _optional)
                message(FATAL_ERROR "FAIL: the ioring probe must be marked optional")
            endif()
        endif()
    endforeach()
    if(NOT _found_ioring)
        message(FATAL_ERROR "FAIL: the optional ioring probe is missing from the report")
    endif()
endif()

if(JSON_CHECK STREQUAL "benchmark" OR JSON_CHECK STREQUAL "benchmark_error")
    string(STRIP "${_stdout}" _json)
    if(NOT _json MATCHES "^\\{.*\\}$")
        message(FATAL_ERROR "FAIL: benchmark stdout is not one JSON object")
    endif()
    string(JSON _schema GET "${_json}" schema)
    string(JSON _status GET "${_json}" status)
    if(NOT _schema STREQUAL "kernivex.bench.v1")
        message(FATAL_ERROR "FAIL: unexpected benchmark schema")
    endif()
    if(JSON_CHECK STREQUAL "benchmark")
        string(JSON _count GET "${_json}" integrity received)
        string(JSON _checksum GET "${_json}" integrity checksum_ok)
        string(JSON _samples GET "${_json}" latency_us samples)
        string(JSON _syscalls GET "${_json}" counts nt_syscalls)
        string(JSON _elapsed GET "${_json}" elapsed_ns)
        string(JSON _logical GET "${_json}" counts logical_messages)
        if(NOT _status STREQUAL "ok" OR NOT _checksum OR NOT _count EQUAL 128 OR NOT _samples EQUAL _count OR NOT _logical EQUAL _count OR NOT _elapsed GREATER 0 OR NOT _syscalls STREQUAL "unavailable")
            message(FATAL_ERROR "FAIL: benchmark integrity or measurement contract")
        endif()
    else()
        string(JSON _code GET "${_json}" exit_code)
        string(JSON _checksum GET "${_json}" integrity checksum_ok)
        if(NOT _status STREQUAL "error" OR NOT _code EQUAL EXPECT_EXIT OR _checksum)
            message(FATAL_ERROR "FAIL: failed benchmark misreported as success")
        endif()
    endif()
endif()

if(JSON_CHECK STREQUAL "demo")
    string(STRIP "${_stdout}" _json)
    string(JSON _schema GET "${_json}" schema)
    string(JSON _status GET "${_json}" status)
    string(JSON _lines GET "${_json}" lines)
    string(JSON _samples GET "${_json}" ipc_latency_us samples)
    string(JSON _checksum GET "${_json}" checksum_ok)
    string(JSON _match GET "${_json}" summary_match)
    string(JSON _source GET "${_json}" source)
    string(JSON _file_io TYPE "${_json}" file_io)
    if(NOT _schema STREQUAL "kernivex.demo.v1" OR NOT _status STREQUAL "ok" OR NOT _lines EQUAL 128 OR NOT _samples EQUAL _lines OR NOT _checksum OR NOT _match OR NOT _source STREQUAL "generated" OR NOT _file_io STREQUAL "NULL")
        message(FATAL_ERROR "FAIL: demo integrity or measurement contract")
    endif()
endif()

message(STATUS "PASS")
