# Bolt standard library follow-up against C

Bolt had a lower median wall time in **30 of 43** Windows workloads in the final checkout-versus-C run. With 25 paired measurements per executable, 95% intervals favored Bolt in 17 cases, favored C for `string-concat`, and included parity in the other 25.

In the 15-round comparison of four builds, the **same checkout executables** had lower medians in 27 cases. The SDK with this pass’s selected changes had 28 and the turn-start SDK had 29. For the checkout, 18 intervals favored Bolt, two favored C and 23 included parity. Median process cycles were lower for the checkout in 28 cases. The earlier published run recorded 28 lower Bolt wall-time medians. [Windows samples, fingerprints and build commands](stdlib-c-gap-windows-x64.json)

## ChaCha20 against OpenSSL

The unchanged Ubuntu x64 benchmark under WSL2 encrypts 96 MiB in 384 calls of 256 KiB. Bolt fell from **244.85 to 104.16 ms**, a 2.35× speedup. OpenSSL 3.5.5 took **17.28 ms**, leaving a 6.03× gap. All three printed `49712`. The control executable matched the fingerprint in the previous comparison. The older 564.19 ms Bolt result came from a separate session. [Matched Ubuntu samples](stdlib-c-gap-profiles.json)

Bolt processes 16 independent counters in parallel in the bulk loop, and uses the scalar routine for the tail. Release disassembly showed packed adds, XORs and shifts in the round. Expanding the word selections to compile-time offsets slowed the matched run from 101.09 to 163.02 ms and was discarded. Linux verification covered RFC 8439 vectors, input preservation, decryption, counter exhaustion and 163,808 bytes of differential ciphertext across all 64 tail lengths. [Transform implementation](../../stdlib/System/Security/Cryptography/ChaCha20.bolt) · [Regression tests](../../tests/behavior/tests/stdlib/ChaCha20Transform.test.bolt)

## Windows comparison

All 15 previous median losses were investigated. In the four-way rerun 6 had lower Bolt medians (`array-equality`, `ascii-utf8-decode`, `buffer-record-add`, `list-materialized`, `list-search`, `pointers`). Previously faster rows with a higher final Bolt median are `buffer-truncate`, `constant-divisor`, `fp-integrate`, `string-append`, `string-equality`, `text-encoding`, `utf8-index-long`. Rows whose intervals now favor C are `string-concat`, `string-equality`.

The first integrated rerun had 31 lower Bolt medians. A second round of work targeted string concatenation and text encoding. The table gives the complete subsequent four-way rerun. The selected-changes column isolates this work from other compiler and runtime edits present in the checkout. Against the turn-start SDK, 3 final intervals favored the update, 2 favored the baseline and 38 included parity. The two slower checkout rows were string-append and utf8-index-long. On those rows the selected-changes SDK used 35.91M and 936.94M median process cycles, versus 35.47M and 934.64M at turn start. [First rerun and focused measurements](stdlib-c-gap-profiles.json)

