"""Compare incremental Bolt coloring with a new language server on the exact current sources."""
import argparse
import contextlib
from pathlib import Path
import random
import tempfile
from urllib.parse import unquote

from lsp_protocol import Client


@contextlib.contextmanager
def server(executable, root):
    client = Client(executable)
    try:
        result(client, "initialize", {"rootUri": root.as_uri(), "capabilities": {}})
        client.send("initialized", {})
        yield client
    finally:
        client.kill()


def result(client, method, params):
    message = client.request(method, params)
    if "error" in message:
        raise ValueError(f"{method}: {message['error']}")
    return message["result"]


def opened(client, path, source):
    client.send("textDocument/didOpen", {"textDocument": {
        "uri": path.as_uri(), "version": 1, "languageId": "bolt", "text": source}})


def checked_snapshot(executable, path, source, additional_files=()):
    # This process has never received a didChange. Opening the complete overlay
    # is its first and only generation. Wait for the full check before querying.
    with server(executable, path.parent) as client:
        opened(client, path, source)
        client.barrier()
        data = result(client, "textDocument/semanticTokens/full", {"textDocument": {"uri": path.as_uri()}})["data"]
        diags = diagnostic_messages(client, (path, *additional_files))
        return data, diags


def diagnostic_messages(client, paths):
    observed = {}
    uris = {p.as_uri(): p.name for p in paths}
    for msg in client.history:
        if msg.get("method") == "textDocument/publishDiagnostics":
            params = msg["params"]
            if params["uri"] in uris:
                observed[uris[params["uri"]]] = params
    return observed


