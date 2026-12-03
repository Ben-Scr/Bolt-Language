#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>

static uint64_t draw(uint64_t *state) {
    uint64_t word = (*state += UINT64_C(11400714819323198485));
    word = (word ^ (word >> 30)) * UINT64_C(13787848793156543929);
    word = (word ^ (word >> 27)) * UINT64_C(10723151780598845931);
    return word ^ (word >> 31);
}

static void fill(uint8_t *output, size_t length, uint64_t *state) {
    size_t i = 0;
    for (; length - i >= 8; i += 8) {
        uint64_t word = draw(state);
        for (size_t j = 0; j < 8; j++) {
            output[i + j] = (uint8_t)word;
            word >>= 8;
        }
    }
    if (i < length) {
        uint64_t word = draw(state);
        for (; i < length; i++) {
            output[i] = (uint8_t)word;
            word >>= 8;
        }
    }
}

int main(void) {
    uint64_t state = UINT64_C(81904512), checksum = 0;
    uint8_t chunk[65539];
    for (size_t batch = 0; batch < 1000; batch++) {
        fill(chunk, sizeof(chunk), &state);
        checksum += chunk[batch] + chunk[sizeof(chunk) - batch - 1];
    }
    printf("%" PRIu64 "\n", checksum);
    return 0;
}
