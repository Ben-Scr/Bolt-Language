"""Attribute warm single-file timeline latency on Windows using the shared QPC clock."""
import argparse
import ctypes
import json
import os
from pathlib import Path
import platform
import random
import statistics
import subprocess
import tempfile

from compare import FLAGS, HERE, HOLDOUT, compiler_files, digest, timeline


def marked(source):
    # Print only after the final timestamp. Clock.MonotonicTicks uses Windows
    # QueryPerformanceCounter, scaled to 100 ns from the same origin in both processes.
    clock = "Bolt.Runtime.Clock.MonotonicTicks()"
    first = 'Process("input.bin", "result.bin");'
    source = source.replace("void Process(string inputPath, string outputPath)",
                            "void Process(string inputPath, string outputPath, long entry)")
    source = source.replace(first, 'Process("input.bin", "result.bin", entry);')
    source = source.replace("Process(args[i], args[i + 1]);", "Process(args[i], args[i + 1], entry);")
    for signature in ("int Main(string[] args) {", "int Main() {"):
        source = source.replace(signature, signature + f"\n        long entry = {clock};")
    marks = [("byte[] data =", "readStart"), ("int length =", "readEnd"),
             ("int pass = 0;" if "void Merge(" in source else "int[] low =", "sortStart"),
             ("byte[] report =", "sortEnd"), ("File.WriteAllBytes(", "writeStart")]
    for anchor, name in marks:
        assert source.count(anchor) == 1, anchor
        source = source.replace(anchor, f"long {name} = {clock};\n        {anchor}")
    line = "File.WriteAllBytes(outputPath, report);"
    return source.replace(line, line + f"\n        long done = {clock};\n        " +
                          " ".join(f"Print({name});" for name in
                                   ("entry", "readStart", "readEnd", "sortStart", "sortEnd", "writeStart", "done")))


def balanced(labels, rounds, rng):
    # Every scenario occupies each position once per block.
    sequence = []
    while len(sequence) < rounds:
        order = list(labels)
        rng.shuffle(order)
        block = [order[i:] + order[:i] for i in range(len(order))]
        rng.shuffle(block)
        sequence.extend(block)
    return sequence[:rounds]


