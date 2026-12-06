"""Check direct mobile object formats and the C entry used by an embedding host."""
from pathlib import Path
import os
import platform
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
TARGETS = {
    "android-x64": (2, 62), "android-arm64": (2, 183),
    "android-x86": (1, 3), "android-armv7": (1, 40),
    "ios-arm64": (0x0100000c, 2), "ios-sim-arm64": (0x0100000c, 7),
    "ios-sim-x64": (0x01000007, 7),
}


def inspect_object(target, obj):
    data = obj.read_bytes()
    cpu, system = TARGETS[target]
    if target.startswith("android"):
        assert data[:6] == b"\x7fELF" + bytes([cpu, 1])
        assert struct.unpack_from("<HH", data, 16) == (1, system)
        return
    assert struct.unpack_from("<II", data) == (0xfeedfacf, cpu)
    assert struct.unpack_from("<I", data, 12)[0] == 1
    at = 32
    for _ in range(struct.unpack_from("<I", data, 16)[0]):
        command, size = struct.unpack_from("<II", data, at)
        if command == 0x32:
            assert struct.unpack_from("<II", data, at + 8) == (system, 15 << 16)
            return
        at += size
    raise AssertionError(f"missing deployment platform in {target}")


def main():
    bolt = Path(sys.argv[1]).resolve()
    nm = shutil.which("nm")
    cc = shutil.which("cc")
    with tempfile.TemporaryDirectory(prefix="bolt-direct-mobile-") as tmp:
        work = Path(tmp)
        env = dict(os.environ, BOLT_BUILD_ROOT=str(work/"build"))
        scalar = work/"Counter.bolt"
        scalar.write_text("""public static class Program {
public:
    static int calls=2;
    static int Sum(int n) {int sum=0;for(int i=0;i<n;i++)sum+=i;return sum;}
    int Main(){calls++;return calls+Sum(5);}
}
""")
        fixture = ROOT/"tests/portable/mobile_aot.bolt"
        machine = platform.machine().lower()
        host_target = {"x86_64": "android-x64", "aarch64": "android-arm64"}.get(machine)
        generated = 0
        for target in TARGETS:
            obj = work/(target+".o")
            c_host = platform.system()=="Linux" and target==host_target and cc
            source = fixture if c_host or target=="ios-arm64" else scalar
            cmd = [str(bolt), "compile", str(source), "--target", target, "--backend", "llvm",
                   "--release", "--object-only", "--mobile-symbol", "scene_run", "-o", str(obj)]
            result = subprocess.run(cmd, env=env, text=True, capture_output=True)
            if result.returncode:
                if "No available targets are compatible with triple" in result.stderr:
                    continue
                if "LLVM" in result.stderr and "shared library" in result.stderr and not generated:
                    return 77
                raise RuntimeError(result.stderr)
            generated += 1
            inspect_object(target, obj)
            if target in ("android-x86", "android-armv7"):
                denied = subprocess.run(cmd[:2]+[str(fixture)]+cmd[3:], env=env, text=True,
                                        capture_output=True)
                assert denied.returncode and "32-bit Android" in denied.stderr, denied.stderr
            if c_host:
                if nm:
                    defined = subprocess.check_output([nm, "-g", "--defined-only", obj], text=True)
                    assert "scene_run" in defined and "bolt_program_entry" not in defined, defined
                abi = work/"platform.c"
                # The Linux harness runs target machine code and supplies Bionic's
                # spelling for errno. The NDK provides this symbol in an Android app.
                abi.write_text("#include <bolt/detail/PortableAot.h>\n#include <errno.h>\nint* __errno(void){return &errno;}\n")
                host = work/"host"
                subprocess.run([cc, "-std=gnu11", "-DBOLT_MOBILE_ENTRY=scene_run", "-I", ROOT/"include",
                                ROOT/"tests/mobile_aot_host.c", obj, abi, "-lm", "-pthread", "-o", host], check=True)
                subprocess.run([host], check=True)
        return 0 if generated else 77


if __name__ == "__main__":
    sys.exit(main())
