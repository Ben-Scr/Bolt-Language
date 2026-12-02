"""Exercise string[] Main through the production Windows static AOT startup."""
import argparse
from pathlib import Path
import subprocess
import tempfile


SOURCE = """static class Program {
    public int Main(string[] args) {
        Print(args.Length);
        for (int i = 0; i < args.Length; i++) Print(args[i]);
        return 0;
    }
}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bolt", type=Path, required=True)
    parser.add_argument("--runtime-lib", type=Path, required=True)
    options = parser.parse_args()
    runtime = options.runtime_lib.resolve()
    if runtime.name.lower() == "boltaotruntimed.lib":
        print("The Windows static AOT linker requires a release CRT archive.")
        return 77
    bolt = options.bolt.resolve()
    if "LLVM: not available" in subprocess.check_output([bolt, "backends"], text=True):
        print("Windows static AOT requires the LLVM backend.")
        return 77

    with tempfile.TemporaryDirectory(prefix="bolt argv ") as directory:
        root = Path(directory)
        source, exe = root / "Program.bolt", root / "argv check.exe"
        source.write_text(SOURCE, encoding="utf-8")
        subprocess.run([bolt, "compile", source, "--release", "--backend", "llvm",
                        "--require-native", "--runtime-dir", runtime.parent, "-o", exe], check=True)
        assert not (root / "BoltRuntime.dll").exists()
        assert b"br_process_arguments" in exe.with_suffix(".exe.bolt.obj").read_bytes()

        def check(command, expected):
            output = subprocess.check_output(command, executable=exe, cwd=root)
            actual = output.decode("utf-8").splitlines()
            assert actual == [str(len(expected)), *expected], (command, expected, actual)

        for values in (
            [], [""], ["", "", "two words", "a\tb", ""], ["*", "?.bolt"],
            [r"a\b\c", "one\\", "ends in two\\\\", r'one\"two', r'three\\\"four', '"'],
            ["Grüße", "東京 😀", "e\u0301", "данные\\файл"],
            [f"file {i}" for i in range(32)] + ["界" * 1500],
        ):
            check([exe, *values], values)

        # CreateProcessW also allows spellings an argv-list launcher never emits.
        # These expectations capture CommandLineToArgvW's quote and argv[0] rules.
        for raw, expected in (
            ('app "a""b""c" tail', ['a"bc tail']),
            ('app a""""b', ['a"b']),
            ('"program name"suffix Z', ["suffix", "Z"]),
            ('  app x', ["app", "x"]),
            ('app "open ended', ["open ended"]),
        ):
            check(raw, expected)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
