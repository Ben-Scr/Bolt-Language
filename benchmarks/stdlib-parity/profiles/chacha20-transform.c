#include <openssl/evp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

int main(void) {
    enum { length = 262144 };
    unsigned char key[32], iv[16], *input = malloc(length);
    if (!input) return 1;
    for (int i = 0; i < 32; ++i) key[i] = (unsigned char)i;
    for (int i = 0; i < 12; ++i) iv[4 + i] = (unsigned char)i;
    for (int i = 0; i < length; ++i) input[i] = (unsigned char)(i % 251);

    int checksum = 0;
    for (uint32_t round = 0; round < 384; ++round) {
        // The four final ChaCha state words match the Bolt counter and nonce.
        // No transform here wraps the low 32 bits of the block counter.
        for (int j = 0; j < 4; ++j) iv[j] = (unsigned char)(round >> (8 * j));
        unsigned char *output = malloc(length + EVP_MAX_BLOCK_LENGTH);
        EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
        int written = 0, tail = 0;
        int ok = output && ctx && EVP_EncryptInit_ex(ctx, EVP_chacha20(), NULL, key, iv) &&
                 EVP_EncryptUpdate(ctx, output, &written, input, length) &&
                 EVP_EncryptFinal_ex(ctx, output + written, &tail) && written + tail == length;
        if (ok) checksum += output[round * 31];
        EVP_CIPHER_CTX_free(ctx);
        free(output);
        if (!ok) { free(input); return 1; }
    }
    free(input);
    printf("%d\n", checksum);
    return 0;
}
