# Bolt Language Backlog

## Threading: Support generic callables in `Thread.Start`

**Status:** Implemented

**Priority:** High  
**Area:** Language / Standard Library / Concurrency

Developers can start a thread from a function, lambda, stored owning action, or job object with a public parameterless `void Run()`. Each form uses the same worker and OS-thread implementation.

### Supported API

```bolt
// Direct function
Thread t1 = Thread.Start(MyFunction);

// Function with arguments
Thread t2 = Thread.Start(MyFunction, 42);

// Lambda
Thread t3 = Thread.Start(() => {
    Print("Hello");
});

// Existing job object (backward compatible)
Thread t4 = Thread.Start(Job());
```

### Implementation checklist

- [x] Support direct function and compatible callable arguments.
- [x] Support functions with typed arguments, including multiple arguments.
- [x] Support lambdas, including captured values, with clearly defined capture and lifetime semantics.
- [x] Preserve the existing generic job-object API and its implicit `Run()` invocation.
- [x] Route all forms through the existing worker, thread kernel and native OS-thread implementation rather than creating separate threading systems.
- [x] Resolve callable signatures and argument types at compile time where possible; emit clear diagnostics for invalid or ambiguous calls.
- [x] Define argument ownership, copying, explicit sharing/borrowing and lifetime rules so asynchronous execution cannot silently retain dangling references.
- [x] Preserve existing join, exception propagation, cleanup, thread identity and synchronization behavior.
- [x] Avoid mandatory heap boxing or dynamic dispatch for statically resolvable callables beyond existing thread/capture storage requirements; benchmark startup overhead against the existing job API.
- [x] Add regression tests for all four forms, argument forwarding, captures, lifetime behavior, invalid signatures and exception propagation on supported threading backends and targets.
- [x] Update the concurrency API reference, standard-library guide and runnable examples.

### Acceptance criteria

All four forms work with the same underlying native threading architecture. Existing job-based code continues to compile and behave as before. Invalid signatures produce useful compile-time errors. Captures and arguments remain valid during execution according to documented ownership rules. Tests verify behavior across supported backends, and performance measurements demonstrate no unnecessary abstraction overhead.

[Callable binding](src/semantic/ThreadCalls.cpp) · [Capture rules](docs/api/Concurrency.md#thread) · [Cross-backend regression suite](tests/systems14_runtime.py) · [Startup measurements](benchmarks/README.md#thread-startup-and-join)
