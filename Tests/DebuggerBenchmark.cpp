#include "Bytecode/BytecodeGenerator.hpp"
#include "Debugger/Debugger.hpp"
#include "Lexer/Lexer.hpp"
#include "Parser/Parser.hpp"
#include "Semantic/SemanticAnalyzer.hpp"
#include "VM.hpp"

#include <chrono>
#include <iostream>
#include <string>

namespace
{
constexpr int iterations=1000;
constexpr int repetitions=3;
const std::string source=R"WBS(namespace Main
{
    class Program
    {
        void Main()
        {
            int total = 0;
            for (int index = 0; index < 1000; index++)
            {
                total = total + index;
            }
        }
    }
}
)WBS";

wobble::Bytecode compileProgram()
{
    wobble::Lexer lexer(source,"DebuggerBenchmark.wbs");wobble::Parser parser(lexer.tokenize());
    const auto parsed=parser.parse();if(!parsed.successful())throw std::runtime_error("benchmark source parse failed");
    wobble::SemanticAnalyzer analyzer;const auto semantic=analyzer.analyze(*parsed.program);
    if(!semantic.successful())throw std::runtime_error("benchmark source semantic analysis failed");
    wobble::BytecodeGenerator generator;return generator.generate(*parsed.program,semantic,"DebuggerBenchmark.wbs",true);
}

template<class Run> double measure(const int count,Run run)
{
    const auto start=std::chrono::steady_clock::now();
    for(int i=0;i<count;++i)run();
    const auto finish=std::chrono::steady_clock::now();
    return std::chrono::duration<double,std::milli>(finish-start).count()/count;
}
}

int main()
{
    try
    {
        const auto bytecode=compileProgram();
        const auto normal=measure(repetitions,[&]{wobble::VirtualMachine machine(bytecode);static_cast<void>(machine.run());});
        const auto attached=measure(repetitions,[&]
        {
            wobble::DebuggerController debugger;wobble::VirtualMachine machine(bytecode);
            machine.attachDebugger(&debugger);static_cast<void>(machine.run());
        });
        const auto breakpoint=measure(repetitions,[&]
        {
            wobble::DebuggerController debugger;debugger.addBreakpoint("DebuggerBenchmark.wbs",10);
            debugger.setPauseHandler([](const wobble::DebugSnapshot&){return wobble::DebugAction::Continue;});
            wobble::VirtualMachine machine(bytecode);machine.attachDebugger(&debugger);static_cast<void>(machine.run());
        });
        const auto overhead=[](const double value,const double baseline){return (value/baseline-1.0)*100.0;};
        std::cout<<"VM execution benchmark ("<<iterations<<" loop iterations, "<<repetitions<<" runs; mean ms/run)\n"
                 <<"Debugger disabled:         "<<normal<<" ms (baseline)\n"
                 <<"Debugger attached, no bp:  "<<attached<<" ms ("<<overhead(attached,normal)<<"% overhead)\n"
                 <<"One line breakpoint:       "<<breakpoint<<" ms ("<<overhead(breakpoint,normal)<<"% overhead)\n";
        return 0;
    }
    catch(const std::exception& error){std::cerr<<"Benchmark failed: "<<error.what()<<'\n';return 1;}
}
