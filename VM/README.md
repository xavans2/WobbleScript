# Wobble Virtual Machine

The VM consumes the structured `Bytecode` produced by the compiler or returned
by `BytecodeReader`. `VirtualMachine::run()` starts at the module's entry
function and dispatches one instruction at a time. Runtime failures throw a
`RuntimeError` with the instruction's source file, line, and column when the WBC
debug location is available.

## Runtime model

- The operand stack stores tagged `RuntimeValue` variants: signed 64-bit
  integers, 32-bit floats, 64-bit doubles, booleans, strings, null, or a typed
  heap handle.
- Each `CallFrame` owns a fixed local-slot vector and its own instruction
  pointer. Calls preserve the caller's operand values below the callee's stack
  base. Recursion is supported and defaults to a maximum depth of 1024 frames.
- The operand stack defaults to a limit of one million values. Both limits can
  be changed through `VMOptions`.
- Arrays, objects, and pointer cells are stored in a VM-owned heap and
  referenced by opaque handles. Allocation records track size, type, element
  count, owner, source location, and mark state. Field, pointer, and index
  operations validate handles, null state, class, and bounds. A 64 MiB
  per-allocation limit prevents unreasonable requests.
- Manual ownership is the default. `new int`, `new int[n]`, and `new Class()`
  in a pointer context create manual pointers; `delete` releases them. A freed
  handle cannot be reused, and double free and use-after-free raise runtime
  errors. Manual allocations are never swept while the program runs.
- `using Mm;` enables managed ownership for ordinary object and array
  allocations. The non-moving mark-and-sweep collector traces the operand
  stack, globals, every active frame's locals, and references in heap arrays
  and fields. It runs through `Mm.collect()` or after the configurable
  `VMOptions::managedCollectionThreshold` (default 64 managed allocations).
  Explicit pointer allocations stay manual when `Mm` is imported. `delete`
  cannot free managed allocations. The VM runs a final collection at shutdown.
- `Mm` provides `collect()`, `getAllocatedBytes()`, `getObjectCount()`, and
  `getCollectionCount()`. These counts report live managed allocations. VM
  statistics also track manual bytes, peak bytes, total allocations and
  deallocations, and collection count. `run <program> --memory-stats` prints
  the statistics after execution.
- `print` and `input` use the VM's injected streams; the CLI uses standard input
  and output. The compiler calls `toString` for each source argument to
  `print`, and the native `print` implementation also safely formats values
  from hand-authored bytecode.
- `warn` and `err` stringify each argument and write a yellow (`33`) or red
  (`31`) ANSI line to the VM output stream. `Math` exposes trigonometry,
  square root, power, absolute value, rounding, logarithm, exponent, min/max,
  and random functions. `Math.Random()` returns `[0,1)` and
  `Math.RandomRange(min,max)` returns `[min,max)` for finite ordered bounds.
- `using InputManager;` enables `key(keyCode)` state checks and
  `WaitForInput()`. Call `InputManager.Update()` once per game frame to refresh
  the pressed/released snapshots. Key codes are exposed as `KeyCode.Space`,
  `KeyCode.MouseLeft`, and `KeyCode.GamepadA`. `Input.Stick(id).Read.X/Y` returns
  normalized float axes; IDs 0/1 are the first controller's left/right sticks,
  3/4 the second's, then 6/7, and so on. Stick Y follows SDL's convention:
  upward is negative. The shared HDI initializes input without opening a window;
  `Wm.Open` creates the window on that same event source. SDL2 is the current
  native HDI backend. Builds without SDL2 retain the API but have no physical
  device input or window support.

## Calling convention

Arguments are evaluated left-to-right and pushed in source order. `CALL id,
argc` removes those values. Free-function parameters begin at local slot 0.
Methods reserve local slot 0 for the receiver and start explicit parameters at
slot 1; their `argc` includes the receiver. A user call creates a frame with the
function's declared `localCount`. `RETURN 0` returns no value, while
`RETURN 1` returns the top stack value to the caller. `__entry` is run first and
invokes `Main.Program.Main()` when the compiler generated that entry.

## Opcode coverage

The VM handles every opcode currently declared in `Compiler/Bytecode/Opcode.hpp`:

`PUSH_INT`, `PUSH_FLOAT`, `PUSH_DOUBLE`, `PUSH_BOOL`, `PUSH_STRING`,
`PUSH_NULL`, `PUSH_CHAR`, `LOAD_LOCAL`, `STORE_LOCAL`, `LOAD_GLOBAL`,
`STORE_GLOBAL`, `ADD`, `SUB`, `MUL`, `DIV`, `MOD`, `NEGATE`, `EQUAL`,
`NOT_EQUAL`, `LESS`, `LESS_EQUAL`, `GREATER`, `GREATER_EQUAL`, `AND`, `OR`,
`NOT`, `JUMP`, `JUMP_IF_FALSE`, `JUMP_IF_TRUE`, `CALL`, `RETURN`, `POP`,
`DUP`, `NEW_OBJECT`, `GET_FIELD`, `SET_FIELD`, `NEW_ARRAY`, `ARRAY_GET`,
`ARRAY_SET`, `ARRAY_LENGTH`, `ALLOC`, `FREE`, `CONVERT_FLOAT`,
`CONVERT_DOUBLE`, `VECTOR_COMPONENT`, and `HALT`.

The compiler emits typed pointer allocation, load, store, dereference, compare,
and free operations for source pointer expressions. Raw byte `ALLOC` remains
available to bytecode programs; typed pointer operations reject raw byte
buffers. `HALT` remains available to bytecode.

## Multicore execution

Independent VM instances can run concurrently through the native C++ scheduler.
This does not parallelize one VM instruction stream or expose a WobbleScript
threading API. See the [concurrency architecture](CONCURRENCY.md) for context
ownership, cancellation, memory rules, debugger behavior, tests, and benchmarks.
