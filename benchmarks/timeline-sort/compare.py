"""Compare three stable sorts on the existing Bolt event-timeline workload."""
import argparse
import hashlib
import itertools
import json
import os
from pathlib import Path
import platform
import random
import statistics
import struct
import subprocess
import sys
import tempfile
import textwrap
import time

HERE = Path(__file__).resolve().parent
HOLDOUT = HERE.parent / "script-holdout"
sys.path.insert(0, str(HOLDOUT))
from cases import timeline

LABELS = ("merge", "counting", "radix")
PHASES = ("read", "prepare", "sort", "encode", "write")
FLAGS = ["--release", "--backend", "llvm", "--require-native"]


def sources():
    original = (HOLDOUT / "references/timeline-merge.bolt").read_text()
    before, rest = original.split("        int pass = 0;")
    _, after = rest.split("        byte[] report")
    yield "merge", original
    sort = textwrap.indent((HERE / "counting.bolt").read_text(), "        ")
    packing = after.replace("if (pass % 2 == 0) id = order[i];\n            else id = scratch[i];",
                            "id = order[i];")
    assert packing != after
    yield "counting", before + sort + "\n        byte[] report" + packing
    yield "radix", (HOLDOUT / "timeline/Program.bolt").read_text()


def instrument(label, source):
    markers = ["byte[] data =", "int length =", "int pass = 0;" if label == "merge" else
               ("int[] offsets =" if label == "counting" else "int[] low ="), "byte[] report =", "File.WriteAllBytes("]
    lines = ["import System.Diagnostics"]
    for line in source.splitlines():
        for i, marker in enumerate(markers):
            if line.strip().startswith(marker):
                lines.append("        Stopwatch watch; watch.Start();" if i == 0 else
                             f"        long t{i} = watch.ElapsedTicks;")
        lines.append(line)
        if line.strip().startswith(markers[-1]):
            lines.append("        long t5 = watch.ElapsedTicks;")
            lines.append("        Print(t1);")
            lines.extend(f"        Print(t{i} - t{i-1});" for i in range(2, 6))
    return "\n".join(lines) + "\n"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def compiler_files(bolt):
    paths = [bolt]
    for path in bolt.parent.iterdir():
        if path.is_file() and (path.suffix.lower() == ".dll" or path.name.startswith(
                ("BoltCore", "BoltRuntime", "BoltAotRuntime", "libBoltRuntime", "libBoltAotRuntime"))):
            paths.append(path)
    for var in ("BOLT_LLVM_LIBRARY", "BOLT_LINKER"):
        if os.environ.get(var):
            paths.append(Path(os.environ[var]))
    return {p.name: digest(p) for p in paths}


