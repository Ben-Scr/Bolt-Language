// Static AOT executables enter through the CRT to initialize runtime globals.
#include "WindowsArguments.hpp"

extern "C" int bolt_program_entry(int argc, const char* const* argv);
// The wide CRT has already populated __argc and __wargv. Defer argument
// handling until the generated entry actually requests a string[].
int wmain() { return bolt_program_entry(bolt_wide_crt_argc, nullptr); }
// Older SDK linker drivers request mainCRTStartup from this archive.
int main() { return bolt_program_entry(-1, nullptr); }