def position(source, offset):
    prefix = source[:offset]
    return {"line": prefix.count("\n"), "character": len(prefix.rsplit("\n", 1)[-1].encode("utf-16-le")) // 2}


def changed(client, path, old, new, version):
    start = 0
    while start < min(len(old), len(new)) and old[start] == new[start]:
        start += 1
    old_end, new_end = len(old), len(new)
    while min(old_end, new_end) > start and old[old_end-1] == new[new_end-1]:
        old_end -= 1
        new_end -= 1
    client.send("textDocument/didChange", {"textDocument": {"uri": path.as_uri(), "version": version},
        "contentChanges": [{"range": {"start": position(old, start), "end": position(old, old_end)},
                            "text": new[start:new_end]}]})


def clipped(data, first, end):
    line = column = 0
    window = []
    for i in range(0, len(data), 5):
        dy, dx, length, kind, modifiers = data[i:i+5]
        line += dy
        column = dx if dy else column + dx
        if line >= end:
            break
        if line >= first:
            window.extend((dy if window else line, dx if window else column, length, kind, modifiers))
    return window


HELPER = """public class Box { public: int Value; int Values; int Read(int n) { return Value + n; } }
public class Alt { public: int Value { get { return 2; } } int Values; int Read(int n) { return n; } }
"""
SOURCE = """public class Bench {
public:
    int Tick(Box left, Alt peer, int input) {
        var choice = left;
        int result = input;
        { Box scoped = left; result = result + scoped.Value; }
        /* 😀 */ result = result + choice.Value;
        return result + choice.Read(input);
    }
}
static class Program { public: void Main() {} }
"""


def cases(seed, random_edits):
    yield "field member", SOURCE, HELPER, False
    rebound = SOURCE.replace("choice = left", "choice = peer")
    yield "change receiver to like-named property before the requested viewport", rebound, HELPER, False
    yield "field to method", rebound.replace("choice.Value;", "choice.Read(input);"), HELPER, False
    yield "introduce unknown member", rebound.replace("choice.Value;", "choice.Absent;"), HELPER, True
    yield "correct member", rebound, HELPER, False
    shadow = rebound.replace("Box scoped = left", "Box choice = left").replace("scoped.Value", "choice.Value")
    yield "shadow receiver inside a nested scope", shadow, HELPER, False
    yield "remove nested braces", shadow.replace("{ Box choice", "Box choice").replace("choice.Value; }", "choice.Value;"), HELPER, True
    yield "close scope and correct duplicate", shadow, HELPER, False
    yield "unfinished receiver call", SOURCE.replace("choice.Read(input)", "choice.Read("), HELPER, True
    yield "restore receiver call", SOURCE, HELPER, False
    yield "dependent file changes field to property", SOURCE, HELPER.replace("int Value;", "int Value { get { return 4; } }"), False
    yield "dependent file removes member", SOURCE, HELPER.replace("int Value;", "int Missing;").replace("return Value + n", "return Missing + n"), True
    yield "restore dependent declaration", SOURCE, HELPER, False
    generic = HELPER + "public class Cell<T> { public: T Item; T Current { get { return Item; } } T Read() { return Current; } }\n"
    yield "index uninstantiated generic accessor and method", SOURCE, generic, False
    instance = SOURCE.replace("return result + choice.Read(input);",
                              "Cell<int> cell; cell.Item = result; return cell.Read();")
    yield "instantiate indexed generic in another file", instance, generic, False
    yield "invalidate generic accessor body", instance, generic.replace("return Item;", "return Absent;"), True
    yield "restore generic accessor body", instance, generic, False
    capture = ("import System\n" + SOURCE).replace("return result + choice.Read(input);",
                 "Func<int,int> call = n => input + n + input; return call(result);")
    yield "lambda captures the same parameter twice", capture, HELPER, False
    yield "rebind captures to nested body local", capture.replace("input + n + input", "result + n + result"), HELPER, False
    yield "invalid capture", capture.replace("input + n + input", "absent + n + input"), HELPER, True
    yield "restore lambda captures", capture, HELPER, False
    plain = HELPER.replace("int Value { get { return 2; } }", "int Value;")
    hidden = plain + "private class Hidden { public: int Value; }\n"
    yield "previously unused private app type", SOURCE, hidden, False
    yield "change a local declaration to a private type from a different file", SOURCE.replace(
        "int result = input;", "Hidden secret; int result = secret.Value;"), hidden, True
    yield "restore visible local declaration", SOURCE, hidden, False
    private_method = plain.replace("return Value + n; }", "return Value + n; } private: int Secret(int n) { return n; }")
    yield "declare unused private helper", SOURCE, private_method, False
    yield "change an ordinary method call to a private helper", SOURCE.replace("choice.Read(", "choice.Secret("), private_method, True
    yield "restore accessible method", SOURCE, private_method, False
    renamed = plain.replace("int Values;", "int Count;")
    yield "change helper field declaration shape", SOURCE, renamed, False
    yield "bind newly declared helper field", SOURCE.replace("choice.Value;", "choice.Count;"), renamed, False
    following = SOURCE.replace("    }\n}", "    } int Follow(Box item, int n) { int x = n; return item.Value + x; }\n}")
    yield "second ordinary method starts on same closing-brace line", following, plain, False
    expanded = following.replace("return result + choice.Read(input);",
                                 "int twice = input + input;\n        return result + choice.Read(twice);")
    yield "insert a line before downstream method and references", expanded, plain, False
    yield "shift later columns on same line", expanded.replace("    } int Follow", "    }       int Follow"), plain, False
    yield "contract previously expanded method", following, plain, False
    collision = plain + "int Print(int n) { return n + 1; }\n"
    yield "user global collides with prelude Print", SOURCE.replace("return result + choice.Read(input);",
          "return Print(result);"), collision, False
    readonly = SOURCE.replace("Alt peer", "const Alt& peer").replace("choice.Value;", "peer.Value;")
    yield "readonly receiver reads cross-file getter", readonly, HELPER, False
    effectful = HELPER.replace("get { return 2; }", "get { Values += 1; return Values; }")
    yield "same getter now mutates the cross-file receiver", readonly, effectful, True
    yield "restore readonly getter effect", readonly, HELPER, False
    conditional = SOURCE.replace("        var choice = left;", "#if false\n        var choice = peer;\n#else\n        var choice = left;\n#endif")
    yield "inactive conditional receiver", conditional, HELPER, False
    yield "no-op version in valid source", conditional, HELPER, False
    disabled_error = conditional.replace("var choice = peer;", "var choice = absent;")
    yield "introduce an error only in the disabled branch", disabled_error, HELPER, False
    enabled_error = disabled_error.replace("#if false", "#if true")
    yield "enable the conditional branch containing the error", enabled_error, HELPER, True
    yield "no-op version with an enabled error", enabled_error, HELPER, True
    yield "repair the enabled conditional and rebind the receiver", conditional.replace("#if false", "#if true"), HELPER, False
    yield "restore previous branch with queued net-zero edits", conditional, HELPER, False
    rng = random.Random(seed)
    # Keep several consecutive generations inside the ordinary-method subset.
    # A mix of error cases can otherwise exercise mostly full fallback checks.
    for i in range(random_edits // 2):
        source = SOURCE.replace("choice = left", "choice = " + rng.choice(("peer", "left")))
        source = source.replace("choice.Value;", "choice." + rng.choice(("Value;", "Values;", "Read(input);")))
        source = source.replace("int result = input;", f"int result = input + {i};")
        yield f"ordinary clean seed {seed} edit {i}", source, plain, False
    for i in range(random_edits):
        owner = rng.choice(("left", "peer"))
        member = rng.choice(("Value", "Values", "Read(input)", "Bogus", "Read("))
        local = rng.choice(("result", "input", "unknown"))
        current = SOURCE.replace("choice = left", "choice = " + owner).replace("choice.Value;", "choice." + member + ";")
        current = current.replace("return result +", f"return {local} +")
        # Guarantee a genuinely different text/version even for repeated selected expressions.
        current = current.replace("int result = input;", f"int result = input + {i};")
        yield f"seed {seed} edit {i}", current, HELPER, member in ("Bogus", "Read(") or local == "unknown"


def diagnostics_signature(diags):
    return [(d.get("code"), d.get("severity"), d.get("range"), d.get("message")) for d in diags]


def definitions(client, path, source):
    offset = source.index("choice.Read") + len("choice.R")
    hits = result(client, "textDocument/definition",
                  {"textDocument": {"uri": path.as_uri()}, "position": position(source, offset)})
    return [(unquote(hit["uri"]).rsplit("/", 1)[-1], hit["range"]) for hit in hits or []]


def differential(executable, oracle, seed, random_edits):
    with tempfile.TemporaryDirectory(prefix="bolt-lsp-oracle-") as temp:
        subject, reference = (Path(temp) / name for name in ("subject", "reference"))
        for root in (subject, reference):
            root.mkdir()
            (root / "bolt.project").write_text("{}")
            (root / "Bench.bolt").write_text(SOURCE, encoding="utf-8")
            (root / "Widget.bolt").write_text(HELPER, encoding="utf-8")
        path, helper_path = subject / "Bench.bolt", subject / "Widget.bolt"
        ref = reference / "Bench.bolt"
        doc = {"textDocument": {"uri": path.as_uri()}}
        version = helper_version = 1
        old, old_helper = SOURCE, HELPER
        with server(executable, subject) as client:
            opened(client, helper_path, HELPER)
            opened(client, path, SOURCE)
            client.barrier()
            for case_index, (label, src, helper, want_errors) in enumerate(cases(seed, random_edits)):
                if label == "restore lambda captures":
                    # A reopened URI starts a new version sequence.
                    client.send("textDocument/didClose", doc)
                    opened(client, path, src)
                    version, old = 1, src
                if helper != old_helper:
                    helper_version += 1
                    changed(client, helper_path, old_helper, helper, helper_version)
                if old != src:
                    version += 1
                    changed(client, path, old, src, version)
                if label.startswith("no-op version"):
                    version += 1
                    changed(client, path, src, src, version)
                if label == "restore previous branch with queued net-zero edits":
                    temporary = src.replace("int result = input;", "int result = missing;")
                    changed(client, path, src, temporary, version + 1)
                    changed(client, path, temporary, src, version + 2)
                    version += 2
                old, old_helper = src, helper
                first, end = 5, 9
                # The range must be the first request after the edit, before any barrier/hover/full.
                viewport = result(client, "textDocument/semanticTokens/range",
                                  {**doc, "range": {"start": {"line": first, "character": 0},
                                                    "end": {"line": end, "character": 0}}})["data"]
                full = result(client, "textDocument/semanticTokens/full", doc)["data"]
                if case_index % 2 == 0:
                    # Force a full symbol/navigation index, then check the same
                    # range and a different range against the independent full result.
                    at = position(src, src.index("Bench"))
                    result(client, "textDocument/definition", {**doc, "position": at})
                    indexed = result(client, "textDocument/semanticTokens/range",
                                     {**doc, "range": {"start": {"line": 0, "character": 0},
                                                       "end": {"line": first, "character": 0}}})["data"]
                client.barrier()
                observed = client.latest("textDocument/publishDiagnostics", path.as_uri())
                ref.write_bytes(src.encode())
                (reference / "Widget.bolt").write_bytes(helper.encode())
                expected, diagnostics = checked_snapshot(oracle, ref, src, (reference / "Widget.bolt",))
                if not viewport or viewport != clipped(expected, first, end) or full != expected:
                    raise AssertionError(f"{label}: stale/incorrect semantic tokens (v{version}, helper v{helper_version})")
                if case_index % 2 == 0 and indexed != clipped(expected, 0, first):
                    raise AssertionError(f"{label}: indexed range differs from clean full check")
                if observed["version"] != version:
                    raise AssertionError(f"{label}: stale diagnostics version {observed['version']}")
                current = diagnostic_messages(client, (path, helper_path))
                for filename in (path.name, helper_path.name):
                    actual = current.get(filename, {}).get("diagnostics", [])
                    clean = diagnostics.get(filename, {}).get("diagnostics", [])
                    if diagnostics_signature(actual) != diagnostics_signature(clean):
                        raise AssertionError(f"{label}: {filename} diagnostics differ: {actual} vs {clean}")
                if any(d.get("severity") == 1 for m in diagnostics.values() for d in m["diagnostics"]) != want_errors:
                    raise AssertionError(f"{label}: unexpected clean-check diagnostics: {diagnostics}")
                if label in ("field member", "change receiver to like-named property before the requested viewport"):
                    # The two Read methods have exactly the same spelling, width, and
                    # token category. Colors alone cannot reveal a stale target here.
                    with server(oracle, reference) as fresh:
                        opened(fresh, ref, src)
                        wanted = definitions(fresh, ref, src)
                    actual = definitions(client, path, src)
                    owner_line = int("choice = peer" in src)
                    if actual != wanted or not any(name == "Widget.bolt" and r["start"]["line"] == owner_line
                                                   for name, r in actual):
                        raise AssertionError(f"{label}: wrong same-kind method binding: {actual} vs {wanted}")
                print("PASS", label, flush=True)


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--bolt", type=Path, required=True)
    ap.add_argument("--oracle", type=Path, help="frozen reference Bolt; defaults to a new process of the candidate")
    ap.add_argument("--seed", type=int, default=410217)
    ap.add_argument("--random-edits", type=int, default=24)
    args = ap.parse_args()
    differential(args.bolt.resolve(), (args.oracle or args.bolt).resolve(), args.seed, args.random_edits)
