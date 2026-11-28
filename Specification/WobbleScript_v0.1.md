# WobbleScript Language Specification

## Version 0.1

**Language:** WobbleScript  
**Developer:** Wobblabs  
**File extension:** `.wbs`  
**Runtime:** WVM (Wobble Virtual Machine)  
**Status:** Initial Specification

## Modules and project files

Source files may declare namespaces and import other source files. Supported
forms are `import Player;`, `import MathUtils.Clamp;`, `import MathUtils as
Utils;`, `import Player.Character as Character;`, and `using Game.Entities;`.
The resolver checks the importing file's directory first, followed by the
project's `sourceDirectories`. Dotted import paths map to nested directories
or dotted `.wbs` filenames; a trailing path segment may identify a public
symbol in a module. Built-in namespaces such as `Math`, `Mm`, `Wm`, and
`InputManager` do not need source files. Use `public` and `private` for
declaration visibility; cross-file imports cannot access private declarations.

A project is configured by a `project.wbsproj` JSON file. `name` and `entry`
are required; `version`, `sourceDirectories`, `output`, `compiler`, and
`dependencies` are optional. Source directories and output are relative to the
project root. Compiler settings are scalar metadata currently; they do not
change compilation behavior. Dependencies are module paths found in the source
directories. `WobbleScript build <project-directory|project.wbsproj>` discovers
all `.wbs` files in those directories and produces one WBC program. `compile`
on one source file loads its import/using dependency closure. Import cycles are
rejected with E3010. Module ASTs are de-duplicated per compilation; parsing is
reused for repeated references within that compilation, and changed files are
not reused when their size or modification time differs.

The current project support does not download external packages, apply
compiler settings, or emit unused-import/dependency warnings. A full visibility
export table for enums is not available because enums are not yet part of the
language AST.

---

# 1. Introduction

WobbleScript is a general-purpose programming language developed by Wobblabs.

The language is designed to combine the performance-oriented philosophy of C with the readability and syntax of C#.

WobbleScript will compile source code into Wobble Bytecode (WBC), which is executed by the Wobble Virtual Machine (WVM).

### Goals

- Simple and readable syntax.
- Fast execution.
- Cross-platform compatibility.
- Custom compiler and virtual machine.
- Clear error messages.
- Easy integration with game engines.
- Support for native libraries.
- Extensible language design.

---

# 2. File Structure

WobbleScript source files use the `.wbs` extension.

Example:

`Main.wbs`

A project may contain multiple source files.

The compiler's built-in language library is declared centrally in
`Library/StandardLibrary.cpp`. Core types and the Console, Math, InputManager,
Mm, Wm, and UI APIs share that catalog; the VM and platform runtime provide
their native implementations.
The C++ compute RHI is exposed from `Library/Gpu/ComputeRHI.hpp`; it is a
compute-only API and does not include a rendering pipeline.

Example project:

    MyProject/
    ├── Main.wbs
    ├── Player.wbs
    ├── Math.wbs
    └── Project.wob

The `.wob` file may later be used as the project configuration file.

---

# 3. Syntax Rules

### 3.1 Statements

Statements end with a semicolon.

```csharp
int health = 100;
print("Hello World");
health = health - 10;
```

### 3.2 Code Blocks

Code blocks use curly brackets.

```csharp
{
    print("Inside block");
}
```

### 3.3 Case Sensitivity

WobbleScript is case-sensitive.

```csharp
int playerHealth = 100;
int PlayerHealth = 50;
```

These are two different variables.

### 3.4 Comments

Single-line comments:

```csharp
// This is a comment
```

Multiline comments:

```csharp
/*
    This is a multiline comment.
*/
```

Comments are ignored by the compiler.

---

# 4. Namespaces

Namespaces organize code and prevent naming conflicts.

```csharp
namespace MyGame
{
    // Code
}
```

Nested namespaces:

```csharp
namespace MyGame.Player
{
    // Player code
}
```

Every source file may contain a namespace.

---

# 5. Variables

Variables store data.

### 5.1 Declaration

```csharp
int age = 13;
float speed = 5.5;
double precision = 3.1415926535;
bool isAlive = true;
string name = "Player";
char letter = 'A';
```

### 5.2 Variable Assignment

```csharp
int score = 0;

score = 100;
score = score + 50;
```

### 5.3 Constants

Constants cannot be changed after declaration.

```csharp
const float gravity = 9.81;
const int maxPlayers = 4;
```

