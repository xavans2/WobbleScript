# WobbleScript language benchmark

Date: 2026-11-29T13:50:44Z
Machine: `Darwin Toms-MacBook-Intel.local 25.5.0 Darwin Kernel Version 25.5.0: Mon Apr 27 20:31:18 PDT 2026; root:xnu-12377.121.6~2/RELEASE_X86_64 x86_64`
Workload: 250,000 recurrence iterations; 5 runs (median).

## Results

![Runtime chart](runtime.svg)

![Peak memory chart](memory.svg)

| Language | Median runtime (s) | Median peak RSS (MiB) | Speed comparison |
|---|---:|---:|---|
| C | 0.006783 | 0.63 | 8.18× faster than WobbleScript |
| C++ | 0.006934 | 0.64 | 8.00× faster than WobbleScript |
| Rust | 0.007748 | 0.70 | 7.16× faster than WobbleScript |
| Perl | 0.028486 | 2.52 | 1.95× faster than WobbleScript |
| AWK | 0.034223 | 0.86 | 1.62× faster than WobbleScript |
| WobbleScript | 0.055461 | 4.42 | baseline |
| Python | 0.080868 | 6.32 | WobbleScript 1.46× faster |
| Visual Basic .NET | 0.087664 | 28.65 | WobbleScript 1.58× faster |
| C# | 0.088832 | 28.76 | WobbleScript 1.60× faster |
| TypeScript | 0.089647 | 33.96 | WobbleScript 1.62× faster |
| JavaScript | 0.089911 | 33.99 | WobbleScript 1.62× faster |
| Ruby | 0.168932 | 11.52 | WobbleScript 3.05× faster |
| Java | 0.286060 | 22.61 | WobbleScript 5.16× faster |
| Tcl | 0.286364 | 4.66 | WobbleScript 5.16× faster |

## Method

250000 bounded int64 add/branch recurrence iterations; same expected final value

child process wall clock includes runtime startup; compilation excluded; median of repeated runs

C/C++ -O3; Rust -O; Swift -O; .NET Release; WobbleScript -O2; Java JIT; others interpreted/runtime defaults

The WVM quickens guarded int64 local arithmetic, increment, and compare/branch sequences during execution. Non-int64 values fall back to the original bytecode, and debugger runs retain single-instruction stepping.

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
