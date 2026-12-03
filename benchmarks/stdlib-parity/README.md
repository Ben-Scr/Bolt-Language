# Bolt standard library compared with C++20

Run from the repository root with Python 3.9+, a Release Bolt SDK with LLVM and its matching runtime, and a C++20 compiler.

The Windows C11 suite and Ubuntu OpenSSL controls also cover text decoding, repeated string append, large-integer division, seeded byte fills and cryptography. [Standard library performance results and reproduction commands](../results/stdlib-performance-comparison.md)

```powershell
python benchmarks/stdlib-parity/run.py --bolt build/perf-dev/bin/Release/bolt.exe --cxx "C:/Program Files/LLVM/bin/clang++.exe" --runs 15 --warmup 2 --json stdlib-results.json
```

On Linux the same command accepts `--bolt /path/to/bin/bolt --cxx clang++`. Add `--before /path/to/original/bolt` to measure the original and modified SDKs in the same rounds. Use `--cpu N` on Windows or Linux to pin the measured programs to one available logical CPU. Use `--cases write-text small-text text-stream` for a subset, or `--warmup 0 --runs 1` for a correctness check. The optional `--fail-on-slower` checks the strict median target for every selected workload.

## What is measured

Pass `--no-runtime` to build both Bolt versions as standalone executables. This exercises the source-backed implementations of APIs such as string search and file streams. Each JSON record includes the build flags for that executable.

| Workload | Bolt operation and C++ counterpart |
|---|---|
| `write-text`, `small-text` | 512 create/truncate/write/close cycles on a 144 KiB UTF-8 file, or 512 small writes each followed by two appends. C++ uses binary `std::ofstream`. |
| `read-text` | Write the fixture once and read it 256 times. The C++ reader validates UTF-8 and handles a leading BOM. The fixture includes Unicode, NUL and LF. |
| `file-stream`, `memory-stream` | Write and read changing blocks through `FileStream` and `MemoryStream`. C++ uses file streams and `std::stringstream`. |
| `text-stream` | Write 12,288 lines including Unicode, NULs and empty lines, reopen, read each line, compare its contents and check EOF. C++ uses `std::ofstream`, `std::ifstream` and `std::getline`. |
| `directory` | Create 64 files, enumerate and sort them 512 times, check their names and extensions, and remove the fixtures. C++ uses `std::filesystem` and `std::sort`. |
| `path-components` | Combine a root and a filename, inspect the resulting components and replace its extension. Each of 65,536 rounds uses native ASCII paths through Bolt `Path` or C++ `std::filesystem::path`. |
| `print-lines`, `print-lines-flush` | Write 300,000 alternating text and integer lines to a real redirected file. Both use the same Bolt program. C++ uses unsynchronized `std::cout` with a final flush in the first case and an additional flush after every line in the second. |
| `math-sqrt`, `math-trig`, `math-log-exp`, `math-atan`, `math-exp` | Square root, sine/cosine, logarithm/exponential, arctangent and isolated exponential on varying inputs. Quantized sums allow small floating-point differences. |
| `random-owned`, `random-shared` | 16 million bounded integer draws from owned and per-thread generators. Bolt uses seeded SplitMix64 and C++ uses seeded `std::mt19937_64` with `std::uniform_int_distribution`. Each program checks the range, mean and balance of its own sequence. |
| `random-shared-sequence` | Four million per-thread draws with four alternating bounds, including one that rejects roughly half of all candidate words. The C++ control implements the same SplitMix64 transition and rejection rule as Bolt. Both checksum every draw against the same independently calculated result. |
| `random-shared-fill` | Fill a reusable 1,000-element array 16,000 times using Bolt `SharedRandom.Fill` or C++ `std::generate` with the same standard generator and distribution as `random-shared`. Check every value, the sum and the balance. |
| `print-lines-buffered` | Write the same 300,000 text and integer lines using Bolt `BufferedConsoleWriter` or unsynchronized C++ `std::cout`. Both explicitly flush at the end. The runner checks the size and SHA-256 of both files. |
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

On 2 December 2026, a focused Windows x64 run compared the updated scalar math routines with the preceding Bolt build and optimized C++20. Across 15 measured rounds, four million arctangents took 172.4 ms before, 72.0 ms after and 25.0 ms in C++. Four million logarithm/exponential pairs took 186.7 ms before, 164.2 ms after and 26.3 ms in C++. [Scalar math measurements](../results/stdlib-scalar-math-windows-x64.json)

