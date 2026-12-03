#include "yyjson.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

struct record {
    bool active;
    int32_t id;
    const char *name;
    int32_t scores[4];
};

int main(int argc, char **argv) {
    if (argc != 3) return 1;
    int repeats = atoi(argv[2]);
    enum { TEXT, ARRAY, RECORD } kind;
    if (strcmp(argv[1], "text") == 0) kind = TEXT;
    else if (strcmp(argv[1], "array") == 0) kind = ARRAY;
    else if (strcmp(argv[1], "record") == 0) kind = RECORD;
    else return 1;

    const char block[] = "abc-é😀0123456789";
    char text[512 * (sizeof(block) - 1) + 3];
    size_t pos = 0;
    for (int i = 0; i < 512; i++) {
        if (i == 256) {
            memcpy(text + pos, "\"\\\0", 3);
            pos += 3;
        }
        memcpy(text + pos, block, sizeof(block) - 1);
        pos += sizeof(block) - 1;
    }
    int32_t values[256];
    for (int i = 0; i < 256; i++) values[i] = i * 31 - 4096;
    struct record item = {true, 42, "Ada \"é😀\"", {-7, 0, 25, 1000}};
    LARGE_INTEGER start, end, frequency;
    QueryPerformanceFrequency(&frequency);
    uint64_t bytes = 0;
    QueryPerformanceCounter(&start);
    for (int i = 0; i < (repeats ? repeats : 1); i++) {
        yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
        yyjson_mut_val *root;
        if (kind == TEXT) {
            root = yyjson_mut_strn(doc, text, sizeof(text));
        } else if (kind == ARRAY) {
            root = yyjson_mut_arr_with_sint32(doc, values, 256);
        } else {
            root = yyjson_mut_obj(doc);
            if (!yyjson_mut_obj_add_bool(doc, root, "Active", item.active) ||
                !yyjson_mut_obj_add_int(doc, root, "Id", item.id) ||
                !yyjson_mut_obj_add_str(doc, root, "Name", item.name) ||
                !yyjson_mut_obj_add_val(doc, root, "Scores",
                    yyjson_mut_arr_with_sint32(doc, item.scores, 4))) return 2;
        }
        if (!root) return 2;
        yyjson_mut_doc_set_root(doc, root);
        size_t length;
        char *encoded = yyjson_mut_write(doc, 0, &length);
        if (!encoded) return 2;
        bytes += length;
        if (!repeats) puts(encoded);
        free(encoded);
        yyjson_mut_doc_free(doc);
    }
    QueryPerformanceCounter(&end);
    if (repeats) {
        printf("%lld\n%llu\n", (end.QuadPart - start.QuadPart) * 10000000 / frequency.QuadPart,
               (unsigned long long)bytes);
    }
    return 0;
}
