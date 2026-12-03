// Exercise the real viewport scheduler, document batching and semantic middleware
// with reproducible key intervals and an intentionally slow language server.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { mock } = require('node:test');
const { batchDocumentChanges } = require('../../editors/vscode/src/document-sync.cjs');
const { intellijColors } = require('../../editors/vscode/src/intellij-colors.cjs');

async function typing(refresh, interval, response, count = 20) {
    mock.timers.enable({ apis: ['setTimeout'] });
    let now = 0;
    mock.method(performance, 'now', () => now);
    async function advance(ms) {
        for (let i = 0; i < ms; ++i) {
            ++now;
            mock.timers.tick(1);
            // Drain middleware and request continuations at this clock time.
            await new Promise(resolve => setImmediate(resolve));
        }
    }
    try {
        const doc = { languageId: 'bolt', version: 1 }, uri = 'file:///Bench.bolt';
        const at = { line: 0, character: 0 }, range = { start: at, end: at };
        const editor = { document: doc, visibleRanges: [range] };
        const sync = batchDocumentChanges(() => true);
        const received = [], requested = [], applied = [];
        let inflight = 0, peak = 0, canceled = 0, edit;
        const { middleware, feature } = intellijColors((document, tokens) => {
            assert.equal(tokens[1], document.version, 'obsolete semantic result applied');
            applied.push(document.version);
        }, undefined, sync.pendingColorWrite);
        feature.preInitialize({ semanticTokensProvider: { range: true, legend: {
            tokenTypes: ['field'], tokenModifiers: ['boltInactive'] } } });
        const method = 'textDocument/semanticTokens/range';
        function write(type, params) {
            if (type === 'textDocument/didChange') {
                received.push(params.textDocument.version);
                return Promise.resolve();
            }
            assert.equal(type, method);
            const version = received.at(-1);
            assert.equal(version, doc.version, 'request preceded its document change');
            requested.push(version);
            peak = Math.max(peak, ++inflight);
            return new Promise(resolve => setTimeout(() => {
                --inflight;
                resolve({ data: Uint32Array.of(0, version, 1, 0, 0) });
            }, response));
        }
        class CancellationTokenSource {
            token = { isCancellationRequested: false };
            cancel() { this.token.isCancellationRequested = true; ++canceled; }
            dispose() {}
        }
        const provider = { range: { provideDocumentRangeSemanticTokens(document, extent, token) {
            return middleware.provideDocumentRangeSemanticTokens(document, extent, token, () =>
                sync.sendRequest(method, { textDocument: { uri } }, token, write));
        } } };
        const noop = () => {};
        refresh({ CancellationTokenSource, window: { activeTextEditor: editor, visibleTextEditors: [editor],
            onDidChangeActiveTextEditor: noop, onDidChangeActiveColorTheme: noop },
        workspace: { onDidChangeTextDocument(fn) { edit = fn; }, onDidChangeConfiguration: noop } },
        [], () => provider, () => 'palette');
        await sync.sendNotification('textDocument/didOpen', noop, { textDocument: { uri, version: 1 } });
        for (let i = 0; i < count; ++i) {
            const contentChanges = [{ range, text: 'x' }];
            ++doc.version;
            void sync.sendNotification('textDocument/didChange', write,
                { textDocument: { uri, version: doc.version }, contentChanges });
            edit({ document: doc, contentChanges });
            if (i + 1 < count) await advance(interval);
        }
        await advance(response * 2 + 100);
        assert.equal(peak, 1, 'overlapping requests reached the server');
        assert.equal(applied.at(-1), doc.version, 'last edit never painted');
        return { interval_ms: interval, response_ms: response, edits: count, document_writes: received,
            requested_versions: requested, painted_versions: applied, cancel_signals: canceled, max_inflight: peak };
    } finally {
        mock.timers.reset();
        mock.restoreAll();
    }
}

async function main() {
    const [control, candidate, output] = process.argv.slice(2);
    if (!output) throw Error('Usage: node visible-burst.cjs control.cjs candidate.cjs output.json');
    const arms = {};
    for (const [name, modulePath] of Object.entries({ control, candidate })) {
        const { visibleColorRefresh } = require(path.resolve(modulePath));
        arms[name] = [];
        for (const interval of [8, 24, 35, 40, 50, 100])
            arms[name].push(await typing(visibleColorRefresh, interval, 85));
    }
    fs.writeFileSync(output, JSON.stringify({ clock: 'simulated milliseconds', node: process.version,
        provider: 'active viewport with production document sync and semantic middleware', arms }, null, 2) + '\n');
}
main().catch(error => { console.error(error); process.exitCode = 1; });
