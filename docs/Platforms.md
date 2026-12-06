# Platforms and distribution

Choose the host that will run the compiler and the target that will run the resulting program. A desktop SDK supplies a compiler for its host. A cross-build also needs the selected target's object format, ABI, runtime and system libraries. `bolt backends` describes the local installation.

| Destination | Build route | Deliverable |
|---|---|---|
| Windows desktop | Native AOT or C++ compatibility toolchain with a matching Windows SDK/linker | Windows executable or project library, plus runtime dependencies |
| Linux desktop | Native AOT or C++ compatibility toolchain with the intended architecture and libc | ELF program or library |
| macOS desktop | Mach-O build with the target architecture, SDK and deployment target | macOS executable or library |
| FreeBSD desktop | FreeBSD toolchain and matching SDK/runtime | FreeBSD executable or library |
| Android | Desktop Bolt emitter and Android NDK toolchain | Static script archive for one Android ABI |
| iOS and simulator | Desktop emitter and Apple toolchain or supported cross toolchain | Script XCFramework archive |
| Browser | Bolt LLVM object and Emscripten C linker, C++ compatibility export, or browser interpreter SDK | ES module with WebAssembly companion, or an interpreter instance |

## Memory and threads in Android, iOS and Web exports

Bolt source implements arena allocation and growth, registers typed destructors, checks explicit deletes against live owners and manages worker contexts and joins. The direct LLVM exporter compiles this code into the target object. The C++20 compatibility exporter uses an SDK memory resource for arena backing blocks, concrete C++ copy and destructor operations, thread-local storage and a callback that enters Bolt from pthreads. The browser export uses Emscripten's pthread implementation and Web Workers. The console reads and writes buffered libc streams. Clearing the browser console calls JavaScript.

Rebuild script modules, separately compiled project libraries, and their SDK dependencies together when upgrading to this version. Project libraries emitted as C++ now use the inline namespace `abi_v6`. The C++ project entry binds the world counter, ownership tables, shared-value finalizer and worker context across its library dependencies before initializing Bolt statics. A foreign host loading project libraries individually can use `<bolt/CppProject.h>` and `BOLT_DECLARE_CPP_PROJECT(Name)`. Call the first binder with `NULL`, pass its returned domain to every other binder, and check every result before invoking Bolt. Serialize these initial calls. An incompatible graph returns `NULL` and can be retried with the established domain. Keep these libraries loaded through finalization. Exported names preserve ASCII letters and digits and encode each other UTF-8 byte as `_xhh_`. Statically linked C++ script modules share ownership checks and the worker context. Mobile modules share a counter that gives each ECS registry a distinct world ID. Each mobile module retains its own script statics across calls to its entry point. [Ownership and arena semantics](Types-and-Ownership.md)

## Desktop builds

For an executable project, start with `bolt compile . --release` and read the artifact path in its output. Use `--require-native` when direct code generation is a requirement. A linked program may depend on `BoltRuntime` and other shared libraries. Package the dependencies for that specific build. Test the distributed folder on the intended target, with the developer SDK removed from the executable search path. Keep compiler, runtime and headers from a matching build. For native dependencies see the `[native]` manifest settings. [Projects](Projects.md)

For a Linux cross target, use a GNU/Linux-hosted Bolt compiler built against glibc and an LLVM library with support for the target. From that environment, this command writes an ARM64 object from a standalone source file.

```sh
bolt compile examples/iOSAot/Scene.bolt --release --backend llvm --target aarch64-linux-gnu --object-only -o Scene.o
```

For a linked cross executable, supply the required target runtime with `--runtime-dir`, the system library tree with `--sysroot` and a suitable `--linker`. Supported Linux target spellings include `x86_64-linux-gnu`, `aarch64-linux-gnu` and `riscv64-linux-gnu`. A GNU/Linux target and a musl-based desktop package use different runtime conventions. Run the result on the matching target or an appropriate emulator. For macOS keep the application and its runtime compatible with the selected deployment target. [Linux cross-build examples](../tests/linux_cross.py) · [macOS SDK builder](../tools/build-macos-sdk.py)

## Browser export

For a direct browser build, install a desktop Bolt compiler with LLVM WebAssembly target support, matching Bolt SDK headers and an Emscripten toolchain supporting `-sMEMORY64=2`. Bolt emits a wasm64 object and compiles its reachable runtime operations from Bolt source. Emscripten's C driver links the object, a small C adapter for SDK types and functions, and the C system libraries with `-nostdlib++`. Emscripten lowers the resulting module to wasm32 while preserving Bolt's 64-bit pointer layout. Browsers and Node can load the resulting module without a native memory64 feature flag.

