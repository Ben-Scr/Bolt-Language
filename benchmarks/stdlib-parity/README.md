# Bolt standard library compared with C++20

Run from the repository root with Python 3.9+, a Release Bolt SDK with LLVM and its matching runtime, and a C++20 compiler.

```powershell
python benchmarks/stdlib-parity/run.py --bolt build/perf-dev/bin/Release/bolt.exe --cxx "C:/Program Files/LLVM/bin/clang++.exe" --runs 15 --warmup 2 --json stdlib-results.json
```

On Linux the same command accepts `--bolt /path/to/bin/bolt --cxx clang++`. Add `--before /path/to/original/bolt` to measure the original and modified SDKs in the same rounds. Use `--cpu N` on Windows or Linux to pin the measured programs to one available logical CPU. Use `--cases write-text small-text text-stream` for a subset, or `--warmup 0 --runs 1` for a correctness check. The optional `--fail-on-slower` checks the strict median target for every selected workload.

## What is measured

| Workload | Bolt operation and C++ counterpart |
|---|---|
| `write-text`, `small-text` | 512 create/truncate/write/close cycles on a 144 KiB UTF-8 file, or 512 small writes each followed by two appends. C++ uses binary `std::ofstream`. |
| `read-text` | Write the fixture once and read it 256 times. The C++ reader validates UTF-8 and handles a leading BOM. The fixture includes Unicode, NUL and LF. |
| `file-stream`, `memory-stream` | Write and read changing blocks through `FileStream` and `MemoryStream`. C++ uses file streams and `std::stringstream`. |
| `text-stream` | Write 12,288 lines including Unicode, NULs and empty lines, reopen, read each line, compare its contents and check EOF. C++ uses `std::ofstream`, `std::ifstream` and `std::getline`. |
| `directory` | Create 64 files, enumerate and sort them 512 times, check their names and extensions, and remove the fixtures. C++ uses `std::filesystem` and `std::sort`. |
| `path-components` | Combine a root and a filename, inspect the resulting components and replace its extension. Each of 65,536 rounds uses native ASCII paths through Bolt `Path` or C++ `std::filesystem::path`. |
| `print-lines`, `print-lines-flush` | Write 300,000 alternating text and integer lines to a real redirected file. Both use the same Bolt program. C++ uses unsynchronized `std::cout` with a final flush in the first case and an additional flush after every line in the second. |
| `math-sqrt`, `math-trig`, `math-log-exp` | Square root, sine/cosine and logarithm/exponential on varying inputs. Quantized sums allow small floating-point differences. |
| `random-owned`, `random-shared` | 16 million bounded integer draws from owned and per-thread generators. Bolt uses seeded SplitMix64 and C++ uses seeded `std::mt19937_64` with `std::uniform_int_distribution`. Each program checks the range, mean and balance of its own sequence. |
| `integer-format`, `float-parse` | Format generated 64-bit values using a string cast or `std::to_string`. Parse decimal strings as both binary32 and binary64, using `std::from_chars` in C++, and checksum their bits. |
| `string-search`, `string-replace` | Find from a changing start position or replace variable-length matches. C++ uses string views, `find` and `append`. Search inputs are ASCII, so byte offsets equal Bolt scalar indices. |
| `latin1-roundtrip` | Decode and re-encode changing Latin-1 input. C++ implements the conversions using UTF-8 in `std::string` and bytes in `std::vector`. |
| `list-edit`, `list-materialized`, `list-search` | Insert/erase, create an independent snapshot and edit the source, or search for present and missing values. C++ uses `std::vector` and `std::find`. |
| `queue-worklist`, `dictionary-string`, `set-snapshot` | Process a FIFO, look up string keys, or add/remove keys and copy a set. C++ uses `std::queue`, `std::unordered_map` and `std::unordered_set`. |
| `memory` | Set, copy, compare, then move overlapping bytes. C++ uses `std::memset`, `std::memcpy`, `std::memcmp` and `std::memmove`. |
| `clock-monotonic`, `atomic-add-load` | Read a monotonic clock or increment and load a shared atomic cell on one thread. C++ uses `std::chrono::steady_clock` and sequentially consistent `std::atomic`. Bolt checks overflow on atomic addition. |
| `span-slice`, `thread-join` | Mutate 12 million variable-length views through `Span<int>.Slice` or `std::span::subspan`, or create and join 1,536 OS threads serially and verify their results. C++ uses `std::thread`. |

The runner builds each program in a fresh temporary directory with Bolt LLVM Release and C++ `-O3 -DNDEBUG` or MSVC `/O2 /DNDEBUG`. The wall timer covers the whole process, including startup, file open/close and printing. Checks after process exit are outside the timer. Warmups and measured rounds rotate the order of implementations. The JSON contains tool fingerprints, build flags, each sample, medians, p95 and, from 15 rounds, a paired bootstrap 95% interval for the median ratio. An interval spanning 1 leaves the ordering unresolved. The separate `process_cpu` samples give combined user and kernel CPU time. Windows CPU accounting is coarse over short runs. Startup and scheduling also account for a larger share of short wall-time measurements.

Every run must pass its checksum or byte-level stdout check. The runner independently reconstructs and checks each persistent file from the I/O workloads. The timed text reader consumes the length and first scalar of each read, the binary readers sample block endpoints, and the line readers check each record. File I/O uses the operating system's ordinary caches. Close and flush refer to the public stream operations and do not request durable media synchronization.

The [Windows x64 results](../results/stdlib-cpp-windows-x64.md) include the original Bolt, updated Bolt and C++ medians for every workload. The [raw samples](../results/stdlib-cpp-windows-x64.json) include the execution order and tool fingerprints.
