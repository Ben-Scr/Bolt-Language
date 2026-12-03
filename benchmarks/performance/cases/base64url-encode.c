#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static char *encode(const uint8_t *input, size_t count, int padding, size_t *length) {
    static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    size_t tail = count % 3;
    *length = (count + 2) / 3 * 4;
    if (!padding && tail) *length -= 3 - tail;
    char *result = malloc(*length + 1);
    if (!result) return NULL;

    size_t i = 0, out = 0;
    while (count - i >= 3) {
        unsigned word = (input[i] << 16) | (input[i + 1] << 8) | input[i + 2];
        result[out++] = alphabet[word >> 18];
        result[out++] = alphabet[(word >> 12) & 63];
        result[out++] = alphabet[(word >> 6) & 63];
        result[out++] = alphabet[word & 63];
        i += 3;
    }
    if (tail) {
        unsigned word = input[i] << 16;
        if (tail == 2) word |= input[i + 1] << 8;
        result[out++] = alphabet[word >> 18];
        result[out++] = alphabet[(word >> 12) & 63];
        if (tail == 2) result[out++] = alphabet[(word >> 6) & 63];
        else if (padding) result[out++] = '=';
        if (padding) result[out++] = '=';
    }
    result[out] = '\0';
    return result;
}

int main(void) {
    uint8_t source[4097];
    for (size_t i = 0; i < sizeof(source); ++i) source[i] = (uint8_t)i;
    long long total = 0;
    for (int i = 0; i < 2048; ++i) {
        source[i] = (uint8_t)(i * 3);
        size_t length;
        char *encoded = encode(source, sizeof(source), i & 1, &length);
        if (!encoded) return 1;
        total += (long long)length + encoded[29] + encoded[5462];
        free(encoded);
    }
    printf("%lld\n", total);
    return 0;
}
