# Standard library guide

Use `import` to bring a namespace into scope. The standard library is embedded in the compiler. You can read its Bolt declarations in the source tree or navigate to them from the editor. A program generally needs to import only the namespaces it uses. Browse the [library API index](Library-API.md) for type names, parameters, return types and overloads.

## Text, numbers and console I/O

With the standard prelude, `Print(value)` writes a line and `Read()` reads a line. `Console.Write` and `Console.WriteLine` give explicit control over line endings. Implement `IStringable.ToString()` to provide a text representation for a value. `System.Converter.TryTo<int>(text, result)` reports success and writes to the result variable. For base conversion of long integer strings see [NumberConverter](../stdlib/System/NumberConverter.bolt).

All primitive numeric `Parse` and `TryParse` methods, numeric conversions through `Converter.To<T>` and `TryTo<T>`, and `BigInteger.TryParse` and `BigFloat.TryParse` support `--no-runtime`. Floating-point parsing rounds decimal input directly to the requested binary precision. `Converter.To<float>` and `To<double>` throw `FormatException` for invalid text and `OverflowException` when a nonzero value rounds to zero or infinity. On failure, `TryTo<T>` returns `false` and preserves the destination.

`value.ToString()` and `Converter.ToString(value)` support `--no-runtime` for every primitive numeric type. Integers use decimal digits with a leading minus sign for negative values, including `long.MinValue` (`-9223372036854775808`). `ulong.MaxValue` formats as `18446744073709551615`.

For `float` and `double`, these methods round to six and fifteen significant digits respectively, with exact ties rounded to even. They omit trailing fractional zeros and use scientific notation when the rounded decimal exponent is below −4 or reaches the precision. Negative zero prints as `-0`, infinities as `inf` or `-inf`, and NaNs retain the platform’s spelling.

Both methods also support `--no-runtime` for `bool` and `char`. Booleans format as `true` or `false`. A `char` produces a string containing exactly one Unicode scalar, including U+0000. For example, `'😀'.ToString()` has a `Length` of 1 and a `ByteLength` of 4.

Use `char` indices for Unicode scalar positions and `byte[]` for encoded data. For example, `"é".Length` is one character, and its UTF-8 encoding occupies two bytes. `System.Text` includes ASCII, Latin-1, UTF-8, UTF-16, UTF-32, hexadecimal, Base64, Base64URL and URL encoding. LE and BE types select byte order. Read the method signature when choosing between an encoded string and a byte array. [Encoding declarations](../stdlib/System/Text/Encoding.bolt)

```bolt
import System.Text

public static class Program
{
public:
    void Main()
    {
        byte[] bytes = "Bolt".ToUtf8();
        Print(HexEncoding.Encode(bytes));
        Print(Base64Encoding.Encode(bytes));
    }
}
```

The two lines are `426F6C74` and `Qm9sdA==`. For quantities beyond fixed-width integers use `System.Numerics.BigInteger` or `BigFloat`. `Math` provides functions and typed constants such as `Math.Pi<double>`. Use a seeded `System.Random` for reproducible simulation. `System.Security.Cryptography.RandomNumberGenerator` supplies operating-system random bytes. [Numerics](../stdlib/System/Numerics) · [Random](../stdlib/System/Random.bolt) · [RandomNumberGenerator](../stdlib/System/Security/Cryptography/RandomNumberGenerator.bolt)

## Choose a collection

| Collection | Read and write | A useful detail |
|---|---|---|
| `T[]` | `data[i]`, `Length` | Fixed size. Assignment copies the value. |
| `List<T>` | `Add`, `AddRange`, `RemoveAt`, `list[i]` | `Reserve` sets aside storage without adding elements. `Count` is the number of live elements. |
| `Dictionary<K,V>` | `map[key] = value`, `TryGetValue`, `ContainsKey` | Use `TryGetValue` for a lookup that may miss. `Add` rejects duplicate keys. |
| `HashSet<T>` | `Add`, `Contains`, `Remove` | Keeps each distinct value once. |
| `Queue<T>` | `Enqueue`, `Dequeue`, `Peek` | First in, first out. Check `Count` or use the available try-method for an empty queue. |
| `Stack<T>` | `Push`, `Pop`, `Peek` | Last in, first out. Iteration starts at the top. |
| `Deque<T>` | `AddFirst`, `AddLast`, `RemoveFirst`, `RemoveLast` | Insert and remove at either end. |
| `LinkedList<T>` | `AddFirst`, `AddLast`, `AddBefore`, `AddAfter`, `Remove` | Doubly linked. Operations by value locate the first matching node. |
| `BinaryTree<T>` | `AddRoot`, `AddLeft`, `AddRight`, `RemoveSubtree` | Choose the shape explicitly. Iteration visits the left subtree, node, then right subtree. |
| `PriorityQueue<TElement, TPriority>` | `Enqueue(element, priority)`, `Peek`, `Dequeue` | A binary min-heap. Equal priorities can leave in any order. |
| `SortedDictionary<TKey, TValue>` | `map[key]`, `TryAdd`, `TryGetValue`, `Remove` | Enumerates entries in ascending key order. |
| `SortedSet<T>` | `Add`, `Contains`, `Remove` | Enumerates unique values in ascending order. |

