const grammar = require('../syntaxes/bolt.tmLanguage.json');
const dark = require('../themes/dark.json');
const light = require('../themes/light.json');
const { quotedEnd, interpolationEnd } = require('./editing.cjs');

// Use the TextMate rules for single tokens and the editor's Bolt scanner for
// strings and block comments, which can extend across visible lines.
const quote = 'string.quoted.double.bolt', character = 'string.quoted.single.bolt';
const interpolated = 'string.quoted.double.interpolated.bolt', block = 'comment.block.bolt';
const rules = grammar.patterns.flatMap(rule => rule.include === '#strings' ? grammar.repository.strings.patterns : [rule]);
const lexer = new RegExp(rules.map(rule => '(' + (rule.match ?? rule.begin) + ')').join('|'), 'gmu');
const wordColors = ['keyword.control.bolt', 'keyword.other.bolt', 'keyword.other.primitive.bolt'];
const coloredWord = new RegExp('^(?:' + rules.filter(rule => wordColors.includes(rule.name)).map(rule => rule.match).join('|') + ')$', 'u');

function scanUntil(text, cursor, limit, spans) {
    lexer.lastIndex = cursor;
    for (let match; (match = lexer.exec(text));) {
        const start = match.index;
        if (start >= limit) return limit;
        const kind = rules[match.findIndex((s, i) => i > 0 && s !== undefined) - 1].name;
        let end = lexer.lastIndex;
        if (kind === block) {
            const close = text.indexOf('*/', end);
            end = close < 0 ? text.length : close + 2;
        } else if (kind === interpolated) end = interpolationEnd(text, end);
        else if (kind === quote || kind === character) end = quotedEnd(text, end, text[start]);
        spans.push({ start, end, kind });
        if (end >= limit) return end;
        lexer.lastIndex = end;
    }
    return text.length;
}

function colors(theme) {
    const byKind = new Map(Object.entries(theme.semanticTokenColors).map(([key, value]) => [key.split(':')[0], value]));
    for (const { scope, settings } of theme.tokenColors) {
        for (const name of scope) byKind.set(name, settings.foreground);
    }
    return byKind;
}

function firstAfter(spans, offset) {
    let lo = 0, hi = spans.length;
    while (lo < hi) {
        const mid = Math.floor((lo + hi) / 2);
        if (spans[mid].end <= offset) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

// Semantic spans override only their actual characters, including identifiers
// within strings and inactive regions that span several lexical tokens.
function paintRange(lexical, semantic, start, end, paint) {
    let li = firstAfter(lexical, start), si = firstAfter(semantic, start);
    while (start < end) {
        while (li < lexical.length && lexical[li].end <= start) li++;
        while (si < semantic.length && semantic[si].end <= start) si++;
        const l = lexical[li], s = semantic[si];
        if (s && s.start <= start) {
            const stop = Math.min(s.end, end);
            paint(start, stop, s.kind, s);
            start = stop;
        } else if (l && l.start <= start) {
            const stop = Math.min(l.end, s?.start ?? end, end);
            paint(start, stop, l.kind, l);
            start = stop;
        } else start = Math.min(l?.start ?? end, s?.start ?? end, end);
    }
}

// VS Code rebases existing decorations on edits. Equal coordinates are enough
// to skip a write only for ranges that the edit could not have moved.
function unchangedRanges(previous, ranges, changed) {
    return previous?.length === ranges.length && ranges.every((range, i) =>
        range.isEqual(previous[i]) && (!changed ||
            range.end.line < changed.first || range.start.line > changed.last));
}

function rewindLexical(entry, lineStart) {
    if (lineStart > entry.cursor) return;
    // An unfinished block comment may end exactly at EOF after a newline.
    // Typing on the empty last line extends that token.
    const index = firstAfter(entry.lexical, lineStart - 1);
    entry.cursor = Math.min(lineStart, entry.lexical[index]?.start ?? lineStart);
    entry.lexical.length = index;
}

// Typing an ordinary name or its trailing dot can open the suggestion widget.
// Let it render first when the edit only adds the palette's plain text color.
function plainCompletionEdit(doc, changes, entry) {
    if (changes.length !== 1 || !entry) return false;
    const { range, rangeOffset, text } = changes[0];
    if (!/^[A-Za-z_.]$/.test(text) || range.start.line !== range.end.line ||
        range.start.character !== range.end.character || !Number.isInteger(rangeOffset) || rangeOffset > entry.cursor) return false;
    const column = range.start.character;
    const line = doc.lineAt(range.start.line).text;
    if (line[column + 1] && !/[\s;,)}\]]/.test(line[column + 1])) return false;
    const prior = entry.lexical[firstAfter(entry.lexical, rangeOffset - 1)];
    if (prior && prior.start < rangeOffset && rangeOffset <= prior.end) {
        if (prior.end !== rangeOffset || prior.kind !== 'variable.other.bolt') return false;
        return text === '.' || !coloredWord.test(line.slice(column - (prior.end - prior.start), column + 1));
    }
    return column === 0 || /\s/.test(line[column - 1]);
}

