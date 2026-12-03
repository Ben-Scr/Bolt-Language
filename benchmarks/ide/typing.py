#!/usr/bin/env python3
"""Time a pending dot and incomplete-buffer IDE requests over real Bolt LSP."""
import hashlib
import json
import time

from bolt import Client, elapsed, fixture, position, run_benchmarks, summary


def benchmark(executable, methods, warmup, runs, root):
    last = methods - 1
    valid = fixture(methods).replace(
        f"return widget.Add(input) + {last};",
        f"Widget copy = widget; return copy.Add(input) + {last};")
    path = root / "Program.bolt"
    path.write_text(valid, encoding="utf-8")
    uri = path.as_uri()
    document = {"textDocument": {"uri": uri}}
    start = position(valid, "= widget;", inner=len("= widget"))
    caret = dict(start, character=start["character"] + 1)
    digit = position(valid, "+ 0;", inner=2)
    edit_range = {"start": digit, "end": dict(digit, character=digit["character"] + 1)}
    version = 1
    client = Client(executable)
    metrics = {}
    try:
        def request(method, **params):
            response = client.request("textDocument/" + method, {**document, **params})
            if "error" in response:
                raise RuntimeError(f"{method}: {response['error']}")
            return response["result"]

        def measure(name, operation, validate):
            samples = []
            for i in range(warmup + runs):
                client.history.clear()
                before = time.perf_counter_ns()
                value = operation()
                duration = elapsed(before)
                if not validate(value):
                    raise RuntimeError(f"{name} returned unexpected data: {str(value)[:300]}")
                if i >= warmup:
                    samples.append(duration)
                yield
            metrics[name] = summary(samples)

        def has_members(result):
            return result is not None and {"Value", "Add"} <= {item["label"] for item in result["items"]}

        def has_diagnostic():
            diagnostic = client.latest("textDocument/publishDiagnostics", uri)
            return diagnostic["version"] == version and any(d["severity"] == 1 for d in diagnostic["diagnostics"])

        def change(span, text):
            nonlocal version
            version += 1
            client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": version},
                        "contentChanges": [{"range": span, "text": text}]})

        client.request("initialize", {"rootUri": root.as_uri(), "capabilities": {},
                                      "initializationOptions": {"boltCompactCompletions": True}})
        client.send("initialized", {})
        client.send("textDocument/didOpen", {"textDocument": {"uri": uri, "languageId": "bolt",
                                                              "version": version, "text": valid}})
        client.barrier()
        if client.latest("textDocument/publishDiagnostics", uri)["diagnostics"]:
            raise RuntimeError("The initial document must be valid")
        yield

        # The client has typed the dot; its didChange has not been submitted yet.
        yield from measure("pending_insert_dot",
                lambda: request("boltPendingCompletion", position=caret,
                                edit={"version": version, "start": start, "text": "."}), has_members)

        change({"start": start, "end": start}, ".")
        def colors():
            return request("semanticTokens/full")["data"]

        initial = colors()
        if not initial or len(initial) % 5 or not has_diagnostic():
            raise RuntimeError("Expected semantic colors and an error for the dangling dot")
        yield from measure("incomplete_member_completion", lambda: request("completion", position=caret), has_members)
        yield from measure("incomplete_semantic_tokens", colors, lambda data: data == initial)

        def edit_colors():
            # Alternate equal-width literals so the unfinished receiver persists and
            # its token positions stay comparable. Every sample checks a new version.
            change(edit_range, "1" if version % 2 == 0 else "0")
            return colors()

        yield from measure("incomplete_edit_to_semantic_tokens", edit_colors,
                lambda data: data == initial and has_diagnostic())
        client.stop()
        return {"source_bytes_before_dot": len(valid.encode()), "token_count_after_dot": len(initial) // 5,
                "token_sha256_after_dot": hashlib.sha256(json.dumps(initial).encode()).hexdigest(),
                "metrics": metrics}
    finally:
        client.kill()


if __name__ == "__main__":
    run_benchmarks(__doc__, benchmark, "token_sha256_after_dot")
