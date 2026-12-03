# Bolt standard library performance on Windows x64, December 3, 2026

Bolt had lower median wall time in **22 of 37 C++ workloads** and **27 of 38 regular C workloads**. The unchanged prior SDK won 17 and 28 in the same rounds. Its previously published results were 17/37 and 27/38. [Previous measurements](stdlib-dec03-windows-x64.md)

With other tests and benchmarks running, the same SDKs won 20 and 20 of 37 against C++, and 23 and 25 of 38 against C (updated and prior respectively). The tables below use the complete repeat performed after the verification workloads finished. [Concurrent C++ run](stdlib-dec03-next-cpp-concurrent-windows-x64.json) · [Concurrent C run](stdlib-dec03-next-c-concurrent-windows-x64.json)

## What changed

Memory streams can reuse one released 64 KiB to 1 MiB backing buffer per thread once a later stream grows large enough. File streams clear status indicators after short or failed transfers. Windows path joins write into the result allocation, and nonrecursive Windows directory listings collect matching paths during enumeration.

Integer-key collections use a constant-width hash with the same result and cache the insertion limit. Hosted code treats standard failure calls as transferring control to the existing exception path. Numeric loops can omit finite-result checks when the compiler proves binary64 operations stay in range. The integer random fill uses a validated destination pointer and keeps the seeded sequence.

The hosted runtime builds eligible three-string concatenations in one allocation, reuses capacity for repeated appends, formats 64-bit integers in groups and batches substring replacement matches. Hex encoding uses an ASCII digit table and Base64 decoding skips redundant writes when compacting input.

## Measurement

Windows 11 x64, Ryzen 9 7900X, 24 logical CPUs. The complete primary repeat started after the Windows and Ubuntu verification runs and the extra C controls had finished. The focused three-regression repeat ran first on logical CPU 14. C++ and regular C then ran on separate cores (16 and 18). Independent builds and benchmarks from other work continued on this shared machine. Load varied during the repeats, including periods of full CPU utilization. The earlier concurrent comparisons used the same compiler, workloads and CPU assignments. Tuned and sustained C ran on CPU 20 during verification.

Median wall times cover the full process. The C and C++ controls used Clang 23.1.2 with `-O3 -DNDEBUG`, and the C suite also used `-ffp-contract=off`. As in the previous report, the C commands omitted an explicit AVX2 target flag, so the control named list-search-long-avx2 uses its portable fallback. Each primary workload had two warmups and 15 interleaved measured runs. Each implementation was checked against the existing output or file-content oracle. Wall-time ratios below 1.00 favor Bolt. The C++ print workloads include immediate, buffered, and flushed output controls.

## Three previously reported regressions

All three SDKs and C++ ran in interleaved order on logical CPU 14 for 41 measured rounds after three warmups. The original SDK is `fc8dc3f`. The immediate prior SDK is the Windows SDK at `a870d69`. Each interval compares the updated SDK with the specified older SDK. [Raw regression measurements](stdlib-dec03-next-regressions-windows-x64.json)

| Workload | Original (ms) | Prior (ms) | Updated (ms) | Updated / original (95% interval) | Updated / prior (95% interval) |
|---|---:|---:|---:|---:|---:|
| `clock-monotonic` | 101.39 | 101.47 | 101.98 | 1.006 (0.992–1.012) | 1.005 (0.993–1.013) |
| `set-snapshot` | 64.40 | 59.13 | 45.87 | 0.712 (0.678–0.820) | 0.776 (0.702–0.849) |
| `span-slice` | 37.47 | 37.90 | 37.66 | 1.005 (0.981–1.018) | 0.994 (0.973–1.015) |

In the preceding 41-round run alongside other tests and benchmarks, the medians in milliseconds were as follows. [Concurrent-run raw samples](stdlib-dec03-next-regressions-concurrent-windows-x64.json)

