# Bolt standard library performance after the ChaCha20 and concatenation changes

Bolt had lower median wall time in **35 of 43** Windows workloads, compared with 30 in the preceding published comparison. Paired 95% intervals favored Bolt in 30 workloads, favored C on `string-append`, and included parity in the remaining 12. Bolt used fewer median process cycles in 34 workloads. [All samples, build commands and fingerprints](stdlib-c-gap-round3-windows-x64.json)

## ChaCha20 and string concatenation

The Ubuntu x64 benchmark transforms 96 MiB in 384 calls, allocates a fresh result for each call and checks the same output on every execution. On the final checkout, 25 paired runs gave **17.00 ms for Bolt and 17.15 ms for OpenSSL 3.5.5**, with a Bolt/OpenSSL 95% interval of 0.986–1.007. The same final executable hashes gave 18.25 ms for Bolt and 17.96 ms for OpenSSL in the preceding session (0.958–1.081 interval). The earlier optimization snapshot measured 16.49 and 16.45 ms (0.996–1.011 interval). In the matched 15-round comparison, the turn-start Bolt executable took 100.96 ms, the optimized cipher took 16.87 ms and OpenSSL took 16.87 ms. Each executable returned 49712 on every run.

The two integrated Ubuntu SDKs used Clang 21 for the compiler and GCC for one language-server translation unit because Clang rejected its nested optional initialization. The builds used the frozen source files from the corresponding Windows runs. [Linux samples and executable fingerprints](stdlib-c-gap-round3-profiles.json)

Release LLVM selects an AVX2 or AVX-512 kernel when x86 hardware and OS register support allow it. Each kernel transforms separate input and output buffers in one pass. Portable Bolt handles other targets and the tail. RFC vectors, counter exhaustion, input preservation, differential ciphertext and misaligned data were checked. [ChaCha20 source](../../stdlib/System/Security/Cryptography/ChaCha20.bolt) · [Native kernels](../../src/native/ChaCha20IR.inc)

The unchanged hosted string-concat workload took **9.19 ms for Bolt and 13.53 ms for C** in the full rerun, with a paired interval of 0.673–0.686. Short joins whose result is only borrowed for reading can use bounded stack storage. Longer or escaping results retain owning string semantics. Separate 21-round tests on CPUs 14 and 16 found fewer Bolt process cycles than C on both. [Focused profiles](stdlib-c-gap-round3-profiles.json)

## All 43 Windows workloads

Each row uses the same archived source and exact C executable as the prior comparison. An initial full run found 35 lower Bolt medians and prompted further work on append, affixes and struct-buffer. The snapshot with those follow-up changes had 36 lower Bolt medians, 31 intervals favoring Bolt and zero favoring C. A separate active chat then changed 28 files in the shared checkout, including runtime text storage and loop lowering. That checkout had 38 lower medians, but a newly added loop optimization displaced the faster index calculation. An 11-pair test restored the faster ordering and cut median process cycles from 684.64 million to 333.10 million on long UTF-8 indexing, versus 901.85 million for C. The table shows the full rerun after applying that priority fix to the 22:10 CET checkout snapshot. All four 43-workload runs are in the Windows data file.

The host was an AMD Ryzen 9 7900X running Windows 11. C was built with Clang C11, -O3, -DNDEBUG and -ffp-contract=off. The runner verified every executable fingerprint and expected output, pinned child processes to logical CPU 10, alternated the measurement order in balanced pairs and retained 25 rounds after two warmups. Wall time includes process startup. Intervals use 4,000 paired bootstrap resamples of the ratio of medians. Short programs are particularly sensitive to startup variation. [Previous results](stdlib-c-gap-comparison.md)

