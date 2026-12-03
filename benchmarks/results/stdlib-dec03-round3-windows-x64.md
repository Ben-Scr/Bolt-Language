# Bolt standard library performance on Windows x64, December 3, 2026

Bolt won 22 of 37 C++ workloads and 27 of 38 regular C workloads on median elapsed time. The previous Windows SDK (`7671645`), measured alongside this build, won 24 and 30 respectively. The earlier published run recorded 22 and 27. [Previous report](stdlib-dec03-next-windows-x64.md)

## Read-text regression

Two interleaved comparisons used the same compiler binaries and workloads. Each checked the expected result of 37761024. Intervals below compare medians of matched rounds. A ratio below one favors this release.

| Run | Rounds | Older Bolt a870d69 (ms) | Prior Bolt 7671645 (ms) | Updated Bolt (ms) | C++ (ms) | Updated / older (95% interval) | Updated / prior (95% interval) |
|---|---:|---:|---:|---:|---:|---:|---:|
| Focused I/O | 21 | 64.78 | 101.88 | 72.19 | 116.77 | 1.114 (0.827–1.195) | 0.709 (0.599–0.814) |
| Final repeat | 41 | 44.89 | 70.98 | 44.77 | 81.68 | 0.997 (0.887–1.078) | 0.631 (0.563–0.676) |

The final repeat cut median wall time by 36.9% versus the immediate prior SDK. Both intervals against the older SDK included parity. Median process CPU time in the final repeat fell from 46.88 to 31.25 ms.

[Focused I/O samples](stdlib-dec03-round3-io-focused-windows-x64.json) · [Final read-text samples](stdlib-dec03-round3-regressions-windows-x64.json)

## Coverage of earlier losses

**C++.** Of the 15 losses in the preceding published report, 1 now favors Bolt (`math-trig`). The control still led for `atomic-add-load`, `math-atan`, `math-exp`, `math-log-exp`, `math-spectral-decibels`, `math-sqrt`, `path-components`, `print-lines`, `random-shared-fill`, `small-text`, `span-slice`, `text-stream`, `thread-join`, `write-text`. Previously winning cases where the control led in this repeat were `directory`.

**C.** Of the 11 losses in the preceding published report, 3 now favor Bolt (`buffer-record-add`, `struct-values`, `utf8-index-long`). The control still led for `buffer-truncate`, `string-affixes`, `string-concat`, `struct-buffer`, `struct-copy-small`, `struct-copy-wide`, `text-encoding`, `utf8-index`. Previously winning cases where the control led in this repeat were `fp-integrate`, `list-materialized`, `pointers`.

## Changes

File reads return validated UTF-8 directly for files without a byte-order mark. The hosted file reader shares its size check and buffer reservation, and each thread can reuse one released 64 KiB to 1 MiB heap string block. Line reads accumulate bytes in bounded chunks. File writes borrow the stream for synchronous output. Standalone path operations reuse validation until a writable pointer escapes.

Short string joins and appends use bounded word copies. ASCII character arrays use a widening copy, and Base64 decoding handles unpadded quartets together. Windows console integer formatting emits four-digit groups for large magnitudes while preserving per-line output.

Native lowering reuses array data and length when constructing a span from a stable array. It also simplifies conditional integer updates, guarded affine remainder calculations and proven finite math expressions. Thread completions keep captured argument and descriptor pointer tables in the same allocation.

## Measurement

Windows x64, AMD Ryzen 9 7900X, 24 logical CPUs. Compiler SHA-256 `a7d015809d7e2f0ec68871f8957e6f1aa9c59988b5e1f886a16c9b40547aeef8`. The two primary suites used 15 interleaved rounds per implementation, two warmups and separate logical CPUs (C++ 16, C 18). The focused I/O runs used CPU 14. The C and C++ controls used Clang 23.1.2 with `-O3 -DNDEBUG`, with `-ffp-contract=off` for C. The C command omitted an explicit AVX2 target flag, so the control named list-search-long-avx2 uses its portable fallback. Each comparison used its existing output or file-content oracle.