function semanticViewport(data, legend, byKind, lineOffset) {
    let lines = [], revision = 0;
    let next = 0, nextLine = data[0];
    function indexThrough(line) {
        while (next < data.length && nextLine <= line) {
            lines[nextLine] = next;
            do { next += 5; } while (next < data.length && !data[next]);
            if (next < data.length) nextLine += data[next];
        }
    }
    function rowAt(line) {
        const first = lines[line];
        if (typeof first !== 'number') return first;
        const columns = [];
        let start = 0;
        for (let i = first; i < data.length && (i === first || !data[i]); i += 5) {
            start += data[i + 1];
            const kind = legend[data[i + 3]];
            if (byKind.has(kind)) columns.push({ start, end: start + data[i + 2], kind });
        }
        return lines[line] = { columns };
    }
    function visible(view) {
        indexThrough(view.end.line);
        const spans = [];
        for (let line = view.start.line; line <= view.end.line && line < lines.length; line++) {
            const row = rowAt(line);
            if (!row) continue;
            if (row.revision !== revision) {
                const base = lineOffset(line);
                // An edit on another row may shift its offsets while leaving
                // every VS Code line/column range on this row unchanged.
                if (row.line !== line) {
                    row.spans = row.columns.map(({ start, end, kind }) => ({ start: base + start, end: base + end, kind }));
                    row.line = line;
                } else if (row.base !== base) {
                    const delta = base - row.base;
                    for (const span of row.spans) {
                        span.start += delta;
                        span.end += delta;
                    }
                }
                row.base = base;
                row.revision = revision;
            }
            for (const span of row.spans) spans.push(span);
        }
        return spans;
    }
    // Both full and range token streams start at document (0, 0). Replace the
    // requested characters; an intersecting token can include its full extent.
    // Keep unreported characters on the two boundary rows and all other rows.
    visible.replaceRange = ({ start, end }, update, updateLegend) => {
        const last = end.line - (end.character === 0 ? 1 : 0);
        if (last < start.line || (start.line === end.line && start.character >= end.character)) return;
        indexThrough(last);
        let index = 0, tokenLine = update[0];
        for (let line = start.line; line <= last; line++) {
            let left = line === start.line ? start.character : 0;
            let right = line === end.line ? end.character : Infinity;
            const columns = [];
            while (index < update.length && tokenLine <= line) {
                let column = 0;
                do {
                    column += update[index + 1];
                    const stop = column + update[index + 2], kind = updateLegend[update[index + 3]];
                    if (tokenLine === line && stop > left && column < right) {
                        left = Math.min(left, column);
                        right = Math.max(right, stop);
                        if (byKind.has(kind)) columns.push({ start: column, end: stop, kind });
                    }
                    index += 5;
                } while (index < update.length && update[index] === 0);
                if (index < update.length) tokenLine += update[index];
            }
            let replacement = columns;
            if (left > 0 || right < Infinity) {
                const old = rowAt(line)?.columns ?? [];
                const prefix = [], suffix = [];
                for (const token of old) {
                    if (token.start < left) prefix.push({ ...token, end: Math.min(token.end, left) });
                    if (token.end > right) suffix.push({ ...token, start: Math.max(token.start, right) });
                }
                replacement = prefix.concat(columns, suffix);
            }
            if (replacement.length || line < lines.length) lines[line] = replacement.length ? { columns: replacement } : undefined;
        }
    };
    // Changes use the old document's coordinates. Work backwards so lower edits
    // still refer to the correct rows. Only the two boundary rows need decoding.
    visible.applyChanges = changes => {
        revision++;
        const ordered = [...changes].sort((a, b) => b.range.start.line - a.range.start.line ||
            b.range.start.character - a.range.start.character);
        for (const { range: { start, end }, text } of ordered) {
            indexThrough(end.line);
            const inserted = text.split(/\r\n|[\r\n]/);
            const last = start.line + inserted.length - 1;
            const delta = last - end.line;
            const columnDelta = (inserted.length === 1 ? start.character : 0) + inserted.at(-1).length - end.character;
            const prefix = rowAt(start.line)?.columns.filter(token => token.end <= start.character) ?? [];
            const suffix = rowAt(end.line)?.columns.filter(token => token.start >= end.character)
                .map(token => ({ start: token.start + columnDelta, end: token.end + columnDelta, kind: token.kind })) ?? [];
            if (end.line !== start.line || delta) {
                if (end.line + 1 < lines.length) {
                    const tail = lines.slice(end.line + 1);
                    lines.length = last + 1;
                    // Clear any rows within the replacement, including newly inserted blank lines.
                    lines.fill(undefined, start.line, last + 1);
                    lines = lines.concat(tail);
                } else if (start.line < lines.length) lines.length = start.line;
                if (next < data.length) nextLine += delta;
            }
            if (start.line === last) {
                const columns = prefix.concat(suffix);
                if (columns.length || start.line < lines.length) lines[start.line] = columns.length ? { columns } : undefined;
            } else {
                if (prefix.length) lines[start.line] = { columns: prefix };
                if (suffix.length) lines[last] = { columns: suffix };
            }
        }
    };
    return visible;
}