| Workload | Turn-start Bolt (ms) | Selected changes (ms) | Checkout (ms) | C (ms) | Checkout / C, paired 95% interval | Two-way confirmation, Bolt / C |
|---|---:|---:|---:|---:|---:|---:|
| `arithmetic` | 467.36 | 472.92 | 458.61 | 481.33 | 0.93–1.00 | 0.92 |
| `array-equality` | 30.13 | 24.31 | 23.42 | 29.97 | 0.68–1.14 | 0.88 |
| `ascii-utf8-decode` | 17.15 | 15.67 | 16.26 | 19.48 | 0.78–0.86 | 0.89 |
| `base64url-encode` | 23.62 | 17.13 | 16.66 | 16.16 | 0.89–1.26 | 1.01 |
| `buffer` | 11.70 | 12.23 | 12.49 | 14.62 | 0.77–0.97 | 0.81 |
| `buffer-long` | 11.08 | 11.44 | 10.54 | 311.08 | 0.03–0.04 | 0.11 |
| `buffer-record-add` | 9.82 | 9.72 | 9.96 | 10.59 | 0.87–1.03 | 0.99 |
| `buffer-record-add-long` | 9.22 | 9.01 | 9.01 | 11.38 | 0.71–0.90 | 1.04 |
| `buffer-truncate` | 14.88 | 13.83 | 14.26 | 13.55 | 0.99–1.13 | 0.98 |
| `buffer-truncate-long` | 146.78 | 146.82 | 147.47 | 148.23 | 0.94–1.01 | 1.10 |
| `constant-divisor` | 61.02 | 64.04 | 63.99 | 60.84 | 0.93–1.18 | 0.96 |
| `dictionary-string` | 57.42 | 70.59 | 63.22 | 105.22 | 0.52–0.86 | 0.46 |
| `dictionary-string-long` | 302.25 | 311.70 | 298.95 | 1248.22 | 0.23–0.27 | 0.24 |
| `float-parse` | 212.70 | 227.94 | 236.89 | 348.38 | 0.41–0.92 | 0.73 |
| `fp-integrate` | 156.13 | 156.83 | 157.99 | 157.15 | 0.97–1.02 | 0.99 |
| `indirect-array` | 166.96 | 163.06 | 163.26 | 175.93 | 0.90–1.02 | 0.92 |
| `list-edit` | 54.00 | 54.65 | 41.56 | 58.57 | 0.55–1.49 | 0.52 |
| `list-edit-long` | 49.92 | 51.07 | 49.77 | 207.89 | 0.23–0.25 | 0.28 |
| `list-fill-clear` | 8.67 | 8.07 | 8.02 | 7.90 | 0.80–1.11 | 0.93 |
| `list-materialized` | 11.18 | 11.16 | 11.30 | 11.84 | 0.88–1.05 | 0.96 |
| `list-search` | 23.89 | 25.52 | 24.39 | 30.30 | 0.68–0.91 | 0.64 |
| `list-search-long` | 225.91 | 229.63 | 238.38 | 945.60 | 0.22–0.31 | 0.25 |
| `list-search-u64` | 549.18 | 537.52 | 639.49 | 696.24 | 0.76–0.93 | 0.82 |
| `memory` | 47.85 | 47.36 | 49.87 | 135.39 | 0.34–0.43 | 0.41 |
| `memory-long` | 254.82 | 254.24 | 259.59 | 859.87 | 0.29–0.32 | 0.34 |
| `pointers` | 116.95 | 98.11 | 99.17 | 108.77 | 0.82–1.41 | 0.86 |
| `queue-worklist` | 13.65 | 13.62 | 14.72 | 18.64 | 0.71–0.82 | 0.82 |
| `queue-worklist-long` | 154.93 | 117.81 | 119.71 | 277.78 | 0.33–0.52 | 0.48 |
| `span-copy` | 31.98 | 29.51 | 30.53 | 132.48 | 0.21–0.23 | 0.27 |
| `string-affixes` | 12.80 | 12.95 | 12.90 | 12.00 | 0.98–1.19 | 0.99 |
| `string-append` | 10.11 | 10.58 | 10.86 | 10.23 | 0.96–1.15 | 1.26 |
| `string-concat` | 34.96 | 28.52 | 28.50 | 18.80 | 1.42–1.53 | 1.30 |
| `string-equality` | 38.71 | 40.08 | 38.75 | 37.19 | 1.03–1.11 | 1.06 |
| `struct-buffer` | 16.41 | 16.28 | 16.05 | 15.73 | 0.99–1.09 | 0.96 |
| `struct-copy-small` | 12.70 | 12.61 | 12.78 | 12.59 | 0.95–1.11 | 1.03 |
| `struct-copy-wide` | 14.07 | 14.19 | 13.73 | 13.50 | 0.95–1.11 | 1.00 |
| `struct-values` | 153.89 | 187.89 | 184.71 | 183.14 | 0.83–1.46 | 1.27 |
| `struct-zero` | 153.58 | 152.54 | 150.41 | 151.85 | 0.97–1.04 | 1.05 |
| `text-encoding` | 13.20 | 12.52 | 12.72 | 12.52 | 0.96–1.11 | 1.07 |
| `utf8-index` | 23.02 | 25.07 | 25.86 | 24.77 | 0.91–1.59 | 1.34 |
| `utf8-index-long` | 202.27 | 202.78 | 206.86 | 203.28 | 1.00–1.03 | 1.14 |
| `utf8-roundtrip` | 16.92 | 15.05 | 16.89 | 53.08 | 0.26–0.42 | 0.32 |
| `utf8-roundtrip-long` | 103.31 | 99.65 | 101.47 | 631.53 | 0.03–0.22 | 0.03 |

## What changed in the measured workloads