Whole-process timings include startup and I/O. The focused comparisons and secondary C suites ran during verification. The final primary suites followed the Windows and Ubuntu verification runs. Independent development jobs still shared the machine. Near-tie counts can change with machine load. The C++ suite includes separate immediate, flushed, and buffered output cases.

## C++ standard library workloads

The prior SDK beat the control on median time in 24/37 cases. The updated SDK won 22/37. Paired 95% bootstrap intervals favored Bolt in 15, favored the control in 8, and included parity in 14. [Raw samples, build commands and hashes](stdlib-dec03-round3-cpp-windows-x64.json)

Against the prior SDK, paired 95% intervals showed a speedup in 2 cases, a slowdown in 1, and overlapped parity in 34.

Cases slower than the immediate prior SDK by paired 95% interval were `math-atan`.

| Workload | Prior Bolt (ms) | Updated Bolt (ms) | Control (ms) | Bolt / control (95% interval) |
|---|---:|---:|---:|---:|
| `atomic-add-load` | 25.39 | 24.58 | 23.65 | 1.04 (0.98–1.20) |
| `clock-monotonic` | 103.27 | 103.61 | 113.74 | 0.91 (0.89–0.95) |
| `dictionary-string` | 10.59 | 10.59 | 27.22 | 0.39 (0.37–0.45) |
| `directory` | 81.00 | 88.08 | 71.39 | 1.23 (1.07–1.33) |
| `file-stream` | 157.17 | 154.74 | 169.21 | 0.91 (0.79–1.00) |
| `float-parse` | 107.73 | 107.82 | 117.57 | 0.92 (0.91–0.93) |
| `integer-format` | 59.01 | 60.41 | 60.52 | 1.00 (0.96–1.02) |
| `latin1-roundtrip` | 15.35 | 15.98 | 16.48 | 0.97 (0.85–1.08) |
| `list-edit` | 9.23 | 8.19 | 21.10 | 0.39 (0.38–0.42) |
| `list-materialized` | 10.90 | 10.09 | 10.94 | 0.92 (0.77–1.16) |
| `list-search` | 11.93 | 11.85 | 12.40 | 0.96 (0.77–1.01) |
| `math-atan` | 21.55 | 23.20 | 22.49 | 1.03 (0.97–1.10) |
| `math-exp` | 20.95 | 21.71 | 20.99 | 1.03 (0.97–1.08) |
| `math-log-exp` | 34.40 | 34.00 | 32.42 | 1.05 (1.01–1.10) |
| `math-spectral-decibels` | 33.65 | 32.28 | 30.28 | 1.07 (1.02–1.10) |
| `math-sqrt` | 79.36 | 77.10 | 76.99 | 1.00 (0.94–1.13) |
| `math-trig` | 104.87 | 85.09 | 86.62 | 0.98 (0.81–1.23) |
| `memory` | 40.63 | 40.04 | 106.30 | 0.38 (0.36–0.40) |
| `memory-stream` | 47.50 | 46.87 | 219.14 | 0.21 (0.21–0.22) |
| `path-components` | 50.92 | 42.96 | 22.37 | 1.92 (1.80–2.14) |
| `print-lines` | 612.70 | 601.92 | 42.97 | 14.01 (13.39–14.87) |
| `print-lines-buffered` | 22.82 | 21.59 | 41.09 | 0.53 (0.50–0.57) |
| `print-lines-flush` | 598.12 | 593.53 | 602.20 | 0.99 (0.96–1.01) |
| `queue-worklist` | 10.42 | 9.56 | 23.45 | 0.41 (0.38–0.50) |
| `random-owned` | 39.22 | 40.24 | 50.64 | 0.79 (0.60–0.86) |
| `random-shared` | 37.44 | 36.02 | 49.47 | 0.73 (0.65–0.83) |
| `random-shared-fill` | 44.65 | 48.14 | 41.82 | 1.15 (1.05–1.29) |
| `random-shared-sequence` | 31.35 | 35.59 | 38.54 | 0.92 (0.56–1.92) |
| `read-text` | 64.30 | 37.77 | 68.18 | 0.55 (0.53–0.66) |
| `set-snapshot` | 42.42 | 43.66 | 113.41 | 0.38 (0.36–0.40) |
| `small-text` | 255.58 | 255.75 | 248.82 | 1.03 (1.00–1.05) |
| `span-slice` | 34.19 | 34.89 | 31.05 | 1.12 (1.07–1.17) |
| `string-replace` | 44.57 | 43.64 | 50.55 | 0.86 (0.81–0.91) |
| `string-search` | 89.65 | 87.66 | 94.66 | 0.93 (0.92–0.96) |
| `text-stream` | 23.46 | 25.75 | 23.24 | 1.11 (0.97–1.33) |
| `thread-join` | 101.85 | 104.52 | 93.68 | 1.12 (1.09–1.16) |
| `write-text` | 147.50 | 210.80 | 152.05 | 1.39 (0.91–4.56) |

