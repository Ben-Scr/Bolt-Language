const test = require('node:test');
const assert = require('node:assert/strict');
const { editorPalette, scanUntil, rewindLexical, semanticViewport } = require('../src/editor-palette.cjs');
const { visibleColorRefresh } = require('../src/visible-color-refresh.cjs');
const theme = require('../themes/dark.json');

class Position {
    constructor(line, character) { Object.assign(this, { line, character }); }
}
class Range {
    constructor(start, end) { Object.assign(this, { start, end }); }
    isEqual(other) { return this.start.line === other.start.line && this.end.line === other.end.line &&
        this.start.character === other.start.character && this.end.character === other.end.character; }
}
const range = (l, a, b) => new Range(new Position(l, a), new Position(l, b));

test('active viewport requests coalesce edits and wait for canceled work to finish', async t => {
    t.mock.timers.enable({ apis: ['setTimeout'] });
    let clock = 0;
    t.mock.method(performance, 'now', () => clock);
    const doc = { languageId: 'bolt', version: 1 }, other = { ...doc };
    const editor = { document: doc, visibleRanges: [range(3, 0, 4), range(90, 0, 6)] };
    let edit, focus, config, strategy = 'palette', native = 0;
    const window = { activeTextEditor: editor, visibleTextEditors: [editor],
        onDidChangeActiveTextEditor(f) { focus = f; }, onDidChangeActiveColorTheme() {} };
    const workspace = { onDidChangeTextDocument(f) { edit = f; }, onDidChangeConfiguration(f) { config = f; } };
    class CancellationTokenSource {
        token = { isCancellationRequested: false };
        cancel() { this.token.isCancellationRequested = true; }
        dispose() {}
    }
    const calls = [];
    const provider = { full: {}, onDidChangeSemanticTokensEmitter: { fire() { native++; } },
        range: { provideDocumentRangeSemanticTokens(document, extent, token) {
            return new Promise((resolve, reject) => calls.push({ version: document.version, extent, token, resolve, reject }));
        } } };
    const refresh = visibleColorRefresh({ workspace, window, CancellationTokenSource }, [], () => provider, () => strategy);
    function type(document = doc) { document.version++; edit({ document, contentChanges: [{}] }); }
    function tick(ms) { clock += ms; t.mock.timers.tick(ms); }
    type(other);
    tick(32);
    type();
    tick(8);
    type();
    tick(31);
    assert.equal(calls.length, 0);
    tick(1);
    assert.equal(calls.length, 1);
    assert.equal(calls[0].version, doc.version);
    assert.equal(calls[0].extent, editor.visibleRanges[0]);
    type();
    assert.equal(calls[0].token.isCancellationRequested, true);
    tick(32);
    assert.equal(calls.length, 1);
    type();
    tick(32);
    calls[0].resolve();
    await Promise.resolve();
    assert.equal(calls.length, 2);
    assert.equal(calls[1].version, doc.version);
    calls[1].resolve();
    await Promise.resolve();
    assert.equal(calls[2].extent, editor.visibleRanges[1]);
    window.activeTextEditor = { document: other };
    focus();
    assert.equal(calls[2].token.isCancellationRequested, true);
    calls[2].reject(Error('server stopped'));
    await Promise.resolve();
    window.activeTextEditor = editor;
    strategy = 'native';
    type();
    config({ affectsConfiguration: () => true });
    tick(40);
    assert.equal(native, 0);
    window.visibleTextEditors = [editor, { document: other }];
    type();
    tick(32);
    assert.equal(native, 0);
    window.visibleTextEditors = [editor, { document: doc }];
    type();
    tick(32);
    assert.equal(native, 1);
    strategy = undefined;
    type();
    tick(32);
    assert.equal(native, 1);
    strategy = 'palette';
    type();
    refresh.cancel();
    tick(32);
    assert.equal(calls.length, 3);
});

