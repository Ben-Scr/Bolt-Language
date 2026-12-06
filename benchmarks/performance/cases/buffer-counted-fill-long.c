#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

int main(void) {
    uint64_t sum = 0;
    for (int32_t pass = 0; pass < 4194304; ++pass) {
        int32_t limit = 131 + (pass & 31);
        int32_t bias = ((pass * 73) & 65535) - 32768;
        int32_t scale = (pass & 7) - 3;
        int32_t *values = malloc((size_t)(limit + 7) * sizeof(*values));
        if (!values) return 1;
        for (int32_t i = -7; i < limit; ++i)
            values[i + 7] = ((bias + i * scale) & 65535) ^ ((bias - i) & 31);
        int32_t changed = (pass * 43) & 127;
        values[changed] ^= pass & 255;
        for (int32_t i = pass & 3; i < limit + 7; ++i) sum += (uint64_t)values[i];
        free(values);
    }
    printf("%" PRIu64 "\n", sum);
    return 0;
}