## Regular C workloads

The prior SDK beat the control on median time in 30/38 cases. The updated SDK won 27/38. Paired 95% bootstrap intervals favored Bolt in 19, favored the control in 2, and included parity in 17. [Raw samples, build commands and hashes](stdlib-dec03-round3-c-windows-x64.json)

Against the prior SDK, paired 95% intervals showed a speedup in 5 cases, a slowdown in 0, and overlapped parity in 33.

| Workload | Prior Bolt (ms) | Updated Bolt (ms) | Control (ms) | Bolt / control (95% interval) |
|---|---:|---:|---:|---:|
| `arithmetic` | 393.45 | 394.92 | 412.36 | 0.96 (0.95–0.97) |
| `buffer` | 11.28 | 10.56 | 11.48 | 0.92 (0.82–1.03) |
| `buffer-long` | 12.57 | 12.39 | 276.74 | 0.04 (0.04–0.05) |
| `buffer-record-add` | 6.52 | 6.19 | 7.43 | 0.83 (0.74–1.04) |
| `buffer-record-add-long` | 5.73 | 5.28 | 7.10 | 0.74 (0.72–0.80) |
| `buffer-truncate` | 21.06 | 21.68 | 21.11 | 1.03 (0.75–1.09) |
| `buffer-truncate-long` | 173.94 | 174.94 | 177.04 | 0.99 (0.93–1.01) |
| `dictionary-string` | 18.67 | 18.03 | 40.53 | 0.44 (0.40–0.46) |
| `dictionary-string-long` | 169.68 | 166.45 | 828.89 | 0.20 (0.20–0.20) |
| `float-parse` | 109.25 | 108.67 | 153.61 | 0.71 (0.70–0.71) |
| `fp-integrate` | 155.01 | 155.48 | 154.39 | 1.01 (0.99–1.03) |
| `indirect-array` | 136.36 | 134.05 | 141.82 | 0.95 (0.92–0.97) |
| `list-edit` | 8.81 | 9.40 | 20.95 | 0.45 (0.39–0.47) |
| `list-edit-long` | 48.35 | 47.46 | 185.53 | 0.26 (0.25–0.26) |
| `list-fill-clear` | 4.72 | 4.94 | 5.69 | 0.87 (0.69–1.22) |
| `list-materialized` | 9.62 | 9.79 | 9.76 | 1.00 (0.87–1.11) |
| `list-search` | 7.21 | 6.94 | 9.98 | 0.70 (0.68–0.74) |
| `list-search-long` | 129.59 | 132.02 | 474.44 | 0.28 (0.27–0.28) |
| `list-search-u64` | 594.17 | 519.41 | 698.98 | 0.74 (0.57–1.17) |
| `memory` | 37.40 | 36.91 | 100.28 | 0.37 (0.35–0.38) |
| `memory-long` | 234.94 | 234.28 | 752.81 | 0.31 (0.31–0.31) |
| `pointers` | 95.67 | 95.25 | 94.50 | 1.01 (0.99–1.03) |
| `queue-worklist` | 10.06 | 9.42 | 14.79 | 0.64 (0.56–0.86) |
| `queue-worklist-long` | 58.22 | 57.23 | 126.91 | 0.45 (0.44–0.48) |
| `span-copy` | 26.20 | 24.80 | 115.77 | 0.21 (0.19–0.23) |
| `string-affixes` | 7.61 | 8.15 | 7.11 | 1.15 (1.06–1.26) |
| `string-concat` | 30.15 | 22.45 | 15.29 | 1.47 (1.33–1.75) |
| `string-equality` | 21.85 | 21.27 | 21.95 | 0.97 (0.96–1.01) |
| `struct-buffer` | 17.61 | 17.70 | 17.39 | 1.02 (0.92–1.23) |
| `struct-copy-small` | 6.61 | 6.84 | 6.05 | 1.13 (0.94–1.22) |
| `struct-copy-wide` | 7.77 | 8.00 | 7.90 | 1.01 (0.96–1.10) |
| `struct-values` | 85.54 | 86.40 | 86.69 | 1.00 (0.98–1.02) |
| `struct-zero` | 147.67 | 145.03 | 146.68 | 0.99 (0.96–1.02) |
| `text-encoding` | 11.05 | 11.09 | 10.01 | 1.11 (0.85–1.21) |
| `utf8-index` | 9.89 | 10.92 | 10.62 | 1.03 (0.84–1.15) |
| `utf8-index-long` | 198.65 | 150.46 | 199.03 | 0.76 (0.74–0.77) |
| `utf8-roundtrip` | 6.03 | 5.57 | 23.79 | 0.23 (0.22–0.36) |
| `utf8-roundtrip-long` | 12.70 | 13.22 | 327.76 | 0.04 (0.03–0.04) |

