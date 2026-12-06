#!/usr/bin/env python3
"""Compare public Base64 decoders with equivalent owned-output SSSE3 C on Linux x86-64."""
import argparse
import base64
import hashlib
import json
import os
from pathlib import Path
import random
import shutil
import statistics
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'benchmarks/performance'))
import suite

MIXED = (16, 18, 255, 254, 2048, 2047, 4094, 4096)
WORKLOADS = {
    'mixed': (MIXED, 262144),
    'short': ((2, 3, 4, 7, 8, 15, 16, 31), 1048576),
    'large': ((8190, 8192, 16382, 16384, 32766, 32768, 65534, 65536), 16384),
}
C_FLAGS = ['-std=c11', '-O3', '-DNDEBUG', '-ffp-contract=off']
BOLT_FLAGS = ['--release', '--backend', 'llvm', '--require-native', '--rebuild']


def expected(digits, rounds):
    alphabets = (b'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/',
                 b'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_')
    decoded = []
    input_bytes = 0
    for slot, count in enumerate(digits):
        alphabet = alphabets[slot % 2]
        text = bytes(alphabet[(i * 29 + (i >> 3) + slot * 11) & 63] for i in range(count))
        padded = text + b'=' * ((-count) % 4)
        decoded.append(base64.b64decode(padded, altchars=b'-_', validate=True))
        input_bytes += count if slot % 2 else len(padded)
    checksum = 0
    for i in range(rounds):
        buf = decoded[i & 7]
        checksum += len(buf) + buf[0] + buf[i * 17 % len(buf)] + buf[-1]
    return str(checksum), input_bytes * (rounds // 8), sum(map(len, decoded)) * (rounds // 8)


def materialize(folder, digits, rounds, c_source=None):
    bolt = (ROOT / 'benchmarks/performance/cases/base64-decode.bolt').read_text()
    old = ROOT / 'benchmarks/results/native-c-linux-x64-2026-12-06-round7.json'
    kernel = json.loads(old.read_text())['focus']['base64_equivalent_xor_c']
    c = kernel['xor_c_source']
    assert hashlib.sha256(c.encode()).hexdigest() == kernel['xor_c_source_sha256']
    if c_source:
        c = c_source.read_text()
    values = ', '.join(map(str, digits))
    prior = ', '.join(map(str, MIXED))
    assert bolt.count(prior) == c.count(prior) == 1
    assert bolt.count('round < 4096;') == c.count('round < 262144;') == 1
    bolt = bolt.replace(prior, values).replace('round < 4096;', f'round < {rounds};')
    c = c.replace(prior, values).replace('round < 262144;', f'round < {rounds};')
    size = (max(digits) + 3) // 4 * 4
    assert c.count('texts[8][4096], out[3072]') == 1
    c = c.replace('texts[8][4096], out[3072]', f'texts[8][{size}], out[{size * 3 // 4}]')
    (folder/'source.bolt').write_text(bolt)
    (folder/'source.c').write_text(c)


def comparison(folder, name, args, compilers):
    digits, rounds = WORKLOADS[name]
    checksum, input_bytes, output_bytes = expected(digits, rounds)
    folder.mkdir()
    materialize(folder, digits, rounds, args.c_source)
    programs = {}
    for key, cc in compilers.items():
        program = folder / key
        if key in ('before', 'bolt'):
            cmd = [cc, 'compile', 'source.bolt', *BOLT_FLAGS, '-o', str(program)]
        else:
            cmd = [cc, *C_FLAGS, 'source.c', '-o', str(program)]
        if args.build_lock:
            cmd = ['flock', args.build_lock, *cmd]
        subprocess.run(cmd, cwd=folder, stdout=sys.stderr, check=True)
        programs[key] = program
    seed = 934119 + list(WORKLOADS).index(name)
    rng = random.Random(seed)
    times = {k: [] for k in programs}
    orders = []
    for r in range(-args.warmups, args.runs):
        order = list(programs)
        rng.shuffle(order)
        for key in order:
            t = suite.checked_run(programs[key], checksum, 120)
            if r >= 0:
                times[key].append(t)
        if r >= 0:
            orders.append(order)
    stats = {k: {**suite.describe(v), 'elf_sha256': suite.sha256_file(programs[k])} for k, v in times.items()}
    ratios = {k: {'estimate':statistics.median(times['bolt'])/statistics.median(v),
                  'ci95':suite.paired_median_interval(v,times['bolt'],seed)} for k,v in times.items() if k != 'bolt'}
    print(name, {k:round(v['median_ms'],3) for k,v in stats.items()}, file=sys.stderr, flush=True)
    return {'digits':digits, 'decode_calls':rounds, 'input_bytes':input_bytes, 'output_bytes':output_bytes,
            'expected_stdout':checksum, 'seed':seed, 'measurement_order':orders, 'profiles':stats, 'bolt_over':ratios,
            'source_sha256':{ext:suite.sha256_file(folder/('source.'+ext)) for ext in ('bolt','c')}}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('previous_bolt')
    parser.add_argument('current_bolt')
    parser.add_argument('clang')
    parser.add_argument('gcc')
    parser.add_argument('--runs', type=int, default=25)
    parser.add_argument('--warmups', type=int, default=3)
    parser.add_argument('--cases', choices=WORKLOADS, nargs='+', default=list(WORKLOADS))
    parser.add_argument('--c-source', type=Path, help='optional owned-output sustained C fixture with a different decoding kernel')
    parser.add_argument('--build-lock', help='optional flock file for builds on a shared host')
    parser.add_argument('--keep-builds', type=Path, help='retain executables and generated sources in a new directory')
    args = parser.parse_args()
    tools = dict(before=args.previous_bolt, bolt=args.current_bolt, clang=args.clang, gcc=args.gcc)
    compilers = {k:Path(shutil.which(v) or v).resolve(strict=True) for k,v in tools.items()}
    data = {'warmups':args.warmups,'runs':args.runs,'cpu_affinity':sorted(os.sched_getaffinity(0)),
            'tool_sha256':{k:suite.sha256_file(v) for k,v in compilers.items()},
            'versions':{k:subprocess.check_output([v,'--version'],text=True).splitlines()[0] for k,v in compilers.items()},
            'c_flags':C_FLAGS,'bolt_flags':BOLT_FLAGS,'cases':{}}
    with tempfile.TemporaryDirectory() as tmp:
        folder = args.keep_builds.resolve() if args.keep_builds else Path(tmp)
        if args.keep_builds:
            folder.mkdir(parents=True)
        for name in args.cases:
            data['cases'][name] = comparison(folder/name,name,args,compilers)
    json.dump(data,sys.stdout,indent=2)
    print()


if __name__ == '__main__':
    main()
