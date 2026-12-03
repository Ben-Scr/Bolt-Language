"""Exercise Git resolution, native project tests and lock replay without a network service."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def run(directory, *args, success=True):
    env = os.environ.copy()
    for role in ("AUTHOR", "COMMITTER"):
        env.setdefault(f"GIT_{role}_NAME", "Bolt test fixture")
        env.setdefault(f"GIT_{role}_EMAIL", "fixture@example.invalid")
    result = subprocess.run(args, cwd=directory, env=env, text=True, encoding="utf-8",
                            errors="replace", capture_output=True, timeout=180)
    if (result.returncode == 0) != success:
        raise AssertionError(f"{args}\n{result.stdout}\n{result.stderr}")
    return result.stdout.strip() if success else result.stderr


def write(project, path, text):
    file = project / path
    file.parent.mkdir(parents=True, exist_ok=True)
    file.write_text(text, encoding="utf-8")


def commit(repo):
    run(repo, "git", "add", ".")
    run(repo, "git", "commit", "-qm", "Fixture revision")
    return run(repo, "git", "rev-parse", "HEAD")


def project(path, name, kind, source, deps=""):
    write(path, "bolt.proj", f'format=1\n[project]\nname="{name}"\nkind="{kind}"\n{deps}')
    write(path, "src/Code.bolt", source)
    write(path, ".gitignore", "/.bolt/\n/bin/\n/obj/\n")
    run(path, "git", "init", "-q")


def exercise(bolt, root):
    leaf, library, app = root / "Leaf", root / "Game library", root / "App"
    value = "namespace Leaf; public static class Score { public: int Value() { return 42; } }"
    project(leaf, "Leaf", "static-library", value)
    leaf_pin = commit(leaf)
    project(library, "Game", "static-library",
            "import Leaf\nnamespace Game; public static class Rules { public: int Value() { return Score.Value(); } }",
            f'[dependencies]\nLeaf = {{ git = "{leaf.as_uri()}" }}\n')
    game_pin = commit(library)
    run(library, "git", "tag", "-a", "v1", "-m", "Annotated release")
    project(app, "App", "executable", "import Game\npublic static class Program { public: void Main() { Print(Rules.Value()); } }",
            f'[dependencies]\nGame = {{ git = "{library.as_uri()}", rev = "v1" }}\n')
    write(app, "tests/Pinned.test.bolt", "import Game\nimport System.Diagnostics\nnamespace BoltTests; "
          "public static class Pinned { public: void Run() { Assert.Equal(42, Rules.Value()); } }")

    def check(directory):
        run(directory, bolt, "check")

    # Two first-time consumers must publish the same complete graph.
    with ThreadPoolExecutor(max_workers=2) as pool:
        list(pool.map(check, [app, app]))
    lock = (app / "bolt.lock").read_text(encoding="utf-8")
    assert leaf_pin in lock and game_pin in lock and app.as_posix() not in lock, lock
    commit(app)
    write(leaf, "src/Code.bolt", value.replace("42", "99"))
    newer_leaf = commit(leaf)
    write(library, "src/Code.bolt", "changed upstream")
    commit(library)
    run(library, "git", "tag", "-f", "v1")

    clone = root / "Fresh clone"
    run(root, "git", "clone", "-q", "--", app.as_uri(), clone)
    assert not (clone / ".bolt").exists()
    assert "1 passed, 0 failed" in run(clone, bolt, "test")
    assert run(clone, bolt, "run", "--no-debug-info").endswith("42")
    check(clone)
    assert run(clone, "git", "status", "--porcelain") == ""
    # Recursive and generated library builds must use the consumer's transitive pin.
    manifest = (clone / "bolt.proj").read_text(encoding="utf-8")
    write(clone, "bolt.proj", manifest.replace('"executable"', '"static-library"'))
    library.rename(root / "Offline Game")
    leaf.rename(root / "Offline Leaf")
    assert "1 passed, 0 failed" in run(clone, bolt, "test")
    assert (clone / "bolt.lock").read_text(encoding="utf-8") == lock

    write(clone, "bolt.proj", manifest.replace('rev = "v1"', 'rev = "missing"'))
    assert "cannot restore Git dependency" in run(clone, bolt, "check", success=False)
    assert (clone / "bolt.lock").read_text(encoding="utf-8") == lock
    write(clone, "bolt.proj", manifest)
    write(clone, "bolt.lock", lock.replace(leaf_pin, "../escape"))
    assert "full Git commit ID" in run(clone, bolt, "check", success=False)
    write(clone, "bolt.lock", lock)
    check(clone)

    cached_source = clone / ".bolt" / "git" / leaf_pin / "src/Code.bolt"
    original = cached_source.read_bytes()
    cached_source.write_text(value.replace("42", "1"), encoding="utf-8")
    assert "modified dependency checkout" in run(clone, bolt, "check", success=False)
    cached_source.write_bytes(original)
    check(clone)

    (root / "Offline Leaf").rename(leaf)
    write(clone, "bolt.lock", lock.replace(leaf_pin, "0" * 40))
    assert "0" * 40 in run(clone, bolt, "check", success=False)
    assert not list((clone / ".bolt/git").glob("stage-*"))
    write(clone, "bolt.lock", lock)
    # A local project can introduce a Git dependency. Changing the graph prunes
    # unused pins and stores relative Git paths relative to the consumer.
    helper = clone / "helper"
    write(helper, "bolt.proj", 'format=1\n[project]\nname="Helper"\nkind="static-library"\n'
          f'[dependencies]\nLeaf={{git="../../Leaf",rev="{newer_leaf}"}}\n')
    write(helper, "src/Helper.bolt", "public static class Helper {}")
    write(clone, "src/Code.bolt", "public static class Program { public: void Main() {} }")
    write(clone, "bolt.proj", manifest.split("[dependencies]")[0] +
          '[dependencies]\nLocal={path="helper"}\n')
    check(clone)
    updated = (clone / "bolt.lock").read_text(encoding="utf-8")
    assert newer_leaf in updated and game_pin not in updated and leaf_pin not in updated, updated
    write(clone, "bolt.proj", manifest.split("[dependencies]")[0])
    check(clone)
    assert newer_leaf not in (clone / "bolt.lock").read_text(encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bolt", required=True, type=Path)
    args = parser.parse_args()
    if not shutil.which("git"):
        raise SystemExit(77)
    with tempfile.TemporaryDirectory(prefix="Bolt Git ") as directory:
        exercise(args.bolt.resolve(), Path(directory).resolve())
    print("Git dependency restore and pinned project tests passed.")