Attempting to modify a constant produces a compiler error.

---

# 6. Data Types

The initial version supports these data types:

| Type     | Description                     |
| -------- | ------------------------------- |
| `int`    | Signed integer                  |
| `float`  | Single-precision floating point |
| `double` | Double-precision floating point |
| `bool`   | Boolean                         |
| `string` | Text                            |
| `char`   | Single character                |
| `var`    | Dynamically typed value; assignments may change its runtime type |
| `int8` / `int16` / `int32` / `int64` | Signed integer with the indicated width |
| `bin`    | Binary digits of arbitrary length, stored as a binary value |
| `Vector2` / `Vector3` / `Vector4` | Two-, three-, or four-component numeric vector |
| `Color`  | Four-component RGBA color value |

Use `bin("1010")` to create a binary value and an explicit conversion such as
`int8(binaryValue)` to convert it to a signed integer. Conversions check the
destination range and reject values that do not fit. `Vector2(x, y)`,
`Vector3(x, y, z)`, `Vector4(x, y, z, w)`, and `Color(r, g, b, a)` construct
component values. Matching vectors support addition and subtraction; their
components are readable through `.X`, `.Y`, `.Z`, and `.W` (`Color` also
supports `.R`, `.G`, `.B`, and `.A`).

`var` keeps the concrete runtime value, so reassignment can change its type.
Arithmetic and comparisons on `var` values are resolved by the VM at runtime.

### Boolean values

```csharp
bool enabled = true;
bool disabled = false;
```

---

# 7. Operators

### 7.1 Arithmetic

| Operator | Operation      |
| -------- | -------------- |
| `+`      | Addition       |
| `-`      | Subtraction    |
| `*`      | Multiplication |
| `/`      | Division       |
| `%`      | Modulo         |

Example:

```csharp
int result = 10 + 5;
int remainder = 10 % 3;
```

### 7.2 Assignment

| Operator | Operation                 |
| -------- | ------------------------- |
| `=`      | Assignment                |
| `+=`     | Addition assignment       |
| `-=`     | Subtraction assignment    |
| `*=`     | Multiplication assignment |
| `/=`     | Division assignment       |

Example:

```csharp
int health = 100;

health -= 20;
health += 5;
```

### 7.3 Comparison

| Operator | Meaning               |
| -------- | --------------------- |
| `==`     | Equal                 |
| `!=`     | Not equal             |
| `>`      | Greater than          |
| `<`      | Less than             |
| `>=`     | Greater than or equal |
| `<=`     | Less than or equal    |

### 7.4 Logical

| Operator | Meaning |
| -------- | ------- | --- | --- |
| `&&`     | AND     |
| `        |         | `   | OR  |
| `!`      | NOT     |

Example:

```csharp
if (health > 0 && isAlive)
{
    print("Player is alive");
}
```

---

# 8. Functions

Functions are reusable blocks of code.

### 8.1 Function Declaration

```csharp
void SayHello()
{
    print("Hello!");
}
```

### 8.2 Parameters

```csharp
void SayHello(string name)
{
    print("Hello " + name);
}
```

### 8.3 Return Values

```csharp
int Add(int a, int b)
{
    return a + b;
}
```

Usage:

```csharp
int result = Add(10, 20);

print(result);
```

### 8.4 Return Types

Functions may return:

- `void`
- `int`
- `float`
- `double`
- `bool`
- `string`
- `char`

---

# 9. Main Function

Every executable WobbleScript program must have an entry point.

The entry point is:

```csharp
void Main()
{
    print("WobbleScript is running!");
}
```

The compiler searches for the `Main()` function when compiling an executable program.

---

# 10. Conditional Statements

### 10.1 If

```csharp
if (health > 50)
{
    print("Healthy");
}
```

### 10.2 Else

```csharp
if (health > 0)
{
    print("Alive");
}
else
{
    print("Dead");
}
```

### 10.3 Else If

```csharp
if (score >= 1000)
{
    print("Gold");
}
else if (score >= 500)
{
    print("Silver");
}
else
{
    print("Bronze");
}
```

---

# 11. Loops

### 11.1 While

```csharp
int counter = 0;

while (counter < 10)
{
    print(counter);
    counter++;
}
```

### 11.2 For

```csharp
for (int i = 0; i < 10; i++)
{
    print(i);
}
```

### 11.3 Break

Terminates the current loop.

```csharp
while (true)
{
    break;
}
```