| Workload | Bolt (ms) | C (ms) | Bolt / C | Paired 95% interval |
|---|---:|---:|---:|---:|
| `span-copy` | 22.24 | 110.43 | 0.201 | 0.196–0.210 |
| `text-encoding` | 5.25 | 5.12 | 1.025 | 0.985–1.056 |
| `base64url-encode` | 7.92 | 7.84 | 1.010 | 0.987–1.026 |
| `ascii-utf8-decode` | 10.85 | 13.45 | 0.806 | 0.759–0.841 |
| `struct-copy-small` | 6.11 | 6.02 | 1.016 | 0.983–1.053 |
| `struct-copy-wide` | 7.97 | 7.84 | 1.016 | 0.992–1.047 |
| `string-affixes` | 9.56 | 9.42 | 1.016 | 0.959–1.125 |
| `string-concat` | 9.19 | 13.53 | 0.679 | 0.673–0.686 |
| `string-append` | 5.34 | 5.16 | 1.034 | 1.017–1.047 |
| `list-fill-clear` | 4.81 | 5.38 | 0.894 | 0.873–0.938 |
| `list-materialized` | 8.48 | 8.83 | 0.960 | 0.919–1.006 |
| `buffer-record-add` | 5.00 | 5.44 | 0.919 | 0.911–0.936 |
| `buffer-record-add-long` | 5.50 | 7.30 | 0.753 | 0.713–0.780 |
| `arithmetic` | 390.83 | 409.37 | 0.955 | 0.954–0.956 |
| `constant-divisor` | 42.42 | 42.61 | 0.996 | 0.952–1.005 |
| `array-equality` | 8.40 | 9.83 | 0.855 | 0.832–0.865 |
| `pointers` | 79.90 | 91.60 | 0.872 | 0.861–0.885 |
| `memory` | 34.32 | 96.98 | 0.354 | 0.342–0.379 |
| `memory-long` | 227.55 | 744.23 | 0.306 | 0.304–0.307 |
| `buffer` | 5.13 | 6.09 | 0.842 | 0.809–0.864 |
| `buffer-long` | 9.59 | 248.37 | 0.039 | 0.037–0.042 |
| `buffer-truncate` | 7.14 | 7.13 | 1.002 | 0.991–1.018 |
| `buffer-truncate-long` | 137.73 | 139.20 | 0.990 | 0.984–0.995 |
| `struct-buffer` | 9.52 | 9.58 | 0.994 | 0.901–1.106 |
| `struct-zero` | 19.61 | 125.96 | 0.156 | 0.148–0.159 |
| `queue-worklist` | 8.44 | 13.12 | 0.643 | 0.623–0.703 |
| `utf8-index-long` | 73.03 | 193.25 | 0.378 | 0.374–0.382 |
| `list-edit-long` | 48.95 | 203.18 | 0.241 | 0.239–0.246 |
| `dictionary-string-long` | 163.93 | 824.80 | 0.199 | 0.198–0.200 |
| `queue-worklist-long` | 61.58 | 132.13 | 0.466 | 0.464–0.470 |
| `list-search-long` | 134.52 | 479.76 | 0.280 | 0.278–0.282 |
| `list-search-u64` | 439.16 | 507.88 | 0.865 | 0.819–0.902 |
| `utf8-roundtrip-long` | 9.37 | 311.73 | 0.030 | 0.026–0.032 |
| `struct-values` | 82.40 | 81.90 | 1.006 | 0.996–1.015 |
| `float-parse` | 108.22 | 155.07 | 0.698 | 0.694–0.703 |
| `fp-integrate` | 153.56 | 153.72 | 0.999 | 0.996–1.004 |
| `indirect-array` | 133.39 | 142.69 | 0.935 | 0.932–0.940 |
| `string-equality` | 18.48 | 25.12 | 0.736 | 0.686–0.824 |
| `utf8-roundtrip` | 9.18 | 26.14 | 0.351 | 0.295–0.408 |
| `utf8-index` | 7.53 | 8.14 | 0.926 | 0.860–1.012 |
| `list-search` | 7.48 | 10.75 | 0.696 | 0.650–0.739 |
| `list-edit` | 11.49 | 24.49 | 0.469 | 0.451–0.504 |
| `dictionary-string` | 14.10 | 34.61 | 0.407 | 0.400–0.434 |

## Previous C wins

Previously C-faster workloads now showing lower Bolt medians are `buffer-record-add-long`, `buffer-truncate-long`, `string-concat`, `string-equality`, `struct-zero`, `utf8-index`, `utf8-index-long`. Previously Bolt-faster workloads now showing lower C medians are `buffer-truncate`, `string-affixes`. C had a lower median in 8 workloads (`base64url-encode`, `buffer-truncate`, `string-affixes`, `string-append`, `struct-copy-small`, `struct-copy-wide`, `struct-values`, `text-encoding`).

The separate 11-pair turn-start comparison on CPU 12 measures how the completed optimization snapshot changed on the 13 previous C wins, before the 28 additional checkout edits. The interval compares that snapshot with turn-start Bolt. The C column in the full table comes from the independently pinned 25-pair run.

