#include "Bytecode/BytecodeGenerator.hpp"
#include "Bytecode/BytecodeReader.hpp"
#include "Bytecode/BytecodeWriter.hpp"
#include "Lexer/Lexer.hpp"
#include "Optimizer/BytecodeOptimizer.hpp"
#include "Parser/Parser.hpp"
#include "Semantic/SemanticAnalyzer.hpp"
#include "VM.hpp"

#include <iostream>
#include <sstream>
#include <string>

namespace
{
int assertions=0,failures=0;
void expect(const bool condition,const std::string& message)
{++assertions;if(!condition){++failures;std::cerr<<"FAIL: "<<message<<'\n';}}

wobble::Bytecode compile(const std::string& source)
{
    wobble::Lexer lexer(source,"OptimizerTest.wbs");wobble::Parser parser(lexer.tokenize());const auto parsed=parser.parse();
    if(!parsed.successful())throw std::runtime_error("optimizer fixture failed to parse");
    wobble::SemanticAnalyzer analyzer;const auto semantic=analyzer.analyze(*parsed.program);
    if(!semantic.successful())throw std::runtime_error("optimizer fixture failed semantic analysis");
    wobble::BytecodeGenerator generator;return generator.generate(*parsed.program,semantic,"OptimizerTest.wbs",true);
}

struct ExecutionResult {std::string output,error;};
ExecutionResult execute(const wobble::Bytecode& bytecode)
{
    std::ostringstream output;auto* prior=std::cout.rdbuf(output.rdbuf());ExecutionResult result;
    try{wobble::VirtualMachine machine(bytecode);static_cast<void>(machine.run());}
    catch(const wobble::RuntimeError& error){result.error=error.description();}
    std::cout.rdbuf(prior);result.output=output.str();return result;
}

constexpr const char* program=R"WBS(namespace Main
{
    int globalValue = 4;
    int Add(int left, int right)
    {
        return left + right;
    }
    class Program
    {
        void Main()
        {
            int value = 1 + 2 * 3;
            int propagated = value + 5;
            bool enabled = false;
            bool safe = false && (1 / 0 == 0);
            if (enabled || safe)
            {
                print(999);
            }
            else
            {
                propagated = Add(propagated, globalValue);
            }
            print(propagated);
        }
    }
}
)WBS";

void testLevelsPreserveOutputAndReduceWork()
{
    auto original=compile(program);const auto expected=execute(original);
    const auto originalCount=original.instructions.size();
    expect(expected.error.empty()&&expected.output=="16\n","O0 execution has expected output");
    for(const auto level:{wobble::OptimizationLevel::O0,wobble::OptimizationLevel::O1,
                          wobble::OptimizationLevel::O2,wobble::OptimizationLevel::O3})
    {
        auto optimized=original;const auto stats=wobble::BytecodeOptimizer::optimize(optimized,{level});
        const auto actual=execute(optimized);
        expect(actual.output==expected.output&&actual.error==expected.error,
            wobble::BytecodeOptimizer::levelName(level)+" preserves program behavior");
        expect(stats.optimizedInstructions==optimized.instructions.size(),"reported instruction count matches output bytecode");
        if(level==wobble::OptimizationLevel::O0)
            expect(optimized.instructions.size()==originalCount,"O0 preserves the generated instruction stream");
        if(level==wobble::OptimizationLevel::O1)
            expect(optimized.instructions.size()<originalCount,"O1 folds constants and removes unreachable code");
        if(level==wobble::OptimizationLevel::O2)
            expect(stats.constantsPropagated>0,"O2 propagates known local constants");
        if(level==wobble::OptimizationLevel::O3)
        {
            std::stringstream stream(std::ios::in|std::ios::out|std::ios::binary);
            wobble::BytecodeWriter::write(optimized,stream);stream.seekg(0);
            const auto roundTrip=wobble::BytecodeReader::read(stream);
            bool scopesMatch=roundTrip.functionVariables.size()==optimized.functionVariables.size();
            if(scopesMatch)for(std::size_t f=0;f<roundTrip.functionVariables.size();++f)
            {
                if(roundTrip.functionVariables[f].size()!=optimized.functionVariables[f].size()){scopesMatch=false;break;}
                for(std::size_t v=0;v<roundTrip.functionVariables[f].size();++v)
                    if(roundTrip.functionVariables[f][v].scopeStartInstruction!=optimized.functionVariables[f][v].scopeStartInstruction||
                       roundTrip.functionVariables[f][v].scopeEndInstruction!=optimized.functionVariables[f][v].scopeEndInstruction)
                    {scopesMatch=false;break;}
            }
            expect(roundTrip.debugInfoEnabled&&scopesMatch,
                "optimized WBC keeps remapped debugger scopes after serialization");
        }
    }
}

void testErrorsRemainRuntimeErrors()
{
    const std::string failing=R"WBS(namespace Main { class Program { void Main() {
        int divisor = 0;
        int value = 12 / divisor;
        print(value);
    } } })WBS";
    auto original=compile(failing);const auto expected=execute(original);
    expect(expected.error.find("Division by zero")!=std::string::npos,"O0 preserves division-by-zero runtime error");
    for(const auto level:{wobble::OptimizationLevel::O1,wobble::OptimizationLevel::O2,wobble::OptimizationLevel::O3})
    {
        auto optimized=original;static_cast<void>(wobble::BytecodeOptimizer::optimize(optimized,{level}));
        const auto actual=execute(optimized);
        expect(actual.error==expected.error,wobble::BytecodeOptimizer::levelName(level)+" preserves runtime error and source message");
    }
}

void testDebuggerBreakpointsAfterOptimization()
{
    auto optimized=compile(program);static_cast<void>(wobble::BytecodeOptimizer::optimize(optimized,{wobble::OptimizationLevel::O2}));
    wobble::DebuggerController debugger;debugger.addBreakpoint("OptimizerTest.wbs",24);
    wobble::VirtualMachine machine(std::move(optimized));machine.attachDebugger(&debugger);
    bool hit=false,localCorrect=false;debugger.setPauseHandler([&](const wobble::DebugSnapshot& snapshot)
    {
        hit=snapshot.location.line==24&&!snapshot.callStack.empty();
        if(hit)for(const auto& local:snapshot.callStack.front().locals)
            if(local.name=="propagated"&&local.value=="16")localCorrect=true;
        return wobble::DebugAction::Stop;
    });
    static_cast<void>(machine.run());
    expect(hit,"source breakpoint and call frames remain valid in optimized bytecode");
    expect(localCorrect,"debugger locals stay accurate after constant propagation");
}
}

int main()
{
    testLevelsPreserveOutputAndReduceWork();
    testErrorsRemainRuntimeErrors();
    testDebuggerBreakpointsAfterOptimization();
    if(failures){std::cerr<<failures<<" of "<<assertions<<" optimizer assertions failed.\n";return 1;}
    std::cout<<"All "<<assertions<<" optimizer assertions passed.\n";return 0;
}
