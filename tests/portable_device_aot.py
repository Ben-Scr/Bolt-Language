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
        archive = work / (target + ".a")
        run(sys.executable, ROOT / "tools/bolt-android-aot.py", SOURCE, "--bolt", bolt,
            "--abi", target, "--sdk", ROOT, "--ndk", ndk, "-o", archive)
        exe = work / ("check-" + target)
        run(clang, "--target=" + targets[target] + "29", "-I", ROOT / "include",
            HOST, archive, "-o", exe)
        verify_dependencies([clang.with_name("llvm-readelf"), "-d", exe], target)
    exe = work / ("check-" + abi)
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
    device_archive, = work.glob("*.xcframework/ios-arm64/*.a")
    sim_archive, = work.glob("*.xcframework/*-simulator/*.a")
    for sdk, target, archive in (("iphoneos", "arm64-apple-ios15.0", device_archive),
                                 ("iphonesimulator", "x86_64-apple-ios15.0-simulator", sim_archive),
                                 ("iphonesimulator", "arm64-apple-ios15.0-simulator", sim_archive)):
        exe = work / ("check-" + target)
        run("xcrun", "--sdk", sdk, "clang", "-target", target, "-I", ROOT / "include",
            HOST, archive, "-o", exe)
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
