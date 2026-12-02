#include <array>
#include <bit>
#include <cstdint>
#include <iostream>
#include <limits>

// Same SplitMix64 transition and rejection rule used by Bolt's SharedRandom.
static thread_local std::uint64_t state;

static std::uint64_t next_word() {
    auto z = (state += UINT64_C(0x9e3779b97f4a7c15));
    z = (z ^ (z >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
    z = (z ^ (z >> 27)) * UINT64_C(0x94d049bb133111eb);
    return z ^ (z >> 31);
}

int main() {
    constexpr std::array<std::uint64_t, 4> bounds{
        1000, (UINT64_C(1) << 63) + 1, 1024, std::numeric_limits<std::uint64_t>::max()
    };
    state = 42;
    std::uint64_t checksum = 0;
    for (int i = 0; i < 4000000; ++i) {
        const auto bound = bounds[i & 3];
        auto value = next_word();
        if (value < bound) {
            const auto threshold = -bound % bound;
            while (value < threshold) value = next_word();
        }
        checksum = std::rotl(checksum, 11) ^ (value % bound);
    }
    std::cout << checksum << '\n';
}
