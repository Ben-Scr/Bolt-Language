# Bolt Language Backlog

## Threading: Support generic callables in `Thread.Start`

**Status:** Open  
**Priority:** High  
**Area:** Language / Standard Library / Concurrency

The existing `Thread.Start<T>(T job)` API requires a job object with a `Run()` method. Keep this object-based approach, but make it optional. Developers should also be able to start threads directly from functions and lambdas without defining a dedicated job class.

### Target API

The following examples describe the intended API, not currently supported syntax:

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

- [ ] Support direct function and compatible callable arguments.
- [ ] Support functions with typed arguments, including multiple arguments.
- [ ] Support lambdas, including captured values, with clearly defined capture and lifetime semantics.
- [ ] Preserve the existing generic job-object API and its implicit `Run()` invocation.
- [ ] Route all forms through the existing worker, thread kernel and native OS-thread implementation rather than creating separate threading systems.
- [ ] Resolve callable signatures and argument types at compile time where possible; emit clear diagnostics for invalid or ambiguous calls.
- [ ] Define argument ownership, copying, explicit sharing/borrowing and lifetime rules so asynchronous execution cannot silently retain dangling references.
- [ ] Preserve existing join, exception propagation, cleanup, thread identity and synchronization behavior.
- [ ] Avoid mandatory heap boxing or dynamic dispatch for statically resolvable callables beyond existing thread/capture storage requirements; benchmark startup overhead against the existing job API.
- [ ] Add regression tests for all four forms, argument forwarding, captures, lifetime behavior, invalid signatures and exception propagation on supported threading backends and targets.
- [ ] Update the concurrency API reference, standard-library guide and runnable examples.

### Acceptance criteria

All four forms work with the same underlying native threading architecture. Existing job-based code continues to compile and behave as before. Invalid signatures produce useful compile-time errors. Captures and arguments remain valid during execution according to documented ownership rules. Tests verify behavior across supported backends, and performance measurements demonstrate no unnecessary abstraction overhead.

Relevant implementation: `stdlib/System/Thread.bolt`, `stdlib/System/PlatformThreading.bolt`, `stdlib/System/ThreadKernel.bolt` and compiler-generated callback/closure handling.
