# WBC versions 1 and 2

WBC is a portable byte stream. Every integer is serialized explicitly in little-endian order; no native C++ structure is written directly. `Compiler/Bytecode/Opcode.hpp` is the opcode registry and `opcodeStackEffect()` records each VM instruction's stack effect.

## File layout

| Field | Encoding |
| --- | --- |
| Magic | 4 bytes: `WBC\0` |
| Version | `u16`, currently 2; readers also accept v1 |
| Flags | `u16`; bit 0 enables `Mm`, all other bits are reserved |
| String table | `u32` count, then `u32` byte length and UTF-8 bytes per string |
| Constants | `u32` count, then tag and tag-specific payload |
| Globals | `u32` count, each four `u32`: name string, qualified-name string, type string, slot |
| Classes | `u32` count, each id/name/qualified-name `u32`, then fields count and name/type/index `u32` per field |
| Functions | `u32` count; fixed metadata, flags, then parameter name/type string IDs |
| Entry | `u32` function id, or `0xffffffff` for no entry |
| Instructions | `u32` count; opcode `u8`, operand count `u8`, signed `i64` operands, line/column/source-string-id `u32` |
| Debug section (v2) | `u8` enabled flag; if enabled, module records, global declaration locations, then per-function locations and variable/scope records |

Constant tags are 1 integer (`i64`), 2 IEEE-754 binary32, 3 IEEE-754 binary64, 4 boolean (`u8` 0/1), 5 string-table ID, 6 null (no payload), and 7 character-string ID. Float bit patterns are serialized as little-endian integers. Instruction jumps target instruction indexes, not byte addresses. Source locations are retained per instruction.

Function metadata stores id, name/qualified-name/namespace/class/return-type string IDs, starting instruction index, instruction count, explicit parameter count, local slot count, and flags (`native`, `has receiver`, `variadic`). Native functions have no instruction range.

WBC v2 appends its debug section after the instruction table. It records module
name/namespace/source IDs; each global's source ID and declaration line/column;
and each function's source ID and declaration line/column. Function variable
records include name/type string IDs, local slot, inclusive start and exclusive
end instruction indexes for visibility, declaration source location, lexical
scope ID, and parameter/receiver flags. The `0xffffffff` source ID means that a
native item has no source location. A debug-disabled v2 file stores a zero flag
and omits these records. WBC v1 remains readable but has no local variable
metadata. Instruction source locations remain in both versions for runtime
diagnostics.

## Stack and call convention

The VM operand stack is separate from each call frame's indexed local slots. Arguments are evaluated left-to-right and pushed in source order. `CALL functionId, argc` removes `argc` values, creates a frame, and places explicit arguments in parameter slots starting at 0 for free functions. Methods reserve slot 0 for the receiver and place explicit parameters after it; `argc` includes that receiver. `RETURN 0` returns no value; `RETURN 1` returns the top value to the caller. A non-void call pushes exactly one result. The synthetic `__entry` invokes `Main.Program.Main()` when present.

Each argument to the variadic `print` builtin is passed through the native `toString` builtin first. The print native therefore receives only strings, including when source code passes numbers, booleans, or objects.

| Opcode family | Stack effect |
| --- | --- |
| `PUSH_*`, `LOAD_LOCAL`, `LOAD_GLOBAL`, `NEW_OBJECT`, `ALLOC` | push one |
| `STORE_LOCAL`, `STORE_GLOBAL`, `POP`, `FREE` | pop one |
| Arithmetic, comparisons, `AND`, `OR` | pop two, push one |
| `NEGATE`, `NOT`, numeric conversion | pop one, push one |
| `JUMP` | no stack change |
| `JUMP_IF_FALSE`, `JUMP_IF_TRUE` | pop condition |
| `CALL` | pop `argc`, push one for non-void return |
| `RETURN` | pop the declared return value when operand is 1; transfer control |
| `HALT` | stop VM execution immediately |
| `DUP` | pop one, push two copies |
| `GET_FIELD` | pop object, push field |
| `SET_FIELD` | pop object and value, push assigned value |
| `NEW_ARRAY n` | pop `n` elements, push array |
| `ARRAY_GET` | pop array and index, push element |
| `ARRAY_SET` | pop array, index and value, push assigned value |
| `ARRAY_LENGTH` | pop array, push length |
| `NEW_POINTER type, mode` | pop element count (mode 0) or wrapped object (mode 1), push manual pointer |
| `LOAD_POINTER`, `DEREFERENCE` | pop pointer, push pointed value |
| `STORE_POINTER` | pop pointer and value, push assigned value |
| `POINTER_COMPARE` | pop two pointer values, push bool |

Pointer values are VM handles and never expose host addresses. `FREE` only accepts manual pointer allocations. `NEW_OBJECT` may carry an optional ownership operand (0 manual, 1 managed); its original one-operand form is manual. `NEW_ARRAY` follows the module ownership flag. Managed ownership requires the `Mm` flag, enabled in source only by `using Mm;`. Mark-and-sweep roots are the operand stack, globals, active frame locals, and references held in objects and arrays. Manual allocations are not swept. The `Mm` byte and object count APIs report live managed allocations.

## Current AST limitations

The v0.1 AST has no constructor declaration or initializer node. Consequently `new Type()` is supported, but constructor arguments produce a source-located bytecode-generation error instead of being discarded. Static member values are not supported. The lexer currently has no double-literal token; `double` values can be initialized through widening conversions or defaults. The reader checks the WBC header, section limits, references, function ranges, call arity, local/global slots, and jump bounds before returning a module.
