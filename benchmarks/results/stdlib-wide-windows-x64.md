# Bolt standard library performance on Windows x64

A subsequent pass compared the updated SDK with this version across the same 38 regular C workloads and the 37 C++ library workloads. [Follow-up measurements and remaining gaps](stdlib-followup-windows-x64.md)

## Comparisons with C11

Bolt had a lower median runtime than optimized C in **23 of 38** workloads. The paired 95% bootstrap intervals favored Bolt in 16, favored C in 7, and included parity in 15. Four workloads met the suite’s 200 ms minimum median duration for both implementations. Shorter workloads include a larger contribution from process startup.

| Selected regular workloads | Previous Bolt (ms) | Updated Bolt (ms) | C11 (ms) |
|---|---:|---:|---:|
| Overlapping and disjoint span copies | 198.19 | 26.88 | 115.61 |
| String-key dictionary lookups, long | 167.09 | 161.40 | 828.57 |
| 32-bit list search, long | 168.78 | 225.87 | 472.25 |
| Queue worklist, long | 207.20 | 206.52 | 129.43 |
| Mixed float and double parsing | 647.88 | 642.67 | 151.66 |

The regular suite compiles each workload with Bolt LLVM Release and Clang C11 at `-O3 -DNDEBUG -ffp-contract=off`. Each executable must produce the workload’s expected output. Times include process startup and output. The runner shuffles implementation order within a round. This run used a Ryzen 9 7900X, logical CPU 16, two warmups and 15 measured rounds. Work elsewhere on the host continued during the measurements. The original Bolt SDK was built from the working tree at the start of this pass. The compiler and library were under concurrent development, so small changes between SDK snapshots have multiple possible causes. [Flags, fingerprints, all samples and paired intervals](stdlib-wide-c-windows-x64.json)

## Library workloads

Each row gives median whole-process time in milliseconds. Compare the three implementations within a row. The focused comparisons used separate runs on this host.

| Workload | Previous Bolt | Updated Bolt | Reference | Reference implementation |
|---|---:|---:|---:|---|
| Hosted substring search | 239.67 | 203.99 | 73.52 | C11 `strstr` on ASCII |
| Standalone substring search | 607.08 | 263.15 | 202.42 | C11 `strstr` on ASCII |
| SHA-256, 24 × 32 KiB | 78.60 | 13.39 | 11.54 | C calling Windows BCrypt |
| SHA-512, 24 × 32 KiB | 129.89 | 21.45 | 15.37 | C calling Windows BCrypt |
| Standalone struct-buffer snapshots | 867.06 | 109.77 | 14.87 | C17, reusing snapshot storage |
| Hash-set edits and snapshots | 382.73 | 145.27 | 214.90 | C++20 `std::unordered_set` |
| Atomic add and load | 47.16 | 22.67 | 20.29 | C++20 sequentially consistent atomics |
| Spectral power to decibels | 115.31 | 67.03 | 22.50 | C++20 `std::log10` |
| Standalone text-file stream | 205.70 | 63.36 | 18.58 | C++20 file streams |
| Hosted text-file stream | 23.77 | 23.87 | 17.70 | C++20 file streams |
| Standalone Latin-1 roundtrip | 97.30 | 63.62 | 16.12 | C++20 byte vector and UTF-8 string |

Bolt search returns Unicode scalar positions and accepts embedded NULs. The C search fixture uses ASCII and checks the same sequence of positions. The cryptography fixtures verify independent digest checksums. The struct-buffer comparison includes allocating an independent Bolt array for each snapshot. Bolt’s checked atomic addition retains its overflow check. [Text samples](stdlib-wide-text-windows-x64.json) · [SHA samples](stdlib-sha2-bcrypt-windows-x64.json) · [Collection samples and control details](collection-buffers-windows-x64.json) · [Hosted C++ comparisons](stdlib-wide-cpp-windows-x64.json) · [Standalone C++ comparisons](stdlib-wide-standalone-windows-x64.json)

## Other measured changes

Unfiltered ECS queries now read the live entity count directly, and filtered emptiness checks stop at the first match. In a focused test with the matching entity first among 8,192 entities, 120 repetitions of one count and two emptiness checks fell from 180.94 ms to 0.0063 ms. Queries whose first match comes later do more work. Process capture appends each successful pipe read in one operation. A two-stream test verified all 360,002 bytes, including partial reads. Process timings were too variable to establish an improvement.

On standalone decimal inputs from subnormal to near-maximum magnitude, 13 interleaved runs fell from 261.7 ms to 215.1 ms. The short-integer workload rose from 122.8 ms to 124.5 ms. Separate checks covered 16,639 integer inputs and 12,732 decimal inputs at both floating-point precisions.

The long integer list search also regressed. Its 32-bit inner loop had identical machine instructions in the two builds. In a controlled relink on CPU 14, changing the same object's placement moved the median between 168.1 ms and 212.4 ms. This result is sensitive to executable layout. [Raw timings, loop fingerprints and alignment experiment](list-search-layout-windows-x64.json)

## Reproduction

The rebuilt Windows SDK passed 988 native unit checks and the system-primitives suite. Focused runs also passed 45 Fast and LLVM parity checks, 24 standalone Debug and Release checks, and all 37 standard-library benchmark pairs against their output or file oracles. A final fix restored Windows integer output to host-supplied streams. The regular timing suite used ordinary process output.

### Commands

From the repository root, use separate SDK directories for the two Bolt builds. Use the same logical CPU and compiler flags when comparing runs.

```powershell
python benchmarks/performance/suite.py --regular --before C:/before/bin/bolt.exe --bolt C:/after/bin/bolt.exe --cc clang --cflag=-ffp-contract=off --warmup 2 --runs 15 --json regular.json
python benchmarks/stdlib-parity/run.py --cases atomic-add-load math-spectral-decibels text-stream --before C:/before/bin/bolt.exe --bolt C:/after/bin/bolt.exe --cxx clang++ --cpu 14 --warmup 2 --runs 15 --json hosted.json
python benchmarks/stdlib-parity/run.py --cases text-stream latin1-roundtrip --no-runtime --before C:/before/bin/bolt.exe --bolt C:/after/bin/bolt.exe --cxx clang++ --cpu 14 --warmup 2 --runs 15 --json standalone.json
```

For the regular suite, set processor affinity on the invoking process before launching Python. The standard-library parity runner provides its own `--cpu` option. The SHA workload has a separate [Windows BCrypt reproduction command](../performance/sha-windows/README.md).
