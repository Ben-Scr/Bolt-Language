# Short path construction and 96-byte struct copies on Windows x64

Bolt built 500,000 paths from four UTF-8 fragments and sampled a data-dependent byte from each. The 96-byte workload copied whole records among 1,024 array elements for 262,147 passes, updated one field after each assignment, and summed all twelve fields. All variants returned the expected values of 4264897521 and 1696767.

## Compiler changes

The C path program uses a fixed local byte buffer. The previous Bolt code allocated an owning string for each join and exposed its bytes through the writable-string API. The new runtime-free LLVM lowering uses frame storage for up to 64 bytes when all pointer uses read local bytes by value. It reads the resulting data and length directly. Longer joins take the owning path. Strings and pointers that escape, change, or can be shared retain the original behavior.

The archived hosted Bolt copy loop used separate 8-byte transfers at offsets 0 and 88 and used five 16-byte transfers starting at offsets 8, 24, 40, 56 and 72. Clang used six transfers starting at 0, 16, 32, 48, 64 and 80. The hosted compiler at the beginning of this pass already produced those six transfers. The Windows runtime-free compiler still lowered the record to a single 768-bit integer, which LLVM split after the first-field update. It now emits a vector of 64-bit words for eligible copies whose size is a multiple of 16. Loads and stores retain byte alignment. Potentially overlapping assignments of large plain records up to 128 bytes use a private snapshot at these sizes. An 88-byte diagnostic regressed with this optimization, so uneven strides keep the previous lowering.

## Quiet-host measurements

The matched compiler was built from the source at the start of this pass. The final compiler adds the path and copy changes to that snapshot. The archived column uses the prior report’s binaries. The runtime-free copy was added in this pass.

### Median elapsed milliseconds

| Workload | Archived Bolt | Matched Bolt | Final Bolt | Clang C | Final / matched [95%] | Final / C [95%] |
|---|---:|---:|---:|---:|---:|---:|
| Short paths, runtime-free | 36.38 | 23.78 | 11.68 | 14.27 | 0.491 [0.431, 0.594] | 0.819 [0.683, 1.081] |
| 96-byte copy, hosted | 568.40 | 321.51 | 321.45 | 321.62 | 1.000 [0.997, 1.003] | 0.999 [0.997, 1.004] |
| 96-byte copy, runtime-free | — | 412.96 | 319.67 | 321.65 | 0.774 [0.772, 0.778] | 0.994 [0.991, 0.998] |

### Median process cycles in millions

| Workload | Archived Bolt | Matched Bolt | Final Bolt | Clang C | Final / matched [95%] | Final / C [95%] |
|---|---:|---:|---:|---:|---:|---:|
| Short paths, runtime-free | 157.26 | 100.89 | 44.60 | 56.53 | 0.442 [0.381, 0.536] | 0.789 [0.655, 1.050] |
| 96-byte copy, hosted | 2656.19 | 1496.79 | 1497.28 | 1496.83 | 1.000 [0.998, 1.002] | 1.000 [0.997, 1.003] |
| 96-byte copy, runtime-free | — | 1925.47 | 1488.03 | 1496.83 | 0.773 [0.771, 0.775] | 0.994 [0.992, 0.997] |

The matched-to-final comparison shows a 55.8% cycle reduction for short paths and a 22.7% reduction for runtime-free copies. The path median favored Bolt over C, but the paired 95% interval included equality. The hosted copy tracked C throughout this pass. The runtime-free copy finished 0.6% ahead of C on this machine.

The machine was an AMD Ryzen 9 7900X running Windows x64. Clang 23.1.2 used C11, `-O3 -DNDEBUG -ffp-contract=off`, the default x86-64 ISA and LLD. Bolt used LLVM Release and `--require-native`; runtime-free workloads also used `--no-runtime`. Every workload had two warm-up groups and 24 measured groups with balanced variant order. Elapsed time and process cycles cover launch through exit.

Each group required ten seconds of quiet before the first launch, with average whole-host utilization at most 10%. The Windows and Ubuntu WSL monitors checked for competing compilers, tests and benchmarks. Groups with a detected competitor, an average above 15% during the group, or a utilization sample above 30% were rejected and retried. Median group utilization across accepted measurements was 6.9%. Of the groups launched, 0 were rejected. Intervals use paired bootstrap resampling.

## Reproduction

Use the [short-path Bolt fixture](../performance/cases/string-concat.bolt) and its [C control](../performance/cases/string-concat.c) unchanged. In the [wide-copy Bolt fixture](../performance/cases/struct-copy-wide.bolt) and its [C control](../performance/cases/struct-copy-wide.c), change the pass limit from 2,048 to 262,147 before building. All other source lines match.

~~~powershell
bolt compile path.bolt --release --backend llvm --no-runtime --require-native --rebuild -o path.exe
bolt compile copy96.bolt --release --backend llvm --require-native --rebuild -o copy96.exe
bolt compile copy96.bolt --release --backend llvm --no-runtime --require-native --rebuild -o copy96-standalone.exe
clang -std=c11 -O3 -DNDEBUG -ffp-contract=off -fuse-ld=lld path.c -o path-c.exe
clang -std=c11 -O3 -DNDEBUG -ffp-contract=off -fuse-ld=lld copy96.c -o copy96-c.exe
~~~

Compiler SHA-256 prefixes were `678E0423` for the archived build, `A50880CE` for the matched build and `F1F538A1` for the revised build.
