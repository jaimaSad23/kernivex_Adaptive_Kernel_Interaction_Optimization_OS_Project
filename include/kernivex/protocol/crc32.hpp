#pragma once
#include <cstdint>
#include <span>

namespace kernivex::protocol {
[[nodiscard]] std::uint32_t crc32(std::span<const std::uint8_t> bytes) noexcept;
}
