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
wobble::Bytecode compile(const std::string& source,const bool includeDebugInfo=true)
{
    wobble::Lexer lexer(source,"vm-test.wbs");wobble::Parser parser(lexer.tokenize());auto parsed=parser.parse();
    if(!parsed.successful()){for(const auto& e:parsed.errors)std::cerr<<e.what()<<'\n';throw std::runtime_error("VM fixture failed to parse");}
    wobble::SemanticAnalyzer analyzer;auto sem=analyzer.analyze(*parsed.program);
    if(!sem.successful()){for(const auto& e:sem.errors)std::cerr<<e.what()<<'\n';throw std::runtime_error("VM fixture failed semantic analysis");}
    wobble::BytecodeGenerator generator;return generator.generate(*parsed.program,sem,"vm-test.wbs",includeDebugInfo);
}
std::string execute(const std::string& source,std::string input={},const bool includeDebugInfo=true)
{
    auto bytecode=compile(source,includeDebugInfo);std::istringstream in(std::move(input));std::ostringstream out;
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

        const std::string quickenedLoop=R"(namespace Main { class Program { void Main() {
            int64 total = 1; int64 index = 0;
            while (index < 250000) { total += 48271; if (total > 2147483647) { total -= 2147483647; } index++; }
            print(total);
        } } })";
        require(execute(quickenedLoop,{},false)=="1330331766\n",
                "quickened local integer loop changed execution without debug metadata");
        {
            const std::string profiled=R"(namespace Main {
                func int factorial(int value) { if (value <= 1) { return 1; } return value * factorial(value - 1); }
                class Program {
                void Main() { int[] values = { 2, 3, 5 }; int index = 0; while (index < 3) { index++; }
                    print(factorial(5), values.Length);
                }
            } })";
            auto code=compile(profiled,false);std::istringstream in;std::ostringstream out;
            wobble::VMOptions options;options.enableProfiler=true;
            wobble::VirtualMachine vm(std::move(code),in,out,options);
            static_cast<void>(vm.run());
            const auto report=vm.profilerReport();
            require(report.has_value(),"enabled VM profiler did not return a report");
            require(report->instructionCount>0&&!report->functions.empty()&&!report->opcodes.empty(),
                    "profiler did not collect function or opcode statistics");
            std::uint64_t opcodeCount=0;for(const auto& op:report->opcodes)opcodeCount+=op.count;
            require(opcodeCount==report->instructionCount,"opcode counts did not match executed instruction total");
            bool sawRecursiveFunction=false,sawLoop=false;
            for(const auto& fn:report->functions)
            {
                if(fn.name.find("factorial")!=std::string::npos&&fn.calls>=5)sawRecursiveFunction=true;
                if(fn.loopBackEdges>0)sawLoop=true;
                require(fn.exclusiveNanoseconds<=fn.inclusiveNanoseconds,
                        "function exclusive time exceeded inclusive time");
                if(fn.calls)require(fn.minimumNanoseconds<=fn.maximumNanoseconds,
                                    "function minimum time exceeded maximum time");
            }
            require(sawRecursiveFunction&&sawLoop,"profiler missed recursive calls or loop back-edges");
            require(report->memory.totalAllocationCount>=1,"profiler missed array allocation statistics");
            const auto json=wobble::profileReportJson(*report);
            require(json.find("\"schemaVersion\": 1")!=std::string::npos&&
                    json.find("\"opcodePairs\"")!=std::string::npos&&
                    json.find("\"totalAllocations\"")!=std::string::npos,
                    "profiler JSON omitted required schema sections");
            require(wobble::formatProfileReport(*report).find("WobbleScript Runtime Profile")!=std::string::npos,
                    "profiler terminal report was empty");
        }
        {
            std::istringstream in;std::ostringstream out;
            wobble::VirtualMachine vm(compile("namespace Main { class Program { void Main() { print(1); } } }"),in,out);
            static_cast<void>(vm.run());
            require(!vm.profilerReport().has_value(),"profiling disabled by default");
        }
        const std::string quickenedDynamicFallback=R"(namespace Main { class Program { void Main() {
            var value = "text"; value += 1;
        } } })";
        expectRuntimeError([&]{static_cast<void>(execute(quickenedDynamicFallback,{},false));},
                           "ADD requires numeric operands");
        const std::string quickenedOverflow=R"(namespace Main { class Program { void Main() {
            int64 maximum = 9223372036854775807; maximum += 1;
        } } })";
        expectRuntimeError([&]{static_cast<void>(execute(quickenedOverflow,{},false));},"Integer overflow");

        std::istringstream emptyIn;std::ostringstream serialized;
        auto original=compile(allFeatures);wobble::BytecodeWriter::write(original,serialized);
        std::istringstream serializedIn(serialized.str());auto loaded=wobble::BytecodeReader::read(serializedIn);
        std::ostringstream loadedOutput;wobble::VirtualMachine loadedVm(std::move(loaded),emptyIn,loadedOutput);
        static_cast<void>(loadedVm.run());require(loadedOutput.str()=="9 120 3 10 2 true ok\n","loaded WBC did not execute identically");

        const std::string io=R"(namespace Main { class Program { void Main() { string text = input("number: "); print(toInt(text), toFloat("2.5"), toString(false)); } } })";
        require(execute(io,"42\n")=="number: 42 2.5 false\n","native I/O or conversions failed");

        const std::string colored=R"(namespace Main { class Program { void Main() { warn("careful", 2); err("broken"); } } })";
        require(execute(colored)=="\033[33mcareful 2\033[0m\n\033[31mbroken\033[0m\n","warn/err did not emit yellow/red ANSI text or stringify values");
        const std::string math=R"(namespace Main { class Program { void Main() {
            print(Math.Sin(0), Math.sqrt(9), Math.Pow(2, 3), Math.Abs(-4), Math.Floor(3.8), Math.Ceil(3.2), Math.Round(3.5));
            double random = Math.Random(); double range = Math.RandomRange(2, 5);
            print(random >= 0 && random < 1, range >= 2 && range < 5);
        } } })";
        const auto mathOutput=execute(math);
        require(mathOutput=="0 3 8 4 3 4 4\ntrue true\n","Math library results or random bounds were incorrect");

        const std::string inputSource=R"(using InputManager; namespace Main { class Program { void Main() {
            print(key(KeyCode.Space).isPressed, key(KeyCode.Space).wasPressedThisFrame,
            key(KeyCode.Space).isReleased, Input.Stick(0).Read.X, Input.Stick(4).Read.Y);
        } } })";
        require(execute(inputSource)=="false false false 0 0\n","InputManager source expressions returned unexpected default device state");
        {
            wobble::InputManager inputs(false);inputs.injectKeyEvent(wobble::KeyCode::Space,true);inputs.injectStick(4,0.25F,-0.5F);inputs.update();
            require(inputs.isPressed(wobble::KeyCode::Space),"injected pressed key state was not available");
            require(inputs.wasPressedThisFrame(wobble::KeyCode::Space),"pressed-this-frame edge was not detected");
            require(inputs.stickX(4)==0.25F&&inputs.stickY(4)==-0.5F,"injected stick values were not retained");
            require(inputs.waitForInput()==wobble::KeyCode::Space,"WaitForInput did not return the key code");
            inputs.update();require(!inputs.wasPressedThisFrame(wobble::KeyCode::Space),"key press edge lasted more than one update");
            inputs.injectKeyEvent(wobble::KeyCode::Space,false);inputs.update();
            require(inputs.isReleased(wobble::KeyCode::Space),"released key edge was not detected");
        }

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

        const std::string manualMemory=R"(namespace Main { class Program { void Main() { int* p = new int; *p = 41; print(*p); delete p; } } })";
        require(execute(manualMemory)=="41\n","manual pointer allocation/dereference/delete failed");
        {
            auto code=compile(manualMemory);std::istringstream input;std::ostringstream output;
            wobble::VirtualMachine vm(std::move(code),input,output);static_cast<void>(vm.run());
            require(vm.memoryStatistics().totalDeallocationCount>=1,"manual deallocation was not tracked");
        }
        const std::string manualArray=R"(namespace Main { class Program { void Main() { int* p = new int[3]; p[0] = 12; p[2] = 30; print(p[0] + p[2]); delete p; } } })";
        require(execute(manualArray)=="42\n","manual pointer array allocation/access failed");
        const std::string doubleFree=R"(namespace Main { class Program { void Main() { int* p = new int; delete p; delete p; } } })";
        expectRuntimeError([&]{static_cast<void>(execute(doubleFree));},"already freed");
        const std::string useAfterFree=R"(namespace Main { class Program { void Main() { int* p = new int; delete p; print(*p); } } })";
        expectRuntimeError([&]{static_cast<void>(execute(useAfterFree));},"freed memory handle");
        const std::string nullDereference=R"(namespace Main { class Program { void Main() { int* p; print(*p); } } })";
        expectRuntimeError([&]{static_cast<void>(execute(nullDereference));},"Null reference");

        const std::string managedGc=R"(using Mm; namespace Main { class Link { public Link next; } func void createCycle() { Link a = new Link(); Link b = new Link(); a.next = b; b.next = a; } class Program { void Main() { createCycle(); print(Mm.getObjectCount()); Mm.collect(); print(Mm.getObjectCount()); print(Mm.getCollectionCount()); } } })";
        require(execute(managedGc)=="3\n1\n1\n","managed mark/sweep or Mm statistics failed");
        {
            auto code=compile(managedGc);std::istringstream input;std::ostringstream output;
            wobble::VMOptions options;options.managedCollectionThreshold=1;
            wobble::VirtualMachine vm(std::move(code),input,output,options);static_cast<void>(vm.run());
            require(output.str().starts_with("3\n1\n"),"threshold GC changed live and unreachable object behavior");
            require(vm.memoryStatistics().collectionCount>=2,"managed allocation threshold did not trigger collection");
        }
        {
            auto code=compile(managedGc);std::ostringstream encoded;wobble::BytecodeWriter::write(code,encoded);
            std::istringstream serialized(encoded.str());auto loaded=wobble::BytecodeReader::read(serialized);
            require(loaded.mmEnabled,"WBC did not preserve the Mm module flag");
            std::istringstream input;std::ostringstream output;wobble::VirtualMachine vm(std::move(loaded),input,output);
            static_cast<void>(vm.run());require(output.str()=="3\n1\n1\n","Mm WBC roundtrip changed runtime behavior");
        }
        const std::string mixedMemory=R"(using Mm; namespace Main { class Player { public int health = 0; } class Program { void Main() { Player* p = new Player(); Player player = new Player(); p->health = 8; print(p->health, player.health); delete p; Mm.collect(); } } })";
        require(execute(mixedMemory)=="8 0\n","manual and managed allocation ownership did not coexist");
        std::cout<<"VM tests passed.\n";return 0;
    }
    catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}
