// KERNIVEX - kernivex_tests.exe main program.
//
//   kernivex_tests.exe --list     print every registered test name
//   kernivex_tests.exe <name>     run one test: exit 0 = PASS, 1 = FAIL, 2 = no such test
#include "test_framework.hpp"

#include "kernivex/core/text.hpp"
#include "kernivex/telemetry/capabilities.hpp"

#include <cstdio>
#include <exception>
#include <set>

namespace kernivex::testing {

std::vector<TestCase>& registry() {
    static std::vector<TestCase> tests;
    return tests;
}

void fail(const char* file, int line, const std::string& message) {
    throw TestFailure(std::string(file) + ":" + std::to_string(line) + ": " + message);
}

}  // namespace kernivex::testing

// Child role used by os_qpc_cross_process_ping_pong (tests/test_m02_clock.cpp).
int run_qpc_ping_pong_child(const std::vector<std::string>& arguments);
int run_m04_fault_child(int argc, wchar_t** argv);

int wmain(int argc, wchar_t* argv[]) {
    // The process-creation probe test starts this executable as a child.
    if (kernivex::telemetry::is_probe_child_invocation(argc, argv)) {
        return kernivex::telemetry::kProbeChildExitCode;
    }

    const int fault_child_exit = run_m04_fault_child(argc, argv);
    if (fault_child_exit >= 0) return fault_child_exit;

    const std::vector<std::string> arguments = kernivex::core::utf8_arguments(argc, argv);
    if (!arguments.empty() && arguments[0] == "--qpc-child") {
        return run_qpc_ping_pong_child(arguments);
    }
    auto& tests = kernivex::testing::registry();

    if (arguments.size() == 2 && arguments[0] == "--check-registered") {
        // Compare the names CMake registered with CTest against the C++ registry.
        std::set<std::string> expected;
        std::string current;
        for (const char character : arguments[1] + ",") {
            if (character == ',') {
                if (!current.empty()) {
                    expected.insert(current);
                }
                current.clear();
            } else {
                current += character;
            }
        }
        std::set<std::string> actual;
        for (const auto& test : tests) {
            actual.insert(test.name);
        }
        bool same = true;
        for (const auto& name : actual) {
            if (expected.count(name) == 0) {
                std::printf("FAIL: test '%s' exists in C++ but is not registered in tests/CMakeLists.txt\n",
                            name.c_str());
                same = false;
            }
        }
        for (const auto& name : expected) {
            if (actual.count(name) == 0) {
                std::printf("FAIL: test '%s' is registered in tests/CMakeLists.txt but missing in C++\n",
                            name.c_str());
                same = false;
            }
        }
        if (same) {
            std::printf("PASS: %zu tests registered in both places\n", actual.size());
        }
        return same ? 0 : 1;
    }

    if (arguments.size() != 1) {
        std::fprintf(stderr,
                     "usage: kernivex_tests --list | kernivex_tests <test-name> | "
                     "kernivex_tests --check-registered <name,name,...>\n");
        return 2;
    }
    if (arguments[0] == "--list") {
        for (const auto& test : tests) {
            std::printf("%s\n", test.name.c_str());
        }
        return 0;
    }

    for (const auto& test : tests) {
        if (test.name != arguments[0]) {
            continue;
        }
        try {
            test.body();
            std::printf("PASS %s\n", test.name.c_str());
            return 0;
        } catch (const kernivex::testing::TestFailure& failure) {
            std::printf("FAIL %s\n  %s\n", test.name.c_str(), failure.what());
        } catch (const std::exception& exception) {
            std::printf("FAIL %s\n  unexpected exception: %s\n", test.name.c_str(), exception.what());
        } catch (...) {
            std::printf("FAIL %s\n  unexpected unknown exception\n", test.name.c_str());
        }
        std::fflush(stdout);
        return 1;
    }

    std::fprintf(stderr, "no test named '%s' (use --list)\n", arguments[0].c_str());
    return 2;
}
