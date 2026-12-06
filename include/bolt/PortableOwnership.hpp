#pragma once
#include <cstdint>
#include <memory>

// Module namespaces are renamed independently. The registry's storage and the
// calling convention of typed destructors have a single ABI in the application.
namespace bolt::portable_ownership {
inline namespace abi_v6 {
alignas(8) inline std::uint64_t gates[1]{};
inline std::uint8_t* heads[256]{};
inline std::uint8_t* cells=nullptr;

// The first generated entry or static accessor installs one cleanup for all
// statically linked modules, before constructing any Shared-valued statics.
inline void install_finalizer(void (*run)()) {
    struct Finalizer {
        void (*run)();
        ~Finalizer(){run();}
    };
    static const Finalizer guard{run};
    (void)guard;
}
using Destructor = void (*)(std::uint8_t*);

template<class T,class... Bases,class Register> T* track(T* pointer,Register publish) {
    std::unique_ptr<T> pending(pointer);
    static Destructor destroy=[](std::uint8_t* address){ delete reinterpret_cast<T*>(address); };
    std::uint8_t* aliases[]{reinterpret_cast<std::uint8_t*>(pointer),
                            reinterpret_cast<std::uint8_t*>(static_cast<Bases*>(pointer))...};
    publish(aliases,static_cast<std::int32_t>(sizeof...(Bases)+1),reinterpret_cast<std::uint8_t*>(&destroy));
    return pending.release();
}

inline void destroy(std::uint8_t* descriptor,std::uint8_t* allocation) {
    (*reinterpret_cast<Destructor*>(descriptor))(allocation);
}

template<class T,class Check> void checked_delete(T* pointer,Check take) {
    if(!pointer)return;
    std::uint8_t *allocation=nullptr,*descriptor=nullptr;
    take(const_cast<std::uint8_t*>(reinterpret_cast<const std::uint8_t*>(pointer)),allocation,descriptor);
    destroy(descriptor,allocation);
}
}
}
