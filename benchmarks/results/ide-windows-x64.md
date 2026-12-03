# Bolt IDE performance on Windows x64

Measured on an AMD Ryzen 9 7900X with Windows 11. All times are milliseconds. Interactive results use the median and nearest-rank p95 of 30 samples after five warmups at each file size. The machine was shared with other builds. Tail latency and absolute cross-service comparisons are sensitive to that load.

At 128 methods, Bolt member completion fell from 0.768 to 0.122 ms and seven rapid edits reached fresh semantic colors in 81 ms, down from 409 ms. Bolt's first-pass grammar was faster than C#'s at every measured size. The C# semantic timings below used an in-process API. For a direct edit-to-color comparison, see the [matched Bolt and C# language-server measurements](fresh-semantic-windows-x64.md).

## Editor interactions

The following file has 128 generated methods, a field and method on a receiver type, and an entry point. Bolt timings include the stdio round trip and decoding. The C# column uses the corresponding in-process Roslyn 5.9 service. Both fixtures validate the result of each operation. A dash means that the C# driver did not measure that operation.

| 128 methods | Bolt before, median | Bolt after, median | Bolt after, p95 | C# Roslyn, median |
|---|---:|---:|---:|---:|
| Member completion | 0.768 | 0.122 | 0.164 | 2.88 |
| In-scope completion | 1.30 | 0.735 | 1.13 | 3.28 |
| Method hover | 0.676 | 0.118 | 0.155 | 0.159 |
| Go to definition | 0.304 | 0.110 | 0.131 | 0.021 |
| Prepare rename | 0.314 | 0.098 | 0.114 | — |
| Validated rename across the file | 73.27 | 60.17 | 72.93 | — |
| Signature help | 0.604 | 0.111 | 0.165 | — |
| Find references | 1.31 | 1.21 | 1.76 | 1.94 |
| Document symbols | 1.10 | 0.991 | 1.94 | — |
| Semantic colors, repeated read | 1.98 | 0.640 | 0.928 | 9.62 |
| One edit to fresh semantic colors | 71.59 | 44.62 | 60.52 | 13.93 |
| One edit to member completion | 2.33 | 0.939 | 1.21 | 2.10 |
| One edit to diagnostics | 59.22 | 29.82 | 33.38 | 10.64 |
| Seven edits to fresh semantic colors | 408.55 | 80.96 | 112.12 | — |
| Completion for a pending dot | 0.859 | 0.431 | 0.923 | — |
| Member completion in unfinished code | 0.887 | 0.161 | 0.231 | — |
| Repeated color read in unfinished code | 14.03 | 1.01 | 1.13 | — |
| One edit to fresh colors in unfinished code | 107.09 | 80.47 | 121.08 | — |

Each Bolt benchmark alternated baseline and candidate order for every sample. The executables shared frozen compiler and CLI objects, embedded library sources and build options. The language server and standard-library loader were rebuilt for each version. Full semantic token streams matched between Bolt builds for all six valid and invalid fixture/size combinations.

The server reuses the active document's tokenization across queries and limits symbol lookups to the name under the caret. For coloring, it walks sorted bindings and tokens together and caches the encoded full result until the next analysis. An edit in a dependency invalidates the cache. In unfinished files, coloring indexes method boundaries once for the recovery pass. Rename previews reuse cached syntax and restore the original entries afterwards.

The checker applies every incremental text change in order. When several edits to one buffer are already queued, it analyzes their final snapshot. An intervening request sees the version at its position in the queue. Checking also copies immutable library syntax on up to four workers and releases the previous tree while preparing its replacement.

## File size and coloring

Repeated semantic color reads can reuse the last result. The edit-to-color column includes checking a new version and producing a fresh full-file result. TextMate is a separate first-pass tokenizer used to show colors before the language service responds.

| Methods | Full TextMate, Bolt / C# | One TextMate line, Bolt / C# | Fresh semantic colors, Bolt / C# | Fresh colors in unfinished Bolt, before / after |
|---:|---:|---:|---:|---:|
| 16 | 0.598 / 1.37 | 0.039 / 0.073 | 48.42 / 3.30 | 97.36 / 79.79 |
| 128 | 4.06 / 8.69 | 0.045 / 0.075 | 44.62 / 13.93 | 107.09 / 80.47 |
| 512 | 16.18 / 35.40 | 0.047 / 0.079 | 80.95 / 33.39 | 221.37 / 144.01 |

Both grammars ran with TextMate 9.2.0 and Oniguruma 2.0.1 in the same Node process. Roslyn used the .NET 10 SDK workspace, completion, Quick Info and classification APIs. Neither timing includes desktop drawing or suggestion-popup display.

## Editor clients

The client comparison fixed the compiler binary and alternated three rounds. Each IntelliJ result includes 90 measured completions. Each JavaScript result includes 180 measurements.

| Client workload | Median before → after | p95 before → after |
|---|---:|---:|
| IntelliJ member completion | 3.68 → 2.37 | 5.36 → 3.51 |
| Visual Studio lexical rescan after an edit at 75% of the file | 1.56 → 0.458 | 3.14 → 0.892 |
| VS Code semantic repaint preparation, 183 visible spans | 0.047 → 0.011 | 0.104 → 0.038 |
| Fresh lexical scan, 60-line viewport | 0.097 → 0.098 | 0.186 → 0.234 |
| Fresh lexical scan, full document | 1.61 → 1.78 | 3.32 → 2.87 |

## Reproduction and samples

The benchmark instructions specify dependencies, commands, fixture generation and timing boundaries. Process initialization and first-open observations are also recorded in the language-server reports. [Run the language-service and TextMate benchmarks](../ide/README.md) · [Run the editor-client benchmarks](../editor-clients/README.md)

The raw data includes the input sizes, individual samples and tool identities. [Bolt before](ide-bolt-before-windows-x64.json) · [Bolt after](ide-bolt-after-windows-x64.json) · [Unfinished Bolt before](ide-typing-before-windows-x64.json) · [Unfinished Bolt after](ide-typing-after-windows-x64.json) · [Roslyn](ide-roslyn-windows-x64.json) · [TextMate](ide-textmate-windows-x64.json) · [Editor clients](editor-clients-windows-x64.json)
