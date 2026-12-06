#!/usr/bin/env python3
"""Run the string-concat fixture with four distributions of UTF-8 fragment lengths."""
import argparse
import json
from pathlib import Path
import random
import shutil
import subprocess
import sys
import tempfile

PERFORMANCE = Path(__file__).resolve().parents[1] / "performance"
sys.path.insert(0, str(PERFORMANCE))
import suite

# Order of lengths is the order of the eight strings in the original fixture.
# Independent oracles select the byte from its source fragment using the lengths.
CASES = {
    # sizes, iterations, checksum with runtime-filled strings, checksum with literals
    "tiny": ([0, 1, 2, 3, 4, 5, 6, 7], 16_000_000, 885039630, 4187013184),
    "mixed": ([0, 4, 12, 18, 25, 16, 33, 11], 16_000_000, 2240045991, 238472867),
    "boundary": ([7, 9, 16, 31, 32, 63, 64, 65], 12_000_000, 3353487265, 1691014161),
    "large": ([70, 92, 115, 153, 257, 1074, 4096, 128], 6_000_000, 1072618297, 2726172620),
}
NAMES = '"assets", "main", "textures", "ui", "icon", "editor", "buttons", "line"'


def replace_one(text, old, new):
    if text.count(old) != 1:
        raise ValueError(f"expected exactly one {old!r} in the string-concat fixture")
    return text.replace(old, new)


def generate(extension, lengths, iterations, literals):
    text = (PERFORMANCE / "cases" / ("string-concat." + extension)).read_text()
    text = replace_one(text, "i < 500000;", f"i < {iterations};")
    if extension == "c":
        text = replace_one(text, '3 * (sizeof("textures") - 1) + 1', str(3 * max(lengths) + 2))
    if literals:
        strings = ['"' + chr(65 + i) * n + '"' for i, n in enumerate(lengths)]
        return replace_one(text, NAMES, ", ".join(strings))
    sizes = ", ".join(map(str, lengths))
    if extension == "bolt":
        return replace_one(text, f"string[] parts = [{NAMES}];", f"""int[] sizes = [{sizes}];
        string[] parts = new string[8];
        for (int i = 0; i < 8; i++) {{
            byte[] raw = new byte[sizes[i]];
            for (int j = 0; j < raw.Length; j++) raw[j] = (byte)(65 + ((3 * i + 11 * j) & 31));
            parts[i] = string.FromUtf8(raw);
        }}""")
    original = f"""static const char *const parts[] = {{{NAMES}}};
    size_t sizes[8];
    for (int i = 0; i < 8; ++i) sizes[i] = strlen(parts[i]);"""
    return replace_one(text, original, f"""size_t sizes[] = {{{sizes}}};
    char data[8][{max(lengths) + 1}];
    const char *parts[8];
    for (int i = 0; i < 8; i++) {{
        for (size_t j = 0; j < sizes[i]; j++) data[i][j] = (char)(65 + ((3 * (size_t)i + 11 * j) & 31));
        data[i][sizes[i]] = 0;
        parts[i] = data[i];
    }}""")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--before", required=True)
    parser.add_argument("--bolt", required=True)
    parser.add_argument("--clang", default="clang")
    parser.add_argument("--gcc", default="gcc")
    parser.add_argument("--literals", action="store_true", help="Use literal string table entries.")
    parser.add_argument("--cases", nargs="+", choices=CASES, default=list(CASES))
    parser.add_argument("--json", type=Path, required=True)
    args = parser.parse_args()
    commands = {}
    for name in ("before", "bolt", "clang", "gcc"):
        path = shutil.which(getattr(args, name))
        if not path:
            parser.error(f"{name} executable not found")
        commands[name] = Path(path).absolute()
    seed, warmup, runs = 442109, 2, 15
    report = {"host": suite.cpu_info(), "seed": seed, "warmup": warmup, "runs": runs,
              "inputs": "literal" if args.literals else "runtime-generated", "cases": {},
              "flags": {"c": ["-std=c11", "-O3", "-DNDEBUG", "-ffp-contract=off"],
                        "bolt": ["--release", "--backend", "llvm", "--require-native", "--rebuild"]},
              "toolchains": {name: {"sha256": suite.sha256_file(path),
                  "version": subprocess.check_output([path, "--version"], text=True).splitlines()[0]}
                  for name, path in commands.items()}}
    for name in args.cases:
        lengths, iterations, dynamic_sum, literal_sum = CASES[name]
        expected = str(literal_sum if args.literals else dynamic_sum)
        with tempfile.TemporaryDirectory(prefix="bolt-string-sizes-") as temp:
            folder = Path(temp)
            sources = {}
            for ext in ("bolt", "c"):
                source = folder / ("source." + ext)
                source.write_text(generate(ext, lengths, iterations, args.literals))
                sources[ext] = suite.sha256_file(source)
            times = {tool: [] for tool in commands}
            for tool, compiler in commands.items():
                if tool in ("before", "bolt"):
                    cmd = [compiler, "compile", "source.bolt", *report["flags"]["bolt"]]
                else:
                    cmd = [compiler, *report["flags"]["c"], "source.c"]
                subprocess.run([*cmd, "-o", tool], cwd=folder, check=True)
            rng = random.Random(seed)
            order_log = []
            for turn in range(-warmup, runs):
                order = list(commands)
                rng.shuffle(order)
                for tool in order:
                    duration = suite.checked_run(folder / tool, expected, 120)
                    if turn >= 0:
                        times[tool].append(duration)
                if turn >= 0:
                    order_log.append(order)
            profiles = {tool: dict(suite.describe(samples), executable_sha256=suite.sha256_file(folder / tool))
                        for tool, samples in times.items()}
            report["cases"][name] = {"lengths": lengths, "iterations": iterations, "expected_stdout": expected,
                "source_sha256": sources, "measurement_order": order_log, "profiles": profiles,
                "bolt_over_reference_ci95": {ref: suite.paired_median_interval(times[ref], times["bolt"], seed)
                                             for ref in ("before", "clang", "gcc")}}
            print(name, {tool: data["median_ms"] for tool, data in profiles.items()}, flush=True)
            args.json.write_text(json.dumps(report, indent=2) + "\n")


if __name__ == "__main__":
    main()
