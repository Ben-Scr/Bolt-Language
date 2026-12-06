#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

struct node { int value, previous, next; };

static int contains(const struct node *nodes, int length, int first, int value) {
    if (first < 0) return 0;
    if (nodes[first].value == value) return 1;
    int i = 0;
    for (; i <= length - 16; i += 16) {
        unsigned matches = 0;
        for (int lane = 0; lane < 16; lane++) matches |= nodes[i + lane].value == value;
        if (matches) return 1;
    }
    for (; i < length; i++)
        if (nodes[i].value == value) return 1;
    return 0;
}

int main(void) {
    const int length = 8192;
    struct node *nodes = malloc((size_t)length * sizeof(*nodes));
    if (!nodes) return 1;
    int first = -1, last = -1;
    for (int i = 0; i < length; i++) {
        int value = (i * 3697) & 8191;
        if ((i & 1) == 0) {
            nodes[i] = (struct node){value, -1, first};
            if (first >= 0) nodes[first].previous = i;
            else last = i;
            first = i;
        } else {
            nodes[i] = (struct node){value, last, -1};
            nodes[last].next = i;
            last = i;
        }
    }
    uint64_t checksum = 0;
    for (int i = 0; i < 32768; i++) {
        int query = (i * 571) & 16383;
        if (contains(nodes, length, first, query)) checksum += (uint64_t)(i + 1);
    }
    printf("%" PRIu64 "\n", checksum);
    free(nodes);
    return 0;
}
