// Build with clang -O3 big-integer-division.c -lcrypto -o big-integer-division
#include <openssl/bn.h>
#include <openssl/crypto.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    BN_CTX *context = BN_CTX_new();
    BIGNUM *divisor = NULL, *dividend = NULL, *step = NULL;
    BIGNUM *quotient = BN_new(), *remainder = BN_new();
    if (!context || !quotient || !remainder ||
        !BN_dec2bn(&divisor, "987654321123456789987654321123456789") ||
        !BN_dec2bn(&dividend, "918273645098172635498273645908172635409182736450918273645091827364509182736450") ||
        !BN_dec2bn(&step, "712389076543216789054321678909876543212345678900987654321"))
        return 1;

    size_t checksum = 0;
    for (int i = 0; i < 4000; i++) {
        if (!BN_div(quotient, remainder, dividend, divisor, context)) return 1;
        char *q = BN_bn2dec(quotient), *r = BN_bn2dec(remainder);
        if (!q || !r) return 1;
        checksum += strlen(q) + strlen(r);
        OPENSSL_free(q);
        OPENSSL_free(r);
        if (!BN_add(dividend, dividend, step)) return 1;
    }

    printf("%zu\n", checksum);
    BN_free(divisor);
    BN_free(dividend);
    BN_free(step);
    BN_free(quotient);
    BN_free(remainder);
    BN_CTX_free(context);
    return 0;
}
