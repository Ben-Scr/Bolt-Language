# Fresh viewport coloring while typing on Windows x64

The original 85.0 ms Bolt versus 7.3 ms C# workload types or deletes one character near the end of a valid method with 512 locals. A dedicated repeat measured 73.77 ms for previous Bolt, 11.45 ms for updated Bolt and 7.84 ms for C#. The same row in the broader matrix measured 54.24 ms for previous Bolt, 7.36 ms for updated Bolt and 4.71 ms for C#. The two comparisons used fresh server processes with different preceding request histories. All comparison tables use median / p95 milliseconds.

In the main matrix, the updated Bolt median was lower in 16 of 16 valid workloads and 32 of 32 unfinished workloads. At 2,048 locals, a valid viewport edit still took 25.33 ms for Bolt and 12.66 ms for C#. [Main matrix](valid-viewport-lsp-windows-x64.json) · [Dedicated repeat](valid-viewport-quiet-512-windows-x64.json) · [Larger file](valid-viewport-large-windows-x64.json)

## What the timers measure

The host ran Windows 11 x64 on an AMD Ryzen 9 7900X with 24 logical processors. Processes were warmed for each measurement series. The sample order, request history and other machine activity can affect the timings, especially p95.

The protocol benchmark sends an incremental unsaved edit and immediately requests semantic tokens for the last 60 lines or the full document. The timer stops after the client reads and decodes the response. Both Bolt builds and Microsoft's Roslyn 5.13.0-1.26514.10 used the same Python client, UTF-16 positions, stdio transport, edit sequence and request extent. Ordering rotated between the three warmed processes. The previous and updated Bolt servers were built in Release mode with MSVC from a frozen copy of the same workspace, applying only the editor and compiler changes under test. The raw samples record executable hashes. [Driver and reproduction commands](../ide/README.md#coloring-through-the-bolt-and-c-language-servers)

Each project contains a second file declaring the edited member. A character edit types or deletes the final character in `widget.Values`. A binding edit switches between `widget.Add(input)` and `widget.Value`. For each Bolt source version, the expected response comes from opening that text in a fresh baseline compiler process. The benchmark checks the edited span, the shifted following token and the entire viewport against the corresponding part of the full token stream.