| Workload | Turn-start Bolt (ms) | Optimization snapshot (ms) | Snapshot / turn start, 95% interval |
|---|---:|---:|---:|
| `text-encoding` | 8.93 | 7.92 | 0.721–1.494 |
| `base64url-encode` | 11.33 | 10.50 | 0.848–0.968 |
| `struct-copy-small` | 11.81 | 13.04 | 0.766–1.237 |
| `struct-copy-wide` | 10.49 | 10.39 | 0.860–1.091 |
| `string-concat` | 24.34 | 12.09 | 0.413–0.539 |
| `string-append` | 6.84 | 6.37 | 0.837–0.976 |
| `buffer-record-add-long` | 5.04 | 5.05 | 0.952–1.026 |
| `buffer-truncate-long` | 137.99 | 138.00 | 0.993–1.008 |
| `struct-zero` | 129.04 | 19.55 | 0.133–0.157 |
| `utf8-index-long` | 194.20 | 72.85 | 0.371–0.378 |
| `struct-values` | 81.58 | 82.31 | 0.964–1.025 |
| `string-equality` | 24.89 | 18.66 | 0.684–0.790 |
| `utf8-index` | 5.96 | 5.61 | 0.835–0.989 |

## Focused measurements and checks

In the 67 MB Base64URL test, hosted Bolt improved from 85.31 to 64.36 ms, versus 71.85 ms for C. On sustained mixed text encoding it improved from 94.45 to 84.39 ms, versus 93.16 ms for C. Smaller payloads still favored C at several sizes. The vector kernels passed 2,064 guard-page cases on each of Windows and Linux x86-64. ARM64 codec code was generated and its target guards checked. [Codec samples](stdlib-c-gap-round3-profiles.json)

Grouped byte comparisons reduced process cycles on the four-million-comparison string equality fixture from 115.99 million to 80.63 million, versus 113.29 million for C. At 48 million comparisons, Bolt fell from 979.49 million cycles to 551.14 million, versus 1,005.15 million for C. The separate integer-array equality control had a final/baseline cycle interval of 0.992–1.010. [Equality samples](stdlib-c-gap-round3-profiles.json)

On the long UTF-8 indexing loop, the arithmetic change reduced measured thread cycles from 903.63 million to 305.57 million, versus 902.99 million for C. On string append the first in-place runtime change reduced them from 7.94 million to 4.97 million. On a subsequent 25-round comparison with the same compiler, using verified spare string capacity reduced 3.97 million cycles to 2.01 million, versus 1.55 million for C. A separate 30-round whole-process run returned a 5.374 ms median for both Bolt and C. Both used unchanged checksums. These focused measurements exclude process startup. [Loop and append samples](stdlib-c-gap-round3-profiles.json)

For prefix and suffix checks, a nonempty literal can return false immediately on a null string. On the sustained 48-million-iteration control this reduced 73.55 ms to 64.63 ms, versus 60.06 ms for C. The original fixture gave 9.53 ms for Bolt and 9.52 ms for C. [Affix samples](stdlib-c-gap-round3-profiles.json)

The aggregate changes split eligible circular traversals into contiguous ranges and reuse one released heap block of up to 4 MiB per execution context. Fresh arrays zero the entire visible payload on reuse. The tests cover arena ownership, aliased writes, overflow and unwinding. The sustained struct-buffer control remained slower at 5.08 ms for Bolt and 4.17 ms for C. Forwarding the original source for its snapshot copy yielded a cycle ratio of 0.998–1.014 against integrated Bolt and was discarded. [Circular traversal](../../src/native/lowering/CircularArrayLoop.inc) · [Storage ownership tests](../../tests/native/struct-buffer-ownership.bolt)

The completed optimization snapshot passed all seven selected CTest targets, 33 direct backend checks and 11 compatibility parity cases. The final shared-checkout Windows build passed the same seven CTest targets, 42 direct backend checks and 14 native parity cases. The final Ubuntu build also matched OpenSSL on all 163,808 differential ciphertext bytes across 64 tails.

## Repeating the comparison

From a Release SDK on Windows, the repository runner can rebuild the same 43 fixtures for C and Bolt. The published samples reused fingerprinted C executables and retained process-cycle counts as well as elapsed time. Replace the SDK path with the build under test.

```powershell
$cases = (Get-Content benchmarks/results/stdlib-c-gap-round3-windows-x64.json -Raw | ConvertFrom-Json).final_vs_c.cases.PSObject.Properties.Name
(Get-Process -Id $PID).ProcessorAffinity = 1024
python benchmarks/performance/suite.py --cases $cases --profiles c release --bolt path/to/bolt.exe --cc clang --cflag=-ffp-contract=off --warmup 2 --runs 25 --seed 59033 --json comparison.json
```

The Ubuntu control uses `clang -std=c11 -O3 chacha20-transform.c -lcrypto`. Build the Bolt profile with `--backend llvm --release --no-runtime --require-native` and run it with `stream`. Both print `49712`. [Bolt fixture](../stdlib-parity/profiles/chacha20.bolt) · [OpenSSL fixture](../stdlib-parity/profiles/chacha20-transform.c)
