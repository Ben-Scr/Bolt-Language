# Where a single timeline launch spends its time

The workload reads 24,577 timestamps from a warm file cache, sorts their original indices and writes a 49,154-byte report. The comparison uses the merge reference and the current radix tool on Windows x64, with the same pinned LLVM Release compiler as the earlier sort study.

## Result and next optimization

The profile identified Windows static AOT argument startup as the next optimization. In two 42-round runs, the median share of instrumented radix elapsed time before `Main` was 78% and 80%. The sort saved about 1.3 ms in each run. Variation in launch time was large enough to reverse the ranking of the uninstrumented executable medians.

| Median time in ms | First run | Repeat |
|---|---:|---:|
| Merge, launch to observed exit | 21.99 | 30.83 |
| Radix, launch to observed exit | 18.96 | 33.87 |
| Empty executable with argument-taking entry | 16.91 | 28.89 |
| Radix, launch to first timestamp in `Main` | 13.19 | 20.05 |
| Radix, `Main` entry through output close | 0.91 | 1.01 |
| Merge sort phase | 1.342 | 1.390 |
| Radix sort phase | 0.080 | 0.086 |

The uninstrumented radix 90th percentile rose from 36 to 99 ms. In the slowest instrumented repeat sample, the parent observed 1,985 ms overall, with 1,811 ms before the first timestamp in `Main` and 2.06 ms from there through output close. The Windows process lifetime was 1,842 ms. Most of that delay occurred while the child existed. These timestamps locate the delay but cannot identify which OS activity caused an individual stall. [First run and raw samples](../results/timeline-single-profile-windows-x64.json) · [Repeat and raw samples](../results/timeline-single-profile-repeat-windows-x64.json)

## What the clocks measure

The uninstrumented measurement starts immediately before Python calls `Popen` and ends when the parent observes exit. Compilation, removing the previous output, and checking the output bytes happen outside this interval. Windows process creation/exit timestamps give a second measure of the child's lifetime. The return from `Popen` is a parent-side event and can overlap child execution.

Separate builds sample the shared Windows performance counter at entry to `Main`, around input, sorting and output, and immediately after the output file closes. They emit the timestamps after the work. The final interval includes reporting them, process teardown and the parent's wake-up. Phase medians need not sum to the median total. Each run also times an empty Bolt program with the ordinary argument-taking entry point.

## Windows startup experiment

The original static AOT entry requested argument decoding even though the wide C runtime entry already had the arguments. The runtime called `CommandLineToArgvW` in the delay-loaded `shell32.dll`. The profiler links a benchmark-only `wmain` to the same compiled timeline module. A one-character environment setting selects the original runtime path, reuse of the CRT arguments with UTF-8 conversion, or that same conversion plus an explicit load of Shell32. All three execute in one binary. The experiment covers the default filenames and an explicit input/output pair. [Static entry](../../src/native/WindowsMain.cpp) · [Runtime argument handling](../../src/native/ABI.cpp) · [Benchmark entry](windows_argv_probe.cpp)

| Same-binary launch experiment, median paired difference in ms | First run | Repeat |
|---|---:|---:|
| Saved by reusing CRT arguments, default filenames | 4.02 | 2.03 |
| Saved by reusing CRT arguments, explicit paths | 4.10 | 6.03 |
| Added by loading Shell32 on the CRT path, default filenames | 3.67 | 3.87 |
| Added by loading Shell32 on the CRT path, explicit paths | 3.61 | 6.49 |

Reusing the CRT arguments won 60 of 84 paired default launches and 73 of 84 launches with explicit paths. Loading Shell32 again reinstated a cost of similar magnitude. This identifies a reducible startup cost even when the tool must accept paths. For scale, radix spent a median 0.20–0.22 ms reading and 0.52–0.56 ms writing.

## Production runtime comparison

The Windows x64 static AOT runtime now reuses the wide CRT argument vector for ordinary tokens and whole quoted tokens, including empty arguments. It keeps the original Windows parser for mixed quoting, escaped closing quotes and unusual executable-name spellings. For example, Windows treats the raw command line `app "a""b""c" tail` as one argument containing the space before `tail`. The integration test checks this behavior through a compiled Bolt executable. [Argument regression test](../../tests/windows_aot_arguments.py)

| Single-file invocation | Run | Median before (ms) | Median after (ms) | Median paired saving (ms) | Faster pairs |
|---|---:|---:|---:|---:|---:|
| Default filenames | 1 | 11.49 | 8.93 | 2.44 | 39/42 |
| Default filenames | 2 | 10.11 | 8.01 | 2.35 | 39/42 |
| Explicit paths | 1 | 12.17 | 9.23 | 2.75 | 41/42 |
| Explicit paths | 2 | 10.07 | 7.78 | 2.15 | 40/42 |

Both production archives were linked against byte-identical timeline objects. Each pair launched the two executables back to back with the same arguments. Each version ran first equally often, and every launch produced the expected 49,154 bytes. In a separate module-load check on the same host, Shell32 stayed unloaded for default filenames and for a command containing empty, quoted and Unicode arguments. The adjacent-quote compatibility case loaded Shell32. [Raw launch samples and build hashes](../results/timeline-crt-startup-windows-x64.json)

## Reproduce

Use an x64 MSVC developer shell and a Bolt SDK with LLVM and its linker available. Run from the repository root.

```powershell
python benchmarks/timeline-sort/profile_single.py --bolt path/to/bolt.exe --cl (Get-Command cl.exe).Source --rounds 42 --seed 12029 --json profile.json
```

Use seed `12030` for the repeat. Each group discards one complete warm-up block and balances scenario positions across measured rounds. The run verifies the output bytes against the independent stable-order oracle and checks toolchain hashes at the beginning and end. Results apply to warm local files on this Windows host.

To compare production builds, supply two directories containing the Release `BoltAotRuntime.lib` from before and after the change. The runner uses the same compiler for both and runs both seeds by default.

```powershell
python benchmarks/timeline-sort/compare_startup.py --bolt path/to/bolt.exe --before path/to/before --after path/to/after --json startup.json
```