### 11.4 Continue

Skips the current iteration.

```csharp
for (int i = 0; i < 10; i++)
{
    if (i == 5)
    {
        continue;
    }

    print(i);
}
```

---

# 12. Built-in Functions

Built-in functions are provided by the WobbleScript runtime.

## 12.1 Print

Outputs information to the console.

```csharp
print("Hello World");
print(100);
print(true);
```

Multiple values:

```csharp
print("Health:", health);
```

## 12.2 Input

Reads user input from the console.

```csharp
string name = input("Enter your name: ");

print("Hello " + name);
```

## 12.3 Type Conversion

```csharp
int number = toInt("100");
float value = toFloat("3.14");
string text = toString(100);
```

## 12.4 Diagnostics and Math

`warn(...)` prints yellow text and `err(...)` prints red text. The `Math`
namespace provides `Sin`, `Cos`, `Tan`, `Sqrt` (also `sqrt`), `Pow`, `Abs`,
`Floor`, `Ceil`, `Round`, `Log`, `Exp`, `Min`, `Max`, `Random`, and
`RandomRange`. Math functions return `double`; `Random()` returns `[0,1)` and
`RandomRange(min, max)` returns `[min, max)`.

## 12.5 Keyboard, Mouse, and Gamepad Input

Import the library and poll once at the start of each game frame:

```csharp
using InputManager;

InputManager.Update();
bool jump = key(KeyCode.Space).wasPressedThisFrame;
bool mouseHeld = key(KeyCode.MouseLeft).isPressed;
float horizontal = Input.Stick(0).Read.X;
int code = WaitForInput();
```

The key-state properties are `isPressed`, `wasPressedThisFrame`, and
`isReleased`. `WaitForInput()` blocks until a keyboard, mouse, or gamepad button
press and returns its integer key code. Stick IDs 0/1 are the first gamepad's
left/right sticks, 3/4 the second's, then 6/7, and so on. SDL2 supplies native
device events in the VM backend.

## 12.6 SDL Window Hosting and Scroll UI

`using Wm;` enables SDL2 window hosting. `Wm.Open(width, height)` opens the
shared window used by `InputManager`, and its `Mode<Fullscreen>()`,
`Mode<Borderless>()`, or `Mode<Windowed>()` call selects the presentation
mode. `using InputManager;` is used alongside `Wm` when the program polls input.
`UI.OnScroll(handler)` registers a global `func void` with parameters
`(int mouseX, int mouseY, float scrollSpeed)`. Poll with
`InputManager.Update()` to dispatch scroll callbacks. Mouse coordinates use
screen coordinates until a Wm window is open, then use coordinates relative to
that window. `Wm.isAvailable` reports whether this build has the SDL2 window
backend. Check it before calling `Wm.Open` in portable examples.
`Wm.isOpen` pumps SDL events and returns whether the window is
still open; it can be used as a loop condition. `Wm.OnQuit() { ... }` registers
a zero-argument `void` handler that runs after the SDL quit or window-close
event. The handler can access namespace globals, but does not capture local
variables or a class receiver. This version uses SDL2; console windows are
planned for a later runtime backend.

---

# 13. Strings

Strings are enclosed in double quotation marks.

```csharp
string message = "Hello World";
```

### Concatenation

```csharp
string first = "Wobble";
string second = "Script";

string result = first + second;
```

### Escape Characters

| Character | Meaning        |
| --------- | -------------- |
| `\n`      | New line       |
| `\t`      | Tab            |
| `\\`      | Backslash      |
| `\"`      | Quotation mark |

Example:

```csharp
print("Hello\nWorld");
```

---

# 14. Arrays

Arrays store multiple values of the same type.

### Declaration

```csharp
int[] numbers = { 10, 20, 30, 40 };
```

### Access

```csharp
int firstNumber = numbers[0];
```

### Modification

```csharp
numbers[0] = 100;
```

### Length

```csharp
int count = numbers.Length;
```

Array indices start at zero.

Invalid array access results in a runtime error.

---

# 15. Classes

Classes define objects and their behavior.

```csharp
class Player
{
    int health = 100;
    string name = "Player";

    void Damage(int amount)
    {
        health -= amount;
    }
}
```

Objects may be created using `new`.

```csharp
Player player = new Player();
```

Class support in version 0.1 is intended to include basic fields, methods and object creation.

---

# 16. Access Modifiers

The initial specification defines:

