#!/usr/bin/env python3
"""Measure IDE requests against a persistent Bolt stdio language server."""
import argparse
import hashlib
import json
import math
import platform
import statistics
import sys
import tempfile
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tests"))
from lsp_protocol import Client, position


def fixture(methods):
    return ("public class Widget { public: int Value; int Add(int x) { return Value + x; } }\n"
            "public class Bench {\npublic:\n" +
            "".join(f"    int Compute{i}(Widget widget, int input) {{ return widget.Add(input) + {i}; }}\n"
                    for i in range(methods)) + "}\n"
            "static class Program { public: void Main() {} }\n")


def elapsed(start):
    return (time.perf_counter_ns() - start) / 1e6


def summary(values):
    return {"median_ms": statistics.median(values), "p95_ms": sorted(values)[math.ceil(.95 * len(values)) - 1],
            "samples_ms": values}


def benchmark(executable, methods, warmup, runs, root):
    source = fixture(methods)
    path = root / "Program.bolt"
    path.write_text(source, encoding="utf-8")
    uri = path.as_uri()
    document = {"textDocument": {"uri": uri}}
    last = methods - 1
    member = position(source, "widget.Add", last, len("widget."))
    symbol = position(source, "widget.Add", last, len("widget.A"))
    argument = position(source, "widget.Add(", last, len("widget.Add("))
    digit = position(source, "+ 0;", inner=2)
    edit_range = {"start": digit, "end": dict(digit, character=digit["character"] + 1)}
    version = 1
    start = time.perf_counter_ns()
    client = Client(executable)
    try:
        def request(method, **params):
            message = client.request("textDocument/" + method, {**document, **params})
            if "error" in message:
                raise RuntimeError(f"{method}: {message['error']}")
            return message["result"]

        client.request("initialize", {"rootUri": root.as_uri(), "capabilities": {},
                                      "initializationOptions": {"boltCompactCompletions": True}})
        client.send("initialized", {})
        init_ms = elapsed(start)
        start = time.perf_counter_ns()
        client.send("textDocument/didOpen", {"textDocument": {"uri": uri, "languageId": "bolt",
                                                              "version": version, "text": source}})
        def checked():
            diagnostic = client.latest("textDocument/publishDiagnostics", uri)
            if diagnostic["version"] != version or diagnostic["diagnostics"]:
                raise RuntimeError(f"Unexpected diagnostics: {diagnostic}")

        def colors():
            return request("semanticTokens/full")["data"]

        initial = colors()
        open_ms = elapsed(start)
        checked()
        if not initial or len(initial) % 5:
            raise RuntimeError("Invalid semantic token data")
        yield  # Both sessions finish opening before timing interactive reads.
        # A same-width literal edit should preserve every token's range and type.
        def change():
            nonlocal version
            version += 1
            client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": version},
                        "contentChanges": [{"range": edit_range, "text": str((version - 1) % 2)}]})

        def edit_colors():
            change()
            return colors()

        def burst_colors():
            for _ in range(7):
                change()
            return colors()

        def completion():
            return request("completion", position=member)["items"]

        def edit_completion():
            change()
            return completion()

        def edit_diagnostics():
            change()
            while True:
                message = client.receive()
                if message.get("method") == "textDocument/publishDiagnostics":
                    if message["params"].get("version") == version and message["params"]["uri"] == uri:
                        return message["params"]["diagnostics"]

        has_members = lambda items: {"Add", "Value"} <= {i["label"] for i in items}
        cases = [
            ("member_completion", completion, has_members),
            ("scope_completion", lambda: request("completion", position=argument)["items"],
             lambda items: "input" in {i["label"] for i in items}),
            ("hover", lambda: request("hover", position=symbol), lambda h: h and "Add" in h["contents"]["value"]),
            ("definition", lambda: request("definition", position=symbol),
             lambda hits: any(h["uri"] == uri and h["range"]["start"] == position(source, "Add") for h in hits)),
            ("prepare_rename", lambda: request("prepareRename", position=symbol), lambda s: s["placeholder"] == "Add"),
            ("rename_preview", lambda: request("rename", position=symbol, newName="Increase"),
             lambda edit: any(change["textDocument"]["uri"] == uri and len(change["edits"]) == methods + 1 and
                              all(item["newText"] == "Increase" for item in change["edits"])
                              for change in edit["documentChanges"])),
            ("signature_help", lambda: request("signatureHelp", position=argument),
             lambda s: s and "Add" in s["signatures"][0]["label"]),
            ("references", lambda: request("references", position=symbol, context={"includeDeclaration": True}),
             lambda hits: len(hits) == methods + 1),
            ("document_symbols", lambda: request("documentSymbol"), lambda hits: any(h["name"] == f"Compute{last}" for h in hits)),
            ("semantic_tokens", colors, lambda data: data == initial),
            ("edit_to_semantic_tokens", edit_colors, lambda data: data == initial),
            ("edit_to_member_completion", edit_completion, has_members),
            ("edit_to_diagnostics", edit_diagnostics, lambda d: d == []),
            ("seven_edits_to_tokens", burst_colors, lambda data: data == initial),
        ]
        results = {}
        for name, run, validate in cases:
            values = []
            for i in range(warmup + runs):
                client.history.clear()
                start = time.perf_counter_ns()
                value = run()
                ms = elapsed(start)
                if not validate(value):
                    raise RuntimeError(f"{name} returned unexpected data: {str(value)[:500]}")
                if name.startswith("edit_to_") or name == "seven_edits_to_tokens":
                    client.barrier()
                    checked()
                if i >= warmup:
                    values.append(ms)
                yield
            results[name] = summary(values)
        client.stop()
        return {"source_bytes": len(source.encode()), "token_count": len(initial) // 5,
                "token_sha256": hashlib.sha256(json.dumps(initial).encode()).hexdigest(),
                "startup_initialize_ms": init_ms, "first_open_to_tokens_ms": open_ms, "metrics": results}
    finally:
        client.kill()


