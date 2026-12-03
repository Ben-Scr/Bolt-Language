import argparse
import ctypes
from datetime import datetime, timezone
from itertools import permutations
import json
from pathlib import Path
import random
from statistics import median
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from run import cpu_info, run_cpu, sha256_file


def measure(program, count, size):
    with subprocess.Popen(
        [program, "text", str(count)],
        stdout=subprocess.PIPE,
        creationflags=subprocess.ABOVE_NORMAL_PRIORITY_CLASS,
    ) as process:
        output, _ = process.communicate(timeout=90)
        if process.returncode:
            raise RuntimeError(f"{program} exited with {process.returncode}")
        cycles = ctypes.c_ulonglong()
        if not ctypes.windll.kernel32.QueryProcessCycleTime(
            ctypes.c_void_p(int(process._handle)), ctypes.byref(cycles)
        ):
            raise ctypes.WinError()
    ticks, total = map(int, output.split())
    if total != count * size or ticks <= 0:
        raise ValueError(f"{program} produced an invalid sample")
    return {"ns": ticks * 100 / count, "cycles": cycles.value / count}


def paired_interval(ratios):
    rng = random.Random(8201)
    draws = sorted(median(rng.choices(ratios, k=len(ratios))) for _ in range(6000))
    return {"median_ratio": median(ratios), "bootstrap_95": [draws[149], draws[5849]]}


def main():
    parser = argparse.ArgumentParser(
        description="Interleave Windows x64 escaped-string comparisons on one logical CPU."
    )
    parser.add_argument("--historical", type=Path, required=True)
    parser.add_argument("--previous", type=Path, required=True)
    parser.add_argument("--updated", type=Path)
    parser.add_argument("--cpu", type=int, default=10)
    parser.add_argument("--rounds", type=int, default=96)
    parser.add_argument("--count", type=int, default=8000)
    parser.add_argument("--json", type=Path, required=True)
    args = parser.parse_args()
    programs = {
        "historical": args.historical.resolve(),
        "previous": args.previous.resolve(),
    }
    if args.updated:
        programs["updated"] = args.updated.resolve()
    orders = list(permutations(programs))
    if args.rounds <= 0 or args.rounds % len(orders) or args.count <= 0:
        parser.error(
            "Use a positive sample count and complete blocks of measurement orders"
        )
    rng = random.Random(4731)
    block = "abc-é😀0123456789" * 256
    wire = json.dumps(block + '"\\\0' + block, ensure_ascii=False).encode()
    report = dict(
        date_utc=datetime.now(timezone.utc).isoformat(),
        host=cpu_info(),
        cpu=args.cpu,
        documents_per_sample=args.count,
        bytes=len(wire),
        warmup_rounds=2,
        sha256={k: sha256_file(p) for k, p in programs.items()},
        rounds=[],
    )
    with run_cpu(args.cpu):
        for exe in programs.values():
            if subprocess.check_output([exe, "text", "0"]).splitlines() != [wire]:
                raise ValueError(f"{exe} produced a different document")
        for order in [tuple(programs), tuple(reversed(programs))]:
            for label in order:
                measure(programs[label], args.count, len(wire))
        for _ in range(args.rounds // len(orders)):
            rng.shuffle(orders)
            for order in orders:
                report["rounds"].append(
                    {
                        label: measure(programs[label], args.count, len(wire))
                        for label in order
                    }
                )
    report["paired"] = {}
    for i, label in enumerate(programs):
        for ref in list(programs)[:i]:
            comparison = {}
            for metric in ("ns", "cycles"):
                ratios = [r[label][metric] / r[ref][metric] for r in report["rounds"]]
                comparison[metric] = paired_interval(ratios)
            report["paired"][f"{label}/{ref}"] = comparison
    print(report["paired"], flush=True)
    args.json.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