The visible-color benchmark starts at a VS Code keydown or the appearance of the new text. It ends when Monaco reports the expected semantic foreground on the new member. It records the token kind and document version as well as the rendered color. This includes editor scheduling and the DOM update. Physical display scanout is outside the measurement. [Renderer driver](../ide/README.md#visible-classification-in-vs-code)

## Visible colors in VS Code

Both servers used VS Code 1.148.0 and the same range-only language-client adapter. Twenty alternating method/field edits per language followed five warmups. Every measured request covered the same visible lines in both languages.

| 512 locals in one method | Bolt keydown to color | C# keydown to color | Bolt visible text to color | C# visible text to color |
|---|---:|---:|---:|---:|
| Valid | 164.4 / 165.5 | 172.1 / 180.6 | 159.5 / 162.5 | 167.3 / 172.2 |
| Unfinished | 164.2 / 165.9 | 172.3 / 200.0 | 159.4 / 162.4 | 167.7 / 197.0 |

Values are median / p95 milliseconds. The raw samples include the per-edit foregrounds, requested ranges, document versions and server identities. [Valid renderer samples](ide-visible-fresh-valid-windows-x64.json) · [Unfinished renderer samples](ide-visible-fresh-unfinished-windows-x64.json)

### Installed Bolt extension

Two isolated VS Code profiles on the stock Dark Modern theme ran the actual packages and compilers. The first used the repository's existing 0.2.21 package and the previous compiler. The second used the new 0.2.22 package and the updated compiler. Each profile received ten measured edits after two warmups. Disabling semantic highlighting returned both member spellings to the same lexical foreground.

| 512 locals | Previous keydown to color | Updated keydown to color | Previous visible text to color | Updated visible text to color |
|---|---:|---:|---:|---:|
| Valid | 520.5 / 562.7 | 68.5 / 81.9 | 516.5 / 559.4 | 65.0 / 78.6 |
| Unfinished | 503.8 / 529.0 | 63.1 / 76.8 | 500.0 / 525.9 | 60.0 / 73.7 |

[Valid package samples](ide-visible-upgrade-valid-windows-x64.json) · [Unfinished package samples](ide-visible-upgrade-unfinished-windows-x64.json) · [Local VS Code 0.2.22 package](../../editors/vscode/bolt-language-0.2.22.vsix)

A compiler-only comparison using the older package kept the valid visible-text-to-color median near 500 ms. The package now starts refreshing after 16 ms for an isolated edit and gives rapid edits 32 ms to settle. It cancels obsolete versions and keeps at most one viewport refresh in flight. Separate tests held the compiler constant to isolate the scheduling change and exercised slow responses during typing bursts. [Compiler-only package comparison](ide-visible-shipped-sdk-fresh-valid-windows-x64.json) · [Scheduling comparison on valid code](ide-visible-debounce-valid-windows-x64.json) · [Scheduling comparison on unfinished code](ide-visible-debounce-unfinished-windows-x64.json) · [Burst results](ide-visible-burst-windows-x64.json)

## Language-server results

All entries give median / p95 milliseconds. The main matrix uses 30 samples after five warmups in each of 48 workloads. Each layout puts either the specified number of locals in one method or that number of separate methods in one file. [All 4,320 samples, response sizes and executable hashes](valid-viewport-lsp-windows-x64.json)

### Typing and backspacing one character with one long method

| Workload | Previous Bolt | Updated Bolt | C# |
|---|---:|---:|---:|
| 128 locals, valid | 40.6 / 48.9 | 4.4 / 6.2 | 4.5 / 6.6 |
| 128 locals, unfinished neighbor | 5.1 / 6.5 | 4.3 / 7.5 | 3.3 / 4.5 |
| 128 locals, unfinished edited statement | 5.1 / 7.3 | 4.2 / 5.9 | 3.1 / 3.9 |
| 512 locals, valid | 54.2 / 60.6 | 7.4 / 8.8 | 4.7 / 6.7 |
| 512 locals, unfinished neighbor | 10.8 / 13.7 | 7.9 / 9.4 | 4.2 / 5.7 |
| 512 locals, unfinished edited statement | 11.1 / 13.3 | 8.0 / 10.0 | 4.0 / 4.7 |

### Switching a field and method with one long method

| Workload | Previous Bolt | Updated Bolt | C# |
|---|---:|---:|---:|
| 128 locals, valid | 43.6 / 48.2 | 4.3 / 6.5 | 6.8 / 9.5 |
| 128 locals, unfinished neighbor | 4.4 / 6.2 | 3.7 / 4.8 | 3.4 / 4.1 |
| 128 locals, unfinished edited statement | 4.9 / 6.0 | 4.0 / 6.1 | 2.8 / 3.8 |
| 512 locals, valid | 53.0 / 62.0 | 7.0 / 8.5 | 4.8 / 6.7 |
| 512 locals, unfinished neighbor | 10.1 / 13.0 | 7.8 / 9.0 | 4.1 / 4.7 |
| 512 locals, unfinished edited statement | 9.6 / 13.5 | 8.0 / 9.7 | 4.0 / 4.9 |

### Typing and backspacing one character with sibling methods

| Workload | Previous Bolt | Updated Bolt | C# |
|---|---:|---:|---:|
| 128 methods, valid | 35.7 / 51.6 | 4.7 / 7.1 | 6.4 / 8.9 |
| 128 methods, unfinished neighbor | 6.2 / 9.4 | 5.4 / 7.3 | 4.1 / 4.6 |
| 128 methods, unfinished edited statement | 7.0 / 10.8 | 6.7 / 9.3 | 4.2 / 6.2 |
| 512 methods, valid | 54.0 / 79.3 | 10.0 / 15.5 | 4.6 / 7.5 |
| 512 methods, unfinished neighbor | 22.7 / 30.9 | 18.2 / 22.2 | 5.2 / 6.6 |
| 512 methods, unfinished edited statement | 31.2 / 47.7 | 24.1 / 37.7 | 7.8 / 31.4 |

### Switching a field and method with sibling methods

| Workload | Previous Bolt | Updated Bolt | C# |
|---|---:|---:|---:|
| 128 methods, valid | 36.7 / 54.4 | 5.0 / 8.1 | 9.1 / 15.4 |
| 128 methods, unfinished neighbor | 6.1 / 9.2 | 4.9 / 6.6 | 4.1 / 5.8 |
| 128 methods, unfinished edited statement | 6.7 / 9.5 | 5.9 / 8.7 | 4.0 / 6.5 |
| 512 methods, valid | 50.8 / 70.2 | 8.9 / 12.9 | 4.9 / 8.1 |
| 512 methods, unfinished neighbor | 25.6 / 34.3 | 21.5 / 27.6 | 6.1 / 9.0 |
| 512 methods, unfinished edited statement | 45.3 / 64.7 | 34.2 / 57.9 | 15.8 / 35.1 |

### Typing with 2,048 locals

| Workload | Previous Bolt | Updated Bolt | C# |
|---|---:|---:|---:|
| Valid, viewport | 136.6 / 162.3 | 25.3 / 34.4 | 12.7 / 32.7 |
| Valid, document | 140.2 / 164.3 | 48.2 / 53.1 | 129.0 / 250.4 |
| Unfinished edited statement, viewport | 46.5 / 51.9 | 30.4 / 35.5 | 9.5 / 17.7 |
| Unfinished edited statement, document | 61.6 / 69.7 | 47.4 / 50.9 | 109.0 / 146.6 |

Twenty samples followed five warmups for each server and workload. [Raw 2,048-local results](valid-viewport-large-windows-x64.json)

A second run measured valid viewport medians of 107.04 ms for previous Bolt, 20.77 ms for updated Bolt and 10.53 ms for C#. With the edited statement unfinished, those medians were 42.36, 26.71 and 7.92 ms. The ordering held across both viewport and full-document comparisons. Other native builds were active in both runs. [Independent 2,048-local samples](valid-viewport-repeat-large-windows-x64.json)

### Different edit sites and project features

| Workload | Previous Bolt | Updated Bolt | C# |
|---|---:|---:|---:|
| Different site and unique text per edit, viewport | 69.2 / 74.4 | 13.0 / 14.9 | 23.4 / 27.0 |
| Imported namespace and properties, viewport | 63.8 / 96.5 | 9.1 / 10.6 | 16.3 / 20.4 |
| Imported namespace and properties, full document | 59.8 / 68.3 | 10.4 / 13.8 | 87.0 / 100.5 |

The first row edits 25 distinct methods with a fixed seed, discarding five warmups. The mixed project uses a generic getter in another file and an auto-property in the edited class, with 12 measurements after five warmups. [Varied edits](valid-viewport-varied-windows-x64.json) · [Mixed project](valid-viewport-mixed-windows-x64.json)

### Independent repeat of the original 512-local case

| Workload | Previous Bolt | Updated Bolt | C# |
|---|---:|---:|---:|
| Viewport | 73.8 / 83.6 | 11.4 / 18.3 | 7.8 / 13.4 |
| Document | 76.6 / 89.7 | 15.9 / 22.4 | 106.1 / 138.7 |

The repeat starts a new set of processes dedicated to valid typing. The main matrix also exercises field-to-method edits and multiple request extents in each process. Both use the same timed endpoints. [Independent samples](valid-viewport-quiet-512-windows-x64.json) · [Original 85.0 ms versus 7.3 ms result](fresh-semantic-windows-x64.md#512-locals-in-one-method)

### First edit in a newly opened project

| Workload | Previous Bolt | Updated Bolt | C# |
|---|---:|---:|---:|
| First edit to fresh viewport | 95.2 / 145.4 | 17.1 / 17.7 | 63.7 / 143.8 |
| Open to initial full colors | 184.4 / 227.3 | 176.7 / 282.6 | 4693.6 / 8516.9 |
| Open to revised viewport | 280.6 / 373.7 | 195.1 / 300.9 | 4754.8 / 8579.8 |

Each of the ten samples per server used a new process and project. The first edit followed a cross-file definition request and initial full colors. The first revised viewport matched all 687 spans from an independent full analysis. The open timings include project loading and the definition request. Process startup, restore and initialization preceded the timer, and filesystem caches were warm. Other native builds were intermittently active during the protocol runs. [First-edit timings](valid-viewport-first-edit-windows-x64.json)

## Member recommendations

| Workload | Previous Bolt | Updated Bolt | C# |
|---|---:|---:|---:|
| Valid | 4.2 / 16.3 | 3.6 / 7.0 | 12.6 / 23.5 |
| Unfinished | 4.0 / 6.4 | 3.5 / 6.6 | 12.0 / 30.0 |

These timings include changing the receiver, typing the dot and reading the first decoded standard completion response. Each server had to return the newly selected receiver’s members and exclude the previous receiver’s distinct members. There were 512 locals, six warmups and 30 measured changes per server and file state. [Completion samples and response counts](fresh-member-completion-windows-x64.json)

## Other Bolt IDE operations

Two warmed Bolt processes received the same operations in alternating order on a 512-method file. Each row gives the median / p95 milliseconds from 20 measurements after five warmups. [Valid file before](valid-viewport-bolt-before-windows-x64.json) · [Valid file after](valid-viewport-bolt-windows-x64.json) · [Unfinished file before](valid-viewport-typing-before-windows-x64.json) · [Unfinished file after](valid-viewport-typing-windows-x64.json)

| Operation | Previous Bolt | Updated Bolt |
|---|---:|---:|
| Member completion | 0.2 / 0.3 | 0.2 / 0.3 |
| Scope completion | 3.6 / 4.3 | 3.6 / 4.2 |
| Hover | 0.2 / 0.2 | 0.2 / 0.2 |
| Go to definition | 0.1 / 0.1 | 0.1 / 0.2 |
| Prepare rename | 0.1 / 0.1 | 0.1 / 0.1 |
| Rename preview | 147.1 / 170.1 | 146.9 / 169.7 |
| Signature help | 0.4 / 0.5 | 0.4 / 0.5 |
| Find references | 6.5 / 7.7 | 6.5 / 7.7 |
| Document symbols | 7.5 / 9.9 | 8.1 / 10.2 |
| Read full semantic colors | 3.6 / 4.0 | 3.5 / 5.4 |
| Edit to fresh full colors | 92.5 / 113.0 | 23.8 / 32.8 |
| Edit to member completion | 2.5 / 3.2 | 2.6 / 3.9 |
| Edit to diagnostics | 69.4 / 82.2 | 11.4 / 13.2 |
| Seven edits to fresh full colors | 147.6 / 175.0 | 25.7 / 33.0 |
| Completion for a pending dot | 1.7 / 2.4 | 1.6 / 1.9 |
| Read unfinished member completions | 0.2 / 0.4 | 0.2 / 0.4 |
| Read unfinished full colors | 3.7 / 3.9 | 3.5 / 3.7 |
| Edit to fresh unfinished full colors | 24.6 / 26.8 | 18.9 / 19.9 |

## Compiler changes

When an edit stays inside one eligible ordinary method, Bolt verifies the current project inputs and compares both the physical and preprocessed source around the parsed body. It rechecks the affected statements using the compiler's type and overload rules, retains unchanged scalar declarations at the start of the method, and updates navigation positions that moved. A batch that restores the exact checked sources can reuse the complete result. Changes to declarations, getter effects or generated code still take the full compiler path. Bolt can reuse the parsed files in dependency order for that check.

On long methods with consecutive local declarations, the parser also recognizes a complete statement boundary in an identical source prefix. It preserves those syntax nodes and their ordered type annotations, then parses the changed remainder. This optimization starts at 16 complete declarations in files of at least 2 KiB. Files with directives or interpolations still use the ordinary parser. Conditional files can use incremental semantic checking once parsed.

Viewport requests build the index for the requested lines. The checker can skip unchanged embedded-library bodies after establishing that their tokens have no occurrences in the target source. Completion maintains its own ordered document snapshot so refreshing declarations does not delay receipt of a color request. For unfinished edits, diagnostics reuse a parser failure only when the file bytes and preprocessing options still match.

## Correctness checks

The independent language-server differential applied 80 document versions and compared output with fresh compiler processes. It checked the viewport, full tokens, diagnostic locations and messages, and same-named method references that must point into different declarations. It included undoing an edit in a queued batch, changing conditional branches, changing a declaration in another file, introducing errors and repairing them. The integrated workspace build also matched the frozen benchmark build across all 80 versions. [Differential test](../../tests/lsp_semantic_oracle.py)

The release passed 638 further comparisons on CRLF, UTF-16, multiline comments and interpolations, plus 48 comparisons covering changes to retained declarations and source locations. All 43 example files returned the same full-document token arrays before and after the change, including after building the full navigation index. A dedicated regression verifies that a payload enum and its cases have the same colors on first paint as after navigation.

The integrated Release build passed all 20 targeted suites, including 461 compiler unit cases. The extension passed all 31 Node tests. The syntax-prefix comparison covered 78 inputs, including 25 syntax errors with matching diagnostic locations and intact prior cache entries.

The local SDK includes other workspace changes. Its tested compiler has SHA-256 `43f71228291ea116c66f5e314106deb061824d37c2c6101818e373f09f38ba4e`. The isolated Release compiler used for the timing comparisons has SHA-256 `ff4c6ee99f44401c6f71eea4572c0a2ccb897b7cbc1ffd4b08d0e1d4af64f82e`.
