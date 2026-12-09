# Toolchain development and troubleshooting

## Publish SDK downloads

The README uses GitHub's `releases/latest/download/` links. Keep the asset names stable when updating the latest release. Desktop archives identify the host OS and CPU. Android and iOS archives are libraries for embedding Bolt in an application.

1. Build the SDKs for the release revision. Collect the ZIPs in a separate directory and generate a SHA-256 list named `SHA256SUMS` with one entry per ZIP. Each SDK also carries a manifest for its contents.
2. Create a draft GitHub Release at the intended tag. Upload the ZIPs and checksum file, then check every filename against the README download table. If the platform set changes, update the table as part of the rollout.
3. Publish the release and mark it as latest. The **Verify SDK downloads** workflow downloads the tagged Windows x64, Linux x64 and macOS arm64 archives, verifies their contents and builds a first project on each host. You can also run the workflow manually for a published tag.

## Install from a source checkout

Use the root installer to build and install Bolt for your user account. The source build requires CMake 3.21 or newer, Python 3 and a C++20 toolchain. Native compilation also needs a linker and the runtime for the selected target.

| Host | From the root of the checkout | Default install directory |
|---|---|---|
| Windows x64 | Run `.\install.bat -CheckDependencies` to check the MSVC toolchain and Windows SDK, then `.\install.bat` to build and install. | `%LOCALAPPDATA%\Programs\Bolt` |
| Linux or macOS | Run `sh ./install.sh`. Use `--prefix DIRECTORY` to choose another location. | `~/.local/share/bolt` |

Open a new terminal and run `bolt version --json` to check the installed executable. To remove the installation, run `uninstall.bat` on Windows or `sh ./uninstall.sh` on Linux or macOS from the install directory.

