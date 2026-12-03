#include <inttypes.h>
#include <stdio.h>

int main(void) {
    uint32_t state = 2654435769u;
    for (int i = 0; i < 32000000; i++) {
        uint32_t mix = state ^ (uint32_t)i;
        uint32_t quotient = mix / 32u;
        uint32_t low = mix % 256u;
        state = (mix << 9) ^ (quotient + low) ^ (mix >> 19) ^ 2770991787u;
    }
    printf("%" PRIu32 "\n", state);
    return 0;
}
