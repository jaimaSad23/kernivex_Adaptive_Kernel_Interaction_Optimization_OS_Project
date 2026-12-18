# =============================================================================
# KERNIVEX - tests (M01 through M09), run with:  ctest --test-dir build --output-on-failure
#
# Labels:
#   unit        pure logic, no Windows I/O
#   capability  one real Windows capability probe per test (must be supported)
#   optional    the optional I/O ring probe (passes if supported OR unsupported)
#   cli         runs kernivex_bench.exe / kernivex_demo.exe and checks exit
#               codes, stdout and stderr
#   m02         every test added in M02 (combine with the labels below)
#   m03         protocol, memory ownership, queue and bounded stress tests
#   os          M02 tests that use real Windows objects (handles, views,
#               sockets, child processes, overlapped I/O)
# =============================================================================

add_executable(kernivex_tests
    test_main.cpp
    test_unit.cpp
    test_probes.cpp
    test_m02_handles.cpp
    test_m02_clock.cpp
    test_m02_error_cli.cpp
    test_m02_json_log.cpp
    test_m02_operations.cpp
    test_m03_memory.cpp
    test_m03_protocol.cpp
    test_m04_session.cpp
    test_m05_m07_transport.cpp
    test_m08_m09_benchmark.cpp
    test_m10_io.cpp
    test_m11_m12.cpp
    test_m13_migration.cpp
    test_m14_camo.cpp
    test_m15_forecast.cpp
    test_stage_b.cpp test_stage_c1.cpp)
target_link_libraries(kernivex_tests PRIVATE kernivex)
add_dependencies(kernivex_tests kernivex_consumer kernivex_load)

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

# --- M02 tests ---------------------------------------------------------------
set(KX_M02_UNIT_TESTS
    unit_handle_move_transfers_ownership
    unit_handle_empty_and_invalid_values
    unit_handle_reset_to_same_value_is_noop
    unit_clock_conversions_exact
    unit_clock_negative_and_truncation
    unit_clock_overflow_and_invalid_frequency
    unit_error_win32_and_winsock
    unit_error_hresult_kept_separate
    unit_error_exit_codes_and_result
    unit_cli_string_and_integer_values
    unit_cli_integer_bounds_and_overflow
    unit_cli_missing_and_invalid_values
    unit_cli_duplicate_conflict_and_positional
    unit_cli_legacy_flags_behaviour_kept
    unit_json_invalid_state_transitions
    unit_json_completion_validation
    unit_json_numbers_nesting_and_escaping
    unit_log_format_and_sanitize
    unit_log_level_filtering_and_sink
    unit_log_thread_safety
    unit_op_valid_lifecycle
    unit_op_invalid_transitions_and_duplicates
    unit_op_cancel_is_not_retirement
    unit_registry_lookup_release_and_capacity
    unit_registry_shutdown_quarantines_in_flight)

set(KX_M02_OS_TESTS
    os_handle_close_destroys_named_event
    os_handle_release_keeps_object_open
    os_handle_count_returns_to_baseline
    os_mapped_view_unmaps_memory
    os_socket_close_and_winsock_session
    os_clock_frequency_and_monotonic
    os_qpc_cross_process_ping_pong
    os_error_last_error_captured_immediately
    os_op_real_cancel_of_pending_connect
    os_op_real_overlapped_file_read)

foreach(test_name IN LISTS KX_M02_UNIT_TESTS)
    add_test(NAME ${test_name} COMMAND kernivex_tests ${test_name})
    set_tests_properties(${test_name} PROPERTIES LABELS "unit;m02" TIMEOUT 30)
endforeach()

foreach(test_name IN LISTS KX_M02_OS_TESTS)
    add_test(NAME ${test_name} COMMAND kernivex_tests ${test_name})
    set_tests_properties(${test_name} PROPERTIES LABELS "os;m02" TIMEOUT 60)
endforeach()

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

set(KX_M03_TESTS
    m03_budget_shared_reservations
    m03_pool_dimensions_and_batch_slots
    m03_lease_move_lifetime_and_reuse
    m03_pool_exhaustion_and_timeout
    m03_queue_fifo_wrap_and_close
    m03_queue_timeouts_preserve_owner
    m03_close_releases_waiters
    m03_queue_releases_undrained_leases
    m03_bounded_concurrent_frame_stress
    m03_bounded_pool_turnover_stress
    m03_crc_known_answers
    m03_wire_golden_header
    m03_frame_header_only_matches_encode
    m03_wire_payload_bounds
    m03_wire_channel_types
    m03_wire_malformed_header
    m03_wire_corruption_and_validation_order
    m03_data_order_across_epochs
    m03_parser_every_split
    m03_parser_fragmented_and_coalesced
    m03_parser_rejects_truncation
    m03_parser_fails_closed)

