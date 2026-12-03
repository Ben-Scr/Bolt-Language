# Direct 8-byte struct copies on Windows x64

The previous Bolt release took 101.92 ms against 96.66 ms for optimized C in the initial quiet check. Its elapsed-time ratio was 1.054 [1.043, 1.068]. This comparison reruns those same executables alongside two new Bolt builds.

The workload copies a record containing two 32-bit integers between elements of the same 1,024-record array and XORs the destination index into its first field. The copy-only control omits the XOR. A later iteration may read an earlier write, and source and destination may coincide. Each executable makes 268,438,528 copies.

## Quiet local results

| Workload | Median | Previous Bolt | Two changes only | Working tree | Clang C | Two changes / C [95% CI] | Working tree / C [95% CI] |
|---|---|---:|---:|---:|---:|---:|---:|
| Copy + field XOR | Elapsed ms | 99.61 | 84.05 | 36.58 | 95.94 | 0.876 [0.857, 0.907] | 0.381 [0.371, 0.393] |
| Copy + field XOR | Million cycles | 455.14 | 383.07 | 160.73 | 434.31 | 0.882 [0.861, 0.903] | 0.370 [0.360, 0.384] |
| Copy only | Elapsed ms | 65.67 | 57.72 | 33.84 | 58.84 | 0.981 [0.940, 1.020] | 0.575 [0.547, 0.621] |
| Copy only | Million cycles | 297.81 | 259.74 | 145.57 | 264.87 | 0.981 [0.948, 1.011] | 0.550 [0.531, 0.585] |

## What changed

Both Bolt and C already copied each record with an 8-byte load and store. The previous Bolt loop also maintained a byte-offset counter and masked the scaled address. The LLVM emitter now preserves the element index for eligible constant strides, letting x64 use its scaled addressing mode directly. In the copy-only loop LLVM also increased the unroll factor from two to four. Checked arithmetic keeps its original lowering. [LLVM emitter](../../src/native/IR.cpp)

On the original workload both previous compilers issued a second, overlapping 4-byte store for the XOR. Bolt now combines the copy and eligible field update into a single full-width store. The compiler checks that the records are plain, zero-initialized, and confined, and that the index and operand can be reread safely. The field mask follows the target layout. A constructor that exposes an element address, a borrowed element, and a captured array all retain narrow field writes. [Record lowering](../../src/native/lowering/StorageOptimizations.cpp)

The two-change build isolates these changes on the previous release source. The working tree also contains a loop optimization that splits wrapped array indexing into contiguous ranges. LLVM vectorized part of its copy-and-XOR loop, processing four records per iteration. Its extra improvement includes that separate work. [Wrapped-index lowering](../../src/native/lowering/CircularArrayLoop.inc)

## Reproduction and verification

In both the [Bolt fixture](../performance/cases/struct-copy-small.bolt) and [C fixture](../performance/cases/struct-copy-small.c), change the pass limit from 2,048 to 262,147. To reproduce the copy-only control, also delete the line updating the destination field after the copy. Original and copy-only checksums were 442367 and 238592. An independent model computed both and all 208 accepted executions matched.

```powershell
bolt compile copy8.bolt --release --backend llvm --runtime-dir <SDK> --require-native --rebuild -o bolt-copy.exe
clang -std=c11 -O3 -DNDEBUG -ffp-contract=off -fuse-ld=lld copy8.c -o clang-copy.exe
```

Each workload ran on logical CPU 18 of a Ryzen 9 7900X with Windows x64, LLVM and Clang 23.1.2. Two warm-up groups preceded 24 measured groups covering all 24 execution orders once. Each group required ten prior seconds at or below 10% mean host CPU, a group mean at or below 15%, peaks at or below 30%, and no detected competing Windows or WSL builds, tests, or benchmarks. The monitor rejected 0 overlapping or noisy groups. Elapsed time includes process startup. Intervals use 4,000 paired bootstrap resamples of the ratio of medians. [Samples and binary hashes](native-eight-byte-struct-copy-windows-x64.json)

The previous, two-change and working-tree Bolt compiler hashes start with `F1F538A1`, `A894847F` and `25CB7920`. Windows behavior, native-unit and Fast-codegen tests passed in both final builds. Linux x64 passed the native-unit suite. Hosted and runtime-free LLVM builds on both systems matched an independent model of 170 final fields across 8-, 12- and 20-byte records. The packed-stride regression also covers three-byte elements and negative pointer offsets.
