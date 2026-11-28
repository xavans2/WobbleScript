# WobbleScript Debugger

The WVM debugger is an API-first controller with a terminal front end. It uses
the existing bytecode VM; a debugger-disabled run takes only a null-pointer
check in the instruction loop. Debug builds write WBC v2 debug metadata.
`BytecodeReader` continues to read WBC v1 files, but those files have no local
variable metadata and cannot be source-debugged.

## Start a session

```bash
cmake -S . -B build -DCMAKE_CXX_COMPILER=clang++
cmake --build build
./build/Compiler/WobbleScript debug Examples/Debugger/main.wbs
```

The CLI pauses at program entry so you can set breakpoints before continuing.
It accepts source files, project directories, `.wbsproj` files, and debug-enabled
`.wbc` files. Build projects with `--debug` (the default) to include variable
metadata. `--release` omits that metadata; instruction source locations remain
in the format for normal runtime diagnostics.

## Commands

| Command | Action |
| --- | --- |
| `break 14` | Add a breakpoint in the default source file |
| `break Player.wbs:14 if health > 0` | Add a conditional source breakpoint |
| `breakpoints` | List ids, enabled state, conditions, and hit counts |
| `delete 1`, `disable 1`, `enable 1` | Manage a breakpoint |
| `continue` | Run until a breakpoint, error, or termination |
| `step` | Execute one bytecode instruction, entering calls |
| `next` | Step over a call to the next source location |
| `finish` | Run until the selected frame returns |
| `pause` | Report that the CLI is already paused; API clients may request an async pause |
| `stack` | Show call frames and operand stack |
| `frame 1` | Select a caller frame for inspection |
| `locals`, `globals` | Inspect visible locals or global values |
| `print player.health` | Evaluate a read-only expression |
| `memory` | Show allocation totals and live handles |
| `bytecode` | Disassemble the selected function |
| `source` | Show source lines around the pause |
| `restart`, `stop`, `help` | Restart, terminate, or list commands |

Line breakpoints use exact normalized source file and line matches. They stop on
the first instruction mapped to that line and will not retrigger for every
instruction generated from that same source line. Conditions count line hits
and are evaluated without executing WobbleScript bytecode.

## Read-only expressions

The evaluator supports visible identifiers, integer/float/string/bool/null
literals, parentheses, object fields, vector components, array indexing and
`.Length`, unary `+`/`-`/`!`, arithmetic, comparisons, equality, `&&`, `||`, and
string concatenation. Function calls, assignment, allocation, freeing, pointer
dereference, and arbitrary side effects are rejected. Invalid array handles
and bounds are reported as inspection errors without changing the VM.

## API

`VM/Debugger/Debugger.hpp` exposes `DebuggerController`, breakpoint management,
execution states/actions, pause snapshots, and thread-safe `requestPause()` /
`resume()` operations. Run the VM on a worker thread for an external debugger;
use `waitUntilPaused()` and inspect the controller's immutable snapshot while
paused. `VM::debugSnapshot()` and `evaluateDebugExpression()` are intended for
the paused VM thread. The controller is UI-agnostic and does not depend on the
VS Code extension or Debug Adapter Protocol.

The CLI supports restart by constructing a fresh VM from the original bytecode
while retaining breakpoint settings and resetting hit counters. API users can
do the same with their retained `Bytecode` value.

## Benchmark

Build and run the standalone VM benchmark with:

```bash
cmake --build build --target DebuggerBenchmark
./build/Tests/DebuggerBenchmark
```

It compares the same 1,000-iteration program with the debugger disabled, with
the controller attached and no breakpoints, and with a line breakpoint that
continues on every loop visit (1,000 pauses per run). Results are local
measurements and vary by build type and hardware. When the debugger is attached with no breakpoint or step,
the instruction loop takes an atomic fast path; with the debugger detached it
retains only the VM's debugger-null check.

## Metadata and limitations

WBC v2 adds an optional versioned debug section containing module/source files,
global declaration locations, function locations, and local/parameter/receiver
names, types, slots, and scope instruction ranges. Each instruction already
stores its bytecode position's source file, line, and column. Source mapping
continues to use those instruction records, including imported source files.

This initial debugger does not implement function breakpoints, arbitrary hit
conditions, nested functions, language structs/enums, or writable expressions.
The language has no pointer dereference expression in the debugger evaluator;
pointer values still show their handle and managed/manual ownership. Memory
inspection reports active allocation records and runtime statistics, but does
not expose raw process addresses or allow changing allocation state. There is
no DAP server or terminal command-history implementation yet. Release bytecode
can display source lines and disassemble instructions but cannot inspect local
names or values.
