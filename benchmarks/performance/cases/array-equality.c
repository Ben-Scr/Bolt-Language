#include <stdint.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    int32_t a[4096] = {0}, b[4096] = {0};
    int total = 0;
    for (int i = 0; i < 20000; i++) {
        int k = (i * 13) & 4095;
        b[k] = i & 1;
        if (memcmp(a, b, sizeof a) == 0) total++;
        b[k] = 0;
    }
    printf("%d\n", total);
    return 0;
}
