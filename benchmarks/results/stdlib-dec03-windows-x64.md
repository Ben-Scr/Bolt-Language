# Bolt standard library performance on Windows x64, December 3, 2026

Bolt had a lower median wall time in **17 of 37 C++ library workloads** and **27 of 38 regular C workloads**. In the same rounds the previous SDK (`fc8dc3f`) won 15 and 25 respectively. The previous published run reported 14/37 and 27/38. [Previous measurements](stdlib-followup-windows-x64.md)

## Changes

Hosted math calls use the platform math library with Bolt’s finite-result checks. The standalone kernels reduce the evaluation interval for exp and log. Decimal parsing and bounded integer fills use the high half of a 64-bit product. Integer fills preserve the seeded sequence produced by repeated draws. In optimized loops, conditionally incrementing a private local integer adds zero or one and retains the original overflow check. Address-exposed counters keep their conditional write.

Short hosted strings reuse freed storage. String search avoids copying an unchanged receiver for numeric casts, and repeated ASCII searches can use the platform substring routine. Byte edits through an exposed pointer still use the general search. Latin-1 encoding handles blocks of ASCII bytes in one operation. Windows path joining scans validated UTF-8 bytes directly.

Memory streams grow geometrically, rank-one arrays use their element count as their dimension, and validated disjoint buffer appends can use a direct copy. Integer list searches examine more elements per iteration. Thread captures allocate the argument and type pointer tables together.

## Measurement

Windows x64, Ryzen 9 7900X, LLVM Release for Bolt, Clang 23.1.2 with `-O3 -DNDEBUG` for the C11 and C++20 controls. The C build also used `-ffp-contract=off`. Each workload had two warmups and 15 interleaved measured runs. C++ ran on logical CPU 16, regular C on 18, and tuned and sustained C on 20. Both Bolt SDKs and the control ran on the same core within each comparison. Windows and Ubuntu tests ran alongside the C suites. The C++ suite started after the main Windows test run. The separate Windows project-test retry and the tail of the other verification work overlapped its early cases. Times include process startup, output and exit. Short workloads are sensitive to scheduling. Values below 1.00 in the last column favor Bolt.

The immediate-output console benchmark writes each Bolt line to the output handle. The paired `print-lines-flush` and `print-lines-buffered` cases show the impact of matching flush behavior. Bolt’s atomic addition checks for overflow, and Unicode string searches return scalar offsets. Each benchmark retained its existing output or file-content oracle.

## C++ standard library workloads

The prior and updated SDKs had lower median times than the control in 15/37 and 17/37 cases. For the updated SDK, paired 95% bootstrap intervals favored Bolt in 17 cases and the control in 14. The remaining 6 intervals included parity. [Raw samples, build commands and checksums](stdlib-dec03-cpp-windows-x64.json)

Cases with a measured slowdown relative to the prior SDK at the same 95% interval were `clock-monotonic`, `set-snapshot`, `span-slice`.

