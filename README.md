# WobbleScript

WobbleScript is a C#/C-style language under development by Wobblabs. It has
a native C++20 compiler, a versioned portable bytecode format, and the Wobble
Virtual Machine (WVM). This repository also contains project templates, a
debugger, an optimizer, runtime libraries, and VS Code support.

WobbleScript releases use `year.major.minor` versions. For example, `26.0.2`
means year 2026, major version 0, minor release 1.

## SDK downloads

The SDKs for version `26.0.2` were built by [GitHub Actions](https://github.com/xavans2/WobbleScript/actions/runs/46196366957).
Download each platform package from its workflow artifact. GitHub retains these
artifacts for 90 days.

| Platform                    | Package | GitHub Actions artifact |
| --------------------------- | ------- | ----------------------- |
| Windows x64                 | ZIP     | [Download](https://github.com/xavans2/WobbleScript/actions/runs/46196366957/artifacts/15283892273) |
| Windows ARM64               | ZIP     | [Download](https://github.com/xavans2/WobbleScript/actions/runs/46196366957/artifacts/15283379501) |
| macOS Intel (x64)           | ZIP, TAR.GZ | [Download](https://github.com/xavans2/WobbleScript/actions/runs/46196366957/artifacts/15284280865) |
| macOS Apple Silicon (ARM64) | ZIP, TAR.GZ | [Download](https://github.com/xavans2/WobbleScript/actions/runs/46196366957/artifacts/15284320276) |
| Linux x64                   | TAR.GZ  | [Download](https://github.com/xavans2/WobbleScript/actions/runs/46196366957/artifacts/15283542684) |
| Linux ARM64                 | TAR.GZ  | [Download](https://github.com/xavans2/WobbleScript/actions/runs/46196366957/artifacts/15284175969) |

Each artifact includes its SDK archive and SHA-256 checksum. See the
[SDK quick start](Documentation/QUICKSTART.md) for installation and current
platform/runtime limitations.

## VS Code extension

Yes—the VS Code extension is implemented and packaged. Its identifier is
`wobblabs.wobblescript`.

- [Visual Studio Code Marketplace](https://marketplace.visualstudio.com/items?itemName=Wobblabs.wobblescript)
- [Extension source and setup guide](EditorSupport/vscode/README.md)

The extension includes `.wbs` syntax highlighting and a selectable file icon,
snippets, IntelliSense, compiler diagnostics, SDK selection, and commands to
run, check, compile, build, debug, clean, and create projects. The debugger opens the existing CLI
debugger in a terminal; VS Code DAP breakpoints are not wired up yet.

## Package manager

The CLI supports SemVer package constraints, local registry search and
publishing, per-project installs, a reproducible `wobble.lock`, package
archives, and the global cache. Configure the local development registry with
`WOBBLESCRIPT_REGISTRY=/path/to/registry`. Hosted registry transport is not
available yet; see the [package manager guide](Documentation/PACKAGES.md) for
the supported commands, archive format, security behavior, and registry
protocol.

## Build on macOS with Clang

Install CMake and the Xcode Command Line Tools, then build from the repository
root:

```bash
cmake -S . -B build -DCMAKE_CXX_COMPILER=clang++
cmake --build build
ctest --test-dir build --output-on-failure
```

For preset-based builds and SDK packages, use `cmake --preset
macos-intel-release` on an Intel Mac or `cmake --preset macos-arm-release` on
Apple Silicon. See [cross-platform build and installation notes](Documentation/PLATFORMS.md).

The runtime's Hardware Device Interface (HDI) is the shared host boundary for
`Wm` windows and `InputManager` events. Its current native backend uses SDL2;
install SDL2 (`brew install sdl2` on macOS) to enable physical keyboard, mouse,
gamepad, and window support. Without SDL2, WobbleScript still builds, but the
native HDI is unavailable. The compute-only GPU RHI remains separate from
window hosting; the HDI can later expose native surfaces to a rendering RHI.

Parse the example and print its AST:

```bash
./build/Compiler/WobbleScript parse Examples/hello.wbs
```

Run the lexer directly when inspecting tokens:

```bash
./build/Compiler/WobbleScript lexer Examples/hello.wbs
```

Check syntax and semantics:

```bash
./build/Compiler/WobbleScript check Examples/hello.wbs
```

Compile through lexing, parsing, semantic analysis, and bytecode generation:

```bash
./build/Compiler/WobbleScript compile Examples/hello.wbs
./build/Compiler/WobbleScript compile Examples/hello.wbs -o hello.wbc
./build/Compiler/WobbleScript disassemble hello.wbc
./build/Compiler/WobbleScript run hello.wbc
./build/Compiler/WobbleScript run Examples/hello.wbs
./build/Compiler/WobbleScript debug Examples/Debugger/main.wbs
./build/Compiler/WobbleScript compile Examples/hello.wbs -O2 --verbose-opt
./build/Compiler/WobbleScript build Examples/MultiFileProject/ --release
```

Compilation defaults to O0. `build --debug` also defaults to O0 and retains
debug metadata; `build --release` defaults to O2. Select `-O0` through `-O3`
explicitly to override the level. Optimizer passes, validation, statistics,
and benchmark results are documented in
[`Compiler/Optimizer/README.md`](Compiler/Optimizer/README.md).

The runnable examples are in `Examples/`, including `manual_memory.wbs`,
`automatic_memory.wbs`, and `mixed_memory.wbs` for both memory modes.

## Modules and multi-file projects

Import a module or one of its public symbols with `import`; `as` assigns an
alias. `using` imports a namespace's declarations into the current scope.
Imports resolve relative to the importing file first, then under each configured
source directory, so commands do not depend on the shell's current directory.
For example:

```wbs
import Player;
import MathUtils as Utils;
import Player.Character as Character;
using Game.UI;
```

Create `project.wbsproj` at the project root. The supported fields are `name`
and `entry` (required strings), `version`, `sourceDirectories` (array of paths
relative to the project root), `output` (relative WBC output path), `compiler`
(scalar string/number/boolean settings retained as project metadata), and
`dependencies` (module paths resolved under the same source directories).
Unknown JSON fields are ignored. The example project demonstrates the format:

```bash
./build/Compiler/WobbleScript build Examples/MultiFileProject/ --debug
./build/Compiler/WobbleScript run Examples/MultiFileProject/project.wbsproj
```

`build` discovers `.wbs` files in configured source directories and compiles
them into a single bytecode program. `compile Main.wbs` resolves only the entry
file and its import/using dependency closure. Module dependencies are stored in
the merged AST and cycle diagnostics include the import location. Parsed
modules are de-duplicated within a build, and file size plus modification time
are checked before reusing a parsed AST; each CLI compilation starts with a
fresh cache.

Visibility uses `public` and `private`; omitted access keeps the language's
existing default. Private top-level imported members are rejected across source
files. Built-in namespaces (`Core`, `Math`, `Mm`, `Wm`, `UI`, `InputManager`,
`Input`, and `String`) are handled without `.wbs` files and continue to use the
standard-library registry and VM implementations.

Project `compiler` settings are parsed and retained for tooling, but this
release does not change code generation based on those settings. Dependencies
are source module paths, not remote package downloads. The compiler currently
reports duplicate module names and dependency cycles; unused import/dependency
warnings and cross-project package management are not implemented.

The language's standard-library declarations and built-in types are cataloged
in [`Library/StandardLibrary.cpp`](Library/StandardLibrary.cpp). The semantic
analyzer and bytecode generator both use this catalog; runtime-backed entries
are implemented by the VM and the platform runtime.

The interactive debugger's commands, public API, expression subset, bytecode
metadata, and limitations are documented in [`VM/Debugger/README.md`](VM/Debugger/README.md).

### GPU compute from C++

The compute-only RHI is available as a normal C++ API in
[`Library/Gpu/ComputeRHI.hpp`](Library/Gpu/ComputeRHI.hpp). It provides GPU
buffers, compute kernels, dispatch, and readback without a rendering system.
The default macOS backend uses Metal; other hosts can implement the same
`ComputeRHI` interface. Build and run the C++ example on a Metal-capable Mac:

```bash
cmake --build build --target GpuComputeExample
./build/GpuComputeExample
```

See [`Examples/gpu_compute.cpp`](Examples/gpu_compute.cpp) for a complete
compute-kernel example.

The default output replaces `.wbs` with `.wbc`. WBC versions 1 and 2 use
versioned, fixed-width, little-endian fields. The format, stack effects, and calling convention are documented in
[`Compiler/Bytecode/WBC_FORMAT.md`](Compiler/Bytecode/WBC_FORMAT.md).
The VM runtime model, memory handles, and supported opcodes are described in
[`VM/README.md`](VM/README.md).

Run with `--memory-stats` to inspect heap usage:

```bash
./build/Compiler/WobbleScript run Examples/automatic_memory.wbs --memory-stats
```

## Semantic rules in v0.1

- `int` widens implicitly to `float` or `double`; `float` widens to `double`.
  Narrowing conversions are rejected.
- Arrays require matching element types. Array indexes must be `int`.
- Array values expose a read-only integer `.Length` property.
- Arithmetic operators require numeric operands; `%` requires `int` operands.
  `+` also concatenates two strings. Logical operators require `bool` operands.
- Conditions must be `bool`. Equality accepts matching types or mixed numeric
  types; ordering comparisons require numeric operands.
- Duplicate declarations in one scope and variable shadowing in nested scopes
  are rejected. Variables in nested blocks do not escape those blocks.
- `print`, `warn`, `err`, `input`, `toInt`, `toFloat`, and `toString` are
  built-in functions. `print` accepts any values and stringifies each argument;
  `warn` writes yellow ANSI text and `err` writes red ANSI text.
- `Math` provides `Sin`, `Cos`, `Tan`, `Sqrt`/`sqrt`, `Pow`, `Abs`, `Floor`,
  `Ceil`, `Round`, `Log`, `Exp`, `Min`, `Max`, `Random`, and `RandomRange`.
  Math functions return `double`. `Random()` returns a value in `[0, 1)`;
  `RandomRange(min, max)` returns a value in `[min, max)` and requires finite
  numeric bounds with `min <= max`.
- `using InputManager;` enables keyboard, mouse, and gamepad queries. Call
  `InputManager.Update()` once per frame, then query `key(KeyCode.Space)` or
  `Input.Stick(0).Read.X`. Stick IDs use 0/1 for the first gamepad, 3/4 for the
  second, and continue in pairs. SDL2 is used when available.
- `var` stores any runtime value and may change type after assignment. `int8`,
  `int16`, `int32`, and `int64` are signed integer types; narrowing is explicit
  (for example `int8(127)`) and checked at runtime. `bin("1010")` creates a
  length-independent binary value; `int8(binValue)` converts it to a checked
  signed integer.
- `Vector2(x, y)`, `Vector3(x, y, z)`, `Vector4(x, y, z, w)`, and
  `Color(r, g, b, a)` create component values. Components use `.X`, `.Y`, `.Z`,
  `.W` (or `.R`, `.G`, `.B`, `.A` for colors). Matching vectors support `+` and
  `-`.
- `using Wm;` enables `Wm.isAvailable`, `Wm.Open(width, height).Mode<Windowed>()`, with
  `Fullscreen` and `Borderless` as the other modes. `UI.OnScroll(handler)`
  registers a `func void` handler with parameters `(int mouseX, int mouseY,
float scrollSpeed)`. Call `InputManager.Update()` in the frame loop to pump
  SDL events. `Wm.isOpen` pumps events and reports whether the window remains
  open, so it can drive a loop such as `while (Wm.isOpen) { ... }`.
  Check `Wm.isAvailable` before opening a window on builds where SDL2 is
  optional. `InputManager.WaitForInput()` blocks until a device event arrives.
  `Wm.OnQuit() { ... }` registers a no-argument handler that runs after the
  window close event. Handlers can read namespace globals, but do not capture
  function locals or a class receiver. Scroll coordinates are screen-based
  without a Wm window and window-relative after `Wm.Open`.
- Constructor arguments are parsed and their expressions are analyzed, but the
  current AST has no constructor declarations to validate against.

## Run the tests

```bash
ctest --test-dir build --output-on-failure
```

The lexer prints each token's type, decoded value, filename, line, and column.
The parser prints a tree view of the AST. Compiler and runtime diagnostics
include a category, file path, line, column, and specific description. Errors
are red and stop compilation; warnings are yellow and do not prevent compiling
or running. Color is enabled in terminals and can be disabled with `NO_COLOR`.

## VS Code and Cursor syntax highlighting

Editor support for `.wbs` is in [`EditorSupport/vscode`](EditorSupport/vscode/README.md).
To try it from the repository, open the workspace in VS Code or Cursor and
press **F5** with **Run WobbleScript IntelliSense** selected. To install the
packaged extension instead, use **Extensions: Install from VSIX...** and choose
the VSIX linked above. Set `wobblescript.sdkPath` to the extracted SDK folder
to enable compiler-backed commands.

## Current distribution limits

The compiler and WVM are shipped together in one executable. Compiled `.wbc`
programs need a compatible WVM; native `.exe`/`.app` bundling and
`wobble format` are not implemented. SDL2 is optional, so a build without SDL2
cannot open Wm windows. The SDK and extension have not been published, signed,
or notarized, and the project license has not been selected. Review [packaging
and release notes](Documentation/RELEASES.md) before redistributing anything.
