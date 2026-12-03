// Usage: node benchmarks/ide/textmate.cjs path/to/csharp.tmLanguage.json [methods] [samples] [warmups] [output.json]
const fs = require('node:fs');
const path = require('node:path');
const crypto = require('node:crypto');
const assert = require('node:assert/strict');
const {createRequire} = require('node:module');
const fromExtension = createRequire(path.resolve(__dirname, '../../editors/vscode/package.json'));
const tm = fromExtension('vscode-textmate');
const onig = fromExtension('vscode-oniguruma');

async function main() {
    const [csharp, size = '128', samplesArg = '30', warmupsArg = '5', output] = process.argv.slice(2);
    if (!csharp) throw new Error('Supply the path to the C# JSON grammar bundled with VS Code.');
    const [methods, samples, warmups] = [size, samplesArg, warmupsArg].map(Number);
    if (![methods, samples, warmups].every(Number.isSafeInteger) || methods < 1 || samples < 1 || warmups < 0)
        throw new Error('Expected positive method and sample counts, and nonnegative warmups.');
    const wasm = fs.readFileSync(fromExtension.resolve('vscode-oniguruma/release/onig.wasm'));
    await onig.loadWASM(wasm.buffer.slice(wasm.byteOffset, wasm.byteOffset + wasm.byteLength));
    const methodLines = Array.from({length: methods}, (_, i) =>
        `    int Compute${i}(Widget widget, int input) { return widget.Add(input) + ${i}; }`);
    const paths = {bolt: path.resolve(__dirname, '../../editors/vscode/syntaxes/bolt.tmLanguage.json'), csharp};
    const report = {node: process.version, textmate: fromExtension('vscode-textmate/package.json').version,
        oniguruma: fromExtension('vscode-oniguruma/package.json').version, methods, samples, warmups, languages: {}};
    const jobs = [];
    for (const [language, file] of Object.entries(paths)) {
        const raw = fs.readFileSync(file, 'utf8');
        const parsed = tm.parseRawGrammar(raw, file);
        const registry = new tm.Registry({
            onigLib: Promise.resolve(onig),
            loadGrammar: async (scope) => scope === parsed.scopeName ? parsed : null,
            theme: {settings: [
                {scope: 'keyword, storage', settings: {foreground: '#569CD6'}},
                {scope: 'constant.numeric', settings: {foreground: '#B5CEA8'}},
                {scope: 'variable, entity.name', settings: {foreground: '#9CDCFE'}},
            ]},
        });
        const grammar = await registry.loadGrammar(parsed.scopeName);
        const lines = language === 'bolt'
            ? ['public class Widget { public: int Value; int Add(int x) { return Value + x; } }', 'public class Bench {', 'public:']
            : ['public class Widget { public int Value; public int Add(int x) { return Value + x; } }', 'public class Bench {'];
        const editLine = lines.length;
        lines.push(...methodLines, '}', language === 'bolt'
            ? 'static class Program { public: void Main() {} }' : 'static class Program { public static void Main() {} }', '');
        let before, after;
        let state = tm.INITIAL;
        for (let i = 0; i <= editLine; i++) {
            before = state;
            state = grammar.tokenizeLine2(lines[i], state).ruleStack;
        }
        after = state;
        const edited = lines[editLine].replace(' + 0;', ' + 1;');
        const changed = grammar.tokenizeLine2(edited, before);
        // An editor can stop propagating this particular edit at the end of the line.
        assert.ok(after.equals(changed.ruleStack));
        assert.ok(changed.tokens.length > 2);
        const metadata = {grammar_sha256: crypto.createHash('sha256').update(raw).digest('hex'),
            grammar_version: parsed.version, bytes: Buffer.byteLength(lines.join('\n')), results: {}};
        report.languages[language] = metadata;
        const cases = {
            full_file() {
                let previous = tm.INITIAL, tokens = 0;
                for (const line of lines) {
                    const row = grammar.tokenizeLine2(line, previous);
                    previous = row.ruleStack;
                    tokens += row.tokens.length / 2;
                }
                return tokens;
            },
            edited_line(iteration) {
                return grammar.tokenizeLine2(iteration % 2 ? lines[editLine] : edited, before).tokens.length / 2;
            },
        };
        for (const [name, run] of Object.entries(cases)) jobs.push({name, run, metadata, times: []});
    }
    // Alternate the order so both languages are measured throughout the run.
    for (let i = 0; i < warmups + samples; i++) {
        for (const job of i % 2 ? [...jobs].reverse() : jobs) {
            const start = process.hrtime.bigint();
            const tokens = job.run(i);
            const ms = Number(process.hrtime.bigint() - start) / 1e6;
            assert.ok(tokens > 1);
            job.tokens = tokens;
            if (i >= warmups) job.times.push(ms);
        }
    }
    for (const job of jobs) {
        const sorted = [...job.times].sort((a, b) => a - b);
        job.metadata.results[job.name] = {median_ms: (sorted[Math.floor((samples - 1) / 2)] + sorted[Math.floor(samples / 2)]) / 2,
            p95_ms: sorted[Math.ceil(samples * .95) - 1], token_runs: job.tokens, samples_ms: job.times};
    }
    const json = JSON.stringify(report, null, 2) + '\n';
    if (output) fs.writeFileSync(output, json);
    else process.stdout.write(json);
}

main().catch(error => { console.error(error); process.exitCode = 1; });
