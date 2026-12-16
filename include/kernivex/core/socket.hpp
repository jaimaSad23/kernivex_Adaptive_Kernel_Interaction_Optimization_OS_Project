// KERNIVEX - Winsock RAII owners (M02).
//
// UniqueSocket follows the ownership rules documented in handle.hpp, using
// closesocket instead of CloseHandle.
//
// WinsockSession: every successful WSAStartup must be matched by exactly one
// WSACleanup. A WinsockSession calls WSAStartup(2.2) in its constructor and,
// only if that succeeded, WSACleanup in its destructor. Sessions may be nested
// (Winsock counts them). Keep a session alive for as long as any socket of
// that component is open: destroy sockets BEFORE the session (declare the
// session first, sockets after it, so C++ destroys them in the right order).
#pragma once

#include "kernivex/core/platform.hpp"

#include <winsock2.h>

#include <utility>

namespace kernivex::core {

class UniqueSocket {
public:
    UniqueSocket() noexcept = default;
    explicit UniqueSocket(SOCKET socket) noexcept : socket_(socket) {}
    ~UniqueSocket() { reset(); }

    UniqueSocket(const UniqueSocket&) = delete;
    UniqueSocket& operator=(const UniqueSocket&) = delete;

    UniqueSocket(UniqueSocket&& other) noexcept : socket_(std::exchange(other.socket_, INVALID_SOCKET)) {}
    UniqueSocket& operator=(UniqueSocket&& other) noexcept {
        if (this != &other) {
            reset(other.release());
        }
        return *this;
    }

    [[nodiscard]] SOCKET get() const noexcept { return socket_; }
    [[nodiscard]] bool valid() const noexcept { return socket_ != INVALID_SOCKET; }
    explicit operator bool() const noexcept { return valid(); }

    [[nodiscard]] SOCKET release() noexcept { return std::exchange(socket_, INVALID_SOCKET); }

    // Closes the current socket (if any) and takes `socket`; no-op when it is
    // the socket already owned.
    void reset(SOCKET socket = INVALID_SOCKET) noexcept {
        if (socket == socket_) {
            return;
        }
        const SOCKET old = std::exchange(socket_, socket);
        if (old != INVALID_SOCKET) {
            ::closesocket(old);
        }
    }

    // Closes now: 0 on success (or if empty), otherwise the WSAGetLastError()
    // value captured right after closesocket. Empty afterwards in every case.
    [[nodiscard]] int close_checked() noexcept {
        const SOCKET old = std::exchange(socket_, INVALID_SOCKET);
        if (old == INVALID_SOCKET) {
            return 0;
        }
        if (::closesocket(old) == 0) {
            return 0;
        }
        return ::WSAGetLastError();
    }

    void swap(UniqueSocket& other) noexcept { std::swap(socket_, other.socket_); }

private:
    SOCKET socket_ = INVALID_SOCKET;
};

class WinsockSession {
public:
    WinsockSession() noexcept {
        WSADATA data{};
        start_error_ = ::WSAStartup(MAKEWORD(2, 2), &data);  // returns the error directly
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
    WinsockSession(WinsockSession&&) = delete;
    WinsockSession& operator=(WinsockSession&&) = delete;

    [[nodiscard]] bool ok() const noexcept { return start_error_ == 0; }
    [[nodiscard]] int start_error() const noexcept { return start_error_; }
    [[nodiscard]] WORD version() const noexcept { return version_; }

private:
    int start_error_ = -1;
    WORD version_ = 0;
};

}  // namespace kernivex::core
