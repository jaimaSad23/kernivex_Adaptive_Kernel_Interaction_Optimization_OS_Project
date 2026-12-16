#pragma once
#include "kernivex/core/error.hpp"
#include "kernivex/core/handle.hpp"
#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace kernivex::process {
using SessionId = std::array<std::uint8_t, 16>;
using SessionToken = std::array<std::uint8_t, 16>;
struct Identity { SessionId id{}; SessionToken token{}; };
core::Result<Identity> new_identity();
std::wstring id_hex(const SessionId& id);
core::Result<SessionId> parse_id(std::wstring_view text);
std::wstring control_name(const SessionId& id);

// Owns a self-relative security descriptor allocated by LocalAlloc via SDDL.
// No inherited ACEs; only the process token's user SID is allowed.
// The same user is a trust boundary, not isolation from hostile same-user code.
class CurrentUserSecurity {
public:
    CurrentUserSecurity() = default;
    ~CurrentUserSecurity();
    CurrentUserSecurity(const CurrentUserSecurity&) = delete;
    CurrentUserSecurity& operator=(const CurrentUserSecurity&) = delete;
    CurrentUserSecurity(CurrentUserSecurity&& other) noexcept;
    CurrentUserSecurity& operator=(CurrentUserSecurity&& other) noexcept;
    static core::Result<CurrentUserSecurity> create();
    [[nodiscard]] SECURITY_ATTRIBUTES attributes() const noexcept;
private:
    PSECURITY_DESCRIPTOR descriptor_ = nullptr;
};
}
