#!/usr/bin/env python3
"""Time real stdio language servers with equivalent documents and verified fresh semantic tokens."""
import argparse
import contextlib
import hashlib
import json
import os
import platform
import random
import subprocess
import tempfile
import time
from datetime import datetime, timezone
from pathlib import Path
from urllib.parse import unquote

from bolt import Client, elapsed, summary
from lsp_semantic_oracle import checked_snapshot, clipped as window_tokens


TYPES = ("namespace type class enum interface struct typeParameter parameter variable property "
         "enumMember event function method macro keyword modifier comment string number regexp "
         "operator decorator field identifier").split()
STATES = ("valid", "unfinished_neighbor", "unfinished_statement")
EDITS = {"change_member": ("Add(input)", "Value"), "type_character": ("Value", "Values")}
CAPABILITIES = {
    "general": {"positionEncodings": ["utf-16"]},
    "workspace": {"workspaceFolders": True, "configuration": True},
    "textDocument": {"semanticTokens": {
        "requests": {"range": True, "full": True}, "tokenTypes": TYPES, "tokenModifiers": [],
        "formats": ["relative"], "multilineTokenSupport": False, "overlappingTokenSupport": False}},
}


class BenchClient(Client):
    def receive(self):
        while True:
            message = super().receive()
            if "id" not in message or "method" not in message:
                return message
            method = message["method"]
            reply = {"jsonrpc": "2.0", "id": message["id"]}
            if method == "workspace/configuration":
                reply["result"] = [None] * len(message["params"]["items"])
            elif method in ("client/registerCapability", "window/workDoneProgress/create", "workspace/semanticTokens/refresh"):
                reply["result"] = None
            else:
                reply["error"] = {"code": -32601, "message": "Unsupported client request: " + method}
            self.raw(json.dumps(reply).encode())

    def result(self, method, params):
        response = self.request(method, params)
        if "error" in response:
            raise RuntimeError(f"{method}: {response['error']}")
        return response["result"]


def pos(line, char=0):
    return {"line": line, "character": char}


def span(a, b):
    return {"start": a, "end": b}


def tokens_on_line(data, target, legend):
    if not data or len(data) % 5:
        raise ValueError("Malformed semantic token response")
    line = column = 0
    tokens = {}
    for i in range(0, len(data), 5):
        dy, dx, length, kind, _ = data[i:i+5]
        line += dy
        column = dx if dy else column + dx
        if line == target:
            tokens[column] = (length, legend[kind])
        elif line > target:
            break
    return tokens


