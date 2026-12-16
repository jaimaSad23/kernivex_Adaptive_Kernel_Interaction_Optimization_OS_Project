// Internal consumer executable, launched by the producer. No token in argv.
#include "kernivex/process/session.hpp"
#include <cstdio>
#include <exception>

int wmain(int argc, wchar_t* argv[]) {
    using namespace kernivex;
    try {
        if (argc != 2) {
            std::fputs("kernivex_consumer is an internal child; expected session id\n", stderr);
            return exit_code::kUsageError;
        }
        auto id = process::parse_id(argv[1]);
        if (!id) return id.error().exit_code();
        memory::Budget budget;
        auto session = process::ConsumerSession::start(id.value(), budget, process::after(process::startup_timeout));
        if (!session) {
            std::fprintf(stderr, "%s\n", session.error().to_string().c_str());
            return session.error().exit_code();
        }
        // M04 has only a control plane. M05+ adds endpoint setup/data dispatch.
        auto result = session.value()->await_shutdown(process::after(std::chrono::seconds(120)));
        if (!result) {
            std::fprintf(stderr, "%s\n", result.error().to_string().c_str());
            return result.error().exit_code();
        }
        return exit_code::kSuccess;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "consumer failed: %s\n", e.what());
        return exit_code::kRuntimeError;
    } catch (...) {
        return exit_code::kRuntimeError;
    }
}
