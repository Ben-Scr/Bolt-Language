#!/usr/bin/env python3
"""Reproduce the Linux x86-64 comparisons from the round-six performance report."""

import argparse
import importlib.util
import json
import os
import random
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path
from types import SimpleNamespace


REPO = Path(__file__).resolve().parents[2]
PERFORMANCE = REPO / "benchmarks" / "performance"
RESULTS = REPO / "benchmarks" / "results"
METADATA = RESULTS / "native-c-linux-x64-2026-12-06-round6.json"
sys.path.insert(0, str(PERFORMANCE))
import suite

C_FLAGS = ["-std=c11", "-O3", "-DNDEBUG", "-ffp-contract=off"]
BOLT_FLAGS = ["--release", "--require-native", "--backend", "llvm", "--rebuild"]
BASE64_PROFILES = [
    ("scalar-c", "c", "base64-decode"),
    ("ssse3-c", "c", "base64-decode-ssse3"),
    ("ssse3-owned-c", "c", "base64-decode-ssse3-owned"),
    ("before-release", "before-release", "base64-decode"),
    ("release", "release", "base64-decode"),
]


def executable(name):
    return Path(shutil.which(name) or name).resolve(strict=True)


def measure(programs, expected, runs, seed, current):
    samples = {name: [] for name in programs}
    rng = random.Random(seed)
    orders = []
    for step in range(-2, runs):
        order = list(programs)
        rng.shuffle(order)
        for name in order:
            elapsed_ns = suite.checked_run(programs[name], expected, 120)
            if step >= 0:
                samples[name].append(elapsed_ns)
        if step >= 0:
            orders.append(order)

    profiles = {}
    for name, times in samples.items():
        profiles[name] = suite.describe(times)
        profiles[name]["executable_sha256"] = suite.sha256_file(programs[name])
    return {
        "expected_stdout": expected,
        "warmups": 2,
        "runs": runs,
        "seed": seed,
        "measurement_order": orders,
        "profiles": profiles,
        "current_over_reference_ci95": {
            name: suite.paired_median_interval(times, samples[current], seed)
            for name, times in samples.items()
            if name != current
        },
    }


def base64(work, args):
    options = SimpleNamespace(
        sustained=True,
        debug_backend="auto",
        cflag=["-ffp-contract=off"],
        boltflag=[],
        timeout=150,
        codegen_dir=None,
    )
    historical_sources = {}
    if args.kind == "base64-4":
        focus = json.loads(METADATA.read_text())["focus"]
        historical_sources = focus["base64_independent_four_profiles"]["generated_c_sources"]

    programs = {}
    source_hashes = {}
    for name, profile, case in BASE64_PROFILES:
        if historical_sources and name == "ssse3-owned-c":
            continue
        if name in historical_sources:
            folder = work / case / profile
            folder.mkdir(parents=True)
            source = folder / (case + ".c")
            source.write_text(historical_sources[name])
            programs[name] = folder / "program"
            subprocess.run(
                [args.clang, *C_FLAGS, source.name, "-o", "program"], cwd=folder, check=True
            )
            source_hashes[name] = suite.sha256_file(source)
        else:
            sdk = args.old_bolt if profile == "before-release" else args.new_bolt
            programs[name], build = suite.build(case, profile, args.clang, sdk, work, options)
            source_hashes[name] = build["source_sha256"]

    result = measure(programs, "411122998", runs=25, seed=442109, current="release")
    result["source_sha256"] = source_hashes
    return {args.kind: result}


def string_joins(work, args):
    path = RESULTS / "native-c-linux-x64-round5-string-sizes.py"
    spec = importlib.util.spec_from_file_location("sizes", path)
    sizes = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(sizes)
    compilers = {
        "before": args.old_bolt,
        "final": args.new_bolt,
        "clang": args.clang,
        "gcc": args.gcc,
    }
    results = {}
    for case in ("record", "large", "boundary", "mixed", "tiny"):
        folder = work / case
        folder.mkdir()
        if case == "record":
            expected = "3094497263"
            for ext in ("c", "bolt"):
                source = PERFORMANCE / "cases" / ("string-join-record." + ext)
                shutil.copyfile(source, folder / ("source." + ext))
        else:
            lengths, count, oracle, _ = sizes.CASES[case]
            expected = str(oracle)
            for ext in ("c", "bolt"):
                source = sizes.generate(ext, lengths, count, False)
                (folder / ("source." + ext)).write_text(source)

        programs = {}
        for name, compiler in compilers.items():
            if name in ("clang", "gcc"):
                command = [compiler, *C_FLAGS, "source.c"]
            else:
                command = [compiler, "compile", "source.bolt", *BOLT_FLAGS]
            subprocess.run([*command, "-o", name], cwd=folder, check=True)
            programs[name] = folder / name
        results[case] = measure(programs, expected, runs=15, seed=714239, current="final")
        results[case]["source_sha256"] = {
            ext: suite.sha256_file(folder / ("source." + ext)) for ext in ("c", "bolt")
        }
    return results


def suite_cases(work, args):
    metadata_key = "regular" if args.kind == "regular" else "regular_independent_rechecks"
    cases = json.loads(METADATA.read_text())[metadata_key]
    allowed_cpus = os.sched_getaffinity(0) if hasattr(os, "sched_getaffinity") else set()
    results = {}
    for case, sample in cases.items():
        # Reuse the recorded CPU when possible, respecting the caller's original affinity.
        if allowed_cpus:
            recorded = set(sample["cpu_affinity"])
            affinity = recorded if recorded and recorded <= allowed_cpus else allowed_cpus
            os.sched_setaffinity(0, affinity)
        output = work / (case + ".json")
        command = [
            sys.executable,
            PERFORMANCE / "suite.py",
            "--cases", case,
            "--before", args.old_bolt,
            "--bolt", args.new_bolt,
            "--cc", args.clang,
            "--cflag=-ffp-contract=off",
            "--warmup", str(sample["warmups"]),
            "--runs", str(sample["runs"]),
            "--seed", str(sample["seed"]),
            "--json", output,
        ]
        subprocess.run(command, check=True)
        results[case] = json.loads(output.read_text())["cases"][case]
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("kind", choices=("regular", "rechecks", "base64", "base64-4", "strings"))
    parser.add_argument("old_bolt", type=executable, help="previous SDK compiler")
    parser.add_argument("new_bolt", type=executable, help="current SDK compiler")
    parser.add_argument("clang", type=executable, help="Clang compiler")
    parser.add_argument("gcc", type=executable, help="GCC compiler for the string comparisons")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as temp:
        work = Path(temp)
        if args.kind in ("base64", "base64-4"):
            results = base64(work, args)
        elif args.kind == "strings":
            results = string_joins(work, args)
        else:
            results = suite_cases(work, args)

    out = Path("round6-" + args.kind + "-reproduction.json")
    out.write_text(json.dumps(results, indent=2) + "\n")
    print(out)


if __name__ == "__main__":
    main()
