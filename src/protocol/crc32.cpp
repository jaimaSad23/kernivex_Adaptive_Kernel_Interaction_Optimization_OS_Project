#include "kernivex/protocol/crc32.hpp"
#include <array>

namespace kernivex::protocol {
namespace {
constexpr auto make_table() {
    std::array<std::uint32_t, 256> table{};
    for (std::uint32_t i = 0; i < table.size(); ++i) {
        auto value = i;
        for (int bit = 0; bit < 8; ++bit) {
            value = (value >> 1) ^ ((value & 1u) ? 0xedb88320u : 0u);
        }
        table[i] = value;
    }
    return table;
}
constexpr auto table = make_table();
}
std::uint32_t crc32(std::span<const std::uint8_t> bytes) noexcept {
    std::uint32_t value = 0xffffffffu;
    for (auto byte : bytes) value = (value >> 8) ^ table[(value ^ byte) & 0xffu];
    return ~value;
}
}