foreach(test_name IN LISTS KX_M03_TESTS)
    add_test(NAME ${test_name} COMMAND kernivex_tests ${test_name})
    set_tests_properties(${test_name} PROPERTIES LABELS "m03" TIMEOUT 30)
endforeach()

set(KX_M04_TESTS
    m04_identity_and_names
    m04_current_user_dacl
    m04_quoting_and_deadline
    m04_lifecycle
    m04_handshake_payload_validation
    m04_control_first_instance_and_budget
    m04_control_round_trip
    m04_control_fragmentation
    m04_control_rejects_malformed_frames
    m04_connect_and_accept_timeout
    m04_control_cancel_read_timeout
    m04_reject_foreign_pid
    m04_spawn_failure
    m04_real_session_shutdown
    m04_reject_wrong_token
    m04_handshake_timeout
    m04_child_exit_before_connect
    m04_ignored_shutdown_terminates_child
    m04_unexpected_peer_exit
    m04_repeated_sessions_release_budget)

foreach(test_name IN LISTS KX_M04_TESTS)
    add_test(NAME ${test_name} COMMAND kernivex_tests ${test_name})
    set_tests_properties(${test_name} PROPERTIES LABELS "m04;integration" TIMEOUT 60)
endforeach()


set(KX_M05_TESTS
    m05_offer_and_feedback_contract
    m05_pipe_integrity_100k
    m05_pipe_first_instance_and_pid
    m05_pipe_accept_and_read_timeout
    m05_pipe_fragmentation_and_corruption
    m05_pipe_reject_truncated_stream)
foreach(test_name IN LISTS KX_M05_TESTS)
    add_test(NAME ${test_name} COMMAND kernivex_tests ${test_name})
    set_tests_properties(${test_name} PROPERTIES LABELS "m05;integration;transport" TIMEOUT 150)
endforeach()

set(KX_M06_TESTS
    m06_socket_integrity_100k
    m06_socket_gather_large_batches
    m06_socket_wrong_token
    m06_socket_listener_closed
    m06_socket_disconnect_and_timeout)
foreach(test_name IN LISTS KX_M06_TESTS)
    add_test(NAME ${test_name} COMMAND kernivex_tests ${test_name})
    set_tests_properties(${test_name} PROPERTIES LABELS "m06;integration;transport" TIMEOUT 150)
endforeach()

set(KX_M07_TESTS
    m07_shm_integrity_100k
    m07_shm_wrap_full_and_timeout
    m07_shm_budget_collision_and_layout
    m07_shm_sleep_wakeup_stress
    m07_shm_detect_owned_child_exit)
foreach(test_name IN LISTS KX_M07_TESTS)
    add_test(NAME ${test_name} COMMAND kernivex_tests ${test_name})
    set_tests_properties(${test_name} PROPERTIES LABELS "m07;integration;transport" TIMEOUT 150)
endforeach()

set_tests_properties(m05_pipe_integrity_100k m06_socket_integrity_100k m07_shm_integrity_100k
    PROPERTIES LABELS "integration;transport;slow")
# Keep the milestone label on the long tests as well.
set_property(TEST m05_pipe_integrity_100k APPEND PROPERTY LABELS m05)
set_property(TEST m06_socket_integrity_100k APPEND PROPERTY LABELS m06)
set_property(TEST m07_shm_integrity_100k APPEND PROPERTY LABELS m07)

set(KX_M08_TESTS
    m08_histogram_quantiles_and_bounds
    m08_workloads_seed_and_bounds
    m08_measurement_wire_validation
    m08_scoped_counter_delta
    m08_bench_pipe_workloads
    m08_bench_socket_workloads
    m08_bench_shm_workloads)
set(KX_M09_TESTS
    m09_fixed_batch_limits
    m09_queue_adaptive_backpressure
    m09_real_notification_modes
    m09_shm_notification_million_handoffs)
foreach(test_name IN LISTS KX_M08_TESTS)
    add_test(NAME ${test_name} COMMAND kernivex_tests ${test_name})
    set_tests_properties(${test_name} PROPERTIES LABELS "m08;benchmark" TIMEOUT 150)
