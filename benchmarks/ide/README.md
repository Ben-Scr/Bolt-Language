# IDE latency benchmarks

The [Windows x64 results](../results/ide-windows-x64.md) cover Bolt language-server requests, editor clients, Roslyn language services and TextMate coloring.

The [viewport coloring results](../results/valid-viewport-windows-x64.md) include Bolt and Roslyn full-document, viewport and VS Code renderer timings for valid and unfinished edits. The [previous comparison](../results/fresh-semantic-windows-x64.md) records the original gap.

## Bolt language server

Run the optimized compiler and, optionally, a baseline build on the same host. The paired run keeps two independent stdio servers open and alternates their order for each sample. Each process receives the same unsaved edits, waits for its outstanding analysis between samples, and checks completions, definitions, reference counts, diagnostics and semantic token data. The harness also checks the semantic token digest between builds.

```powershell
python benchmarks/ide/bolt.py --bolt path/to/new/bolt.exe --baseline-bolt path/to/old/bolt.exe --json after.json --baseline-json before.json
python benchmarks/ide/typing.py --bolt path/to/new/bolt.exe --baseline-bolt path/to/old/bolt.exe --json typing-after.json --baseline-json typing-before.json
python benchmarks/ide/recovery.py --bolt path/to/new/bolt.exe --baseline-bolt path/to/old/bolt.exe --json recovery-after.json --baseline-json recovery-before.json
```

By default both drivers use 16, 128 and 512 generated methods and discard five warmups before retaining 30 samples. Each fixture contains a field, a method and a typed receiver. The caret for the interactive queries is in the last generated method. The ordinary edit toggles one digit in the first method. The burst sends seven incremental edits back to back before requesting full color data. The typing driver also requests a completion for a dot just inserted on the client and queries a buffer containing a syntax error.

The timer starts before sending the edit or request and stops when the Python client receives the decoded result. Validation runs outside the timer. The output includes the binary hash, raw timings, medians, nearest-rank p95, and a single observation for process startup and first-open coloring per fixture size.

The recovery driver isolates recoloring cost by switching documents on a warmed server. It times a fresh full-document classification for three shapes of unfinished file, covering sibling methods, locals in one long method, and nested blocks with inferred locals.

## Coloring through the Bolt and C# language servers

`compare_lsp.py` times both real stdio servers with the same Python client. It restores a local .NET 10 project using an empty NuGet source list, waits for Roslyn's project initialization, and verifies that both servers resolve a method declared in a second file. Install the official Roslyn tool in the ignored build directory and pass its language server executable. [Roslyn tool documentation](https://github.com/dotnet/roslyn/blob/main/src/LanguageServer/roslyn-language-server/README.md)

```powershell
dotnet tool install roslyn-language-server --version 5.13.0-1.26514.10 --tool-path build/ide-perf/roslyn-lsp
$server = (Get-ChildItem build/ide-perf/roslyn-lsp -Recurse -Filter Microsoft.CodeAnalysis.LanguageServer.exe | Select-Object -First 1).FullName
python benchmarks/ide/compare_lsp.py --bolt path/to/new/bolt.exe --baseline-bolt path/to/old/bolt.exe --csharp $server --methods 128 512 --runs 30 --warmup 5 --json lsp-coloring.json
```

The `methods` layout generates separate methods. The `locals` layout puts the same number of local declarations inside one method, all visible at the edit. The edit is on the penultimate generated line. The client alternates `widget.Add(input)` with `widget.Value` to change the binding from a method to a field. A second workload types and deletes one character, alternating the two declared fields `Value` and `Values`. Both run on valid source, with an unfinished `widget.` on the following line, and with an unclosed parenthesis in the statement being edited.

The client requests semantic tokens for the complete document or the final 60 lines. It uses each server's advertised range endpoint when available and uses the full endpoint only for complete documents. The client checks the edited token's exact span and category, the shifted following token, and every encoded token against the corresponding reference response. It verifies the viewport against the same slice of the full response. When a baseline is supplied, every measured full-document result must also match between Bolt builds. The timer includes delivering the unsaved edit and receiving the decoded semantic tokens. Visual rendering, project loading and reference validation are outside the timer.

The current driver also opens each distinct Bolt text in a fresh reference server and takes its fully checked first-open token array as the expected document. With `--baseline-bolt` it uses the frozen baseline executable for this check. Every measured candidate and baseline viewport must equal the corresponding slice of that clean document and each other when both servers support ranges.

