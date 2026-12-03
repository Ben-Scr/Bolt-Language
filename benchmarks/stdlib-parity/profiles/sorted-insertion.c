#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { int key, value; } Entry;
typedef struct { Entry *entries; int count, capacity; } Map;

static int lower_bound(const Map *map, int key) {
    int lo = 0, hi = map->count;
    while (lo < hi) {
        int mid = lo + (hi - lo) / 2;
        if (map->entries[mid].key < key) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

static int add(Map *map, int key, int value) {
    int pos = map->count;
    if (pos && map->entries[pos - 1].key >= key) {
        pos = lower_bound(map, key);
        if (map->entries[pos].key == key) return 0;
    }
    if (map->count == map->capacity) {
        int capacity = map->capacity ? 2 * map->capacity : 4;
        Entry *entries = realloc(map->entries, (size_t)capacity * sizeof *entries);
        if (!entries) return 0;
        map->entries = entries;
        map->capacity = capacity;
    }
    if (pos < map->count) {
        memmove(map->entries + pos + 1, map->entries + pos,
                (size_t)(map->count - pos) * sizeof *map->entries);
    }
    map->entries[pos] = (Entry){key, value};
    map->count++;
    return 1;
}

int main(int argc, char **argv) {
    int stride = 1;
    if (argc > 1) {
        char *end;
        long parsed = strtol(argv[1], &end, 10);
        if (end == argv[1] || *end || parsed < INT_MIN / 8191 || parsed > INT_MAX / 8191)
            return 1;
        stride = (int)parsed;
    }
    Map map = {0};
    int64_t total = 0;
    for (int round = 0; round < 384; round++) {
        for (int i = 0; i < 8192; i++) {
            if (!add(&map, (i * stride) & 8191, i + round)) {
                free(map.entries);
                return 1;
            }
        }
        int index = lower_bound(&map, round);
        if (index >= map.count || map.entries[index].key != round) {
            free(map.entries);
            return 1;
        }
        total += map.entries[index].value + map.entries[8191].value + map.count;
        map.count = 0;
    }
    free(map.entries);
    printf("%lld\n", (long long)total);
    return 0;
}
