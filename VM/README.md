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
- Arrays and objects are stored in a VM-owned heap and referenced by opaque,
  monotonically assigned handles. Field and index operations validate the
  handle kind, null state, class, and bounds. Heap records are reclaimed when
  the VM is destroyed; there is no tracing or reference-counting collector.
- `ALLOC` pops a byte count and creates a zero-filled byte buffer behind a
  pointer handle. `FREE` accepts only a live pointer handle and detects double
  free and use-after-free. A 64 MiB per-allocation limit prevents unreasonable
  requests. WBC has no pointer load/store instruction yet, and the source
  language has no `delete` syntax.
- `print` and `input` use the VM's injected streams; the CLI uses standard input
  and output. The compiler calls `toString` for each source argument to
  `print`, and the native `print` implementation also safely formats values
  from hand-authored bytecode.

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
`CONVERT_DOUBLE`, and `HALT`.

The source compiler does not yet emit pointer allocation/free or `HALT`, because
the language grammar has no `delete` or explicit halt syntax. Hand-authored WBC
can use those runtime instructions. The `Mm` namespace and automatic memory
management are not implemented.
