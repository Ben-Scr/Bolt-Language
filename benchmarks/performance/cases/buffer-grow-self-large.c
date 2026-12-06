#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void) {
    const int32_t count = 524288;
    int32_t *source = malloc((size_t)(count + 32) * sizeof(*source));
    if (!source) return 1;
    for (int32_t i = 0; i < count + 32; ++i) source[i] = (i * 19 + 7) & 65535;
    uint64_t checksum = 0;
    for (int32_t pass = 0; pass < 8192; ++pass) {
        int32_t retained = count + (pass & 31);
        int32_t copied = 32 + (pass & 15);
        int32_t offset = (pass * 73) % (count - 64);
        int32_t changed = (pass * 839) & (count - 1);
        source[changed] = pass + 65536;
        int32_t *dest = malloc((size_t)retained * sizeof(*dest));
        if (!dest) { free(source); return 1; }
        memcpy(dest, source, (size_t)retained * sizeof(*dest));
        int32_t *next = realloc(dest, (size_t)(2 * retained) * sizeof(*dest));
        if (!next) { free(dest); free(source); return 1; }
        dest = next;
        memcpy(dest + retained, dest + offset, (size_t)copied * sizeof(*dest));
        checksum += (uint64_t)dest[changed] + (uint64_t)dest[retained] + (uint64_t)dest[retained + copied - 1];
        for (int32_t i = pass & 127; i < retained + copied; i += 193) checksum += (uint64_t)dest[i];
        free(dest);
    }
    free(source);
    printf("%" PRIu64 "\n", checksum);
    return 0;
}
