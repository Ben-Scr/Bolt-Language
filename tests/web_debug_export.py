#!/usr/bin/env python3
"""Build and run a debuggable Web export from an installed Bolt SDK."""
import argparse
import hashlib
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import threading
from urllib.parse import quote, unquote

SOURCE = """import System
import System.IO
import System.Memory
public static class Program {
public:
    int Main(string[] args) {
        if (args.Length != 1 || args[0] != "Funke 🌍") return 1;
        if (DateTime.Today.Hour != 0 || DateTime.UtcNow.Year < 2020) return 5;
        Arena region = Arena.Fixed(32);
        int* score = new(region) int(42);
        Owner<int> owned(*score);
        Shared<int> shared(owned.Get()), alias = shared;
        try { delete alias.Borrow(); return 2; } catch (InvalidOperationException& e) {}
        int* released = owned.Release();
        if (*released != *score) return 3;
        delete released;
        region.Reset();
        if (region.UsedBytes != 0ul || shared.Get() != 42) return 4;
        FileStream stream = File.Create("score.bin");
        BinaryWriter writer = BinaryWriter(stream, true);
        writer.Write<int>(shared.Get());
        writer.Close();
        stream.Seek(0);
        BinaryReader reader = BinaryReader(stream);
        Print(reader.ReadInt());
        reader.Close();
        return 0;
    }
}
"""