## Tuned C controls

The prior SDK beat the control on median time in 14/16 cases. The updated SDK won 14/16. Paired 95% bootstrap intervals favored Bolt in 10, favored the control in 0, and included parity in 6. [Raw samples, build commands and hashes](stdlib-dec03-round3-tuned-c-windows-x64.json)

Against the prior SDK, paired 95% intervals showed a speedup in 0 cases, a slowdown in 0, and overlapped parity in 16.

| Workload | Prior Bolt (ms) | Updated Bolt (ms) | Control (ms) | Bolt / control (95% interval) |
|---|---:|---:|---:|---:|
| `buffer-fused` | 13.00 | 14.22 | 12.94 | 1.10 (0.82–1.62) |
| `buffer-long-fused` | 10.06 | 11.32 | 31.53 | 0.36 (0.30–0.42) |
| `buffer-long-fused-unroll8` | 11.35 | 12.35 | 33.89 | 0.36 (0.33–0.37) |
| `dictionary-string-cached` | 34.45 | 37.98 | 41.46 | 0.92 (0.81–1.04) |
| `dictionary-string-long-cached` | 199.95 | 191.08 | 313.73 | 0.61 (0.58–0.69) |
| `indirect-array-unchecked` | 143.16 | 143.16 | 151.41 | 0.95 (0.93–0.96) |
| `list-search-long-avx2` | 220.39 | 214.91 | 300.21 | 0.72 (0.65–0.78) |
| `list-search-long-simd-unroll4` | 289.86 | 288.38 | 280.11 | 1.03 (0.87–1.18) |
| `list-search-simd` | 11.45 | 11.76 | 12.69 | 0.93 (0.83–0.97) |
| `list-search-simd-unroll4` | 11.53 | 12.30 | 12.84 | 0.96 (0.84–1.01) |
| `memory-long-prefix` | 243.34 | 245.18 | 426.31 | 0.58 (0.57–0.58) |
| `pointers-mask` | 157.98 | 168.87 | 308.83 | 0.55 (0.48–0.62) |
| `queue-worklist-long-ring` | 69.45 | 72.36 | 88.54 | 0.82 (0.74–0.87) |
| `queue-worklist-ring` | 16.37 | 16.33 | 17.39 | 0.94 (0.91–1.11) |
| `utf8-roundtrip-long-simd` | 15.22 | 15.42 | 63.62 | 0.24 (0.20–0.26) |
| `utf8-roundtrip-simd` | 12.68 | 16.52 | 17.03 | 0.97 (0.67–1.15) |

## Sustained C controls