def benchmark_batches(programs, root, data, rounds, rng):
    jobs = 8
    folder = root / "batch"
    folder.mkdir()
    all_args, outputs = [], []
    for i in range(jobs):
        # Rotate whole records to give each file a distinct verified result.
        tape = data[2*i:] + data[:2*i]
        times = [t[0] for t in struct.iter_unpack("<H", tape)]
        expected = b"".join(struct.pack("<H", j) for j in sorted(range(len(times)), key=times.__getitem__))
        infile, outfile = f"input {i}.bin", f"result {i}.bin"
        (folder / infile).write_bytes(tape)
        outputs.append((folder / outfile, expected))
        all_args.extend([infile, outfile])
    # Check the legacy filenames and both argument forms before timing them.
    exe = programs["radix"]
    (folder / "input.bin").write_bytes(data)
    subprocess.run([exe], cwd=folder, check=True)
    legacy = (folder / "result.bin").read_bytes()
    singles = []
    for i, (path, expected) in enumerate(outputs):
        subprocess.run([exe, *all_args[2*i:2*i+2]], cwd=folder, check=True)
        singles.append(path.read_bytes())
        assert singles[-1] == expected
        path.unlink()
    assert singles[0] == legacy
    invalid = subprocess.run([exe, *all_args[:3]], cwd=folder, capture_output=True)
    assert invalid.returncode == 2 and b"Usage:" in invalid.stdout + invalid.stderr
    assert not outputs[0][0].exists()
    subprocess.run([exe, *all_args], cwd=folder, check=True)
    assert [path.read_bytes() for path, _ in outputs] == singles
    # Rotate all three scenarios through every position within each block.
    # The merge individual/batch control also retains the original launch comparison.
    samples = []
    orders = list(itertools.permutations(("individual", "batch", "radix_batch")))
    for block in range(1 + rounds // len(orders)):
        rng.shuffle(orders)
        for order in orders:
            row = {}
            for label in order:
                for path, _ in outputs:
                    path.unlink(missing_ok=True)
                calls = [all_args[n:n+2] for n in range(0, 2*jobs, 2)] if label == "individual" else [all_args]
                exe = programs["radix" if label == "radix_batch" else "merge"]
                start = time.perf_counter_ns()
                for args in calls:
                    subprocess.run([exe, *args], cwd=folder, check=True, stdout=subprocess.DEVNULL)
                row[label] = (time.perf_counter_ns() - start) / 1e6
                assert all(path.read_bytes() == expected for path, expected in outputs)
            if block:
                samples.append({"order": order, "ms": row})
    return {"jobs": jobs, "warmup_rounds": len(orders), "samples": samples,
            "median_ms": {k: statistics.median(r["ms"][k] for r in samples) for k in orders[0]},
            "faster_rounds": sum(r["ms"]["batch"] < r["ms"]["individual"] for r in samples),
            "radix_faster_than_merge_batch": sum(r["ms"]["radix_batch"] < r["ms"]["batch"] for r in samples)}


def verify_parity(programs, root):
    # Duplicate every key of a shuffled half-range to exercise all index bits and
    # both bytes of the timestamps. The final index is 65535.
    keys = list(range(0, 65536, 2)) * 2
    random.Random(4271).shuffle(keys)
    cases = [[], [65535], [257] * 513, [65535, 255, 0, 256, 255, 65535, 0], keys]
    directory = root / "parity"
    directory.mkdir()
    paths = []
    expected = []
    for i, stamps in enumerate(cases):
        source = directory / f"case {i}.bin"
        output = directory / f"sorted {i}.bin"
        source.write_bytes(b"".join(struct.pack("<H", t) for t in stamps))
        order = sorted(range(len(stamps)), key=stamps.__getitem__)
        expected.append(b"".join(struct.pack("<H", idx) for idx in order))
        paths.extend([source, output])
    for batch in (False, True):
        results = []
        for label in ("merge", "radix"):
            for path in paths[1::2]:
                path.unlink(missing_ok=True)
            calls = [paths] if batch else [paths[i:i+2] for i in range(0, len(paths), 2)]
            for args in calls:
                subprocess.run([programs[label], *args], cwd=directory, check=True)
            results.append([path.read_bytes() for path in paths[1::2]])
        assert results[0] == results[1] == expected, ("batch" if batch else "single-file")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bolt", type=Path, required=True)
    parser.add_argument("--rounds", type=int, default=36, help="Multiple of six per measurement type")
    parser.add_argument("--seed", type=int, default=12024)
    parser.add_argument("--json", type=Path, required=True)
    args = parser.parse_args()
    if args.rounds < 6 or args.rounds % 6:
        parser.error("--rounds must be a positive multiple of six")
    bolt = args.bolt.resolve()
    rng = random.Random(args.seed)
    run = subprocess.run
    report = {"compiler": json.loads(subprocess.check_output([bolt, "version", "--json"])),
              "tool_sha256": compiler_files(bolt),
              "flags": FLAGS, "os": platform.platform(), "cpu": platform.processor(),
              "seed": args.seed, "rounds": args.rounds, "warmup_rounds": 6,
              "source_sha256": {}, "binary_sha256": {}, "measurements": {}}
    data, answers = timeline(False)
    reference = json.loads((HOLDOUT / "manifest.json").read_text())["timeline"]["full"]
    assert hashlib.sha256(data).hexdigest() == reference["input_sha256"]
    assert hashlib.sha256(answers[0]).hexdigest() == reference["output_sha256"][0]
    report["input_sha256"] = reference["input_sha256"]
    report["output_sha256"] = reference["output_sha256"][0]
    with tempfile.TemporaryDirectory(prefix="bolt-timeline-") as directory:
        root = Path(directory)
        inp, out = root / "input.bin", root / "result.bin"
        small, small_answers = timeline(True)
        edge = [65535, 32768, 0, 256, 255, 0, 65535, 32767, 256]
        pack = lambda values: b"".join(struct.pack("<H", v) for v in values)
        edge_expected = pack(sorted(range(len(edge)), key=edge.__getitem__))
        for mode in ("end_to_end", "phases"):
            programs = {}
            for label, src in sources():
                folder = root / mode / label
                folder.mkdir(parents=True)
                program = folder / ("program.exe" if os.name == "nt" else "program")
                file = folder / "Program.bolt"
                file.write_bytes((instrument(label, src) if mode == "phases" else src).encode())
                run([bolt, "compile", file, *FLAGS, "-o", program], cwd=folder, check=True, capture_output=False)
                report["source_sha256"][f"{mode}/{label}"] = digest(file)
                report["binary_sha256"][f"{mode}/{label}"] = digest(program)
                programs[label] = program
                for tape, expected in ((b"", b""), (small, small_answers[0]), (pack(edge), edge_expected)):
                    inp.write_bytes(tape)
                    out.unlink(missing_ok=True)
                    run([program], cwd=root, check=True, capture_output=True)
                    assert out.read_bytes() == expected, label
            inp.write_bytes(data)
            samples = []
            orders = list(itertools.permutations(LABELS))
            for block in range(1 + args.rounds // len(orders)):
                rng.shuffle(orders)
                for order in orders:
                    row = {}
                    for label in order:
                        out.unlink(missing_ok=True)
                        start = time.perf_counter_ns()
                        result = run([programs[label]], cwd=root, check=True,
                                     stdout=subprocess.PIPE if mode == "phases" else subprocess.DEVNULL)
                        wall_ms = (time.perf_counter_ns() - start) / 1e6
                        assert out.read_bytes() == answers[0], label
                        if mode == "end_to_end":
                            row[label] = wall_ms
                        else:
                            ticks = [int(x) for x in result.stdout.splitlines()]
                            assert len(ticks) == len(PHASES)
                            row[label] = dict(zip(PHASES, (x / 10000 for x in ticks)))
                    if block:
                        samples.append({"order": order, "ms": row})
            report["measurements"][mode] = samples
            if mode == "end_to_end":
                uninstrumented = programs
                verify_parity(uninstrumented, root)
        report["batch_control"] = benchmark_batches(uninstrumented, root, data, args.rounds, rng)

    median = statistics.median
    wall = [r["ms"] for r in report["measurements"]["end_to_end"]]
    phases = [r["ms"] for r in report["measurements"]["phases"]]
    report["median_ms"] = {
        label: {"end_to_end": median(r[label] for r in wall),
                **{p: median(r[label][p] for r in phases) for p in PHASES}} for label in LABELS}
    report["paired_vs_merge"] = {
        label: {"median_ms_saved": median(r["merge"] - r[label] for r in wall),
                "faster_rounds": sum(r[label] < r["merge"] for r in wall)} for label in LABELS[1:]}
    if report["tool_sha256"] != compiler_files(bolt):
        raise RuntimeError("The compiler or its support files changed during measurement")
    args.json.write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report["median_ms"], indent=2), report["paired_vs_merge"])
    print("Eight-file runs:", report["batch_control"]["median_ms"])


if __name__ == "__main__":
    main()
