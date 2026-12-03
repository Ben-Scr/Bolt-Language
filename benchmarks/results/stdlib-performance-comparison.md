# Bolt standard library performance on Windows and Ubuntu x64

The latest 25-pair comparison found lower Bolt medians in 35 of 43 Windows workloads. Hosted string concatenation took 9.19 ms against 13.53 ms for C. On Ubuntu, Bolt and OpenSSL transformed 96 MiB of ChaCha20 in 17.00 and 17.15 ms respectively. [Full results, confidence intervals and remaining C wins](stdlib-c-gap-round3.md)

The December 3 follow-up measured the same 43 workloads again. The checkout had 30 lower medians in the 25-run checkout-versus-C confirmation and 27 in the four-way comparison. ChaCha20 ran 2.35 times faster than the matched Bolt baseline. [Follow-up results and remaining C gaps](stdlib-c-gap-comparison.md)

## Earlier published comparison

The updated Bolt SDK had lower median wall time than optimized C11 in **28 of 43** Windows workloads. The baseline had lower medians in 28. Paired 95% bootstrap intervals favored Bolt in 14 cases and C in 2. The other 27 intervals included parity. Against the Bolt baseline, 3 intervals favored the update and 0 favored the baseline. [Per-run samples and executable fingerprints](stdlib-performance-comparison-windows-x64.json)

## What changed

- Hosted and standalone strings grow geometrically during repeated appends when ownership permits. Standalone ASCII and UTF-8 decoders validate blocks of bytes, hosted decoding uses the runtime validator, and Base64URL emits the requested alphabet and padding in one pass.
- Multi-limb BigInteger division estimates and corrects each quotient digit in place. Seeded byte fills write complete eight-byte groups before handling the tail. SortedDictionary and SortedSet recognize ascending numeric insertions.
- Standalone binary streams transfer scalar values directly, pipe readers append whole blocks, and already normalized paths avoid splitting and rebuilding. ECS queries resolve component pools once per scan and recheck saved handles during stable iteration.
- ChaCha20 reuses the initial key and nonce state. Scoped IP addresses parse without allocating substrings. The memory arenas skip blocks known to be too small while preserving first-fit order. Other changes reduce repeated work in calendar conversion, date formatting, environment preparation, reflection, span comparisons and uncontended mutex acquisition.

## Windows C11 comparison

Both SDKs were built from commit `a870d69` on a Ryzen 9 7900X. The updated SDK includes this standard library pass. Concurrent compiler, editor and JSON work in the checkout was excluded from this pair. Bolt used LLVM 23.1.2 Release. The regular C11 controls used Clang 23.1.2 with `-O3 -DNDEBUG -ffp-contract=off`. Each executable had two warmups and 15 interleaved measured runs pinned to logical CPU 10. Times include process startup and exit. The runner verified every output against the suite’s fixed oracle. Other builds and tests shared the host. Short-running programs showed substantial scheduling variation. The intervals are per workload.

| Workload | Previous Bolt (ms) | Updated Bolt (ms) | C (ms) | Updated Bolt / C, 95% interval |
|---|---:|---:|---:|---:|
| `arithmetic` | 426.31 | 429.82 | 448.88 | 0.91–1.01 |
| `array-equality` | 542.26 | 532.74 | 23.55 | 18.90–28.45 |
| `ascii-utf8-decode` | 8117.58 | 83.09 | 78.65 | 0.49–1.90 |
| `base64url-encode` | 40.65 | 29.04 | 16.49 | 1.32–2.09 |
| `buffer` | 12.22 | 12.20 | 14.49 | 0.79–1.07 |
| `buffer-long` | 11.05 | 10.32 | 361.19 | 0.02–0.04 |
| `buffer-record-add` | 16.07 | 23.62 | 12.88 | 0.69–2.66 |
| `buffer-record-add-long` | 33.64 | 43.58 | 92.02 | 0.35–1.42 |
| `buffer-truncate` | 14.76 | 13.96 | 14.21 | 0.77–1.15 |
| `buffer-truncate-long` | 196.66 | 188.22 | 217.71 | 0.58–0.99 |
| `constant-divisor` | 49.10 | 48.64 | 49.73 | 0.96–1.03 |
| `dictionary-string` | 70.46 | 55.57 | 138.85 | 0.23–0.61 |
| `dictionary-string-long` | 485.71 | 422.85 | 1480.51 | 0.24–0.35 |
| `float-parse` | 334.17 | 329.47 | 442.90 | 0.56–0.88 |
| `fp-integrate` | 354.92 | 345.45 | 352.53 | 0.79–1.39 |
| `indirect-array` | 512.85 | 515.68 | 640.47 | 0.64–1.12 |
| `list-edit` | 99.79 | 92.23 | 114.29 | 0.61–1.45 |
| `list-edit-long` | 159.75 | 113.53 | 347.38 | 0.28–0.36 |
| `list-fill-clear` | 42.77 | 86.40 | 62.88 | 0.22–3.98 |
| `list-materialized` | 22.91 | 27.87 | 23.68 | 0.64–2.17 |
| `list-search` | 84.39 | 138.17 | 94.61 | 0.59–1.89 |
| `list-search-long` | 327.68 | 336.09 | 1391.41 | 0.21–0.34 |
| `list-search-u64` | 677.72 | 769.32 | 861.81 | 0.78–1.19 |
| `memory` | 35.96 | 36.61 | 103.17 | 0.34–0.37 |
| `memory-long` | 272.45 | 270.10 | 1007.13 | 0.23–0.35 |
| `pointers` | 102.85 | 105.26 | 102.28 | 0.91–1.24 |
| `queue-worklist` | 23.03 | 25.25 | 30.16 | 0.70–1.00 |
| `queue-worklist-long` | 146.57 | 120.49 | 265.51 | 0.41–0.51 |
| `span-copy` | 35.84 | 35.95 | 201.69 | 0.16–0.20 |
| `string-affixes` | 53.38 | 35.52 | 30.59 | 0.58–2.07 |
| `string-append` | 96.26 | 21.10 | 23.75 | 0.34–1.55 |
| `string-concat` | 66.40 | 56.65 | 45.46 | 0.46–2.69 |
| `string-equality` | 138.69 | 80.59 | 149.95 | 0.36–2.04 |
| `struct-buffer` | 31.20 | 22.85 | 22.44 | 0.76–3.47 |
| `struct-copy-small` | 64.46 | 89.33 | 67.98 | 0.68–2.87 |
| `struct-copy-wide` | 108.83 | 96.27 | 84.12 | 0.46–2.53 |
| `struct-values` | 363.20 | 277.84 | 257.63 | 0.57–1.77 |
| `struct-zero` | 384.92 | 331.10 | 344.73 | 0.63–1.18 |
| `text-encoding` | 14.89 | 14.32 | 15.47 | 0.69–1.23 |
| `utf8-index` | 65.62 | 54.13 | 39.95 | 0.65–4.06 |
| `utf8-index-long` | 351.03 | 415.94 | 423.76 | 0.75–1.58 |
| `utf8-roundtrip` | 60.21 | 25.96 | 127.37 | 0.16–0.82 |
| `utf8-roundtrip-long` | 118.40 | 120.61 | 1054.42 | 0.07–0.28 |

