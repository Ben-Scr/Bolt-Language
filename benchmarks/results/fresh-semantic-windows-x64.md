# Fresh semantic coloring on Windows x64

The [follow-up viewport benchmark](valid-viewport-windows-x64.md) remeasures the valid and unfinished cases after incremental method checking.

Typing one character in an unfinished statement with 512 visible locals took Bolt **17.2 ms** to return full-document colors, down from **336.7 ms**. C# took **64.8 ms**. Bolt had the lower median in all 16 unfinished full-document workloads and in 8 of the 16 unfinished viewport workloads. Valid-source viewport coloring still waits for Bolt's project check. With the same 512 locals, it took 85.0 ms for Bolt and 7.3 ms for C#.

## Visible editor coloring

The same VS Code 1.148.0 renderer and range-only language-client adapter drove both production language servers. A keybinding switched the member in an unfinished statement between a method and a field. Each edit had to show the new name and its assigned semantic foreground color in Monaco, and the returned token at that position had to have the expected kind. Both servers colored the same visible range. The timer ended when the renderer reported the matching computed foreground. Display scanout is outside that interval. [Renderer samples and request ranges](ide-visible-coloring-windows-x64.json)

| 512 locals, binding change | Bolt median / p95 | C# median / p95 |
|---|---:|---:|
| Keydown to fresh foreground | 167.9 / 199.9 ms | 185.0 / 237.1 ms |
| New text visible to fresh foreground | 161.9 / 193.7 ms | 178.9 / 232.4 ms |

These are 20 alternating samples per language after five warmups. The common adapter isolates the editor and server comparison from differences between the languages' shipped extensions.

### Packaged Bolt extension

The production extension exposed a separate delay in scheduling the next color request. After a 32 ms pause in active edits, the extension now requests colors for the visible range on themes that use its palette. It coalesces newer edits, drops obsolete results, and preserves colors outside that range. On the built-in Bolt themes it triggers VS Code's native semantic refresh when the active document is the only visible Bolt document.

The following pairs use **the same compiler** and switch only the installed Bolt package. Each theme used ten interleaved samples per package after two warmups. An observer checked the new member's computed foreground and the semantic token for that document version. Disabling semantic highlighting restored the same plain color to both members. The Dark Modern samples exercised palette decorations and the Bolt C# Dark samples exercised native foregrounds. [Dark Modern samples](ide-visible-bolt-viewport-dark-modern-windows-x64.json) · [Bolt C# Dark samples](ide-visible-bolt-viewport-native-windows-x64.json)

| Theme | Keydown to fresh color, 0.2.20 | Keydown to fresh color, 0.2.21 | Visible text to fresh color, 0.2.20 | Visible text to fresh color, 0.2.21 |
|---|---:|---:|---:|---:|
| Dark Modern | 503.3 / 533.7 ms | 89.8 / 104.1 ms | 498.7 / 528.4 ms | 86.5 / 100.1 ms |
| Bolt C# Dark | 488.0 / 532.5 ms | 84.1 / 93.3 ms | 484.1 / 528.1 ms | 79.9 / 88.6 ms |

An additional Dark Modern comparison held the compiler and 0.2.21 package manifest constant and isolated the viewport refresh change. Visible-text-to-color median fell from 498.2 to 86.6 ms and p95 from 532.0 to 94.6 ms. [Isolated viewport refresh samples](ide-visible-bolt-viewport-isolated-windows-x64.json)

An earlier paired run with each package's corresponding compiler measured Dark Modern keydown-to-color at 652.2 ms median for 0.2.19 and 508.4 ms for 0.2.20. [Initial package comparison](ide-visible-bolt-packages-windows-x64.json)

When a color request arrives during a pending identifier edit, the extension gives nearby edits up to 8 ms to join the batch and delivers the current version before requesting colors. In a separate client-only test, median time from enqueuing the typed edit to dispatching a viewport request went from 507.2 to 15.5 ms (p95 519.5 to 30.6). Full-document dispatch went from 527.9 to 42.1 ms (p95 558.8 to 87.9). These timings end at the writer. [Dispatch samples](vscode-semantic-write-windows-x64.json) · [Client benchmark](../editor-clients/README.md)

## Language-server measurements

Bolt's coloring path now indexes the requested document, retains declarations while their positions and preprocessing are valid, and tracks local scope as it advances through a broken method. Requests for the viewport can return just the intersecting tokens. Navigation requests can still build the full project index.

