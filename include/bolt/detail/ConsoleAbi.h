#pragma once
#include <stdio.h>

static inline FILE* bolt_console_stdout(void) { return stdout; }
// Select the buffered C function even if the SDK has fortified overloads.
static size_t (*const bolt_console_fwrite)(const void*, size_t, size_t, FILE*) = fwrite;

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
static inline void bolt_web_console_clear(void) {
    EM_ASM({ if (typeof console !== 'undefined' && console.clear) console.clear(); });
}
#endif
