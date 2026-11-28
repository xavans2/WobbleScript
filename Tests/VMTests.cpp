#include "Bytecode/BytecodeGenerator.hpp"
#include "Bytecode/BytecodeReader.hpp"
#include "Bytecode/BytecodeWriter.hpp"
#include "Lexer/Lexer.hpp"
#include "Parser/Parser.hpp"
#include "Semantic/SemanticAnalyzer.hpp"
#include "VM/VM.hpp"

#include <iostream>
#include <functional>
#include <sstream>
#include <stdexcept>
#include <utility>
#include <vector>

namespace
{
void require(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
wobble::Bytecode compile(const std::string& source)
{
    wobble::Lexer lexer(source,"vm-test.wbs");wobble::Parser parser(lexer.tokenize());auto parsed=parser.parse();
    if(!parsed.successful()){for(const auto& e:parsed.errors)std::cerr<<e.what()<<'\n';throw std::runtime_error("VM fixture failed to parse");}
    wobble::SemanticAnalyzer analyzer;auto sem=analyzer.analyze(*parsed.program);
    if(!sem.successful()){for(const auto& e:sem.errors)std::cerr<<e.what()<<'\n';throw std::runtime_error("VM fixture failed semantic analysis");}
    wobble::BytecodeGenerator generator;return generator.generate(*parsed.program,sem,"vm-test.wbs");
}
std::string execute(const std::string& source,std::string input={})
{
    auto bytecode=compile(source);std::istringstream in(std::move(input));std::ostringstream out;
    wobble::VirtualMachine vm(std::move(bytecode),in,out);static_cast<void>(vm.run());return out.str();
}
void expectRuntimeError(const std::function<void()>& action,const std::string& text)
{
    try{action();}catch(const wobble::RuntimeError& e){require(std::string(e.what()).find(text)!=std::string::npos,"runtime error message did not match");return;}
    throw std::runtime_error("expected runtime error was not raised");
}
wobble::Bytecode simpleProgram(std::vector<wobble::Instruction> instructions,
                               std::vector<wobble::BytecodeConstant> constants={})
{
    wobble::Bytecode code;code.stringTable={"<test>","entry","void"};code.constants=std::move(constants);
    code.functions.push_back({0,1,1,0,0,2,0,static_cast<std::uint32_t>(instructions.size()),0,0,false,false,false,{},{}});
    code.entryFunctionId=0;code.instructions=std::move(instructions);return code;
}
wobble::Instruction ins(wobble::Opcode op,std::vector<std::int64_t> operands={})
{return {op,std::move(operands),1,1,0};}
}

int main()
{
    try
    {
        const std::string allFeatures=R"(
namespace Main {
  int globalValue = 2;
  func int factorial(int value) { if (value <= 1) { return 1; } return value * factorial(value - 1); }
  class Counter { public int value = 0; public void increment() { value++; } public int read() { return value; } }
  class Program { void Main() {
    int result = 5 + 10; bool check = result == 15 && (result >= 10 || false);
    if (!false && check) { globalValue += 5; } else { globalValue = 0; }
    int i = 0; while (i < 2) { i++; }
    for (int j = 0; j < 3; j++) { if (j == 1) { continue; } globalValue += j; }
    for (int k = 0; k < 5; k++) { if (k == 2) { break; } globalValue += 0; }
    int[] values = { 3, 5, 7 }; values[1] = values[0] + values[2];
    Counter counter = new Counter(); counter.increment(); counter.increment();
    print(globalValue, factorial(5), values.Length, values[1], counter.read(), true, "ok");
  } }
}
)";
        require(execute(allFeatures)=="9 120 3 10 2 true ok\n","source-to-bytecode-to-VM output mismatch");

        std::istringstream emptyIn;std::ostringstream serialized;
        auto original=compile(allFeatures);wobble::BytecodeWriter::write(original,serialized);
        std::istringstream serializedIn(serialized.str());auto loaded=wobble::BytecodeReader::read(serializedIn);
        std::ostringstream loadedOutput;wobble::VirtualMachine loadedVm(std::move(loaded),emptyIn,loadedOutput);
        static_cast<void>(loadedVm.run());require(loadedOutput.str()=="9 120 3 10 2 true ok\n","loaded WBC did not execute identically");

        const std::string io=R"(namespace Main { class Program { void Main() { string text = input("number: "); print(toInt(text), toFloat("2.5"), toString(false)); } } })";
        require(execute(io,"42\n")=="number: 42 2.5 false\n","native I/O or conversions failed");

        auto underflow=simpleProgram({ins(wobble::Opcode::Pop),ins(wobble::Opcode::Return,{0})});
        expectRuntimeError([&]{wobble::VirtualMachine vm(std::move(underflow));static_cast<void>(vm.run());},"underflow");

        auto overflow=simpleProgram({ins(wobble::Opcode::PushInt,{0}),ins(wobble::Opcode::Dup),ins(wobble::Opcode::Return,{0})},
            {{wobble::ConstantKind::Integer,std::int64_t{1}}});
        expectRuntimeError([&]{wobble::VMOptions opts;opts.maximumStackSize=1;wobble::VirtualMachine vm(std::move(overflow),opts);static_cast<void>(vm.run());},"overflow");

        const std::string divideByZero=R"(namespace Main { class Program { void Main() { int zero = 0; print(10 / zero); } } })";
        expectRuntimeError([&]{static_cast<void>(execute(divideByZero));},"Division by zero");

        const std::string badIndex=R"(namespace Main { class Program { void Main() { int[] values = { 1 }; print(values[2]); } } })";
        expectRuntimeError([&]{static_cast<void>(execute(badIndex));},"Invalid array index");

        auto allocated=simpleProgram({ins(wobble::Opcode::PushInt,{0}),ins(wobble::Opcode::Alloc),
            ins(wobble::Opcode::Dup),ins(wobble::Opcode::Free),ins(wobble::Opcode::Free),ins(wobble::Opcode::Return,{0})},
            {{wobble::ConstantKind::Integer,std::int64_t{8}}});
        expectRuntimeError([&]{wobble::VirtualMachine vm(std::move(allocated));static_cast<void>(vm.run());},"freed pointer");

        const std::string recursive=R"(namespace Main { func int count(int n) { if (n == 0) { return 0; } return count(n - 1) + 1; } class Program { void Main() { print(count(30)); } } })";
        expectRuntimeError([&]{wobble::VMOptions opts;opts.maximumCallDepth=8;auto code=compile(recursive);wobble::VirtualMachine vm(std::move(code),opts);static_cast<void>(vm.run());},"Maximum call depth");

        auto invalidJump=simpleProgram({ins(wobble::Opcode::Jump,{99}),ins(wobble::Opcode::Return,{0})});
        expectRuntimeError([&]{wobble::VirtualMachine vm(std::move(invalidJump));static_cast<void>(vm.run());},"Invalid jump target");

        auto halted=simpleProgram({ins(wobble::Opcode::Halt),ins(wobble::Opcode::Pop)});
        wobble::VirtualMachine haltVm(std::move(halted));static_cast<void>(haltVm.run());

        auto invalidOpcode=simpleProgram({ins(static_cast<wobble::Opcode>(255)),ins(wobble::Opcode::Return,{0})});
        expectRuntimeError([&]{wobble::VirtualMachine vm(std::move(invalidOpcode));static_cast<void>(vm.run());},"Invalid opcode");

        const std::string nullObject=R"(namespace Main { class Item { public int value; public int read() { return value; } } class Program { void Main() { Item item; print(item.read()); } } })";
        expectRuntimeError([&]{static_cast<void>(execute(nullObject));},"Null reference");

        const std::string overflowInteger=R"(namespace Main { class Program { void Main() { int maximum = 9223372036854775807; print(maximum + 1); } } })";
        expectRuntimeError([&]{static_cast<void>(execute(overflowInteger));},"Integer overflow");
        std::cout<<"VM tests passed.\n";return 0;
    }
    catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}