For a valid editing sequence with no repeated document versions, `--varied-sites` selects distinct methods near the end of the document and changes a member access at each site. A fixed seed controls the sites and the field/method replacements. The output records the sites and source hashes. The timer ends on the first viewport response after each unsaved edit.

```powershell
python benchmarks/ide/compare_lsp.py --bolt path/to/new/bolt.exe --baseline-bolt path/to/old/bolt.exe --csharp $server --methods 512 --varied-sites 97103 --runs 20 --warmup 5 --json varied-coloring.json
python benchmarks/ide/compare_lsp.py --bolt path/to/new/bolt.exe --baseline-bolt path/to/old/bolt.exe --csharp $server --methods 512 --layouts locals --context mixed --states valid --edits type_character --runs 12 --warmup 5 --json mixed-coloring.json
python benchmarks/ide/compare_lsp.py --bolt path/to/new/bolt.exe --baseline-bolt path/to/old/bolt.exe --csharp $server --methods 2048 --layouts locals --states valid unfinished_statement --edits type_character --runs 20 --warmup 5 --json large-valid-and-unfinished.json
python benchmarks/ide/compare_lsp.py --bolt path/to/new/bolt.exe --baseline-bolt path/to/old/bolt.exe --csharp $server --methods 512 --layouts locals --states valid --edits type_character --runs 30 --warmup 5 --json independent-512-repeat.json
python benchmarks/ide/compare_lsp.py --bolt path/to/new/bolt.exe --baseline-bolt path/to/old/bolt.exe --csharp $server --methods 512 --layouts locals --first-edit --runs 10 --warmup 0 --json first-edit.json
python tests/lsp_semantic_oracle.py --bolt path/to/new/bolt.exe --oracle path/to/old/bolt.exe
```

The first-edit measurement starts a new server and project for each sample. It opens the complete source, resolves `Value` to its definition in the helper file, and requests full colors before sending the first edit. The measured keystroke inserts `s` to bind `Values`. Its first viewport response must match a slice of the complete revised source's full colors from a separate server. The report also records time from `didOpen` to initial and revised colors, which includes project loading and the definition request. Server launch, SDK restore and language-server initialization precede `didOpen`. The host filesystem caches stay warm.

The mixed fixture keeps 512 locals in the edited method, imports the helper namespace, declares an auto-property on the edited class, and adds a neighboring method that reads the getter of a generic class instantiated with `int`. Both servers must classify the auto-property declaration and the generic getter use as properties. The differential test compares incremental range and full tokens, then diagnostics in both project files, to fresh full analysis. It covers inferred receivers with same-spelling fields and properties, lexical shadowing, private-type visibility, cross-file getter effects, generic instantiation, lambda captures, edits inside conditional branches, no-op version changes, queued edits that restore the original text, errors and repairs, document reopening, and seeded random edit sequences.

The [2,048-local stress results](../results/valid-viewport-large-windows-x64.json) cover valid and unfinished statements near the end of a 2,056-line document. Twenty character insertions or backspaces follow five warmups for both the full document and its final 60 lines.

```powershell
python benchmarks/ide/compare_lsp.py --bolt path/to/new/bolt.exe --baseline-bolt path/to/old/bolt.exe --csharp $server --methods 2048 --layouts locals --states valid unfinished_statement --edits type_character --runs 20 --warmup 5 --json large-coloring.json
```

## Member completion through Bolt and C#

`member_completion.py` times the standard `textDocument/completion` request after two incremental edits in a method with 512 locals. The first edit replaces the receiver's final letter and removes its old dot. The second types a dot. The timer starts before the first edit and stops on the first decoded completion reply. The valid case keeps the following `Add(input)` call. The unfinished case leaves the member name empty. Every reply must include the shared method and the new receiver's declared members and exclude the previous receiver's distinct members. Server order rotates across all six permutations. The report retains individual timings, response versions, observed list sizes, edit positions and executable hashes. [Windows x64 completion results](../results/fresh-member-completion-windows-x64.json)

```powershell
$server = (Get-ChildItem build/ide-perf/roslyn-lsp -Recurse -Filter Microsoft.CodeAnalysis.LanguageServer.exe | Select-Object -First 1).FullName
python benchmarks/ide/member_completion.py --bolt path/to/new/bolt.exe --baseline-bolt path/to/old/bolt.exe --csharp $server --size 512 --runs 30 --warmup 6 --json member-completion.json
```

## In-process C# semantic services

The C# driver uses a persistent Roslyn workspace and the language services shipped in the .NET 10 SDK's `dotnet-format` directory. Run each size separately. The arguments select the number of generated methods, samples, warmups and output file.

