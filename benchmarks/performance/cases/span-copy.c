#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    int32_t values[8192];
    for (int i = 0; i < 8192; ++i) values[i] = i;
    for (int pass = 0; pass < 100000; ++pass) {
        int count = 2048 + (pass & 1023);
        int from = pass & 31;
        int to = from + 1;
        if ((pass & 3) == 1) { to = from; ++from; }
        if ((pass & 3) == 2) to += 4096;
        if ((pass & 3) == 3) from += 4096;
        values[from + (pass & 2047)] = pass;
        memmove(values + to, values + from, (size_t)count * sizeof(*values));
    }
    int64_t checksum = 0;
    for (int i = 0; i < 8192; ++i) checksum += (int64_t)(i + 1) * values[i];
    printf("%" PRId64 "\n", checksum);
    return 0;
}
