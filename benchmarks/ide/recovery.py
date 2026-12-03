#!/usr/bin/env python3
"""Classify an unfinished buffer after switching back from another document."""
import hashlib
import json
import time

from bolt import Client, elapsed, fixture, run_benchmarks, summary


def sources(count):
    yield "sibling_methods", fixture(count).replace("return widget.Add(input) + 0;", "return widget.;")
    head = ('public class Widget { public: string Name; int Add(int x){return x+1;} }\n'
            'static class Program { public: int Run(Widget widget,int total){\n')
    tail = 'widget.; return total; } void Main(){} }\n'
    yield "long_method", head + "".join(
        f"int value{i} = widget.Add(total); total += value{i};\n" for i in range(count)) + tail
    yield "nested_blocks", head + "".join(
        '{ var text = widget.Name.Trim(); total += text.Length; }\n' for _ in range(count)) + tail


def benchmark(executable, methods, warmup, runs, root):
    path = root / "Program.bolt"
    other = root / "Other.bolt"
    other.write_text("public class Other {}\n", encoding="utf-8")
    client = Client(executable)
    metrics, digests = {}, {}
    try:
        client.request("initialize", {"rootUri": root.as_uri(), "capabilities": {}})
        client.send("initialized", {})
        def colors(document):
            reply = client.request("textDocument/semanticTokens/full", {"textDocument": {"uri": document.as_uri()}})
            return reply["result"]["data"]

        for version, (name, source) in enumerate(sources(methods), 1):
            doc = {"uri": path.as_uri(), "version": version}
            if version == 1:
                path.write_text(source, encoding="utf-8")
                client.send("textDocument/didOpen", {"textDocument": {**doc, "languageId": "bolt", "text": source}})
            else:
                client.send("textDocument/didChange", {"textDocument": doc, "contentChanges": [{"text": source}]})
            reference = colors(path)
            diagnostics = client.latest("textDocument/publishDiagnostics", path.as_uri())
            if diagnostics["version"] != version or not diagnostics["diagnostics"] or not reference:
                raise RuntimeError(f"{name} must return tokens and diagnostics for the current broken file")
            digests[name] = hashlib.sha256(json.dumps(reference).encode()).hexdigest()
            samples = []
            yield
            for i in range(warmup + runs):
                client.history.clear()
                if not colors(other):
                    raise RuntimeError("The other editor must have a nonempty token stream")
                start = time.perf_counter_ns()
                current = colors(path)
                duration = elapsed(start)
                if current != reference:
                    raise RuntimeError(f"Switching documents changed {name} classifications")
                if i >= warmup:
                    samples.append(duration)
                yield
            metrics[name] = summary(samples)
        client.stop()
        digest = hashlib.sha256(json.dumps(digests, sort_keys=True).encode()).hexdigest()
        return {"token_sha256": digest, "fixture_token_sha256": digests, "metrics": metrics}
    finally:
        client.kill()


if __name__ == "__main__":
    run_benchmarks(__doc__, benchmark, "token_sha256")
