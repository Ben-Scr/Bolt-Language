#!/usr/bin/env python3
"""Time a real VS Code renderer on a private Windows desktop. Requires pywin32 and Playwright."""
import sys
if __name__ == "__main__" and not sys.flags.safe_path:
    # This directory also contains the standalone typing.py benchmark.
    sys.path.pop(0)
import argparse
import contextlib
import hashlib
import json
import os
from pathlib import Path
import platform
import shutil
import socket
import statistics
import subprocess
import tempfile
import time
import urllib.request
import uuid

from playwright.sync_api import sync_playwright
import win32con
import win32job
import win32process
import win32service

HERE = Path(__file__).resolve().parent
METHOD, FIELD = "rgb(211, 24, 132)", "rgb(14, 239, 122)"
BOLT_METHOD, BOLT_FIELD = "rgb(220, 220, 170)", "rgb(220, 220, 220)"


def poll(read, description, timeout=100):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        value = read()
        if value:
            return value
        time.sleep(0.1)
    raise TimeoutError(description)


def write(path, data):
    path.write_text(json.dumps(data), encoding="utf-8")


def launch(args, env, desktop, stack):
    # Children, including the language server, stay on this disposable desktop.
    # The desktop is never switched into view and the user's Code process is separate.
    startup = win32process.STARTUPINFO()
    startup.lpDesktop = "winsta0\\" + desktop
    job = win32job.CreateJobObject(None, "")
    stack.callback(job.Close)
    limits = win32job.QueryInformationJobObject(job, win32job.JobObjectExtendedLimitInformation)
    limits["BasicLimitInformation"]["LimitFlags"] |= win32job.JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
    win32job.SetInformationJobObject(job, win32job.JobObjectExtendedLimitInformation, limits)
    process, thread, _, _ = win32process.CreateProcess(str(args[0]), subprocess.list2cmdline(list(map(str, args))),
        None, None, False, win32con.CREATE_SUSPENDED, env, None, startup)
    try:
        win32job.AssignProcessToJobObject(job, process)
        win32process.ResumeThread(thread)
    finally:
        thread.Close()
        process.Close()


