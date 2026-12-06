#pragma once
#include <algorithm>
#include <atomic>
#include <vector>
#include <bolt/CppProject.h>
#include <bolt/PortableOwnership.hpp>
#include <bolt/detail/EcsWorld.h>
#include <bolt/detail/WorkerContext.hpp>

// Only addresses and C-compatible function pointers cross an image boundary.
// Request the calling thread's TLS slot from its provider on every access.
struct bolt_cpp_domain_v6 {
    std::uint64_t* world;
    std::uint64_t* gates;
    std::uint8_t** heads;
    std::uint8_t** cells;
    void (*install_finalizer)(void (*)());
    std::uint8_t** (*active_slot)();
    void* workers;
};

namespace bolt::detail {
inline bolt_cpp_domain_v6 cpp_domain_v6{
    &bolt_ecs_world_counter, portable_ownership::gates, portable_ownership::heads,
    &portable_ownership::cells, portable_ownership::install_finalizer,
    [] { return &portable_threads::active; }, &portable_threads::default_registry
};

// An image enumerates its binding and those of its declared dependencies. All
// callbacks have scalar C-compatible signatures. The invoking image alone owns
// the temporary vector. Visiting each member once also handles diamond graphs.
struct CppDomainMember {
    int (*accepts)(bolt_cpp_domain_v6*);
    int (*install)(bolt_cpp_domain_v6*);
};
using CppVisitDomainMember = int (*)(void*,const CppDomainMember*);
using CppVisitDomain = void (*)(void*,CppVisitDomainMember);
inline bolt_cpp_domain_v6* bind_cpp_graph(bolt_cpp_domain_v6* domain,CppVisitDomain walk) noexcept {
    try {
        std::vector<const CppDomainMember*> members;
        walk(&members,[](void* context,const CppDomainMember* member){
            auto& list=*static_cast<std::vector<const CppDomainMember*>*>(context);
            if(std::find(list.begin(),list.end(),member)!=list.end())return 0;
            list.push_back(member);
            return 1;
        });
        for(auto* member:members)if(!member->accepts(domain))return nullptr;
        for(auto* member:members)if(!member->install(domain))return nullptr;
        return domain;
    } catch(const std::bad_alloc&) { return nullptr; }
}

// Internal-linkage tags keep installation local even on linkers that coalesce
// inline SDK symbols. First use fixes a domain for this translation unit.
template<class Module> class CppProjectState {
    static inline std::atomic<bolt_cpp_domain_v6*> selected{nullptr};
public:
    static inline const CppDomainMember member{
        [](bolt_cpp_domain_v6* domain)->int {
            auto* current=selected.load(std::memory_order_acquire);
            return !current || current==domain;
        },
        [](bolt_cpp_domain_v6* domain)->int {
            bolt_cpp_domain_v6* expected=nullptr;
            return selected.compare_exchange_strong(expected,domain) || expected==domain;
        }
    };
    static bolt_cpp_domain_v6* candidate() {
        auto* current=selected.load(std::memory_order_acquire);
        return current ? current : &cpp_domain_v6;
    }
    static bolt_cpp_domain_v6* get() {
        if(auto* current=selected.load(std::memory_order_acquire))return current;
        bolt_cpp_domain_v6* expected=nullptr;
        return selected.compare_exchange_strong(expected,&cpp_domain_v6) ? &cpp_domain_v6 : expected;
    }
};
}