endforeach()
foreach(test_name IN LISTS KX_M09_TESTS)
    add_test(NAME ${test_name} COMMAND kernivex_tests ${test_name})
    set_tests_properties(${test_name} PROPERTIES LABELS "m09;benchmark" TIMEOUT 240)
endforeach()
set_property(TEST m09_shm_notification_million_handoffs APPEND PROPERTY LABELS slow)

set(KX_M10_TESTS
    m10_pipe_iocp_benchmark
    m10_socket_iocp_benchmark
    m10_iocp_cancel_retires_pending_read
    m10_file_depth_and_order
    m10_file_batched_completion_retrieval
    m10_file_empty_and_budget
    m10_file_invalid_requests
    m10_measurement_execution_wire)
set(KX_M10B_TESTS
    m10b_ring_group_or_fallback
    m10b_adaptive_file_order_and_limits
    m10b_depth_controller)
foreach(test_name IN LISTS KX_M10_TESTS)
    add_test(NAME ${test_name} COMMAND kernivex_tests ${test_name})
    set_tests_properties(${test_name} PROPERTIES LABELS "m10;integration" TIMEOUT 120)
endforeach()
foreach(test_name IN LISTS KX_M10B_TESTS)
    add_test(NAME ${test_name} COMMAND kernivex_tests ${test_name})
    set_tests_properties(${test_name} PROPERTIES LABELS "m10b;integration" TIMEOUT 120)
endforeach()

set(KX_M11_TESTS m11_log_parse_and_wire m11_log_split_across_chunks m11_generated_all_transports m11_file_order_ring_and_iocp m11_reject_empty_and_oversized)
set(KX_M12_TESTS m12_drab_aimd_and_guard m12_feedback_wire_and_flags m12_actual_feedback_and_deadline m12_drab_demo m12_timer_calibration)
foreach(test_name IN LISTS KX_M11_TESTS)
    add_test(NAME ${test_name} COMMAND kernivex_tests ${test_name})
    set_tests_properties(${test_name} PROPERTIES LABELS "m11;integration" TIMEOUT 120)
endforeach()
foreach(test_name IN LISTS KX_M12_TESTS)
    add_test(NAME ${test_name} COMMAND kernivex_tests ${test_name})
    set_tests_properties(${test_name} PROPERTIES LABELS "m12;integration" TIMEOUT 120)
endforeach()

set(KX_M13_TESTS m13_pipe_to_socket m13_pipe_to_shm m13_socket_to_pipe m13_socket_to_shm m13_shm_to_pipe m13_shm_to_socket m13_rollback_precommit m13_commit_ack_loss m13_slow_consumer_budget m13_hundred_migrations m13_threshold_and_wire)
foreach(test_name IN LISTS KX_M13_TESTS)
    add_test(NAME ${test_name} COMMAND kernivex_tests ${test_name})
    set_tests_properties(${test_name} PROPERTIES LABELS "m13;integration" TIMEOUT 120)
endforeach()

set(KX_M14_TESTS m14_margin_and_hysteresis m14_cooldown_pair_learning m14_causal_rate_and_invalid_inputs m14_live_camo_benchmark m14_live_camo_demo)
foreach(test_name IN LISTS KX_M14_TESTS)
    add_test(NAME ${test_name} COMMAND kernivex_tests ${test_name})
    set_tests_properties(${test_name} PROPERTIES LABELS "m14;integration" TIMEOUT 120)
endforeach()

set(KX_M15_TESTS m15_horizon_warmup_coverage m15_forecast_causality_shift m15_calibration_schema m15_model_and_eligibility m15_live_calibrated_camo)
foreach(test_name IN LISTS KX_M15_TESTS)
    add_test(NAME ${test_name} COMMAND kernivex_tests ${test_name})
    set_tests_properties(${test_name} PROPERTIES LABELS "m15;integration" TIMEOUT 120)
endforeach()

set(KX_M16_TESTS m16_joint_bounds_and_warmup m16_live_independent m16_live_reactive m16_live_predictive)
foreach(test_name IN LISTS KX_M16_TESTS)
    add_test(NAME ${test_name} COMMAND kernivex_tests ${test_name})
    set_tests_properties(${test_name} PROPERTIES LABELS "m16;integration" TIMEOUT 120)
endforeach()

