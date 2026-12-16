// KERNIVEX - RAII owners for Win32 kernel objects.
//
// RAII ("Resource Acquisition Is Initialization") means: an object owns a
// resource and its destructor releases it automatically, even when a function
// returns early. This prevents handle leaks.
#pragma once

#include "kernivex/core/platform.hpp"

#include <utility>

namespace kernivex::core {

// Owns a HANDLE that must be released with CloseHandle.
// Treats both nullptr and INVALID_HANDLE_VALUE as "no handle", because
// different Win32 functions use different failure values.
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
            reset(std::exchange(other.handle_, nullptr));
        }
        return *this;
    }

    [[nodiscard]] HANDLE get() const noexcept { return handle_; }
    [[nodiscard]] bool valid() const noexcept {
        return handle_ != nullptr && handle_ != INVALID_HANDLE_VALUE;
    }
    explicit operator bool() const noexcept { return valid(); }

    // Gives up ownership without closing (used only on deliberate leak paths).
    HANDLE release() noexcept { return std::exchange(handle_, nullptr); }

    void reset(HANDLE handle = nullptr) noexcept {
        if (valid()) {
            ::CloseHandle(handle_);
        }
        handle_ = handle;
    }

private:
    HANDLE handle_ = nullptr;
};

// Owns a view created by MapViewOfFile; released with UnmapViewOfFile.
class MappedView {
public:
    MappedView() noexcept = default;
    explicit MappedView(void* address) noexcept : address_(address) {}
    ~MappedView() { reset(); }

    MappedView(const MappedView&) = delete;
    MappedView& operator=(const MappedView&) = delete;

    MappedView(MappedView&& other) noexcept : address_(std::exchange(other.address_, nullptr)) {}
    MappedView& operator=(MappedView&& other) noexcept {
        if (this != &other) {
            reset(std::exchange(other.address_, nullptr));
        }
        return *this;
    }

    [[nodiscard]] void* get() const noexcept { return address_; }
    [[nodiscard]] bool valid() const noexcept { return address_ != nullptr; }
    explicit operator bool() const noexcept { return valid(); }

    void reset(void* address = nullptr) noexcept {
        if (address_ != nullptr) {
            ::UnmapViewOfFile(address_);
        }
        address_ = address;
    }

private:
    void* address_ = nullptr;
};

}  // namespace kernivex::core