def run_browser(browser, output, scenario=None):
    if scenario is None:
        scenario = """
            const lines = [];
            const app = await initialize({print: line => lines.push(line)});
            const result = [app.callMain(["Funke 🌍"]), lines];
            app.shutdown();
            if (JSON.stringify(result) !== '[0,["42"]]') throw new Error(JSON.stringify(result));
        """
    page = output.with_name("run-browser.html")
    page.write_text("""<!doctype html><meta charset="utf-8"><body><script type="module">
        import initialize from %s;
        try { %s
          document.body.textContent = "passed";
        } catch (error) { document.body.textContent = String(error); }
        </script></body>""" % (json.dumps("./" + quote(output.name)), scenario), encoding="utf-8")
    handler = partial(SimpleHTTPRequestHandler, directory=str(page.parent))
    with ThreadingHTTPServer(("127.0.0.1", 0), handler) as server:
        thread = threading.Thread(target=server.serve_forever)
        thread.start()
        try:
            url = f"http://127.0.0.1:{server.server_port}/{page.name}"
            result = subprocess.run([browser, "--headless", "--no-sandbox", "--disable-gpu",
                                     "--disable-dev-shm-usage", "--dump-dom", "--virtual-time-budget=30000",
                                     url], check=True, capture_output=True, text=True, timeout=45)
            assert "<body>passed</body>" in result.stdout, result.stdout
        finally:
            server.shutdown()
            thread.join()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sdk", type=Path)
    parser.add_argument("--bolt", default=os.environ.get("BOLT_COMPILER", "bolt"))
    parser.add_argument("--backend", choices=("auto", "llvm", "cpp"), default="llvm")
    parser.add_argument("--emxx", default=os.environ.get("EMXX", "em++"))
    parser.add_argument("--node", default="node")
    parser.add_argument("--browser", help="optionally run the exported module in headless Chromium")
    args = parser.parse_args()
    sdk = args.sdk.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="bolt-web-debug-") as folder:
        root = Path(folder)
        source = root / "Schritt #1 ü.bolt"
        source.write_text(SOURCE, encoding="utf-8")
        output = root / "web output" / ("Schritt #1 50% " + "ä" * 22 + ".mjs")
        command = [sys.executable, str(sdk / "bolt-web-build.py"), str(source), "-o", str(output),
                   "--backend", args.backend, "--bolt", args.bolt, "--emxx", args.emxx, "--debug"]
        subprocess.run(command, check=True)
        wasm = output.with_suffix(".wasm")
        source_map = wasm.with_suffix(".wasm.map")
        data = json.loads(source_map.read_text(encoding="utf-8"))
        matching = [n for n, url in enumerate(data["sources"])
                    if (source_map.parent / unquote(url)).resolve() == source]
        assert len(matching) == 1, matching
        assert data["version"] == 3 and data["mappings"]
        assert data["sourcesContent"][matching[0]] == SOURCE
        script = """
            import assert from 'node:assert/strict';
            import {readFile} from 'node:fs/promises';
            import {pathToFileURL} from 'node:url';
            import {basename} from 'node:path';
            const wasm = await WebAssembly.compile(await readFile(process.argv[2]));
            const section = WebAssembly.Module.customSections(wasm, 'sourceMappingURL');
            assert.equal(section.length, 1);
            const bytes = new Uint8Array(section[0]);
            let length = 0, cursor = 0;
            for (let shift = 0; ; shift += 7) {
                const byte = bytes[cursor++];
                length += (byte & 127) * (2 ** shift);
                if (byte < 128) break;
            }
            assert.equal(length, bytes.length - cursor);
            assert.equal(Buffer.from(bytes.subarray(cursor)).toString(), process.argv[3]);
            const initialize = (await import(pathToFileURL(process.argv[1]))).default;
            const output = [];
            const app = await initialize({print: line => output.push(line)});
            assert.equal(app.callMain(["Funke 🌍"]), 0);
            assert.deepEqual(output, ['42']);
            const requested = [];
            const custom = await initialize({print: () => {}, locateFile(name) {
                requested.push(name);
                return pathToFileURL(process.argv[2]).href;
            }});
            assert.equal(custom.callMain(["Funke 🌍"]), 0);
            assert.deepEqual(requested, [basename(process.argv[2])]);
        """
        subprocess.run([args.node, "--input-type=module", "-e", script, str(output), str(wasm),
                        "./" + quote(source_map.name, safe="")], check=True)
        if args.browser:
            run_browser(args.browser, output)

        def hashes():
            return [hashlib.sha256(p.read_bytes()).digest() for p in (output, wasm, source_map)]
        original = hashes()
        source.write_text("class", encoding="utf-8")
        assert subprocess.run(command, capture_output=True).returncode != 0
        assert hashes() == original
        release = command[:-1]
        assert subprocess.run(release, capture_output=True).returncode != 0
        assert hashes() == original
        source.write_text(SOURCE, encoding="utf-8")
        subprocess.run(release, check=True)
        assert not source_map.exists()
        if args.browser:
            run_browser(args.browser, output)
        foreign = b'{"version":3,"sources":["other.bolt"],"mappings":""}'
        source_map.write_bytes(foreign)
        subprocess.run(release, check=True)
        assert source_map.read_bytes() == foreign
        console = output.parent / "console.mjs"
        console_source = Path(__file__).resolve().parent / "portable/console.bolt"
        subprocess.run([sys.executable, str(sdk / "bolt-web-build.py"), str(console_source),
                        "--sdk", str(sdk), "--backend", args.backend, "--bolt", args.bolt, "--emxx", args.emxx,
                        "-o", str(console)], check=True)
        # Emscripten's Node TTY supplies stdin and publishes complete UTF-8 lines.
        console_runner = console.with_name("run-console.mjs")
        console_runner.write_text("import make from './console.mjs';\n"
                                  "let clears = 0; console.clear = () => ++clears;\n"
                                  "const app = await make();\n"
                                  "process.exitCode = app.callMain([]) || Number(clears !== 1);\n",
                                  encoding="utf-8")
        long_line = "Über" * 40
        console_run = subprocess.run([args.node, str(console_runner)],
                                     input=(long_line + "\n\nfinal").encode(), capture_output=True,
                                     check=True, timeout=45)
        assert console_run.stdout == (">" + long_line + "\n\nfinal\n").encode(), console_run.stdout
        filesystem = output.parent / "filesystem.mjs"
        filesystem_source = Path(__file__).resolve().parent / "native/runtime-free-filesystem.bolt"
        subprocess.run([sys.executable, str(sdk / "bolt-web-build.py"), str(filesystem_source),
                        "--sdk", str(sdk), "--backend", args.backend, "--bolt", args.bolt,
                        "--emxx", args.emxx, "-o", str(filesystem)], check=True)
        filesystem_runner = filesystem.with_name("run-filesystem.mjs")
        filesystem_runner.write_text("import make from './filesystem.mjs';\n"
                                     "import assert from 'node:assert/strict';\n"
                                     "assert.equal((await make()).callMain([]), 0);\n", encoding="utf-8")
        subprocess.run([args.node, str(filesystem_runner)], check=True, timeout=45)
        lifetime = output.parent / "lifetime.mjs"
        fixtures = Path(__file__).resolve().parent / "portable"
        subprocess.run([sys.executable, str(sdk / "bolt-web-build.py"), str(fixtures / "web_lifetime.bolt"),
                        "--sdk", str(sdk), "--backend", args.backend, "--bolt", args.bolt, "--emxx", args.emxx,
                        "-o", str(lifetime)], check=True)
        shutil.copy2(fixtures / "web_lifetime.mjs", output.parent)
        lifecycle = "const {verify} = await import('./web_lifetime.mjs'); await verify(initialize);"
        runner = lifetime.with_name("run-lifetime.mjs")
        runner.write_text("import initialize from './lifetime.mjs';\n" + lifecycle + "\nprocess.exitCode = 0;\n",
                          encoding="utf-8")
        subprocess.run([args.node, str(runner)], check=True, timeout=45)
        runner.write_text("import initialize from './lifetime.mjs';\n"
                          "const app = await initialize({printErr: () => {}});\n"
                          "if (app.callMain(['exit']) !== 1 || app.callMain(['exit']) !== 41) throw Error('entry');\n"
                          "process.exitCode = 0;\n", encoding="utf-8")
        implicit = subprocess.run([args.node, str(runner)], check=True, capture_output=True,
                                  text=True, timeout=45)
        assert sorted(implicit.stdout.splitlines()) == ["drop exit/direct", "drop exit/owner", "drop exit/shared"]
        if args.browser:
            run_browser(args.browser, lifetime, lifecycle)
        threaded = output.parent / "threaded.mjs"
        threading_source = Path(__file__).resolve().parent / "native/runtime-free-threading.bolt"
        subprocess.run([sys.executable, str(sdk / "bolt-web-build.py"), str(threading_source),
                        "--sdk", str(sdk), "--backend", args.backend, "--bolt", args.bolt, "--emxx", args.emxx,
                        "--workers", "8", "-o", str(threaded)], check=True)
        runner = threaded.with_name("run-threaded.mjs")
        runner.write_text("""
            import assert from 'node:assert/strict';
            import {createRequire, syncBuiltinESMExports} from 'node:module';
            const threads = createRequire(import.meta.url)('node:worker_threads');
            let created = 0, terminated = 0;
            threads.Worker = class extends threads.Worker {
                constructor(...args) { super(...args); ++created; }
                terminate() { ++terminated; return super.terminate(); }
            };
            syncBuiltinESMExports();
            const {default: initialize} = await import('./threaded.mjs');
            const app = await initialize();
            assert.equal(app.callMain([]), 0);
            app.shutdown();
            app.shutdown();
            assert.deepEqual([created, terminated], [8, 8]);
        """, encoding="utf-8")
        subprocess.run([args.node, str(runner)], check=True, timeout=45)
    print("PASS Web debug export, source paths, execution, rollback and owned map cleanup")

if __name__ == "__main__":
    main()