A follow-up on the same host measured faster range reduction for exponential and trigonometric functions. Four million exponentials fell from 76.7 to 54.2 ms, four million log/exp pairs from 163.4 to 147.1 ms, and eight million sin/cos pairs from 252.4 to 187.1 ms. Optimized C++20 took 15.0, 25.9 and 58.1 ms respectively. All figures are medians of 15 rounds. [Exponential and trigonometric measurements](../results/stdlib-exp-trig-windows-x64.json)

## Windows printing and shared random on 2 December 2026

Median whole-program times from 15 measured rounds on the Ryzen 9 7900X, pinned to logical CPU 10. C++ used Clang 23.1.2 with the Microsoft STL and Bolt used LLVM Release. Both printing rows run the same Bolt program with immediate line visibility and byte-exact redirected output.

| Workload | Previous Bolt (ms) | Updated Bolt (ms) | C++20 (ms) |
|---|---:|---:|---:|
| Printing, C++ flush per line | 1,628.3 | 1,101.2 | 1,148.1 |
| Printing, C++ buffered | 1,811.4 | 1,579.1 | 150.6 |
| Shared RNG, standard C++ generator | 446.9 | 240.8 | 65.0 |
| Shared RNG, identical algorithm and sequence | 118.7 | 70.9 | 28.1 |
| Owned RNG control | 93.7 | 95.8 | 56.8 |

The paired 95% interval for Bolt time divided by per-line-flushed C++ time was 0.852–1.124. The standard RNG test makes 16 million draws. The same-algorithm control checks four million draws, including rejection sampling. [Raw measurements](../results/stdlib-print-random-windows-x64.json)

### Buffered output and shared random follow-up

The following Windows x64 medians include process startup, with 15 measured rounds after two warmups on logical CPU 10. For buffered printing both implementations wrote and flushed the same 2,541,668 bytes to a redirected file. The runner verified every output by SHA-256.

| Workload | Previous Bolt (ms) | Bolt (ms) | C++20 (ms) | Bolt / C++ time (95% interval) |
|---|---:|---:|---:|---:|
| 300,000 lines, both buffered | — | 24.3 | 45.5 | 0.53 (0.48–0.58) |
| 300,000 lines, immediate Bolt and buffered C++ | — | 727.4 | 42.2 | 17.23 (16.08–18.31) |
| 16 million individual bounded draws | 267.6 | 264.3 | 110.1 | 2.40 (1.56–3.58) |
| 4 million individual draws, identical algorithm and sequence | 69.8 | 49.9 | 23.4 | 2.13 (1.74–2.81) |
| 16 million bounded draws in 1,000-element arrays | — | 73.6 | 35.7 | 2.06 (1.97–2.12) |

Both individual-draw medians fell versus the preceding Bolt build, although both paired before/after intervals included 1. The standard C++ comparisons use `std::mt19937_64` and `std::uniform_int_distribution`. The identical-sequence control uses SplitMix64 on both sides. [Individual-draw samples](../results/stdlib-shared-draw-windows-x64.json) · [Buffered output and array-fill samples](../results/stdlib-buffered-output-random-fill-windows-x64.json)

### Profiling individual SharedRandom draws

On the preceding Win64 Release build, the four-million-draw sequence took 38.4 ms with `SharedRandom` and 21.9 ms with a local `System.Random(42ul)`. This profile alternated the two executables for 15 measured rounds on CPU 10. Only the generator storage changed. Both returned `18342371807860365904`. Disassembly showed a `TlsGetValue` and a `TlsSetValue` on each ordinary shared draw. The updated self-contained Win64 executable uses a loader-allocated thread-local state and imports neither function. The sampler also skips division for power-of-two bounds and bounds above 2⁶³, preserving the reference rejection rule and every draw.

| Individual-draw workload, 45 rounds | Previous Bolt | Updated Bolt | C++20 | Updated Bolt / C++ time (95% interval) |
|---|---:|---:|---:|---:|
| 4 million, identical sequence | 41.85 ms | 22.30 ms | 20.03 ms | 1.11 (1.06–1.17) |
| 16 million, bound 1,000, C++ standard generator | 157.78 ms | 100.00 ms | 48.69 ms | 2.05 (1.88–2.33) |

