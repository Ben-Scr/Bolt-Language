#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

int main(void) {
    int32_t *data = malloc(8192 * sizeof(*data));
    if (!data) return 1;
    for (int32_t k = 0; k < 8192; ++k) data[k] = ((k * 37) & 2047) - 1024;
    int64_t checksum = 0;
    for (int32_t pass = 0; pass < 131072; ++pass) {
        int32_t changed = (pass * 7919) & 8191;
        data[changed] = ((pass * 113) & 4095) - 2048;
        int64_t sum = (pass & 255) - 127;
        for (int32_t i = pass & 7; i < 8192; ++i) sum += (int64_t)data[i];
        checksum += sum;
    }
    printf("%" PRId64 "\n", checksum);
    free(data);
    return 0;
}