```bolt
import System.Collections.Generic

public static class Program
{
public:
    void Main()
    {
        Dictionary<string, int> scores;
        scores["Ada"] = 10;
        int current = 0;
        if (scores.TryGetValue("Ada", current)) Print(current);

        Queue<string> turns;
        turns.Enqueue("Ada");
        turns.Enqueue("Sam");
        Print(turns.Dequeue());
    }
}
```

This prints `10` then `Ada`. A structural edit can invalidate an active collection enumerator. Finish traversing or take a snapshot before a mutation. For lists, indexing can return a reference, whereas `ItemAt` returns a value. [Collection implementations](../stdlib/System/Collections/Generic) · [Iterator and self-append tests](../tests/behavior/tests/stdlib/ListAddRange.test.bolt)

## Objects, arrays and exceptions in native programs

On supported 64-bit desktop targets, the Fast and LLVM backends use Bolt code to track heap objects created with `new`, transfer their ownership, release them and resolve virtual or interface calls. Ordinary records can stage their fields before assignment. If copying a field into the destination's arena fails, the destination keeps its previous value. Raw allocation, native type descriptors and dynamic element lifecycle callbacks still use the hosted runtime. [Object lifetimes](../stdlib/System/HostedObjectHeap.bolt) · [Record copies](../stdlib/System/HostedRecords.bolt)

Hosted arrays store their axis lengths through copies, including when one axis is zero. Array construction rolls back initialized elements in reverse order if a later constructor throws. Lists and the other Bolt collections use a Bolt buffer implementation for edits and snapshots. The C++ export uses the SDK's array and buffer representations. [Array storage](../stdlib/System/HostedArrayStorage.bolt) · [Buffer storage](../stdlib/System/HostedBufferStorage.bolt)

Hosted native code and the interpreter represent exceptions with Bolt fields for the message, source location and trace. Native catch clauses match through the registered type hierarchy. The hosted runtime still retains the active exception during unwinding and rethrow. Rebuild separately compiled hosted Bolt project libraries alongside their application when upgrading to this exception layout. [Exception objects](../stdlib/System/HostedExceptions.bolt)

## Files, streams and structured data

`System.IO.File` reads or writes complete files as text, bytes or lines. `Directory` operates on directories. `Path` composes and inspects paths. For incremental work, use a `FileStream` or `MemoryStream` with a `StreamReader`, `StreamWriter`, `BinaryReader` or `BinaryWriter`. Express seek offsets with `SeekOrigin`. Check the `leaveOpen` parameter when a reader/writer and its caller share a stream. Close or flush a writer before consuming buffered output. [Streams](../stdlib/System/IO/StandaloneStreams.bolt) · [Readers and binary writers](../stdlib/System/IO/StandaloneReaders.bolt) · [Stream writer](../stdlib/System/IO/StreamWriter.bolt)

On supported 64-bit Windows, Linux, macOS and FreeBSD targets, hosted native builds, standalone builds and C++ exports use the Bolt implementations of streams, files and directories. The Android, iOS and Web exports also use these implementations. Android and iOS use their SDK's POSIX file API. Web programs access the filesystem provided by Emscripten. Copies of a stream share the file position and open state, so seeking or closing one affects its aliases. [Filesystem implementations](../stdlib/System/IO)

The pure interpreter supports lexical path operations such as `Path.Combine`. Opening a stream or accessing the filesystem requires a native backend or a compiled export. Rebuild separately compiled hosted Bolt project libraries with the same compiler as their application when upgrading from the C++ stream layout.

The following program writes a file chosen by the caller and reads it back. Run it in a scratch directory with `bolt run . -- score.json`. Use a new path since `WriteAllText` replaces its contents.

```bolt
import System.IO
import System.Text.Json

[Reflect]
public class Score
{
public:
    string Player = "Ada";
    int Points = 25;
}

public static class Program
{
public:
    int Main(string[] args)
    {
        if (args.Length != 1) return 1;
        Score score;
        File.WriteAllText(args[0], Json.Serialize<Score>(score));
        Score copy = Json.Deserialize<Score>(File.ReadAllText(args[0]));
        Print($"{copy.Player} scored {copy.Points}");
        return 0;
    }
}
```

The output is `Ada scored 25`. `Json.SerializeBinary<T>` and `Json.DeserializeBinary<T>` use Bolt's BJS1 representation in a byte array. `System.Reflection.Reflection.GetType<T>()` exposes opted-in metadata. Text JSON, BJS1 and reflected member access support standalone builds with `--no-runtime`. The compiler specializes serialization and method calls for the concrete Bolt types. `JsonName` and `JsonIgnore` adjust a field's wire representation. [JSON API](../stdlib/System/Json.bolt) · [Reflection API](../stdlib/System/Reflection.bolt)

## Time, tasks and threads