The prior SDK beat the control on median time in 6/9 cases. The updated SDK won 6/9. Paired 95% bootstrap intervals favored Bolt in 3, favored the control in 1, and included parity in 5. [Raw samples, build commands and hashes](stdlib-dec03-round3-sustained-c-windows-x64.json)

Against the prior SDK, paired 95% intervals showed a speedup in 0 cases, a slowdown in 0, and overlapped parity in 9.

| Workload | Prior Bolt (ms) | Updated Bolt (ms) | Control (ms) | Bolt / control (95% interval) |
|---|---:|---:|---:|---:|
| `float-parse` | 624.28 | 590.80 | 743.64 | 0.79 (0.71–0.91) |
| `list-search-simd-unroll4` | 551.13 | 550.44 | 525.51 | 1.05 (0.93–1.11) |
| `queue-worklist` | 308.46 | 319.66 | 658.14 | 0.49 (0.40–0.57) |
| `queue-worklist-ring` | 317.77 | 332.04 | 357.21 | 0.93 (0.87–1.05) |
| `string-equality` | 306.74 | 339.32 | 294.48 | 1.15 (0.94–1.31) |
| `struct-buffer` | 449.02 | 439.98 | 344.85 | 1.28 (1.12–1.36) |
| `struct-copy-wide` | 693.33 | 658.90 | 695.96 | 0.95 (0.80–1.04) |
| `struct-zero` | 2498.14 | 2477.16 | 2511.21 | 0.99 (0.94–1.01) |
| `utf8-roundtrip-simd` | 22.86 | 24.26 | 318.79 | 0.08 (0.07–0.10) |

## String dictionary regression caught during testing

A lazy-initialized marker in an intermediate build moved the cached hash lookup out of the inner loop into a function call. The shipping build restores inline lookup while retaining path validation. Its 31-round interval against the prior SDK included parity. Both builds ran 31 matched rounds against the immediately preceding SDK and C. [Intermediate samples](stdlib-dec03-round3-dictionary-intermediate-windows-x64.json) · [Shipping samples](stdlib-dec03-round3-dictionary-windows-x64.json)

| Build | Prior SDK (ms) | Candidate (ms) | C (ms) | Candidate / prior (95% interval) |
|---|---:|---:|---:|---:|
| Intermediate build | 307.17 | 372.08 | 1226.76 | 1.211 (1.114–1.257) |
| Shipping build | 276.05 | 249.95 | 1110.96 | 0.905 (0.738–1.125) |

## Follow-up on primary-suite slowdowns

Cases whose primary paired intervals favored the prior SDK ran for 31 additional interleaved rounds. [C++ follow-up samples](stdlib-dec03-round3-followup-cpp-windows-x64.json)

| Suite | Workload | Prior (ms) | Updated (ms) | Updated / prior (95% interval) |
|---|---|---:|---:|---:|
| C++ | math-atan | 20.50 | 20.06 | 0.978 (0.907–1.066) |

The 31-round math-atan interval included parity. Disassembly showed the same instructions in the measured loop and the same CRT dispatch branches in both SDKs.

## Verification

All 73 Windows and 75 Ubuntu test groups passed. Windows NativeCLI completed in 125.64 seconds under its standard 180-second limit. Windows ran the stack-walk test with normal debug symbols and the other parallel C++ compilation tests with /Z7. Ubuntu ran 1,300 direct-backend checks (260 cases in five modes), all 260 native parity cases, and the complete NativeCLI test. Its parity run used a freshly generated C++ precompiled header.

The 23 VS Code tests, two Visual Studio adapter tests, six Windows queue differential runs and the 245-file Windows SDK archive checks passed. The extracted SDK compiled and ran a native Release project and passed installation and removal. Linux POSIX interruption, optionality, queue, migration and errno checks passed.

Focused checks covered writable UTF-8 borrows, file reads, oversized files, embedded NULs, CR/LF boundaries, span aliases and arithmetic overflow. The cursor and conditional-add optimizations matched the previous SDK on 263 differential results in both hosted and runtime-free Release modes. Independently built old and new runtime-free Windows shared libraries returned the same string hash across the project boundary.
