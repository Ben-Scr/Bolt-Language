# Bolt compile time and native runtime against C on Windows x64

Across 37 native workloads, the sum of Bolt’s median compile-and-link times fell **8.4%**, and the sum of its median executable runtimes fell **25.2%**. The median of the 37 after/before runtime ratios was **0.9936**, or **0.6% less time**. The two long integer list searches accounted for 1.304 s of the 1.490 s drop in the runtime sum. Across the 35 pre-existing workloads, runtime fell **23.3%**. The full Bolt build sum was **2.39×** the Clang C build sum. The Bolt runtime sum was **30.0% lower** than the regular C implementations. [Raw measurements for all 37 workloads](compiler-runtime-c-windows-x64.json)

| Workloads | Metric | Bolt before (s) | Bolt after (s) | C (s) | Bolt time change | After / C time |
|---|---|---:|---:|---:|---:|---:|
| All 37 | Compile and link | 16.260 | 14.891 | 6.240 | −8.42% | 2.39× |
| All 37 | Execute | 5.904 | 4.414 | 6.305 | −25.24% | 0.70× |
| Original 35 | Compile and link | 15.563 | 14.303 | 5.917 | −8.09% | 2.42× |
| Original 35 | Execute | 5.582 | 4.281 | 6.273 | −23.32% | 0.68× |

Each total adds one unrounded case median from the report for each workload. A long-running workload contributes more to the total. Each build configuration had one warm-up and five measured fresh builds, and each executable had two warm-ups and 15 measured runs. The runner shuffled configuration order within each case. These sums describe this workload mix on one machine. The short builds, process startup and other work on the host limit interpretation of small differences.

Compile medians fell on 30 of 37 workloads. Giving each workload equal weight, the median of the 37 after/before compile-time ratios was **0.947**, or **5.3% less time**. Build times on this shared host fluctuated considerably. The five baseline builds of `dictionary-string-long` ranged from 593 to 2,462 ms, and the C builds ranged from 140 to 1,850 ms. This case contributed 1.098 s of the observed 1.369 s decrease in the full build sum.

`float-parse` remains the largest elapsed-time gap in favor of C, at 1,052 ms for Bolt and 157 ms for C. The regular C `dictionary-string-long` took 857 ms compared with 165 ms for Bolt, and the regular C `memory-long` took 751 ms compared with 232 ms for Bolt. The C implementation matters in each comparison.

## Runtime changes

- **Integer list searches.** The standalone runtime loads the element count and copies the needle at its exact width once. It checks groups of eight and resolves matches in index order, including the final partial group. The generic x64 build emitted SSE2 packed compares for 8-, 16- and 32-bit elements and unrolled scalar comparisons for 64-bit elements. The 32-bit search workload fell from 988.29 to 222.91 ms and the 64-bit workload from 1,183.78 to 645.44 ms. Direct runtime-free tests covered duplicates, tails, 64-bit values that differ in one half and an unaligned needle. [Standalone implementation](../../stdlib/System/StandaloneCore.bolt) · [32-bit workload](../performance/cases/list-search.bolt) · [64-bit workload](../performance/cases/list-search-u64.bolt)

- **Hex and Base64.** Encoding fills an array sized for the output and constructs the result string once. Base64 decoding compacts ASCII whitespace in a character array. The codec workload varies length and input across 18 passes, covers all padding lengths and hashes all encoded and decoded bytes. Its median fell from 85.13 to 11.61 ms. The C reference used heap buffers and took 10.35 ms. [Encoding implementation](../../stdlib/System/Text/Encoding.bolt) · [Bolt workload](../performance/cases/text-encoding.bolt) · [C workload](../performance/cases/text-encoding.c)
- **String concatenation.** The native compiler borrows an existing string when evaluating the right operand cannot change it. It snapshots the left operand before an effectful right operand or a formatter call, and transfers a fresh `+=` result to its local destination. The generated `string-concat` loop dropped four `br_text` and two `br_copy` calls per iteration and performs one transfer. The workload constructs 500,000 path names and reads a data-dependent byte from each. Its median fell from 236.91 to 122.02 ms. The C reference writes the same bytes directly into a fixed-size stack buffer and took 21.18 ms. [Bolt workload](../performance/cases/string-concat.bolt) · [C workload](../performance/cases/string-concat.c)

## Workload medians

All entries are milliseconds. Five C/Bolt runtime pairs met the suite's 200 ms minimum median for both executables. These were `arithmetic`, `list-search-long`, `list-search-u64`, `memory-long` and `utf8-index-long`. Treat small differences in the other workloads as descriptive measurements. [Per-run samples, orders, compiler commands and checksums](compiler-runtime-c-windows-x64.json)

