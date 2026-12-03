# Native Fast arithmetic and pointer indexing on Windows x64

The x64 Fast backend keeps eligible scalar temporaries and loop-carried locals in registers, fuses scaled addresses into memory operations, and branches directly on comparison flags. The 32-million-step arithmetic loop now executes without a stack access in its hot body.

## Effect of the Fast changes

Fast used hosted Debug with debug symbols disabled. These matched builds isolate the emitter changes from other work on the branch. Previous Bolt used compiler `B7820149` and revised Bolt used `FF365CF4`. Programs ran on an AMD Ryzen 9 7900X with Windows x64. Clang 23 compiled the paired C implementations at `-O3 -DNDEBUG -ffp-contract=off` with its default x86-64 ISA.

| Workload | Previous Bolt M cycles | Revised Bolt M cycles | C M cycles | Revised / C, paired 95% interval |
|---|---:|---:|---:|---:|
| Checked arithmetic, 32 million iterations | 1,022.22 | 238.64 | 223.62 | 1.067 [1.045, 1.089] |
| Pointer indexing, 65,536 integers | 447.73 | 279.01 | 283.23 | 0.985 [0.913, 1.034] |
| Pointer indexing, 1,024 integers | 302.13 | 129.58 | 126.95 | 1.021 [0.998, 1.036] |

The arithmetic and large pointer tests used 24 measured blocks on logical CPU 16. The L1-sized pointer test used 48 measured blocks on logical CPU 19. Each block contained the previous compiler, an intermediate build, the revised compiler and Clang C. Variant orders were balanced. All four programs produced identical output in every block. Cycles were collected with `QueryProcessCycleTime`.

## Working-tree arithmetic, indexing and data-movement workloads

All 15 programs built with the full working-tree compiler before timing began. Each pair used that compiler and the archived default-ISA Clang C control. Each workload ran twice for warm-up and 12 times for measurement, with six pairs in each order, on logical CPU 16. The median sampled host utilization was 80.8%. Time includes process startup and shutdown. Process-cycle ratios help show where scheduling affects elapsed time.

| Workload | Runtime mode | Bolt ms | C ms | Wall ratio [95%] | Bolt M cycles | C M cycles | Cycle ratio [95%] |
|---|---|---:|---:|---:|---:|---:|---:|
| pow2-fast | fast hosted | 170.37 | 115.28 | 1.478 [1.031, 2.868] | 234.08 | 220.07 | 1.064 [1.010, 1.121] |
| pointer-index | fast hosted | 102.90 | 87.47 | 1.176 [0.962, 1.945] | 270.78 | 271.04 | 0.999 [0.892, 1.024] |
| path | llvm standalone | 117.42 | 41.99 | 2.796 [0.762, 5.548] | 268.45 | 83.38 | 3.220 [2.410, 3.385] |
| array-standalone | llvm standalone | 80.41 | 82.01 | 0.980 [0.315, 1.397] | 77.40 | 77.71 | 0.996 [0.879, 1.102] |
| copy96 | llvm hosted | 1077.70 | 479.54 | 2.247 [1.431, 2.625] | 3099.27 | 1641.45 | 1.888 [1.411, 1.957] |
| copy8 | llvm hosted | 299.60 | 314.67 | 0.952 [0.691, 1.388] | 849.60 | 699.47 | 1.215 [1.023, 1.234] |
| pointers | llvm hosted | 192.45 | 200.42 | 0.960 [0.685, 1.175] | 473.49 | 472.96 | 1.001 [0.985, 1.015] |
| arithmetic | llvm hosted | 703.73 | 810.10 | 0.869 [0.824, 1.306] | 1958.76 | 2025.63 | 0.967 [0.948, 0.987] |
| fp | llvm hosted | 291.54 | 322.28 | 0.905 [0.680, 1.171] | 757.49 | 755.69 | 1.002 [0.990, 1.014] |
| append | llvm standalone | 88.17 | 66.54 | 1.325 [0.882, 2.460] | 78.41 | 74.70 | 1.050 [0.991, 1.128] |
| pow2-llvm | llvm hosted | 73.38 | 71.32 | 1.029 [0.562, 1.471] | 224.80 | 219.48 | 1.024 [0.982, 1.041] |
| copy-ref | llvm hosted | 108.79 | 111.38 | 0.977 [0.832, 1.537] | 289.55 | 262.06 | 1.105 [1.037, 1.134] |
| array-default | llvm hosted | 90.44 | 108.05 | 0.837 [0.636, 1.104] | 71.31 | 64.99 | 1.097 [1.012, 1.119] |
| buffer-wide | llvm hosted | 78.09 | 43.04 | 1.814 [0.693, 3.283] | 69.97 | 59.45 | 1.177 [1.061, 1.213] |
| append-explicit | llvm standalone | 46.74 | 37.85 | 1.235 [0.531, 1.748] | 78.78 | 78.92 | 0.998 [0.955, 1.215] |

