#pragma once
#include <bolt/ArenaCpp.hpp>
#include <cstdint>

// Mobile static archives rename their generated Bolt namespaces. Storage for
// ownership checks must have the same linker identity in every translation unit.
namespace bolt::portable_ownership {
alignas(8) inline std::uint64_t gates[256]{};
inline std::uint8_t* heads[256]{};

template<class T,class Check> void checked_delete(T* pointer,Check check) {
    if(!pointer)return;
    const void* allocation=pointer;
    if constexpr(std::is_polymorphic_v<T>)allocation=dynamic_cast<const void*>(pointer);
    check(static_cast<std::uint8_t*>(const_cast<void*>(allocation)));
    native::checked_delete(pointer);
}
}
