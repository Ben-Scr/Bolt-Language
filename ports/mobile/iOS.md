# Bolt iOS SDK

Add `BoltInterpreter.xcframework` to your Xcode target and link the C++ standard library. The framework contains an arm64 device slice and a universal arm64/x86_64 simulator slice. Swift clients can `import BoltInterpreter`. The C interface in `include/bolt/InterpreterHost.h` provides compile, run and release functions for UTF-8 Bolt source.

To compile a script ahead of time, run the following command on a Mac with Xcode and the desktop Bolt compiler on the path, from the extracted SDK directory.

```sh
python3 tools/build-ios-aot.py examples/iOSAot/Scene.bolt --output Scene-iOS.zip
```

Add the resulting script framework to the application. The default LLVM export contains its reachable Bolt runtime and C platform adapter. To build a script using C++ interop, pass `--backend cpp` and link the matching interpreter framework and C++ standard library. See `examples/iOSAot/host.c` for the C entry point and argument handling.
