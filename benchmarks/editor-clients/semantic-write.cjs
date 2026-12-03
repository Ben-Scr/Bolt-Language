// Time the extension's request dispatch after one typed character. The writer
// records notifications and requests; transport and compiler execution are outside the timer.
const fs = require('node:fs');
const path = require('node:path');
const { batchDocumentChanges } = require('../../editors/vscode/src/document-sync.cjs');
const { intellijColors } = require('../../editors/vscode/src/intellij-colors.cjs');

async function sample(policy, extent) {
    const sync = batchDocumentChanges(() => true);
    const wait = policy === 'typing_idle' ? sync.pendingWrite : sync.pendingColorWrite;
    const { middleware, feature } = intellijColors(undefined, undefined, wait);
    feature.preInitialize({ semanticTokensProvider: { full: true, range: true,
        legend: { tokenTypes: ['variable'], tokenModifiers: ['boltInactive'] } } });
    const doc = { version: 1 }, at = { line: 2, character: 4 }, insertion = { start: at, end: at };
    const range = { start: { line: 0, character: 0 }, end: { line: 30, character: 0 } };
    const uri = 'file:///Program.bolt', method = 'textDocument/semanticTokens/' + extent;
    await sync.sendNotification('textDocument/didOpen', async () => {}, { textDocument: { uri, version: doc.version } });
    doc.version++;
    let delivered, requestMs;
    const start = performance.now();
    const write = async (type, params) => {
        if (type === 'textDocument/didChange') {
            if (params.contentChanges.length !== 1 || params.contentChanges[0].text !== 'x') throw Error('Wrong edit');
            delivered = params.textDocument.version;
        } else if (type === method) {
            if (delivered !== doc.version) throw Error('Color request preceded the current document version');
            requestMs = performance.now() - start;
            return { data: new Uint32Array() };
        } else throw Error('Unexpected request: ' + type);
    };
    const sent = sync.sendNotification('textDocument/didChange', write,
        { textDocument: { uri, version: doc.version }, contentChanges: [{ range: insertion, text: 'x' }] });
    const request = () => sync.sendRequest(method, { textDocument: { uri } }, {}, write);
    if (extent === 'full') await middleware.provideDocumentSemanticTokens(doc, {}, request);
    else await middleware.provideDocumentRangeSemanticTokens(doc, range, {}, request);
    await sent;
    if (requestMs === undefined) throw Error('Missing color request');
    return requestMs;
}

async function main() {
    const output = process.argv[2], runs = Number(process.argv[3] ?? 30), warmup = 2;
    if (!output || !Number.isInteger(runs) || runs < 1) throw Error('Usage: node semantic-write.cjs output.json [samples]');
    const result = { platform: process.platform, arch: process.arch, node: process.version, runs, warmup,
        interval: 'typed edit enqueued to color request dispatched, with the edit version verified at the writer',
        metrics: {} };
    for (const extent of ['full', 'range']) {
        const samples = { typing_idle: [], visible_request: [] };
        for (let i = 0; i < warmup + runs; i++) {
            const order = i % 2 ? ['visible_request', 'typing_idle'] : ['typing_idle', 'visible_request'];
            for (const policy of order) {
                const ms = await sample(policy, extent);
                if (i >= warmup) samples[policy].push(ms);
            }
        }
        result.metrics[extent] = {};
        for (const [policy, raw] of Object.entries(samples)) {
            const sorted = [...raw].sort((a, b) => a - b);
            const median = (sorted[Math.floor((runs - 1) / 2)] + sorted[Math.floor(runs / 2)]) / 2;
            const p95 = sorted[Math.ceil(runs * 0.95) - 1];
            result.metrics[extent][policy] = { median_ms: median, p95_ms: p95, samples_ms: raw };
            console.log(extent, policy, median.toFixed(2), 'ms median,', p95.toFixed(2), 'ms p95');
        }
    }
    fs.mkdirSync(path.dirname(output), { recursive: true });
    fs.writeFileSync(output, JSON.stringify(result, null, 2) + '\n');
}
main().catch(error => { console.error(error); process.exitCode = 1; });