Use `DateTime` for a point in time, `TimeSpan` for a duration and `System.Diagnostics.Stopwatch` for elapsed time. A tick is 100 nanoseconds. `DateTime` uses the Unix epoch. A stopwatch can start, pause and expose its elapsed duration. [Time types](../stdlib/System/Time.bolt) · [Stopwatch](../stdlib/System/Stopwatch.bolt)

An `async` method returns `Task<T>`, including `Task<void>` for an operation without a result. `await` retrieves its result or propagates its failure. `Task<void>.Delay(milliseconds)` creates a delay, and `WhenAll` waits for a group. `Wait` and `GetResult` are explicit synchronous observation points. An asynchronous entry can return `Task<int>`. [Runnable asynchronous file example](../examples/Stdlib11/AsyncJson/Program.bolt) · [Task semantics](../stdlib/System/Task.bolt)

`OnCompleted` queues a callback on the shared task. Completion schedules each registration once, including registrations that arrive after completion. A pending task with callbacks can be discarded without starting a worker. [Completion state](../stdlib/System/PlatformTasks.bolt)

`System.Threading.Thread.Start` accepts a function with arguments, a lambda, a stored owning `Action`, or a job with a `Run` method. For example, `Thread.Start(Increment, counter, 1000)` copies the arguments into the worker. Copies of an `Atomic<int>` share one counter. `Join(timeout)` waits for completion. `Mutex`, `LockGuard`, `ConditionVariable`, and `Semaphore` coordinate access to shared state. [Two threads sharing one counter](../examples/Systems14/Threading/src/Main.bolt) · [Capture and lifetime rules](api/Concurrency.md#thread)

`ThreadLocal<T>` keeps one value per OS thread. Reading or setting `Value` initializes the slot, and `IsValueCreated` lets you inspect it. Copies share ownership. Calling `Dispose` releases the key and all values for every copy. Tasks, threads and synchronization support desktop builds with `--no-runtime`. [Thread-local storage](../stdlib/System/ThreadLocal.bolt) · [Standalone regression test](../tests/native/runtime-free-continuations.bolt)

## System services

Desktop programs can use `Process`, redirected `Pipe` streams, `Dns.Resolve` and TCP/UDP sockets without the C++ runtime. The same Bolt implementations handle processes, pipes, name resolution and sockets in JIT execution and generated C++ as well. The compiler selects standalone linking automatically for eligible programs when LLVM is available. Use `bolt compile . --release --no-runtime` to require a runtime-free executable. Bolt manages child processes, buffers and socket lifetimes. Windows executables use Win32 and Winsock, and POSIX executables call the system C library. Redirected streams preserve raw bytes. `Capture` drains both output streams with a shared byte limit and reaps the child on timeout. [Executable regression test](../tests/native/runtime-free-systems.bolt)

| Task | API and usage |
|---|---|
| Start a child process | `System.Process.Start` accepts the executable and separate arguments. `Capture(timeout, limit)` returns captured output and status. [Parent and child example](../examples/Systems14/Process/src/Main.bolt) |
| Exchange network data | `System.Net` provides `IPAddress`, `IPEndPoint` and `Dns`. `System.Net.Sockets.Socket` supports TCP and UDP. Set timeouts on blocking examples, check received lengths and close sockets. [Loopback UDP example](../examples/Systems14/Network/src/Main.bolt) |
| Inspect a failure | `System.Diagnostics` supports `--no-runtime` on desktop. `Assert` checks in both profiles, `Debug.Break()` signals an attached debugger, `Trace.WriteLine` writes to stderr and `StackTrace.Capture` returns native symbols or addresses. [Declarations](../stdlib/System/Diagnostics.bolt) |
| Manage memory directly | `System.Memory` includes `Allocator`, `MemoryBlock`, `Memory`, `Owner<T>` and `SafePointer<T>`. Desktop native builds use Bolt for aligned byte allocations, typed arena accounting, independent `Owner<T>` copies and reference-counted `Shared<T>` values. These operations also support `--no-runtime`. [Ownership guide](Types-and-Ownership.md) |
| Store entities and components | `Ecs.Registry` creates and destroys entities. `Add<T>`, `Get<T>`, `Has<T>` and `Query<T...>` access their components. Fast and LLVM use the Bolt implementations of registries, component signals and queries, including with `--require-native`. Eligible LLVM executables also support `--no-runtime`. An `Entity` carries a registry identity, index and generation. Validate a saved entity before using it after destruction. [ECS API](../stdlib/System/Ecs.bolt) |
| Hash, authenticate or encode data | `System.Security.Cryptography` contains SHA-2, HMAC, HKDF, PBKDF2, AES modes, ChaCha20 and random-byte APIs. Parameters, sizes and return types are declared for each algorithm. [Cryptography declarations](../stdlib/System/Security/Cryptography) |
| Execute another Bolt source string | `Runtime.Execute` interprets statements and `Runtime.ExecuteProgram` returns a program's exit code. The nested program has its own language context. [Runtime example](../examples/Runtime.bolt) |

[Library API index](Library-API.md) · [Platforms](Platforms.md) · [Documentation index](README.md)
