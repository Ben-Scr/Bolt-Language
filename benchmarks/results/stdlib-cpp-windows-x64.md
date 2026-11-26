# Bolt standard library and C++20 on Windows x64

**Bolt took the same or less median time in 10 of 28 comparisons.** The paired 95% intervals favored Bolt in 5, favored C++ in 17, and left 6 unresolved. Compared with the original Bolt build, 14 intervals favored the updated build and 0 favored the original. These counts include two C++ printing policies applied to the same Bolt program.

## Measurements

Values are whole-program median wall times in milliseconds. A Bolt/C++ ratio below 1 favors Bolt. The interval column gives the paired bootstrap 95% interval for that ratio. Each workload used two warmups and 15 timed rounds per implementation.

### Files and paths

| Workload | Original Bolt (ms) | Updated Bolt (ms) | C++ (ms) | Bolt/C++ | 95% interval |
|---|---:|---:|---:|---:|---:|
| `write-text` | 164.80 | 156.50 | 163.61 | 0.957 | 0.764–1.085 |
| `small-text` | 594.30 | 564.21 | 527.36 | 1.070 | 1.005–1.321 |
| `read-text` | 174.52 | 148.25 | 182.69 | 0.811 | 0.477–1.330 |
| `directory` | 208.83 | 176.77 | 86.43 | 2.045 | 1.557–2.567 |
| `file-stream` | 241.55 | 252.14 | 281.68 | 0.895 | 0.768–1.258 |
| `memory-stream` | 384.10 | 395.69 | 278.23 | 1.422 | 1.373–1.748 |
| `text-stream` | 371.37 | 61.79 | 66.51 | 0.929 | 0.777–1.297 |

### Console

| Workload | Original Bolt (ms) | Updated Bolt (ms) | C++ (ms) | Bolt/C++ | 95% interval |
|---|---:|---:|---:|---:|---:|
| `print-lines` | 1,752.14 | 1,197.12 | 66.79 | 17.923 | 13.133–25.199 |
| `print-lines-flush` | 3,128.04 | 1,872.10 | 1,393.73 | 1.343 | 1.004–1.798 |

### Math, parsing and random generation

| Workload | Original Bolt (ms) | Updated Bolt (ms) | C++ (ms) | Bolt/C++ | 95% interval |
|---|---:|---:|---:|---:|---:|
| `math-sqrt` | 999.11 | 67.13 | 64.02 | 1.049 | 0.997–1.060 |
| `math-trig` | 346.54 | 260.64 | 63.58 | 4.099 | 3.879–4.146 |
| `math-log-exp` | 241.29 | 194.22 | 32.53 | 5.970 | 5.787–6.329 |
| `float-parse` | 1,069.47 | 644.27 | 123.19 | 5.230 | 5.127–5.345 |
| `integer-format` | 266.75 | 247.47 | 64.93 | 3.812 | 3.553–4.066 |
| `random-owned` | 97.18 | 102.46 | 57.58 | 1.779 | 1.632–1.981 |
| `random-shared` | 1,402.65 | 334.04 | 45.06 | 7.414 | 5.823–9.502 |

### Text

| Workload | Original Bolt (ms) | Updated Bolt (ms) | C++ (ms) | Bolt/C++ | 95% interval |
|---|---:|---:|---:|---:|---:|
| `string-search` | 383.18 | 420.09 | 138.14 | 3.041 | 2.497–3.573 |
| `string-replace` | 114.89 | 126.20 | 89.89 | 1.404 | 1.166–1.832 |
| `latin1-roundtrip` | 1,237.06 | 87.90 | 27.32 | 3.217 | 1.749–4.906 |

### Collections and memory

| Workload | Original Bolt (ms) | Updated Bolt (ms) | C++ (ms) | Bolt/C++ | 95% interval |
|---|---:|---:|---:|---:|---:|
| `list-edit` | 18.18 | 17.93 | 32.19 | 0.557 | 0.458–0.608 |
| `list-materialized` | 19.38 | 19.89 | 16.18 | 1.230 | 1.183–1.332 |
| `list-search` | 15.44 | 10.69 | 10.94 | 0.978 | 0.914–1.009 |
| `dictionary-string` | 13.38 | 13.36 | 28.17 | 0.474 | 0.464–0.531 |
| `set-snapshot` | 428.10 | 410.50 | 197.49 | 2.079 | 1.583–2.372 |
| `queue-worklist` | 24.24 | 23.27 | 29.16 | 0.798 | 0.725–0.918 |
| `memory` | 41.31 | 39.54 | 106.82 | 0.370 | 0.363–0.397 |

### Clocks and threading

| Workload | Original Bolt (ms) | Updated Bolt (ms) | C++ (ms) | Bolt/C++ | 95% interval |
|---|---:|---:|---:|---:|---:|
| `clock-monotonic` | 133.92 | 104.56 | 113.72 | 0.919 | 0.900–0.936 |
| `atomic-add-load` | 49.70 | 49.61 | 24.45 | 2.029 | 1.979–2.095 |

## Conditions and interpretation

Measured on 26 November 2026 on Windows 11 x64, build 26300, with an AMD Ryzen 9 7900X. All three processes inherited affinity to logical CPU 10 and ran in rotating order. The host was shared with other work. File I/O used the operating system’s normal cache. Short cases are sensitive to startup and scheduling. The intervals describe variation within this run and do not correct for multiple comparisons.

Bolt used the native LLVM Release backend. C++ used Clang 23.1.2 with C++20, `-O3 -DNDEBUG` and the Microsoft STL (`_MSVC_STL_VERSION=145`, `_MSVC_STL_UPDATE=202604L`). The JSON includes SDK and executable fingerprints, compiler arguments, wall and process CPU samples. CPU times on short Windows programs can show coarse steps.

Printing writes 300,000 lines and checks all 2,541,668 stdout bytes. Bolt makes each line immediately visible. The first C++ run buffers output and flushes at the end. The second flushes on each line. The two RNGs use different algorithms and their timed loops check the same range, mean and balance. C++ implements Latin-1 conversion with `std::string` and `std::vector`. The timed atomic addition in Bolt includes checked arithmetic.

These 28 timed comparisons cover 27 Bolt workload programs. The timed SDK predates the final standalone string-counter fix and the last path, hex and BigInteger changes. The full 31-pair suite, including span slicing, lexical paths and thread creation, passed output and file checks on Linux x64 with the updated sources. The repository’s bundled Windows compiler was also rebuilt from those sources. Additional standard-library areas, including cryptography, JSON, arbitrary-precision arithmetic, sockets and subprocess management, have no head-to-head timings here. The suite checks real file artifacts, line output and operation-specific checksums. Details are in the [workload descriptions and reproduction instructions](../stdlib-parity/README.md) and [raw measurements](stdlib-cpp-windows-x64.json).