## Full working-tree Release suite

The working-tree compiler SHA-256 was `678e0423053162ac82b73e79feceb310033d3c868c9f0c5608bb84e29eecf3b7`. Each of the 43 regular Bolt programs ran against its C implementation, and 16 specialized C implementations ran against the matching Bolt executable. Every invocation passed its output and exit-status checks.

Release used `--backend llvm --require-native --rebuild`. C used Clang 23 with `-std=c11 -O3 -DNDEBUG -march=native -ffp-contract=off -fuse-ld=lld`. Each table reports whole-process median milliseconds over eight measured pairs after two warm-up pairs on logical CPU 11. Variant order alternated within each workload, and workload order varied each round. Intervals use 4,000 paired bootstrap resamples. Startup and scheduling contribute to these measurements, especially for short workloads. Other jobs shared the host.

| Comparisons | Interval favored Bolt | Interval favored C | Interval included equality |
|---|---:|---:|---:|
| Regular | 17 | 2 | 24 |
| Specialized C | 7 | 1 | 8 |

### Regular C implementations

| Workload | Bolt ms | C ms | Bolt / C | 95% interval |
|---|---:|---:|---:|---:|
| span-copy | 36.16 | 219.87 | 0.16 | 0.15–0.32 |
| text-encoding | 13.60 | 11.47 | 1.19 | 0.63–1.36 |
| base64url-encode | 27.14 | 14.62 | 1.86 | 1.05–2.18 |
| ascii-utf8-decode | 15.17 | 18.28 | 0.83 | 0.41–0.90 |
| struct-copy-small | 11.67 | 12.29 | 0.95 | 0.81–1.10 |
| struct-copy-wide | 15.21 | 12.26 | 1.24 | 0.97–3.95 |
| string-affixes | 13.38 | 12.14 | 1.10 | 0.48–1.23 |
| string-concat | 41.16 | 19.13 | 2.15 | 0.76–2.55 |
| string-append | 12.79 | 10.24 | 1.25 | 0.62–1.44 |
| list-fill-clear | 10.62 | 9.84 | 1.08 | 0.52–1.27 |
| list-materialized | 14.89 | 17.80 | 0.84 | 0.36–1.44 |
| buffer-record-add | 10.50 | 10.63 | 0.99 | 0.91–1.13 |
| buffer-record-add-long | 11.69 | 9.87 | 1.18 | 0.91–1.36 |
| arithmetic | 413.21 | 416.30 | 0.99 | 0.92–1.00 |
| constant-divisor | 48.02 | 47.78 | 1.01 | 0.78–1.04 |
| array-equality | 19.37 | 20.92 | 0.93 | 0.85–1.11 |
| pointers | 99.45 | 100.60 | 0.99 | 0.95–1.02 |
| memory | 46.27 | 130.89 | 0.35 | 0.33–0.42 |
| memory-long | 359.61 | 1190.85 | 0.30 | 0.28–0.40 |
| buffer | 13.12 | 13.87 | 0.95 | 0.42–1.75 |
| buffer-long | 13.52 | 340.02 | 0.04 | 0.03–0.08 |
| buffer-truncate | 12.54 | 12.36 | 1.01 | 0.85–1.38 |
| buffer-truncate-long | 157.63 | 158.35 | 1.00 | 0.94–1.04 |
| struct-buffer | 17.17 | 15.53 | 1.11 | 0.84–1.20 |
| struct-zero | 156.27 | 156.97 | 1.00 | 0.95–1.13 |
| queue-worklist | 16.90 | 22.65 | 0.75 | 0.32–0.80 |
| utf8-index-long | 216.22 | 208.54 | 1.04 | 0.63–1.10 |
| list-edit-long | 80.02 | 266.14 | 0.30 | 0.26–0.32 |
| dictionary-string-long | 307.08 | 1107.62 | 0.28 | 0.18–0.28 |
| queue-worklist-long | 91.79 | 186.24 | 0.49 | 0.47–0.56 |
| list-search-long | 207.98 | 568.65 | 0.37 | 0.23–0.43 |
| list-search-u64 | 806.34 | 383.24 | 2.10 | 1.37–2.22 |
| utf8-roundtrip-long | 11.53 | 476.40 | 0.02 | 0.02–0.05 |
| struct-values | 87.60 | 88.29 | 0.99 | 0.92–1.08 |
| float-parse | 168.04 | 229.42 | 0.73 | 0.65–0.81 |
| fp-integrate | 164.68 | 164.01 | 1.00 | 0.95–1.10 |
| indirect-array | 150.73 | 158.69 | 0.95 | 0.60–0.97 |
| string-equality | 34.89 | 30.64 | 1.14 | 0.98–1.22 |
| utf8-roundtrip | 11.89 | 49.19 | 0.24 | 0.20–0.34 |
| utf8-index | 11.36 | 13.59 | 0.84 | 0.28–1.33 |
| list-search | 14.48 | 35.67 | 0.41 | 0.25–0.96 |
| list-edit | 16.35 | 30.52 | 0.54 | 0.23–0.62 |
| dictionary-string | 18.88 | 42.59 | 0.44 | 0.41–0.79 |

