# WobbleScript

WobbleScript is a C#/C-style language under development by Wobblabs. The
compiler currently contains a native C++20 lexer, recursive descent parser,
AST, semantic analyzer, stack-based bytecode compiler, and Wobble Virtual
Machine (WVM).

## Build on macOS with Clang

Install CMake and the Xcode Command Line Tools, then build from the repository
root:

```bash
cmake -S . -B build -DCMAKE_CXX_COMPILER=clang++
cmake --build build
```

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
```

The runnable examples are in `Examples/`, including `manual_memory.wbs`,
`automatic_memory.wbs`, and `mixed_memory.wbs` for both memory modes.

The default output replaces `.wbs` with `.wbc`. WBC version 1's portable
little-endian layout, stack effects, and calling convention are documented in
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
- Constructor arguments are parsed and their expressions are analyzed, but the
  current AST has no constructor declarations to validate against.

## Run the tests

```bash
ctest --test-dir build --output-on-failure
```

The lexer prints each token's type, decoded value, filename, line, and column.
The parser prints a tree view of the AST. Semantic checks report all detected
errors with source locations. Compilation stops on errors and produces a
binary WBC file only after semantic analysis succeeds. Constructor arguments
cannot be compiled until constructors are represented in the AST; the backend
reports this rather than dropping the arguments. There is no VM execution or
garbage collector in this step.

## VS Code and Cursor syntax highlighting

Editor support for `.wbs` syntax highlighting is in
[`EditorSupport/vscode`](EditorSupport/vscode/README.md). Open the repository in
VS Code or Cursor and press **F5** with the **Run WobbleScript syntax
highlighting** launch configuration selected to try it in an Extension
Development Host.
