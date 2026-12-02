# Wrap a precompiled C++ library for Bolt

The producer builds `counter_impl` as a static C++ library. A separate shared library, `bolt_counter`, links that archive and exposes a fixed C ABI. A library vendor can build the same wrapper against an existing archive and its matching C++ headers. Build the wrapper with a toolchain compatible with the vendor library.

The [C header](native/counter_c.h) declares an opaque handle. The [wrapper](native/counter_c.cpp) allocates and destroys the C++ object in the same library. It converts construction failures to a null handle and method exceptions to a failure status. The [Bolt caller](consumer/src/Program.bolt) owns one handle per successful creation and releases it in a `finally` block. The C++ class tracks live instances so the caller can verify destruction.

## Build the consumer package

Run these commands from this example directory on the producer's machine.

```sh
cmake -S . -B build
cmake --build build --config Release
cmake --install build --config Release --prefix package
```

Give the `package` directory to the Bolt developer, who can then run the sample using only Bolt. [Consumer instructions](consumer/README.md)