function editorPalette(vscode, owned) {
    const { window, workspace, ColorThemeKind } = vscode;
    const darkColors = colors(dark), lightColors = colors(light), styles = new Map(), byKind = new Map();
    for (const [kind, color] of darkColors) {
        const pair = color + lightColors.get(kind);
        if (!styles.has(pair)) {
            const style = window.createTextEditorDecorationType({
                dark: { color }, light: { color: lightColors.get(kind) }, fontStyle: 'normal', fontWeight: 'normal',
            });
            owned.push(style);
            styles.set(pair, style);
        }
        byKind.set(kind, styles.get(pair));
    }
    let docs = new WeakMap(), semanticDocuments = new WeakSet(), timer, nextPaint = Infinity, lastPaint = -Infinity;
    const applied = new WeakMap(), edits = new WeakMap();
    const changedDocs = new Set(), scrolledEditors = new Set();
    let repaintAll = true;
    function state(doc) {
        let entry = docs.get(doc);
        if (entry?.version !== doc.version) {
            entry = { version: doc.version, lexical: [], cursor: 0 };
            docs.set(doc, entry);
        }
        return entry;
    }
    function render() {
        for (const editor of window.visibleTextEditors) {
            if (!repaintAll && !changedDocs.has(editor.document) && !scrolledEditors.has(editor)) continue;
            const doc = editor.document, groups = new Map();
            const theme = window.activeColorTheme.kind;
            const native = workspace.getConfiguration('workbench').get('colorTheme');
            if (doc.languageId === 'bolt' && [ColorThemeKind.Dark, ColorThemeKind.Light].includes(theme)
                && native !== dark.name && native !== light.name) {
                const entry = state(doc);
                const semantic = workspace.getConfiguration('editor', doc).get('semanticHighlighting.enabled') === false
                    ? undefined : entry.semantic;
                for (const view of editor.visibleRanges) {
                    const end = doc.offsetAt(view.end);
                    if (end > entry.cursor) {
                        entry.text ??= doc.getText();
                        entry.cursor = scanUntil(entry.text, entry.cursor, end, entry.lexical);
                    }
                    paintRange(entry.lexical, semantic?.(view) ?? [], doc.offsetAt(view.start), end, (a, b, kind, span) => {
                        const style = byKind.get(kind);
                        if (!style) return;
                        if (!groups.has(style)) groups.set(style, []);
                        // Adjacent scroll positions share most tokens. A clipped
                        // decoration belongs to this viewport only.
                        const whole = a === span.start && b === span.end;
                        const range = (whole && span.range) || new vscode.Range(doc.positionAt(a), doc.positionAt(b));
                        if (whole) span.range = range;
                        groups.get(style).push(range);
                    });
                }
            }
            const prior = applied.get(editor), edit = edits.get(doc);
            const sameVersion = prior?.version === doc.version;
            const singleEdit = prior?.version === doc.version - 1 && edit?.version === doc.version;
            for (const style of prior?.groups.keys() ?? []) if (!groups.has(style)) editor.setDecorations(style, []);
            for (const [style, ranges] of groups) {
                if ((sameVersion || singleEdit) && unchangedRanges(prior.groups.get(style), ranges, sameVersion ? undefined : edit)) continue;
                editor.setDecorations(style, ranges);
            }
            applied.set(editor, { version: doc.version, groups });
        }
        repaintAll = false;
        changedDocs.clear();
        scrolledEditors.clear();
    }
    function scheduleAfter(delay) {
        const now = performance.now();
        const due = Math.max(now + delay, lastPaint + 16);
        if (timer) {
            if (due >= nextPaint) return;
            clearTimeout(timer);
        }
        nextPaint = due;
        timer = setTimeout(() => {
            timer = undefined;
            render();
            lastPaint = performance.now();
        }, due - now);
    }
    const schedule = () => { repaintAll = true; scheduleAfter(35); };
    function themeChanged() { semanticDocuments = new WeakSet(); schedule(); }
    owned.push(window.onDidChangeVisibleTextEditors(schedule), window.onDidChangeActiveColorTheme(themeChanged),
        window.onDidChangeTextEditorVisibleRanges(({ textEditor }) => {
            if (textEditor.document.languageId !== 'bolt') return;
            scrolledEditors.add(textEditor);
            scheduleAfter(35);
        }),
        workspace.onDidChangeTextDocument(({ document, contentChanges }) => {
            if (document.languageId !== 'bolt' || !contentChanges.length) return;
            let first = Infinity, last = -1;
            for (const { range, text } of contentChanges) {
                first = Math.min(first, range.start.line);
                // Inserting/removing lines can move every following decoration.
                last = range.start.line !== range.end.line || /[\r\n]/.test(text) ? Infinity : Math.max(last, range.end.line);
            }
            edits.set(document, { version: document.version, first, last });
            const entry = docs.get(document);
            let delay = 8;
            if (entry && entry.version + 1 === document.version) {
                if (plainCompletionEdit(document, contentChanges, entry)) delay = 40;
                // Restart at the affected line, or at the start of a multiline token crossing it.
                // The prefix before the first edited line has the same offsets
                // in the new revision, including after several unpainted edits.
                const lineStart = document.offsetAt(new vscode.Position(first, 0));
                rewindLexical(entry, lineStart);
                entry.semantic?.applyChanges(contentChanges);
                entry.text = undefined;
                entry.version = document.version;
            }
            changedDocs.add(document);
            scheduleAfter(delay);
        }),
        workspace.onDidChangeConfiguration(event => {
            if (event.affectsConfiguration('editor.semanticHighlighting.enabled') ||
                event.affectsConfiguration('editor.semanticTokenColorCustomizations') ||
                event.affectsConfiguration('workbench.colorTheme')) themeChanged();
        }), { dispose() { clearTimeout(timer); } });
    schedule();
    return {
        refreshMode(doc) {
            const enabled = workspace.getConfiguration('editor', doc).get('semanticHighlighting.enabled');
            // In configuredByTheme mode, wait for VS Code to request semantic
            // tokens for this document under the current theme and settings.
            if (enabled === false || (enabled !== true && !semanticDocuments.has(doc))) return;
            if (![ColorThemeKind.Dark, ColorThemeKind.Light].includes(window.activeColorTheme.kind)) return;
            const theme = workspace.getConfiguration('workbench').get('colorTheme');
            return theme === dark.name || theme === light.name ? 'native' : 'palette';
        },
        signatureColors(doc, page) {
            const theme = window.activeColorTheme.kind;
            if (![ColorThemeKind.Dark, ColorThemeKind.Light].includes(theme)) return null;
            const palette = theme === ColorThemeKind.Dark ? darkColors : lightColors;
            const name = workspace.getConfiguration('workbench').get('colorTheme');
            const editor = workspace.getConfiguration('editor', doc);
            const custom = editor.get('semanticTokenColorCustomizations') ?? {};
            const themed = custom['[' + name + ']'];
            const native = name === dark.name || name === light.name;
            const semantic = editor.get('semanticHighlighting.enabled') !== false &&
                (!native || (themed?.enabled ?? custom.enabled) !== false);
            const lexical = [];
            scanUntil(page.signature, 0, page.signature.length, lexical);
            let start = 0;
            return page.runs.map(([word, kind]) => {
                const token = lexical[firstAfter(lexical, start)];
                const lexicalKind = token?.start <= start ? token.kind : undefined;
                start += word.length;
                if (!kind || !semantic) return palette.get(lexicalKind);
                if (native) {
                    const rule = rules => rules?.[kind + ':bolt'] ?? rules?.[kind] ?? rules?.['*:bolt'] ?? rules?.['*'];
                    const style = rule(themed?.rules) ?? rule(custom.rules);
                    const color = typeof style === 'string' ? style : style?.foreground;
                    if (typeof color === 'string' && /^#[0-9a-f]{3,8}$/i.test(color)) return color;
                }
                return palette.get(kind) ?? palette.get(lexicalKind);
            });
        },
        reset() { docs = new WeakMap(); semanticDocuments = new WeakSet(); schedule(); },
        setSemantic(doc, data, legend, range) {
            if (data) semanticDocuments.add(doc);
            const entry = state(doc);
            const lineOffset = line => doc.offsetAt(new vscode.Position(line, 0));
            if (range) {
                if (!data || (!entry.semantic && !data.length)) return;
                entry.semantic ??= semanticViewport([], [], byKind, lineOffset);
                entry.semantic.replaceRange(range, data, legend);
            } else {
                entry.semantic = data?.length ? semanticViewport(data, legend, byKind, lineOffset) : undefined;
            }
            changedDocs.add(doc);
            scheduleAfter(8);
        },
    };
}
module.exports = { editorPalette, scanUntil, paintRange, unchangedRanges, rewindLexical, semanticViewport };
