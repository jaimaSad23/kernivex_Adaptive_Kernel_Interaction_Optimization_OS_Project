// KERNIVEX - M02 tests: RAII ownership and real resource cleanup.
//
// "Real cleanup" is checked with evidence from Windows itself, not just by
// looking at the wrapper: a named event that was closed can no longer be
// opened by name; an unmapped view's address range is free again
// (VirtualQuery); a closed socket is rejected by getsockopt with WSAENOTSOCK;
// the process handle count returns to its starting value.
#include "test_framework.hpp"

#include "kernivex/core/handle.hpp"
#include "kernivex/core/socket.hpp"

#include <string>
#include <type_traits>
#include <utility>

using kernivex::core::MappedView;
using kernivex::core::UniqueHandle;
using kernivex::core::UniqueSocket;
using kernivex::core::WinsockSession;

// Ownership rules checked at compile time.
static_assert(!std::is_copy_constructible_v<UniqueHandle> && !std::is_copy_assignable_v<UniqueHandle>);
static_assert(!std::is_copy_constructible_v<MappedView> && !std::is_copy_assignable_v<MappedView>);
static_assert(!std::is_copy_constructible_v<UniqueSocket> && !std::is_copy_assignable_v<UniqueSocket>);
static_assert(std::is_nothrow_move_constructible_v<UniqueHandle> && std::is_nothrow_move_assignable_v<UniqueHandle>);
static_assert(std::is_nothrow_move_constructible_v<MappedView> && std::is_nothrow_move_assignable_v<MappedView>);
static_assert(std::is_nothrow_move_constructible_v<UniqueSocket> && std::is_nothrow_move_assignable_v<UniqueSocket>);
static_assert(std::is_nothrow_destructible_v<UniqueHandle> && std::is_nothrow_destructible_v<MappedView> &&
              std::is_nothrow_destructible_v<UniqueSocket>);

namespace {

std::wstring unique_name(const wchar_t* tag) {
    static unsigned counter = 0;
    LARGE_INTEGER now{};
    ::QueryPerformanceCounter(&now);
    return std::wstring(L"Local\\kernivex-m02-") + tag + L"-" + std::to_wstring(::GetCurrentProcessId()) + L"-" +
           std::to_wstring(now.QuadPart) + L"-" + std::to_wstring(++counter);
}

bool handle_is_open(HANDLE handle) {
    DWORD flags = 0;
    return ::GetHandleInformation(handle, &flags) != FALSE;
}

bool named_event_exists(const std::wstring& name) {
    HANDLE opened = ::OpenEventW(SYNCHRONIZE, FALSE, name.c_str());
    if (opened == nullptr) {
        return false;
    }
    ::CloseHandle(opened);
    return true;
}

}  // namespace

KX_TEST(unit_handle_move_transfers_ownership) {
    HANDLE raw = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
    KX_CHECK(raw != nullptr);
    UniqueHandle first(raw);
    UniqueHandle second(std::move(first));
    KX_CHECK(!first.valid());  // moved-from owner is empty
    KX_CHECK(second.get() == raw);
    UniqueHandle third;
    third = std::move(second);
    KX_CHECK(!second.valid());
    KX_CHECK(third.get() == raw);
    KX_CHECK(handle_is_open(raw));  // moving never closes

    // Move-assigning over an owner that already holds a handle closes the old one.
    HANDLE other_raw = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
    KX_CHECK(other_raw != nullptr);
    UniqueHandle other(other_raw);
    third = std::move(other);
    KX_CHECK(third.get() == other_raw);
    KX_CHECK(third.valid());

    UniqueHandle a(::CreateEventW(nullptr, TRUE, FALSE, nullptr));
    UniqueHandle b(::CreateEventW(nullptr, TRUE, FALSE, nullptr));
    const HANDLE a_raw = a.get();
    const HANDLE b_raw = b.get();
    a.swap(b);
    KX_CHECK(a.get() == b_raw && b.get() == a_raw);
}

KX_TEST(unit_handle_empty_and_invalid_values) {
    UniqueHandle empty;
    KX_CHECK(!empty.valid());
    KX_CHECK(!static_cast<bool>(empty));
    KX_CHECK(empty.close_checked() == 0);  // closing an empty owner is a no-op

    UniqueHandle invalid(INVALID_HANDLE_VALUE);  // CreateFileW-style failure value
    KX_CHECK(!invalid.valid());
    KX_CHECK(invalid.close_checked() == 0);  // never passed to CloseHandle

    KX_CHECK(!kernivex::core::is_valid_handle_value(nullptr));
    KX_CHECK(!kernivex::core::is_valid_handle_value(INVALID_HANDLE_VALUE));

    // put(): out-parameter style acquisition.
    UniqueHandle token;
    KX_CHECK(::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, token.put()) != FALSE);
    KX_CHECK(token.valid());
    KX_CHECK(token.close_checked() == 0);
    KX_CHECK(!token.valid());
    KX_CHECK(token.close_checked() == 0);  // second close is a no-op, never a double close

    MappedView no_view;
    KX_CHECK(!no_view.valid() && no_view.size() == 0 && no_view.close_checked() == 0);
}

