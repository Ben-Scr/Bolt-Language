// Benchmark-only replacement for the static AOT wmain. All three measured
// paths run in the same image. Leave the actual timeline module untouched.
extern "C" int bolt_program_entry(int, const char* const*);
extern "C" __declspec(dllimport) unsigned long __stdcall GetEnvironmentVariableW(
    const wchar_t*, wchar_t*, unsigned long);
extern "C" __declspec(dllimport) void* __stdcall LoadLibraryW(const wchar_t*);
extern "C" __declspec(dllimport) int __stdcall WideCharToMultiByte(
    unsigned int, unsigned long, const wchar_t*, int, char*, int, const char*, int*);

int wmain(int argc, wchar_t** argv) {
    wchar_t mode[2] = {};
    GetEnvironmentVariableW(L"BOLT_TIMELINE_ARGV_PROBE", mode, 2);
    if (mode[0] == L'?') return 83; // Verify that the linker selected this entry.
    if ((mode[0] != L'W' && mode[0] != L'S') || argc < 1 || argc > 3)
        return bolt_program_entry(-1, nullptr);

    // The S control activates shell32 even though both S and W use CRT argv.
    // Retain the module until exit, as the delay-load path does.
    if (mode[0] == L'S' && !LoadLibraryW(L"shell32.dll")) return 84;
    char text[2][1024];
    const char* utf8[3] = {};
    for (int i = 1; i < argc; ++i) {
        int size = WideCharToMultiByte(65001, 0x80, argv[i], -1, text[i-1],
                                       sizeof(text[i-1]), nullptr, nullptr);
        if (!size) return bolt_program_entry(-1, nullptr);
        utf8[i] = text[i-1];
    }
    return bolt_program_entry(argc, utf8);
}
