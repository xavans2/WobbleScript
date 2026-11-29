# WobbleScript

WobbleScript is an experimental C#/C-style programming language from Wobblabs.
The project includes a native C++20 compiler, a bytecode format and virtual
machine, a package manager, a command-line debugger, and editor support for
Visual Studio Code and Cursor.

The current version is **26.0.7**, using the `year.major.minor` scheme: 2026,
major version 0, minor release 7. WobbleScript is under active development, so
language and tool behavior may change between releases.

## Download the SDK

The cross-platform GitHub Actions workflow is configured to build 26.0.7 SDKs
and the VS Code package. After this branch is pushed and its workflow succeeds,
download the artifacts from that run:

| Platform | Package |
| --- | --- |
| Windows x64 | [SDK artifact](https://github.com/xavans2/WobbleScript/actions/workflows/ci.yml) |
| Windows ARM64 | [SDK artifact](https://github.com/xavans2/WobbleScript/actions/workflows/ci.yml) |
| macOS Intel (x86-64) | [SDK artifact](https://github.com/xavans2/WobbleScript/actions/workflows/ci.yml) |
| macOS Apple silicon (ARM64) | [SDK artifact](https://github.com/xavans2/WobbleScript/actions/workflows/ci.yml) |
| Linux x64 | [SDK artifact](https://github.com/xavans2/WobbleScript/actions/workflows/ci.yml) |
| Linux ARM64 | [SDK artifact](https://github.com/xavans2/WobbleScript/actions/workflows/ci.yml) |
| VS Code / Cursor | [VSIX package](https://github.com/xavans2/WobbleScript/actions/workflows/ci.yml) |

Artifacts are retained for 90 days; permanent GitHub Release downloads are not
configured. The CI matrix runs tests on Linux x64/ARM64, macOS Intel/ARM64, and
Windows x64. Windows ARM64 is built and packaged without executing tests on the
x64 Windows runner.

For extraction, PATH setup, and platform notes, see the
[SDK quick start](Documentation/QUICKSTART.md).

## Get started

After extracting the SDK, add its `bin` directory to your PATH and open a new
terminal. Check the installation and create a project:

```sh
wobble --version
wobble doctor
wobble new HelloWorld
cd HelloWorld
wobble build .
wobble run Build/HelloWorld.wbc
```

To try the example from a repository checkout:

```sh
wobble run Examples/hello.wbs
```

The SDK ships the compiler and Wobble Virtual Machine (WVM) together in one
`WobbleScript` executable. Compiled `.wbc` bytecode needs a compatible WVM.
Use `wobble --help` for the full command list.

## Language and examples

The language supports classes and functions, static type checking, arrays,
modules and multi-file projects, diagnostics, bytecode compilation, and
debugging. The language specification and runnable programs are in
[`Specification/`](Specification/) and [`Examples/`](Examples/).

Useful commands include:

```sh
wobble check Examples/hello.wbs
wobble compile Examples/hello.wbs -o hello.wbc
wobble disassemble hello.wbc
wobble debug Examples/Debugger/main.wbs
wobble build Examples/MultiFileProject/ --release
wobble format Examples/hello.wbs
wobble format --check .
```

See the [VM guide](VM/README.md), [bytecode format](Compiler/Bytecode/WBC_FORMAT.md),
[debugger guide](VM/Debugger/README.md), and
[optimizer guide](Compiler/Optimizer/README.md) for implementation details.

Generate searchable Markdown and offline HTML documentation with
`wobble docs generate . --format all`; inspect comments and references with
`wobble docs check .`. See the
[documentation generator guide](Documentation/GENERATOR.md) for tags,
configuration, package and built-in API docs, examples, and templates.

Format source files in place with `wobble format file.wbs` or a project tree
with `wobble format .`; use `--check`, `--diff`, and `--stdout` for CI and
previews. Formatter options are configured per project in
`.wobbleformat.json`. The [formatter guide](Documentation/FORMATTER.md)
documents options and VS Code Format Document, Format Selection, and Format on
Save integration.

The WVM also has an internal C++ worker scheduler for concurrent execution of
independent VM contexts over shared immutable bytecode. Each context owns its
globals and memory; this does not add a WobbleScript `Threading` namespace or
shared objects. See the [concurrency design and benchmark](VM/CONCURRENCY.md).

## Language benchmark

The WVM performance work reduces overhead in its interpreter loop and
specializes common bytecode patterns:

- The VM combines local integer increments, constant additions or subtractions,
  and integer comparisons followed by conditional branches into quickened
  operations during non-debug execution.
- Quickened operations check that locals contain `int64` values and fall back
  to regular bytecode for other types. Debugger runs keep single-instruction
  stepping.
- Each call frame caches its function's valid instruction range, avoiding
  repeated function-metadata lookups in the interpreter loop and jump checks.
- Operand stack `push`, `pop`, and `peek` operations are inline, removing
  out-of-line calls from frequent VM operations while retaining bounds checks.

The latest cross-language run measured 0.048508 s for WobbleScript and
0.083012 s for Python (1.71× faster on this workload). Each result is the
median of five runs on an Intel Mac; process startup is included and
compilation is excluded. A separate paired comparison alternated 30 runs of
the 26.0.4 and 26.0.5 binaries on the same machine: 26.0.4 measured 0.047696 s
and 26.0.5 measured 0.046949 s, a 1.57% improvement. Both runs returned the
same checksum, `1330331766`; median peak RSS was 4,673,536 and 4,677,632 bytes
respectively. The previous unquickened measurement was 0.055461 s; quickening
was already present in 26.0.4. See the [paired results](benchmarks/results/version-comparison.json).

| Language | Median runtime | Comparison |
| --- | ---: | --- |
| WobbleScript | 0.048508 s | baseline |
| Python | 0.083012 s | WobbleScript is about 1.71× faster |
| C++ | 0.007332 s | about 6.62× faster than WobbleScript |
| C | 0.007272 s | about 6.67× faster than WobbleScript |

All 12 project tests passed after these VM changes. The profiler measured
5,250,048 dispatches for the matching checksum. `PUSH_INT` and `LOAD_LOCAL`
were the most frequent and expensive opcodes; `LOAD_LOCAL -> PUSH_INT` was the
most common adjacent pair (750,006 occurrences). These hot sequences are
handled by the existing guarded quickening. The final normal-path loop uses a
separate compile-time profiled/unprofiled path, so normal dispatch avoids a
profiler check on each instruction. The instrumented profile run took 867.823
ms and is for diagnosis only. The full [benchmark report](benchmarks/results/README.md)
also records a separate 0.029846 s CLI startup probe and the profiler JSON.

These numbers describe one workload on one machine, not overall language
performance.

![Runtime comparison chart](benchmarks/results/runtime.svg)

Peak resident memory is shown separately. It includes each runtime's baseline
memory use and does not measure allocation-heavy programs.

![Peak memory comparison chart](benchmarks/results/memory.svg)

The 24-language comparison is incomplete: 11 toolchains were not available or
could not be built on this Intel Mac. See the [full benchmark report](benchmarks/results/README.md),
[raw measurements](benchmarks/results/results.csv), and [reproduction script](benchmarks/run.py)
for methodology, missing languages, and per-language results.

## Runtime profiler

Profile a WobbleScript program with `wobble run program.wbs --profile`. Use
`--profile-functions`, `--profile-opcodes`, `--profile-memory`, or
`--profile-threads` for selected report sections; `--profile-all` prints the
complete report. Add `--profile-json profile.json` to export schema-versioned
data. Profiling is disabled by default and bypasses quickened bytecode while it
collects exact opcode counts. See the [profiler guide](VM/Profiler/README.md)
for report fields, overhead, and scheduler metrics.

## VS Code and Cursor

The VS Code extension provides `.wbs` syntax highlighting, snippets, IntelliSense,
compiler diagnostics, formatter-backed Format Document and Format Selection,
project support, SDK selection, documentation generation and preview, and
commands for running, checking, compiling, building, debugging, and package
management. It also contributes a WobbleScript file icon theme.

The extension is packaged by [GitHub Actions](https://github.com/xavans2/WobbleScript/actions/workflows/ci.yml):
download the VSIX artifact from the latest successful run,
then install it using **Extensions: Install from VSIX...**. It is not currently
published on the Visual Studio Marketplace. For local development, open
[`EditorSupport/vscode`](EditorSupport/vscode/README.md) in VS Code, run `npm ci`,
and press **F5** to launch the Extension Development Host.

Format on Save works when enabled with VS Code's standard `editor.formatOnSave`
setting. Project formatting settings can be placed in `.wobbleformat.json`.
The underlying language features use VS Code providers backed by the compiler
CLI and a workspace symbol scanner; a standalone JSON-RPC LSP server is not
currently shipped. The debugger remains the interactive CLI debugger, so VS Code
breakpoints, call-stack, and variable panels are not connected.

## Package manager

The CLI supports package manifests and archives, semantic-version constraints,
per-project installs, a reproducible `wobble.lock`, and a global cache. The
current registry workflow uses a local filesystem registry; hosted registry
transport is not available. See the [package manager guide](Documentation/PACKAGES.md)
for commands, configuration, and security details.

## Windows, input, and GPU features

`Wm` windows and `InputManager` events use the optional SDL2 backend. Builds
without SDL2 still provide the compiler and VM, but cannot open desktop windows
or receive physical device events. Check `wobble doctor` and see the
[platform notes](Documentation/PLATFORMS.md) for build dependencies and limits.
Wm drawing uses the `Wm.Open(width, height)` dimensions as its logical canvas
and stretches it to fill the window as the user resizes it. Fullscreen and
borderless modes fill the active display; returning to windowed mode restores
the previous window size and position.

GPU compute is exposed as a C++ API, not as a WobbleScript rendering system.
The [Compute RHI](Library/Gpu/ComputeRHI.hpp) provides buffers, compute kernels,
dispatch, and readback. A C++ example is in
[`Examples/gpu_compute.cpp`](Examples/gpu_compute.cpp).

## Build from source

Requirements: CMake 3.20 or newer and a C++20 toolchain. Configure and build
with the preset matching the host machine:

| Host | Preset |
| --- | --- |
| Windows x64 | `windows-release` |
| macOS Intel | `macos-intel-release` |
| macOS Apple Silicon | `macos-arm-release` |
| Linux x64 | `linux-release` |

For example, on Apple Silicon:

```sh
cmake --preset macos-arm-release
cmake --build --preset macos-arm-release
ctest --preset macos-arm-release
cpack --config out/build/macos-arm-release/CPackConfig.cmake
```

Linux ARM64 and Windows ARM64 packages are built by CI. Additional presets,
cross-toolchain requirements, and platform-specific notes are documented in
[`Documentation/PLATFORMS.md`](Documentation/PLATFORMS.md).

## Current limitations

- There is no project license yet. Do not redistribute the source or SDK until
  licensing and third-party dependency terms have been chosen.
- SDK CI artifacts expire after 90 days. GitHub Releases, code signing, and
  macOS notarization are not configured.
- The compiler and WVM ship as one executable; there are no standalone runtime
  libraries or native `.exe`/`.app` application bundler.
- VS Code uses native extension providers rather than a standalone LSP process;
  cross-file compiler diagnostics and editor protocol cancellation are limited.
- VS Code Debug Adapter Protocol support is not implemented.
