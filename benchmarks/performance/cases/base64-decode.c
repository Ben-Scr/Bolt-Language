#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Decode contiguous input into caller-owned storage. Each lookup
   table admits its own alphabet, including the standard aliases in URL mode. */
static size_t decode(const uint8_t *src, size_t n, const uint8_t table[256],
                     int url, uint8_t *out) {
    if (!n || (n % 4 == 1) || (!url && n % 4)) return 0;
    size_t digits = n;
    while (digits && src[digits - 1] == '=') --digits;
    if ((n - digits) + ((4 - n % 4) % 4) > 2) return 0;
    size_t i = 0, j = 0;
    while (digits - i >= 4) {
        unsigned a = table[src[i]], b = table[src[i + 1]];
        unsigned c = table[src[i + 2]], d = table[src[i + 3]];
        if ((a | b | c | d) > 63) return 0;
        out[j++] = (uint8_t)((a << 2) | (b >> 4));
        out[j++] = (uint8_t)((b << 4) | (c >> 2));
        out[j++] = (uint8_t)((c << 6) | d);
        i += 4;
    }
    if (i < digits) {
        unsigned a = table[src[i]], b = table[src[i + 1]];
        unsigned c = digits - i == 3 ? table[src[i + 2]] : 0;
        if ((a | b | c) > 63) return 0;
        out[j++] = (uint8_t)((a << 2) | (b >> 4));
        if (digits - i == 3) out[j++] = (uint8_t)((b << 4) | (c >> 2));
    }
    return j;
}

int main(void) {
    const size_t digits[] = {16, 18, 255, 254, 2048, 2047, 4094, 4096};
    const char *alphabet[] = {"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/",
                              "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_"};
    uint8_t texts[8][4096], out[3072], tables[2][256];
    size_t lengths[8];
    memset(tables, 255, sizeof tables);
    for (size_t i = 0; i < 64; ++i) {
        tables[0][(uint8_t)alphabet[0][i]] = (uint8_t)i;
        tables[1][(uint8_t)alphabet[0][i]] = (uint8_t)i;
        tables[1][(uint8_t)alphabet[1][i]] = (uint8_t)i;
    }
    for (size_t slot = 0; slot < 8; ++slot) {
        size_t n = digits[slot], padding = slot % 2 ? 0 : (4 - n % 4) % 4;
        lengths[slot] = n + padding;
        for (size_t i = 0; i < n; ++i)
            texts[slot][i] = (uint8_t)alphabet[slot % 2][(i * 29 + (i >> 3) + slot * 11) & 63];
        memset(texts[slot] + n, '=', padding);
    }
    long long total = 0;
    for (int round = 0; round < 4096; ++round) {
        size_t slot = round & 7;
        size_t n = decode(texts[slot], lengths[slot], tables[slot % 2], (int)(slot % 2), out);
        if (!n) return 1;
        total += (long long)n + out[0] + out[(round * 17) % n] + out[n - 1];
    }
    printf("%lld\n", total);
    return 0;
}