### Specialized C implementations

| Workload | Bolt ms | C ms | Bolt / C | 95% interval |
|---|---:|---:|---:|---:|
| pointers-mask | 101.55 | 164.67 | 0.62 | 0.56–0.63 |
| buffer-fused | 11.35 | 11.18 | 1.02 | 0.89–1.33 |
| buffer-long-fused | 13.09 | 20.48 | 0.64 | 0.54–1.03 |
| buffer-long-fused-unroll8 | 10.32 | 19.53 | 0.53 | 0.39–0.57 |
| indirect-array-unchecked | 149.72 | 160.01 | 0.94 | 0.91–1.08 |
| memory-long-prefix | 302.33 | 525.82 | 0.57 | 0.55–0.77 |
| list-search-simd | 12.18 | 17.08 | 0.71 | 0.44–1.20 |
| list-search-simd-unroll4 | 11.88 | 14.13 | 0.84 | 0.51–1.24 |
| utf8-roundtrip-simd | 11.03 | 16.66 | 0.66 | 0.63–0.82 |
| utf8-roundtrip-long-simd | 9.87 | 88.84 | 0.11 | 0.10–0.17 |
| list-search-long-simd-unroll4 | 170.87 | 276.80 | 0.62 | 0.59–0.72 |
| list-search-long-avx2 | 228.03 | 187.72 | 1.21 | 1.01–1.31 |
| dictionary-string-long-cached | 266.88 | 430.08 | 0.62 | 0.53–0.73 |
| queue-worklist-long-ring | 98.97 | 107.55 | 0.92 | 0.73–1.18 |
| queue-worklist-ring | 15.93 | 15.89 | 1.00 | 0.91–1.28 |
| dictionary-string-cached | 19.09 | 20.40 | 0.94 | 0.41–2.32 |

The fixtures, compiler settings and expected outputs are maintained in the [performance suite](../performance/suite.py).

## Correctness checks

The full working-tree Windows build passed its behavior, integer-cast boundary, native unit and Fast codegen suites, including 17,001 Fast codegen checks and a live Win64 unwind across a foreign call. The matched Linux x86-64 build passed native unit, Fast codegen, integer-cast boundary and debug-line tests. The register-pressure probe also matched an independent integer oracle for all 48 outputs.