test('isolated viewport edits start in one frame and rapid typing keeps the longer quiet period', t => {
    t.mock.timers.enable({ apis: ['setTimeout'] });
    let now = 0, change;
    t.mock.method(performance, 'now', () => now);
    const doc = { languageId: 'bolt', version: 1 }, editor = { document: doc };
    const versions = [], noop = () => {};
    const workspace = { onDidChangeTextDocument(fn) { change = fn; }, onDidChangeConfiguration: noop };
    const window = { activeTextEditor: editor, visibleTextEditors: [editor],
        onDidChangeActiveTextEditor: noop, onDidChangeActiveColorTheme: noop };
    class CancellationTokenSource { dispose() {} }
    const provider = { full: {}, onDidChangeSemanticTokensEmitter: { fire() { versions.push(doc.version); } } };
    visibleColorRefresh({ workspace, window, CancellationTokenSource }, [], () => provider, () => 'native');
    function edit() { ++doc.version; change({ document: doc, contentChanges: [{}] }); }
    function tick(ms) { now += ms; t.mock.timers.tick(ms); }
    edit();
    tick(15);
    assert.deepEqual(versions, []);
    tick(1);
    assert.deepEqual(versions, [2]);
    tick(19);
    edit(); // 35 ms since the preceding edit
    tick(31);
    assert.deepEqual(versions, [2]);
    tick(1);
    assert.deepEqual(versions, [2, 3]);
    tick(20);
    edit();
    tick(16);
    assert.deepEqual(versions, [2, 3, 4]);
});

test('active refresh respects semantic settings, native themes, and high contrast', t => {
    t.mock.timers.enable({ apis: ['setTimeout'] });
    let mode = 'configuredByTheme', themeName = 'Dark Modern', changed;
    const noop = () => {}, doc = { languageId: 'bolt', version: 1 };
    const window = { activeColorTheme: { kind: 2 }, visibleTextEditors: [], createTextEditorDecorationType: noop,
        onDidChangeVisibleTextEditors: noop, onDidChangeActiveColorTheme: noop, onDidChangeTextEditorVisibleRanges: noop };
    const workspace = { onDidChangeTextDocument: noop, onDidChangeConfiguration(f) { changed = f; },
        getConfiguration(section) { return { get: () => section === 'editor' ? mode : themeName }; } };
    const palette = editorPalette({ workspace, window, Range, Position, ColorThemeKind: { Light: 1, Dark: 2 } }, []);
    assert.equal(palette.refreshMode(doc), undefined);
    palette.setSemantic(doc, new Uint32Array(), []);
    assert.equal(palette.refreshMode(doc), 'palette');
    changed({ affectsConfiguration: () => true });
    assert.equal(palette.refreshMode(doc), undefined);
    mode = true;
    assert.equal(palette.refreshMode(doc), 'palette');
    themeName = theme.name;
    assert.equal(palette.refreshMode(doc), 'native');
    mode = false;
    assert.equal(palette.refreshMode(doc), undefined);
    mode = true;
    window.activeColorTheme.kind = 3;
    assert.equal(palette.refreshMode(doc), undefined);
});

test('partial semantic replies preserve offscreen tokens, replace gaps and rebase on edits', () => {
    const legend = ['field', 'method', 'class'];
    const semantic = semanticViewport(Uint32Array.of(
        0, 0, 2, 0, 0,
        2, 1, 8, 0, 0,  0, 11, 3, 0, 0,
        1, 2, 3, 0, 0,
        3, 0, 4, 0, 0), legend, new Set(legend), line => line * 20);
    const all = new Range(new Position(0, 0), new Position(8, 0));
    const spans = () => semantic(all).map(({ start, end, kind }) => [start, end, kind]);
    // The returned token crosses the start column. The response has no tokens
    // on line 3. Its exclusive end at column zero leaves the next row alone.
    semantic.replaceRange(new Range(new Position(2, 5), new Position(4, 0)),
        Uint32Array.of(2, 3, 4, 1, 0), legend);
    assert.deepEqual(spans(), [[0, 2, 'field'], [41, 43, 'field'], [43, 47, 'method'], [120, 124, 'field']]);
    semantic.replaceRange(range(2, 4, 6), new Uint32Array(), legend);
    assert.deepEqual(spans(), [[0, 2, 'field'], [41, 43, 'field'], [43, 44, 'method'], [46, 47, 'method'], [120, 124, 'field']]);
    semantic.replaceRange(range(1, 0, 10), Uint32Array.of(1, 2, 5, 2, 0), legend);
    semantic.applyChanges([{ range: range(0, 0, 0), text: '\r\n' }]);
    assert.deepEqual(spans(), [[20, 22, 'field'], [42, 47, 'class'], [61, 63, 'field'], [63, 64, 'method'],
        [66, 67, 'method'], [140, 144, 'field']]);
});