To try the checked-in Windows x64 compiler immediately, follow the [README quick start](../README.md#run-your-first-program). For an extracted SDK, use the [archive setup instructions](../packaging/desktop-sdk/SETUP.md).

## Repository layout

| Directory | What belongs here |
|---|---|
| [src](../src), [include/bolt](../include/bolt), [stdlib](../stdlib) | Compiler implementation, public C and C++ interfaces, and Bolt standard library sources |
| [editors](../editors), [examples](../examples) | IDE integrations and runnable example projects |
| [bin](../bin) | Windows x64 toolchain that runs directly from a checkout |
| [tools](../tools) | SDK builders, code generators, validators and command-line utilities such as the file watcher |
| [packaging/desktop-sdk](../packaging/desktop-sdk), [packaging/distribution](../packaging/distribution) | Files copied into a desktop SDK and the installer for a bundle containing several SDKs |
| [tests](../tests), [benchmarks](../benchmarks) | Correctness checks and performance workloads |

## Build the compiler

Use CMake, a C++20 compiler and a native build tool for your host. Install Python for standard-library embedding and Python-based tests. A compatible shared LLVM library and target linker enable LLVM AOT/JIT workflows. From a complete Bolt source checkout, configure an out-of-source build.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

On a single-configuration generator, `CMAKE_BUILD_TYPE` selects the configuration. With Visual Studio or another multi-configuration generator, `--config Release` selects it at build time. The generated compiler normally lives under `build/bin` or `build/bin/Release`. Run that **specific executable** when checking a compiler change. An installed `bolt` on the path may still use a different parser or embedded standard library.

For a compiler-only build, configure with `-DBOLT_BUILD_TESTS=OFF -DBOLT_BUILD_EMBEDDING=OFF` and build the `Bolt` target. Keep the runtime artifacts it builds with the resulting compiler. Add `-DBOLT_SANITIZE=ON` to a suitable Clang/GCC build to enable address and undefined-behavior sanitizers. [CMake targets and options](../CMakeLists.txt)

## Package and test the Windows x64 SDK

From an x64 Visual Studio developer PowerShell with CMake, Ninja and Python on the path, build the Release CLI, runtime libraries and compiler host. The packaging tool takes Bolt binaries from that build, the matching app-local CRT from Visual Studio, and LLVM, LLD and Windows import libraries from the repository.

```powershell
cmake -S . -B build/sdk-x64 -G Ninja -DCMAKE_BUILD_TYPE=Release -DBOLT_BUILD_TESTS=OFF -DBOLT_BUILD_EMBEDDING=OFF
cmake --build build/sdk-x64 --target Bolt BoltCompiler --parallel
$crt = (Get-Item "$env:VCToolsRedistDir/x64/Microsoft.VC*.CRT").FullName
python tools/build-windows-sdk.py --msvc-bin build/sdk-x64/bin --msvc-redist "$crt" --output build/Bolt-Windows-x64.zip
python tests/windows_sdk_archive.py build/Bolt-Windows-x64.zip
```

The final command extracts the archive into a temporary directory, verifies its SHA-256 manifest, then creates, checks and runs a project using the extracted compiler. The Linux-hosted LLVM-MinGW route uses the same archive writer. See `python tools/build-windows-sdk.py --help` for its toolchain inputs.

## Package Linux, FreeBSD, macOS and mobile SDKs

On Linux with a GNU C++20 toolchain, build and test a native desktop archive from the source root. The Release smoke test uses a host LLVM 19+ shared library and a target linker.

```sh
python3 tools/build-linux-sdk.py build/sdk-linux -j 4
python3 tools/package-linux-sdk.py build/sdk-linux build/Bolt-Linux.zip
python3 tests/desktop_sdk_archive.py build/Bolt-Linux.zip
```

For FreeBSD/amd64, build the Release CMake targets `Bolt` and `BoltCompiler`. Stage the pinned LLVM libraries with `tools/fetch-freebsd-llvm.py` and pass their directory to `tools/package-linux-sdk.py --system FreeBSD --llvm-dir DIR BUILD OUTPUT`. For macOS, `tools/build-macos-sdk.py` builds and packages the selected architecture. Use `--llvm-dir` to include the toolchain staged by `tools/fetch-macos-llvm.py`. Run the desktop archive smoke test on the matching OS and architecture.

The Android and iOS builders share the interpreter source list in `ports/mobile/sources.txt`. A Windows host with the Android NDK can use Ninja from the path by setting `CMAKE_GENERATOR=Ninja`. Build the Android archive with `python3 tools/build-android-sdk.py --ndk PATH --build-dir BUILD --output Bolt-Android.zip`. Run the extracted `test/<abi>/bolt-smoke` on a matching Android device or emulator. On macOS, build the iOS device and simulator slices with `python3 tools/build-ios-xcframework.py --build BUILD --output Bolt-iOS.zip`. The same tool accepts `--zig PATH` for a Zig 0.14.1 cross-build.

## Find the implementation

| Area | Starting points |
|---|---|
| Tokens, parsing and conditional source | [Lexer](../src/Lexer.cpp), [parser](../src/Parser.cpp), [preprocessor](../src/Preprocessor.cpp) |
| Types, name resolution and diagnostics | [Semantic analysis](../src/Semantic.cpp), [type helpers](../include/bolt/Types.hpp), [diagnostic contracts](../include/bolt/Diagnostics.hpp) |
| Projects, command dispatch and artifacts | [Project loader](../src/Project.cpp), [CLI](../src/Main.cpp), [project helpers](../src/cli) |
| Execution | [Interpreter](../src/Interpreter.cpp), [typed intermediate representation](../src/native/IR.cpp), [native lowering](../src/native/Lower.cpp), [LLVM backend](../src/native/LLVM.cpp), [C++ emitter](../src/Emitter.cpp) |
| Library and runtime | [Bolt library source](../stdlib), [embedding step](../tools/embed-stdlib.py), [native ABI](../include/bolt/native/ABI.hpp) |
| Hosts and editors | [Compiler host](../src/CompilerHost.cpp), [interpreter host](../src/InterpreterHost.cpp), [language server](../src/tooling/LanguageServer.cpp) |

CMake regenerates the embedded library from its source inputs. Rebuild the compiler after a library edit. Editing a readable SDK copy of a `.bolt` library file does not update the code embedded in an already-built compiler.

## Select a test

Run `bolt test tests/behavior` from the checkout to exercise Bolt's own language and standard-library assertions. Add `--release` for optimized code. The [test project](../tests/behavior) groups suites under `tests/language` and `tests/stdlib`. CTest runs the native suite as `Bolt.Behavior` and the migrated interpreter cases as `Bolt.BehaviorInterpreter`.

For a quick check before pushing, run `ctest --test-dir build -C Release -LE slow -j 4 --output-on-failure`. This is what [CI](../.github/workflows/ci.yml) runs on every push to `master` and every pull request on Windows, Linux and macOS. Tests that take longer than about 30 seconds or need the network or a device carry the `slow` label in `CMakeLists.txt`. They run nightly or when you start the workflow manually with **Include the slow tests**. On Windows, run the tests from a Visual Studio developer prompt, because several tests invoke `cl.exe` directly.

Use `ctest --test-dir build -C Release -N` to see which tests were registered for your host and prerequisites. An individual test is useful when iterating, for example `ctest --test-dir build -C Release -R CompilerHost --output-on-failure`. For an existing Windows desktop SDK, the following commands exercise the actual binaries directly from the source directory.

```powershell
$env:Path = (Resolve-Path .\bin).Path + ';' + $env:Path
python tests/lsp_protocol.py --bolt bin/bolt.exe
python tests/integer_casts.py bin/bolt.exe
python tests/compiler_host.py bin/BoltCompiler.dll
```

The editor test starts a real language-server process. The numeric tests compare computed boundary results in native builds. The host test exercises module ownership, replacement, rollback and concurrent use. Backend parity tests in `tests` compare execution paths. Cross-platform tests have their own SDK, architecture or emulator prerequisites. [Test directory](../tests)

## Measure a change

Choose the measurement that corresponds to the user's wait. For a game editor that may be time from editing source to the first frame that uses it. For an exported program it may be the full process duration or just the loop processing the data. Record build flags, target and whether a process or compiler was already warm. Validate program output on every comparison.

- [Performance suite](../benchmarks/performance/README.md) covers runtime kernels, startup, memory operations and edit latency.
- [Script baseline](../benchmarks/script-baseline/README.md) and [holdout workloads](../benchmarks/script-holdout/README.md) compare realistic scripts and document input data and measurement boundaries.
- [Funke editor simulator](../examples/FunkeEditorBench/README.md) measures compilation and activation in a host. [Recorded results](../benchmarks/results) retain the underlying data.

## Troubleshooting

| Symptom | What to check |
|---|---|
| The terminal and editor accept different syntax | Compare the executable path from `bolt version --json` with **Bolt: Show Toolchain Info**. Select the intended compiler in the editor, then restart its language server. If working on source features, use the compiler you built. |
| `bolt init` refuses a destination | Choose a new directory. To work in an existing project, open its manifest and run `bolt check .` there. |
| A name in another file is unresolved | Run `bolt project info . --format json`, check `all_sources`, imports, visibility and exact path spelling. Point the compiler at the project directory. |
| A generic call or import checks but the native build fails | Run the same build with `--require-native` to get the backend constraint. Provide a compatible implementation or build via `--backend cpp` with a configured C++ toolchain. |
| A fast debug build requests LLVM | Check the profile's `debug_info` setting. Where Fast cannot produce the requested symbols, choose LLVM or request `--backend fast --no-debug-info` for a build that can omit them. |
| LLVM, linker or target startup objects cannot be found | Run `bolt backends`, inspect `--verbose` output and verify `--llvm`, `--linker`, `--runtime-dir` and `--sysroot` for the chosen target. |
| Runtime ABI mismatch or a missing DLL | Use the compiler, libraries, headers and runtime from one matching build and architecture. Rebuild the application. Check executable-adjacent libraries and the OS library search path. |
| The program runs old code | `--no-compile` selects a saved executable. Rebuild the intended profile, verify its output path and look at `BOLT_BUILD_ROOT` if set. |
| File I/O uses an unexpected directory or input is missing | Inspect `run.working_directory` and `run.arguments`. Pass arguments after `--`. Run the program in a terminal when it expects input. |
| A reload fails but the game still runs | Read the candidate's diagnostic. The host can keep the previous module active. Fix the source, compile again and activate only a successful candidate. |
| An iterator or pointer stops working after a mutation | Check whether collection growth, removal, arena reset/disposal or owner destruction ended the borrow. Acquire a fresh reference after the change. |

[Documentation index](README.md) · [Command-line reference](Command-Line.md) · [Build profiles](Projects.md)
