// KERNIVEX - RAII owners for Win32 kernel objects (M01, strengthened in M02).
//
// RAII ("Resource Acquisition Is Initialization") means: an object owns a
// resource and its destructor releases it automatically, even when a function
// returns early. This prevents handle leaks.
//
// Ownership rules (apply to every owner in this file and in socket.hpp):
//   1. Exactly one owner closes a resource. Owners are MOVE-ONLY: copying is
//      deleted, so two objects can never believe they own the same handle.
//   2. Moving transfers ownership; the moved-from owner becomes empty.
//   3. reset(x) closes the current resource and takes x. Resetting an owner to
//      the resource it ALREADY owns does nothing (it must not close a handle
//      it then keeps - that would leave it holding a dead handle).
//   4. release() gives the resource back to the caller WITHOUT closing it; the
//      caller becomes responsible for it. Use only for deliberate hand-over or
//      for the documented "never free memory Windows may still use" leak path.
//   5. Destructors never throw and never report errors; use close_checked()
//      when the close result matters.
//   6. Never store pseudo-handles (GetCurrentProcess(), GetCurrentThread()):
//      they are not closable. GetCurrentProcess() returns the same value as
//      INVALID_HANDLE_VALUE, which these owners treat as "empty".
#pragma once

#include "kernivex/core/platform.hpp"

#include <cstddef>
#include <utility>

namespace kernivex::core {

// Different Win32 functions report failure with different values: CreateFileW
// returns INVALID_HANDLE_VALUE, CreateEventW returns nullptr. Both are "empty".
[[nodiscard]] inline bool is_valid_handle_value(HANDLE handle) noexcept {
    return handle != nullptr && handle != INVALID_HANDLE_VALUE;
}

// Owns a HANDLE that must be released with CloseHandle (events, semaphores,
// mappings, files, pipes, processes, threads, waitable timers, IOCPs).
class UniqueHandle {
public:
    UniqueHandle() noexcept = default;
    explicit UniqueHandle(HANDLE handle) noexcept : handle_(handle) {}
    ~UniqueHandle() { reset(); }

    UniqueHandle(const UniqueHandle&) = delete;
    UniqueHandle& operator=(const UniqueHandle&) = delete;

    UniqueHandle(UniqueHandle&& other) noexcept : handle_(std::exchange(other.handle_, nullptr)) {}
    UniqueHandle& operator=(UniqueHandle&& other) noexcept {
        if (this != &other) {
            reset(other.release());
        }
        return *this;
    }

    [[nodiscard]] HANDLE get() const noexcept { return handle_; }
    [[nodiscard]] bool valid() const noexcept { return is_valid_handle_value(handle_); }
    explicit operator bool() const noexcept { return valid(); }

    // Gives up ownership without closing; the owner becomes empty.
    HANDLE release() noexcept { return std::exchange(handle_, nullptr); }

    // Closes the current handle (if any) and takes `handle`. No-op when
    // `handle` is the handle already owned (rule 3).
    void reset(HANDLE handle = nullptr) noexcept {
        if (handle == handle_) {
            return;
        }
        const HANDLE old = std::exchange(handle_, handle);
        if (is_valid_handle_value(old)) {
            ::CloseHandle(old);
        }
    }

    // Closes now and reports the result: 0 on success (or if already empty),
    // otherwise the GetLastError() value captured right after CloseHandle.
    // The owner is empty afterwards in every case (never double-close).
    [[nodiscard]] unsigned long close_checked() noexcept {
        const HANDLE old = std::exchange(handle_, nullptr);
        if (!is_valid_handle_value(old)) {
            return 0;
        }
        if (::CloseHandle(old)) {
            return 0;
        }
        return ::GetLastError();
    }

    // For APIs that return a handle through an out-parameter, e.g.
    //   OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, token.put());
    // Closes any handle currently owned first.
    [[nodiscard]] HANDLE* put() noexcept {
        reset();
        return &handle_;
    }

    void swap(UniqueHandle& other) noexcept { std::swap(handle_, other.handle_); }

private:
    HANDLE handle_ = nullptr;
};

// Owns a view created by MapViewOfFile; released with UnmapViewOfFile.
// `size` is informational (the number of bytes the caller mapped).
class MappedView {
public:
    MappedView() noexcept = default;
    explicit MappedView(void* address, std::size_t size = 0) noexcept : address_(address), size_(size) {}
    ~MappedView() { reset(); }

    MappedView(const MappedView&) = delete;
    MappedView& operator=(const MappedView&) = delete;

    MappedView(MappedView&& other) noexcept
        : address_(std::exchange(other.address_, nullptr)), size_(std::exchange(other.size_, 0)) {}
    MappedView& operator=(MappedView&& other) noexcept {
        if (this != &other) {
            const std::size_t size = other.size_;
            reset(other.release(), size);
        }
        return *this;
    }

    [[nodiscard]] void* get() const noexcept { return address_; }
    [[nodiscard]] unsigned char* bytes() const noexcept { return static_cast<unsigned char*>(address_); }
    [[nodiscard]] std::size_t size() const noexcept { return size_; }
    [[nodiscard]] bool valid() const noexcept { return address_ != nullptr; }
    explicit operator bool() const noexcept { return valid(); }

    // Gives up ownership without unmapping; the owner becomes empty.
    void* release() noexcept {
        size_ = 0;
        return std::exchange(address_, nullptr);
    }

    // Unmaps the current view (if any) and takes `address`. No-op when
    // `address` is the view already owned (only the size is updated).
    void reset(void* address = nullptr, std::size_t size = 0) noexcept {
        if (address == address_) {
            size_ = (address == nullptr) ? 0 : size;
            return;
        }
        void* const old = std::exchange(address_, address);
        size_ = (address == nullptr) ? 0 : size;
        if (old != nullptr) {
            ::UnmapViewOfFile(old);
        }
    }

    // Unmaps now: 0 on success (or if empty), otherwise GetLastError().
    [[nodiscard]] unsigned long close_checked() noexcept {
        void* const old = std::exchange(address_, nullptr);
        size_ = 0;
        if (old == nullptr) {
            return 0;
        }
        if (::UnmapViewOfFile(old)) {
            return 0;
        }
        return ::GetLastError();
    }

    void swap(MappedView& other) noexcept {
        std::swap(address_, other.address_);
        std::swap(size_, other.size_);
    }

private:
    void* address_ = nullptr;
    std::size_t size_ = 0;
};

}  // namespace kernivex::core