KX_TEST(unit_handle_reset_to_same_value_is_noop) {
    HANDLE raw = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
    KX_CHECK(raw != nullptr);
    UniqueHandle owner(raw);
    owner.reset(raw);  // must NOT close the handle it keeps
    KX_CHECK(owner.get() == raw);
    KX_CHECK(handle_is_open(raw));
    owner.reset();
    KX_CHECK(!owner.valid());
}

KX_TEST(os_handle_close_destroys_named_event) {
    const std::wstring name = unique_name(L"event");
    {
        UniqueHandle event(::CreateEventW(nullptr, TRUE, FALSE, name.c_str()));
        KX_CHECK(event.valid());
        KX_CHECK(named_event_exists(name));
    }  // destructor closes the only handle -> the kernel object is destroyed
    KX_CHECK_MSG(!named_event_exists(name), "named event still exists after its owner was destroyed");
    const DWORD error = ::GetLastError();
    KX_CHECK_MSG(error == ERROR_FILE_NOT_FOUND, "expected ERROR_FILE_NOT_FOUND, got " + std::to_string(error));
}

KX_TEST(os_handle_release_keeps_object_open) {
    const std::wstring name = unique_name(L"release");
    UniqueHandle owner(::CreateEventW(nullptr, TRUE, FALSE, name.c_str()));
    KX_CHECK(owner.valid());
    HANDLE raw = owner.release();  // ownership handed to us, not closed
    KX_CHECK(!owner.valid());
    KX_CHECK(named_event_exists(name));
    KX_CHECK(::CloseHandle(raw) != FALSE);  // now we close it ourselves
    KX_CHECK(!named_event_exists(name));
}

KX_TEST(os_handle_count_returns_to_baseline) {
    DWORD before = 0;
    KX_CHECK(::GetProcessHandleCount(::GetCurrentProcess(), &before) != FALSE);
    for (int index = 0; index < 200; ++index) {
        UniqueHandle a(::CreateEventW(nullptr, TRUE, FALSE, nullptr));
        UniqueHandle b(std::move(a));
        UniqueHandle c;
        c = std::move(b);
        c.reset(::CreateEventW(nullptr, FALSE, FALSE, nullptr));  // closes the first event
        KX_CHECK(c.valid());
    }
    DWORD after = 0;
    KX_CHECK(::GetProcessHandleCount(::GetCurrentProcess(), &after) != FALSE);
    KX_CHECK_MSG(after <= before, "handle count grew from " + std::to_string(before) + " to " +
                                      std::to_string(after) + " (leak)");
}

KX_TEST(os_mapped_view_unmaps_memory) {
    constexpr DWORD kSize = 64 * 1024;
    UniqueHandle mapping(::CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, kSize, nullptr));
    KX_CHECK(mapping.valid());
    MappedView view(::MapViewOfFile(mapping.get(), FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, kSize), kSize);
    KX_CHECK(view.valid());
    void* const address = view.get();
    view.bytes()[0] = 0x5A;

    MEMORY_BASIC_INFORMATION info{};
    KX_CHECK(::VirtualQuery(address, &info, sizeof(info)) != 0);
    KX_CHECK(info.State == MEM_COMMIT && info.Type == MEM_MAPPED);

    MappedView moved(std::move(view));
    KX_CHECK(!view.valid() && view.size() == 0);
    KX_CHECK(moved.get() == address && moved.size() == kSize);
    moved.reset(address, kSize);  // same view: no unmap
    KX_CHECK(::VirtualQuery(address, &info, sizeof(info)) != 0 && info.State == MEM_COMMIT);

    KX_CHECK(moved.close_checked() == 0);
    KX_CHECK(!moved.valid());
    KX_CHECK(::VirtualQuery(address, &info, sizeof(info)) != 0);
    KX_CHECK_MSG(info.State == MEM_FREE, "address range is not free after the view was unmapped");
    KX_CHECK(moved.close_checked() == 0);  // no double unmap
}

KX_TEST(os_socket_close_and_winsock_session) {
    WinsockSession session;  // declared before the sockets: destroyed after them
    KX_CHECK_MSG(session.ok(), "WSAStartup failed: " + std::to_string(session.start_error()));
    KX_CHECK(LOBYTE(session.version()) == 2 && HIBYTE(session.version()) == 2);

    UniqueSocket first(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    KX_CHECK(first.valid());
    const SOCKET raw = first.get();
    UniqueSocket second(std::move(first));
    KX_CHECK(!first.valid());
    KX_CHECK(second.get() == raw);
    second.reset(raw);  // same socket: no close
    KX_CHECK(second.valid());

    int type = 0;
    int length = sizeof(type);
    KX_CHECK(::getsockopt(raw, SOL_SOCKET, SO_TYPE, reinterpret_cast<char*>(&type), &length) == 0);
    KX_CHECK(type == SOCK_STREAM);

    KX_CHECK(second.close_checked() == 0);
    KX_CHECK(!second.valid());
    length = sizeof(type);
    KX_CHECK(::getsockopt(raw, SOL_SOCKET, SO_TYPE, reinterpret_cast<char*>(&type), &length) == SOCKET_ERROR);
    const int error = ::WSAGetLastError();
    KX_CHECK_MSG(error == WSAENOTSOCK, "expected WSAENOTSOCK after close, got " + std::to_string(error));
    KX_CHECK(second.close_checked() == 0);  // no double close
}
