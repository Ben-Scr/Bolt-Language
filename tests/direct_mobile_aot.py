"""Check direct mobile object formats and the C entry used by an embedding host."""
from pathlib import Path
import ctypes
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
        # Both CLI spellings select the canonical Android target and its ABI.
        for spelling in ("i686-linux-android29", "i686-unknown-linux-android29"):
            info = subprocess.run([bolt, "emit-ir", scalar, "--target", spelling, "--release",
                                   "--no-runtime", "-o", work/"android.ll"], env=env,
                                  text=True, capture_output=True)
            if info.returncode:
                raise RuntimeError(info.stderr)
            assert 'target triple = "i686-unknown-linux-android29"' in (work/"android.ll").read_text()
        fixture = ROOT/"tests/portable/mobile_aot.bolt"
        machine = platform.machine().lower()
        host_target = {"x86_64": "android-x64", "aarch64": "android-arm64"}.get(machine)
        generated = 0
        for target in TARGETS:
            obj = work/(target+".o")
            c_host = platform.system()=="Linux" and target==host_target and cc
            source = fixture if c_host or target in ("ios-arm64", "android-armv7", "android-x86") else scalar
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
            if c_host:
                if nm:
                    defined = subprocess.check_output([nm, "-g", "--defined-only", obj], text=True)
                    assert any(line.split()[-2:] == ["T", "scene_run"] for line in defined.splitlines()), defined
                    assert "bolt_program_entry" not in defined, defined
                abi = work/"platform.c"
                # The Linux harness runs target machine code and supplies Bionic's
                # spelling for errno. The NDK provides this symbol in an Android app.
                abi.write_text("#include <bolt/detail/PortableAot.h>\n#include <errno.h>\nint* __errno(void){return &errno;}\n")
                host = work/"host"
                subprocess.run([cc, "-std=gnu11", "-DBOLT_MOBILE_ENTRY=scene_run", "-I", ROOT/"include",
                                ROOT/"tests/mobile_aot_host.c", obj, abi, "-lm", "-pthread", "-o", host], check=True)
                subprocess.run([host], check=True)
                # A constructor may fail before Main. A new entry retries that
                # initializer and preserves statics initialized on earlier calls.
                retry_source=work/"Retry.bolt"
                retry_source.write_text("""import System
public class Guard {
public:
    static int Attempts=0;
    int Value;
    Guard(){Attempts++;if(Attempts==1)throw InvalidOperationException("first call");Value=42;}
}
public static class Program {
public:
    static Guard Guarded;
    int Main(){return Guarded.Value;}
}
""")
                retry_obj=work/"retry.o"
                subprocess.run(cmd[:2]+[str(retry_source)]+cmd[3:-1]+[str(retry_obj)], env=env, check=True)
                image=work/"retry.so"
                subprocess.run([cc, "-std=gnu11", "-shared", "-fPIC", "-I", ROOT/"include",
                                retry_obj, abi, "-lm", "-pthread", "-o", image],check=True)
                app=ctypes.CDLL(str(image))
                app.scene_run.argtypes=[ctypes.c_int,ctypes.POINTER(ctypes.c_char_p)]
                assert [app.scene_run(0,None) for _ in range(3)]==[1,42,42]
        return 0 if generated else 77


if __name__ == "__main__":
    sys.exit(main())
