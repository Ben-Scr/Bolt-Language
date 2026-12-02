# Event timeline optimization study

## Run the timeline tool

From the repository root, compile the tool once. With no arguments it reads `input.bin` in the current directory and writes `result.bin`. Supply one or more input/output path pairs to choose filenames. The tool processes pairs in order.

```powershell
bolt compile benchmarks/script-holdout/timeline/Program.bolt --release -o timeline.exe
.\timeline.exe
.\timeline.exe first.bin first-order.bin
.\timeline.exe first.bin first-order.bin "second timeline.bin" second-order.bin
```

An unpaired path prints usage and exits with status 2 before processing any files.

## Workload

The [timeline workload](../script-holdout/timeline/Program.bolt) reads 24,577 unsigned 16-bit timestamps, orders events by time, and writes their original indices. Equal timestamps preserve input order. The three alternatives use the same input decoding, output format, Bolt compiler, and LLVM Release options.

- **Merge** runs the [previous tool implementation](../script-holdout/references/timeline-merge.bolt) as the reference.
- **Counting** counts each possible timestamp in a 65,536-entry array and places the indices in input order.
- **Radix** runs the shipped tool source. It counts the low and high bytes in two 256-entry arrays, then distributes event indices by low byte and by high byte. Both passes visit indices in the order produced by the preceding step, so equal timestamps retain their original order.

The primary measurement starts before process launch and ends after process exit. It includes file I/O. Separately compiled executables time reading, array initialization, sorting, output encoding, and writing with Bolt’s stopwatch. Their timings exclude process startup and shutdown. Treat the two measurements independently.

The eight-file experiment compares merge and radix in a single process per batch. A third measurement launches merge once per file. Each input rotates the original records to give it a distinct stable ordering. Each block of six rounds uses all six orders for these three measurements.

## Stable radix tool results, December 2, 2026

Each timing is the median of 36 rounds on Windows x64 with LLVM Release. Both runs used compiler build `xxh64-fa78c7bed39b51e9` and matching toolchain hashes. A batch contains eight files of 24,577 events each.

| Measurement | Merge, first | Radix, first | Merge, repeat | Radix, repeat |
|---|---:|---:|---:|---:|
| Single file, launch to exit | 13.05 ms | 12.47 ms | 46.00 ms | 49.30 ms |
| Eight files, one launch | 27.72 ms | 18.23 ms | 51.93 ms | 33.02 ms |
| Single file, sort phase | 1.181 ms | 0.059 ms | 1.483 ms | 0.084 ms |

Radix reduced median batch time by 34% and 36%, finishing first in 69 of 72 paired rounds. The single-file sort phase improved in both runs. Single-file launch-to-exit medians changed direction between runs. All measured files matched the independent stable-order oracle, and the explicit merge/radix byte comparisons passed. [First run](../results/timeline-radix-batch-windows-x64.json) · [Repeat](../results/timeline-radix-batch-repeat-windows-x64.json)

The [single-file launch profile](single-file-profile.md) breaks that elapsed time into startup, timeline processing, and exit, and measures a Windows argument-handling change.

## Earlier batching study

Prioritize accepting several input/output pairs in one invocation when a tool processes a queue of timelines. The batch completed sooner in 71 of 72 paired rounds. The ratio of the two median elapsed times was 4.93× in the first experiment and 5.19× in the repeat. This supports a simple serial batch interface. The measurement combines all costs saved by reusing the process, including initialization and teardown.

| Median elapsed time | First run | Repeat |
|---|---:|---:|
| Eight files, eight launches, merge sort | 175.61 ms | 274.75 ms |
| Eight files, one launch, merge sort | 35.61 ms | 52.93 ms |
| Single file, merge sort, end to end | 12.08 ms | 17.83 ms |
| Single file, radix sort, end to end | 10.33 ms | 18.07 ms |
| Merge sort phase | 1.295 ms | 1.341 ms |
| Counting sort phase | 0.111 ms | 0.125 ms |
| Radix sort phase | 0.089 ms | 0.093 ms |

For an already-running process, two-pass radix is the strongest candidate for this 16-bit ordering operation. For a single-file command, launch-to-exit timings varied enough that the small difference between sort algorithms is a lower priority. Both experiments used Windows x64, LLVM 19.1.7 Release, compiler build `xxh64-fa78c7bed39b51e9`, and the same verified toolchain hashes. [First run](../results/timeline-sort-windows-x64.json) · [Repeat](../results/timeline-sort-repeat-windows-x64.json)

## Reproduce

With Python 3.9+ and a Bolt SDK with LLVM and its linker available, run this from the repository root.

```sh
python benchmarks/timeline-sort/compare.py --bolt path/to/bolt --rounds 36 --seed 12027 --json timeline-results.json
```

Use seed `12028` for the repeat. The runner compiles in a temporary directory, discards warm-ups and balances execution order. Each measured run must produce the independently computed output bytes. A separate byte-for-byte comparison runs both tools individually and in a batch on empty, singleton, all-equal, mixed-boundary, and shuffled duplicate inputs. The largest case has 65,536 events and exercises the last representable output index. File-cache contents are warm. Timings reflect the host’s normal scheduling and filesystem conditions.
