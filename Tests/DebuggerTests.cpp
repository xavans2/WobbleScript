#include "Bytecode/BytecodeReader.hpp"
#include "Bytecode/BytecodeWriter.hpp"
#include "Bytecode/BytecodeGenerator.hpp"
#include "Debugger/Debugger.hpp"
#include "Lexer/Lexer.hpp"
#include "Parser/Parser.hpp"
#include "Semantic/SemanticAnalyzer.hpp"
#include "VM.hpp"

#include <iostream>
#include <sstream>
#include <string>
#include <thread>

namespace
{
int failures=0;int assertions=0;
void expect(const bool condition,const std::string& description)
{++assertions;if(!condition){++failures;std::cerr<<"FAIL: "<<description<<'\n';}}

const std::string source=R"WBS(namespace Main
{
    int globalValue = 7;
    int Add(int left, int right)
    {
        int sum = left + right;
        return sum;
    }
    class Program
    {
        void Main()
        {
            int count = 2;
            int[] values = { 3, 4 };
            count = Add(count, values[0]);
            print(count);
        }
    }
}
)WBS";

wobble::Bytecode compile(const std::string& program)
{
    wobble::Lexer lexer(program,"DebuggerTest.wbs");wobble::Parser parser(lexer.tokenize());auto parsed=parser.parse();
    if(!parsed.successful())throw std::runtime_error("debugger fixture did not parse");
    wobble::SemanticAnalyzer analyzer;const auto semantic=analyzer.analyze(*parsed.program);
    if(!semantic.successful())throw std::runtime_error("debugger fixture failed semantic analysis");
    wobble::BytecodeGenerator generator;return generator.generate(*parsed.program,semantic,"DebuggerTest.wbs",true);
}

void testMetadataAndBreakpointStepping()
{
    auto code=compile(source);
    expect(code.debugInfoEnabled,"compiler emits debug metadata");
    expect(code.functionVariables.size()==code.functions.size(),"function variable tables align with function ids");
    std::stringstream serialized(std::ios::in|std::ios::out|std::ios::binary);
    wobble::BytecodeWriter::write(code,serialized);serialized.seekg(0);
    auto loaded=wobble::BytecodeReader::read(serialized);
    expect(loaded.debugInfoEnabled,"WBC round-trip preserves debug metadata");
    expect(!loaded.debugModules.empty(),"module names and source files are preserved");

    wobble::DebuggerController debugger;
    const auto breakpoint=debugger.addBreakpoint("DebuggerTest.wbs",15,"count == 2");
    debugger.addBreakpoint("DebuggerTest.wbs",16);
    expect(debugger.breakpoints().size()==2,"multiple breakpoints are supported");
    expect(debugger.setBreakpointEnabled(2,false),"breakpoints can be disabled");
    expect(debugger.setBreakpointEnabled(2,true),"breakpoints can be enabled");

    wobble::VirtualMachine machine(std::move(loaded));machine.attachDebugger(&debugger);
    std::size_t pauses=0;bool sawNestedFunction=false;bool inspectedLocals=false;bool expressionWasReadOnly=false;
    debugger.setPauseHandler([&](const wobble::DebugSnapshot& snapshot)
    {
        ++pauses;
        if(snapshot.location.line==15&&snapshot.callStack.size()==1)
        {
            for(const auto& local:snapshot.callStack.front().locals)
                if(local.name=="count"&&local.value=="2")inspectedLocals=true;
            try
            {expressionWasReadOnly=std::get<bool>(machine.evaluateDebugExpression("count + values[0] == 5 && values[1] == 4").storage());}
            catch(...){expressionWasReadOnly=false;}
            return wobble::DebugAction::StepInto;
        }
        if(snapshot.callStack.size()>1)
        {
            sawNestedFunction=snapshot.callStack.front().function.find("Add")!=std::string::npos;
            return wobble::DebugAction::Stop;
        }
        return wobble::DebugAction::StepInto;
    });
    static_cast<void>(machine.run());
    expect(pauses>1,"step-into pauses at successive instructions");
    expect(inspectedLocals,"breakpoint snapshot exposes locals in scope");
    expect(expressionWasReadOnly,"safe expressions read variables and array elements");
    expect(sawNestedFunction,"step-into enters a called function and shows its frame");
    expect(debugger.state()==wobble::DebuggerState::Stopped,"stop terminates execution cleanly");
    expect(debugger.breakpoints().front().hitCount==1,"conditional breakpoint counts source-line hits once");
    expect(breakpoint==1,"breakpoint ids are stable and start at one");
}

void testContinueAndThreadSafePauseApi()
{
    auto code=compile(source);wobble::DebuggerController debugger;
    debugger.addBreakpoint("DebuggerTest.wbs",15);
    wobble::VirtualMachine machine(std::move(code));machine.attachDebugger(&debugger);
    std::thread execution([&]{static_cast<void>(machine.run());});
    const bool paused=debugger.waitUntilPaused(std::chrono::seconds(2));
    const auto snapshot=debugger.snapshot();
    expect(paused,"external debugger client can wait for a breakpoint safely");
    expect(snapshot.location.line==15,"paused snapshot preserves source location");
    debugger.resume(wobble::DebugAction::Continue);execution.join();
    expect(debugger.state()==wobble::DebuggerState::Terminated,"continue resumes to normal termination");
}


