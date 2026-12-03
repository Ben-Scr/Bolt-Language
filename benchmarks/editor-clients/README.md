# Editor client latency

The VS Code semantic dispatch benchmark exercises the extension's document-sync and semantic-token middleware with one pending identifier edit. It alternates the previous typing-idle policy with the current visible-request policy for both full-document and range requests. The timer starts as the edit enters the batch and stops when the color request reaches the writer. Each sample verifies the edit version was delivered first. The writer is in-process, so these numbers measure client scheduling separately from compiler work, transport, and rendering. Timer wakeup and host scheduling can extend the configured 8 ms coalescing interval.

```powershell
node benchmarks/editor-clients/semantic-write.cjs benchmarks/results/vscode-semantic-write-windows-x64.json
```

The default is two warm-ups and 30 measured samples per extent and policy. Pass a sample count as the second argument to adjust it. The JSON includes every interval, median, and nearest-rank p95.

Run from the repository root with Node and a JDK 21 or later on PATH. Install the VS Code extension's locked dependencies with `npm ci --prefix editors/vscode` if needed.

```powershell
python benchmarks/editor-clients/run.py --bolt path/to/bolt.exe --output editor-clients.json
```

For a paired comparison, add `--baseline-tree path/to/before` pointing to a saved source tree with the pre-change IntelliJ core and VS Code palette sources. The driver compiles the Java client for each tree, runs both clients against the same executable, and alternates their order across three rounds. Each round discards 20 warm-up scans or repaints and five warm-up completion requests. The output retains every measured interval in order and reports a pooled median and nearest-rank p95.

| Workload | What the timer includes |
|---|---|
| Palette viewport and document | Lexical scanning and span allocation for 60 lines or the full text of three repository libraries. |
| Visual Studio lexical editing | A full rescan or the adapter's incremental scan after an edit three quarters of the way through that text. Both modes visit the same revisions and produce the same span count. |
| VS Code semantic repaint | Applying an edit before a 61-line viewport in a 5,000-line document, obtaining 183 visible spans, and converting uncached UTF-16 offsets to line and column coordinates. |
| IntelliJ member completion | Java session entry, any synchronization it requires, a real stdio request, and decoding its items after typing a dot. The edited file contains 120 methods and the project has 16 additional classes with 24 methods each. Every response must contain the expected field. |

The JavaScript timings cover client-side work through preparation of color ranges. Desktop scheduling, decoration IPC, painting, and the suggestion widget are outside these timers. The IntelliJ test includes communication with the native compiler and runs without the desktop UI.

The Windows [recorded samples](../results/editor-clients-windows-x64.json) include the runtime versions and compiler digest. The baseline uses the working copy as it stood before the optimizations, including its existing semantic-color changes.

The viewport burst check runs the two actual scheduler modules with the production document-sync and semantic middleware. A deterministic clock drives 20 edits at each interval, and a simulated server takes 85 ms to finish even if canceled. The output records document writes, requested and painted versions, cancellations and peak concurrency. The harness asserts that every painted result matches the current version and that the final edit becomes visible.

```powershell
node benchmarks/editor-clients/visible-burst.cjs path/to/previous/visible-color-refresh.cjs editors/vscode/src/visible-color-refresh.cjs visible-burst.json
```