| Workload | Original | Prior | Updated |
|---|---:|---:|---:|
| `clock-monotonic` | 163.99 | 164.85 | 169.32 |
| `set-snapshot` | 203.10 | 232.44 | 130.55 |
| `span-slice` | 78.68 | 73.86 | 76.63 |

## C++ standard library workloads

The prior SDK beat the control on median time in 17/37 cases. The updated SDK won 22/37. Paired 95% bootstrap intervals favored Bolt in 13, favored the control in 8, and included parity in 16. [Raw samples, build commands and hashes](stdlib-dec03-next-cpp-windows-x64.json)

Against the prior SDK, paired 95% intervals showed a speedup in 7 cases, a slowdown in 2, and overlapped parity in 28.

Cases slower than the immediate prior SDK by paired 95% interval were `read-text`, `string-search`.

| Workload | Prior Bolt (ms) | Updated Bolt (ms) | Control (ms) | Bolt / control (95% interval) |
|---|---:|---:|---:|---:|
| `atomic-add-load` | 26.42 | 25.33 | 24.14 | 1.05 (0.68–1.19) |
| `clock-monotonic` | 157.82 | 171.20 | 226.73 | 0.76 (0.47–1.47) |
| `dictionary-string` | 62.14 | 65.11 | 138.61 | 0.47 (0.21–1.65) |
| `directory` | 480.44 | 327.40 | 339.76 | 0.96 (0.83–1.52) |
| `file-stream` | 589.87 | 450.92 | 621.60 | 0.73 (0.52–1.18) |
| `float-parse` | 168.74 | 155.61 | 202.28 | 0.77 (0.53–1.53) |
| `integer-format` | 77.63 | 62.66 | 62.70 | 1.00 (0.81–1.05) |
| `latin1-roundtrip` | 16.59 | 16.48 | 17.90 | 0.92 (0.87–0.99) |
| `list-edit` | 20.68 | 22.45 | 35.07 | 0.64 (0.47–0.84) |
| `list-materialized` | 15.95 | 15.40 | 18.24 | 0.84 (0.77–1.01) |
| `list-search` | 11.31 | 11.22 | 12.45 | 0.90 (0.82–1.00) |
| `math-atan` | 25.45 | 23.58 | 22.31 | 1.06 (0.87–1.14) |
| `math-exp` | 20.05 | 17.87 | 17.18 | 1.04 (0.93–1.06) |
| `math-log-exp` | 33.03 | 30.93 | 28.80 | 1.07 (1.01–1.12) |
| `math-spectral-decibels` | 26.72 | 25.38 | 23.49 | 1.08 (1.02–1.15) |
| `math-sqrt` | 65.93 | 66.68 | 65.00 | 1.03 (0.94–1.06) |
| `math-trig` | 158.76 | 131.59 | 126.80 | 1.04 (0.99–1.10) |
| `memory` | 70.92 | 66.61 | 176.84 | 0.38 (0.34–0.41) |
| `memory-stream` | 252.70 | 54.48 | 235.30 | 0.23 (0.19–0.30) |
| `path-components` | 52.93 | 52.95 | 23.82 | 2.22 (2.03–2.28) |
| `print-lines` | 696.29 | 684.94 | 46.68 | 14.67 (11.93–19.71) |
| `print-lines-buffered` | 47.19 | 54.42 | 102.60 | 0.53 (0.46–0.61) |
| `print-lines-flush` | 666.02 | 627.28 | 661.24 | 0.95 (0.91–1.08) |
| `queue-worklist` | 13.00 | 13.07 | 26.09 | 0.50 (0.45–0.54) |
| `random-owned` | 41.61 | 42.51 | 63.20 | 0.67 (0.63–0.87) |
| `random-shared` | 43.57 | 45.49 | 73.20 | 0.62 (0.56–1.01) |
| `random-shared-fill` | 47.63 | 45.07 | 40.14 | 1.12 (1.04–1.17) |
| `random-shared-sequence` | 18.18 | 18.26 | 20.92 | 0.87 (0.85–0.91) |
| `read-text` | 43.97 | 55.45 | 61.57 | 0.90 (0.86–0.99) |
| `set-snapshot` | 54.75 | 39.48 | 109.62 | 0.36 (0.35–0.37) |
| `small-text` | 265.80 | 264.07 | 253.45 | 1.04 (0.92–1.14) |
| `span-slice` | 37.43 | 37.48 | 33.79 | 1.11 (1.07–1.13) |
| `string-replace` | 58.66 | 42.18 | 51.36 | 0.82 (0.81–0.85) |
| `string-search` | 85.31 | 87.49 | 90.94 | 0.96 (0.95–0.99) |
| `text-stream` | 19.71 | 19.98 | 17.42 | 1.15 (1.09–1.22) |
| `thread-join` | 98.93 | 100.11 | 88.44 | 1.13 (1.10–1.17) |
| `write-text` | 129.45 | 123.26 | 121.45 | 1.01 (0.73–1.07) |