set(KX_M17_TESTS m17_uncertainty_feasibility m17_file_depth_and_notify_candidates m17_live_jaco_x)
foreach(test_name IN LISTS KX_M17_TESTS)
    add_test(NAME ${test_name} COMMAND kernivex_tests ${test_name})
    set_tests_properties(${test_name} PROPERTIES LABELS "m17;integration" TIMEOUT 120)
endforeach()

# Guard against a test written in C++ but never registered here, or listed
# here but missing in C++: the program compares both lists.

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
    STDOUT "kernivex_bench 0\\.18\\.0 \\(milestone M18")
kx_add_cli_test(cli_bench_no_action kernivex_bench "" 2
    STDERR "no action given" STDOUT_EMPTY)
kx_add_cli_test(cli_bench_unknown_option kernivex_bench "--bogus" 2
    STDERR "unknown option '--bogus'" STDOUT_EMPTY)
kx_add_cli_test(cli_bench_planned_option kernivex_bench "--mode|unrecognized-mode" 2
    STDERR "unknown benchmark mode" STDOUT_EMPTY)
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
    STDOUT "kernivex_demo 0\\.18\\.0 \\(milestone M18")
kx_add_cli_test(cli_demo_no_action kernivex_demo "" 0
    STDOUT "200000 lines")
kx_add_cli_test(cli_demo_unknown_option kernivex_demo "--bogus" 2
    STDERR "unknown option '--bogus'" STDOUT_EMPTY)
kx_add_cli_test(cli_demo_planned_option kernivex_demo "--mode|unrecognized-mode" 2
    STDERR "unknown benchmark mode" STDOUT_EMPTY)

# M02: duplicate options are rejected (documented CLI policy).
kx_add_cli_test(cli_bench_duplicate_option kernivex_bench "--help|--help" 2
    STDERR "was given more than once" STDOUT_EMPTY)
kx_add_cli_test(cli_demo_duplicate_option kernivex_demo "--version|--version" 2
    STDERR "was given more than once" STDOUT_EMPTY)
set_tests_properties(cli_bench_duplicate_option cli_demo_duplicate_option PROPERTIES LABELS "cli;m02")

# M08/M09 CLI regression: real benchmark success, failure, and rejected options.
kx_add_cli_test(cli_bench_m08_json kernivex_bench "--mode|static|--transport|pipe|--messages|128|--size|256|--json" 0 JSON benchmark)
kx_add_cli_test(cli_bench_m09_json kernivex_bench "--mode|fixed|--transport|shm|--notify|grouped|--messages|128|--batch|16|--json" 0 JSON benchmark)
kx_add_cli_test(cli_bench_m08_timeout kernivex_bench "--mode|static|--transport|shm|--messages|10000|--consumer-delay-us|100000|--timeout-s|1|--json" 4 JSON benchmark_error)
kx_add_cli_test(cli_bench_m08_invalid_size kernivex_bench "--mode|static|--size|16345" 2 STDOUT_EMPTY)
kx_add_cli_test(cli_bench_m09_invalid_notify kernivex_bench "--mode|fixed|--transport|socket|--notify|grouped" 2 STDERR "only valid for shared memory" STDOUT_EMPTY)
kx_add_cli_test(cli_bench_m09_future_exec kernivex_bench "--mode|fixed|--exec|iocp|--queue-depth|2" 2 STDERR "requires independent file reads" STDOUT_EMPTY)
kx_add_cli_test(cli_bench_m09_invalid_static_batch kernivex_bench "--mode|static|--batch|16" 2 STDERR "static requires" STDOUT_EMPTY)
set_tests_properties(cli_bench_m08_json cli_bench_m08_timeout cli_bench_m08_invalid_size PROPERTIES LABELS "cli;m08;benchmark")
set_tests_properties(cli_bench_m09_json cli_bench_m09_invalid_notify cli_bench_m09_future_exec cli_bench_m09_invalid_static_batch PROPERTIES LABELS "cli;m09;benchmark")

kx_add_cli_test(cli_bench_m10_pipe_iocp kernivex_bench "--mode|fixed|--transport|pipe|--exec|iocp|--messages|128|--json" 0 JSON benchmark)
kx_add_cli_test(cli_bench_m10_socket_iocp kernivex_bench "--mode|fixed|--transport|socket|--exec|iocp|--messages|128|--json" 0 JSON benchmark)
kx_add_cli_test(cli_bench_m10_shm_rejects_iocp kernivex_bench "--transport|shm|--exec|iocp" 2 STDERR "only valid for pipe/socket" STDOUT_EMPTY)
set_tests_properties(cli_bench_m10_pipe_iocp cli_bench_m10_socket_iocp cli_bench_m10_shm_rejects_iocp PROPERTIES LABELS "cli;m10;benchmark")

