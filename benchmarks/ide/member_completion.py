#!/usr/bin/env python3
"""Time a receiver edit and typed dot through the first standard completion reply."""
import argparse
import contextlib
import hashlib
import itertools
import json
import platform
import tempfile
import time
from pathlib import Path

from bolt import elapsed, summary
from compare_lsp import Editor, pos, span


EXPECTED = {"A": {"Add", "Value", "Values"}, "B": {"Add", "OnlyGadget", "Scale"}}


def prepare(stack, language, executable, root, size):
    e = Editor(stack, language, executable, root, size, "locals")
    header = e.lines[2].index("int input")
    e.change(2, header, "", "Widget workA, Gadget workB, ")
    csharp = language == "csharp"
    access = "public " if csharp else ""
    declaration = ("public class Gadget { " + ("" if csharp else "public: ") + access + "int OnlyGadget; " +
                   access + "int Add(int x){return x;} " + access + "int Scale(int x){return x+x;} }")
    e.change(len(e.lines) - 1, 0, "", declaration)
    column = e.lines[e.edit_line].index("widget.Add(input)")
    e.change(e.edit_line, column, "widget", "workA")
    e.column = column + len("workA.")
    e.receiver = "A"
    return e


def query(e):
    return e.client.result("textDocument/completion", {**e.doc, "position": pos(e.edit_line, e.column),
        "context": {"triggerKind": 2, "triggerCharacter": "."}})


def verify(e, result):
    items = result.get("items", []) if isinstance(result, dict) else result or []
    names = {item["label"] for item in items}
    expected = EXPECTED[e.receiver]
    stale = EXPECTED["B" if e.receiver == "A" else "A"] - expected
    if not expected <= names or stale & names:
        raise ValueError(f"{e.language} v{e.version} work{e.receiver}: missing {expected-names}, "
                         f"stale {stale & names}, received {sorted(names)[:24]}")
    return len(items)


def measure(e):
    other = "B" if e.receiver == "A" else "A"
    start = time.perf_counter_ns()
    # Replace the receiver's final letter and remove the previous dot, then
    # actually type the dot. No check, settle barrier or cache probe in between.
    e.change(e.edit_line, e.column - 2, e.receiver + ".", other)
    e.change(e.edit_line, e.column - 1, "", ".")
    result = query(e)
    duration = elapsed(start)
    e.receiver = other
    count = verify(e, result)
    return duration, {"version": e.version, "receiver": "work" + other, "count": count}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("bolt", "baseline-bolt", "csharp", "json"):
        parser.add_argument("--" + arg, required=True, type=Path)
    parser.add_argument("--size", type=int, default=512)
    parser.add_argument("--runs", type=int, default=30)
    parser.add_argument("--warmup", type=int, default=6)
    args = parser.parse_args()
    if args.size < 3 or args.runs < 1 or args.warmup < 0:
        parser.error("Use at least three locals, positive runs and nonnegative warmup")
    exes = {"bolt_before": args.baseline_bolt.resolve(), "bolt": args.bolt.resolve(), "csharp": args.csharp.resolve()}
    report = {"host": platform.platform(), "runs": args.runs, "warmup": args.warmup, "locals": args.size,
              "binaries_sha256": {k: hashlib.sha256(p.read_bytes()).hexdigest() for k, p in exes.items()},
              "roslyn_dll_sha256": hashlib.sha256(exes["csharp"].with_suffix(".dll").read_bytes()).hexdigest(),
              "expected_labels": {k: sorted(v) for k, v in EXPECTED.items()}, "states": {}}
    with tempfile.TemporaryDirectory() as tmp, contextlib.ExitStack() as stack:
        editors = {k: prepare(stack, "csharp" if k == "csharp" else "bolt", p, Path(tmp)/k, args.size)
                   for k, p in exes.items()}
        e = editors["bolt"]
        report["positions"] = {"replace": span(pos(e.edit_line, e.column-2), pos(e.edit_line, e.column)),
                               "insert_dot": pos(e.edit_line, e.column-1), "completion": pos(e.edit_line, e.column)}
        report["server_info"] = {k: e.info for k, e in editors.items()}
        orders = list(itertools.permutations(editors))
        for state in ("valid", "unfinished"):
            for e in editors.values():
                if state == "unfinished":
                    e.change(e.edit_line, e.column, "Add(input)", "")
                verify(e, query(e))
            samples = {k: [] for k in editors}
            replies = {k: [] for k in editors}
            for i in range(args.runs + args.warmup):
                for k in orders[i % len(orders)]:
                    duration, response = measure(editors[k])
                    if i >= args.warmup:
                        samples[k].append(duration)
                        replies[k].append(response)
            report["states"][state] = {k: {**summary(samples[k]), "replies": replies[k]} for k in editors}
            for k, data in report["states"][state].items():
                print(state, k, f"median {data['median_ms']:.2f} ms, p95 {data['p95_ms']:.2f} ms", flush=True)
        for e in editors.values():
            e.client.stop()
    args.json.parent.mkdir(parents=True, exist_ok=True)
    args.json.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
