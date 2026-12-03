# JSON serialization on Windows x64

The two programs start with the same typed inputs. Bolt calls `Json.Serialize<T>`. The C program builds a fresh yyjson mutable document, writes it, and frees the document and output on each iteration. The timers cover those operations and accumulating the output length. The runner compares each complete UTF-8 document with an independent Python encoding before timing. Each workload gets two warmups and twelve measured rounds with the program order rotated.

From the repository root, set `$yyjson` to a checkout of [yyjson 0.13.0](https://github.com/ibireme/yyjson/tree/6447536015f3d600f3d65323b10976103b337ca7). Use a Release Bolt SDK and Clang with a Windows SDK.

```powershell
$src = 'benchmarks/stdlib-parity/json-serialization'
$out = 'build/json-benchmark'
New-Item -ItemType Directory -Force $out | Out-Null
bolt compile "$src/encode.bolt" --release --backend llvm --require-native --no-runtime -o "$out/bolt-json.exe"
clang -std=c11 -O3 -DNDEBUG "-I$yyjson/src" "$src/encode.c" "$yyjson/src/yyjson.c" -o "$out/c-json.exe"
python "$src/measure.py" --bolt "$out/bolt-json.exe" --c "$out/c-json.exe" --cpu 10 --json "$out/results.json"
```

Use an available logical CPU, or omit `--cpu` to use the current affinity. To include a previous Bolt SDK in the same rounds, build the same source with that SDK and pass its compiled benchmark executable via `--before`.

On a Ryzen 9 7900X, the 256-integer array took 152.04 µs per document before the change, 1.76 µs after it, and 0.83 µs with C. The flat record took 8.21, 2.82, and 0.15 µs respectively. The escaped UTF-8 string took 25.80, 11.69, and 4.31 µs. These are medians using Bolt LLVM 23.1.2 and Clang 23.1.2. The before build used revision `fc8dc3f`. Both Bolt builds used the same compiler sources except for the JSON changes. [Raw samples and executable fingerprints](../../results/json-serialization-c-windows-x64.json)

## Reflected record follow-up

The previous flat-record encoder spent 1.72 µs encoding four values into separate byte arrays and 1.60 µs quoting the keys and assembling pre-encoded values. Copying the finished bytes to a string took 0.053 µs. Each stage used its own loop. To reproduce the profile, compile the diagnostic with the previous SDK and the standalone Release flags above. Run it with `full`, `parts`, `assembly`, or `finish` as its first argument and `40000` as its second. It prints 100 ns ticks and the total output length. [Profile source](../profiles/json-reflected-record.bolt) · [Phase samples](../../results/json-reflected-record-profile-windows-x64.json)

The compiler now prepares the escaped wire keys once. The generated encoder writes each field value directly into a shared byte buffer as it reads it. When wire order differs from declaration order, it copies the completed byte ranges in wire order.

| Median time per document | Previous Bolt | Updated Bolt | yyjson |
|---|---:|---:|---:|
| Reflected record | 2.118 µs | 0.776 µs | 0.134 µs |
| 256 signed integers | 1.699 µs | 1.761 µs | 0.783 µs |
| Escaped UTF-8 string | 13.239 µs | 10.425 µs | 4.564 µs |

Both runs reused the previous Bolt and yyjson executables from the comparison above and verified the complete UTF-8 output. The record speedup was 2.73× in the first run and 2.65× in the repeat. Updated Bolt took 5.81× and 6.01× the corresponding yyjson times. The array took about 3% more time in both runs. The string timings moved in opposite directions. [Raw comparison](../../results/json-reflected-record-c-windows-x64.json) · [Repeat](../../results/json-reflected-record-c-repeat-windows-x64.json)

## Record allocation profile and integer-array check

The 71-byte record took eight heap allocations per call to `Json.Serialize`. Keeping the first 128 output bytes on the stack and constructing the result string directly reduced that to four. Escaping string fields from their existing UTF-8 storage reduced it to two. The three instrumented builds used median process cycles of 6,548, 5,670 and 4,787 per record, respectively. Larger records grow into owned storage. Records with reordered keys still evaluate getters in declaration order. [Allocation counts and stage timings](../../results/json-record-allocation-profile-windows-x64.json)

To reproduce the allocation count in an isolated standalone SDK, declare `public static class JsonHeapProbe { public: static long Calls; }` in `Bolt.Runtime` and increment `JsonHeapProbe.Calls` on entry to `StandaloneCore.Allocate`. Rebuild the SDK and compile the profile with the standalone Release flags above. Run it with `full 80000` for the public string API or `bytes 80000` for the byte-array API. It prints stopwatch ticks, total output bytes and heap calls. The following comparisons use executables built without the counter. [Profile source](../profiles/json-record-allocations.bolt)

| Workload | Previous Bolt, µs | Updated Bolt, µs | yyjson, µs | Updated Bolt / yyjson |
|---|---:|---:|---:|---:|
| Reflected record | 1.000 | 0.685 | 0.166 | 4.13× |
| 256 signed integers | 3.130 | 2.865 | 1.515 | 1.89× |
| Escaped UTF-8 string | 14.592 | 17.828 | 6.855 | 2.60× |

The repeat put the record at 0.759 µs versus 0.209 µs for yyjson (3.64×). The escaped string took 22% longer than the previous Bolt in the first run and 2% less time in the repeat. Both runs verified each complete document against Python before timing, reused the previous Bolt and yyjson binaries, and rotated all three programs on logical CPU 10. [First run](../../results/json-record-allocation-windows-x64.json) · [Repeat](../../results/json-record-allocation-repeat-windows-x64.json)

A separate array check compared the exact Bolt binaries from before and after the earlier record change with each candidate. It used 48 balanced, randomly ordered rounds of 48,000 documents on CPU 10. The historical difference varied across runs. The later of the two historical binaries used 1.8% more process cycles in the first control and 1.9% fewer in the second.

The updated standalone array encoder takes the address of the scratch buffer once per chunk. When the worst-case decimal output fits in 8 KiB, it formats directly into one scratch buffer and creates the result string from the occupied range. In the final control the updated array used 20.6% fewer process cycles than the pre-record binary (paired bootstrap 95% interval, 12.1–26.3% fewer) and 19.1% fewer than the previous record build. Process cycles include startup. The separate in-process wall timers also showed an improvement over both binaries. [Record-only control](../../results/json-array-record-only-control-windows-x64.json) · [Final array control](../../results/json-array-control-windows-x64.json)

A separate 24-round check of the escaped string used 5,000 documents per sample and the same two Bolt executables. The updated build used 1.9% more median process cycles, with a paired 95% interval spanning 1.8% fewer to 15.3% more. These measurements leave the size and direction of the text change uncertain. [Escaped-string control](../../results/json-record-allocation-text-control-windows-x64.json)

## Record cleanup and escaped UTF-8

The previous standalone encoder spent 5,562 of 13,038 sampled instructions (42.7%) in `StandaloneCore.br_drop` on the 71-byte record. Of those cleanup samples, 2,548 came directly from `JsonRecordWriter.Ensure` and 845 from `TokenBytes`. The output fit in the 128-byte inline buffer throughout. Disassembly showed the successful capacity check setting up and cleaning up temporary storage for the growth and exception paths.

The writer now enters the allocation path only when it needs space, constructs exceptions only on failure, and initializes its scratch storage in place. The same record used 485 of 2,858 samples (17.0%) in cleanup after the change. Neither the capacity check nor the token writer appeared among its sampled direct callers. Both profiles sampled the main thread during 15 million serializations. The timings below used separate runs. [Instruction samples and caller counts](../../results/json-record-cleanup-profile-windows-x64.json)

| Workload | Previous Bolt, µs | Updated Bolt, µs | yyjson, µs | Updated Bolt / yyjson | Repeat |
|---|---:|---:|---:|---:|---:|
| Reflected record | 0.450 | 0.188 | 0.111 | 1.69× | 1.62× |
| 256 signed integers | 1.212 | 1.220 | 0.639 | 1.91× | 1.89× |
| Escaped UTF-8 string | 11.429 | 8.624 | 3.091 | 2.79× | 2.69× |

Each comparison reused the previous Bolt and yyjson executables, validated the complete UTF-8 output against Python, and rotated all three programs across twelve measured rounds on logical CPU 10. The repeat put the record at 0.197 µs versus 0.530 µs for previous Bolt and 0.121 µs for yyjson. [First run](../../results/json-record-cleanup-windows-x64.json) · [Repeat](../../results/json-record-cleanup-repeat-windows-x64.json)

For the escaped-string check, each measured round ran 8,000 documents per executable. Program order was randomized within balanced blocks on the same core. Across three 96-round comparisons, the median paired wall-time difference between the two historical Bolt binaries was +0.4%, +3.9% and +4.8% for the later binary. The first interval included parity. The latter two runs detected a small slowdown. The updated root-string path reads the validated UTF-8 in place and reserves space for the input and quotes before it starts escaping. On the final 96-round control, it took 7.6% less time than the previous Bolt (paired bootstrap 95% interval, 7.3–8.1% less) and 3.4% less than the earlier historical binary. [Two-binary control](../../results/json-record-cleanup-historical-text-windows-x64.json) · [Record-only change](../../results/json-record-cleanup-record-only-text-windows-x64.json) · [Final three-binary control](../../results/json-record-cleanup-text-windows-x64.json)

To repeat the string check on Windows, run `measure_text.py --historical <earlier-bolt.exe> --previous <previous-bolt.exe> --updated <updated-bolt.exe> --cpu 10 --json <report.json>`. It records the in-process wall time, process cycles including startup, sample order and executable hashes. [Measurement script](measure_text.py)

## Profiling escaped UTF-8

On the 10,252-byte escaped-string fixture, UTF-8 validation accounted for 1,406 of 2,394 sampled instruction pointers (58.7%) in the previous standalone Bolt executable. The JSON escape scan accounted for another 591 (24.7%). The validator decoded non-ASCII scalar values to compute the scalar count. Bolt then scanned the bytes again to find JSON escapes. The default yyjson writer checks non-ASCII sequence tags as it copies the sequence into the output. The updated counter checks the continuation tags together in a four-byte word, checks the second byte for overlong forms, surrogates and the Unicode limit, and uses the existing bounded decoder at the tail. It also locates the first non-ASCII byte in a loaded word without rereading each preceding ASCII byte. The JSON writer checks 64 validated bytes for escapes at once and uses its short scan inside blocks containing an escape. Validation still accounted for 1,409 of 2,942 samples (47.9%) in the updated build. [Before and after profiles](../../results/json-utf8-serialization-profile-windows-x64.json)

| Workload | Previous Bolt, µs | Updated Bolt, µs | yyjson, µs | Updated Bolt / yyjson | Repeat |
|---|---:|---:|---:|---:|---:|
| Escaped UTF-8 string | 15.992 | 10.898 | 4.688 | 2.32× | 2.09× |
| Reflected record | 0.301 | 0.222 | 0.205 | 1.08× | 1.66× |
| 256 signed integers | 2.003 | 1.904 | 1.047 | 1.82× | 2.01× |

Both runs used the original fixtures, the previous Bolt executable, and the same yyjson executable. The runner compared each complete output with Python before timing. The repeat measured 13.366 µs for the updated string writer and 6.404 µs for yyjson. A separate 96-round, paired string comparison measured **17.1% less elapsed time** (paired bootstrap 95% interval, 15.4–18.3% less) and **15.1% fewer process cycles**. In the corresponding 48-round record control, the updated build took 2.6% more elapsed time (1.4–4.6% more) and 2.0% more cycles. The record medians in the general runs moved in the opposite direction. [First run](../../results/json-utf8-serialization-windows-x64.json) · [Repeat](../../results/json-utf8-serialization-repeat-windows-x64.json) · [Paired string samples](../../results/json-utf8-serialization-paired-windows-x64.json) · [Paired record samples](../../results/json-utf8-serialization-record-control-windows-x64.json)

The standalone scalar count matched Python's strict decoder on 85,504 short byte sequences. For one string containing all 1,112,064 Unicode scalar values, both public serialization APIs matched an independent 4,382,756-byte expected result. The regression fixture also checks escaping at every byte offset through a 64-byte block and rejects malformed two-, three- and four-byte sequences. [Regression fixture](../../../tests/native/runtime-free-reflection-json.bolt)
