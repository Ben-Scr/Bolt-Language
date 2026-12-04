// Run against the adapter extracted from the VSIX or produced by the build.
const { test } = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs/promises');
const os = require('node:os');
const path = require('node:path');
const { spawn, execFileSync } = require('node:child_process');
const { pathToFileURL, fileURLToPath } = require('node:url');
const { createMessageConnection, StreamMessageReader, StreamMessageWriter } = require('../vscode/node_modules/vscode-jsonrpc/node');
const format = require('../vscode/src/editing.cjs').format;
const bolt = path.resolve(process.env.BOLT_COMPILER || path.join(__dirname, '../../bin/bolt.exe'));
const adapter = process.env.BOLT_VS_ADAPTER || path.join(__dirname, 'obj/adapter/adapter.cjs');
const node = process.env.BOLT_VS_NODE || process.execPath;

async function session(t, compiler, root) {
    const child = spawn(node, [adapter, 'lsp'], { windowsHide: true, stdio: ['pipe','pipe','inherit'],
        env: { ...process.env, BOLT_VS_OPTIONS: JSON.stringify({ compilerPath: compiler }) } });
    const rpc = createMessageConnection(new StreamMessageReader(child.stdout), new StreamMessageWriter(child.stdin));
    t.after(() => { rpc.dispose(); child.kill(); });
    rpc.listen();
    const result = await rpc.sendRequest('initialize', { processId: process.pid, rootUri: pathToFileURL(root).href,
        capabilities: { workspace: { workspaceEdit: { documentChanges: true } } } });
    await rpc.sendNotification('initialized', {});
    return { rpc, capabilities: result.capabilities };
}
async function open(rpc, uri, text) {
    await rpc.sendNotification('textDocument/didOpen', { textDocument: { uri, languageId: 'bolt', text, version: 1 } });
}
function editorEvent(rpc) {
    return new Promise(resolve => {
        const subscription = rpc.onNotification('bolt/editor', value => { subscription.dispose(); resolve(value); });
    });
}
function colorRuns(data, text) {
    assert.equal(data.hash, require('node:crypto').createHash('sha256').update(text, 'utf16le').digest('base64'));
    assert.equal(data.runs.length % 3, 0);
    let end = 0;
    const runs = [];
    for (let i = 0; i < data.runs.length; i += 3) {
        const [gap, length, index] = data.runs.slice(i, i + 3);
        assert.ok(gap >= 0 && length > 0 && end + gap + length <= text.length);
        const colors = data.palette[index];
        assert.equal(colors.length, 2);
        for (const color of colors) assert.match(color, /^#[0-9a-f]{6}$/i);
        runs.push({ word: text.slice(end + gap, end + gap + length), colors });
        end += gap + length;
    }
    return runs;
}
test('packaged editor with the real Bolt SDK', { timeout: 30000 }, async t => {
    const root = await fs.mkdtemp(path.join(os.tmpdir(), 'Bolt VS ü '));
    t.after(() => fs.rm(root, { recursive: true, force: true }));
    const project = path.join(root, 'Sample');
    execFileSync(bolt, ['init', project]);
    const file = path.join(project, 'src/Main.bolt'), uri = pathToFileURL(file).href;
    const text = 'import Console\nstatic class Program {\npublic: void Test(System.Diagnostics.Stopwatch* timer) {}\n int Main() {\n int value = 7;\n Console.WriteLine(value);\n return 0;\n }\n}\n' +
        'class Writer { public: void Send(System.IO.Pipe pipe) { pipe.WriteText("test"); } }\n';
    await fs.writeFile(file, text);
    const { rpc, capabilities } = await session(t, bolt, project);
    assert.ok(capabilities.definitionProvider);
    const event = editorEvent(rpc);
    await open(rpc, uri, text);
    const td = { textDocument: { uri } };
    const call = (method, params = {}) => rpc.sendRequest('textDocument/' + method, { ...td, ...params });
    const data = await event;
    const importList = await call('completion', { position: { line: 0, character: 7 } });
    const imports = new Map((importList.items || importList).map(item => [item.label, item]));
    for (const name of ['File', 'FileStream']) {
        const item = imports.get(name);
        assert.equal(item.kind, 7);
        assert.equal(item.detail, 'class System.IO.' + name);
        assert.equal(item.textEdit.newText, name);
    }
    for (const name of ['Ecs', 'System.IO']) assert.equal(imports.get(name).kind, 9);
    const runs = colorRuns(data, text);
    assert.ok(runs.some(r => r.word === 'Main')); assert.ok(data.folds.length > 0); assert.ok(data.entries.length);
    assert.equal((await call('formatting'))[0].newText, format(text));
    assert.ok((await call('foldingRange')).length);
    const pos = { position: { line: 5, character: 20 } };
    const variable = await rpc.sendRequest('bolt/methodHover', { ...td, ...pos });
    const primitive = { ...td, position: { line: 4, character: 2 } };
    const typeCard = await rpc.sendRequest('bolt/methodHover', primitive);
    assert.equal(typeCard.pages[0].kind, 'struct');
    assert.equal(typeCard.pages[0].runs.map(r => r.text).join(''), 'struct System.Int32');
    assert.equal(typeCard.pages[0].layout, '4 bytes');
    assert.equal(await call('hover', primitive), null, 'the native type card replaces the fenced code block');
    assert.equal(variable.pages[0].kind, 'variable');
    assert.equal(variable.pages[0].layout, '4 bytes');
    assert.equal(variable.pages[0].runs.map(r => r.text).join(''), 'int value');
    assert.ok((await call('definition', pos)).some(d => d.uri.toLowerCase() === uri.toLowerCase()));
    assert.ok((await call('references', { ...pos, context: { includeDeclaration: true } })).length >= 2);
    assert.ok(await call('rename', { ...pos, newName: 'amount' }));
    const method = { ...td, position: { line: 5, character: 11 } };
    const hover = await rpc.sendRequest('bolt/methodHover', method);
    assert.ok(hover.pages.length >= 2);
    const hoverSignatures = hover.pages.map(page => page.runs.map(run => run.text).join(''));
    assert.equal(new Set(hoverSignatures).size, hoverSignatures.length);
    assert.match(hoverSignatures[hover.active], /void System\.Console\.WriteLine\(.+\);/);
    const methodName = hover.pages[hover.active].runs.find(run => run.text === 'WriteLine');
    assert.ok(methodName.dark && methodName.light && methodName.dark !== methodName.light);
    assert.equal(await call('hover', method), null, 'only native Quick Info renders the method');
    const stdlib = await call('definition', { position: { line: 5, character: 11 } });
    const cached = fileURLToPath(stdlib[0].uri);
    assert.match(await fs.readFile(cached, 'utf8'), /WriteLine/);
    const completions = await call('completion', { position: { line: 4, character: 1 } });
    assert.ok(!(completions.items || completions).some(i => i.label.startsWith('@')));
    const qualified = await rpc.sendRequest('bolt/methodHover', { ...td, position: { line: 2, character: 14 } });
    const signatureRuns = qualified.pages[qualified.active].runs;
    for (const word of ['System', 'Diagnostics']) {
        const run = signatureRuns.find(r => r.text === word);
        assert.equal(run.dark, '#DCDCDC');
        assert.equal(run.light, '#000000');
    }
    assert.equal(signatureRuns.find(r => r.text === 'Stopwatch').dark, '#4EC9B0');
    const pipe = await rpc.sendRequest('bolt/methodHover', { ...td, position: {
        line: 9, character: text.split('\n')[9].indexOf('WriteText') } });
    const pipeRuns = pipe.pages[pipe.active].runs;
    assert.equal(pipeRuns.map(r => r.text).join(''), 'void System.IO.Pipe.WriteText(string text);');
    for (const [word, color] of Object.entries({void:'#569CD6', System:'#DCDCDC', IO:'#DCDCDC',
        Pipe:'#4EC9B0', WriteText:'#DCDCAA', string:'#569CD6', text:'#9CDCFE'}))
        assert.equal(pipeRuns.find(r => r.text === word).dark, color);
    assert.ok((completions.items || completions).some(i => i.kind === 15 && i.label === 'main'));
    const signatures = await call('signatureHelp', { position: { line: 5, character: 19 } });
    assert.ok(signatures.signatures.length);
    const afterDot = { line: 5, character: 9 }, afterW = { line: 5, character: 10 };
    await rpc.sendNotification('textDocument/didChange', { textDocument: { uri, version: 2 }, contentChanges: [{
        range: { start: afterDot, end: afterDot }, text: 'W' }] });
    const members = await call('completion', { position: afterW });
    assert.ok((members.items || members).some(i => i.label === 'WriteLine'));
    await rpc.sendNotification('textDocument/didChange', { textDocument: { uri, version: 3 }, contentChanges: [{
        range: { start: afterDot, end: afterW }, text: '' }] });
    const findImport = new Promise(resolve => {
        const sub = rpc.onNotification('textDocument/publishDiagnostics', p => {
            if (p.uri.toLowerCase() === uri.toLowerCase() && p.diagnostics.length) { sub.dispose(); resolve(p.diagnostics); }
        });
    });
    const edit = 'Print(Random.Next<int>(0, 5));';
    await rpc.sendNotification('textDocument/didChange', { textDocument: { uri, version: 4 }, contentChanges: [{
        range: { start: { line: 5, character: 1 }, end: { line: 5, character: 26 } }, text: edit }] });
    const diagnostics = await findImport;
    const fixes = await call('codeAction', { range: diagnostics[0].range, context: { diagnostics, only: ['quickfix'] } });
    assert.ok(fixes.some(f => f.title.includes('import Random')));
    const environment = { ...process.env, BOLT_VS_OPTIONS: JSON.stringify({ compilerPath: bolt, profile: 'Release',
        args: ['one two', ''], cwd: 'work dir' }) };
    const plan = op => JSON.parse(execFileSync(node, [adapter, op, file], { env: environment, encoding: 'utf8' }));
    assert.deepEqual(plan('run').args, ['compile', project, '--diagnostics', 'msbuild', '--profile', 'Release']);
    const launch = plan('launch');
    assert.deepEqual(launch.programArgs, ['one two', '']);
    assert.equal(launch.cwd, path.join(project, 'work dir'));
    execFileSync(bolt, plan('run').args);
    assert.equal(execFileSync(launch.artifact, launch.programArgs, { encoding: 'utf8' }).trim(), '7');
    assert.ok(plan('build').args.includes('Release'));
    assert.ok(plan('debug').args.includes('--debug-info'));
    environment.BOLT_VS_OPTIONS = JSON.stringify({ compilerPath: bolt, taskTarget: 'Sample', profile: 'Debug' });
    const task = JSON.parse(execFileSync(node, [adapter, 'check', file, root], { env: environment, encoding: 'utf8' }));
    assert.deepEqual(task.args, ['check', project, '--diagnostics', 'msbuild', '--profile', 'Debug']);
    const taskLaunch = JSON.parse(execFileSync(node, [adapter, 'launch', file, root], { env: environment, encoding: 'utf8' }));
    assert.equal(path.basename(taskLaunch.artifact), 'Sample.exe');
    assert.equal(path.resolve(taskLaunch.cwd), project);
    await rpc.sendRequest('shutdown');
    await rpc.sendNotification('exit');
});
test('offline editing shares the formatter and snippets', { timeout: 10000 }, async t => {
    const { rpc, capabilities } = await session(t, path.join(os.tmpdir(), 'missing-bolt-test.exe'), os.tmpdir());
    assert.ok(capabilities.documentFormattingProvider);
    const text = 'class C { public: int X; }\n';
    const td = { textDocument: { uri: 'untitled:Script1.bolt' } };
    const initial = editorEvent(rpc);
    await open(rpc, td.textDocument.uri, text);
    const initialRuns = colorRuns(await initial, text);
    assert.ok(initialRuns.some(r => r.word === 'class'));
    const edited = editorEvent(rpc);
    for (const [version, suffix] of [[2, '// one'], [3, '// two']]) {
        await rpc.sendNotification('textDocument/didChange', { textDocument: { ...td.textDocument, version },
            contentChanges: [{ text: text + suffix }] });
    }
    assert.ok(colorRuns(await edited, text + '// two').some(r => r.word === '// two'));
    const block = editorEvent(rpc);
    const replace = (line, start, end, value) => ({ range: { start: { line, character: start }, end: { line, character: end } }, text: value });
    await rpc.sendNotification('textDocument/didChange', { textDocument: { ...td.textDocument, version: 4 },
        contentChanges: [replace(1, 0, 6, '/* start\nfinish'), replace(2, 6, 6, ' */ int number;')] });
    const rebuilt = colorRuns(await block, text + '/* start\nfinish */ int number;');
    assert.ok(rebuilt.some(r => r.word === '/* start\nfinish */'));
    assert.ok(rebuilt.some(r => r.word === 'number'));
    const restore = editorEvent(rpc);
    await rpc.sendNotification('textDocument/didChange', { textDocument: { ...td.textDocument, version: 5 },
        contentChanges: [{ text }] });
    await restore;
    assert.equal((await rpc.sendRequest('textDocument/formatting', td))[0].newText, format(text));
    const contexts = ['Type.', 'value->Member42', 'return ordinary', '😀.name', 'ordinary'];
    await rpc.sendNotification('textDocument/didChange', { textDocument: { ...td.textDocument, version: 6 },
        contentChanges: [{ text: contexts.join('\r\n') }] });
    for (const [line, value] of contexts.entries()) {
        const reply = await rpc.sendRequest('textDocument/completion', { ...td, position: { line, character: value.length } });
        assert.equal(reply.items.some(item => item.kind === 15), [2, 4].includes(line), value);
    }
    await rpc.sendRequest('shutdown');
    await rpc.sendNotification('exit');
});