def prepare(directory, label, language, size, server, code, pw, desktop, stack, vsix, theme, state):
    root = directory / label
    project = root / "Project"
    profile = root / "profile"
    (profile / "User").mkdir(parents=True)
    project.mkdir()
    cs = language == "csharp"
    ext = "cs" if cs else "bolt"
    file = project / f"Bench.{ext}"
    helper = project / f"Widget.{ext}"
    helper.write_text("public class Widget { " + ("" if cs else "public: ") +
                      ("public int Value; public int Add" if cs else "int Value; int Add") +
                      "(int x) { return Value + x; } }\n")
    lines = ["public class Bench {", "" if cs else "public:", "    int Compute(Widget widget, int input) {"]
    lines += [f"        int local{i} = widget.Add(input) + {i};" for i in range(size)]
    line = len(lines) - 2
    column = lines[line].index("widget.") + len("widget.")
    if state == "valid":
        lines[line] = lines[line].replace(" + ", " +  ")
    lines += [f"        return local{size-1};", "    }", "}", "static class Program { " +
              ("public static " if cs else "public: ") + "void Main() {} }", ""]
    file.write_bytes("\n".join(lines).encode())
    if cs:
        (project / "Bench.csproj").write_text('<Project Sdk="Microsoft.NET.Sdk"><PropertyGroup>'
            '<TargetFramework>net10.0</TargetFramework></PropertyGroup></Project>')
        (project / "NuGet.Config").write_text('<configuration><packageSources><clear/></packageSources></configuration>')
        subprocess.run(["dotnet", "restore", str(project), "--configfile", str(project / "NuGet.Config")],
                       check=True, capture_output=True, timeout=90)
    else:
        (project / "bolt.project").write_text("{}")
    settings = {"telemetry.telemetryLevel": "off", "extensions.autoUpdate": False, "extensions.autoCheckUpdates": False,
                "workbench.startupEditor": "none", "workbench.colorTheme": "Default Dark Modern",
                "security.workspace.trust.enabled": False, "editor.minimap.enabled": False, "editor.wordWrap": "off",
                "editor.semanticHighlighting.enabled": True, "editor.semanticTokenColorCustomizations": {
                    "enabled": True, "rules": {"method": "#d31884", "field": "#0eef7a"}}}
    if vsix:
        del settings["editor.semanticTokenColorCustomizations"]
        settings["bolt.compilerPath"] = str(server)
        settings["workbench.colorTheme"] = theme
    write(profile / "User/settings.json", settings)
    write(profile / "User/keybindings.json", [{"key": "f8", "command": "surfaceBench.flip"},
        {"key": "f7", "command": "surfaceBench.finish"}, {"key": "f6", "command": "surfaceBench.lexical"}])
    statusfile = root / "status.json"
    config = root / "config.json"
    server_args = (["--stdio", "--autoLoadProjects", "--logLevel", "Error", "--telemetryLevel", "off",
                    "--extensionLogDirectory", str(root / "logs")] if cs else ["lsp"])
    write(config, {"server": str(server), "args": server_args, "vsix": bool(vsix), "file": str(file), "language": language, "state": state,
                   "helper": helper.name, "line": line, "column": column, "status": str(statusfile)})
    def status():
        if not statusfile.exists():
            return None
        try:
            value = json.loads(statusfile.read_text())
        except json.JSONDecodeError:
            return None
        if "error" in value:
            raise RuntimeError(value["error"])
        return value
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
    extension = HERE / "renderer"
    if vsix:
        # Install the production package into this temporary extensions directory.
        # The control extension contributes only the two benchmark commands.
        subprocess.run([str(code.parent / "bin/code.cmd"), "--user-data-dir", str(profile),
                        "--extensions-dir", str(root / "extensions"), "--install-extension", str(vsix.resolve()), "--force"],
                       capture_output=True, check=True, timeout=90, creationflags=subprocess.CREATE_NO_WINDOW)
        controls = root / "driver"
        controls.mkdir()
        manifest = json.loads((extension / "package.json").read_text())
        manifest["contributes"] = {"commands": manifest["contributes"]["commands"]}
        write(controls / "package.json", manifest)
        shutil.copyfile(extension / "extension.cjs", controls / "extension.cjs")
        extension = controls
    env = {**os.environ, "BOLT_BENCH_RENDERER_CONFIG": str(config), "BOLT_BENCH_LANGUAGE_CLIENT":
        str(HERE.parents[1] / "editors/vscode/node_modules/vscode-languageclient/node.js")}
    launch([code, "--new-window", f"--user-data-dir={profile}", f"--extensions-dir={root / 'extensions'}",
            f"--extensionDevelopmentPath={extension}", f"--remote-debugging-port={port}",
            "--remote-debugging-address=127.0.0.1", "--disable-backgrounding-occluded-windows",
            "--disable-renderer-backgrounding", "--disable-background-timer-throttling",
            "--disable-workspace-trust", "--skip-welcome", "--skip-release-notes", "--disable-updates", project],
           env, desktop, stack)
    url = f"http://127.0.0.1:{port}"
    def endpoint():
        try:
            with urllib.request.urlopen(url + "/json/list", timeout=1) as r:
                if not any("workbench" in target["url"] for target in json.load(r)):
                    return None
            with urllib.request.urlopen(url + "/json/version", timeout=1) as r:
                return json.load(r)["webSocketDebuggerUrl"]
        except OSError:
            return None
    browser = pw.chromium.connect_over_cdp(poll(endpoint, "Code DevTools did not start"))
    page = next(p for ctx in browser.contexts for p in ctx.pages if "workbench" in p.url)
    ready = poll(status, f"{language} client or cross-file definition did not initialize")
    observe = (HERE / "renderer/observe.js").read_text()
    method, field = (BOLT_METHOD, BOLT_FIELD) if vsix else (METHOD, FIELD)
    literal = (" + (" if state == "unfinished" else " + ") + f"{size-2};"
    page.evaluate(observe, {"marker": f"int local{size-2} =", "literal": literal, "methodColor": method, "fieldColor": field})
    try:
        page.wait_for_function("(color) => window.surfaceMember()?.color === color", arg=method, timeout=30000)
    except Exception as error:
        raise RuntimeError(f"{language} initial foreground: {page.evaluate('window.surfaceMember()')}; {ready}") from error
    return page, status


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("bolt", "code", "json"):
        parser.add_argument("--" + arg, required=True, type=Path)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--csharp", type=Path, help="Roslyn server for the matched two-language comparison")
    mode.add_argument("--vsix", type=Path, help="Packaged Bolt extension for a product-only comparison")
    parser.add_argument("--baseline-bolt", type=Path)
    parser.add_argument("--baseline-vsix", type=Path)
    parser.add_argument("--control-vsix", type=Path, help="Additional Bolt package to compare on the same candidate compiler")
    parser.add_argument("--theme", choices=("Dark Modern", "Bolt C# Dark"), default="Dark Modern",
                        help="Production Bolt theme to measure in --vsix mode")
    parser.add_argument("--state", choices=("valid", "unfinished"), default="unfinished",
                        help="Measure the edited member within a valid or unfinished statement")
    parser.add_argument("--verify-each", action="store_true", help="Check packaged semantic tokens after every observed edit")
    parser.add_argument("--runs", type=int, default=20)
    parser.add_argument("--warmup", type=int, default=5)
    parser.add_argument("--work-dir", type=Path, help="Keep a new scratch directory for inspecting logs")
    args = parser.parse_args()
    if args.runs < 1 or args.warmup < 0:
        parser.error("Use positive runs and nonnegative warmup")
    if (args.baseline_bolt or args.baseline_vsix) and not (args.vsix and args.baseline_bolt and args.baseline_vsix):
        parser.error("A package baseline requires --vsix, --baseline-vsix and --baseline-bolt")
    if args.control_vsix and not (args.vsix and args.baseline_vsix):
        parser.error("--control-vsix requires a candidate and baseline package")
    result = {}
    with contextlib.ExitStack() as stack:
        if args.work_dir:
            root = args.work_dir.resolve()
            root.mkdir()
        else:
            root = Path(stack.enter_context(tempfile.TemporaryDirectory(ignore_cleanup_errors=True)))
        desktop = "BoltRenderer" + uuid.uuid4().hex
        hd = win32service.CreateDesktop(desktop, 0, 0x1ff, None)
        stack.callback(hd.CloseDesktop)
        pw = stack.enter_context(sync_playwright())
        clients = {}
        cases = [("bolt", "bolt", args.bolt, args.vsix)]
        if args.csharp:
            cases.append(("csharp", "csharp", args.csharp, None))
        if args.baseline_vsix:
            cases.insert(0, ("bolt_before", "bolt", args.baseline_bolt, args.baseline_vsix))
        if args.control_vsix:
            cases.insert(1, ("bolt_control", "bolt", args.bolt, args.control_vsix))
        for label, language, server, vsix in cases:
            clients[label] = prepare(root, label, language, 512, server.resolve(), args.code.resolve(), pw, desktop, stack, vsix, args.theme, args.state)
            result[label] = {"server_sha256": hashlib.sha256(server.read_bytes()).hexdigest(), "samples": []}
            if language == "csharp":
                result[label]["roslyn_dll_sha256"] = hashlib.sha256(server.with_suffix(".dll").read_bytes()).hexdigest()
            if vsix:
                result[label]["vsix_sha256"] = hashlib.sha256(vsix.read_bytes()).hexdigest()
            print(label, "initial cross-file definition and rendered method foreground verified", flush=True)
        for i in range(args.runs + args.warmup):
            name = "Value" if i % 2 == 0 else "Add"
            order = list(clients)
            offset = i % len(order)
            for language in order[offset:] + order[:offset]:
                page, status = clients[language]
                page.evaluate("name => window.surfaceArm(name)", name)
                page.keyboard.press("F8")
                try:
                    page.wait_for_function("() => !!window.surfaceResult", timeout=30000)
                except Exception as error:
                    raise RuntimeError(f"{language} awaited {name}: {page.evaluate('window.surfaceMember()')}; {status()}") from error
                observation = page.evaluate("window.surfaceResult")
                observation["version"] = i + 3  # open, post-initialization setup edit, then member edits
                if args.vsix and args.verify_each:
                    page.keyboard.press("F7")
                    verified = poll(lambda: (v if (v := status() or {}).get("checkedVersion") == observation["version"] else None),
                                    "Semantic verification did not finish")
                    if verified["finalKind"] != ("method" if name == "Add" else "field"):
                        raise ValueError(f"{language} version {observation['version']} has semantic kind {verified['finalKind']}")
                    observation["verifiedSemanticKind"] = verified["finalKind"]
                if i >= args.warmup:
                    result[language]["samples"].append(observation)
        for language, (_, status) in clients.items():
            page = clients[language][0]
            if not (args.vsix and args.verify_each):
                page.keyboard.press("F7")
            result[language]["host"] = poll(lambda: (value if (value := status() or {}).get("finished") else None),
                                            "Missing endpoint log", 10)
            if args.vsix and result[language]["host"].get("finalKind") != ("method" if name == "Add" else "field"):
                raise ValueError(f"{language} packaged provider disagrees with final visible member")
            requests = result[language]["host"].get("requests", [])
            if any(r["extent"] != "range" for r in requests):
                raise ValueError(f"{language} used a different semantic token endpoint")
            for row in result[language]["samples"] if not args.vsix else ():
                kind = "method" if row["name"] == "Add" else "field"
                matched = [r for r in requests if r["version"] == row["version"] and r.get("memberKind") == kind]
                if not matched:
                    raise ValueError(f"{language} version {row['version']} has no matching {kind} response")
                row["range"] = [matched[-1]["start"], matched[-1]["end"]]
            for label in ("keyToColorMs", "keyToTextMs", "textToColorMs"):
                samples = sorted(row[label] for row in result[language]["samples"])
                result[language][label] = {"median": statistics.median(samples), "p95": samples[(95*len(samples)+99)//100-1]}
            print(language, result[language]["keyToColorMs"], result[language]["textToColorMs"])
            if args.vsix:
                # This independent control takes place after every timed edit in both packages.
                page.keyboard.press("F6")
                poll(lambda: (status() or {}).get("lexical"), "Could not disable semantic coloring in the isolated profile")
                lexical = {}
                for step in range(2):
                    if step:
                        page.keyboard.press("F8")
                        page.wait_for_function("old => window.surfaceMember()?.name !== old", arg=name)
                    page.wait_for_timeout(1500)
                    found = page.evaluate("window.surfaceMember()")
                    lexical[found["name"]] = found
                if set(lexical) != {"Add", "Value"}:
                    raise ValueError(f"Incomplete semantic-disabled controls: {lexical}")
                if lexical["Add"]["color"] == BOLT_METHOD or lexical["Value"]["color"] == BOLT_FIELD:
                    raise ValueError(f"Semantic and lexical foregrounds are indistinguishable: {lexical}")
                result[language]["semanticDisabled"] = lexical
    args.json.write_text(json.dumps({"platform": platform.platform(), "cpu": platform.processor(),
        "locals": 512, "source_state": f"{args.state} edited statement",
        "edit": "alternate Add(input) and Value", "warmup": args.warmup, "samples_per_language": args.runs,
        "method_color": BOLT_METHOD if args.vsix else METHOD, "field_color": BOLT_FIELD if args.vsix else FIELD,
        "adapter": "packaged Bolt extension" if args.vsix else "vscode-languageclient 9.0.1 range-only",
        "clients": result}, indent=2) + "\n")


if __name__ == "__main__":
    main()
