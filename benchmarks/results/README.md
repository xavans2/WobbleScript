# WobbleScript language benchmark

Date: 2026-11-29T12:30:30Z  
Machine: `Darwin Toms-MacBook-Intel.local 25.5.0 Darwin Kernel Version 25.5.0: Mon Apr 27 20:31:18 PDT 2026; root:xnu-12377.121.6~2/RELEASE_X86_64 x86_64`  
Workload: 250,000 recurrence iterations; 5 runs (median).

## Results

![Runtime chart](runtime.svg)

![Peak memory chart](memory.svg)

| Language | Median runtime (s) | Median peak RSS (MiB) | Relative to WobbleScript |
|---|---:|---:|---:|
| C | 0.007242 | 0.63 | 64.40× faster |
| C++ | 0.007467 | 0.64 | 62.45× faster |
| Rust | 0.008228 | 0.70 | 56.68× faster |
| Perl | 0.029358 | 2.54 | 15.88× faster |
| AWK | 0.034807 | 0.86 | 13.40× faster |
| Python | 0.081809 | 6.32 | 5.70× faster |
| Visual Basic .NET | 0.091642 | 28.80 | 5.09× faster |
| C# | 0.093212 | 28.95 | 5.00× faster |
| TypeScript | 0.093340 | 33.95 | 5.00× faster |
| JavaScript | 0.094251 | 34.32 | 4.95× faster |
| Ruby | 0.175884 | 11.83 | 2.65× faster |
| Tcl | 0.293765 | 4.65 | 1.59× faster |
| Java | 0.297871 | 22.61 | 1.57× faster |
| WobbleScript | 0.466346 | 4.53 | 1.00× faster |

## Method

250000 bounded int64 add/branch recurrence iterations; same expected final value

child process wall clock includes runtime startup; compilation excluded; median of repeated runs

C/C++ -O3; Rust -O; Swift -O; .NET Release; WobbleScript -O2; Java JIT; others interpreted/runtime defaults

Every implementation must print the same final checksum; a mismatched result is rejected. The measured process wall time includes runtime startup. C/C++/Rust/Swift/.NET/WobbleScript are compiled before timing; JVM warm-up is included. Peak resident set size uses each child process's OS resource usage report and includes runtime baseline.

## Limitations

This is one small integer-loop workload on one Intel Mac. It does not measure compilation speed, allocation-heavy programs, concurrency, I/O, graphics, or cross-machine performance. Different compilers and runtimes have different versions and optimization strategies. Treat this as a reproducible local comparison, not a general language ranking.

## The 24-language comparison set

The comparison set is drawn from widely used languages listed in the current TIOBE top 50 and next 50. Of those 24, only languages with measured rows above have local results. The rest are listed as not measured in `results.json`; no estimates are charted as results.

Homebrew did not install the missing toolchains on this Intel Mac: its current setup reports Intel macOS as unsupported, the batch install encountered an ARM-only OpenJDK requirement, and the proposed install also involved many dependency upgrades. No packages were installed. Swift was also skipped because its compiler and installed SDK versions do not match.

| Language | Status |
|---|---|
| Python | measured |
| C | measured |
| Java | measured |
| C++ | measured |
| C# | measured |
| JavaScript | measured |
| Go | not measured |
| Rust | measured |
| PHP | not measured |
| Fortran | not measured |
| Perl | measured |
| Swift | not measured |
| Visual Basic .NET | measured |
| R | not measured |
| Dart | not measured |
| Julia | not measured |
| Ruby | measured |
| Lua | not measured |
| Kotlin | not measured |
| Scala | not measured |
| Haskell | not measured |
| TypeScript | measured |
| Tcl | measured |
| AWK | measured |

## Reproduce

Build the compiler first if `build/Compiler/WobbleScript` does not exist:

```sh
cmake -S . -B build
cmake --build build
python3 benchmarks/run.py
```