| Modifier  | Description                                 |
| --------- | ------------------------------------------- |
| `public`  | Accessible from other code                  |
| `private` | Accessible only within the containing class |

Example:

```csharp
class Player
{
    public int score = 0;
    private int health = 100;
}
```

If no modifier is specified, the default accessibility is private.

---

# 17. Error Handling

The compiler must report errors clearly.

Errors should contain:

- Error type.
- Description.
- File name.
- Line number.
- Column number where possible.
- Color-coded severity: red for errors and yellow for warnings.

Example:

    Error [SEM1001] in Main.wbs
    Line 12, Column 5
    Undefined variable 'playerSpeed'.

    Warning [SEM9001] in Main.wbs
    Line 14, Column 9
    Unreachable statement: the previous statement always returns.

The compiler must stop compilation when a fatal error occurs.

Warnings are non-fatal diagnostics. They may be ignored and must not prevent
bytecode generation or execution. The CLI prints the source path, line, column,
diagnostic category, and a specific description for both severities. For
example, unreachable statements after an unconditional `return` produce a
warning while the program remains compilable.

Runtime errors should include information about the source code location when possible.

---

# 18. Compilation

WobbleScript uses a compilation pipeline.

    WobbleScript Source
            |
            v
          Lexer
            |
            v
          Parser
            |
            v
      Abstract Syntax Tree
            |
            v
         Compiler
            |
            v
      Wobble Bytecode
            |
            v
       Wobble VM
            |
            v
         Execution

The compiler converts `.wbs` source files into Wobble Bytecode.

---

# 19. Wobble Bytecode

Wobble Bytecode (WBC) is the intermediate instruction format used by the WVM.

Bytecode is designed to be:

- Portable.
- Compact.
- Fast to decode.
- Independent from the source language syntax.
- Compatible with multiple operating systems and architectures.

The bytecode specification will be developed separately.

---

# 20. Wobble Virtual Machine

The Wobble Virtual Machine (WVM) executes Wobble Bytecode.

The WVM is responsible for:

- Instruction execution.
- Memory management.
- Function calls.
- Variables.
- Stack operations.
- Runtime errors.
- Built-in functions.
- Platform compatibility.

The WVM may be compiled for different platforms.

---

# 21. Platform Support

The intended platforms include:

- Windows
- macOS
- Linux
- Potentially Android
- Potentially WebAssembly

Platform support depends on the availability of a compatible WVM implementation.

Compiled bytecode should ideally remain platform-independent.

---

# 22. Version 0.1 Limitations

The initial version does not require:

- Generics.
- Interfaces.
- Inheritance.
- Async/await.
- Multithreading.
- Operator overloading.
- Reflection.
- Advanced memory management.
- Networking.
- Graphics APIs.
- Complex standard libraries.

These features may be introduced in later versions.

---

# 23. Example Program

```csharp
namespace Main
{
    class Program
    {
        void Main()
        {
            string name = input("Enter your name: ");

            print("Welcome to WobbleScript!");
            print("Hello " + name);

            int number = 10;

            for (int i = 0; i < number; i++)
            {
                print(i);
            }
        }
    }
}
```

---

# 24. Development Roadmap

### Phase 1: Language Foundation

- Finalize syntax.
- Define tokens.
- Define grammar.
- Define data types.

### Phase 2: Lexer

- Read source code.
- Generate tokens.
- Detect invalid characters.
- Track source positions.

### Phase 3: Parser

- Parse tokens.
- Generate AST.
- Validate syntax.

### Phase 4: Compiler

- Convert AST into bytecode.
- Generate instructions.
- Resolve variables and functions.

### Phase 5: WVM

- Load bytecode.
- Execute instructions.
- Implement stack and memory.

### Phase 6: Standard Library

- Console.
- Math.
- Strings.
- Files.
- Collections.
- Mm -- does automatic memory management using Mm.start(); and Mm.stop();, without, you'll need to do this by yourself.

### Phase 7: Cross-platform

- Windows.
- macOS.
- Linux.
- Additional platforms.

---

# 25. Design Philosophy

WobbleScript should prioritize simplicity, performance, readability and portability.

The language should not become unnecessarily complicated.

Features should only be introduced when they provide meaningful functionality.

The compiler, bytecode and virtual machine should be developed as independent components to allow future improvements without requiring major changes to the language itself.

**WobbleScript v0.1: Simple syntax. Fast execution. Portable code.**
