// Minimal, identical VS Code stdio language client for the two renderer tests.
const vscode = require('vscode');
const fs = require('node:fs');
const path = require('node:path');
let client;

async function sharedClient(config, language) {
    const { LanguageClient } = require(process.env.BOLT_BENCH_LANGUAGE_CLIENT);
    const requests = [];
    client = new LanguageClient('renderer-benchmark', 'Benchmark ' + language, {
        command: config.server, args: config.args, options: { cwd: path.dirname(config.file) },
    }, { documentSelector: [{ language, scheme: 'file' }], middleware: {
        provideDocumentSemanticTokens(doc, token, next) {
            requests.push({ extent: 'full', version: doc.version }); return next(doc, token);
        },
        async provideDocumentRangeSemanticTokens(doc, range, token, next) {
            const request = { extent: 'range', version: doc.version, start: range.start.line, end: range.end.line };
            requests.push(request);
            const result = await next(doc, range, token);
            request.data = result?.data;
            return result;
        },
        provideDocumentSemanticTokensEdits(doc, id, token, next) {
            requests.push({ extent: 'delta', version: doc.version }); return next(doc, id, token);
        },
    } });
    let nativeExtent;
    client.registerFeature({
        fillClientCapabilities(capabilities) {
            capabilities.textDocument.semanticTokens.tokenTypes.push('field', 'identifier');
        },
        preInitialize(capabilities) {
            const provider = capabilities.semanticTokensProvider;
            nativeExtent = { range: provider?.range, full: provider?.full };
            if (!provider?.range) throw Error('The benchmark requires semanticTokens/range');
            provider.full = false;
        },
        initialize() {}, clear() {}, getState() { return { kind: 'static' }; },
    });
    let projectLoaded;
    const loaded = new Promise(resolve => { projectLoaded = resolve; });
    client.onNotification('workspace/projectInitializationComplete', projectLoaded);
    await client.start();
    if (language === 'csharp') await loaded;
    const provider = client.initializeResult.capabilities.semanticTokensProvider;
    return { options: { language, vscode: vscode.version, server: client.initializeResult.serverInfo, nativeExtent,
        full: provider.full, range: provider.range }, provider, requests };
}

function memberKind(data, types, target) {
    let line = 0, column = 0;
    for (let i = 0; data && i < data.length; i += 5) {
        line += data[i];
        column = data[i] ? data[i + 1] : column + data[i + 1];
        if (line === target.line && column === target.character) return types[data[i + 3]];
    }
}

async function activate(context) {
    const config = JSON.parse(fs.readFileSync(process.env.BOLT_BENCH_RENDERER_CONFIG, 'utf8'));
    const status = (value) => fs.writeFileSync(config.status, JSON.stringify(value));
    try {
        const editor = await vscode.window.showTextDocument(await vscode.workspace.openTextDocument(config.file));
        const start = new vscode.Position(config.line, config.column);
        editor.selection = new vscode.Selection(start, start);
        editor.revealRange(new vscode.Range(start, start), vscode.TextEditorRevealType.InCenter);
        const language = editor.document.languageId;
        if (language !== config.language) throw Error('Unexpected language ' + language);
        let provider, requests, common, declarations;
        if (config.vsix) {
            const installed = vscode.extensions.getExtension('ben-schneider.bolt-language');
            if (!installed) throw Error('Packaged Bolt extension missing from isolated profile');
            await (await installed.activate()).ready();
            declarations = await vscode.commands.executeCommand('vscode.executeDefinitionProvider', editor.document.uri, start);
            declarations = declarations.map(hit => ({ uri: (hit.targetUri ?? hit.uri).toString() }));
            if (vscode.workspace.getConfiguration('bolt').get('compilerPath') !== config.server)
                throw Error('Packaged extension has a different compiler configured');
            common = { language, vscode: vscode.version, extension: installed.id, extensionVersion: installed.packageJSON.version,
                compiler: path.basename(config.server),
                theme: vscode.workspace.getConfiguration('workbench').get('colorTheme') };
        } else {
            const adapter = await sharedClient(config, language);
            ({ provider, requests } = adapter);
            common = adapter.options;
            declarations = await client.sendRequest('textDocument/definition', {
                textDocument: { uri: editor.document.uri.toString() }, position: { line: start.line, character: start.character + 1 },
            });
        }
        const locations = Array.isArray(declarations) ? declarations : [declarations];
        if (!locations.some(hit => (hit?.targetUri ?? hit?.uri ?? '').toLowerCase().endsWith(config.helper.toLowerCase())))
            throw Error('Cross-file method definition unavailable: ' + JSON.stringify(declarations));
        // A post-initialization edit makes both language clients request the
        // loaded project's classifications before the initial color check.
        const literal = new vscode.Position(start.line, editor.document.lineAt(start.line).text.lastIndexOf(' + ') + 3);
        const changed = await editor.edit(builder => {
            if (config.state === 'unfinished') builder.insert(literal, '(');
            else builder.delete(new vscode.Range(literal, literal.translate(0, 1)));
        });
        if (!changed) throw Error('Could not prepare the edited statement');
        context.subscriptions.push(vscode.commands.registerCommand('surfaceBench.lexical', async () => {
            try {
                const config = vscode.workspace.getConfiguration('editor', editor.document);
                await config.update('semanticHighlighting.enabled', false, vscode.ConfigurationTarget.Global, true);
                status({ ...common, lexical: vscode.workspace.getConfiguration('editor', editor.document)
                    .get('semanticHighlighting.enabled') === false });
            } catch (error) { status({ error: String(error.stack ?? error) }); }
        }));
        context.subscriptions.push(vscode.commands.registerCommand('surfaceBench.finish', async () => {
            if (config.vsix) {
                try {
                    const uri = editor.document.uri;
                    const legend = await vscode.commands.executeCommand('vscode.provideDocumentSemanticTokensLegend', uri);
                    const tokens = await vscode.commands.executeCommand('vscode.provideDocumentSemanticTokens', uri);
                    status({ ...common, finished: true, checkedVersion: editor.document.version,
                        finalKind: memberKind(tokens?.data, legend.tokenTypes, start) });
                } catch (error) { status({ error: String(error.stack ?? error) }); }
                return;
            }
            const log = requests.map(({ data, ...request }) => {
                const kind = memberKind(data, provider.legend.tokenTypes, start);
                return kind ? { ...request, memberKind: kind } : request;
            });
            status({ ...common, finished: true, requests: log });
        }));
        context.subscriptions.push(vscode.commands.registerCommand('surfaceBench.flip', async () => {
            try {
                const current = editor.document.lineAt(start.line).text.slice(start.character);
                const from = current.startsWith('Add(input)') ? 'Add(input)' : 'Value';
                const to = from === 'Value' ? 'Add(input)' : 'Value';
                if (!current.startsWith(from)) throw Error('Unexpected member ' + current);
                if (!await editor.edit(builder => builder.replace(new vscode.Range(start, start.translate(0, from.length)), to)))
                    throw Error('Edit was rejected');
                status({ ...common, version: editor.document.version, member: to });
            } catch (error) { status({ error: String(error.stack ?? error) }); }
        }));
        status({ ...common, version: editor.document.version, member: 'Add(input)' });
    } catch (error) { status({ error: String(error.stack ?? error) }); }
}
module.exports = { activate, deactivate: () => client?.stop() };
