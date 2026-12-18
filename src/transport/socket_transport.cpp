#include "wire.hpp"
#include "kernivex/io/completion_port.hpp"
#include "kernivex/core/socket.hpp"
#include <ws2tcpip.h>
#include <algorithm>
#include <array>
#include <limits>

namespace kernivex::transport::detail {
namespace {
core::Result<void> nonblocking(SOCKET s) {
    u_long mode = 1;
    if (::ioctlsocket(s, FIONBIO, &mode) == SOCKET_ERROR) return Error::last_winsock("ioctlsocket(FIONBIO)");
    return {};
}
core::Result<void> configure(SOCKET s) {
    auto r = nonblocking(s);
    if (!r) return r.error();
    const int enabled = 1;
    if (::setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&enabled), sizeof(enabled)) == SOCKET_ERROR)
        return Error::last_winsock("setsockopt(TCP_NODELAY)");
    return {};
}
// Nonblocking synchronous baseline: no OVERLAPPED ownership is outstanding.
// Poll at most 50 ms to observe child exit, but honor the absolute deadline.
core::Result<void> wait_socket(SOCKET s, bool write, HANDLE peer, Deadline d, Stats* stats=nullptr) {
    while (!expired(d)) {
        if (peer_exited(peer, stats)) return failure("TCP wait", "child exited");
        fd_set ready{}, errors{};
        FD_ZERO(&ready); FD_SET(s, &ready); FD_ZERO(&errors); FD_SET(s, &errors);
        const auto ms = std::min<DWORD>(50, process::remaining_ms(d));
        timeval timeout_value{static_cast<long>(ms/1000), static_cast<long>((ms%1000)*1000)};
        if(stats) ++stats->wait_calls;
        const int n = ::select(0, write ? nullptr : &ready, write ? &ready : nullptr, &errors, &timeout_value);
        if (n == SOCKET_ERROR) return Error::last_winsock("select(data)");
        if (n > 0) {
            if (FD_ISSET(s, &errors)) {
                int error = 0, length = sizeof(error);
                if(stats) ++stats->socket_error_queries;
                if (::getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &length) == SOCKET_ERROR)
                    return Error::last_winsock("getsockopt(SO_ERROR)");
                if (error) return Error::winsock("TCP wait", error);
                return failure("TCP wait", "exceptional socket state");
            }
            return {};
        }
    }
    return timeout("TCP wait");
}
class Tcp final : public Stream {
public:
    explicit Tcp(std::uint32_t epoch) : epoch_(epoch) {}
    Offer offer() const noexcept override { return {Kind::socket, port, 0}; }
    core::Result<void> accept(DWORD, HANDLE peer, const process::SessionToken& token, Deadline d) override {
        peer_ = peer;
        for (;;) {
            auto wait = wait_socket(listener.get(), false, peer_, d);
            if (!wait) return wait.error();
            sockaddr_in remote{}; int length = sizeof(remote);
            socket.reset(::accept(listener.get(), reinterpret_cast<sockaddr*>(&remote), &length));
            if (socket) {
                listener.reset(); // exactly one accepted peer; no retry on bad AUTH
                if (remote.sin_family != AF_INET || remote.sin_addr.s_addr != htonl(INADDR_LOOPBACK))
                    return invalid("non-loopback peer");
                break;
            }
            const int e = ::WSAGetLastError();
            if (e != WSAEWOULDBLOCK) return Error::winsock("accept(data)", e);
        }
        auto r = configure(socket.get());
        if (!r) return r.error();
        // AUTH has a fixed 16-byte payload. Read only the header first, then
        // validate the length before touching the tiny fixed-size buffer.
        std::array<std::uint8_t, protocol::header_size + 16> wire{};
        r = transfer(std::span(wire).first(protocol::header_size), {}, d);
        if (!r) return r.error();
        auto header = protocol::decode_header(protocol::Channel::data, wire);
        if (!header) return header.error();
        if (header.value().fields.type != protocol::Type::auth || header.value().fields.epoch != epoch_ ||
            header.value().fields.sequence != 0 || header.value().fields.enqueue_qpc != 0 || header.value().length != token.size())
            return invalid("invalid TCP AUTH header");
        r = transfer(std::span(wire).subspan(protocol::header_size), {}, d);
        if (!r) return r.error();
        auto frame = protocol::decode(protocol::Channel::data, wire);
        if (!frame) return frame.error();
        unsigned diff = 0;
        for (std::size_t i = 0; i < token.size(); ++i) diff |= frame.value().payload[i] ^ token[i];
        ::SecureZeroMemory(wire.data(), wire.size());
        if (diff) return invalid("TCP AUTH token mismatch");
        return {};
    }
    core::Result<void> authenticate(const process::SessionToken& token, Deadline d) {
        std::array<std::uint8_t, protocol::header_size + 16> wire{};
        auto n = protocol::encode(protocol::Channel::data, {protocol::Type::auth, epoch_, 0, 0}, token, wire);
        if (!n) return n.error();
        auto r = write(wire, d);
        ::SecureZeroMemory(wire.data(), wire.size());
        return r;
    }
    core::Result<void> enable_iocp() override { return port_.attach(reinterpret_cast<HANDLE>(socket.get()),true); }
    [[nodiscard]] bool supports_gather() const noexcept override { return true; }
    // Scatter/gather send (proposal section 6.3): the segments (frame headers and
    // borrowed payloads) go out in one WSASend over several WSABUFs instead of
    // being copied into one contiguous buffer first. A partial send advances a
    // (segment, offset) cursor; the stream is never restarted or reordered.
    core::Result<void> write_gather(std::span<const std::span<const std::uint8_t>> segments, Deadline d) override {
        if(segments.size()>max_gather_segments) return invalid("too many gather segments");
        std::array<WSABUF,max_gather_segments> bufs{};
        std::size_t seg=0,skip=0;bool waited=false;
        for(;;) {
            while(seg<segments.size()&&skip==segments[seg].size()) {++seg;skip=0;}
            if(seg==segments.size()) return {};
            if(peer_exited(peer_,&counters)) return failure("TCP gather transfer","child exited");
            if(expired(d)) return timeout("TCP gather transfer");
            std::size_t count=0,total=0;
            for(std::size_t i=seg;i<segments.size();++i) {
                const auto part=segments[i].subspan(i==seg?skip:0);
                if(part.empty()) continue;
                bufs[count++]=WSABUF{static_cast<ULONG>(part.size()),const_cast<char*>(reinterpret_cast<const char*>(part.data()))};
                total+=part.size();
            }
            if(!total||total>(std::numeric_limits<DWORD>::max)()) return invalid("invalid gather size");
            std::size_t sent=0;
            if(port_.attached()) {
                io::Request request{};
                request.gather=std::span<const WSABUF>(bufs.data(),count);
                auto r=port_.run(std::span(&request,1),counters,d,peer_);if(!r) return r.error();
                if(!request.transferred) return failure("TCP gather transfer","zero transfer count");
                sent=request.transferred;
            } else {
                DWORD n=0;
                ++counters.submissions;++counters.write_calls;
                if(::WSASend(socket.get(),bufs.data(),static_cast<DWORD>(count),&n,0,nullptr,nullptr)==SOCKET_ERROR) {
                    const int e=::WSAGetLastError();
                    if(e!=WSAEWOULDBLOCK) return Error::winsock("WSASend(gather)",e);
                    auto r=wait_socket(socket.get(),true,peer_,d,&counters);if(!r) return r.error();
                    waited=true;continue;
                }
                ++counters.completions;
                if(!n) return failure("TCP gather transfer","zero transfer count");
                if(waited) {++counters.wakeups;waited=false;}
                sent=n;
            }
            if(sent>total) return failure("TCP gather transfer","invalid transfer count");
            while(sent) { // advance the cursor across segment boundaries
                const auto room=segments[seg].size()-skip;
                if(sent>=room) {sent-=room;++seg;skip=0;} else {skip+=sent;sent=0;}
            }
        }
    }
    core::Result<void> finish(Deadline d) override {
        if (expired(d)) return timeout("TCP shutdown");
        ++counters.shutdown_calls;
        if (::shutdown(socket.get(), SD_SEND) == SOCKET_ERROR) return Error::last_winsock("shutdown(SD_SEND)");
        return {};
    }
    void close() noexcept override { socket.reset(); listener.reset(); peer_ = nullptr; }
    core::WinsockSession winsock;
    core::UniqueSocket listener, socket;
    std::uint16_t port = 0;
private:
    core::Result<void> transfer(std::span<std::uint8_t> input, std::span<const std::uint8_t> output, Deadline d) override {
        const bool writing = !output.empty();
        const auto size = writing ? output.size() : input.size();
        bool waited=false;
        for (std::size_t offset = 0; offset < size;) {
            if (peer_exited(peer_, &counters)) return failure("TCP transfer", "child exited");
            if (expired(d)) return timeout("TCP transfer");
            if(port_.attached()) {
                io::Request request{writing?std::span<std::uint8_t>{}:input.subspan(offset),writing?output.subspan(offset):std::span<const std::uint8_t>{}};
                auto r=port_.run(std::span(&request,1),counters,d,peer_);if(!r) return r.error();
                if(!request.transferred) {if(!writing&&offset) return invalid("truncated frame stream");return failure(writing?"TCP transfer":"TCP EOF","zero transfer count");}
                offset+=request.transferred;continue;
            }
            const int count = static_cast<int>(size - offset);
            ++counters.submissions;
            if(writing) ++counters.write_calls; else ++counters.read_calls;
            const int n = writing ? ::send(socket.get(), reinterpret_cast<const char*>(output.data()+offset), count, 0)
                : ::recv(socket.get(), reinterpret_cast<char*>(input.data()+offset), count, 0);
            if (n == SOCKET_ERROR) {
                const int e = ::WSAGetLastError();
                if (e != WSAEWOULDBLOCK) return Error::winsock(writing ? "send(data)" : "recv(data)", e);
                auto r = wait_socket(socket.get(), writing, peer_, d, &counters);
                if (!r) return r.error();
                waited=true;
                continue;
            }
            ++counters.completions;
            if (n == 0 && !writing) {
                if (offset) return invalid("truncated frame stream");
                return failure("TCP EOF", "peer closed");
            }
            if (n <= 0 || n > count) return failure("TCP transfer", "invalid transfer count");
            if(waited) { ++counters.wakeups; waited=false; }
            offset += static_cast<std::size_t>(n);
        }
        return {};
    }
    io::CompletionPort port_;
    std::uint32_t epoch_;
    HANDLE peer_ = nullptr;
};
core::Result<void> check_winsock(const Tcp& tcp) {
    if (!tcp.winsock.ok()) return Error::winsock("WSAStartup", tcp.winsock.start_error());
    if (tcp.winsock.version() != MAKEWORD(2, 2)) return failure("WSAStartup", "Winsock 2.2 unavailable");
    return {};
}
sockaddr_in loopback(std::uint16_t port) {
    sockaddr_in addr{}; addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK); addr.sin_port = htons(port); return addr;
}
}
core::Result<std::unique_ptr<Wire>> socket_listen(std::uint32_t epoch) {
    auto tcp = std::make_unique<Tcp>(epoch);
    auto r = check_winsock(*tcp);
    if (!r) return r.error();
    tcp->listener.reset(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    if (!tcp->listener) return Error::last_winsock("socket(listener)");
    r = nonblocking(tcp->listener.get());
    if (!r) return r.error();
    int exclusive = 1;
    if (::setsockopt(tcp->listener.get(), SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&exclusive), sizeof(exclusive)) == SOCKET_ERROR)
        return Error::last_winsock("setsockopt(SO_EXCLUSIVEADDRUSE)");
    auto addr = loopback(0);
    if (::bind(tcp->listener.get(), reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR)
        return Error::last_winsock("bind(loopback)");
    int length = sizeof(addr);
    if (::getsockname(tcp->listener.get(), reinterpret_cast<sockaddr*>(&addr), &length) == SOCKET_ERROR)
        return Error::last_winsock("getsockname");
    tcp->port = ntohs(addr.sin_port);
    if (!tcp->port) return failure("getsockname", "zero assigned port");
    if (::listen(tcp->listener.get(), 1) == SOCKET_ERROR) return Error::last_winsock("listen(data)");
    return std::unique_ptr<Wire>(std::move(tcp));
}
core::Result<std::unique_ptr<Wire>> socket_connect(Offer offer, const process::Identity& identity, std::uint32_t epoch, Deadline d) {
    auto tcp = std::make_unique<Tcp>(epoch);
    auto r = check_winsock(*tcp);
    if (!r) return r.error();
    tcp->port = offer.port;
    tcp->socket.reset(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    if (!tcp->socket) return Error::last_winsock("socket(client)");
    r = configure(tcp->socket.get());
    if (!r) return r.error();
    auto addr = loopback(offer.port);
    if (expired(d)) return timeout("TCP connect");
    if (::connect(tcp->socket.get(), reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR) {
        const int e = ::WSAGetLastError();
        if (e != WSAEWOULDBLOCK && e != WSAEINPROGRESS) return Error::winsock("connect(data)", e);
        r = wait_socket(tcp->socket.get(), true, nullptr, d);
        if (!r) return r.error();
        int error = 0, length = sizeof(error);
        if (::getsockopt(tcp->socket.get(), SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &length) == SOCKET_ERROR)
            return Error::last_winsock("getsockopt(connect)");
        if (error) return Error::winsock("connect(data)", error);
    }
    r = tcp->authenticate(identity.token, d);
    if (!r) return r.error();
    return std::unique_ptr<Wire>(std::move(tcp));
}
}
