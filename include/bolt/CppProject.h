#pragma once
#include <stddef.h>

// Bind separately loaded C++ project libraries before calling their Bolt code.
// Pass NULL to obtain a library's domain, then pass that pointer to all other
// binders. Each binder also binds its declared dependencies. Repeating the same
// binding succeeds. Serialize initial binds before starting Bolt workers. When
// an image already uses a different domain, the call returns NULL and leaves
// the graph available for a subsequent compatible binding.
// The host keeps all participating libraries loaded through finalization.
typedef struct bolt_cpp_domain_v6 bolt_cpp_domain_v6;
typedef bolt_cpp_domain_v6* (*bolt_cpp_bind_fn_v6)(bolt_cpp_domain_v6*);
#ifdef __cplusplus
#define BOLT_CPP_LINKAGE extern "C"
#else
#define BOLT_CPP_LINKAGE extern
#endif
// The encoded project name preserves ASCII letters/digits; each remaining
// UTF-8 byte becomes _xhh_ using lowercase hex. Declare, e.g.,
// BOLT_DECLARE_CPP_PROJECT(Widgets); then call bolt_cpp_bind_v6_Widgets(NULL).
#define BOLT_DECLARE_CPP_PROJECT(encoded_name) \
    BOLT_CPP_LINKAGE bolt_cpp_domain_v6* bolt_cpp_bind_v6_##encoded_name(bolt_cpp_domain_v6*)