test('coalesced edits preserve the lexical prefix and extend a multiline token at EOF', () => {
    let text = 'int x;\r\n/* first\r\nsecond\r\n', lexical = [];
    const entry = { lexical, cursor: scanUntil(text, 0, text.length, lexical) };
    const prefix = lexical[0];
    rewindLexical(entry, text.length);
    text += 'last';
    rewindLexical(entry, text.lastIndexOf('\n') + 1);
    text += ' */ return';
    entry.cursor = scanUntil(text, entry.cursor, text.length, lexical);
    const fresh = [];
    scanUntil(text, 0, text.length, fresh);
    assert.equal(lexical[0], prefix);
    assert.deepEqual(lexical, fresh);
    assert.equal(text.slice(lexical.at(-2).start, lexical.at(-2).end), '/* first\r\nsecond\r\nlast */');
});

test('semantic viewport decodes skipped lines, UTF-16 deltas and overlapping scrolls', () => {
    const tokens = new Uint32Array([
        0, 2, 3, 1, 0,  0, 5, 2, 0, 0,
        3, 1, 2, 0, 0,  0, 3, 5, 0, 0,
        2, 4, 1, 0, 0,
    ]);
    const called = [];
    const visible = semanticViewport(tokens, ['method', 'ignored'], new Set(['method']), line => {
        called.push(line);
        return [0, 14, 15, 28, 40, 41][line];
    });
    const view = (a, b) => ({ start: { line: a }, end: { line: b } });
    const first = visible(view(2, 3));
    assert.deepEqual(called, [3]);
    assert.deepEqual(first, [{ start: 29, end: 31, kind: 'method' }, { start: 32, end: 37, kind: 'method' }]);
    const scrolled = visible(view(3, 5));
    assert.equal(scrolled[0], first[0]);
    assert.deepEqual(scrolled[2], { start: 45, end: 46, kind: 'method' });
    assert.deepEqual(visible(view(0, 1)), [{ start: 7, end: 9, kind: 'method' }]);
    assert.deepEqual(called, [3, 5, 0]);
});

test('semantic colors track mixed edits before the next response, including unvisited rows', () => {
    let lines = ['One Two', 'abc', 'Three Four', '', 'Five'];
    const data = Uint32Array.of(0,0,3,0,0, 0,4,3,1,0, 2,0,5,0,0, 0,6,4,1,0, 2,0,4,0,0);
    const viewport = semanticViewport(data, ['class', 'method'], new Set(['class', 'method']),
        line => lines.slice(0, line).reduce((n, text) => n + text.length + 2, 0));
    const painted = end => viewport(new Range(new Position(0, 0), new Position(end, lines[end].length)))
        .map(s => [lines.join('\r\n').slice(s.start, s.end), s.kind, s.start]);
    assert.equal(painted(0).length, 2);
    // Replace inside Two with the same number of UTF-16 units, and insert a
    // surrogate pair on a later row in the same multi-cursor event.
    lines[0] = 'One Txo';
    lines[2] = 'Three 😀Four';
    viewport.applyChanges([{ range: range(0, 5, 6), text: 'x' }, { range: range(2, 6, 6), text: '😀' }]);
    assert.deepEqual(painted(4), [['One','class',0], ['Three','class',14], ['Four','method',22], ['Five','class',30]]);
    // Join different lines and remove a complete token, with the old suffix still visible.
    lines.splice(0, 3, 'One Four');
    viewport.applyChanges([{ range: new Range(new Position(0, 4), new Position(2, 8)), text: '' }]);
    assert.deepEqual(painted(2), [['One','class',0], ['Four','method',4], ['Five','class',12]]);
    lines.splice(0, 1, 'One ', '', '  Four');
    viewport.applyChanges([{ range: range(0, 4, 4), text: '\r\n\r\n  ' }]);
    assert.deepEqual(painted(4), [['One','class',0], ['Four','method',10], ['Five','class',18]]);
});

test('semantic rows keep line/column ranges across offset shifts and invalidate them when their line moves', () => {
    let base = 10;
    const visible = semanticViewport(Uint32Array.of(2, 1, 3, 0, 0), ['class'], new Set(['class']), () => base);
    const view = new Range(new Position(0, 0), new Position(3, 3));
    const token = visible(view)[0];
    token.range = range(2, 1, 4);
    base += 2;
    visible.applyChanges([{ range: range(0, 0, 0), text: '😀' }]);
    assert.equal(visible(view)[0].start, 13);
    assert.equal(visible(view)[0].range, token.range);
    base++;
    visible.applyChanges([{ range: range(0, 0, 0), text: '\n' }]);
    assert.deepEqual(visible(view), [{ start: 14, end: 17, kind: 'class' }]);
});