| Workload | Prior Bolt (ms) | Updated Bolt (ms) | Control (ms) | Bolt / control (95% interval) |
|---|---:|---:|---:|---:|
| `atomic-add-load` | 23.45 | 24.34 | 21.47 | 1.13 (1.08–1.18) |
| `clock-monotonic` | 99.76 | 100.50 | 110.33 | 0.91 (0.90–0.92) |
| `dictionary-string` | 11.69 | 11.74 | 29.79 | 0.39 (0.38–0.44) |
| `directory` | 132.13 | 120.13 | 92.53 | 1.30 (1.23–1.47) |
| `file-stream` | 330.18 | 274.37 | 259.22 | 1.06 (0.86–2.03) |
| `float-parse` | 121.93 | 104.88 | 121.93 | 0.86 (0.85–0.88) |
| `integer-format` | 224.80 | 68.60 | 56.75 | 1.21 (1.20–1.22) |
| `latin1-roundtrip` | 87.92 | 12.40 | 13.06 | 0.95 (0.91–0.96) |
| `list-edit` | 8.59 | 8.38 | 21.37 | 0.39 (0.36–0.42) |
| `list-materialized` | 6.18 | 6.34 | 8.61 | 0.74 (0.72–0.78) |
| `list-search` | 5.63 | 5.30 | 6.24 | 0.85 (0.81–0.90) |
| `math-atan` | 74.28 | 29.51 | 23.66 | 1.25 (1.09–1.66) |
| `math-exp` | 54.83 | 17.22 | 14.99 | 1.15 (1.13–1.20) |
| `math-log-exp` | 146.45 | 29.76 | 26.26 | 1.13 (1.11–1.15) |
| `math-spectral-decibels` | 54.68 | 23.30 | 20.69 | 1.13 (1.11–1.14) |
| `math-sqrt` | 60.79 | 60.60 | 59.08 | 1.03 (1.02–1.04) |
| `math-trig` | 188.13 | 67.76 | 59.07 | 1.15 (1.13–1.16) |
| `memory` | 33.79 | 33.65 | 99.08 | 0.34 (0.34–0.35) |
| `memory-stream` | 340.45 | 233.00 | 222.74 | 1.05 (0.96–1.08) |
| `path-components` | 278.60 | 52.82 | 23.70 | 2.23 (1.85–2.52) |
| `print-lines` | 640.92 | 623.77 | 39.49 | 15.80 (15.36–16.89) |
| `print-lines-buffered` | 22.50 | 18.97 | 39.15 | 0.48 (0.48–0.49) |
| `print-lines-flush` | 620.44 | 618.77 | 636.04 | 0.97 (0.96–1.00) |
| `queue-worklist` | 7.08 | 7.10 | 21.83 | 0.33 (0.32–0.41) |
| `random-owned` | 26.57 | 26.53 | 33.71 | 0.79 (0.77–0.80) |
| `random-shared` | 26.20 | 26.16 | 34.00 | 0.77 (0.76–0.78) |
| `random-shared-fill` | 68.99 | 38.46 | 32.50 | 1.18 (1.16–1.22) |
| `random-shared-sequence` | 13.18 | 13.21 | 15.82 | 0.84 (0.82–0.85) |
| `read-text` | 32.87 | 32.97 | 47.55 | 0.69 (0.68–0.70) |
| `set-snapshot` | 50.85 | 51.83 | 103.91 | 0.50 (0.49–0.50) |
| `small-text` | 249.42 | 249.73 | 239.37 | 1.04 (0.99–1.09) |
| `span-slice` | 33.38 | 33.84 | 30.52 | 1.11 (1.10–1.13) |
| `string-replace` | 90.60 | 86.28 | 74.76 | 1.15 (0.91–1.22) |
| `string-search` | 157.48 | 85.48 | 91.25 | 0.94 (0.92–0.95) |
| `text-stream` | 23.78 | 22.80 | 19.62 | 1.16 (1.07–1.26) |
| `thread-join` | 88.67 | 95.25 | 82.87 | 1.15 (0.95–1.44) |
| `write-text` | 145.47 | 206.73 | 198.35 | 1.04 (0.76–1.56) |

## Regular C workloads

The prior and updated SDKs had lower median times than the control in 25/38 and 27/38 cases. For the updated SDK, paired 95% bootstrap intervals favored Bolt in 18 cases and the control in 1. The remaining 19 intervals included parity. [Raw samples, build commands and checksums](stdlib-dec03-c-windows-x64.json)

Cases with a measured slowdown relative to the prior SDK at the same 95% interval were `list-edit-long`.