```sh
python tools/bolt-web-build.py examples/Projects12/Hello --sdk /path/to/Bolt-Web --backend llvm -o out/hello.mjs
```

The default `--backend llvm` requires the direct path and surfaces compilation or linking failures. Opting into `--backend auto` tries LLVM first, reports any failure and retries through the C++ emitter with `em++`. Select `--backend cpp` to request that compatibility path explicitly. Use `--emcc` or `EMCC` for the C driver and `--emxx` or `EMXX` for the C++ driver.

Bolt streams and file operations use Emscripten's virtual filesystem inside each module. The default in-memory filesystem lasts for that module instance. Browser console output and secure randomness use the host APIs.

Deploy `hello.mjs` and `hello.wasm` together. Serve them over HTTP from the same directory. The ES module exports an initializer. After initialization, `callMain` accepts an array of script arguments. With `--debug` the exporter also produces a source map. [Web build tool](../tools/bolt-web-build.py)

Each initialized module keeps its own statics across repeated calls to `callMain`. Call `app.shutdown()` when the embedding application has finished using the module. It runs Bolt destructors, reclaims owned allocations and terminates the module’s worker pool. Repeated shutdown calls are safe. Under Node the same cleanup also runs at process exit.

Threaded exports create their worker pool during module initialization. Serve them with `Cross-Origin-Opener-Policy: same-origin` and `Cross-Origin-Embedder-Policy: require-corp` so the browser enables shared memory. The exporter preloads eight workers by default. Set `--workers N` for workloads that need more simultaneous blocking threads. A full pool reports a thread-start failure. For responsive UI during blocking Bolt calls, invoke `callMain` from an application Web Worker. SDKs that expose the interpreter to threaded Web programs can provide a `lib/libBoltInterpreter-mt.a` built with `-pthread`.

```javascript
import initialize from "./hello.mjs";

const app = await initialize();
app.callMain([]);
```

For an interactive source editor, the **browser interpreter** exposes a different API. Load its module, use `evaluate` for a one-shot check/run or `prepare(source, stepLimit)` for repeated execution. Check `ok` before reading `program`. Call `program.run(inputText, args)`, read `stdout` and `exitCode`, then call `program.delete()`. Prepared programs retain static state. `new bolt.Compiler()` can reuse syntax across edits and must also be deleted. [Browser interpreter usage](../tests/browser_runtime.mjs)

## Android and iOS

For Android, extract a Bolt Android SDK and install the NDK. Each invocation produces one architecture's archive. The default LLVM backend accepts `arm64-v8a`, `x86_64`, `armeabi-v7a` and `x86`. The two 32-bit targets use four-byte pointers and target struct alignment, including arguments, arrays, ownership handles and arenas.

```sh
python tools/bolt-android-aot.py examples/iOSAot/Scene.bolt --abi arm64-v8a --sdk /path/to/Bolt-Android --ndk /path/to/android-ndk -o out/libscene.a
```

Link the direct archive into the native application. It contains the script, its reachable Bolt runtime code and a C object built against the target SDK. For iOS the exporter builds device and simulator slices and packages them as an XCFramework. Use an Apple development environment with the required SDKs, or configure the cross toolchain accepted by the helper.

```sh
python tools/build-ios-aot.py examples/iOSAot/Scene.bolt --output Scene-iOS.zip
```

Add the direct script XCFramework to the application. Both exporters also accept `--backend cpp` for programs requiring the compatibility backend. Those exports use the matching SDK runtime and C++ standard library. Call the symbol declared in `bolt/MobileAot.h`. Pass `0, NULL` for no script arguments. If your application links multiple scripts, assign each one a distinct C entry point with `--symbol`. The sample scene returns `17` without arguments and `19` with two. [Sample C host](../examples/iOSAot/host.c) · [Android helper](../tools/bolt-android-aot.py) · [iOS helper](../tools/build-ios-aot.py)

## Check platform-specific source before exporting

```sh
bolt check examples/iOSAot/Scene.bolt --target ios-arm64
bolt check examples/iOSAot/Scene.bolt --target web
```

The same `--target` on `bolt emit` selects the target conditionals during C++ emission. Hosted target spellings are `web`, `android-arm64`, `android-x64`, `android-armv7`, `android-x86`, `ios-arm64`, `ios-sim-arm64` and `ios-sim-x64`. A frontend check verifies active source and types. To verify linking, OS services or deployment, run the packaged artifact on the target.

[Command-line options](Command-Line.md) · [Host interfaces](Embedding.md) · [Documentation index](README.md)
