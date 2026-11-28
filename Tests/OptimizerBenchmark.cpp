#include "Bytecode/BytecodeGenerator.hpp"
#include "Optimizer/BytecodeOptimizer.hpp"
#include "Lexer/Lexer.hpp"
#include "Parser/Parser.hpp"
#include "Semantic/SemanticAnalyzer.hpp"
#include "VM.hpp"

#include <array>
#include <chrono>
#include <iostream>
#include <string>

namespace
{
struct Workload {const char* name;const char* source;};
const std::array<Workload,4> workloads{{
    {"arithmetic-loop",R"WBS(namespace Main { class Program { void Main() {
        int sum = 0;
        for (int index = 0; index < 1000; index++) { sum = sum + (3 * 4 + 2); }
    } } })WBS"},
    {"function-calls",R"WBS(namespace Main {
        int Add(int left, int right) { return left + right; }
        class Program { void Main() {
            int sum = 0;
            for (int index = 0; index < 1000; index++) { sum = Add(sum, index); }
        } }
    })WBS"},
    {"array-access",R"WBS(namespace Main { class Program { void Main() {
        int[] values = { 1, 2, 3, 4 };
        int sum = 0;
        for (int outer = 0; outer < 250; outer++) {
            for (int index = 0; index < 4; index++) { sum = sum + values[index]; }
        }
    } } })WBS"},
    {"object-string-alloc",R"WBS(namespace Main {
        class Counter { public int value = 1; }
        class Program { void Main() {
            Counter counter = new Counter();
            string text = "";
            for (int index = 0; index < 100; index++) { counter.value = counter.value + 1; text = text + "x"; }
        } }
    })WBS"}
}};
constexpr int runs=20;

wobble::Bytecode compile(const Workload& workload,const wobble::OptimizationLevel level,
                         wobble::OptimizationStatistics& stats,double& compileMs)
{
    const auto start=std::chrono::steady_clock::now();
    wobble::Lexer lexer(workload.source,std::string(workload.name)+".wbs");wobble::Parser parser(lexer.tokenize());
    const auto parsed=parser.parse();if(!parsed.successful())throw std::runtime_error(std::string(workload.name)+" parse failed");
    wobble::SemanticAnalyzer analyzer;const auto semantic=analyzer.analyze(*parsed.program);
    if(!semantic.successful())throw std::runtime_error(std::string(workload.name)+" semantic analysis failed: "+semantic.errors.front().description());
    wobble::BytecodeGenerator generator;auto bytecode=generator.generate(*parsed.program,semantic,workload.name,true);
    stats=wobble::BytecodeOptimizer::optimize(bytecode,{level});
    compileMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    return bytecode;
}

double executeMs(const wobble::Bytecode& bytecode)
{
    const auto start=std::chrono::steady_clock::now();
    for(int i=0;i<runs;++i){wobble::VirtualMachine vm(bytecode);static_cast<void>(vm.run());}
    return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()/runs;
}
}

int main()
{
    try
    {
        std::cout<<"Per-workload mean timings in ms ("<<runs<<" VM runs per optimization level)\n";
        std::cout<<"workload            level  compile   execute   WBC bytes  instructions\n";
        for(const auto& workload:workloads)
            for(const auto level:{wobble::OptimizationLevel::O0,wobble::OptimizationLevel::O1,
                                  wobble::OptimizationLevel::O2,wobble::OptimizationLevel::O3})
            {
                wobble::OptimizationStatistics stats;double compileTime=0.0;
                const auto bytecode=compile(workload,level,stats,compileTime);
                const auto execution=executeMs(bytecode);
                std::cout.width(20);std::cout<<std::left<<workload.name<<' '
                         <<wobble::BytecodeOptimizer::levelName(level)<<"  "
                         <<compileTime<<"  "<<execution<<"  "<<stats.optimizedBytecodeBytes<<"  "
                         <<stats.optimizedInstructions<<'\n';
            }
        return 0;
    }
    catch(const std::exception& error){std::cerr<<"Optimizer benchmark failed: "<<error.what()<<'\n';return 1;}
}