| Workload | Prior Bolt (ms) | Updated Bolt (ms) | Control (ms) | Bolt / control (95% interval) |
|---|---:|---:|---:|---:|
| `arithmetic` | 429.94 | 423.02 | 442.77 | 0.96 (0.95–0.98) |
| `buffer` | 8.99 | 9.06 | 10.98 | 0.83 (0.75–0.94) |
| `buffer-long` | 8.05 | 8.42 | 376.68 | 0.02 (0.02–0.03) |
| `buffer-record-add` | 13.58 | 14.25 | 16.72 | 0.85 (0.53–1.31) |
| `buffer-record-add-long` | 16.52 | 17.02 | 22.40 | 0.76 (0.46–1.06) |
| `buffer-truncate` | 9.16 | 9.24 | 8.80 | 1.05 (0.95–1.25) |
| `buffer-truncate-long` | 160.15 | 162.85 | 163.13 | 1.00 (0.92–1.08) |
| `dictionary-string` | 11.63 | 12.23 | 33.89 | 0.36 (0.34–0.38) |
| `dictionary-string-long` | 247.19 | 243.37 | 1113.18 | 0.22 (0.20–0.26) |
| `float-parse` | 137.11 | 121.32 | 162.75 | 0.75 (0.64–0.88) |
| `fp-integrate` | 157.07 | 157.24 | 157.66 | 1.00 (0.99–1.05) |
| `indirect-array` | 143.04 | 143.68 | 151.68 | 0.95 (0.87–1.00) |
| `list-edit` | 8.58 | 8.80 | 21.42 | 0.41 (0.38–0.42) |
| `list-edit-long` | 70.88 | 80.61 | 270.14 | 0.30 (0.27–0.33) |
| `list-fill-clear` | 20.45 | 18.58 | 14.43 | 1.29 (0.77–1.72) |
| `list-materialized` | 21.63 | 22.50 | 21.07 | 1.07 (0.74–1.73) |
| `list-search` | 6.46 | 5.92 | 9.70 | 0.61 (0.55–0.70) |
| `list-search-long` | 213.44 | 156.38 | 568.15 | 0.28 (0.24–0.29) |
| `list-search-u64` | 612.26 | 607.82 | 683.06 | 0.89 (0.75–1.04) |
| `memory` | 48.35 | 50.59 | 139.08 | 0.36 (0.35–0.41) |
| `memory-long` | 291.35 | 287.74 | 934.78 | 0.31 (0.29–0.34) |
| `pointers` | 116.33 | 112.62 | 105.42 | 1.07 (0.97–1.38) |
| `queue-worklist` | 13.39 | 13.26 | 19.44 | 0.68 (0.61–0.74) |
| `queue-worklist-long` | 66.80 | 66.85 | 148.32 | 0.45 (0.42–0.51) |
| `span-copy` | 30.83 | 27.91 | 152.67 | 0.18 (0.16–0.19) |
| `string-affixes` | 23.38 | 15.77 | 17.16 | 0.92 (0.78–2.38) |
| `string-concat` | 129.72 | 59.80 | 26.78 | 2.23 (1.16–2.78) |
| `string-equality` | 31.11 | 33.02 | 32.24 | 1.02 (0.92–1.22) |
| `struct-buffer` | 14.25 | 14.79 | 12.15 | 1.22 (0.99–1.31) |
| `struct-copy-small` | 10.53 | 9.45 | 9.19 | 1.03 (0.91–1.48) |
| `struct-copy-wide` | 8.94 | 8.12 | 8.33 | 0.97 (0.72–1.22) |
| `struct-values` | 87.92 | 87.78 | 87.65 | 1.00 (0.96–1.02) |
| `struct-zero` | 171.03 | 171.14 | 170.15 | 1.01 (0.93–1.10) |
| `text-encoding` | 8.21 | 8.02 | 6.24 | 1.29 (0.96–1.57) |
| `utf8-index` | 25.57 | 24.13 | 24.95 | 0.97 (0.89–1.18) |
| `utf8-index-long` | 207.72 | 206.59 | 208.89 | 0.99 (0.95–1.04) |
| `utf8-roundtrip` | 16.28 | 11.90 | 54.95 | 0.22 (0.17–0.25) |
| `utf8-roundtrip-long` | 22.44 | 24.56 | 686.92 | 0.04 (0.03–0.05) |

## Hand-tuned C controls

The prior and updated SDKs had lower median times than the control in 13/16 and 15/16 cases. For the updated SDK, paired 95% bootstrap intervals favored Bolt in 13 cases and the control in 1. The remaining 2 intervals included parity. [Raw samples, build commands and checksums](stdlib-dec03-tuned-c-windows-x64.json)