| Workload | Build before | Build after | Build C | Run before | Run after | Run C |
|---|---:|---:|---:|---:|---:|---:|
| `arithmetic` | 247.52 | 234.94 | 156.17 | 398.62 | 399.21 | 418.60 |
| `buffer` | 247.91 | 209.18 | 133.39 | 13.76 | 13.27 | 14.63 |
| `buffer-long` | 311.75 | 234.77 | 160.69 | 13.07 | 11.94 | 277.49 |
| `buffer-record-add` | 237.84 | 218.59 | 123.28 | 5.48 | 5.44 | 5.68 |
| `buffer-record-add-long` | 235.89 | 213.28 | 123.42 | 5.46 | 5.74 | 7.24 |
| `buffer-truncate` | 288.40 | 289.80 | 186.16 | 15.67 | 14.79 | 15.12 |
| `buffer-truncate-long` | 255.96 | 247.91 | 169.38 | 144.06 | 142.80 | 144.11 |
| `dictionary-string` | 599.79 | 567.89 | 141.56 | 18.64 | 18.97 | 39.97 |
| `dictionary-string-long` | 2089.56 | 991.45 | 165.40 | 165.64 | 165.50 | 857.00 |
| `float-parse` | 352.26 | 338.56 | 157.68 | 1026.04 | 1051.93 | 156.55 |
| `fp-integrate` | 242.57 | 210.11 | 125.35 | 155.21 | 154.89 | 154.52 |
| `indirect-array` | 248.85 | 218.78 | 132.36 | 132.03 | 131.31 | 138.49 |
| `list-edit` | 571.05 | 509.98 | 126.02 | 15.15 | 12.72 | 26.87 |
| `list-edit-long` | 627.83 | 702.21 | 177.65 | 51.23 | 51.84 | 208.14 |
| `list-fill-clear` | 541.25 | 512.04 | 143.47 | 6.39 | 6.09 | 7.48 |
| `list-materialized` | 688.15 | 607.61 | 191.74 | 15.94 | 18.75 | 12.28 |
| `list-search` | 526.33 | 555.15 | 142.58 | 11.18 | 7.26 | 9.25 |
| `list-search-long` | 556.56 | 524.27 | 146.71 | 988.29 | 222.91 | 741.79 |
| `list-search-u64` | 855.75 | 1205.15 | 198.83 | 1183.78 | 645.44 | 675.71 |
| `memory` | 254.71 | 246.50 | 154.93 | 40.16 | 39.95 | 103.69 |
| `memory-long` | 259.96 | 258.66 | 151.19 | 233.40 | 231.91 | 751.00 |
| `pointers` | 250.96 | 246.39 | 131.59 | 103.39 | 101.52 | 102.44 |
| `queue-worklist` | 683.08 | 563.74 | 165.32 | 19.84 | 19.31 | 16.74 |
| `queue-worklist-long` | 632.04 | 587.72 | 165.53 | 198.81 | 198.15 | 134.07 |
| `string-affixes` | 300.79 | 291.41 | 149.62 | 8.59 | 10.38 | 8.40 |
| `string-concat` | 333.44 | 275.85 | 164.38 | 236.91 | 122.02 | 21.18 |
| `string-equality` | 257.53 | 235.38 | 134.56 | 27.92 | 28.58 | 28.08 |
| `struct-buffer` | 281.65 | 280.56 | 147.26 | 21.83 | 22.92 | 24.46 |
| `struct-copy-small` | 276.03 | 280.33 | 172.09 | 6.88 | 6.87 | 6.72 |
| `struct-copy-wide` | 277.88 | 258.62 | 158.44 | 12.98 | 12.77 | 12.25 |
| `struct-values` | 371.11 | 441.65 | 314.66 | 123.35 | 131.49 | 117.94 |
| `struct-zero` | 307.32 | 293.02 | 170.51 | 147.09 | 143.01 | 143.78 |
| `text-encoding` | 363.94 | 312.01 | 158.92 | 85.13 | 11.61 | 10.35 |
| `utf8-index` | 234.40 | 232.91 | 139.19 | 6.29 | 6.16 | 6.03 |
| `utf8-index-long` | 275.82 | 249.31 | 184.10 | 207.06 | 207.94 | 207.00 |
| `utf8-roundtrip` | 243.66 | 230.84 | 129.54 | 6.20 | 10.83 | 25.10 |
| `utf8-roundtrip-long` | 930.52 | 1014.34 | 546.77 | 52.80 | 27.97 | 674.47 |

## Focused confirmation and specialized C programs

This separate run used three measured builds per configuration and 21 measured executions after the same warm-ups. The codec and concatenation cases repeat the regular implementations. The five other rows pair the same Bolt programs with C implementations that use more information or a different data structure. All entries are milliseconds. [Focused raw samples and paired intervals](compiler-runtime-c-controls-windows-x64.json)

