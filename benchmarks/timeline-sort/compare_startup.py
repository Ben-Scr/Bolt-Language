"""Compare two production Windows AOT archives on single-file timeline launches."""
import argparse
import json
import os
from pathlib import Path
import platform
import random
from statistics import median
import subprocess
import tempfile
from time import perf_counter_ns

from compare import FLAGS, HOLDOUT, compiler_files, digest, timeline
from profile_single import balanced


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bolt", required=True, type=Path)
    for label in ("before", "after"):
        parser.add_argument("--" + label, required=True, type=Path, help="directory with BoltAotRuntime.lib")
    parser.add_argument("--json", required=True, type=Path)
    parser.add_argument("--rounds", default=42, type=int)
    parser.add_argument("--seeds", default=[12031, 12032], nargs="+", type=int)
    args = parser.parse_args()
    if os.name != "nt" or args.rounds < 2 or args.rounds % 2:
        parser.error("Use Windows and a positive even number of rounds")

    bolt = args.bolt.resolve()
    source = HOLDOUT / "timeline/Program.bolt"
    data, answers = timeline(False)
    versions = {"before": args.before.resolve(), "after": args.after.resolve()}
    modes = {"default": [], "explicit": ["input.bin", "result.bin"]}
    report = {"compiler": json.loads(subprocess.check_output([bolt, "version", "--json"])),
              "tool_sha256": compiler_files(bolt), "os": platform.platform(), "cpu": platform.processor(),
              "source_sha256": digest(source), "flags": FLAGS, "builds": {}, "runs": []}
    with tempfile.TemporaryDirectory(prefix="bolt-timeline-crt-") as directory:
        root = Path(directory)
        input_file, output = root / "input.bin", root / "result.bin"
        input_file.write_bytes(data)
        report["input_sha256"] = digest(input_file)
        exes = {}
        for label, runtime in versions.items():
            folder = root / label
            folder.mkdir()
            exe = folder / "timeline.exe"
            subprocess.run([bolt, "compile", source, *FLAGS, "--runtime-dir", runtime, "-o", exe],
                           cwd=folder, check=True)
            obj = exe.with_suffix(".exe.bolt.obj")
            if (folder / "BoltRuntime.dll").exists() or b"br_process_arguments" not in obj.read_bytes():
                raise RuntimeError(f"{label} did not build the static AOT argument startup")
            report["builds"][label] = {"archive_sha256": digest(runtime / "BoltAotRuntime.lib"),
                                       "object_sha256": digest(obj), "exe_sha256": digest(exe)}
            exes[label] = exe
        if report["builds"]["before"]["object_sha256"] != report["builds"]["after"]["object_sha256"]:
            raise RuntimeError("The generated timeline objects differ")

        def sample(label, mode):
            output.unlink(missing_ok=True)
            command = [exes[label], *modes[mode]]
            start = perf_counter_ns()
            subprocess.run(command, cwd=root, stdout=subprocess.DEVNULL, check=True)
            elapsed = (perf_counter_ns() - start) / 1e6
            if output.read_bytes() != answers[0]:
                raise RuntimeError(f"{label}/{mode} produced incorrect timeline bytes")
            return elapsed

        for seed in args.seeds:
            rng = random.Random(seed)
            for mode in modes:
                for order in balanced(versions, 2, rng):
                    for label in order:
                        sample(label, mode)
            orders = {mode: balanced(versions, args.rounds, rng) for mode in modes}
            samples = []
            for i, mode_order in enumerate(balanced(modes, args.rounds, rng)):
                samples.append({mode: {label: sample(label, mode) for label in orders[mode][i]}
                                for mode in mode_order})
            summary = {}
            for mode in modes:
                pairs = [row[mode] for row in samples]
                savings = [pair["before"] - pair["after"] for pair in pairs]
                summary[mode] = {label: median(pair[label] for pair in pairs) for label in versions}
                summary[mode].update(paired_saving=median(savings), faster=sum(x > 0 for x in savings))
            report["runs"].append({"seed": seed, "summary_ms": summary, "samples_ms": samples})
            print(seed, summary, flush=True)
        report["output_sha256"] = digest(output)
    args.json.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