test('split editors keep their clipped colors through unsaved edits, visibility and profile changes', t => {
    const literal = 'var s = $"😀 {Run()}";';
    const col = literal.indexOf('Run'), lines = ['/* 😀 */', literal, 'return s;', ''];
    const doc = {
        languageId: 'bolt', version: 1, getText: () => lines.join('\r\n'), lineAt: n => ({ text: lines[n] }),
        offsetAt: p => lines.slice(0, p.line).reduce((n, line) => n + line.length + 2, 0) + p.character,
        positionAt(n) {
            for (let i = 0; i < lines.length; i++) {
                if (n <= lines[i].length) return new Position(i, n);
                n -= lines[i].length + 2;
            }
            throw Error('Offset beyond fixture');
        },
    };
    const editor = r => ({
        document: doc, visibleRanges: [r], groups: new Map(),
        setDecorations(style, ranges) { this.groups.set(style, ranges); },
    });
    const full = editor(range(1, 0, literal.length)), clipped = editor(range(1, col + 1, col + 3));
    let render, onEdit, onVisibility, onTheme, onScroll;
    t.mock.method(global, 'setTimeout', callback => { render = callback; return 1; });
    const window = {
        visibleTextEditors: [clipped, full], activeColorTheme: { kind: 2 },
        createTextEditorDecorationType: options => options.dark.color,
        onDidChangeVisibleTextEditors(f) { onVisibility = f; },
        onDidChangeActiveColorTheme(f) { onTheme = f; },
        onDidChangeTextEditorVisibleRanges(f) { onScroll = f; },
    };
    const workspace = {
        getConfiguration: () => ({ get: () => undefined }),
        onDidChangeTextDocument(f) { onEdit = f; }, onDidChangeConfiguration() {},
    };
    const palette = editorPalette({ workspace, window, Range, Position, ColorThemeKind: { Light: 1, Dark: 2 } }, []);
    const method = theme.semanticTokenColors['method:bolt'];
    const type = theme.semanticTokenColors['class:bolt'];
    function semantic(line, kind) {
        palette.setSemantic(doc, Uint32Array.of(line, col, 3, 0, 0), [kind]);
        render();
    }
    palette.setSemantic(doc, Uint32Array.of(1, col, 3, 0, 0), ['method'], range(1, col + 1, col + 2));
    render();
    assert.deepEqual(full.groups.get(method), [range(1, col, col + 3)]);
    assert.deepEqual(clipped.groups.get(method), [range(1, col + 1, col + 3)]);
    semantic(1, 'class');
    assert.deepEqual(full.groups.get(method), []);
    assert.deepEqual(full.groups.get(type), [range(1, col, col + 3)]);
    palette.setSemantic(doc, Uint32Array.of(1, col, 3, 0, 0), ['method'], range(1, col, col + 3));
    render();
    assert.deepEqual(full.groups.get(method), [range(1, col, col + 3)]);
    assert.deepEqual(full.groups.get(type), []);
    const fullRanges = full.visibleRanges;
    Object.defineProperty(full, 'visibleRanges', { configurable: true, get() {
        assert.fail('scrolling a split must not revisit its stationary sibling');
    } });
    onScroll({ textEditor: clipped });
    render();
    Object.defineProperty(full, 'visibleRanges', { writable: true, value: fullRanges });
    // Two Enters before the compiler replies, including CRLF auto-indent.
    for (let i = 0; i < 2; i++) {
        const end = lines[i].length;
        lines.splice(i + 1, 0, '    ');
        doc.version++;
        const contentChanges = [{ range: range(i, end, end), text: '\r\n    ' }];
        if (i) {
            lines[i] = '';
            contentChanges.push({ range: range(i, 0, end), text: '' });
        }
        onEdit({ document: doc, contentChanges });
        full.visibleRanges = [range(i + 2, 0, literal.length)];
        render();
        assert.deepEqual(full.groups.get(method), [range(i + 2, col, col + 3)]);
    }
    window.visibleTextEditors = [full];
    onVisibility();
    lines.unshift('// inserted');
    doc.version++;
    onEdit({ document: doc, contentChanges: [{ range: range(0, 0, 0), rangeOffset: 0, text: '// inserted\r\n' }] });
    full.visibleRanges = [range(4, 0, literal.length)];
    render();
    assert.deepEqual(full.groups.get(method), [range(4, col, col + 3)]);

    semantic(4, 'class');
    window.visibleTextEditors = [full, clipped];
    clipped.visibleRanges = [range(4, col, col + 1)];
    onVisibility();
    render();
    assert.deepEqual(clipped.groups.get(method), []);
    assert.deepEqual(full.groups.get(type), [range(4, col, col + 3)]);
    assert.deepEqual(clipped.groups.get(type), [range(4, col, col + 1)]);
    palette.reset();
    render();
    assert.deepEqual(clipped.groups.get(type), []);
    assert.deepEqual(full.groups.get(type), []);
    window.activeColorTheme.kind = 3;
    onTheme();
    render();
    assert.ok([...full.groups.values(), ...clipped.groups.values()].every(rs => rs.length === 0));
});