def profile(args):
    k32 = ctypes.WinDLL("kernel32", use_last_error=True)
    ticks = ctypes.c_longlong()
    if not k32.QueryPerformanceFrequency(ctypes.byref(ticks)):
        raise ctypes.WinError()
    frequency = ticks.value

    def now():
        if not k32.QueryPerformanceCounter(ctypes.byref(ticks)):
            raise ctypes.WinError()
        return ticks.value / frequency

    rng = random.Random(args.seed)
    bolt = args.bolt.resolve()
    radix = (HOLDOUT / "timeline/Program.bolt").read_text()
    merge = (HOLDOUT / "references/timeline-merge.bolt").read_text()
    fixed = radix.split("    int Main(string[] args)")[0] + '''
    int Main() {
        Process("input.bin", "result.bin");
        return 0;
    }
}
'''
    empty = "static class Program { public int Main(string[] args) { return args.Length; } }"
    programs = {"merge": merge, "radix": radix, "fixed": fixed, "empty": empty, "standalone": radix,
                "marked_merge": marked(merge), "marked_radix": marked(radix), "marked_fixed": marked(fixed)}
    data, answers = timeline(False)
    console_ids = (ctypes.c_ulong * 32)()
    report = {"compiler": json.loads(subprocess.check_output([bolt, "version", "--json"])),
              "tool_sha256": compiler_files(bolt), "os": platform.platform(), "cpu": platform.processor(),
              "parent_console_process_count": k32.GetConsoleProcessList(console_ids, len(console_ids)),
              "qpc_frequency": frequency, "seed": args.seed, "rounds": args.rounds, "flags": FLAGS,
              "builds": {}, "samples": {}, "summary_ms": {}}
    with tempfile.TemporaryDirectory(prefix="bolt-timeline-profile-") as directory:
        root = Path(directory)
        (root / "input.bin").write_bytes(data)
        report["input_sha256"] = digest(root / "input.bin")
        out = root / "result.bin"
        exes = {}
        probe_modes = {"legacy": "L", "crt": "W", "crt_shell": "S"}
        if args.cl:
            shim = HERE / "windows_argv_probe.cpp"
            obj = root / "argv.obj"
            subprocess.run([args.cl, "/nologo", "/c", "/O2", "/MT", f"/Fo{obj}", shim],
                           cwd=root, check=True)
            report["argv_probe"] = {"source_sha256": digest(shim), "cl_sha256": digest(args.cl),
                                    "object_sha256": digest(obj)}
            programs["argv_probe"] = radix
        for label, src in programs.items():
            folder = root / label
            folder.mkdir()
            file, exe = folder / "Program.bolt", folder / "timeline.exe"
            file.write_bytes(src.encode())
            extra = ["--no-runtime"] if label == "standalone" else []
            if label == "argv_probe":
                extra = ["--link-lib", str(obj)]
            subprocess.run([bolt, "compile", file, *FLAGS, *extra, "-o", exe], cwd=folder, check=True)
            exes[label] = exe
            report["builds"][label] = {"extra_flags": extra, "bytes": exe.stat().st_size,
                                       "source_sha256": digest(file), "exe_sha256": digest(exe)}

        if args.cl:
            env = dict(os.environ, BOLT_TIMELINE_ARGV_PROBE="?")
            status = subprocess.run([exes["argv_probe"]], cwd=root, env=env).returncode
            if status != 83:
                raise RuntimeError(f"Probe startup was not selected (exit {status})")
            # Check quoted paths, non-ASCII text and output parity before timing.
            name, result = "é timeline.bin", "sorted timeline.bin"
            (root/name).write_bytes(data)
            for mode in probe_modes.values():
                (root/result).unlink(missing_ok=True)
                env["BOLT_TIMELINE_ARGV_PROBE"] = mode
                subprocess.run([exes["argv_probe"], name, result], cwd=root, env=env, check=True)
                assert (root/result).read_bytes() == answers[0]

        def sample(label):
            probe = label.startswith("marked_")
            variant = "radix" if label in ("headless", "named") else label
            extra = ["input.bin", "result.bin"] if label == "named" else []
            flags = subprocess.CREATE_NO_WINDOW if label == "headless" else 0
            env = None
            if label.startswith("argv/"):
                _, mode, invocation = label.split("/")
                variant = "argv_probe"
                env = dict(os.environ, BOLT_TIMELINE_ARGV_PROBE=probe_modes[mode])
                extra = ["input.bin", "result.bin"] if invocation == "named" else []
            out.unlink(missing_ok=True)
            with (root / "marks").open("w+b") as trace:
                # Match compare.py's uninstrumented DEVNULL stdout and inherited
                # stdin/stderr. Popen return and child Main can overlap.
                dest = trace if probe else subprocess.DEVNULL
                start = now()
                with subprocess.Popen([exes[variant], *extra], cwd=root, stdout=dest,
                                      creationflags=flags, env=env) as child:
                    spawned = now()
                    status = child.wait()
                    finished = now()
                    clocks = [ctypes.c_uint64() for _ in range(4)]
                    if not k32.GetProcessTimes(ctypes.c_void_p(int(child._handle)),
                                               *(ctypes.byref(v) for v in clocks)):
                        raise ctypes.WinError(ctypes.get_last_error())
                if status:
                    raise RuntimeError(f"{label} exited with {status}")
                wall = (finished - start) * 1000
                life = (clocks[1].value - clocks[0].value) / 10000
                row = {"wall": wall, "popen": (spawned-start)*1000, "wait": (finished-spawned)*1000,
                       "os_lifetime": life, "outside_os_lifetime": wall-life,
                       "child_cpu": (clocks[2].value+clocks[3].value)/10000}
                if probe:
                    trace.seek(0)
                    marks = [int(s)/10000000 for s in trace.read().splitlines()]
                    stamps = [start, *marks, finished]
                    names = ["to_main", "dispatch", "read", "prepare", "sort", "encode", "write", "after_work"]
                    if len(stamps) != len(names)+1 or stamps != sorted(stamps):
                        raise ValueError(f"{label}: clock mismatch {stamps}")
                    row.update({name: (b-a)*1000 for name,a,b in zip(names,stamps,stamps[1:])})
                    row["main_work"] = (marks[-1]-marks[0])*1000
            if variant == "empty":
                assert not out.exists()
            elif out.read_bytes() != answers[0]:
                raise ValueError(f"{label}: incorrect timeline output")
            return row

        groups = {"launch": ["merge","radix","fixed","empty","standalone","headless","named"],
                  "phases": ["marked_merge","marked_radix","marked_fixed"]}
        if args.cl:
            groups["argv"] = [f"argv/{mode}/{call}" for mode in probe_modes for call in ("default","named")]
        for group, labels in groups.items():
            for order in balanced(labels, len(labels), rng):
                for label in order:
                    sample(label)
            samples = [{label: sample(label) for label in order} for order in balanced(labels, args.rounds, rng)]
            report["samples"][group] = samples
            for label in labels:
                report["summary_ms"][label] = {
                    key: {"median": statistics.median(r[label][key] for r in samples),
                          "p90": statistics.quantiles([r[label][key] for r in samples],
                                                      n=10, method="inclusive")[8]}
                    for key in samples[0][label]}
        if compiler_files(bolt) != report["tool_sha256"]:
            raise RuntimeError("Toolchain changed during profiling")
    args.json.write_text(json.dumps(report, indent=2) + "\n")
    for label, metrics in report["summary_ms"].items():
        print(label, {k: round(v["median"], 3) for k,v in metrics.items()})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bolt", required=True, type=Path)
    parser.add_argument("--json", required=True, type=Path)
    parser.add_argument("--cl", type=Path, help="MSVC x64 cl.exe to build the argument-startup experiment")
    parser.add_argument("--seed", type=int, default=12029)
    parser.add_argument("--rounds", type=int, default=42)
    args = parser.parse_args()
    if os.name != "nt" or args.rounds < 2:
        parser.error("Use Windows and at least two rounds")
    profile(args)
