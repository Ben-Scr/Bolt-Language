#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(BENCH_BASE64_SSSE3) && (defined(__i386__) || defined(__x86_64__)) && (defined(__clang__) || defined(__GNUC__))
#include <tmmintrin.h>
#define HAS_SSSE3_CONTROL 1

/* Each high nibble has a class bit. The low nibble selects the mask of
   classes that can contain a valid digit at that position. */
__attribute__((target("ssse3")))
static size_t decode_blocks(const uint8_t *src, size_t digits, int url, uint8_t *out) {
    const __m128i high_class = _mm_setr_epi8(0,0,1,2,4,8,16,32,0,0,0,0,0,0,0,0);
    const __m128i allowed = url
        ? _mm_setr_epi8(42,62,62,62,62,62,62,62,62,62,60,21,20,21,20,29)
        : _mm_setr_epi8(42,62,62,62,62,62,62,62,62,62,60,21,20,20,20,21);
    const __m128i offsets = _mm_setr_epi8(0,0,19,4,-65,-65,-71,-71,0,0,0,0,0,0,0,0);
    const __m128i order = _mm_setr_epi8(2,1,0,6,5,4,10,9,8,14,13,12,-1,-1,-1,-1);
    const __m128i nibble = _mm_set1_epi8(15);
    size_t i = 0;
    for (; digits - i >= 16; i += 16) {
        const __m128i raw = _mm_loadu_si128((const __m128i *)(src + i));
        const __m128i hi = _mm_and_si128(_mm_srli_epi16(raw, 4), nibble);
        const __m128i lo = _mm_and_si128(raw, nibble);
        const __m128i valid = _mm_and_si128(_mm_shuffle_epi8(high_class, hi), _mm_shuffle_epi8(allowed, lo));
        if (_mm_movemask_epi8(_mm_cmpeq_epi8(valid, _mm_setzero_si128()))) break;
        __m128i values = _mm_add_epi8(raw, _mm_shuffle_epi8(offsets, hi));
        values = _mm_sub_epi8(values, _mm_and_si128(_mm_cmpeq_epi8(raw, _mm_set1_epi8('/')), _mm_set1_epi8(3)));
        values = _mm_sub_epi8(values, _mm_and_si128(_mm_cmpeq_epi8(raw, _mm_set1_epi8('-')), _mm_set1_epi8(2)));
        values = _mm_add_epi8(values, _mm_and_si128(_mm_cmpeq_epi8(raw, _mm_set1_epi8('_')), _mm_set1_epi8(33)));
        const __m128i pairs = _mm_maddubs_epi16(values, _mm_set1_epi16(0x0140));
        const __m128i words = _mm_madd_epi16(pairs, _mm_set1_epi32(0x00011000));
        const __m128i packed = _mm_shuffle_epi8(words, order);
        memcpy(out + (i / 4) * 3, &packed, 12);
    }
    return i;
}
#endif

/* Decode contiguous input into caller-owned storage. Each lookup
   table admits its own alphabet, including the standard aliases in URL mode. */
static size_t decode(const uint8_t *src, size_t n, const uint8_t table[256],
                     int url, uint8_t *out, uint8_t **owned) {
    if (!n || (n % 4 == 1) || (!url && n % 4)) return 0;
    size_t digits = n;
    while (digits && src[digits - 1] == '=') --digits;
    if ((n - digits) + ((4 - n % 4) % 4) > 2) return 0;
#ifdef BENCH_BASE64_OWNED
    /* Match the public API's new output per call, using the logical size
       computed from this input. The caller frees it on success or error. */
    size_t output_size = digits / 4 * 3 + (digits % 4 ? digits % 4 - 1 : 0);
    *owned = out = (uint8_t *)calloc(output_size, 1);
    if (!out) return 0;
#else
    (void)owned;
#endif
    size_t i = 0, j = 0;
#ifdef HAS_SSSE3_CONTROL
    if (__builtin_cpu_supports("ssse3")) {
        i = decode_blocks(src, digits, url, out);
        j = (i / 4) * 3;
    }
#endif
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
        uint8_t *result = out;
#ifdef BENCH_BASE64_OWNED
        result = NULL;
#endif
        size_t n = decode(texts[slot], lengths[slot], tables[slot % 2], (int)(slot % 2), out, &result);
#ifdef BENCH_BASE64_OWNED
        if (!n) { free(result); return 1; }
#else
        if (!n) return 1;
#endif
        total += (long long)n + result[0] + result[(round * 17) % n] + result[n - 1];
#ifdef BENCH_BASE64_OWNED
        free(result);
#endif
    }
    printf("%lld\n", total);
    return 0;
}
