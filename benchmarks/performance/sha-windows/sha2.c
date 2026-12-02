#include <windows.h>
#include <bcrypt.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (argc != 2 || (strcmp(argv[1], "256") && strcmp(argv[1], "512"))) return 2;
    int sha512 = !strcmp(argv[1], "512");
    BCRYPT_ALG_HANDLE alg;
    if (BCryptOpenAlgorithmProvider(&alg, sha512 ? BCRYPT_SHA512_ALGORITHM : BCRYPT_SHA256_ALGORITHM,
                                    NULL, 0) < 0) return 3;

    uint8_t data[32768] = {0}, digest[64];
    int checksum = 0;
    for (int round = 0; round < 24; round++) {
        data[round] = (uint8_t)(round + 1);
        if (BCryptHash(alg, NULL, 0, data, sizeof(data), digest, sha512 ? 64 : 32) < 0) return 4;
        checksum += digest[round];
    }
    if (BCryptCloseAlgorithmProvider(alg, 0) < 0) return 5;
    printf("%d\n", checksum);
    return checksum == (sha512 ? 3659 : 3358) ? 0 : 1;
}
