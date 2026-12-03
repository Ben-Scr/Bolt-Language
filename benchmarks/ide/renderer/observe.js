// Executed in the VS Code workbench renderer. Both endpoints use its clock.
({ marker, literal, methodColor, fieldColor }) => {
    function member() {
        for (const line of document.querySelectorAll('.monaco-editor .view-lines .view-line')) {
            const text = line.textContent.replace(/\u00a0/g, ' ');
            if (!text.includes(marker) || !text.includes(literal)) continue;
            const column = text.indexOf('widget.') + 'widget.'.length;
            const name = /^[A-Za-z]+/.exec(text.slice(column))?.[0];
            const nodes = document.createTreeWalker(line, NodeFilter.SHOW_TEXT);
            let start = 0;
            while (nodes.nextNode()) {
                const node = nodes.currentNode;
                if (column < start + node.length)
                    return { name, color: getComputedStyle(node.parentElement).color,
                        classes: node.parentElement.className };
                start += node.length;
            }
        }
        return null;
    }
    let active;
    function observe() {
        if (!active || active.began === undefined) return;
        const found = member();
        if (!found || found.name !== active.name) return;
        const now = performance.now();
        active.textAt ??= now;
        if (found.color !== active.color) return;
        window.surfaceResult = { keyToColorMs: now - active.began, textToColorMs: now - active.textAt,
            keyToTextMs: active.textAt - active.began, ...found };
        active = undefined;
    }
    const root = document.querySelector('.monaco-workbench');
    new MutationObserver(observe).observe(root, { subtree: true, childList: true, characterData: true,
        attributes: true, attributeFilter: ['class', 'style'] });
    window.addEventListener('keydown', event => {
        if (event.key === 'F8' && active) active.began = performance.now();
    }, true);
    window.surfaceMember = member;
    window.surfaceArm = name => {
        window.surfaceResult = null;
        active = { name, color: name === 'Add' ? methodColor : fieldColor };
    };
}
