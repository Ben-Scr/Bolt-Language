"""Check interpreter compatibility through the CLI and live project diagnostics."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile

from lsp_protocol import Client


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bolt", type=Path, required=True)
    bolt = parser.parse_args().bolt.resolve()
    fixture = Path(__file__).parent / "native/abstract-dispatch.bolt"
    with tempfile.TemporaryDirectory(prefix="bolt-check-mode-") as directory:
        root = Path(directory)
        project = root / "example"

        def run(*args, expected=0):
            result = subprocess.run([bolt, *args], cwd=root, text=True, capture_output=True, timeout=60)
            assert result.returncode == expected, (args, result)
            return result

        def diagnostics(path, *args, expected=0):
            result = run("check", path, "--diagnostics", "json", *args, expected=expected)
            return json.loads(result.stdout)["diagnostics"]

        paths = root / "paths.bolt"
        paths.write_text('import System.IO\nstatic class Program { public: int Main() { '
                         'string path = Path.Combine("dir", "hä😀.txt"); '
                         'return Path.GetFileName(path) == "hä😀.txt" && Path.GetExtension(path) == ".txt" && '
                         'Path.GetDirectoryName(path) == "dir" && Path.GetFileNameWithoutExtension(path) == "hä😀" '
                         '&& Path.ChangeExtension(path, "bak") == "dir/hä😀.bak" ? 0 : 1; } }', encoding="utf-8")
        run("run", paths, "--runtime")

        run("init", project)
        source = project / "src/Main.bolt"
        supported = 'static class Program { public int Main() { Print("executed"); return 17; } }'
        source.write_text(supported, encoding="utf-8")
        assert diagnostics(project, "--mode", "interpreter") == []
        assert not (project / "bin").exists() and not (project / "obj").exists()
        unsupported = fixture.read_text(encoding="utf-8")
        source.write_text(unsupported, encoding="utf-8")
        assert diagnostics(project) == []
        problems = diagnostics(source, "--mode", "interpreter", expected=1)
        assert len(problems) == 1, problems
        diagnostic = problems[0]
        assert diagnostic["severity"] == "error" and "abstract classes" in diagnostic["message"], diagnostic
        assert diagnostic["message"] in run("run", project, "--runtime", expected=1).stderr
        assert Path(diagnostic["location"]["file"]) == source

        config = project / "bolt.conf"
        def configure(mode):
            config.write_text(f'format = 1\n[check]\nmode = "{mode}"\n', encoding="utf-8")

        configure("interpreter")
        assert diagnostics(project, expected=1) == problems
        assert diagnostics(project, "--mode", "portable") == []
        info = json.loads(run("project", "info", project, "--format", "json").stdout)
        assert info["check"]["mode"] == "interpreter"
        assert info["source_diagnostics"]["diagnostics"] == problems

        client = Client(bolt)
        uri = source.as_uri()
        def published():
            client.barrier()
            return client.latest("textDocument/publishDiagnostics", uri)["diagnostics"]

        try:
            client.request("initialize", {"rootUri": project.as_uri(), "capabilities": {}})
            client.send("initialized", {})
            client.send("textDocument/didOpen", {"textDocument": {
                "uri": uri, "languageId": "bolt", "version": 1, "text": unsupported}})
            errors = published()
            assert len(errors) == 1 and diagnostic["message"] in errors[0]["message"], errors
            for version, text, count in ((2, supported, 0), (3, unsupported, 1)):
                client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": version},
                            "contentChanges": [{"text": text}]})
                assert len(published()) == count
            configure("portable")
            client.send("workspace/didChangeWatchedFiles", {"changes": [{"uri": config.as_uri(), "type": 2}]})
            assert published() == []
            client.stop()
        finally:
            client.kill()

        loose = root / "loose"
        loose.mkdir()
        file = loose / "Resource.bolt"
        destructor = ("class Resource { public: ~Resource() {} }\n"
                      "static class Program { public void Main() { Resource resource; } }")
        file.write_text(destructor, encoding="utf-8")
        assert diagnostics(file) == []
        client = Client(bolt)
        try:
            client.request("initialize", {"rootUri": loose.as_uri(), "capabilities": {},
                           "initializationOptions": {"boltCheckMode": "interpreter"}})
            client.send("initialized", {})
            client.send("textDocument/didOpen", {"textDocument": {
                "uri": file.as_uri(), "languageId": "bolt", "version": 1, "text": destructor}})
            client.barrier()
            errors = client.latest("textDocument/publishDiagnostics", file.as_uri())["diagnostics"]
            assert len(errors) == 1 and "destructors and RAII" in errors[0]["message"], errors
            client.stop()
        finally:
            client.kill()

        configure("interpreter")
        source.write_text("static class Program { public void Main() { Unknown(); } }", encoding="utf-8")
        errors = diagnostics(project, expected=1)
        assert len(errors) == 1 and "Unknown" in errors[0]["message"], errors
        configure("unknown")
        assert "check.mode" in run("check", project, expected=1).stderr
        assert "--mode requires" in run("check", source, "--mode", "unknown", expected=1).stderr


if __name__ == "__main__":
    main()