| Workload | Build before | Build after | Build C | Run before | Run after | Run C |
|---|---:|---:|---:|---:|---:|---:|
| `text-encoding` | 398.50 | 428.15 | 204.73 | 86.39 | 13.30 | 12.72 |
| `string-concat` | 279.47 | 653.13 | 149.08 | 226.54 | 112.99 | 22.26 |
| `list-search-long-simd-unroll4` | 609.05 | 540.32 | 167.50 | 744.95 | 174.13 | 133.89 |
| `memory-long-prefix` | 272.90 | 279.39 | 161.72 | 249.16 | 252.48 | 436.78 |
| `dictionary-string-long-cached` | 640.15 | 569.17 | 162.65 | 158.70 | 161.23 | 263.32 |
| `buffer-long-fused-unroll8` | 250.68 | 238.86 | 126.78 | 8.96 | 10.43 | 28.92 |
| `queue-worklist-long-ring` | 647.29 | 559.65 | 142.77 | 201.41 | 203.03 | 83.12 |

The optimized codec took 13.30 ms and C took 12.72 ms. Their paired 95% bootstrap interval for Bolt/C time was 0.91–1.19. Concatenation took 112.99 ms against 22.26 ms for the fixed C buffer. The four-vector SSE2 implementation searched the 32-bit list in 133.89 ms, compared with 174.13 ms for optimized Bolt. These figures include process startup. The 64-bit regular comparison used Clang's generic x86-64 target.

The other C controls compare only the last byte because the preceding bytes are known to match, cache dictionary-key hashes, fuse buffer creation and consumption, or use a ring queue. The C ring queue took 83.12 ms compared with 203.03 ms for Bolt. Bolt finished sooner on the prefix, cached-hash and fused-buffer controls. These measurements cover the selected alternatives and are reported separately from the regular suite totals.

## Front-end checks

On native hosts, uncached compilations parse 128 embedded standard-library files in up to four batches and merge their syntax trees in source order. Cached hosts and Web builds use serial parsing. Generic-body visibility checks reuse one set of visible names and remove names introduced by each scope when leaving it. The checks covered all 46 visibility and 18 preprocessor CLI groups, plus compiler-host cache reuse, rollback and concurrency. [Standard-library parsing](../../src/StandardLibrary.cpp) · [Generic type resolution](../../src/semantic/TypeResolution.cpp)

Each sample starts a fresh compiler process and measures `bolt check --release --no-timings` through successful exit. The small arithmetic program has 524 source bytes. The generated generic class has 64 fields, 64 methods and 4,096 field additions in 114,867 source bytes. One warm-up pair precedes 15 measured pairs in alternating order. The intervals use 4,000 paired bootstrap resamples. [Front-end measurements](compiler-check-windows-x64.json)

| Input | Bolt before (ms) | Bolt after (ms) | Time saved | 95% interval for time saved |
|---|---:|---:|---:|---:|
| Arithmetic | 93.67 | 70.20 | 25.1% | 21.9–28.6% |
| Generic class | 139.12 | 98.13 | 29.5% | 26.1–29.9% |

## Measurement conditions

The comparison ran on 26 November 2026 on Windows 11 x64, on an AMD Ryzen 9 7900X with the runner and its children restricted to logical CPUs 12–23. Both Bolt SDKs were built in Release with Visual Studio 2022 and MSVC 14.44. Bolt used its LLVM 23.1.2 Release AOT backend for generic x86-64. Clang 23.1.2 compiled the C11 programs with `-O3 -DNDEBUG -ffp-contract=off`. Both used LLD 23.1.2. The SDK and program fingerprints are in the raw measurements. Performance of the JIT, interpreter, Debug edit cycle and other target platforms requires separate measurements.

Full builds start a compiler process in a fresh source and output directory. Timing includes optimization, native code generation, linking and the compiler's normal artifact handling. Builds share the machine's filesystem cache. Each runtime sample starts the finished executable and includes process startup, computation and output. The runner checks its exit code and complete output against the fixture's expected answer.

The two benchmark SDKs share a fixed source snapshot, with the performance changes applied to the second build. The workspace compiler also includes edits made concurrently in the working tree. The optimized benchmark SDK and the integrated workspace SDK each passed 251 regression cases in both Fast JIT and LLVM Release AOT, for 502 checks per SDK.

## Reproduction

From the workspace root in an x64 Visual Studio Developer PowerShell, with the two matching SDKs at the paths shown, run