The raw data also includes two controls added by concurrent compiler work. The separate working-checkout run in the profile data shows the combined changes for `array-equality`, `constant-divisor`, `string-append` and `string-concat`. [Working-checkout samples](stdlib-performance-profiles.json)

## Focused comparisons

Windows medians below use 15 interleaved samples after two warmups on logical CPU 18. The byte-fill program uses standalone Bolt. The C byte-fill controls use the same SplitMix64 sequence. The C division control uses OpenSSL 3.5.5 and includes decimal conversion. The C sorted map grows a contiguous array and recognizes ascending keys. [Bolt and C source programs](../stdlib-parity/profiles/) · [Timings and compiler commands](stdlib-performance-profiles.json)

| Workload | Previous Bolt (ms) | Updated Bolt (ms) | C (ms) |
|---|---:|---:|---:|
| `big-integer-division` | 318.34 | 27.30 | 22.62 |
| `random-next-bytes` | 61.52 | 22.32 | 33.13, or 18.23 with `-march=native` |
| `sorted-insertion` | 108.66 | 49.89 | 18.06 |

On Ubuntu x64 under WSL2, standalone LLVM 21.1.8 and Clang 21.1.8 with OpenSSL 3.5.5 produced matching checksums. These are medians of 15 alternating runs after two warmups on logical CPU 19. [Linux samples and checksums](stdlib-performance-profiles.json)

| Workload | Updated Bolt (ms) | C with OpenSSL (ms) |
|---|---:|---:|
| `chacha20` | 564.19 | 32.21 |
| `big-integer-division` | 11.60 | 6.99 |

Windows standalone profiles also measured full path normalization at 189.67 → 50.71 ms, a binary stream round trip at 95.92 → 71.27 ms, and a 2 MiB pipe read at 60.64 → 47.18 ms. Each used 21 measured pairs. Nine-pair runs measured 96 MiB of ChaCha20 transformation at 1,127 → 251 ms and 900,000 IP address parse-and-format operations at 1,583 → 1,021 ms. An ECS query reading two components across 1,536 matching entities took 440 → 323 ms across 11 runs. These are before-and-after Bolt comparisons. [Raw profile samples](stdlib-performance-profiles.json)

## Verification

The matched SDK passed eight Windows and six Ubuntu x64 CTest targets. Seven additional fixtures passed in Fast JIT, LLVM Release JIT and LLVM Release AOT on Windows. The separate working-checkout Release build passed all ten behavior suites and the runtime-free ECS ownership and iteration fixture.

BigInteger quotients and remainders matched Python on 275 inputs. Text checks covered malformed UTF-8 diagnostics, embedded NULs and independent Base64 vectors. Random-byte checks covered partial words, generator state and array copies. An initial sorted-insertion experiment slowed shuffled keys and was replaced before the final build. A proposed non-power-of-two hash reduction produced inconsistent results and was dropped. [Hash reservation profile](../stdlib-parity/profiles/hash-reserve.bolt)

## Reproduction

Run the regular workloads from the repository root with baseline and updated Release SDKs and a C11 compiler. Pin the invoking process to one CPU to repeat the affinity setting.

```powershell
python benchmarks/performance/suite.py --regular --before path/to/baseline/bolt.exe --bolt path/to/updated/bolt.exe --cc clang --cflag=-ffp-contract=off --warmup 2 --runs 15 --json regular.json
```

For the OpenSSL stream comparison, compile the Bolt profile with `--release --backend llvm --no-runtime` and pass `stream` to the executable. Build the matching C control with `clang -std=c11 -O3 chacha20-transform.c -lcrypto`. Both print `49712`. The two BigInteger profiles take no arguments and print `311555`. [Profile sources](../stdlib-parity/profiles/)