```powershell
dotnet run -c Release --project benchmarks/ide/roslyn -- 128 30 5 roslyn-128.json
```

The C# fixture uses the same method bodies, caret and literal edit. Its timings cover the in-process APIs, including applying the workspace change on edit workloads. Bolt's stdio measurements also include request scheduling, serialization, pipe transport and client decoding. The two services can produce different completion candidates and classification spans. The results describe those particular workloads.

## First-pass lexical coloring

Install the extension's locked dependencies and supply the C# grammar from your VS Code installation.

```powershell
npm ci --prefix editors/vscode
node benchmarks/ide/textmate.cjs path/to/VSCode/resources/app/extensions/csharp/syntaxes/csharp.tmLanguage.json 128 30 5 textmate-128.json
```

Both grammars run through the same TextMate tokenizer, Oniguruma engine and theme. Full-file timing starts at line one with a warmed grammar. Single-line timing uses the preceding line's grammar state, and the harness verifies that the edit leaves the next line's starting state unchanged. Output includes grammar hashes and engine versions.

The [editor client benchmarks](../editor-clients/README.md) exercise the IntelliJ session, Visual Studio adapter and VS Code decoration preparation separately. Screen painting and suggestion-popup display are outside the timed workloads.

## Visible classification in VS Code

The Windows renderer benchmark requires VS Code Desktop, Python with `pywin32` and `playwright`, the locked dependencies in `editors/vscode`, the Bolt executable, and Microsoft's Roslyn language-server executable for .NET 10. Playwright connects to the installed Code workbench. The test creates a private Windows desktop, isolated Code profiles, and temporary projects.

```powershell
python benchmarks/ide/renderer.py --code "$env:LOCALAPPDATA/Programs/Microsoft VS Code/Code.exe" --bolt path/to/bolt.exe --csharp path/to/Microsoft.CodeAnalysis.LanguageServer.exe --warmup 5 --runs 20 --json visible-coloring.json
```

Each language uses the same minimal VS Code LanguageClient adapter and the production server's `textDocument/semanticTokens/range` endpoint. The fixture has 512 locals in one method and a member declared in a separate file. After resolving the method definition, `--state valid` removes one extra space and `--state unfinished` (the default) inserts an unmatched parenthesis. Both setup edits occur before timing. The harness waits for the semantic method foreground, then alternates `widget.Add(input)` and `widget.Value` through the same editor command. The semantic theme assigns unique foreground colors to methods and fields. Each sample checks both the returned token at the edited document version and the computed CSS foreground of the new member text in Monaco.

The renderer's clock measures keydown to the DOM color change, keydown to visible text change, and visible text change to the new color. Timings include VS Code scheduling, the extension host, the language server, and Monaco's DOM update. They end before physical display presentation. The output retains every sample, the requested line intervals, Code and server identities, and the original server capabilities. Results characterize the shared test adapter's scheduling. The packaged editor extensions can use different scheduling policies.

The package mode measures a Bolt VSIX and its configured compiler using the extension's normal semantic-token scheduling and the Dark Modern palette. The benchmark driver contributes commands for editing the target, verifying its token, and disabling semantic coloring for a control. The workbench checks the actual extension's method and field foregrounds on every timed edit. Public editor commands verify the initial cross-file definition and the final semantic classification outside the measured interval. Supplying the previous VSIX and compiler runs both pairs in alternating order on the same fixture.

```powershell
python benchmarks/ide/renderer.py --code "$env:LOCALAPPDATA/Programs/Microsoft VS Code/Code.exe" --bolt path/to/new/bolt.exe --vsix path/to/new.vsix --baseline-bolt path/to/previous/bolt.exe --baseline-vsix path/to/previous.vsix --warmup 2 --runs 10 --json visible-bolt-packages.json
```

For an extension-only A/B, use the same executable for both compiler arguments. Run once with `--theme "Dark Modern"` to exercise the shipped palette decorations and once with `--theme "Bolt C# Dark"` to exercise the native semantic theme. Both use the shipped foreground values without custom color rules. Add `--verify-each` to validate the public provider's token kind for each document version after its visible-color timing ends. The harness records the rendered span's CSS classes and repeats both member spellings with semantic highlighting disabled after all timed samples to establish their lexical foregrounds.

Use `--control-vsix` to include an intermediate extension build on the final compiler in the same trial. The renderer rotates the editor order after each edit. The `bolt_before`, `bolt_control`, and `bolt` entries identify the original release, intermediate extension, and final release.
