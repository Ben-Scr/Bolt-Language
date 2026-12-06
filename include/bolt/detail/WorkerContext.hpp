#pragma once
#include <cstdint>

// iOS archives can give each generated Bolt module its own C++ namespace.
// Keep the raw TLS slot and the host's default join list shared across modules.
namespace bolt::portable_threads {
inline thread_local std::uint8_t* active = nullptr;
struct alignas(8) RegistryStorage {
    std::uint64_t gate{};
    std::uint8_t* head{};
};
inline RegistryStorage default_registry{};
}
