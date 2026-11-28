# WobbleScript

WobbleScript is a C#/C-style language under development by Wobblabs. The
compiler front end currently contains a native C++20 lexer, recursive descent
parser, and AST. Semantic analysis, bytecode compilation, runtime, and VM are
not implemented yet.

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

## Run the tests

```bash
ctest --test-dir build --output-on-failure
```

The lexer prints each token's type, decoded value, filename, line, and column.
The parser prints a tree view of the AST. Lexer and parser errors include source
locations and return a non-zero exit code.