| Workload | Prior Bolt (ms) | Updated Bolt (ms) | Control (ms) | Bolt / control (95% interval) |
|---|---:|---:|---:|---:|
| `buffer-fused` | 7.06 | 8.85 | 6.88 | 1.29 (1.01–1.81) |
| `buffer-long-fused` | 7.29 | 7.59 | 38.77 | 0.20 (0.17–0.30) |
| `buffer-long-fused-unroll8` | 16.44 | 14.97 | 66.57 | 0.22 (0.17–0.29) |
| `dictionary-string-cached` | 13.75 | 15.05 | 17.38 | 0.87 (0.56–0.98) |
| `dictionary-string-long-cached` | 215.38 | 200.21 | 319.87 | 0.63 (0.58–0.70) |
| `indirect-array-unchecked` | 283.45 | 251.41 | 297.21 | 0.85 (0.71–0.99) |
| `list-search-long-avx2` | 208.76 | 148.08 | 194.83 | 0.76 (0.68–0.79) |
| `list-search-long-simd-unroll4` | 268.34 | 176.38 | 189.38 | 0.93 (0.81–1.21) |
| `list-search-simd` | 8.25 | 8.24 | 11.25 | 0.73 (0.58–0.94) |
| `list-search-simd-unroll4` | 7.29 | 6.94 | 7.92 | 0.88 (0.77–0.96) |
| `memory-long-prefix` | 312.89 | 308.98 | 516.16 | 0.60 (0.45–0.69) |
| `pointers-mask` | 112.16 | 106.65 | 209.47 | 0.51 (0.46–0.53) |
| `queue-worklist-long-ring` | 69.07 | 66.06 | 85.70 | 0.77 (0.72–0.81) |
| `queue-worklist-ring` | 12.07 | 12.04 | 13.93 | 0.86 (0.58–1.08) |
| `utf8-roundtrip-long-simd` | 13.32 | 13.75 | 103.35 | 0.13 (0.10–0.16) |
| `utf8-roundtrip-simd` | 9.82 | 9.57 | 14.13 | 0.68 (0.50–0.89) |

## Sustained C workloads

The prior and updated SDKs had lower median times than the control in 4/9 and 6/9 cases. For the updated SDK, paired 95% bootstrap intervals favored Bolt in 3 cases and the control in 1. The remaining 5 intervals included parity. [Raw samples, build commands and checksums](stdlib-dec03-sustained-c-windows-x64.json)

| Workload | Prior Bolt (ms) | Updated Bolt (ms) | Control (ms) | Bolt / control (95% interval) |
|---|---:|---:|---:|---:|
| `float-parse` | 376.26 | 325.49 | 497.39 | 0.65 (0.62–0.72) |
| `list-search-simd-unroll4` | 392.09 | 333.13 | 336.37 | 0.99 (0.85–1.12) |
| `queue-worklist` | 139.18 | 140.69 | 301.97 | 0.47 (0.43–0.58) |
| `queue-worklist-ring` | 192.17 | 209.43 | 191.76 | 1.09 (0.74–1.34) |
| `string-equality` | 246.98 | 209.48 | 217.13 | 0.96 (0.94–1.07) |
| `struct-buffer` | 290.19 | 285.97 | 250.95 | 1.14 (1.02–1.26) |
| `struct-copy-wide` | 377.87 | 363.27 | 386.16 | 0.94 (0.90–1.06) |
| `struct-zero` | 2331.32 | 2334.31 | 2299.59 | 1.02 (0.86–1.07) |
| `utf8-roundtrip-simd` | 6.86 | 7.06 | 204.21 | 0.03 (0.03–0.04) |

## Verification

The final Windows and Ubuntu x86_64 Release builds passed all 73 and 75 registered test suites, respectively. On each host this included 259 native parity cases and 1,295 checks across five direct-backend modes. All 23 VS Code tests passed. On Windows, concurrent MSVC processes hit a PDB file error in the project suite. That suite passed its serial rerun. The compiler and runtime shipped in the Windows SDK have the same hashes as the benchmarked artifacts.
