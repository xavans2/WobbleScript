# WobbleScript language benchmark

Date: 2026-11-29T14:45:36Z
Machine: `Darwin Toms-MacBook-Intel.local 25.5.0 Darwin Kernel Version 25.5.0: Mon Apr 27 20:31:18 PDT 2026; root:xnu-12377.121.6~2/RELEASE_X86_64 x86_64`
Workload: 250,000 recurrence iterations; 5 runs (median).

## Results

![Runtime chart](runtime.svg)

![Peak memory chart](memory.svg)

| Language | Median runtime (s) | Median peak RSS (MiB) | Speed comparison |
|---|---:|---:|---|
| C | 0.007272 | 0.63 | 6.67× faster than WobbleScript |
| C++ | 0.007332 | 0.64 | 6.62× faster than WobbleScript |
| Rust | 0.008026 | 0.70 | 6.04× faster than WobbleScript |
| Perl | 0.028935 | 2.52 | 1.68× faster than WobbleScript |
| AWK | 0.034863 | 0.86 | 1.39× faster than WobbleScript |
| WobbleScript | 0.048508 | 4.45 | baseline |
| Python | 0.083012 | 6.37 | WobbleScript 1.71× faster |
| TypeScript | 0.092068 | 34.07 | WobbleScript 1.90× faster |
| Visual Basic .NET | 0.092309 | 28.86 | WobbleScript 1.90× faster |
| JavaScript | 0.093346 | 33.81 | WobbleScript 1.92× faster |
| C# | 0.097244 | 28.90 | WobbleScript 2.00× faster |
| Ruby | 0.188694 | 12.00 | WobbleScript 3.89× faster |
| Tcl | 0.292763 | 4.62 | WobbleScript 6.04× faster |
| Java | 0.303285 | 22.59 | WobbleScript 6.25× faster |

## Method

250000 bounded int64 add/branch recurrence iterations; same expected final value

child process wall clock includes runtime startup; compilation excluded; median of repeated runs

C/C++ -O3; Rust -O; Swift -O; .NET Release; WobbleScript -O2; Java JIT; others interpreted/runtime defaults

The WVM quickens guarded int64 local arithmetic, increment, and compare/branch sequences during execution. Non-int64 values fall back to the original bytecode, and debugger runs retain single-instruction stepping.

Every implementation must print the same final checksum; a mismatched result is rejected. The measured process wall time includes runtime startup. C/C++/Rust/Swift/.NET/WobbleScript are compiled before timing; JVM warm-up is included. Peak resident set size uses each child process's OS resource usage report and includes runtime baseline.

A separate `WobbleScript --version` process-startup probe measured 0.029846 s median over 5 runs. This CLI startup probe does not replace the workload timing, which still includes startup.

The profiler observed 5,250,048 bytecode dispatches for the same checksum. The instrumented profiler run took 867.823 ms; do not compare that instrumented duration with the unprofiled language benchmark. Raw function/opcode/pair data is in `profiler.json`.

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
