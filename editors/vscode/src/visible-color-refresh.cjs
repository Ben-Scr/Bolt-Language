// VS Code can wait several hundred milliseconds before polling semantic tokens
// after an edit. Refresh the active editor after typing pauses.
function visibleColorRefresh(vscode, owned, getProvider, mode) {
    const { workspace, window } = vscode;
    let timer, pending, running, epoch = 0, lastEdit = -Infinity;
    function cancel() {
        ++epoch;
        lastEdit = -Infinity;
        clearTimeout(timer);
        timer = undefined;
        pending = undefined;
        running?.cancel();
    }
    async function run() {
        if (running || !pending) return;
        const job = pending;
        pending = undefined;
        const { editor, version } = job, doc = editor.document;
        const current = () => job.epoch === epoch && window.activeTextEditor === editor && doc.version === version;
        if (!current()) return;
        const source = new vscode.CancellationTokenSource();
        running = source;
        try {
            const provider = getProvider(doc), strategy = mode(doc);
            if (strategy === 'palette' && provider?.range) {
                for (const range of editor.visibleRanges) {
                    if (!current()) break;
                    // This is the registered provider, including document sync,
                    // source-aware classification and the palette middleware.
                    await provider.range.provideDocumentRangeSemanticTokens(doc, range, source.token);
                }
            } else if (strategy === 'native' && provider?.full &&
                window.visibleTextEditors.every(view => view.document.languageId !== 'bolt' || view.document === doc)) {
                // This notification is provider-wide. Keep the editor's normal
                // scheduling when another Bolt document is also displayed.
                provider.onDidChangeSemanticTokensEmitter.fire();
            }
        } catch {
            // The language client may stop while an editor or workspace closes.
            // The next native semantic refresh still runs.
        } finally {
            source.dispose();
            running = undefined;
            // The server can finish a canceled request. Wait for its response
            // before starting work for the newest version.
            if (pending) void run();
        }
    }
    owned.push(workspace.onDidChangeTextDocument(({ document, contentChanges }) => {
        const editor = window.activeTextEditor;
        if (editor?.document !== document || document.languageId !== 'bolt' || !contentChanges.length) return;
        // Start after one frame for an isolated edit. Keep the two-frame quiet
        // period while edits arrive within three frames, including the write wait.
        const now = performance.now();
        const delay = now - lastEdit < 48 ? 32 : 16;
        cancel();
        lastEdit = now;
        const job = { editor, version: document.version, epoch };
        timer = setTimeout(() => {
            timer = undefined;
            pending = job;
            void run();
        }, delay);
    }), window.onDidChangeActiveTextEditor(cancel), window.onDidChangeActiveColorTheme(cancel),
    workspace.onDidChangeConfiguration(event => {
        if (event.affectsConfiguration('editor.semanticHighlighting.enabled') ||
            event.affectsConfiguration('editor.semanticTokenColorCustomizations') ||
            event.affectsConfiguration('workbench.colorTheme')) cancel();
    }), { dispose: cancel });
    return { cancel };
}
module.exports = { visibleColorRefresh };
