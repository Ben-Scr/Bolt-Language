// Older Emscripten MEMFS versions leave a replaced entry in the name cache.
// Retire that entry after a successful rename. A later lookup of the old name
// must not resurrect it when the new file moves again.
if (typeof FS === 'object' && typeof MEMFS === 'object') {
  const rename = FS.rename;
  FS.rename = function (from, to) {
    let replaced;
    try { replaced = FS.lookupPath(to).node; } catch (e) {
      if (!(e instanceof FS.ErrnoError)) throw e;
    }
    const result = rename.call(FS, from, to);
    if (replaced && replaced.mount.type === MEMFS && FS.lookupPath(to).node !== replaced)
      FS.hashRemoveNode(replaced);
    return result;
  };
}