## Regular C workloads

The prior SDK beat the control on median time in 28/38 cases. The updated SDK won 27/38. Paired 95% bootstrap intervals favored Bolt in 18, favored the control in 0, and included parity in 20. [Raw samples, build commands and hashes](stdlib-dec03-next-c-windows-x64.json)

Against the prior SDK, paired 95% intervals showed a speedup in 2 cases, a slowdown in 0, and overlapped parity in 36.

| Workload | Prior Bolt (ms) | Updated Bolt (ms) | Control (ms) | Bolt / control (95% interval) |
|---|---:|---:|---:|---:|
| `arithmetic` | 511.89 | 478.82 | 520.07 | 0.92 (0.87–1.02) |
| `buffer` | 24.51 | 17.39 | 22.10 | 0.79 (0.49–0.96) |
| `buffer-long` | 11.30 | 12.44 | 309.71 | 0.04 (0.03–0.04) |
| `buffer-record-add` | 18.41 | 17.63 | 16.95 | 1.04 (0.55–1.22) |
| `buffer-record-add-long` | 112.53 | 113.04 | 120.24 | 0.94 (0.55–3.13) |
| `buffer-truncate` | 14.59 | 14.38 | 14.17 | 1.02 (0.90–1.10) |
| `buffer-truncate-long` | 143.52 | 143.15 | 144.60 | 0.99 (0.96–1.02) |
| `dictionary-string` | 11.86 | 11.79 | 32.85 | 0.36 (0.33–0.39) |
| `dictionary-string-long` | 172.05 | 171.82 | 850.38 | 0.20 (0.20–0.20) |
| `float-parse` | 214.17 | 221.31 | 286.30 | 0.77 (0.74–0.80) |
| `fp-integrate` | 158.83 | 158.38 | 158.83 | 1.00 (0.99–1.00) |
| `indirect-array` | 136.53 | 136.94 | 145.35 | 0.94 (0.92–0.95) |
| `list-edit` | 9.54 | 9.92 | 21.51 | 0.46 (0.41–0.50) |
| `list-edit-long` | 81.28 | 85.68 | 273.13 | 0.31 (0.26–0.34) |
| `list-fill-clear` | 23.74 | 17.01 | 17.64 | 0.96 (0.52–1.28) |
| `list-materialized` | 41.01 | 35.40 | 54.03 | 0.66 (0.42–1.78) |
| `list-search` | 6.54 | 6.64 | 10.06 | 0.66 (0.63–0.73) |
| `list-search-long` | 238.12 | 249.68 | 1032.80 | 0.24 (0.21–0.26) |
| `list-search-u64` | 435.61 | 427.01 | 503.78 | 0.85 (0.77–0.87) |
| `memory` | 40.49 | 43.09 | 105.73 | 0.41 (0.35–0.43) |
| `memory-long` | 239.39 | 237.48 | 772.27 | 0.31 (0.29–0.31) |
| `pointers` | 101.22 | 99.51 | 100.77 | 0.99 (0.95–1.01) |
| `queue-worklist` | 24.44 | 26.94 | 36.04 | 0.75 (0.65–0.91) |
| `queue-worklist-long` | 65.76 | 64.61 | 139.60 | 0.46 (0.42–0.69) |
| `span-copy` | 25.72 | 24.87 | 117.27 | 0.21 (0.20–0.22) |
| `string-affixes` | 34.00 | 42.72 | 40.36 | 1.06 (0.54–2.21) |
| `string-concat` | 143.85 | 127.08 | 91.21 | 1.39 (0.81–1.96) |
| `string-equality` | 23.74 | 23.83 | 23.98 | 0.99 (0.94–1.05) |
| `struct-buffer` | 11.37 | 11.63 | 10.72 | 1.09 (0.95–1.22) |
| `struct-copy-small` | 11.74 | 12.51 | 11.44 | 1.09 (0.89–1.32) |
| `struct-copy-wide` | 16.39 | 17.36 | 17.09 | 1.02 (0.61–1.16) |
| `struct-values` | 88.05 | 89.55 | 88.34 | 1.01 (0.95–1.05) |
| `struct-zero` | 141.72 | 141.53 | 145.79 | 0.97 (0.90–1.01) |
| `text-encoding` | 15.12 | 13.92 | 13.27 | 1.05 (0.95–1.25) |
| `utf8-index` | 11.62 | 16.10 | 10.99 | 1.47 (0.99–1.69) |
| `utf8-index-long` | 237.17 | 238.68 | 237.29 | 1.01 (0.95–1.05) |
| `utf8-roundtrip` | 9.32 | 9.81 | 27.19 | 0.36 (0.32–0.39) |
| `utf8-roundtrip-long` | 9.18 | 9.30 | 314.64 | 0.03 (0.03–0.03) |

