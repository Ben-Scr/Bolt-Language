#pragma once
#include <cstdint>
#include <string_view>

namespace bolt::native::detail {
// Compatibility objects and legacy runtime containers use the same byte hash
// as the Bolt string implementation, including for empty and malformed text.
constexpr std::uint64_t text_hash(std::string_view bytes) noexcept {
    std::uint64_t result = UINT64_C(14695981039346656037);
    for (unsigned char value : bytes) result = (result ^ value) * UINT64_C(1099511628211);
    return result;
}
}
