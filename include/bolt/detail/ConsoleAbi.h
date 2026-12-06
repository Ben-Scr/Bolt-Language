#pragma once
#include <stdio.h>

#ifdef BOLT_PORTABLE_ABI_IMPLEMENTATION
#define BOLT_CONSOLE_LINKAGE BOLT_PORTABLE_ABI_IMPLEMENTATION
BOLT_CONSOLE_LINKAGE size_t bolt_console_fwrite(const void* p, size_t size, size_t n, FILE* f) { return fwrite(p,size,n,f); }
#else
#define BOLT_CONSOLE_LINKAGE static inline
// Select buffered stdio even if the target SDK has fortified overloads.
static size_t (*const bolt_console_fwrite)(const void*, size_t, size_t, FILE*) = fwrite;
#endif
BOLT_CONSOLE_LINKAGE FILE* bolt_console_stdout(void) { return stdout; }

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
BOLT_CONSOLE_LINKAGE void bolt_web_console_clear(void) {
    EM_ASM({ if (typeof console !== 'undefined' && console.clear) console.clear(); });
}
#endif
#undef BOLT_CONSOLE_LINKAGE
