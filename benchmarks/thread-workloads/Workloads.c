#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static uint32_t *data;
static LARGE_INTEGER frequency;

typedef struct {
    int kind, first, end;
    volatile LONG64 *total;
    volatile LONG *counter;
} Job;

static uint32_t mix(uint32_t x) {
    x ^= x << 13;
    x ^= x >> 17;
    return x ^ (x << 5);
}

static DWORD WINAPI work(void *argument) {
    Job *job = argument;
    int64_t sum = 0;
    if (job->kind == 0) {
        for (int i = job->first; i < job->end; i++) {
            uint32_t x = (uint32_t)(i + 1);
            for (int j = 0; j < 4096; j++) x = mix(x);
            sum += x;
        }
    } else if (job->kind == 1) {
        const uint32_t *segment = data + job->first;
        for (int i = 0; i < job->end - job->first; i++) sum += segment[i];
    } else {
        for (int i = job->first; i < job->end; i++) InterlockedIncrement(job->counter);
    }
    InterlockedExchangeAdd64(job->total, sum);
    return 0;
}

static void measure(int kind, int workers, int report) {
    int size = kind == 0 ? 8192 : kind == 1 ? 33554432 : 1000000;
    int chunk = size / workers;
    volatile LONG64 total = 0;
    volatile LONG counter = 0;
    HANDLE threads[8];
    Job jobs[8];
    LARGE_INTEGER start, end;
    QueryPerformanceCounter(&start);
    for (int i = 0; i < workers; i++) {
        jobs[i] = (Job){kind, i * chunk, (i + 1) * chunk, &total, &counter};
        threads[i] = CreateThread(NULL, 0, work, &jobs[i], 0, NULL);
        if (!threads[i]) exit(EXIT_FAILURE);
    }
    for (int i = 0; i < workers; i++) {
        if (WaitForSingleObject(threads[i], INFINITE) != WAIT_OBJECT_0 ||
            !CloseHandle(threads[i])) exit(EXIT_FAILURE);
    }
    QueryPerformanceCounter(&end);
    int64_t ticks = (end.QuadPart - start.QuadPart) * 10000000 / frequency.QuadPart;
    if (report) printf("%d %d %lld %lld\n", kind, workers,
                       (long long)ticks, (long long)(kind == 2 ? counter : total));
}

int main(int argc, char **argv) {
    (void)argv;
    if (!QueryPerformanceFrequency(&frequency)) return EXIT_FAILURE;
    data = malloc(33554432 * sizeof(*data));
    if (!data) return EXIT_FAILURE;
    for (int i = 0; i < 33554432; i++) data[i] = mix((uint32_t)(i + 1));
    for (int pass = 0; pass < 2; pass++) {
        for (int j = 0; j < 6; j++) {
            int slot = argc == 1 ? j : 5 - j;
            measure(slot / 2, slot % 2 == 0 ? 1 : 8, pass == 1);
        }
    }
    free(data);
    return EXIT_SUCCESS;
}
