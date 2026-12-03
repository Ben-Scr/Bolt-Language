"""Time prebuilt JSON writers using the in-process timers in encode.bolt and encode.c."""
import argparse
from datetime import datetime, timezone
from itertools import permutations
import json
from pathlib import Path
import statistics
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from run import cpu_info, run_cpu, sha256_file


def sample(program, case, count, size):
    output = subprocess.check_output([program, case, str(count)], timeout=60)
    ticks, total = map(int, output.splitlines())
    if ticks <= 0 or total != count * size:
        raise ValueError(f"{program} produced an invalid timing or byte count for {case}")
    return 100 * ticks / count


def benchmark(programs, case, fixture):
    expected = json.dumps(fixture, separators=(",", ":"), ensure_ascii=False).encode()
    size = len(expected)
    counts = {}
    for label, program in programs.items():
        wire = subprocess.check_output([program, case, "0"], timeout=60)
        if wire.splitlines() != [expected]:
            raise ValueError(f"{label} produced different JSON for {case}")
        count = 64
        while True:
            ns = sample(program, case, count, size)
            if count * ns >= 20_000_000:
                counts[label] = max(1, round(100_000_000 / ns))
                break
            count *= 4
    samples = {label: [] for label in programs}
    orders = list(permutations(programs))
    for i in range(-2, 12):
        for label in orders[i % len(orders)]:
            ns = sample(programs[label], case, counts[label], size)
            if i >= 0:
                samples[label].append(ns)
    medians = {label: statistics.median(values) for label, values in samples.items()}
    return dict(bytes=size, iterations_per_sample=counts, ns_per_document=samples,
                median_ns_per_document=medians, bolt_time_over_c_time=medians["Bolt"] / medians["C"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bolt", type=Path, required=True, help="compiled Bolt benchmark")
    parser.add_argument("--before", type=Path, help="same benchmark compiled with the previous SDK")
    parser.add_argument("--c", type=Path, required=True, help="compiled yyjson benchmark")
    parser.add_argument("--cpu", type=int)
    parser.add_argument("--json", type=Path, required=True)
    args = parser.parse_args()
    programs = {"Bolt": args.bolt.resolve(), "C": args.c.resolve()}
    if args.before:
        programs["Before"] = args.before.resolve()
    block = "abc-é😀0123456789" * 256
    fixtures = {
        "array": [i * 31 - 4096 for i in range(256)],
        "record": {"Active": True, "Id": 42, "Name": 'Ada "é😀"', "Scores": [-7, 0, 25, 1000]},
        "text": block + '"\\\0' + block,
    }
    report = dict(date_utc=datetime.now(timezone.utc).isoformat(), host=cpu_info(),
                  logical_cpu=args.cpu, warmups=2, measured_rounds=12,
                  measurement_order=list(permutations(programs)),
                  sha256={k: sha256_file(v) for k, v in programs.items()}, cases={})
    with run_cpu(args.cpu):
        for case, fixture in fixtures.items():
            result = benchmark(programs, case, fixture)
            report["cases"][case] = result
            print(case, result["median_ns_per_document"], flush=True)
    args.json.parent.mkdir(parents=True, exist_ok=True)
    args.json.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
