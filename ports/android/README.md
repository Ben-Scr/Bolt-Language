# Bolt Android SDK

The SDK contains a static interpreter archive for each packaged ABI. Build the consuming application with the Android NDK, API level 29 or later and the C++ runtime. In your CMake project, set `BoltAndroid_DIR` to the extracted SDK's `cmake` directory and link the interpreter.

```cmake
find_package(BoltAndroid CONFIG REQUIRED)
target_link_libraries(myapp PRIVATE Bolt::Interpreter)
```

Use the C interface in `include/bolt/InterpreterHost.h`. The complete host example is in `examples/interpreter_host.c`. The corresponding executable for each ABI is in `test/<abi>/bolt-smoke`.

To compile a script ahead of time, run `python bolt-android-aot.py examples/mobile_aot.bolt --abi arm64-v8a --ndk /path/to/ndk --output libscene.a` on your development machine with the desktop Bolt compiler on the path. Link the archive into the Android application and call the entry point declared in `include/bolt/MobileAot.h`.