def run_benchmarks(description, run_fixture, digest_field):
    parser = argparse.ArgumentParser(description=description)
    parser.add_argument("--bolt", required=True, type=Path)
    parser.add_argument("--baseline-bolt", type=Path)
    parser.add_argument("--baseline-json", type=Path)
    parser.add_argument("--methods", nargs="+", type=int, default=[16, 128, 512])
    parser.add_argument("--runs", type=int, default=30)
    parser.add_argument("--warmup", type=int, default=5)
    parser.add_argument("--json", type=Path, required=True)
    args = parser.parse_args()
    if min(args.methods) < 1 or args.runs < 1 or args.warmup < 0:
        parser.error("methods and runs must be positive, warmup nonnegative")
    if bool(args.baseline_bolt) != bool(args.baseline_json):
        parser.error("supply both --baseline-bolt and --baseline-json for paired runs")
    outputs = [(args.bolt.resolve(), args.json)]
    if args.baseline_bolt:
        outputs.insert(0, (args.baseline_bolt.resolve(), args.baseline_json))
    reports = [{"host": platform.platform(), "processor": platform.processor(),
                "binary_sha256": hashlib.sha256(exe.read_bytes()).hexdigest(), "paired": len(outputs) == 2,
                "runs": args.runs, "warmup": args.warmup, "fixtures": {}} for exe, _ in outputs]
    with tempfile.TemporaryDirectory(prefix="bolt-ide-bench-") as directory:
        root = Path(directory)
        (root / "bolt.project").write_text("{}", encoding="utf-8")
        for count in args.methods:
            sessions = [run_fixture(exe, count, args.warmup, args.runs, root) for exe, _ in outputs]
            active = list(range(len(sessions)))
            try:
                # Alternate who runs first for each identical sample. Each session
                # has its own process and drains outstanding analysis before yielding.
                while active:
                    for i in active.copy():
                        try:
                            next(sessions[i])
                        except StopIteration as finished:
                            reports[i]["fixtures"][count] = finished.value
                            active.remove(i)
                    active.reverse()
            finally:
                for session in sessions:
                    session.close()
            digests = {report["fixtures"][count][digest_field] for report in reports}
            if len(digests) != 1:
                raise RuntimeError("Before and after semantic token streams differ")
            for report, (_, output) in zip(reports, outputs):
                for name, metric in report["fixtures"][count]["metrics"].items():
                    print(f"{output.stem} {count:4} {name:26} {metric['median_ms']:9.3f} ms  p95 {metric['p95_ms']:9.3f}", flush=True)
    for report, (_, output) in zip(reports, outputs):
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    run_benchmarks(__doc__, benchmark, "token_sha256")