Measured on an AMD Ryzen 9 7900X running Windows 11 using Microsoft's Roslyn 5.13.0-1.26514.10 and matched MSVC Release builds of Bolt. Each language-server cell gives the median / p95 in milliseconds from 30 edits after five warmups. The client rotated the order of the warmed servers. Other compiler jobs were active on this machine, which contributes variability, particularly at p95.

The same client starts its clock immediately before sending an unsaved incremental edit and stops when it receives the decoded semantic tokens. Both Bolt and Microsoft’s Roslyn language server use stdio, UTF-16 positions and the same range request. The viewport covers the last 60 lines. The baseline Bolt server only implements full-document requests, so its full-file results use that endpoint. The measurement includes edit processing, queuing, classification, serialization, pipe transport and client decoding. Editor scheduling and painting are outside this timing interval.

Both projects resolve the receiver method in a second file. For each edit the client checks the new member’s span and semantic kind, the following shifted number, the complete token array against a settled response for that text, and viewport output against the same slice of the full file. Both Bolt builds must give identical full-file output on every sample. The servers have their own token legends and can return different numbers of spans for equivalent source. The raw data records those counts. [Driver and reproduction commands](../ide/README.md#coloring-through-the-bolt-and-c-language-servers) · [Raw timings, versions and binary hashes](fresh-semantic-lsp-windows-x64.json)

The character edit inserts or backspaces the final character in `widget.Value` / `widget.Values`. The binding edit switches between `widget.Add(input)` and `widget.Value`. Both alternate in both directions. The three source states are valid code, an unfinished `widget.` in the following statement or method, and an unmatched opening parenthesis in the statement being edited.

## 2,048 locals in one unfinished method

The larger fixture has 2,056 lines and approximately 100 KB of source. The client inserted or deleted one character in the unfinished statement on line 2,050. Both servers returned 688 tokens for the final 60 lines. The full responses contained 24,608 Bolt tokens and 24,606 C# tokens. This run used 20 samples after five warmups. [Raw timings and fixture metadata](fresh-semantic-large-windows-x64.json)

| Extent | Bolt median / p95 | C# median / p95 |
|---|---:|---:|
| Full document | 49.4 / 56.2 ms | 181.5 / 380.6 ms |
| 60-line viewport | 38.9 / 57.0 ms | 9.4 / 26.9 ms |

## 512 sibling methods

| Source state | Edit | Full Bolt before | Full Bolt after | Full C# | Viewport Bolt after | Viewport C# |
|---|---|---:|---:|---:|---:|---:|
| Unfinished edited statement | Character | 169.2 / 245.9 | 35.8 / 152.4 | 68.1 / 148.8 | 29.8 / 37.1 | 21.1 / 50.9 |
| Unfinished edited statement | Binding | 154.9 / 212.4 | 36.2 / 68.6 | 56.5 / 117.8 | 28.1 / 149.1 | 7.3 / 12.5 |
| Unfinished neighbor | Character | 193.2 / 295.8 | 38.3 / 67.3 | 123.4 / 428.6 | 30.6 / 133.0 | 24.2 / 62.4 |
| Unfinished neighbor | Binding | 176.1 / 246.8 | 40.2 / 62.1 | 108.9 / 173.7 | 31.0 / 45.0 | 25.3 / 57.5 |
| Valid | Character | 162.4 / 328.1 | 108.5 / 148.1 | 78.3 / 185.6 | 137.6 / 377.2 | 20.3 / 72.8 |
| Valid | Binding | 168.7 / 381.1 | 134.4 / 283.0 | 196.4 / 418.7 | 90.3 / 156.5 | 12.6 / 41.2 |

## 128 sibling methods

| Source state | Edit | Full Bolt before | Full Bolt after | Full C# | Viewport Bolt after | Viewport C# |
|---|---|---:|---:|---:|---:|---:|
| Unfinished edited statement | Character | 138.6 / 292.2 | 11.7 / 33.0 | 22.7 / 107.0 | 10.2 / 16.0 | 22.9 / 59.3 |
| Unfinished edited statement | Binding | 114.3 / 238.6 | 12.2 / 174.5 | 13.0 / 43.9 | 9.7 / 12.4 | 33.4 / 70.0 |
| Unfinished neighbor | Character | 83.4 / 346.9 | 10.1 / 145.2 | 10.8 / 15.1 | 8.6 / 79.5 | 5.2 / 7.2 |
| Unfinished neighbor | Binding | 94.7 / 157.4 | 11.6 / 123.1 | 13.7 / 65.2 | 6.3 / 49.6 | 4.4 / 6.6 |
| Valid | Character | 102.4 / 143.9 | 81.1 / 256.6 | 16.5 / 32.4 | 67.7 / 149.5 | 5.9 / 21.9 |
| Valid | Binding | 98.0 / 270.8 | 74.4 / 198.8 | 42.6 / 75.9 | 51.9 / 269.5 | 5.4 / 13.1 |

## 512 locals in one method

| Source state | Edit | Full Bolt before | Full Bolt after | Full C# | Viewport Bolt after | Viewport C# |
|---|---|---:|---:|---:|---:|---:|
| Unfinished edited statement | Character | 336.7 / 649.2 | 17.2 / 20.4 | 64.8 / 142.7 | 14.2 / 43.9 | 15.2 / 55.1 |
| Unfinished edited statement | Binding | 346.3 / 703.2 | 17.1 / 21.3 | 70.0 / 159.8 | 14.7 / 27.4 | 16.4 / 56.7 |
| Unfinished neighbor | Character | 385.5 / 591.7 | 17.1 / 24.0 | 58.3 / 141.5 | 13.3 / 41.7 | 16.4 / 59.8 |
| Unfinished neighbor | Binding | 423.7 / 806.5 | 16.6 / 32.1 | 67.0 / 184.2 | 14.3 / 58.1 | 14.9 / 37.3 |
| Valid | Character | 105.6 / 168.8 | 82.9 / 137.2 | 29.9 / 58.6 | 85.0 / 116.3 | 7.3 / 23.6 |
| Valid | Binding | 158.2 / 294.6 | 118.6 / 412.3 | 49.9 / 216.3 | 80.9 / 154.1 | 7.2 / 18.6 |

## 128 locals in one method

| Source state | Edit | Full Bolt before | Full Bolt after | Full C# | Viewport Bolt after | Viewport C# |
|---|---|---:|---:|---:|---:|---:|
| Unfinished edited statement | Character | 122.3 / 170.9 | 7.1 / 10.5 | 20.6 / 73.7 | 6.2 / 7.2 | 4.1 / 4.6 |
| Unfinished edited statement | Binding | 111.6 / 168.2 | 7.2 / 8.2 | 10.1 / 27.8 | 6.4 / 7.9 | 4.4 / 8.2 |
| Unfinished neighbor | Character | 158.8 / 235.6 | 6.9 / 8.3 | 21.6 / 52.7 | 7.1 / 8.2 | 9.2 / 30.1 |
| Unfinished neighbor | Binding | 128.1 / 191.9 | 7.1 / 30.5 | 13.7 / 60.3 | 6.7 / 13.4 | 8.2 / 19.4 |
| Valid | Character | 106.0 / 185.2 | 90.1 / 148.3 | 20.0 / 51.3 | 96.1 / 176.8 | 10.2 / 86.4 |
| Valid | Binding | 102.5 / 279.2 | 76.4 / 124.5 | 29.8 / 44.1 | 177.2 / 339.1 | 19.9 / 125.5 |

## Cost of recoloring an unfinished document

A separate Bolt-only test switches to another document, then asks for full colors on the original broken document again. This times classification and delivery with a warm declaration model. It excludes typing and project reanalysis. Full token arrays matched before and after on all nine workloads. [Baseline samples](semantic-recovery-before-windows-x64.json) · [Current samples](semantic-recovery-windows-x64.json)

| Unfinished file, 512 units | Bolt before | Bolt after |
|---|---:|---:|
| Sibling methods | 20.4 / 21.7 | 14.0 / 15.8 |
| Locals in one method | 269.9 / 292.6 | 5.9 / 8.1 |
| Nested blocks with inferred locals | 120.2 / 144.9 | 24.6 / 26.8 |

## Verification

The integrated Release build passed all 18 targeted compiler and editor suites, and the VS Code extension passed all 30 unit tests. Replaying all 43 example source files produced identical token arrays on the baseline, the new color-only path, and the new full navigation index. The editor tests also cover UTF-16 ranges, incomplete local declarations and shadowing, configuration and cross-file changes, rapid typing, cancellation, and split editors.
