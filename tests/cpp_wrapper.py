"""Verify an opaque C++ object lifecycle using prebuilt wrapper files."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


CONSUMER = Path(__file__).resolve().parents[1] / "examples/CppWrapper/consumer"


def run(command, cwd, env):
    result = subprocess.run(command, cwd=cwd, env=env, text=True, capture_output=True, timeout=60)
    if result.returncode:
        raise AssertionError(f"{command} exited {result.returncode}\n{result.stdout}{result.stderr}")
    return result


def verify(bolt, library, runtime):
    sdk = bolt.parent
    env = os.environ.copy()
    portable = os.name == "nt" and (sdk / "lld-link.exe").is_file() and (sdk / "windows-libs").is_dir()
    if portable:
        env = {k: os.environ[k] for k in ("SystemRoot", "WINDIR", "TEMP", "TMP", "ComSpec") if k in os.environ}
        env["PATH"] = os.pathsep.join(map(str, (sdk, Path(env["SystemRoot"]) / "System32")))

    with tempfile.TemporaryDirectory() as work:
        root = Path(work)
        project = root / "consumer"
        shutil.copytree(CONSUMER, project)
        native = project / "native"
        native.mkdir()
        for artifact in {library, runtime}:
            shutil.copy2(artifact, native)

        backends = run([bolt, "backends"], project, env).stdout
        modes = []
        if "Fast: available" in backends:
            modes.append(("fast", ["--backend", "fast", "--no-debug-info"]))
        if "LLVM: not available" not in backends:
            modes.append(("standalone", ["--release", "--no-runtime"]))
        if portable:
            assert any(name == "standalone" for name, flags in modes), backends
        if not modes:
            print("SKIP no direct backend available")
            return

        for name, flags in modes:
            output = root / name / ("CounterApp.exe" if os.name == "nt" else "CounterApp")
            cmd = [bolt, "run", ".", "--require-native", "-o", output]
            saved_flags = [flag for flag in flags if flag != "--no-debug-info"]
            runs = (("fresh", [*flags, "--verbose"]), ("cached", flags), ("saved", [*saved_flags, "--no-compile"]))
            for stage, options in runs:
                result = run([*cmd, *options], project, env)
                assert "42" in result.stdout.splitlines(), result
                if stage == "cached":
                    assert "Up to date" in result.stdout, result
                if portable and stage == "fresh":
                    assert (sdk / "lld-link.exe").as_posix().lower() in result.stderr.lower(), result.stderr
            print(f"PASS {name} created, called and destroyed the C++ object on fresh, cached and saved runs")

            if name == "standalone":
                deploy = root / "deployment"
                deploy.mkdir()
                binary = Path(shutil.copy2(output, deploy))
                shutil.copy2(runtime, deploy)
                run_env = env.copy()
                if os.name == "nt":
                    run_env["PATH"] = str(Path(os.environ["SystemRoot"]) / "System32")
                result = run([binary], deploy, run_env)
                assert result.stdout.splitlines() == ["42"], result
                print("PASS deployed executable and wrapper run together")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("bolt", "library", "runtime"):
        parser.add_argument("--" + arg, type=Path, required=True)
    args = parser.parse_args()
    verify(args.bolt.resolve(), args.library.resolve(), args.runtime.resolve())