```powershell
$before = 'build/performance-comparison/before/bin/bolt.exe'
$after = 'build/performance-comparison/after/bin/bolt.exe'
$clang = 'C:/Program Files/LLVM/bin/clang.exe'
$env:BOLT_LINKER = 'C:/Program Files/LLVM/bin/lld-link.exe'
$env:BOLT_LLVM_LIBRARY = 'C:/Program Files/LLVM/bin/LLVM-C.dll'
$results = 'benchmarks/results'
(Get-Process -Id $PID).ProcessorAffinity = [IntPtr]0xFFF000
python benchmarks/performance/suite.py --regular --cc $clang --cflag=-ffp-contract=off --cflag=-fuse-ld=lld --before $before --bolt $after --build-runs 5 --warmup 2 --runs 15 --seed 261126 --json "$results/compiler-runtime-c-windows-x64.json"
python benchmarks/performance/suite.py --cases text-encoding string-concat list-search-long-simd-unroll4 memory-long-prefix dictionary-string-long-cached buffer-long-fused-unroll8 queue-worklist-long-ring --cc $clang --cflag=-ffp-contract=off --cflag=-fuse-ld=lld --before $before --bolt $after --build-runs 3 --warmup 2 --runs 21 --seed 261127 --json "$results/compiler-runtime-c-controls-windows-x64.json"
python benchmarks/performance/compiler_check.py --before $before --bolt $after --warmup 1 --runs 15 --json "$results/compiler-check-windows-x64.json"
```

## Follow-up on 2 December 2026

The decimal parser now extracts up to 16 quotient bits per pass through its multi-precision integers. It keeps the exact remainder for final rounding. On the existing million-iteration `float-parse` benchmark, the median executable time across 21 runs fell from **625.3 to 506.5 ms** (19.0%). Clang C took **146.8 ms**. All three produced the same checksum. Median full compile-and-link time across seven builds was 304.2 ms before, 305.4 ms after and 112.5 ms for C. These measurements use the December source baseline and cover this workload only. [Build and runtime samples](decimal-runtime-windows-x64.json)

The compiler also splits its embedded standard library into contiguous batches by source size. Across 25 paired fresh checks, the small program fell from 61.0 to 59.9 ms and the generic-heavy program from 87.2 to 85.1 ms. The latter's paired 95% interval includes an unchanged result. [Compiler check samples](decimal-compiler-check-windows-x64.json)


## Numeric input and expression parsing, 2 December 2026

On the existing million-iteration float/double workload, standalone Release executables took **45–50% less time** in two benchmark runs. Standalone float, integer and Boolean conversions now scan the UTF-8 bytes held by the original string. The decimal parser accumulates short coefficients during its first scan and uses a binary64 approximation for normal binary32 values when it can establish the rounded result. Values within 32 binary64 ulps of a binary32 midpoint take the exact path. [Numeric conversions](../../stdlib/System/NumericParsing.bolt) · [Decimal parser](../../stdlib/System/DecimalParsing.bolt)

| LLVM Release executable | Run | Before (ms) | After (ms) | Clang C (ms) | Bolt time saved |
|---|---|---:|---:|---:|---:|
| Default | First | 1,333.3 | 1,281.4 | 548.7 | 3.9% |
| Default | Repeat | 537.1 | 480.1 | 154.5 | 10.6% |
| Standalone (`--no-runtime`) | First | 528.9 | 262.9 | 206.5 | 50.3% |
| Standalone (`--no-runtime`) | Repeat | 1,146.5 | 631.0 | 458.0 | 45.0% |

These are medians of 21 and 15 checksum-verified executions, respectively. The two Release SDKs shared a fixed source snapshot and compiler settings. Host load varied substantially between runs. Compare times within a row. A paired bootstrap interval included an unchanged runtime for the first default run. Both standalone intervals and the default repeat showed a reduction. [Default samples](numeric-input-runtime-windows-x64.json) · [Default repeat](numeric-input-runtime-repeat-windows-x64.json) · [Standalone samples](numeric-input-standalone-windows-x64.json) · [Standalone repeat](numeric-input-standalone-repeat-windows-x64.json)

The compiler now consumes expected punctuation directly and determines operator precedence once per parsed operator. The repeat measured 70.2 to 70.8 ms for a small compiler check, 96.3 to 96.2 ms for the generic-heavy check, and 361.1 to 359.7 ms to compile and link the default executable. Neither front-end experiment established a compile-time gain. [Compiler checks](numeric-input-compiler-windows-x64.json) · [Compiler check repeat](numeric-input-compiler-repeat-windows-x64.json)

An independent integer-rational reference checked both floating-point formats on 9,922 decimal inputs. It covered all normal binary32 exponents, ties and values on either side, subnormals, range errors and long decimal strings. The integrated workspace SDK passed 502 Fast JIT and LLVM Release AOT checks, all 18 conditional-compilation groups and the numeric regression fixture through the C++ backend. The frozen measurement SDKs include an intermediate console change that prevented interpreted console calls during testing. The workspace SDK includes the subsequent console fix.