## Hand-tuned C controls

The prior SDK beat the control on median time in 13/16 cases. The updated SDK won 15/16. Paired 95% bootstrap intervals favored Bolt in 7, favored the control in 0, and included parity in 9. [Raw samples, build commands and hashes](stdlib-dec03-next-tuned-c-windows-x64.json)

Against the prior SDK, paired 95% intervals showed a speedup in 0 cases, a slowdown in 0, and overlapped parity in 16.

| Workload | Prior Bolt (ms) | Updated Bolt (ms) | Control (ms) | Bolt / control (95% interval) |
|---|---:|---:|---:|---:|
| `buffer-fused` | 136.41 | 70.56 | 98.21 | 0.72 (0.58–2.09) |
| `buffer-long-fused` | 148.33 | 149.50 | 166.45 | 0.90 (0.76–1.16) |
| `buffer-long-fused-unroll8` | 138.89 | 138.85 | 163.51 | 0.85 (0.82–0.88) |
| `dictionary-string-cached` | 19.54 | 16.77 | 20.79 | 0.81 (0.65–0.96) |
| `dictionary-string-long-cached` | 436.39 | 424.06 | 747.19 | 0.57 (0.47–0.89) |
| `indirect-array-unchecked` | 480.50 | 502.84 | 540.40 | 0.93 (0.70–1.10) |
| `list-search-long-avx2` | 294.73 | 343.91 | 422.76 | 0.81 (0.54–1.17) |
| `list-search-long-simd-unroll4` | 421.75 | 373.96 | 373.76 | 1.00 (0.75–1.18) |
| `list-search-simd` | 8.24 | 8.12 | 9.37 | 0.87 (0.73–0.99) |
| `list-search-simd-unroll4` | 8.24 | 9.71 | 11.02 | 0.88 (0.80–1.15) |
| `memory-long-prefix` | 621.48 | 593.09 | 1010.52 | 0.59 (0.47–0.73) |
| `pointers-mask` | 177.26 | 183.37 | 360.54 | 0.51 (0.42–0.60) |
| `queue-worklist-long-ring` | 126.83 | 137.81 | 148.05 | 0.93 (0.67–1.13) |
| `queue-worklist-ring` | 37.86 | 29.45 | 36.06 | 0.82 (0.60–1.11) |
| `utf8-roundtrip-long-simd` | 47.72 | 48.95 | 189.82 | 0.26 (0.16–0.33) |
| `utf8-roundtrip-simd` | 62.79 | 78.39 | 121.34 | 0.65 (0.26–1.40) |

