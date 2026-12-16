// KERNIVEX - tiny test framework for kernivex_tests.exe (no external libraries).
//
// Each test is a function registered under a name. CTest runs
//   kernivex_tests.exe <name>
// once per test, so every test passes or fails on its own line in CTest.
#pragma once

#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

namespace kernivex::testing {

struct TestFailure : std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct TestCase {
    std::string name;
    std::function<void()> body;
};

std::vector<TestCase>& registry();

struct Registrar {
    Registrar(const char* name, std::function<void()> body) {
        registry().push_back({name, std::move(body)});
    }
};

[[noreturn]] void fail(const char* file, int line, const std::string& message);

}  // namespace kernivex::testing

#define KX_TEST_CONCAT_INNER(a, b) a##b
#define KX_TEST_CONCAT(a, b) KX_TEST_CONCAT_INNER(a, b)

// KX_TEST(unit_json_escape) { ... }
#define KX_TEST(name)                                                            \
    static void name();                                                          \
    static ::kernivex::testing::Registrar KX_TEST_CONCAT(kx_registrar_, name)(  \
        #name, &name);                                                           \
    static void name()

#define KX_CHECK(condition)                                                          \
    do {                                                                             \
        if (!(condition)) {                                                          \
            ::kernivex::testing::fail(__FILE__, __LINE__, "check failed: " #condition); \
        }                                                                            \
    } while (false)

#define KX_CHECK_MSG(condition, message)                                   \
    do {                                                                   \
        if (!(condition)) {                                                \
            ::kernivex::testing::fail(__FILE__, __LINE__, (message));      \
        }                                                                  \
    } while (false)
