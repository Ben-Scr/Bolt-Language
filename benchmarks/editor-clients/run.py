#!/usr/bin/env python3
"""Time the editor clients on one fixed Bolt compiler. Requires Node and JDK 21+."""
import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import platform
import statistics
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def command(*args):
    return subprocess.check_output(args, encoding="utf-8").strip()


def summarize(runs):
    result = {}
    for row in runs:
        group = result.setdefault(row["name"], {
            "utf16": row["utf16"], "tokens": row.get("tokens"), "runs_ms": [],
        })
        if group["utf16"] != row["utf16"] or group["tokens"] != row.get("tokens"):
            raise ValueError(f'Input or result size changed for {row["name"]}')
        group["runs_ms"].append(row["rawMs"])
    for workload in result.values():
        samples = sorted(t for run in workload["runs_ms"] for t in run)
        workload.update(samples=len(samples), median_ms=statistics.median(samples),
                        p95_ms=samples[math.ceil(0.95 * len(samples)) - 1])
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bolt", required=True, type=Path)
    parser.add_argument("--baseline-tree", type=Path, help="Pre-change source tree containing both editor clients")
    parser.add_argument("--rounds", type=int, default=3)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    if args.rounds < 1:
        parser.error("--rounds must be positive")
    compiler = args.bolt.resolve(strict=True)
    trees = {"before": args.baseline_tree.resolve()} if args.baseline_tree else {}
    trees["after"] = ROOT
    results = {label: [] for label in trees}
    report = {
        "platform": platform.platform(), "cpu": platform.processor(),
        "node": command("node", "--version"), "jdk": command("javac", "-version"),
        "compiler_sha256": hashlib.sha256(compiler.read_bytes()).hexdigest(),
        "rounds": args.rounds, "units": "milliseconds",
    }
    with tempfile.TemporaryDirectory(prefix="bolt-editor-clients-") as directory:
        classpaths = {}
        for label, tree in trees.items():
            src = tree / "editors/intellij/src/main"
            classes = Path(directory) / label
            classes.mkdir()
            subprocess.run(["javac", "--release", "21", "-encoding", "UTF-8", "-d", classes,
                            *sorted((src / "java/dev/bolt/idea/core").glob("*.java")),
                            HERE / "IntelliJCompletion.java"], check=True)
            classpaths[label] = os.pathsep.join(map(str, (classes, src / "resources")))
        for turn in range(args.rounds):
            for label in reversed(trees) if turn % 2 else trees:
                palette = trees[label] / "editors/vscode/src/editor-palette.cjs"
                lines = command("node", HERE / "palette.cjs", palette, "--samples")
                results[label].extend(json.loads(line) for line in lines.splitlines())
                java = command("java", "-cp", classpaths[label], "IntelliJCompletion", compiler)
                results[label].append(json.loads(java))
    if hashlib.sha256(compiler.read_bytes()).hexdigest() != report["compiler_sha256"]:
        raise ValueError("Compiler changed during the benchmark")
    report["clients"] = {label: summarize(runs) for label, runs in results.items()}
    args.output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    for label, clients in report["clients"].items():
        for name, row in clients.items():
            print(f'{label} {name}: median {row["median_ms"]:.4f} ms, p95 {row["p95_ms"]:.4f} ms')


if __name__ == "__main__":
    main()
