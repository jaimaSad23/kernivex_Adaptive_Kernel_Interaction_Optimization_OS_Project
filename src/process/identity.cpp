#include "kernivex/process/identity.hpp"
#include <bcrypt.h>
#include <sddl.h>
#include <memory>
#include <vector>
#include <utility>

namespace kernivex::process {
core::Result<Identity> new_identity() {
    Identity identity;
    auto status = ::BCryptGenRandom(nullptr, identity.id.data(),
        static_cast<ULONG>(identity.id.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    // BCrypt returns NTSTATUS, not a Win32 code or HRESULT. Preserve its bits in detail.
    if (status < 0) return core::Error::kernivex("BCryptGenRandom(id)",
        "NTSTATUS " + std::to_string(static_cast<long>(status)), exit_code::kRuntimeError);
    status = ::BCryptGenRandom(nullptr, identity.token.data(),
        static_cast<ULONG>(identity.token.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    if (status < 0) return core::Error::kernivex("BCryptGenRandom(token)",
        "NTSTATUS " + std::to_string(static_cast<long>(status)), exit_code::kRuntimeError);
    return identity;
}
std::wstring id_hex(const SessionId& id) {
    constexpr wchar_t digits[] = L"0123456789abcdef";
    std::wstring text;
    text.reserve(32);
    for (auto b : id) { text += digits[b >> 4]; text += digits[b & 15]; }
    return text;
}
core::Result<SessionId> parse_id(std::wstring_view text) {
    const auto invalid = [] { return core::Error::kernivex("session id", "expected 32 lowercase hex digits", exit_code::kUsageError); };
    if (text.size() != 32) return invalid();
    auto nibble = [](wchar_t c) -> int {
        if (c >= L'0' && c <= L'9') return c - L'0';
        if (c >= L'a' && c <= L'f') return c - L'a' + 10;
        return -1;
    };
    SessionId result{};
    for (std::size_t i = 0; i < result.size(); ++i) {
        int hi = nibble(text[2*i]), lo = nibble(text[2*i+1]);
        if (hi < 0 || lo < 0) return invalid();
        result[i] = static_cast<std::uint8_t>((hi << 4) | lo);
    }
    return result;
}
std::wstring control_name(const SessionId& id) {
    return L"\\\\.\\pipe\\kernivex-" + id_hex(id) + L"-control";
}
CurrentUserSecurity::~CurrentUserSecurity() { if (descriptor_) ::LocalFree(descriptor_); }
CurrentUserSecurity::CurrentUserSecurity(CurrentUserSecurity&& other) noexcept
    : descriptor_(std::exchange(other.descriptor_, nullptr)) {}
CurrentUserSecurity& CurrentUserSecurity::operator=(CurrentUserSecurity&& other) noexcept {
    if (this != &other) {
        if (descriptor_) ::LocalFree(descriptor_);
        descriptor_ = std::exchange(other.descriptor_, nullptr);
    }
    return *this;
}
core::Result<CurrentUserSecurity> CurrentUserSecurity::create() {
    core::UniqueHandle token;
    if (!::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, token.put()))
        return core::Error::last_win32("OpenProcessToken");
    DWORD size = 0;
    if (!::GetTokenInformation(token.get(), TokenUser, nullptr, 0, &size)) {
        const DWORD error = ::GetLastError();
        if (error != ERROR_INSUFFICIENT_BUFFER || size == 0 || size > 65536)
            return core::Error::win32("GetTokenInformation(size)", error);
    }
    if (size < sizeof(TOKEN_USER) || size > 65536)
        return core::Error::kernivex("GetTokenInformation", "invalid token-user length", exit_code::kRuntimeError);
    std::vector<std::uint8_t> buffer(size);
    if (!::GetTokenInformation(token.get(), TokenUser, buffer.data(), size, &size))
        return core::Error::last_win32("GetTokenInformation(TokenUser)");
    const auto* user = reinterpret_cast<const TOKEN_USER*>(buffer.data());
    LPWSTR sid = nullptr;
    if (!::ConvertSidToStringSidW(user->User.Sid, &sid))
        return core::Error::last_win32("ConvertSidToStringSidW");
    auto free_sid = [](wchar_t* p) { if (p) ::LocalFree(p); };
    std::unique_ptr<wchar_t, decltype(free_sid)> owner(sid, free_sid);
    const std::wstring sddl = std::wstring(L"D:P(A;;GA;;;") + sid + L")";
    CurrentUserSecurity result;
    if (!::ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1,
        &result.descriptor_, nullptr))
        return core::Error::last_win32("ConvertStringSecurityDescriptorToSecurityDescriptorW");
    return result;
}
SECURITY_ATTRIBUTES CurrentUserSecurity::attributes() const noexcept {
    return {sizeof(SECURITY_ATTRIBUTES), descriptor_, FALSE};
}
}