class Editor:
    def __init__(self, stack, language, executable, root, size, layout, varied=False, fixture_context="plain",
                 initial_expression="Add(input)"):
        self.language = language
        self.layout = layout
        root.mkdir()
        cs = language == "csharp"
        suffix = ".cs" if cs else ".bolt"
        self.path = root / ("Bench" + suffix)
        helper = root / ("Widget" + suffix)
        other_methods = " int Read(int n) { return n; } int Scale(int n) { return n * 2; }" if varied else ""
        if cs:
            other_methods = other_methods.replace(" int ", " public int ")
        helper_source = ("public class Widget { " + ("" if cs else "public: ") +
                          ("public int Value; public int Values; public int Add" if cs else
                           "int Value; int Values; int Add") + "(int x) { return Value + x; }" + other_methods + " }\n")
        if fixture_context == "mixed":
            members = "public T Item; public T Current" if cs else "public: T Item; T Current"
            helper_source = ("namespace BenchModel;\n" + helper_source +
                             "public class Cell<T> { " + members + " { get { return Item; } } }\n")
        helper.write_text(helper_source)
        # Matching physical line numbers keep the viewport and edit identical.
        self.lines = ["public class Bench {", "" if cs else "public:"]
        if fixture_context == "mixed":
            self.lines.insert(0, "using BenchModel;" if cs else "import BenchModel")
        self.first_method_line = len(self.lines)
        if layout == "methods":
            self.lines.extend(f"    int Compute{i}(Widget widget, int input) {{ return widget.Add(input) + {i}; }}"
                              for i in range(size))
        else:
            self.lines.append("    int Compute(Widget widget, int input) {")
            self.lines.extend(f"        int local{i} = widget.Add(input) + {i};" for i in range(size))
        self.edit_line = len(self.lines) - 2
        self.literal = str(size - 2)
        self.column = self.lines[self.edit_line].index("widget.Add(input)") + len("widget.")
        self.lines[self.edit_line] = self.lines[self.edit_line].replace("widget.Add(input)", "widget." + initial_expression)
        self.marker = pos(self.edit_line, self.column)
        if layout == "locals":
            self.lines += [f"        return local{size-1};", "    }"]
        if fixture_context == "mixed":
            self.lines.append("    int Score { get; set; }")
            self.lines.append("    int ReadNeighbor(Cell<int> cell) { return cell.Current; }")
        self.lines += ["}", ("static class Program { public static void Main() {} }" if cs else
                             "static class Program { public: void Main() {} }"), ""]
        self.path.write_bytes("\n".join(self.lines).encode("utf-8"))
        self.doc = {"textDocument": {"uri": self.path.as_uri()}}
        self.version = 1
        if cs:
            project = root / "Bench.csproj"
            project.write_text('<Project Sdk="Microsoft.NET.Sdk"><PropertyGroup>'
                               '<TargetFramework>net10.0</TargetFramework></PropertyGroup></Project>')
            config = root / "NuGet.Config"
            config.write_text('<configuration><packageSources><clear/></packageSources></configuration>')
            subprocess.run(["dotnet", "restore", str(project), "--configfile", str(config)],
                           capture_output=True, check=True, timeout=90)
            command = [str(executable), "--stdio", "--autoLoadProjects", "--logLevel", "Error",
                       "--telemetryLevel", "off", "--extensionLogDirectory", str(root / "logs")]
        else:
            (root / "bolt.project").write_text("{}")
            command = [str(executable), "lsp"]
        log = stack.enter_context((root / "server.stderr").open("wb"))
        self.client = BenchClient(command=command, cwd=root, stderr=log)
        stack.callback(self.client.kill)
        init = self.client.result("initialize", {"processId": os.getpid(), "rootUri": root.as_uri(),
                                  "workspaceFolders": [{"name": "Bench", "uri": root.as_uri()}],
                                  "capabilities": CAPABILITIES})
        self.provider = init["capabilities"]["semanticTokensProvider"]
        self.legend = self.provider["legend"]["tokenTypes"]
        self.info = init.get("serverInfo")
        self.client.send("initialized", {})
        self.opened_at = time.perf_counter_ns()
        self.client.send("textDocument/didOpen", {"textDocument": {**self.doc["textDocument"],
                         "languageId": language, "version": self.version, "text": "\n".join(self.lines)}})
        if cs:
            while not any(m.get("method") == "workspace/projectInitializationComplete" for m in self.client.history):
                self.client.receive()
        destination = self.client.result("textDocument/definition", {**self.doc, "position": self.marker})
        if isinstance(destination, dict):
            destination = [destination]
        if not any(unquote(hit.get("targetUri", hit.get("uri", ""))).lower() == unquote(helper.as_uri()).lower()
                   for hit in destination or []):
            raise ValueError(f"{language} did not bind {initial_expression} to the helper file: {destination}")
        self.current = initial_expression
        initial = self.colors("document")
        self.first_colors_ms = elapsed(self.opened_at)
        self.verify(initial, self.current)
        if fixture_context == "mixed":
            line = next(i for i, text in enumerate(self.lines) if "int Score {" in text)
            column = self.lines[line].index("Score")
            if tokens_on_line(initial, line, self.legend).get(column) != (len("Score"), "property"):
                raise ValueError(f"{language} did not classify the auto-property on the edited class")
            line = next(i for i, text in enumerate(self.lines) if "ReadNeighbor(" in text)
            column = self.lines[line].index("Current")
            if tokens_on_line(initial, line, self.legend).get(column) != (len("Current"), "property"):
                raise ValueError(f"{language} did not classify the instantiated neighboring getter")

    def change(self, line, column, old, new):
        source = self.lines[line]
        assert source[column:column + len(old)] == old
        self.version += 1
        self.client.send("textDocument/didChange", {"textDocument": {**self.doc["textDocument"], "version": self.version},
            "contentChanges": [{"range": span(pos(line, column), pos(line, column + len(old))), "text": new}]})
        self.lines[line] = source[:column] + new + source[column + len(old):]

    def replace(self, new):
        old = self.current
        # For a single keystroke change, send exactly the inserted/deleted character.
        common = os.path.commonprefix((old, new))
        self.change(self.edit_line, self.column + len(common), old[len(common):], new[len(common):])
        self.current = new

    def select_unedited_method(self, site):
        self.edit_line = site + self.first_method_line
        self.column = self.lines[self.edit_line].index("widget.Add(input)") + len("widget.")
        self.marker = pos(self.edit_line, self.column)
        self.literal, self.current = str(site), "Add(input)"

    def colors(self, extent):
        if self.provider.get("range"):
            end = len(self.lines) - 1
            start = max(0, end - 60) if extent == "viewport" else 0
            result = self.client.result("textDocument/semanticTokens/range",
                                        {**self.doc, "range": span(pos(start), pos(end))})
        elif extent == "document" and self.provider.get("full"):
            result = self.client.result("textDocument/semanticTokens/full", self.doc)
        else:
            raise ValueError(f"{self.language} does not advertise {extent} tokens")
        return result["data"]

    def verify(self, data, expression):
        name = expression.split("(")[0]
        expected = (len(name), "method" if "(" in expression else "field")
        tokens = tokens_on_line(data, self.edit_line, self.legend)
        actual = tokens.get(self.column)
        if actual != expected:
            raise ValueError(f"{self.language} v{self.version} at {self.marker}, expected {expected}, received {actual}")
        source = self.lines[self.edit_line]
        number = source.index(self.literal, self.column)
        expected_suffix = (len(self.literal), "number")
        if tokens.get(number) != expected_suffix:
            raise ValueError(f"{self.language} v{self.version} lost the shifted number at {number}: {tokens}")

    def incomplete(self, state):
        line = self.edit_line + 1
        dangling = "Widget copy = widget.; "
        if state == "unfinished_neighbor":
            at = self.lines[line].index("return" if self.layout == "methods" else "int local")
            self.change(line, at, "", dangling)
        elif state == "unfinished_statement":
            if dangling in self.lines[line]:
                self.change(line, self.lines[line].index(dangling), dangling, "")
            at = self.lines[self.edit_line].index(self.literal, self.column)
            self.change(self.edit_line, at, "", "(")
        self.verify(self.colors("document"), self.current)


