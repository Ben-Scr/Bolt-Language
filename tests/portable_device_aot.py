"""Link the public script archive with a C host and run it on a mobile target."""
import argparse
import json
import os
from pathlib import Path
import platform
import subprocess
import sys
import tempfile
import uuid
import zipfile

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "tests/portable/mobile_aot.bolt"
HOST = ROOT / "tests/mobile_aot_host.c"


def run(*args, **kwargs):
    return subprocess.run(list(map(str, args)), check=True, **kwargs)


def verify_dependencies(command, abi):
    listing = subprocess.check_output(command, text=True)
    dependencies = [line.strip() for line in listing.splitlines()
                    if "NEEDED" in line or ".dylib " in line]
    print(f"{abi} dependencies: {', '.join(dependencies)}", flush=True)
    if not dependencies or any(name in dep.lower() for dep in dependencies
                               for name in ("boltruntime", "libc++", "libstdc++", "libcxx")):
        raise RuntimeError(f"Unexpected dependencies for {abi}: {listing}")


def android(bolt, work):
    ndk = Path(os.environ["ANDROID_NDK_HOME"])
    run("adb", "wait-for-device", timeout=120)
    abi = subprocess.check_output(["adb", "shell", "getprop", "ro.product.cpu.abi"], text=True).strip()
    targets = {"arm64-v8a": "aarch64-linux-android", "x86_64": "x86_64-linux-android",
               "armeabi-v7a": "armv7a-linux-androideabi", "x86": "i686-linux-android"}
    if abi not in targets:
        raise ValueError(f"Unrecognized Android device ABI {abi}")
    family = {"Linux": "linux", "Darwin": "darwin"}[platform.system()]
    clang, = (ndk / "toolchains/llvm/prebuilt").glob(f"{family}-*/bin/clang")
    # Each emulator also links the equivalent ARM or Intel target at its word
    # size, so the two device jobs exercise all four production NDK link paths.
    peer = {"x86": "armeabi-v7a", "x86_64": "arm64-v8a",
            "armeabi-v7a": "x86", "arm64-v8a": "x86_64"}[abi]
    for target in (peer, abi):
        archives = []
        for source, symbol in (
            (SOURCE, "bolt_mobile_run"),
            (ROOT / "tests/portable/android_libc_aot.bolt", "bolt_test_libc"),
            (ROOT / "tests/native/runtime-free-threading.bolt", "bolt_test_threads"),
            (ROOT / "tests/native/runtime-free-filesystem.bolt", "bolt_test_files"),
            (ROOT / "tests/native/runtime-free-streams.bolt", "bolt_test_streams"),
        ):
            archive = work / f"{target}-{symbol}.a"
            run(sys.executable, ROOT / "tools/bolt-android-aot.py", source, "--bolt", bolt,
                "--symbol", symbol, "--abi", target, "--sdk", ROOT, "--ndk", ndk, "-o", archive)
            archives.append(archive)
        exe = work / ("check-" + target)
        run(clang, "--target=" + targets[target] + "29", "-DBOLT_TEST_ANDROID_LIBC", "-I", ROOT / "include",
            HOST, "-Wl,--whole-archive", *archives, "-Wl,--no-whole-archive", "-o", exe)
        verify_dependencies([clang.with_name("llvm-readelf"), "-d", exe], target)
    exe = work / ("check-" + abi)
    remote = "/data/local/tmp/bolt-aot-" + uuid.uuid4().hex
    run("adb", "shell", "mkdir", remote)
    try:
        run("adb", "push", exe, remote + "/suite")
        run("adb", "shell", "chmod", "700", remote + "/suite")
        run("adb", "shell", f"cd {remote} && ./suite", timeout=90)
    finally:
        subprocess.run(["adb", "shell", "rm", "-rf", remote], timeout=30)


def ios(bolt, work):
    device_archives, sim_archives = [], []
    for source, symbol in (
        (SOURCE, "bolt_mobile_run"),
        (ROOT / "tests/native/runtime-free-threading.bolt", "bolt_test_threads"),
        (ROOT / "tests/native/runtime-free-filesystem.bolt", "bolt_test_files"),
        (ROOT / "tests/native/runtime-free-streams.bolt", "bolt_test_streams"),
    ):
        folder = work / symbol
        folder.mkdir()
        package = folder / "script.zip"
        run(sys.executable, ROOT / "tools/build-ios-aot.py", source, "--bolt", bolt,
            "--symbol", symbol, "--output", package)
        with zipfile.ZipFile(package) as zipped:
            zipped.extractall(folder)
        device, = folder.glob("*.xcframework/ios-arm64/*.a")
        simulator, = folder.glob("*.xcframework/*-simulator/*.a")
        device_archives.append(device)
        sim_archives.append(simulator)
    for sdk, target, archives in (("iphoneos", "arm64-apple-ios15.0", device_archives),
                                  ("iphonesimulator", "x86_64-apple-ios15.0-simulator", sim_archives),
                                  ("iphonesimulator", "arm64-apple-ios15.0-simulator", sim_archives)):
        exe = work / ("check-" + target)
        run("xcrun", "--sdk", sdk, "clang", "-target", target, "-DBOLT_TEST_IOS", "-I", ROOT / "include",
            HOST, "-Wl,-all_load", *archives, "-o", exe)
        verify_dependencies(["xcrun", "otool", "-L", exe], target)
    exe = work / ("check-" + platform.machine() + "-apple-ios15.0-simulator")
    run("codesign", "--force", "--sign", "-", exe)
    devices = json.loads(subprocess.check_output(["xcrun", "simctl", "list", "devices", "available", "-j"]))
    phones = [d for name, group in devices["devices"].items() if ".iOS-" in name
              for d in group if d["name"].startswith("iPhone")]
    if not phones:
        raise RuntimeError("Install an iPhone simulator runtime in Xcode to run the script archive")
    phone = next((d for d in phones if d["state"] == "Booted"), phones[0])
    udid = phone["udid"]
    started = phone["state"] == "Shutdown"
    try:
        if started:
            run("xcrun", "simctl", "boot", udid)
        run("xcrun", "simctl", "bootstatus", udid, "-b", timeout=300)
        # simctl spawn starts a process outside an app sandbox. Give the C host its
        # own working directory for the fixtures that create files and change cwd.
        run_dir = work / "simulator-work"
        run_dir.mkdir()
        (run_dir / "keep").mkdir()
        (run_dir / "keep/marker").touch()
        (run_dir / "links").mkdir()
        (run_dir / "links/outside").symlink_to("../keep", target_is_directory=True)
        run("xcrun", "simctl", "spawn", udid, exe, run_dir, timeout=90)
    finally:
        if started:
            run("xcrun", "simctl", "shutdown", udid)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", choices=("android", "ios"))
    parser.add_argument("--bolt", required=True, type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="bolt-mobile-test-") as temp:
        {"android": android, "ios": ios}[args.target](args.bolt.resolve(strict=True), Path(temp))
