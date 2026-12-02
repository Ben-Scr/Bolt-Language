#!/usr/bin/env python3
"""Verify and run a desktop Bolt SDK on its target host, outside the source tree."""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import zipfile


def main(expected_root=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    args = parser.parse_args()
    verifier = Path(__file__).resolve().parents[1] / "tools/verify_manifest.py"
    with tempfile.TemporaryDirectory(prefix="Bolt SDK smoke ") as directory:
        work = Path(directory)
        windows = sys.platform == "win32"
        if windows:
            with zipfile.ZipFile(args.archive) as archive:
                archive.extractall(work)
        else:
            # Use the Unix executable permissions recorded in the archive.
            subprocess.run(["unzip", "-q", args.archive.resolve(), "-d", work], check=True)
        roots = list(work.iterdir())
        if len(roots) != 1 or (expected_root and roots[0].name != expected_root):
            raise AssertionError(f"Unexpected SDK archive roots: {roots}")
        sdk = roots[0]
        subprocess.run([sys.executable, verifier, sdk, "--strict"], check=True)
        compiler = sdk / "bin" / ("bolt.exe" if windows else "bolt")
        # Exercise SDK discovery without inheriting development-tool overrides.
        if windows:
            system = Path(os.environ["SystemRoot"])
            env = {"SystemRoot": str(system), "WINDIR": str(system),
                   "PATH": os.pathsep.join(map(str, (sdk / "bin", system / "System32"))),
                   "TEMP": directory, "TMP": directory}
        else:
            env = {"HOME": directory, "TMPDIR": directory,
                   "PATH": str(sdk / "bin") + os.pathsep + os.defpath}

        def bolt(*arguments):
            result = subprocess.run([compiler, *arguments], cwd=work, env=env, text=True,
                                    capture_output=True, timeout=90)
            if result.returncode:
                raise RuntimeError(f"bolt {' '.join(arguments)} failed ({result.returncode})\n"
                                   f"{result.stdout}{result.stderr}")
            return result.stdout

        info = json.loads(bolt("version", "--json"))
        if not Path(info["executable"]).samefile(compiler) or not re.fullmatch(r"xxh64-[0-9a-f]{16}", info["buildId"]):
            raise AssertionError(f"Unexpected compiler identity: {info}")
        bolt("init", "Hello")
        bolt("check", "Hello")
        output = bolt("run", "Hello", "--release", "--require-native")
        if "Hello from Bolt!" not in output.splitlines():
            raise AssertionError(f"Unexpected output: {output}")
        print(f"PASS: extracted {info['buildId']} created, checked and ran a native Release project")
        if windows:
            installed = work / "installed SDK"
            subprocess.run([sdk / "setup.cmd", "-Prefix", installed, "-NoPath", "-SkipVSCode"],
                           cwd=work, check=True, timeout=120)
            compiler = installed / "bin/bolt.exe"
            env["PATH"] = os.pathsep.join(map(str, (compiler.parent, system / "System32")))
            assert Path(json.loads(bolt("version", "--json"))["executable"]).samefile(compiler)
            assert "Hello from Bolt!" in bolt("run", "Hello").splitlines()
            subprocess.run([sdk / "uninstall.cmd", "-Prefix", installed],
                           cwd=work, check=True, timeout=120)
            assert not compiler.exists()
            print("PASS: setup.cmd installed a working SDK and uninstall.cmd removed it")


if __name__ == "__main__":
    main()
