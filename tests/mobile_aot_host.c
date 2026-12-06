#include <bolt/MobileAot.h>
#include <stdio.h>
#ifdef BOLT_TEST_IOS
#include <unistd.h>
#endif

#ifdef BOLT_TEST_ANDROID_LIBC
extern int bolt_test_libc(int, const char *const *);
#endif
#if defined(BOLT_TEST_ANDROID_LIBC) || defined(BOLT_TEST_IOS)
extern int bolt_test_threads(int, const char *const *);
extern int bolt_test_files(int, const char *const *);
extern int bolt_test_streams(int, const char *const *);
#endif

typedef int (*bolt_entry)(int, const char *const *);

static int check(const char *name, bolt_entry entry, int argc, const char *const *argv, int expected) {
    /* Name the active check even if a worker crashes or times out. */
    fprintf(stderr, "RUN %s\n", name);
    int result = entry(argc, argv);
    if (result == expected) return 1;
    fprintf(stderr, "FAIL %s: Bolt returned %d, expected %d\n", name, result, expected);
    return 0;
}

#ifdef BOLT_TEST_IOS
int main(int argc, char **argv) {
    if (argc != 2) {
        fputs("Expected a simulator working directory\n", stderr);
        return 1;
    }
    if (chdir(argv[1]) != 0) {
        perror(argv[1]);
        return 1;
    }
#else
int main(void) {
#endif
    const char *args[] = {"Funke 🌍"};
    const char *invalid[] = {NULL};
    if (!check("managed/null argv", BOLT_MOBILE_ENTRY, 1, NULL, 1) ||
        !check("managed/negative argc", BOLT_MOBILE_ENTRY, -1, NULL, 1) ||
        !check("managed/null argument", BOLT_MOBILE_ENTRY, 1, invalid, 1)) return 2;
    if (!check("managed/no arguments", BOLT_MOBILE_ENTRY, 0, NULL, 5)) return 3;
    if (!check("managed/UTF-8", BOLT_MOBILE_ENTRY, 1, args, 42) ||
        !check("managed/repeated entry", BOLT_MOBILE_ENTRY, 1, args, 43)) return 4;
#ifdef BOLT_TEST_ANDROID_LIBC
    if (!check("android_libc_aot", bolt_test_libc, 0, NULL, 0)) return 5;
#endif
#if defined(BOLT_TEST_ANDROID_LIBC) || defined(BOLT_TEST_IOS)
    if (!check("runtime-free-threading", bolt_test_threads, 0, NULL, 0)) return 6;
    if (!check("runtime-free-filesystem", bolt_test_files, 0, NULL, 0)) return 7;
    if (!check("runtime-free-streams", bolt_test_streams, 0, NULL, 0)) return 8;
    puts("PASS native mobile AOT: pthreads, filesystem and streams");
#endif
    puts("PASS native mobile AOT: UTF-8 arguments, arena reuse, ownership guards and repeated calls");
    return 0;
}