- **Sustained equality.** Increasing the array comparison loop from 20,000 to 600,000 iterations yielded 195.22 ms before, 114.28 ms after and 185.35 ms in C. The standalone Bolt build took 116.30 ms. All returned 300,000 matches. [Array samples](stdlib-c-gap-profiles.json)
- **Integer-array equality.** The checkout already used bulk comparison for scalar arrays. This explains much of the change from the earlier published 532.74 ms result. Release now retains the length and data of private integer arrays and compares independent 64-byte groups, then words and tail bytes. Floating-point elements and multidimensional shapes retain their existing equality semantics.
- **Strings and encoding.** Read-only concatenation chains and consecutive appends to a fresh local can share one allocation. Hosted Unicode indexing prepares its scalar view directly. Base64 groups reads and writes, and ASCII prefix validation scans blocks. A longer text-encoding workload exposed Base64 decode costs. A 3,600-pass run took 372.87 ms in the first-pass SDK, 205.29 ms with independently developed hex and whitespace changes, and 75.65 ms with the additional contiguous-quartet decoder. C took 77.25 ms. The final paired interval included parity.
- **Lists.** The projected fill-and-clear sum exposes constant bits to the optimizer while preserving checked overflow. Plain snapshots and capacity reservations avoid redundant zero-initialization. Snapshot copies remain independent. Integer list searches already vectorized in the sustained case.
- **Residual string costs.** The C concatenation control assembles a path in a fixed stack buffer. Bolt constructs an owned string whose bytes the caller can borrow. Combining the adjacent appends reduced median process cycles a further 12% in two pinned-core experiments. Base64URL’s independent first-pass comparison fell from 14.38 to 9.18 ms in hosted Bolt versus 7.49 ms in C. The candidate that added two alphabet lookup tables was discarded after a small gain. A subsequent independent string change was verified separately. It emitted identical machine code for the standard hosted benchmark. With `--no-runtime`, it reduced string-concat from 186.01 to 86.95 million process cycles on CPU 14, versus 100.72 million in C. CPU 16 reproduced the result. Those standalone measurements are outside the 43-case count. [String workload](../performance/cases/string-concat.bolt) · [C control](../performance/cases/string-concat.c) · [Focused profiles](stdlib-c-gap-profiles.json)
- **Short and sustained workloads.** The materialized list already uses vector stores. The large snapshot copy still cost about 268 million cycles versus 254 million in C across the focused rounds. Buffer truncation and struct zeroing were within 1% of C in paired repeated-kernel measurements. The long UTF-8 indexing loop used 977 million process cycles to C’s 965 million in the first rerun. For string equality the original four-way wall-time gap was accompanied by a 0.26% process-cycle gap. At 48 million comparisons the paired intervals included parity on two other cores. The strict floating-point integration loop and wide record-copy loop retained identical compiled instruction bytes across that rerun. Cold-launch probes found that empty Bolt and bare C both emitted 2 KiB executables. Ordinary formatted output cost about 53–54 million process cycles for both. The Bolt type and static-registration phase took about 20–26 microseconds, so changing startup semantics would offer little benefit for these workloads.
- **Records and pointers.** Private scalar pointer swaps can keep pointees in registers. Built-in append operations can retain a private record array view. Splitting a wide record copy raised its measured time from 2.64 to 4.76 ms and was discarded. The retained small and wide copies already compile to inline loads and stores. Existing record-add and struct-value kernels showed identical machine code before and after the aggregate changes. [Focused timings](stdlib-c-gap-profiles.json)

## Correctness checks

The final selected-changes SDK passed seven Windows CTest targets, five focused C++ parity cases and 18 Fast/LLVM JIT and AOT regression checks. The checkout SDK passed both behavior suites, both unit targets and the same 18 direct-backend checks. The first combined SDK also passed the full 260-case C++ parity suite. Inputs included odd and even pointer swaps, aliases, null and empty arrays, vector tails, signed zero, malformed UTF-8, padded Base64 and whitespace fallback.

## Measurement and reproduction

Windows Release SDKs used LLVM 23.1.2 on a Ryzen 9 7900X. The before SDK includes work already present in the checkout at the start of this follow-up. The selected-changes SDK adds the measured changes to that starting source. The checkout SDK also includes concurrent workspace edits. Both contain the final encoding and string work. The results identify all three compiler and runtime binaries by SHA-256. All 43 workloads reused the earlier Clang 23.1.2 C11 executables built with `-O3 -DNDEBUG -ffp-contract=off`. The runner verified both source fingerprints and every stdout oracle. It pinned child processes to logical CPU 10, ran two warmups per binary, then used 15 balanced, interleaved rounds per workload. The 95% intervals bootstrap complete measurement pairs within each workload. Times include process startup and exit. Other work shared the host, and short rows can change order between runs. After the build and validation jobs finished, the two-way confirmation reused the identical checkout and C executables, twice warmed up, with 25 paired samples and a separately fixed order (seed 59033). The raw results include each run order, wall time and process-cycle count.

For new measurements with the repository runner, use the 43 names recorded in the results file and matched baseline and candidate SDKs.

```powershell
$cases = (Get-Content benchmarks/results/stdlib-c-gap-windows-x64.json -Raw | ConvertFrom-Json).cases.PSObject.Properties.Name
(Get-Process -Id $PID).ProcessorAffinity = 1024
python benchmarks/performance/suite.py --cases $cases --before path/to/before/bolt.exe --bolt path/to/final/bolt.exe --cc clang --cflag=-ffp-contract=off --warmup 2 --runs 15 --seed 14658 --json comparison.json
```

On Ubuntu the Bolt profile used `--release --backend llvm --no-runtime` with the argument `stream`. The independent control used `clang -std=c11 -O3 chacha20-transform.c -lcrypto`. The Ubuntu runner used logical CPU 19, two warmups and 15 measured runs per binary. [Bolt profile](../stdlib-parity/profiles/chacha20.bolt) · [OpenSSL control](../stdlib-parity/profiles/chacha20-transform.c)
