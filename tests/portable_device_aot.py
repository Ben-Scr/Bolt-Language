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


def android(bolt, work):
    ndk = Path(os.environ["ANDROID_NDK_HOME"])
    run("adb", "wait-for-device", timeout=120)
    abi = subprocess.check_output(["adb", "shell", "getprop", "ro.product.cpu.abi"], text=True).strip()
    targets = {"arm64-v8a": "aarch64-linux-android", "x86_64": "x86_64-linux-android",
               "armeabi-v7a": "armv7a-linux-androideabi", "x86": "i686-linux-android"}
    if abi not in targets:
        raise ValueError(f"Unrecognized Android device ABI {abi}")
    archive = work / "libScript.a"
    run(sys.executable, ROOT / "tools/bolt-android-aot.py", SOURCE, "--bolt", bolt,
        "--abi", abi, "--sdk", ROOT, "--ndk", ndk, "-o", archive)
    family = {"Linux": "linux", "Darwin": "darwin"}[platform.system()]
    clang, = (ndk / "toolchains/llvm/prebuilt").glob(f"{family}-*/bin/clang")
    exe = work / "check"
    run(clang, "--target=" + targets[abi] + "29", "-I", ROOT / "include",
        HOST, archive, "-o", exe)
    remote = "/data/local/tmp/bolt-aot-" + uuid.uuid4().hex
    try:
        run("adb", "push", exe, remote)
        run("adb", "shell", "chmod", "700", remote)
        run("adb", "shell", remote, timeout=90)
    finally:
        subprocess.run(["adb", "shell", "rm", "-f", remote], timeout=30)


def ios(bolt, work):
    package = work / "script.zip"
    run(sys.executable, ROOT / "tools/build-ios-aot.py", SOURCE, "--bolt", bolt, "--output", package)
    with zipfile.ZipFile(package) as zipped:
        zipped.extractall(work)
    archive, = work.glob("*.xcframework/*-simulator/*.a")
    arch = platform.machine()
    exe = work / "check"
    run("xcrun", "--sdk", "iphonesimulator", "clang", "-target", arch + "-apple-ios15.0-simulator",
        "-I", ROOT / "include", HOST, archive, "-o", exe)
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
        run("xcrun", "simctl", "spawn", udid, exe, timeout=90)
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
