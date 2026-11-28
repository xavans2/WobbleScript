#include "Lexer.hpp"
#include "Parser.hpp"
#include "SemanticAnalyzer.hpp"

#include <iostream>
#include <string>

namespace
{
int failures = 0;
int assertions = 0;

void expect(const bool condition, const std::string& message)
{
    ++assertions;
    if (!condition)
    {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

wobble::SemanticResult analyze(const std::string& source,
                               const std::string& filename = "Test.wbs")
{
    wobble::Lexer lexer(source, filename);
    wobble::Parser parser(lexer.tokenize());
    wobble::ParseResult parsed = parser.parse();
    if (!parsed.successful())
    {
        std::cerr << "Test source has parser errors:\n";
        for (const auto& error : parsed.errors) std::cerr << error.what() << '\n';
        return {{}};
    }
    wobble::SemanticAnalyzer analyzer;
    return analyzer.analyze(*parsed.program);
}

bool hasError(const wobble::SemanticResult& result, const std::string& fragment)
{
    for (const auto& error : result.errors)
    {
        if (std::string(error.what()).find(fragment) != std::string::npos)
        {
            return true;
        }
    }
    return false;
}

std::size_t countCode(const wobble::SemanticResult& result, const std::string& code)
{
    std::size_t count = 0;
    for (const auto& error : result.errors)
    {
        if (error.code() == code) ++count;
    }
    return count;
}

void testValidProgramAndBuiltins()
{
    const auto result = analyze(
        "class Player { public int health = 100; public void Damage(int amount) { health -= amount; } } "
        "namespace Main { int Add(int a, int b) { return a + b; } "
        "void Run() { Player player = new Player(); player.Damage(10); "
        "int score = Add(1, 2); float speed = 5; double precision = speed; "
        "bool alive = player.health > 0; string text = \"Health: \" + \"ok\"; "
        "int[] values = { 1, 2, 3 }; print(text, score, alive); "
        "string name = input(\"Name?\"); int parsed = toInt(\"10\"); "
        "float parsedFloat = toFloat(\"2.5\"); string shown = toString(parsed); } }");
    expect(result.successful(), "valid classes, functions, arrays, operators and builtins");
}

void testUndefinedNamesAndTypes()
{
    const auto result = analyze("void Test() { missing = 1; unknownCall(2); Ghost value; }");
    expect(hasError(result, "Undefined variable 'missing'"), "undefined variable detected");
    expect(hasError(result, "Undefined function 'unknownCall'"), "undefined function detected");
    expect(hasError(result, "Undefined type 'Ghost'"), "undefined variable type detected");
}

void testDuplicatesAndShadowing()
{
    const auto result = analyze(
        "class Player {} class Player {} "
        "int globalValue; int globalValue; "
        "int Work() { return 1; } int Work() { return 2; } "
        "void Test(int parameter) { int local = 1; int local = 2; "
        "{ int local = 3; } { int parameter = 4; } }");
    expect(countCode(result, "SEM3001") >= 4, "duplicate classes, functions and variables detected");
    expect(hasError(result, "shadows a declaration in an outer scope"),
           "nested shadowing and parameter shadowing are rejected");
}

void testTypeCompatibilityAndOperators()
{
    const auto result = analyze(
        "void Test() { int count = \"hello\"; bool alive = 100; string name = true; "
        "int bad = \"Text\" * true; bool wrong = \"Text\" > 10; "
        "bool logical = 1 && true; int remainder = 4.5 % 2; }");
    expect(hasError(result, "Cannot assign string to int"), "initializer mismatch detected");
    expect(hasError(result, "Cannot assign int to bool"), "bool mismatch detected");
    expect(hasError(result, "Cannot assign bool to string"), "string mismatch detected");
    expect(countCode(result, "SEM2002") >= 4, "invalid operators are detected");
    const auto widening = analyze("void Test() { float f = 1; double d = f; int i = 1; }");
    expect(widening.successful(), "safe numeric widening is accepted");
    const auto narrowing = analyze("void Test() { int i = 1.5; float f = 2.0; }");
    expect(hasError(narrowing, "Cannot assign float to int"), "narrowing conversion is rejected");
}

void testConstantsAndAssignments()
{
    const auto result = analyze(
        "void Test() { const int limit = 10; limit = 20; limit++; "
        "int value = 1; (value + 1) = 3; }");
    expect(countCode(result, "SEM2003") >= 3,
           "constant writes and non-lvalue assignment targets are detected");
}

void testFunctionsAndReturns()
{
    const auto result = analyze(
        "int Add(int a, string b) { return a + 1; } "
        "int Wrong() { return \"text\"; } int Missing() { int x = 1; } "
        "void NoValue() { return 1; } int NeedsValue() { return; } "
        "void Calls() { Add(1); Add(1, true); Add(1, \"ok\"); }");
    expect(hasError(result, "Cannot return string from a function returning int"),
           "return type mismatch detected");
    expect(hasError(result, "may finish without returning a value"),
           "missing return path detected");
    expect(hasError(result, "cannot return a value"), "void return value rejected");
    expect(hasError(result, "must return a value"), "missing return value rejected");
    expect(countCode(result, "SEM1004") >= 1, "function argument count checked");
    expect(hasError(result, "expects string but received bool"), "argument types checked");
}

void testScopesAndControlFlow()
{
    const auto result = analyze(
        "void Test() { int outer = 1; { int inner = 2; } print(outer); print(inner); "
        "for (int index = 0; index < 2; index++) { continue; } print(index); "
        "break; continue; if (1) {} while (\"bad\") {} }");
    expect(hasError(result, "Undefined variable 'inner'"), "block-local variable does not escape");
    expect(hasError(result, "Undefined variable 'index'"), "for initializer has loop scope");
    expect(countCode(result, "SEM5001") == 2, "break and continue outside loops rejected");
    expect(hasError(result, "Condition for 'if' must have type 'bool'"), "if condition type checked");
    expect(hasError(result, "Condition for 'while' must have type 'bool'"), "while condition type checked");
}

void testMemberAccessAndArrays()
{
    const auto result = analyze(
        "class Player { private int health = 10; public int score = 0; "
        "public void Hit() { health--; } } "
        "void Test() { Player player = new Player(); player.score = 2; "
        "player.health; player.unknown; int[] numbers = { 1, \"bad\" }; "
        "int badIndex = numbers[\"hello\"]; int[] wrong = { true }; "
        "int notArray = 1; notArray[0]; Ghost ghost = new Ghost(); }");
    expect(hasError(result, "Member 'health' is private"), "private member access rejected");
    expect(hasError(result, "has no member 'unknown'"), "unknown class member detected");
    expect(hasError(result, "Cannot initialize element of type 'int' with 'string'"),
           "array initializer element types checked");
    expect(hasError(result, "Array index must have type 'int'"), "array index type checked");
    expect(hasError(result, "Cannot initialize element of type 'int' with 'bool'"),
           "array initializer bool mismatch detected");
    expect(hasError(result, "Cannot index a value of type 'int'"), "non-array access detected");
    expect(hasError(result, "Undefined class 'Ghost'"), "object creation class lookup checked");
}

void testMemoryNamespacesAndPointers()
{
    const auto good=analyze("using Mm; namespace Main { class Item {} class Program { void Main() { "
        "Item* item = new Item(); Mm.collect(); int bytes = Mm.getAllocatedBytes(); } } }");
    expect(good.successful(), "Mm API and manual pointer types are accepted together");
    const auto unknown=analyze("using Missing; void Test() {}");
    expect(countCode(unknown,"SEM7001")==1, "unknown namespace import is reported once");
    const auto missingImport=analyze("void Test() { int count = Mm.getObjectCount(); }");
    expect(hasError(missingImport,"Undefined variable 'Mm'"), "Mm API requires explicit import");
    const auto badPointer=analyze("void Test() { int value = 1; delete value; }");
    expect(hasError(badPointer,"delete requires a pointer"), "delete rejects non-pointer values");
}

void testCoreBuiltinModuleImports()
{
    const auto alias = analyze("import Core as Builtins; void Test() { Builtins.print(1); }");
    expect(alias.successful(), "Core built-ins can be addressed through a namespace alias");
    const auto usingCore = analyze("using Core; void Test() { print(1); }");
    expect(usingCore.successful(), "Core is accepted as a built-in namespace import");
    const auto inputAlias = analyze("import Input as Controls; void Test() { Controls.Stick(0); }");
    expect(inputAlias.successful(), "Input built-in namespace can be imported independently");
    const auto uiNamespace = analyze("using UI; void Test() {}");
    expect(uiNamespace.successful(), "UI built-in namespace metadata is registered");
}

void testInputManagerLibrary()
{
    const auto valid=analyze("using InputManager; namespace Main { class Program { void Main() { "
        "bool down = key(KeyCode.Space).isPressed; bool tapped = InputManager.key(KeyCode.GamepadA).wasPressedThisFrame; "
        "bool up = key(KeyCode.MouseLeft).isReleased; float x = Input.Stick(0).Read.X; "
        "float y = Input.Stick(4).Read.Y; int code = WaitForInput(); int f12 = KeyCode.F12; InputManager.Update(); } } }");
    expect(valid.successful(), "InputManager keyboard, mouse, gamepad and stick expressions are accepted");
    const auto missingImport=analyze("void Test() { int code = WaitForInput(); }");
    expect(hasError(missingImport,"Undefined function 'WaitForInput'"), "InputManager requires explicit import");
    const auto badProperty=analyze("using InputManager; void Test() { bool bad = key(KeyCode.Space).wasPressed; }");
    expect(hasError(badProperty,"has no accessible members"), "unknown key state property is rejected");
}

void testMultipleErrorsAndLocations()
{
    const auto result = analyze("void Test() { int value = \"bad\"; missing = false; }",
                                "Locations.wbs");
    expect(result.errors.size() >= 2, "multiple semantic errors are accumulated");
    bool foundLocatedMismatch = false;
    for (const auto& error : result.errors)
    {
        if (error.code() == "SEM2001")
        {
            foundLocatedMismatch = error.location().filename == "Locations.wbs" &&
                                   error.location().line == 1 && error.location().column > 1;
        }
    }
    expect(foundLocatedMismatch, "semantic errors retain source filename, line and column");
    expect(std::string(result.errors.front().what()).find("Semantic Error [") != std::string::npos,
           "semantic error has a diagnostic code");
}
} // namespace

int main()
{
    testValidProgramAndBuiltins();
    testUndefinedNamesAndTypes();
    testDuplicatesAndShadowing();
    testTypeCompatibilityAndOperators();
    testConstantsAndAssignments();
    testFunctionsAndReturns();
    testScopesAndControlFlow();
    testMemberAccessAndArrays();
    testMemoryNamespacesAndPointers();
    testCoreBuiltinModuleImports();
    testInputManagerLibrary();
    testMultipleErrorsAndLocations();

    if (failures != 0)
    {
        std::cerr << failures << " of " << assertions << " assertions failed.\n";
        return 1;
    }
    std::cout << "All " << assertions << " semantic assertions passed.\n";
    return 0;
}
