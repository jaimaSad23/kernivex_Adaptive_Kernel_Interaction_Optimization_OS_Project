// Internal consumer executable, launched by the producer. No token in argv.
#include "kernivex/runtime/data_session.hpp"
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
        // Control-only shutdown remains supported; DATA_OFFER selects a real data plane.
        auto result = runtime::consume_session(*session.value(), budget, process::after(std::chrono::seconds(120)));
        if (!result) {
            std::fprintf(stderr, "%s\n", result.error().to_string().c_str());
            // Best-effort structured failure over authenticated control channel.
            // Do not replace the original failure if the channel is already gone.
            if(auto* c=session.value()->control(); c&&c->connected()) {
                const int code=result.error().exit_code();
                const std::array<std::uint8_t,1> payload{static_cast<std::uint8_t>(
                    code==exit_code::kIntegrityFailure||code==exit_code::kTimeout||code==exit_code::kMigrationAmbiguous?code:exit_code::kRuntimeError)};
                (void)c->send(protocol::Type::error,session.value()->epoch(),payload,process::after(std::chrono::milliseconds(200)));
            }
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