These are whole-process medians on the same logical CPU, with two warmups. The preceding 15-round measurement of the final binaries had a wide same-sequence time-ratio interval of 0.49–2.99. The repeat used the same compiler flags, seed, inputs, checksum and C++ source. [45-round repeat](../results/stdlib-profiled-shared-random-repeat-windows-x64.json) · [Initial 15 rounds](../results/stdlib-profiled-shared-random-windows-x64.json)

### Fixed-bound individual draws

The fixed-bound loop checks every draw and counts values below 500. In a separate 20-round profile, changing the preceding build to an owned generator took 148.2 ms versus 142.5 ms for the shared generator. Keeping the shared generator and explicitly adding zero or one for the balance check reduced the median to 73.4 ms. That variant took 72.6 ms on the updated build. The preceding build already reduced modulo 1,000 with a constant multiply and shifts. Its machine code branched on the roughly 50/50 balance test. The updated compiler proves the private tally stays within range and emits a compare and add-with-carry for the original source. Shared integer draws also advance the thread-local state directly in self-contained Win64 executables. [Diagnostic variants and timings](../results/stdlib-fixed-bound-profile-windows-x64.json)

| Unchanged workload, 45 rounds | Previous Bolt | Updated Bolt | C++20 | Updated Bolt / C++ time (95% interval) |
|---|---:|---:|---:|---:|
| 16 million draws, bound 1,000, C++ standard generator | 117.87 ms | 50.09 ms | 72.37 ms | 0.69 (0.62–0.75) |
| 4 million draws, identical SplitMix64 sequence | 29.17 ms | 28.70 ms | 26.77 ms | 1.07 (0.99–1.14) |

Both runs used the original workload sources and validation. The fixed-bound row compares SplitMix64 with `std::mt19937_64` and `std::uniform_int_distribution`. The mixed-bound row includes rejection sampling and checks the same sequence on both sides. Timings include process startup and all checks performed by the programs. [Raw timings, compiler flags and source fingerprints](../results/stdlib-fixed-bound-random-windows-x64.json)

### Mixed-bound sampler profile

The diagnostic times 1,000 fills of a reusable 4,000-word array. Each fill calls scalar `SharedRandom.Next<ulong>` once per element. A stopwatch pauses before the checksum of each block, so every draw is verified outside the timed interval. Repeating each bound individually keeps the same indexed lookup and buffer writes. Four million store-only iterations took 1.48 ms before and 1.50 ms after.

| Bounds, four million draws | Previous Bolt | Updated Bolt |
|---|---:|---:|
| Original four-bound cycle | 13.56 ms | 11.05 ms |
| 1,000 | 7.20 ms | 7.78 ms |
| 2⁶³ + 1 | 31.48 ms | 24.98 ms |
| 1,024 | 6.26 ms | 6.48 ms |
| 2⁶⁴ − 1 | 7.33 ms | 7.78 ms |

These are medians of 20 measured rounds pinned to logical CPU 10. For ranges above 2⁶³ with rejection probability at least one quarter, Bolt can mix two successive candidate words independently. If the first is accepted, the second is available to the next draw from the same state. The 2⁶³ + 1 case rejects about half the words. All draw checksums matched an independent C++ reference. [Profile source](profiles/mixed-draws.bolt) · [Raw sampler timings](../results/stdlib-mixed-draw-profile-windows-x64.json)

| Unchanged whole-process workload, 45 rounds | Previous Bolt | Updated Bolt | C++20 | Updated Bolt / C++ time (95% interval) |
|---|---:|---:|---:|---:|
| 4 million mixed-bound draws, identical sequence | 22.82 ms | 20.44 ms | 21.51 ms | 0.95 (0.87–1.01) |
| 16 million draws, bound 1,000, C++ standard generator | 32.35 ms | 33.45 ms | 38.48 ms | 0.87 (0.84–0.90) |

The mixed-bound checksum remained `18342371807860365904`. The mixed-bound interval includes parity. The fixed-bound workload took 3.4% longer than the previous Bolt build in this run. [Raw C++ comparison](../results/stdlib-mixed-rejection-windows-x64.json)

