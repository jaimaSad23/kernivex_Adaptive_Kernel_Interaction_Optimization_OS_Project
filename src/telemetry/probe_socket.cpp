// KERNIVEX - Winsock loopback TCP probe.
//
// Listens on 127.0.0.1 with an ephemeral port (port 0 = "Windows, pick one"),
// connects a client in the same process, exchanges data both ways and checks
// that the peer address is the loopback address. Nothing listens on any
// external network interface.
#include <winsock2.h>
#include <ws2tcpip.h>

#include "probe_internal.hpp"

#include <array>
#include <utility>

namespace kernivex::telemetry {

using namespace detail;

namespace {

// Owns a SOCKET; closes it with closesocket.
class UniqueSocket {
public:
    UniqueSocket() noexcept = default;
    explicit UniqueSocket(SOCKET socket) noexcept : socket_(socket) {}
    ~UniqueSocket() { reset(); }
    UniqueSocket(const UniqueSocket&) = delete;
    UniqueSocket& operator=(const UniqueSocket&) = delete;
    UniqueSocket(UniqueSocket&& other) noexcept
        : socket_(std::exchange(other.socket_, INVALID_SOCKET)) {}
    UniqueSocket& operator=(UniqueSocket&& other) noexcept {
        if (this != &other) {
            reset(std::exchange(other.socket_, INVALID_SOCKET));
        }
        return *this;
    }
    [[nodiscard]] SOCKET get() const noexcept { return socket_; }
    [[nodiscard]] bool valid() const noexcept { return socket_ != INVALID_SOCKET; }
    void reset(SOCKET socket = INVALID_SOCKET) noexcept {
        if (socket_ != INVALID_SOCKET) {
            ::closesocket(socket_);
        }
        socket_ = socket;
    }

private:
    SOCKET socket_ = INVALID_SOCKET;
};

// Calls WSAStartup in the constructor and WSACleanup in the destructor.
class WinsockSession {
public:
    WinsockSession() noexcept {
        WSADATA data{};
        start_error_ = ::WSAStartup(MAKEWORD(2, 2), &data);
        if (start_error_ == 0) {
            version_ = data.wVersion;
        }
    }
    ~WinsockSession() {
        if (start_error_ == 0) {
            ::WSACleanup();
        }
    }
    WinsockSession(const WinsockSession&) = delete;
    WinsockSession& operator=(const WinsockSession&) = delete;

    [[nodiscard]] int start_error() const noexcept { return start_error_; }
    [[nodiscard]] WORD version() const noexcept { return version_; }

private:
    int start_error_ = -1;
    WORD version_ = 0;
};

bool set_timeouts(SOCKET socket, DWORD milliseconds) {
    const DWORD value = milliseconds;
    return ::setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&value),
                        sizeof(value)) == 0 &&
           ::setsockopt(socket, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&value),
                        sizeof(value)) == 0;
}

bool send_all(SOCKET socket, const unsigned char* data, int size, int& error) {
    int total = 0;
    while (total < size) {
        const int sent = ::send(socket, reinterpret_cast<const char*>(data + total), size - total, 0);
        if (sent == SOCKET_ERROR) {
            error = ::WSAGetLastError();
            return false;
        }
        total += sent;
    }
    return true;
}

bool receive_exact(SOCKET socket, unsigned char* data, int size, int& error) {
    int total = 0;
    while (total < size) {
        const int received = ::recv(socket, reinterpret_cast<char*>(data + total), size - total, 0);
        if (received == SOCKET_ERROR) {
            error = ::WSAGetLastError();
            return false;
        }
        if (received == 0) {
            error = WSAECONNRESET;  // peer closed early
            return false;
        }
        total += received;
    }
    return true;
}

}  // namespace

