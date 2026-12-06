#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void) {
    uint64_t sum = 0;
#ifndef BenchSelfAppend
    int32_t source[128];
    for (int32_t i = 0; i < 128; ++i) source[i] = i * 23 + 3;
#endif
    for (int32_t pass = 0; pass < 4194304; ++pass) {
        int32_t retained = 64 + (pass & 31);
        int32_t copied = 32 + (pass & 15);
        int32_t offset = (pass * 13) & 15;
        int32_t *dest = malloc((size_t)retained * sizeof(*dest));
        if (!dest) return 1;
        for (int32_t i = 0; i < retained; ++i) dest[i] = (pass * 7 + i * 17) & 65535;
#ifndef BenchSelfAppend
        source[offset] = pass;
#endif
        int32_t *grown = realloc(dest, (size_t)(2 * retained) * sizeof(*dest));
        if (!grown) { free(dest); return 1; }
        dest = grown;
#ifdef BenchSelfAppend
        memcpy(dest + retained, dest + offset, (size_t)copied * sizeof(*dest));
#else
        memcpy(dest + retained, source + offset, (size_t)copied * sizeof(*dest));
#endif
        for (int32_t i = 0; i < retained + copied; ++i) sum += (uint64_t)dest[i];
        free(dest);
    }
    printf("%" PRIu64 "\n", sum);
    return 0;
}