def run_size(executables, size, layout, runs, warmup, root, states, edits, fixture_context):
    with contextlib.ExitStack() as stack:
        editors = {name: Editor(stack, "csharp" if name == "csharp" else "bolt", exe, root / name, size, layout,
                                fixture_context=fixture_context)
                   for name, exe in executables.items()}
        if "bolt_before" in editors and editors["bolt_before"].provider["legend"] != editors["bolt"].provider["legend"]:
            raise ValueError("The Bolt builds use different semantic token legends; encoded integers cannot be compared")
        results = {name: {"server_info": e.info, "supports_range": bool(e.provider.get("range")),
                          "source_bytes": e.path.stat().st_size, "document_lines": len(e.lines),
                          "edit_position": e.marker, "metrics": {}} for name, e in editors.items()}
        oracle = executables.get("bolt_before", executables["bolt"])
        clean = {}
        for state in STATES:
            if state not in states:
                continue
            if state != "valid":
                for e in editors.values():
                    e.incomplete(state)
            for extent in ("document", "viewport"):
                active = [(n, e) for n, e in editors.items() if extent == "document" or e.provider.get("range")]
                if not active:
                    continue
                for edit in edits:
                    pair = EDITS[edit]
                    times = {n: [] for n, _ in active}
                    expected = {n: {} for n, _ in active}
                    # Reference each settled encoding outside the timer. Verify the complete
                    # returned window, including all offsets after the inserted/deleted text.
                    for n, e in active:
                        for value in reversed(pair):
                            if e.current != value:
                                e.replace(value)
                            data = e.colors(extent)
                            e.verify(data, value)
                            end = len(e.lines) - 1
                            if e.language == "bolt":
                                text = "\n".join(e.lines)
                                if text not in clean:
                                    clean[text], diagnostics = checked_snapshot(oracle, e.path, text)
                                    errors = any(d.get("severity") == 1 for d in diagnostics[e.path.name]["diagnostics"])
                                    if errors != (state != "valid"):
                                        raise ValueError(f"{state}: wrong clean compiler diagnostics {diagnostics}")
                                reference = clean[text]
                                if extent == "viewport":
                                    reference = window_tokens(reference, max(0, end - 60), end)
                                if data != reference:
                                    raise ValueError(f"{n} {state} {extent} differs from a fresh full compiler check")
                            if extent == "viewport":
                                clipped = window_tokens(e.colors("document"), max(0, end - 60), end)
                                if clipped != data:
                                    raise ValueError(f"{n} viewport differs from the same full-document slice")
                            expected[n][value] = data
                    for i in range(runs + warmup):
                        value = pair[1 - i % 2]
                        bolt_colors = {}
                        for name, e in active[i % len(active):] + active[:i % len(active)]:
                            e.client.history.clear()
                            start = time.perf_counter_ns()
                            e.replace(value)
                            data = e.colors(extent)
                            duration = elapsed(start)
                            e.verify(data, value)
                            if data != expected[name][value]:
                                raise ValueError(f"{name} {state} {extent} v{e.version} returned inconsistent token data")
                            if e.language == "bolt":
                                bolt_colors[name] = data
                            if i >= warmup:
                                times[name].append(duration)
                        if "bolt_before" in bolt_colors and bolt_colors["bolt"] != bolt_colors["bolt_before"]:
                            raise ValueError(f"Bolt output changed between builds on {state} {extent} {edit} sample {i}")
                    for name, _ in active:
                        values = summary(times[name])
                        values["tokens_by_expression"] = {value: len(data) // 5 for value, data in expected[name].items()}
                        key = f"{state}_{extent}_{edit}"
                        results[name]["metrics"][key] = values
                        print(f"{layout:8} {size:5} {name:12} {key:42} {values['median_ms']:8.2f} {values['p95_ms']:8.2f}", flush=True)
        for editor in editors.values():
            editor.client.result("shutdown", None)
            editor.client.send("exit")
            editor.client.p.stdin.close()
            editor.client.p.wait(timeout=10)
        return results


def first_edit(executables, size, layout, runs, warmup, root, fixture_context):
    # First-open complete sources provide expected colors without editing any timed process.
    expected = {}
    references = {"bolt": executables.get("bolt_before", executables["bolt"]), "csharp": executables["csharp"]}
    for language, exe in references.items():
        with contextlib.ExitStack() as stack:
            e = Editor(stack, language, exe, root / (language + "-reference"), size, layout,
                       fixture_context=fixture_context, initial_expression="Values")
            end = len(e.lines) - 1
            if language == "bolt":
                # The reference uses the canonical full endpoint even when timing ranges.
                data = e.client.result("textDocument/semanticTokens/full", e.doc)["data"]
            else:
                data = e.colors("document")
            expected[language] = window_tokens(data, max(0, end - 60), end)
    metrics = {name: {"edit_to_viewport": [], "open_to_initial_colors": [], "open_to_revised_viewport": []}
               for name in executables}
    order = list(executables)
    for i in range(warmup + runs):
        for name in order[i % len(order):] + order[:i % len(order)]:
            language = "csharp" if name == "csharp" else "bolt"
            with contextlib.ExitStack() as stack:
                e = Editor(stack, language, executables[name], root / f"{name}-{i}", size, layout,
                           fixture_context=fixture_context, initial_expression="Value")
                if e.version != 1:
                    raise ValueError("First-edit sample has already edited the open document")
                start = time.perf_counter_ns()
                e.replace("Values")
                data = e.colors("viewport")
                finish = time.perf_counter_ns()
                e.verify(data, "Values")
                if data != expected[language]:
                    raise ValueError(f"{name} first edit differs from clean full coloring")
                if i >= warmup:
                    row = metrics[name]
                    row["edit_to_viewport"].append((finish - start) / 1e6)
                    row["open_to_initial_colors"].append(e.first_colors_ms)
                    row["open_to_revised_viewport"].append((finish - e.opened_at) / 1e6)
    return {"scope": "new server and project per sample; initial full colors and cross-file definition before first edit",
            "expected_token_counts": {key: len(data) // 5 for key, data in expected.items()},
            "metrics": {name: {key: summary(values) for key, values in row.items()} for name, row in metrics.items()}}


def varied_sites(executables, size, runs, warmup, root, seed):
    rng = random.Random(seed)
    if runs + warmup > min(size, 50):
        raise ValueError("The fixed viewport needs a distinct method for every warmup and measurement")
    sites = rng.sample(range(max(0, size - 50), size), runs + warmup)
    replacements = ["Value", "Values", "Read(input)", "Scale(input)"]
    rng.shuffle(replacements)
    with contextlib.ExitStack() as stack:
        editors = {n: Editor(stack, "csharp" if n == "csharp" else "bolt", exe, root / n, size, "methods", varied=True)
                   for n, exe in executables.items()}
        if "bolt_before" in editors and editors["bolt_before"].provider["legend"] != editors["bolt"].provider["legend"]:
            raise ValueError("The Bolt builds use different semantic token legends; encoded integers cannot be compared")
        e = editors["bolt"]
        end = len(e.lines) - 1
        start = max(0, end - 60)
        lines = list(e.lines)
        oracle = executables.get("bolt_before", executables["bolt"])
        cases = []
        digests = set()
        # Generate the complete independent reference sequence before any timed sample.
        with contextlib.ExitStack() as reference_stack:
            csharp_reference = Editor(reference_stack, "csharp", executables["csharp"],
                                      root / "csharp-reference", size, "methods", varied=True)
            for i, site in enumerate(sites):
                line = site + e.first_method_line
                value = replacements[i % len(replacements)]
                assert "widget.Add(input)" in lines[line] and start <= line < end
                lines[line] = lines[line].replace("widget.Add(input)", "widget." + value)
                source = "\n".join(lines)
                digest = hashlib.sha256(source.encode()).hexdigest()
                if digest in digests:
                    raise ValueError("Repeated document in varied-site fixture")
                digests.add(digest)
                data, diagnostics = checked_snapshot(oracle, e.path, source)
                if diagnostics[e.path.name]["diagnostics"]:
                    raise ValueError(f"Invalid varied edit {i}: {diagnostics}")
                csharp_reference.select_unedited_method(site)
                csharp_reference.replace(value)
                csharp_full = csharp_reference.colors("document")
                csharp_reference.verify(csharp_full, value)
                expected = {"bolt": window_tokens(data, start, end), "csharp": window_tokens(csharp_full, start, end)}
                cases.append((site, value, digest, expected))
            csharp_reference.client.stop()

        times = {n: [] for n in editors}
        order = list(editors)
        for i, (site, value, _, expected) in enumerate(cases):
            for name in order[i % len(order):] + order[:i % len(order)]:
                e = editors[name]
                e.select_unedited_method(site)
                e.client.history.clear()
                before = time.perf_counter_ns()
                e.replace(value)
                data = e.colors("viewport")
                duration = elapsed(before)
                e.verify(data, value)
                if data != expected[e.language]:
                    raise ValueError(f"{name} returned a stale viewport on distinct method {site}")
                if i >= warmup:
                    times[name].append(duration)
        return {"seed": seed, "size": size, "viewport": [start, end],
                "edits": [{"method": s, "expression": v, "source_sha256": h} for s, v, h, _ in cases],
                "metrics": {name: summary(values) for name, values in times.items()}}


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--bolt", required=True, type=Path)
    ap.add_argument("--baseline-bolt", type=Path)
    ap.add_argument("--csharp", required=True, type=Path, help="Microsoft.CodeAnalysis.LanguageServer executable")
    ap.add_argument("--methods", nargs="+", type=int, default=[128, 512])
    ap.add_argument("--layouts", nargs="+", choices=["methods", "locals"], default=["methods", "locals"],
                    help="Multiple methods or one method with as many visible local declarations")
    ap.add_argument("--states", nargs="+", choices=STATES, default=STATES)
    ap.add_argument("--edits", nargs="+", choices=EDITS, default=list(EDITS))
    ap.add_argument("--context", choices=["plain", "mixed"], default="plain",
                    help="Add an import, an auto-property on the edited class, and a neighboring method that reads a generic getter")
    ap.add_argument("--varied-sites", type=int, metavar="SEED",
                    help="Run the independent valid viewport workload on distinct methods using this seed")
    ap.add_argument("--first-edit", action="store_true", help="Measure the first valid character edit in newly opened projects")
    ap.add_argument("--runs", type=int, default=30)
    ap.add_argument("--warmup", type=int, default=5)
    ap.add_argument("--json", required=True, type=Path)
    args = ap.parse_args()
    if min(args.methods) < 2 or args.runs < 1 or args.warmup < 0:
        ap.error("At least two methods, one run and nonnegative warmups required")
    paths = {"bolt": args.bolt.resolve(), "csharp": args.csharp.resolve()}
    if args.baseline_bolt:
        paths["bolt_before"] = args.baseline_bolt.resolve()
    if args.varied_sites is not None and args.context != "plain":
        ap.error("The distinct-site workload uses the plain methods fixture")
    if args.first_edit and args.varied_sites is not None:
        ap.error("Select one of the first-edit and distinct-site workloads")
    report = {"started_utc": datetime.now(timezone.utc).isoformat(),
              "host": platform.platform(), "processor": platform.processor(), "logical_processors": os.cpu_count(),
              "fixture_context": args.context,
              "runs": args.runs, "warmup": args.warmup,
              "states": args.states, "edits": args.edits, "bolt_oracle": "fresh process, first-open full tokens",
              "binaries_sha256": {n: hashlib.sha256(p.read_bytes()).hexdigest() for n, p in paths.items()},
              "roslyn_version": subprocess.check_output([paths["csharp"], "--version"], text=True).strip(),
              "fixtures": {}}
    roslyn_dll = paths["csharp"].with_suffix(".dll")
    if roslyn_dll.is_file():
        report["roslyn_assembly_sha256"] = hashlib.sha256(roslyn_dll.read_bytes()).hexdigest()
    args.json.parent.mkdir(parents=True, exist_ok=True)
    if args.first_edit:
        report["states"], report["edits"] = ["valid"], ["first_type_character"]
        for layout in args.layouts:
            for size in args.methods:
                with tempfile.TemporaryDirectory(prefix="bolt-lsp-first-edit-") as work:
                    report["fixtures"][f"{layout}_{size}"] = first_edit(
                        paths, size, layout, args.runs, args.warmup, Path(work), args.context)
        report["finished_utc"] = datetime.now(timezone.utc).isoformat()
        args.json.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        return
    if args.varied_sites is not None:
        for size in args.methods:
            with tempfile.TemporaryDirectory(prefix="bolt-lsp-varied-") as work:
                report["fixtures"][f"varied_methods_{size}"] = varied_sites(
                    paths, size, args.runs, args.warmup, Path(work), args.varied_sites)
        report["states"], report["edits"] = ["valid"], ["varied_sites"]
        report["finished_utc"] = datetime.now(timezone.utc).isoformat()
        args.json.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        return
    for layout in args.layouts:
        for size in args.methods:
            with tempfile.TemporaryDirectory(prefix="bolt-roslyn-lsp-") as work:
                report["fixtures"][f"{layout}_{size}"] = run_size(
                    paths, size, layout, args.runs, args.warmup, Path(work), args.states, args.edits, args.context)
            report["finished_utc"] = datetime.now(timezone.utc).isoformat()
            args.json.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
