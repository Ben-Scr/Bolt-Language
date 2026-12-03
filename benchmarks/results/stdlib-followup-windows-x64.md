# Bolt standard library performance follow-up on Windows x64

The December 3 comparison reran this SDK alongside its successor on the same inputs and includes paired intervals for all 37 C++ workloads. [December 3 measurements](stdlib-dec03-windows-x64.md)

The updated Bolt SDK had lower whole-process median times than Clang C11 in **27 of 38** regular workloads and lower times than Clang C++20 in **14 of 37** library workloads. The SDK from `d540d80` was faster than the same controls in 23 and 15 workloads respectively in these runs.

Release builds now batch eligible numeric queue operations and can reuse a decoded view of an unmodified string within an indexing loop. Decimal parsing handles common scales with integer arithmetic and retains the existing fallback for difficult rounding cases. Thread creation uses the identity returned by the OS, which removes a wait between the parent and the new worker. The standalone runtime also reuses storage from a released array snapshot while preserving independent storage for live arrays.

## Regular C workloads

| Workload | Previous Bolt (ms) | Updated Bolt (ms) | Control (ms) |
|---|---:|---:|---:|
| `float-parse` | 663.01 | 128.83 | 158.10 |
| `queue-worklist` | 28.01 | 17.39 | 19.89 |
| `queue-worklist-long` | 226.22 | 67.50 | 141.85 |
| `string-concat` | 113.92 | 82.00 | 20.26 |
| `string-equality` | 26.13 | 26.99 | 26.49 |
| `struct-buffer` | 16.91 | 17.77 | 16.11 |

The paired 95% bootstrap intervals favored Bolt in 18 cases and C in 2. The other 18 intervals included parity. Both implementations met the suite’s 200 ms threshold in 4 workloads. Higher Bolt medians occurred in `buffer-record-add`, `buffer-truncate`, `list-fill-clear`, `pointers`, `string-concat`, `string-equality`, `struct-buffer`, `struct-zero`, `text-encoding`, `utf8-index`, `utf8-index-long`. [All 38 workloads, build flags, samples and intervals](stdlib-followup-c-windows-x64.json)

## C++ library workloads

| Workload | Previous Bolt (ms) | Updated Bolt (ms) | Control (ms) |
|---|---:|---:|---:|
| `atomic-add-load` | 31.86 | 32.99 | 29.02 |
| `float-parse` | 925.36 | 182.15 | 161.37 |
| `math-spectral-decibels` | 78.48 | 67.81 | 31.40 |
| `path-components` | 295.32 | 267.15 | 28.60 |
| `thread-join` | 133.85 | 113.02 | 101.91 |
| `string-search` | 217.35 | 166.17 | 96.06 |
| `read-text` | 49.11 | 49.74 | 66.29 |
| `text-stream` | 36.15 | 31.86 | 28.90 |
| `print-lines` | 700.52 | 697.56 | 49.34 |
| `print-lines-flush` | 653.89 | 701.43 | 689.50 |
| `print-lines-buffered` | 27.34 | 29.16 | 46.35 |

Higher Bolt medians occurred in `atomic-add-load`, `directory`, `float-parse`, `integer-format`, `latin1-roundtrip`, `list-search`, `math-atan`, `math-exp`, `math-log-exp`, `math-spectral-decibels`, `math-sqrt`, `math-trig`, `memory-stream`, `path-components`, `print-lines`, `print-lines-flush`, `random-shared-fill`, `span-slice`, `string-replace`, `string-search`, `text-stream`, `thread-join`, `write-text`. Bolt’s atomic addition checks for overflow, and its substring search returns Unicode scalar positions. The immediate-output and buffered-output fixtures show the cost of different output visibility guarantees. [All 37 workloads and output checks](stdlib-followup-cpp-windows-x64.json)

Dictionary lookup, list materialization, list search and text-file writing had the largest median slowdowns relative to the previous Bolt in the nine-round run. In a separate 21-round repeat on logical CPU 14, the paired 95% intervals for all four previous-to-updated comparisons included parity. Text-file writing took 138.76 ms before and 139.70 ms after, with C++ at 135.67 ms. [Repeat measurements](stdlib-followup-repeat-windows-x64.json)

## Explicit standalone mode

| Workload | Previous Bolt (ms) | Updated Bolt (ms) | Control (ms) |
|---|---:|---:|---:|
| `integer-format` | 255.24 | 150.27 | 77.10 |
| `latin1-roundtrip` | 82.81 | 51.36 | 24.53 |
| `text-stream` | 120.96 | 104.58 | 39.69 |
| `read-text` | 83.91 | 57.37 | 95.84 |
| `path-components` | 242.89 | 109.44 | 31.96 |

These five programs used `--no-runtime`. The 37-workload C++ comparison used Bolt’s default Release compilation path, which selects standalone code automatically for eligible programs. [Standalone samples and executable fingerprints](stdlib-followup-standalone-windows-x64.json)

## Hashing

On a separate sustained run of the 32 KiB hash fixture, SHA-256 fell from 373.07 to 332.67 ms. C calling Windows BCrypt took 51.74 ms. SHA-512 fell from 380.00 to 235.18 ms, with BCrypt at 139.82 ms. The shipped code hashes whole blocks directly from the input and allocates only the padding tail. The raw `provider` samples describe an experimental BCrypt-backed Bolt implementation. [Portable and BCrypt measurements](stdlib-followup-sha-windows-x64.json)

## Measurement conditions

The host was a Ryzen 9 7900X running Windows x64. Both suites used LLVM Release for Bolt and Clang 23.1.2 at `-O3 -DNDEBUG` for the controls. The C suite disabled floating-point contraction on the C side, pinned the run to logical CPU 18, and used two warmups and 15 measured rounds. The C++ comparisons pinned measured programs to CPU 16 for default builds and CPU 12 for standalone, with two warmups and nine measured rounds. Implementations were interleaved within each workload. Times include process startup and output. Builds and tests elsewhere on the host continued during measurement. All fixtures passed their output or file checks.

## Verification

The Windows x64 shipping build passed all 73 CTest suites, including 259 native compatibility cases and 1,295 direct-backend checks. Ubuntu x64 passed all 75 registered suites across the full run and targeted reruns. After the final file-reading change, the rebuilt Ubuntu binary passed all eight affected suites and 12 focused checks. All 23 VS Code extension tests passed. The packaged Windows executable matched the benchmarked compiler by SHA-256 and passed standalone SHA-2 padding and malformed-text checks.