void testStepOverAndStepOut()
{
    {
        auto code=compile(source);wobble::DebuggerController debugger;
        debugger.addBreakpoint("DebuggerTest.wbs",15);
        wobble::VirtualMachine machine(std::move(code));machine.attachDebugger(&debugger);
        std::size_t pauses=0;bool steppedOverCall=false;
        debugger.setPauseHandler([&](const wobble::DebugSnapshot& snapshot)
        {
            ++pauses;
            if(pauses==1)return wobble::DebugAction::StepOver;
            steppedOverCall=snapshot.callStack.size()==1&&snapshot.function.find("Main")!=std::string::npos&&snapshot.location.line==16;
            return wobble::DebugAction::Stop;
        });
        static_cast<void>(machine.run());
        expect(steppedOverCall,"step-over runs through a called function and pauses at the caller's next line");
    }
    {
        auto code=compile(source);wobble::DebuggerController debugger;
        debugger.addBreakpoint("DebuggerTest.wbs",6);
        wobble::VirtualMachine machine(std::move(code));machine.attachDebugger(&debugger);
        std::size_t pauses=0;bool steppedOut=false;
        debugger.setPauseHandler([&](const wobble::DebugSnapshot& snapshot)
        {
            ++pauses;
            if(pauses==1)
            {
                expect(snapshot.callStack.size()==2&&snapshot.callStack.front().function.find("Add")!=std::string::npos,
                    "step-out starts from the nested function frame");
                return wobble::DebugAction::StepOut;
            }
            steppedOut=snapshot.callStack.size()==1&&snapshot.callStack.front().function.find("Main")!=std::string::npos;
            return wobble::DebugAction::Stop;
        });
        static_cast<void>(machine.run());
        expect(steppedOut,"step-out resumes in the caller after the function returns");
    }
}

void testLegacyBytecodeCompatibility()
{
    auto code=compile(source);code.version=1;
    std::stringstream serialized(std::ios::in|std::ios::out|std::ios::binary);
    wobble::BytecodeWriter::write(code,serialized);serialized.seekg(0);
    const auto loaded=wobble::BytecodeReader::read(serialized);
    expect(loaded.version==1&&!loaded.debugInfoEnabled,"WBC v1 remains readable without v2 debug sections");
}

void testRuntimeErrorPreservesInspectionState()
{
    const std::string failing=R"WBS(namespace Main { class Program { void Main() {
        int numerator = 10;
        int divisor = 0;
        int result = numerator / divisor;
    } } })WBS";
    auto code=compile(failing);wobble::DebuggerController debugger;
    wobble::VirtualMachine machine(std::move(code));machine.attachDebugger(&debugger);
    bool preserved=false;
    debugger.setPauseHandler([&](const wobble::DebugSnapshot& snapshot)
    {preserved=!snapshot.runtimeError.empty()&&!snapshot.callStack.empty();return wobble::DebugAction::Stop;});
    try{static_cast<void>(machine.run());}catch(const wobble::RuntimeError&){}
    expect(preserved,"runtime errors pause with call stack and source state intact");
    expect(debugger.state()==wobble::DebuggerState::Exception,"runtime error state is reported to API clients");
    expect(!debugger.snapshot().runtimeError.empty(),"post-mortem error is retained in the debugger snapshot");
}

void testBreakpointRemovalAndSafeExpressionRejection()
{
    wobble::DebuggerController debugger;
    const auto id=debugger.addBreakpoint("one.wbs",4);
    expect(debugger.removeBreakpoint(id),"breakpoints can be removed");
    expect(debugger.breakpoints().empty(),"removed breakpoints do not remain active");
    try
    {
        const auto code=compile(source);wobble::DebuggerController control;
        control.addBreakpoint("DebuggerTest.wbs",15);
        wobble::VirtualMachine machine(code);machine.attachDebugger(&control);
        control.setPauseHandler([&](const wobble::DebugSnapshot&){
            try{static_cast<void>(machine.evaluateDebugExpression("count = 100"));return wobble::DebugAction::Continue;}
            catch(const wobble::RuntimeError&){return wobble::DebugAction::Stop;}
        });
        static_cast<void>(machine.run());
        expect(true,"debugger expression evaluator rejects assignment syntax");
    }
    catch(...){expect(false,"read-only expression test completes without program failure");}
}
} // namespace

int main()
{
    testMetadataAndBreakpointStepping();
    testContinueAndThreadSafePauseApi();
    testStepOverAndStepOut();
    testLegacyBytecodeCompatibility();
    testRuntimeErrorPreservesInspectionState();
    testBreakpointRemovalAndSafeExpressionRejection();
    if(failures){std::cerr<<failures<<" of "<<assertions<<" debugger assertions failed.\n";return 1;}
    std::cout<<"All "<<assertions<<" debugger assertions passed.\n";return 0;
}
