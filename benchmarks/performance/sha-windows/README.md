# SHA-2 against Windows CNG

Each process hashes 24 evolving 32 KiB buffers, summing a different digest byte each round. Python's `hashlib` independently gives 3358 for SHA-256 and 3659 for SHA-512. The C program uses the default Windows BCrypt provider. The Bolt program uses the standard library SHA implementation.

Run from the repository root in PowerShell, with Clang and a Release Bolt SDK on PATH.

```powershell
clang -std=c11 -O3 -DNDEBUG benchmarks/performance/sha-windows/sha2.c -lbcrypt -o "$env:TEMP/sha-cng.exe"
bolt compile benchmarks/performance/sha-windows/sha2.bolt --release --backend llvm --require-native -o "$env:TEMP/sha-bolt.exe"
foreach ($bits in 256, 512) {
    python benchmarks/performance/compare.py --name "sha$bits-cng" --baseline "$env:TEMP/sha-cng.exe" --candidate "$env:TEMP/sha-bolt.exe" --baseline-arg $bits --candidate-arg $bits --warmup 3 --runs 15 --json "$env:TEMP/sha$bits.json"
}
```

For a before/after comparison, compile the same source with each SDK into separate directories and pass those executable paths to the same runner. The timing includes process startup, hashing, provider setup for C, and output. These short runs can be sensitive to startup and scheduling.

On a Windows x64 Ryzen 9 7900X, the median times for SHA-256 were 78.60 ms with the previous Bolt build, 13.39 ms with the updated build and 11.54 ms with BCrypt from C. SHA-512 took 129.89, 21.45 and 15.37 ms respectively. The three executables rotated through the same 15 measured rounds after three warmups on logical CPU 10. The paired 95% interval for updated Bolt time divided by C time was 1.08–1.44 for SHA-256 and 0.95–1.77 for SHA-512. [Raw measurements](../../results/stdlib-sha2-bcrypt-windows-x64.json)
