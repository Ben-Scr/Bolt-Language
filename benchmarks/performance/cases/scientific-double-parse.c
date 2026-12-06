#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void) {
    const char *text[] = {
        "-1.2345678901234567e222", "9.876543210987654e-173",
        "4.2500001e115", "-7.000000000001e-259",
        "2.5e208", "-3.14159265358979323846e-81",
        "6.02214076e253", "1.0000000000000002e-303"
    };
    uint64_t sum = 17;
    for (unsigned i = 0; i < 3000011; ++i) {
        char *end;
        double value = strtod(text[(i ^ (i >> 3)) & 7], &end);
        if (*end) return 1;
        uint64_t bits;
        memcpy(&bits, &value, sizeof(bits));
        sum = ((sum << 7) | (sum >> 57)) ^ bits ^ i;
    }
    printf("%" PRIu64 "\n", sum);
    return 0;
}
