"""Verify the opt-in override diagnostic, its source range, and unchanged dispatch."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bolt", required=True, type=Path)
    bolt = parser.parse_args().bolt.resolve()
    flag = "--warn-missing-override"

    with tempfile.TemporaryDirectory(prefix="bolt-override-") as directory:
        root = Path(directory)

        def run(*args, expected=0):
            result = subprocess.run([bolt, *args], cwd=root, capture_output=True, text=True, timeout=60)
            assert result.returncode == expected, (args, result.stdout, result.stderr)
            return result

        for command, path in (("init", "src/Main.bolt"), ("new", "Program.bolt")):
            run(command, command)
            starter = (root / command / path).read_text(encoding="utf-8")
            assert "public void Main()" in starter and "public:" not in starter, starter
            run("check", command)

        project = root / "init"
        (project / "src/Base.bolt").write_text(
            "interface Named { int Name(); }\n"
            "interface Labelled { int Label() { return 7; } }\n"
            "class Base : Labelled { public: int Score() { return 1; } }\n"
            "class Middle : Base {}\n", encoding="utf-8")
        main_file = project / "src/Main.bolt"
        source = """class Child : Middle, Named {
    public int Score() { return 2; }
    public int Score(int n) { return n; }
    public int Name() { return 0; }
    public int Label() { return 3; }
}
class Explicit : Child { public override int Score() { return 4; } }
class Generic<T> : Base { public int Score() { return 5; } }
static class Program {
    static int Read(Base& value) { return value.Score(); }
    public void Main() {
        Child child; Generic<int> a; Generic<bool> b;
        Print(Read(child) + Read(a) + Read(b));
    }
}
"""
        main_file.write_text(source, encoding="utf-8")

        def diagnostics(*flags, expected=0):
            return json.loads(run("check", project, "--diagnostics", "json", *flags,
                                  expected=expected).stdout)["diagnostics"]

        assert diagnostics() == []
        warnings = diagnostics(flag)
        assert len(warnings) == 2, warnings
        assert all(w["code"] == "BLT2206" and w["severity"] == "warning" for w in warnings), warnings
        assert sorted(w["location"]["line"] for w in warnings) == [2, 8], warnings
        for warning in warnings:
            location = warning["location"]
            assert Path(location["file"]) == main_file
            assert source.splitlines()[location["line"] - 1][location["column"] - 1:].startswith("Score(")
            assert "'Base.Score'" in warning["message"]
            assert Path(warning["notes"][0]["location"]["file"]).name == "Base.bolt"
        assert run("check", project, flag, "--diagnostics", "msbuild").stderr.count("warning BLT2206:") == 2
        for flags, count in (((), 0), ((flag,), 2)):
            result = run("run", project, "--runtime", *flags)
            assert result.stdout.strip() == "12" and result.stderr.count("warning BLT2206") == count, result
        emitted = run("emit", project, "-o", root / "example.cpp", flag)
        assert emitted.stderr.count("warning BLT2206") == 2, emitted

        main_file.write_text(source.replace("override int Score()", "override int Typo()"), encoding="utf-8")
        problems = diagnostics(flag, expected=1)
        assert any(p["severity"] == "error" and "override" in p["message"] for p in problems), problems

        main_file.write_text(
            "abstract class Counter { public abstract int Next(); protected int Start() { return 0; } }\n"
            "class Step : Counter { public int Next() { return 1; } protected int Start() { return 1; } }\n"
            "static class Program { public void Main() {} }\n", encoding="utf-8")
        warnings = diagnostics(flag)
        assert len(warnings) == 2, warnings
        assert all(w["code"] == "BLT2206" for w in warnings), warnings
        assert {w["message"].split("'")[3] for w in warnings} == {"Counter.Start", "Counter.Next"}, warnings

        protected_source = """abstract class Counter {
    protected abstract int Next();
    public int Read() { return Next(); }
}
class Explicit : Counter { protected override int Next() { return 11; } }
class Implicit : Counter { protected int Next() { return 22; } }
class Inherited : Explicit {}
static class Program {
    static int Read(Counter& counter) { return counter.Read(); }
    public void Main() {
        Inherited first; Implicit second;
        Print(Read(first)); Print(Read(second));
    }
}
"""
        main_file.write_text(protected_source, encoding="utf-8")
        assert diagnostics() == []
        warnings = diagnostics(flag)
        assert len(warnings) == 1, warnings
        warning = warnings[0]
        assert (warning["code"], warning["severity"]) == ("BLT2206", "warning"), warning
        assert "'Implicit.Next' overrides 'Counter.Next'" in warning["message"], warning
        assert warning["location"]["line"] == 6 and warning["notes"][0]["location"]["line"] == 2, warning
        if "Fast: available" in run("backends").stdout:
            result = run("run", project, "--jit", "--backend", "fast", "--no-debug-info", flag)
            assert result.stdout.splitlines() == ["11", "22"], result
            assert result.stderr.count("warning BLT2206") == 1, result

        # A concrete descendant still needs a body. An interface with the same
        # signature also requires public access, even with an inherited body.
        for declaration, access in (
            ("class Missing : Counter {}", "protected"),
            ("interface NextValue { int Next(); } class Both : Explicit, NextValue {}", "public"),
        ):
            main_file.write_text(protected_source + declaration, encoding="utf-8")
            errors = diagnostics(expected=1)
            assert len(errors) == 1 and errors[0]["code"] == "BLT2201", errors
            assert f"must implement {access}" in errors[0]["message"], errors


if __name__ == "__main__":
    main()
