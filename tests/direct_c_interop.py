"""Build a C archive once, then compile and run its Bolt-only consumer."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


FIXTURE = Path(__file__).parent / "fixtures" / "c-interop"


def build_archive(cc, ar, directory):
    source = FIXTURE.resolve() / "library.c"
    if cc.name.lower() in {"cl.exe", "clang-cl.exe"}:
        subprocess.run([cc, "/nologo", "/TC", "/GS-", "/Zl", "/c", source], cwd=directory, check=True)
        subprocess.run([ar, "/nologo", "/out:fixture.lib", "library.obj"], cwd=directory, check=True)
        return directory / "fixture.lib"
    subprocess.run([cc, "-x", "c", "-fPIC", "-c", source, "-o", "library.o"], cwd=directory, check=True)
    subprocess.run([ar, "rcs", "libfixture.a", "library.o"], cwd=directory, check=True)
    return directory / "libfixture.a"


def verify(bolt, cc, ar):
    sdk = bolt.parent
    portable = os.name == "nt" and (sdk / "lld-link.exe").is_file() and (sdk / "windows-libs").is_dir()
    env = os.environ.copy()
    if portable:
        # Reproduce the environment of the SDK consumer independently of the
        # developer environment used to build the fixture.
        env = {k: os.environ[k] for k in ("SystemRoot", "TEMP", "TMP", "ComSpec") if k in os.environ}
        env["PATH"] = os.pathsep.join(map(str, (sdk, Path(env["SystemRoot"]) / "System32")))
    with tempfile.TemporaryDirectory() as work:
        app = Path(work)
        with tempfile.TemporaryDirectory() as producer:
            archive = Path(shutil.copy2(build_archive(cc, ar, Path(producer)), app))
        source = Path(shutil.copy2(FIXTURE / "Program.bolt", app))
        backends = subprocess.check_output([bolt, "backends"], cwd=app, env=env, text=True)
        modes = []
        if "Fast: available" in backends:
            modes.append(("fast", ["--backend", "fast", "--require-native"]))
        if "LLVM: not available" not in backends:
            modes.extend([("auto", ["--release"]), ("standalone", ["--release", "--require-native", "--no-runtime"])])
        if portable:
            assert any(name == "standalone" for name, _ in modes), backends
        if not modes:
            print("SKIP no direct backend available")
            return
        for name, flags in modes:
            dest = app / name
            dest.mkdir()
            binary = dest / ("probe.exe" if os.name == "nt" else "probe")
            result = subprocess.run([bolt, "compile", "Program.bolt", *flags, "--link-lib", archive,
                                     "--verbose", "-o", binary], cwd=app, env=env, capture_output=True, text=True)
            log = result.stdout + result.stderr
            assert result.returncode == 0 and ("(LLVM " in log or "(Bolt Fast " in log), log
            if portable:
                assert (sdk / "lld-link.exe").as_posix().lower() in log.lower(), log
            if name == "standalone":
                assert not any("boltruntime" in f.name.lower() for f in dest.iterdir())
                isolated = app / "isolated"
                isolated.mkdir()
                binary = Path(shutil.copy2(binary, isolated))
            run_env = env.copy()
            if portable and name == "standalone":
                run_env["PATH"] = str(Path(env["SystemRoot"]) / "System32")
            subprocess.run([binary], cwd=binary.parent, env=run_env, check=True, timeout=30)
            print(f"PASS {name} C archive interop")
        # Also exercise a project's default backend with a native dependency.
        (app / "src").mkdir()
        source.rename(app / "src" / source.name)
        (app / "bolt.proj").write_text(
            'format=1\n[project]\nname="Consumer"\nkind="executable"\n'
            f'[native]\nlibrary_dirs=["."]\nlibraries=["{archive.name}"]\n')
        project = subprocess.run([bolt, "run", ".", "--verbose"], cwd=app, env=env, text=True, capture_output=True)
        log = project.stdout + project.stderr
        assert project.returncode == 0 and ("(LLVM " in log or "(Bolt Fast " in log), log
        print("PASS project manifest C archive interop")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("bolt", "cc", "ar"):
        parser.add_argument("--" + arg, type=Path, required=True)
    args = parser.parse_args()
    verify(args.bolt.resolve(), args.cc, args.ar)