# M11/M12 command-line contract, including actual demo JSON and DRAB.
kx_add_cli_test(cli_demo_m11_json kernivex_demo "--generate-lines|128|--mode|fixed|--batch|16|--transport|shm|--json" 0 JSON demo)
kx_add_cli_test(cli_demo_m11_conflicting_source kernivex_demo "--generate-lines|128|--input|logs.txt" 2 STDOUT_EMPTY)
kx_add_cli_test(cli_demo_m11_invalid_file_depth kernivex_demo "--generate-lines|128|--queue-depth|4" 2 STDERR "require --input" STDOUT_EMPTY)
kx_add_cli_test(cli_bench_m12_drab kernivex_bench "--mode|drab|--transport|pipe|--messages|128|--json" 0 JSON benchmark)
set_tests_properties(cli_demo_m11_json cli_demo_m11_conflicting_source cli_demo_m11_invalid_file_depth PROPERTIES LABELS "cli;m11")
set_tests_properties(cli_bench_m12_drab PROPERTIES LABELS "cli;m12;benchmark")

kx_add_cli_test(cli_bench_m13_threshold kernivex_bench "--mode|threshold-migration|--transport|pipe|--messages|128|--json" 0 JSON benchmark)
kx_add_cli_test(cli_bench_m13_reject_iocp kernivex_bench "--mode|threshold-migration|--exec|iocp" 2 STDERR "requires sync" STDOUT_EMPTY)
set_tests_properties(cli_bench_m13_threshold cli_bench_m13_reject_iocp PROPERTIES LABELS "cli;m13")

kx_add_cli_test(cli_bench_m14_camo kernivex_bench "--mode|camo|--transport|pipe|--messages|128|--json" 0 JSON benchmark)
kx_add_cli_test(cli_bench_m14_reject_iocp kernivex_bench "--mode|camo|--exec|iocp" 2 STDERR "requires sync" STDOUT_EMPTY)
set_tests_properties(cli_bench_m14_camo cli_bench_m14_reject_iocp PROPERTIES LABELS "cli;m14")


kx_add_cli_test(cli_bench_m15_calibration_missing kernivex_bench "--mode|camo|--calibration|kernivex-nonexistent-m15-file.json|--json" 2 JSON benchmark_error)
kx_add_cli_test(cli_bench_m15_calibration_wrong_mode kernivex_bench "--mode|fixed|--calibration|test.json" 2 STDERR "requires CAMO" STDOUT_EMPTY)
set_tests_properties(cli_bench_m15_calibration_missing cli_bench_m15_calibration_wrong_mode PROPERTIES LABELS "cli;m15")

foreach(mode independent jaco predictive)
    kx_add_cli_test(cli_m16_${mode} kernivex_bench "--mode|${mode}|--messages|128|--json" 0 JSON benchmark)
    set_tests_properties(cli_m16_${mode} PROPERTIES LABELS "cli;m16")
endforeach()

kx_add_cli_test(cli_m17_jaco_x kernivex_bench "--mode|jaco-x|--messages|128|--json" 0 JSON benchmark)
kx_add_cli_test(cli_m17_no_notify kernivex_bench "--mode|jaco-x|--transport|shm|--ablation|no-notify|--messages|128|--json" 0 JSON benchmark)
kx_add_cli_test(cli_m17_no_depth_generated kernivex_bench "--mode|jaco-x|--ablation|no-depth|--messages|128|--json" 2 JSON benchmark_error)
kx_add_cli_test(cli_m17_wrong_mode kernivex_bench "--mode|jaco|--ablation|no-notify" 2 STDERR "requires jaco-x" STDOUT_EMPTY)
set_tests_properties(cli_m17_jaco_x cli_m17_no_notify cli_m17_no_depth_generated cli_m17_wrong_mode PROPERTIES LABELS "m17;cli")

