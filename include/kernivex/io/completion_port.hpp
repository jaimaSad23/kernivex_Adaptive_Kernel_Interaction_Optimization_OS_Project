#pragma once
#include "kernivex/core/socket.hpp"
#include "kernivex/transport/transport.hpp"
#include <span>

namespace kernivex::io {
inline constexpr std::size_t max_depth=16;
// Exactly one of input, output or gather is nonempty per request. The caller
// owns all buffers until run() returns. File reads may be independent; ordered
// streams use one slot. gather is a socket-only scatter/gather send: one
// WSASend over several buffers (the WSABUF array itself is copied at issue).
struct Request {
    std::span<std::uint8_t> input{};
    std::span<const std::uint8_t> output{};
    std::uint64_t offset=0;
    DWORD transferred=0, issue_error=0, completion_error=0, cancel_error=0;
    bool submitted=false, retired=false, cancel_requested=false;
    // Declared last so existing {input, output, offset} aggregate initializers keep working.
    std::span<const WSABUF> gather{};
};
// One private port, one associated handle, one calling/dispatching thread.
// No FILE_SKIP_COMPLETION_PORT_ON_SUCCESS and no event/APC notification.
class CompletionPort {
public:
    CompletionPort()=default;
    CompletionPort(const CompletionPort&)=delete;
    CompletionPort& operator=(const CompletionPort&)=delete;
    core::Result<void> attach(HANDLE handle, bool socket=false);
    [[nodiscard]] bool attached() const noexcept { return bool(port_); }
    // Every successful issue (including immediate success) is retired through
    // the completion port: GetQueuedCompletionStatus for the single ordered
    // request of a pipe/socket, GetQueuedCompletionStatusEx (batched
    // retrieval of every packet already queued) for multi-read file groups.
    // Timeout/error cancels remaining requests and drains them first.
    // Inability to prove retirement is fatal to this run, never buffer reuse.
    core::Result<void> run(std::span<Request> requests,transport::Stats& stats,
        process::Deadline deadline,HANDLE peer=nullptr);
private:
    core::UniqueHandle port_;
    HANDLE handle_=nullptr; // borrowed; caller keeps it alive
    bool socket_=false, file_=false;
};
[[noreturn]] void fatal_unretired(const char* reason) noexcept;
}
