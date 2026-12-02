# Run the C++ counter from Bolt

Extract the sample and a Bolt SDK for the same platform. From the sample directory, run the following command using the SDK's `bolt` executable.

```sh
bolt run . --release --require-native --no-runtime
```

The program prints `42` and exits with status zero after checking that the C++ destructor ran. The `native` directory contains the precompiled wrapper. On Windows, Bolt links its import library and loads the DLL when the program starts. The project manifest supplies both locations.

To distribute the application, compile it with the same flags and copy the executable and the wrapper DLL into one directory. The supplied Windows wrapper includes its C++ runtime.
