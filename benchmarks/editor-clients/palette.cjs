// Run with Node from any directory. Timings cover lexical coloring in the
// shared VS Code/Visual Studio scanner, including production span allocation.
const { readFileSync } = require('node:fs');
const assert = require('node:assert/strict');
const path = require('node:path');
const root = path.resolve(__dirname, '../..');
const palette = process.argv.slice(2).find(arg => !arg.startsWith('--')) || path.join(root, 'editors/vscode/src/editor-palette.cjs');
const { scanUntil, rewindLexical, semanticViewport } = require(path.resolve(palette));
const text = ['StandaloneStrings', 'Numerics/BigInteger', 'Ecs']
    .map(name => readFileSync(path.join(root, 'stdlib/System', name + '.bolt'), 'utf8')).join('\n');
const lines = text.split('\n');
function measure(name, source, run) {
    const times = [];
    let tokens;
    for (let i = 0; i < 80; i++) {
        const start = performance.now();
        const count = run(i);
        const elapsed = performance.now() - start;
        if (i >= 20) times.push(elapsed);
        if (tokens !== undefined && tokens !== count) throw Error('Span count changed');
        tokens = count;
    }
    const sorted = [...times].sort((a, b) => a - b);
    console.log(JSON.stringify({ name, utf16: source.length, tokens, samples: times.length,
        medianMs: (sorted[29] + sorted[30]) / 2, p95Ms: sorted[56],
        rawMs: process.argv.includes('--samples') ? times.map(ms => +ms.toFixed(6)) : undefined }));
}
for (const [name, source] of [['viewport', lines.slice(0, 60).join('\n')], ['document', text]]) {
    measure(name, source, () => {
        const spans = [];
        scanUntil(source, 0, source.length, spans);
        return spans.length;
    });
}
// Compare the previous Visual Studio full scan with its incremental scanner on
// the same alternating edit three quarters of the way through a document.
const editedLine = Math.floor(lines.length * 0.75);
const offset = lines.slice(0, editedLine).join('\n').length + 1;
const revisions = ['// revision A\n', '// revision B\n'].map(comment => text.slice(0, offset) + comment + text.slice(offset));
const initial = [], expected = [];
const check = { lexical: initial, cursor: scanUntil(revisions[0], 0, revisions[0].length, initial) };
rewindLexical(check, offset);
scanUntil(revisions[1], check.cursor, revisions[1].length, initial);
scanUntil(revisions[1], 0, revisions[1].length, expected);
assert.deepEqual(initial, expected);
for (const incremental of [false, true]) {
    const entry = { lexical: [], cursor: 0 };
    measure(incremental ? 'VS incremental edit' : 'VS full rescan on edit', revisions[0], i => {
        if (incremental) rewindLexical(entry, offset);
        else { entry.lexical.length = 0; entry.cursor = 0; }
        const source = revisions[i % 2];
        entry.cursor = scanUntil(source, entry.cursor, source.length, entry.lexical);
        return entry.lexical.length;
    });
}
// Exercise the actual semantic viewport and the two offset-to-position
// conversions needed when the extension paints a previously unseen span.
const { TextDocument } = require(path.join(root, 'editors/vscode/node_modules/vscode-languageserver-types'));
const rows = 5000, original = 'Class Method Value\n'.repeat(rows);
const documents = [original, 'x' + original].map((s, i) => TextDocument.create('file:///bench.bolt', 'bolt', i, s));
const data = [];
for (let line = 0; line < rows; line++) data.push(line ? 1 : 0, 0, 5, 0, 0, 0, 6, 6, 0, 0, 0, 7, 5, 0, 0);
const view = { start: { line: 2500, character: 0 }, end: { line: 2560, character: 0 } };
let document = documents[0];
const visible = semanticViewport(data, ['class'], new Set(['class']), line => document.offsetAt({ line, character: 0 }));
measure('VS Code semantic repaint after earlier edit', original, i => {
    const insert = !(i % 2);
    document = documents[insert ? 1 : 0];
    visible.applyChanges([{ range: { start: { line: 0, character: 0 }, end: { line: 0, character: insert ? 0 : 1 } },
        text: insert ? 'x' : '' }]);
    const spans = visible(view);
    for (const span of spans) span.range ??= [document.positionAt(span.start), document.positionAt(span.end)];
    if (spans[0].range[0].line !== view.start.line || spans[0].start !== document.offsetAt(view.start))
        throw Error('Stale semantic position');
    return spans.length;
});