### Fixed-bound recovery

The historical fixed-bound executables both compile away the wide-range paired sampler. Their steady-state loops use the same rejection threshold, multiply-based remainder and branchless tally, with different register assignments and instruction layout. A repeat with those executables did not resolve the earlier 3.4% wall-time difference. Both had the OS entropy call and its exception handling inlined inside the draw loop. LLVM Release now keeps the per-thread initializer out of line. The updated disassembly places the entropy call in the initializer and retains a short guard in the loop.

| Unchanged workload, 90 rounds | Before paired rejection | With paired rejection | Updated Bolt | C++20 | Updated / C++ (95% interval) |
|---|---:|---:|---:|---:|---:|
| 16M draws, bound 1,000 | 109.74 ms | 102.35 ms | 83.24 ms | 122.40 ms | 0.68 (0.59–0.89) |
| 4M mixed-bound draws, identical sequence | 29.56 ms | 28.35 ms | 28.65 ms | 28.21 ms | 1.02 (0.96–1.06) |

These are whole-process wall medians on logical CPU 10. To reproduce the four-way run, use `--baseline` for the Bolt SDK before paired rejection, `--before` for the SDK with paired rejection, and `--bolt` for the updated SDK. Use `--cases random-shared random-shared-sequence --cpu 10 --warmup 4 --runs 90`. [Raw timings, compiler fingerprints and run order](../results/stdlib-fixed-bound-recovery-windows-x64.json)

Wall times varied with scheduling. A separate 60-round run of the same workloads recorded Windows `QueryProcessCycleTime` after exit and divided by draw count. It includes startup and validation. Fixed-bound medians were 13.46, 13.49 and 12.59 cycles per draw for the three Bolt builds in chronological order. Mixed-bound medians were 31.00, 28.70 and 28.05. Every mixed-bound run produced `18342371807860365904`. [Raw cycle counts and paired intervals](../results/stdlib-fixed-bound-recovery-cycles-windows-x64.json)

### Mixed-bound loop

The wide-bound sampler now mixes pairs in one retry loop and commits the state of the first accepted word. The LLVM backend also retains the known length and data pointer of a private numeric array initialized from a nonempty literal. In the mixed benchmark this removes repeated null and length checks when looking up a bound in the four-element table. Every mixed run returned the same checksum, `18342371807860365904`.

| Unchanged workload, 90 rounds | Starting Bolt | Sampler change only | Updated Bolt | C++20 | Updated / C++ (95% interval) |
|---|---:|---:|---:|---:|---:|
| 4M mixed-bound draws, identical sequence | 27.44 ms | 26.17 ms | 25.19 ms | 27.40 ms | 0.919 (0.896–0.949) |
| 16M draws, bound 1,000 | 45.13 ms | 44.35 ms | 45.05 ms | 71.80 ms | 0.627 (0.584–0.701) |

These are whole-process wall medians on Windows x64, Ryzen 9 7900X, logical CPU 10, with four warmups. The fixed-bound benchmark uses the C++ standard distribution. To repeat the run, use `--cases random-shared-sequence random-shared --cpu 10 --warmup 4 --runs 90`, with the starting SDK as `--before`, the sampler-only SDK as `--baseline` and the updated SDK as `--bolt`. [Raw timings, source hashes and compiler fingerprints](../results/stdlib-mixed-loop-windows-x64.json)

A separate 45-round run of the unchanged binaries measured process cycles per draw. Mixed-bound medians were 21.50 for starting Bolt, 19.65 for updated Bolt and 22.90 for C++. Fixed-bound medians were 8.92, 9.01 and 11.63 respectively. The fixed-bound paired interval for updated versus starting Bolt included parity (0.957–1.057). [Raw process cycle measurements](../results/stdlib-mixed-loop-cycles-windows-x64.json)

The 20-round per-bound diagnostic stores each draw in a reusable buffer and checks the output outside the timer. The most expensive isolated bound, `2^63 + 1`, improved from 23.61 to 23.11 ms over four million draws. The buffered mixed diagnostic went from 9.98 to 10.21 ms, so the mixed speedup depends on the surrounding loop. [Raw per-bound samples and checksums](../results/stdlib-mixed-loop-profile-windows-x64.json)