# Python is already part of the project's Windows developer environment.
find_package(Python3 3.9 REQUIRED COMPONENTS Interpreter)
add_test(NAME m18_experiment_tools COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/scripts/test_experiments.py")
kx_add_cli_test(cli_m18_weight kernivex_bench "--mode|jaco-x|--weight|latency-double|--messages|128|--json" 0 JSON benchmark)
kx_add_cli_test(cli_m18_invalid_weight kernivex_bench "--mode|jaco-x|--weight|bogus|--messages|128" 2 STDERR "unknown weight" STDOUT_EMPTY)
set_tests_properties(m18_experiment_tools cli_m18_weight cli_m18_invalid_weight PROPERTIES LABELS "m18" TIMEOUT 60)

# ---- Gap-closing Stage B: contention workloads and JACO-X ablations A1/A5/A6 ----
set(KX_STAGE_B_TESTS
    stageb_contention_helper_lifecycle
    stageb_run_under_cpu_contention
    stageb_run_under_memory_contention
    stageb_policy_no_migration_never_leaves_transport
    stageb_policy_no_hysteresis_never_slower_to_adapt
    stageb_live_no_prediction
    stageb_live_no_migration
    stageb_live_no_hysteresis)
foreach(test_name IN LISTS KX_STAGE_B_TESTS)
    add_test(NAME ${test_name} COMMAND kernivex_tests ${test_name})
    set_tests_properties(${test_name} PROPERTIES LABELS "stageb;benchmark" TIMEOUT 240)
endforeach()
foreach(ablation no-prediction no-migration no-hysteresis)
    kx_add_cli_test(cli_stageb_${ablation} kernivex_bench "--mode|jaco-x|--ablation|${ablation}|--messages|128|--json" 0 JSON benchmark)
    set_tests_properties(cli_stageb_${ablation} PROPERTIES LABELS "cli;stageb" TIMEOUT 90)
endforeach()
foreach(kind cpu memory)
    kx_add_cli_test(cli_stageb_contention_${kind} kernivex_bench "--mode|static|--contention|${kind}|--messages|128|--json" 0 JSON benchmark)
    set_tests_properties(cli_stageb_contention_${kind} PROPERTIES LABELS "cli;stageb" TIMEOUT 90)
endforeach()
kx_add_cli_test(cli_stageb_bad_contention kernivex_bench "--mode|static|--contention|gpu" 2 STDERR "unknown contention" STDOUT_EMPTY)
set_tests_properties(cli_stageb_bad_contention PROPERTIES LABELS "cli;stageb" TIMEOUT 60)

set(KX_STAGE_C1_TESTS stagec1_batching_reduces_producer_calls stagec1_repeated_runs_do_not_leak_handles
    stagec1_demo_result_identical_across_mechanisms)
foreach(test_name IN LISTS KX_STAGE_C1_TESTS)
    add_test(NAME ${test_name} COMMAND kernivex_tests ${test_name})
    set_tests_properties(${test_name} PROPERTIES LABELS "stagec1;benchmark" TIMEOUT 300)
endforeach()

# Stage C2: dashboard run controls and plotting. These need the packages in requirements.txt
# (Flask, pandas, Matplotlib) in the Python that CMake found; a missing package fails the test on purpose.
add_test(NAME stagec2_dashboard_tests COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/dashboard/test_dashboard.py")
add_test(NAME stagec2_plot_tests COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/scripts/test_plots.py")
set_tests_properties(stagec2_dashboard_tests stagec2_plot_tests PROPERTIES LABELS "stagec2;python" TIMEOUT 120)

# Registry check: must come after every test list above (Stage B lists are defined last).
set(KX_ALL_REGISTERED ${KX_UNIT_TESTS} ${KX_CAPABILITY_TESTS} probe_ioring_optional
    ${KX_M02_UNIT_TESTS} ${KX_M02_OS_TESTS} ${KX_M03_TESTS} ${KX_M04_TESTS} ${KX_M05_TESTS} ${KX_M06_TESTS} ${KX_M07_TESTS} ${KX_M08_TESTS} ${KX_M09_TESTS} ${KX_M10_TESTS} ${KX_M10B_TESTS} ${KX_M11_TESTS} ${KX_M12_TESTS} ${KX_M13_TESTS} ${KX_M14_TESTS} ${KX_M15_TESTS} ${KX_M16_TESTS} ${KX_M17_TESTS} ${KX_STAGE_B_TESTS} ${KX_STAGE_C1_TESTS})
list(JOIN KX_ALL_REGISTERED "," KX_ALL_REGISTERED_CSV)
add_test(NAME unit_test_list_matches
    COMMAND kernivex_tests --check-registered "${KX_ALL_REGISTERED_CSV}")
set_tests_properties(unit_test_list_matches PROPERTIES LABELS "unit" TIMEOUT 30)
