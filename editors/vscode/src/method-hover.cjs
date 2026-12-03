// Keep source text literal inside VS Code's sanitized Markdown, including
// markup-like type arguments and command links written in documentation.
function literal(text) {
    return text.replace(/[^\p{L}\p{N} ]/gu, ch => '&#' + ch.codePointAt(0) + ';');
}

function methodHovers(vscode, subscriptions, palette) {
    const command = 'bolt.pageMethodHover';
    const { window, commands } = vscode;
    let displayed, reopen, sequence = 0;
    subscriptions.push(commands.registerCommand(command, async (id, index) => {
        const view = window.activeTextEditor, page = displayed;
        if (!page || page.id !== id || view?.document !== page.doc || page.doc.version !== page.version ||
            !Number.isInteger(index) || index < 0 || index >= page.count) return;
        // The stable showHover API opens at the caret. Anchor it to the symbol
        // the user explicitly chose to browse, even for a mouse-only hover.
        await commands.executeCommand('editor.action.hideHover');
        reopen = { ...page, index };
        if (!page.range.contains(view.selection.active)) view.selection = new vscode.Selection(page.pos, page.pos);
        await commands.executeCommand('editor.action.showHover', { focus: 'noAutoFocus' });
    }));
    return async function provide(client, doc, pos, token) {
        const version = doc.version;
        const hover = await client.sendRequest('textDocument/hover',
            client.code2ProtocolConverter.asTextDocumentPositionParams(doc, pos), token);
        if (!hover || token.isCancellationRequested || version !== doc.version) return;
        const card = hover.bolt?.symbolCard;
        const pages = card ? [card] : hover.bolt?.methodPages;
        if (!pages?.length) return client.protocol2CodeConverter.asHover(hover);
        const range = client.protocol2CodeConverter.asRange(hover.range);
        const index = reopen?.doc === doc && reopen.version === version && reopen.range.isEqual(range)
            && reopen.index < pages.length ? reopen.index : (hover.bolt.activeOverload ?? 0);
        reopen = undefined;
        const page = pages[index], id = ++sequence;
        displayed = { id, doc, pos, range, version, count: pages.length };
        const md = new vscode.MarkdownString();
        md.supportHtml = true;
        const icons = { class: 'class', struct: 'struct', interface: 'interface', enum: 'enum',
            namespace: 'namespace', enumMember: 'enum-member', concept: 'interface', typeParameter: 'type-parameter',
            field: 'field', property: 'property', event: 'event', variable: 'variable', parameter: 'parameter' };
        if (card && Object.hasOwn(icons, card.kind)) {
            md.supportThemeIcons = true;
            md.appendMarkdown('$(symbol-' + icons[card.kind] + ') ');
        }
        const colors = palette.signatureColors(doc, page);
        if (colors) {
            md.appendMarkdown('<code>' + page.runs.map(([word], i) => {
                const color = colors[i];
                return color ? '<span style="color:' + color + ';">' + literal(word) + '</span>' : literal(word);
            }).join('') + '</code>');
        } else md.appendCodeblock(page.signature, 'bolt');
        if (pages.length > 1) {
            md.supportThemeIcons = true;
            const arrow = (icon, label, offset) => '[$(' + icon + ')](command:' + command + '?' +
                encodeURIComponent(JSON.stringify([id, (index + offset + pages.length) % pages.length])) + ' "' + label + '")';
            md.appendMarkdown('\n\n' + arrow('chevron-left', 'Previous overload', -1) + ' &nbsp; ' +
                arrow('chevron-right', 'Next overload', 1) + ' &nbsp; ' + (index + 1) + ' / ' + pages.length);
            md.isTrusted = { enabledCommands: [command] };
        }
        if (page.layout) md.appendMarkdown('  \n').appendText(page.layout);
        if (page.comment) md.appendMarkdown('\n\n').appendText(page.comment);
        return new vscode.Hover(md, range);
    };
}
module.exports = { methodHovers };