## Sustained C controls

The prior SDK beat the control on median time in 5/9 cases. The updated SDK won 7/9. Paired 95% bootstrap intervals favored Bolt in 2, favored the control in 1, and included parity in 6. [Raw samples, build commands and hashes](stdlib-dec03-next-sustained-c-windows-x64.json)

Against the prior SDK, paired 95% intervals showed a speedup in 0 cases, a slowdown in 1, and overlapped parity in 8.

Cases slower than the immediate prior SDK by paired 95% interval were `list-search-simd-unroll4`.

| Workload | Prior Bolt (ms) | Updated Bolt (ms) | Control (ms) | Bolt / control (95% interval) |
|---|---:|---:|---:|---:|
| `float-parse` | 1219.06 | 1294.41 | 1669.14 | 0.78 (0.65–1.30) |
| `list-search-simd-unroll4` | 737.35 | 822.72 | 843.40 | 0.98 (0.85–1.14) |
| `queue-worklist` | 133.68 | 136.77 | 311.64 | 0.44 (0.41–0.59) |
| `queue-worklist-ring` | 543.99 | 523.09 | 540.97 | 0.97 (0.64–2.09) |
| `string-equality` | 721.60 | 649.10 | 663.72 | 0.98 (0.86–1.20) |
| `struct-buffer` | 624.81 | 593.77 | 415.09 | 1.43 (1.19–1.79) |
| `struct-copy-wide` | 425.13 | 416.65 | 454.76 | 0.92 (0.75–1.14) |
| `struct-zero` | 6021.10 | 6130.53 | 5703.60 | 1.07 (0.90–1.13) |
| `utf8-roundtrip-simd` | 133.42 | 103.19 | 840.76 | 0.12 (0.09–0.24) |

## Follow-up on newly observed slowdowns

The final primary and sustained comparisons flagged three other slowdowns against the prior SDK. Each ran for 31 additional interleaved rounds with three warmups. [C++ rechecks](stdlib-dec03-next-recheck-cpp-windows-x64.json) · [Sustained C recheck](stdlib-dec03-next-recheck-c-windows-x64.json)

| Workload | Prior (ms) | Updated (ms) | Control (ms) | Updated / prior (95% interval) |
|---|---:|---:|---:|---:|
| `read-text` | 57.00 | 66.87 | 82.77 | 1.173 (1.090–1.344) |
| `string-search` | 103.84 | 108.67 | 108.34 | 1.047 (0.966–1.121) |
| `list-search-simd-unroll4` | 279.51 | 301.04 | 308.49 | 1.077 (0.970–1.234) |

## Verification

All 73 registered Windows suites and all 75 registered Ubuntu suites passed on the final source, including 259 native parity cases and 1,295 direct-backend checks on each platform. On Windows, 71 suites passed in the full parallel run. NativeCLI exceeded its 180-second limit during that run and passed serially in 131 seconds. WindowsAotStackwalk failed under an injected MSVC /Z7 setting and passed with the default flags. On Ubuntu, NativeCLI also passed its standard 180-second CTest entry in 156 seconds. All 23 VS Code tests, two Visual Studio adapter tests, six Windows queue differential cases, and the 245-file Windows SDK archive validation passed. The packaged compiler built and ran a Release project and passed installation and removal. Linux console interruption, EOF and nonblocking error checks passed. The published Windows compiler and runtime match the benchmarked SDK.
