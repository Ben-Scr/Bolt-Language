#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Lexically normalize an absolute slash-separated path. UTF-8 component bytes
   pass through unchanged. Return an owned string, as the public Bolt operation does. */
static char *normalize_absolute(const char *path) {
    size_t length = strlen(path);
    char *out = malloc(length + 1);
    if (!out) return NULL;
    out[0] = '/';
    size_t used = 1;
    int directory = 1;
    for (size_t at = 1; at < length;) {
        if (path[at] == '/') { directory = 1; ++at; continue; }
        size_t first = at;
        while (at < length && path[at] != '/') ++at;
        size_t n = at - first;
        directory = path[first] == '.' && (n == 1 || (n == 2 && path[first + 1] == '.'));
        if (directory) {
            if (n == 2 && used > 1) {
                while (used > 1 && out[used - 1] != '/') --used;
                if (used > 1) --used;
            }
        } else {
            if (used > 1) out[used++] = '/';
            memcpy(out + used, path + first, n);
            used += n;
        }
    }
    if (directory && used > 1) out[used++] = '/';
    out[used] = 0;
    return out;
}

int main(void) {
    char inputs[2][1024] = {"/", "/"}, outputs[2][512] = {"/", "/"};
    for (int k = 0; k < 2; ++k) {
        for (int i = 0; i < 48; ++i) {
            strcat(inputs[k], "level/scratch/../");
            strcat(outputs[k], "level/");
        }
        strcat(inputs[k], k ? "data/../mesh.obj" : "./scene.bin");
        strcat(outputs[k], k ? "mesh.obj" : "scene.bin");
    }
    uint64_t sum = 0;
    for (int i = 0; i < 16384; ++i) {
        int k = (i ^ (i >> 3)) & 1;
        char *path = normalize_absolute(inputs[k]);
        if (!path || strcmp(path, outputs[k]) != 0) { free(path); return 1; }
        sum += strlen(path) - 1;
        free(path);
    }
    printf("%" PRIu64 "\n", sum);
    return 0;
}
