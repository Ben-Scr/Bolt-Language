// Win32 baseline for ThreadStart.bolt. Each worker increments the shared counter once.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

static DWORD WINAPI increment(void *argument) {
    InterlockedIncrement((volatile LONG *)argument);
    return 0;
}

static double measure(int iterations, LONGLONG frequency) {
    volatile LONG count = 0;
    LARGE_INTEGER start, end;
    QueryPerformanceCounter(&start);
    for (int i = 0; i < iterations; ++i) {
        HANDLE worker = CreateThread(NULL, 0, increment, (void *)&count, 0, NULL);
        if (!worker || WaitForSingleObject(worker, INFINITE) != WAIT_OBJECT_0 ||
            !CloseHandle(worker)) exit(EXIT_FAILURE);
    }
    QueryPerformanceCounter(&end);
    if (count != iterations) exit(EXIT_FAILURE);
    return (double)(end.QuadPart - start.QuadPart) * 1e6 / frequency / iterations;
}

int main(void) {
    LARGE_INTEGER frequency;
    if (!QueryPerformanceFrequency(&frequency)) return EXIT_FAILURE;
    measure(20, frequency.QuadPart);
    for (int round = 0; round < 9; ++round)
        printf("%.4f\n", measure(200, frequency.QuadPart));
    return EXIT_SUCCESS;
}