test('ordinary completion edits yield painting time and newly colored words preempt that delay', t => {
    let line = '    ', onEdit, now = 0;
    t.mock.method(performance, 'now', () => now);
    t.mock.timers.enable({ apis: ['setTimeout'] });
    function tick(ms) { now += ms; t.mock.timers.tick(ms); }
    const doc = {
        languageId: 'bolt', version: 1, lineAt: () => ({ text: line }), getText: () => line,
        offsetAt: p => p.character, positionAt: n => new Position(0, n),
    };
    const painted = [];
    const editor = {
        document: doc, get visibleRanges() { return [range(0, 0, line.length)]; },
        setDecorations(style, ranges) { painted.push([style, ranges.map(r => [r.start.character, r.end.character])]); },
    };
    const noop = () => {};
    const window = {
        visibleTextEditors: [editor], activeColorTheme: { kind: 2 },
        createTextEditorDecorationType: opts => opts.dark.color,
        onDidChangeVisibleTextEditors: noop, onDidChangeActiveColorTheme: noop, onDidChangeTextEditorVisibleRanges: noop,
    };
    const workspace = {
        getConfiguration: () => ({ get: noop }),
        onDidChangeTextDocument(f) { onEdit = f; }, onDidChangeConfiguration: noop,
    };
    editorPalette({ workspace, window, Range, Position, ColorThemeKind: { Light: 1, Dark: 2 } }, []);
    function edit(start, end, text) {
        line = line.slice(0, start) + text + line.slice(end);
        doc.version++;
        onEdit({ document: doc, contentChanges: [{ range: range(0, start, end), rangeOffset: start, text }] });
    }
    tick(50);
    edit(4, 4, 'M');
    tick(39);
    assert.deepEqual(painted, []);
    tick(1);
    assert.deepEqual(painted.pop(), ['#D4D4D4', [[4, 5]]]);
    edit(5, 5, '.');
    tick(39);
    assert.deepEqual(painted, []);
    tick(1);
    assert.deepEqual(painted.pop(), ['#D4D4D4', [[4, 5], [5, 6]]]);

    edit(4, 6, 'in');
    tick(50);
    painted.length = 0;
    edit(6, 6, 't');
    tick(16);
    assert.deepEqual(painted.pop(), [theme.semanticTokenColors['boltPrimitive:bolt'], [[4, 7]]]);
    edit(7, 7, 'x'); // A formerly colored keyword becomes an ordinary identifier.
    tick(16);
    assert.deepEqual(painted.pop(), ['#D4D4D4', [[4, 8]]]);

    edit(4, 8, '');
    tick(50);
    painted.length = 0;
    edit(4, 4, 'i');
    tick(6);
    edit(5, 5, 'f'); // 'i' has not been painted yet.
    tick(10);
    assert.deepEqual(painted.pop(), [theme.semanticTokenColors['boltControlFlow:bolt'], [[4, 6]]]);

    edit(4, 6, '/* a */');
    tick(50);
    painted.length = 0;
    edit(8, 8, 'M');
    tick(16);
    assert.deepEqual(painted.pop(), [theme.semanticTokenColors['comment:bolt'], [[4, 12]]]);
});