ProbeResult probe_loopback_socket() {
    ProbeResult result =
        make_result("loopback_socket", "Winsock loopback TCP (127.0.0.1, ephemeral port)");

    WinsockSession winsock;
    if (winsock.start_error() != 0) {
        set_failed(result, "WSAStartup", static_cast<unsigned long>(winsock.start_error()));
        return result;
    }
    result.facts.push_back(ProbeFact::str(
        "winsock_version", std::to_string(LOBYTE(winsock.version())) + "." +
                               std::to_string(HIBYTE(winsock.version()))));

    // 1. Listener bound to 127.0.0.1 only.
    UniqueSocket listener(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    if (!listener.valid()) {
        set_failed(result, "socket (listener)", static_cast<unsigned long>(::WSAGetLastError()));
        return result;
    }
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = 0;
    address.sin_addr.s_addr = ::htonl(INADDR_LOOPBACK);
    if (::bind(listener.get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
        set_failed(result, "bind 127.0.0.1:0", static_cast<unsigned long>(::WSAGetLastError()));
        return result;
    }
    if (::listen(listener.get(), 1) != 0) {
        set_failed(result, "listen", static_cast<unsigned long>(::WSAGetLastError()));
        return result;
    }
    sockaddr_in bound{};
    int bound_length = sizeof(bound);
    if (::getsockname(listener.get(), reinterpret_cast<sockaddr*>(&bound), &bound_length) != 0) {
        set_failed(result, "getsockname", static_cast<unsigned long>(::WSAGetLastError()));
        return result;
    }
    const unsigned short port = ::ntohs(bound.sin_port);
    result.facts.push_back(ProbeFact::u64("ephemeral_port", port));

    // 2. Client connects (loopback connect completes into the listen backlog).
    UniqueSocket client(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    if (!client.valid()) {
        set_failed(result, "socket (client)", static_cast<unsigned long>(::WSAGetLastError()));
        return result;
    }
    if (!set_timeouts(client.get(), kLongWaitMs)) {
        set_failed(result, "setsockopt timeouts (client)", static_cast<unsigned long>(::WSAGetLastError()));
        return result;
    }
    if (::connect(client.get(), reinterpret_cast<const sockaddr*>(&bound), sizeof(bound)) != 0) {
        set_failed(result, "connect to 127.0.0.1", static_cast<unsigned long>(::WSAGetLastError()));
        return result;
    }

    // TCP_NODELAY: KERNIVEX, not Nagle's algorithm, will decide batching.
    const BOOL no_delay = TRUE;
    const bool nodelay_ok = ::setsockopt(client.get(), IPPROTO_TCP, TCP_NODELAY,
                                         reinterpret_cast<const char*>(&no_delay),
                                         sizeof(no_delay)) == 0;
    result.facts.push_back(ProbeFact::flag("tcp_nodelay_set", nodelay_ok));
    if (!nodelay_ok) {
        set_failed(result, "setsockopt TCP_NODELAY", static_cast<unsigned long>(::WSAGetLastError()));
        return result;
    }

    // 3. Accept with a bounded wait: WSAPoll first so accept() cannot block forever.
    WSAPOLLFD poll_entry{};
    poll_entry.fd = listener.get();
    poll_entry.events = POLLRDNORM;
    const int ready = ::WSAPoll(&poll_entry, 1, static_cast<INT>(kLongWaitMs));
    if (ready == SOCKET_ERROR) {
        set_failed(result, "WSAPoll (waiting to accept)", static_cast<unsigned long>(::WSAGetLastError()));
        return result;
    }
    if (ready == 0) {
        set_failed_message(result, "no connection arrived to accept within 5 seconds");
        return result;
    }
    sockaddr_in peer{};
    int peer_length = sizeof(peer);
    UniqueSocket server(::accept(listener.get(), reinterpret_cast<sockaddr*>(&peer), &peer_length));
    if (!server.valid()) {
        set_failed(result, "accept", static_cast<unsigned long>(::WSAGetLastError()));
        return result;
    }
    listener.reset();  // accept exactly one connection, then stop listening
    if (!set_timeouts(server.get(), kLongWaitMs)) {
        set_failed(result, "setsockopt timeouts (server)", static_cast<unsigned long>(::WSAGetLastError()));
        return result;
    }

    const bool peer_is_loopback = peer.sin_family == AF_INET &&
                                  peer.sin_addr.s_addr == ::htonl(INADDR_LOOPBACK);
    result.facts.push_back(ProbeFact::flag("peer_is_loopback", peer_is_loopback));
    if (!peer_is_loopback) {
        set_failed_message(result, "accepted peer address is not 127.0.0.1");
        return result;
    }

    // 4. Data both ways.
    std::array<unsigned char, 4096> sent{};
    std::array<unsigned char, 4096> received{};
    int error = 0;
    fill_pattern(sent.data(), sent.size(), 31);
    if (!send_all(client.get(), sent.data(), static_cast<int>(sent.size()), error)) {
        set_failed(result, "send (client)", static_cast<unsigned long>(error));
        return result;
    }
    if (!receive_exact(server.get(), received.data(), static_cast<int>(received.size()), error)) {
        set_failed(result, "recv (server)", static_cast<unsigned long>(error));
        return result;
    }
    if (sent != received) {
        set_failed_message(result, "data received by the server differs from the data sent");
        return result;
    }
    fill_pattern(sent.data(), sent.size(), 32);
    if (!send_all(server.get(), sent.data(), static_cast<int>(sent.size()), error)) {
        set_failed(result, "send (server)", static_cast<unsigned long>(error));
        return result;
    }
    if (!receive_exact(client.get(), received.data(), static_cast<int>(received.size()), error)) {
        set_failed(result, "recv (client)", static_cast<unsigned long>(error));
        return result;
    }
    if (sent != received) {
        set_failed_message(result, "data received by the client differs from the data sent");
        return result;
    }
    result.facts.push_back(ProbeFact::u64("bytes_each_direction", sent.size()));

    ::shutdown(client.get(), SD_BOTH);
    ::shutdown(server.get(), SD_BOTH);
    set_supported(result,
                  "listener on 127.0.0.1 accepted one loopback client; 4096 bytes verified each "
                  "way; TCP_NODELAY set");
    return result;
}

}  // namespace kernivex::telemetry
