#include "DebuggerCLI.hpp"

#include "../../Compiler/Bytecode/Disassembler.hpp"
#include "../VM.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <string_view>

namespace wobble
{
namespace
{
std::string trim(std::string value)
{
    const auto first=std::find_if_not(value.begin(),value.end(),[](const unsigned char c){return std::isspace(c)!=0;});
    const auto last=std::find_if_not(value.rbegin(),value.rend(),[](const unsigned char c){return std::isspace(c)!=0;}).base();
    if(first>=last)return {};return std::string(first,last);
}

bool parseUnsigned(const std::string& text,std::uint32_t& value)
{
    if(text.empty())return false;
    std::uint64_t number=0;
    for(const char c:text){if(c<'0'||c>'9')return false;number=number*10U+static_cast<unsigned>(c-'0');if(number>UINT32_MAX)return false;}
    value=static_cast<std::uint32_t>(number);return true;
}

void showSource(const SourceLocation& location,std::ostream& out)
{
    if(location.filename.empty()||location.line==0)return;
    std::ifstream file(location.filename);if(!file){out<<"Source unavailable: "<<location.filename<<'\n';return;}
    std::vector<std::string> lines;std::string line;while(std::getline(file,line))lines.push_back(std::move(line));
    const auto center=static_cast<std::size_t>(location.line-1);const auto first=center>2?center-2:0;const auto end=std::min(lines.size(),center+3);
    for(std::size_t i=first;i<end;++i)out<<(i==center?"> ":"  ")<<i+1<<" | "<<lines[i]<<'\n';
}

void showLocation(const DebugSnapshot& snapshot,std::ostream& out)
{
    out<<"Paused at "<<snapshot.location.filename<<":"<<snapshot.location.line<<":"<<snapshot.location.column
       <<" in "<<snapshot.function<<"\nInstruction "<<snapshot.instructionIndex<<" (offset "
       <<snapshot.instructionOffset<<"): "<<opcodeName(snapshot.opcode);
    for(const auto& operand:snapshot.operands)out<<' '<<operand;
    out<<'\n';
    if(!snapshot.runtimeError.empty())out<<"Runtime error: "<<snapshot.runtimeError<<'\n';
    showSource(snapshot.location,out);
}

void showHelp(std::ostream& out)
{
    out<<"Commands:\n"
       <<"  break <line> | <file>:<line> [if <expression>]   add a line breakpoint\n"
       <<"  breakpoints                                      list breakpoints\n"
       <<"  delete <id> | disable <id> | enable <id>         manage breakpoints\n"
       <<"  continue, step, next, finish, restart, stop       control execution\n"
       <<"  stack, frame <index>, locals, globals             inspect frames and values\n"
       <<"  print <expression>                               evaluate a read-only expression\n"
       <<"  memory, bytecode, source, help                    inspect runtime/compiler state\n";
}

void showBreakpoints(const DebuggerController& debugger,std::ostream& out)
{
    const auto list=debugger.breakpoints();if(list.empty()){out<<"No breakpoints.\n";return;}
    for(const auto& bp:list)out<<'#'<<bp.id<<' '<<(bp.enabled?"enabled":"disabled")<<' '
        <<bp.file<<':'<<bp.line<<(bp.condition.empty()?"":" if "+bp.condition)
        <<" hits="<<bp.hitCount<<'\n';
}

std::optional<DebugAction> commandLoop(const DebugSnapshot& initial,VirtualMachine& vm,
    DebuggerController& debugger,std::string& defaultSource,std::size_t& selectedFrame,
    std::istream& input,std::ostream& output)
{
    auto snapshot=initial;
    // The synthetic entry frame often points at a configured relative filename
    // (for example `main.wbs`) that is not relative to the debugger's current
    // directory. Keep the source path supplied by the CLI until a real,
    // resolvable instruction source location is available.
    if(!snapshot.location.filename.empty()&&
       (defaultSource.empty()||std::filesystem::exists(snapshot.location.filename)))
        defaultSource=snapshot.location.filename;
    if(!defaultSource.empty()&&!snapshot.location.filename.empty()&&
       !std::filesystem::exists(snapshot.location.filename)&&std::filesystem::exists(defaultSource))
        snapshot.location.filename=defaultSource;
    showLocation(snapshot,output);
    for(;;)
    {
        output<<"(wbs-debug) "<<std::flush;
        std::string commandLine;if(!std::getline(input,commandLine))return DebugAction::Stop;
        commandLine=trim(std::move(commandLine));if(commandLine.empty())continue;
        const auto split=commandLine.find(' ');const auto command=commandLine.substr(0,split);
        const auto argument=split==std::string::npos?std::string{}:trim(commandLine.substr(split+1));
        if(command=="help"){showHelp(output);continue;}
        if(command=="breakpoints"){showBreakpoints(debugger,output);continue;}
        if(command=="break")
        {
            auto spec=argument;std::string condition;
            if(const auto separator=spec.find(" if ");separator!=std::string::npos){condition=trim(spec.substr(separator+4));spec=trim(spec.substr(0,separator));}
            std::string file=defaultSource;std::string lineText=spec;
            if(const auto colon=spec.find_last_of(':');colon!=std::string::npos)
            {std::uint32_t parsedLine=0;if(parseUnsigned(spec.substr(colon+1),parsedLine)){file=spec.substr(0,colon);lineText=spec.substr(colon+1);}}
            std::uint32_t line=0;if(file.empty()||!parseUnsigned(lineText,line)||line==0)
            {output<<"Usage: break <line> or break <file>:<line> [if <expression>]\n";continue;}
            const auto id=debugger.addBreakpoint(file,line,std::move(condition));
            output<<"Added breakpoint #"<<id<<" at "<<file<<':'<<line<<".\n";continue;
        }
        if(command=="delete"||command=="disable"||command=="enable")
        {
            std::uint32_t id=0;if(!parseUnsigned(argument,id)){output<<"Expected a breakpoint id.\n";continue;}
            const bool changed=command=="delete"?debugger.removeBreakpoint(id):debugger.setBreakpointEnabled(id,command=="enable");
            output<<(changed?"Breakpoint updated.\n":"No breakpoint with that id.\n");continue;
        }
        if(command=="stack")
        {
            for(const auto& frame:snapshot.callStack)output<<'#'<<frame.index<<" "<<frame.function<<" at "
                <<frame.location.filename<<':'<<frame.location.line<<':'<<frame.location.column<<'\n';
            output<<"Operand stack:";for(const auto& value:snapshot.operandStack)output<<" ["<<value<<']';output<<'\n';continue;
        }
        if(command=="frame")
        {
            std::uint32_t index=0;if(!parseUnsigned(argument,index)||index>=snapshot.callStack.size())
            {output<<"Frame index is outside the current call stack.\n";continue;}
            selectedFrame=index;const auto& frame=snapshot.callStack[index];
            output<<"Selected #"<<index<<" "<<frame.function<<" at "<<frame.location.filename<<':'<<frame.location.line<<'\n';continue;
        }
        if(command=="locals")
        {
            if(selectedFrame>=snapshot.callStack.size()){output<<"No selected frame.\n";continue;}
            const auto& locals=snapshot.callStack[selectedFrame].locals;
            if(locals.empty())output<<"No visible locals in this frame.\n";
            for(const auto& value:locals)output<<value.name<<" : "<<value.type<<" = "<<value.value
                <<" ["<<value.scope<<"]"<<(value.address.empty()?"":" "+value.address)
                <<(value.address.empty()?"":value.managed?" managed":" manual")<<'\n';
            continue;
        }
        if(command=="globals")
        {for(const auto& value:snapshot.globals)output<<value.name<<" : "<<value.type<<" = "<<value.value<<'\n';continue;}
        if(command=="print")
        {
            if(argument.empty()){output<<"Usage: print <expression>\n";continue;}
            try{const auto value=vm.evaluateDebugExpression(argument,selectedFrame);output<<value.typeName()<<" = "<<vm.formatDebugValue(value)<<'\n';}
            catch(const std::exception& error){output<<error.what()<<'\n';}
            continue;
        }
        if(command=="memory")
        {
            const auto& memory=snapshot.memory;
            output<<"Allocated: "<<memory.allocatedBytes()<<" bytes (manual "<<memory.manualAllocatedBytes
                <<", managed "<<memory.managedAllocatedBytes<<")\nAllocations: "<<memory.activeAllocations
                <<" active / "<<memory.totalAllocationCount<<" total; collections "<<memory.collectionCount<<'\n';
            for(const auto& allocation:snapshot.allocations)output<<'#'<<allocation.id<<" "<<allocation.type
                <<" bytes="<<allocation.bytes<<" elements="<<allocation.elementCount<<' '
                <<(allocation.owner==AllocationOwner::Managed?"managed":"manual")<<" at "
                <<allocation.location.filename<<':'<<allocation.location.line<<'\n';
            continue;
        }
        if(command=="bytecode")
        {
            if(selectedFrame>=snapshot.callStack.size()){output<<"No selected frame.\n";continue;}
            Disassembler::writeFunction(vm.bytecode(),snapshot.callStack[selectedFrame].functionId,output);continue;
        }
        if(command=="source"){showSource(snapshot.location,output);continue;}
        if(command=="pause"){output<<"Execution is already paused.\n";continue;}
        if(command=="continue"||command=="c")return DebugAction::Continue;
        if(command=="step"||command=="s")return DebugAction::StepInto;
        if(command=="next"||command=="n")return DebugAction::StepOver;
        if(command=="finish"||command=="out")return DebugAction::StepOut;
        if(command=="restart")return DebugAction::Restart;
        if(command=="stop"||command=="quit"||command=="q")return DebugAction::Stop;
        output<<"Unknown command '"<<command<<"'. Type 'help' for the command list.\n";
    }
}
} // namespace

int DebuggerCLI::run(Bytecode bytecode,std::string defaultSource,std::istream& input,std::ostream& output)
{
    if(!bytecode.debugInfoEnabled)
    {output<<"This bytecode was built without debug metadata. Rebuild with --debug.\n";return 2;}
    DebuggerController debugger;std::size_t selectedFrame=0;
    for(;;)
    {
        VirtualMachine machine(bytecode);machine.attachDebugger(&debugger);
        debugger.setPauseHandler([&](const DebugSnapshot& snapshot)
        {return commandLoop(snapshot,machine,debugger,defaultSource,selectedFrame,input,output).value_or(DebugAction::Stop);});
        debugger.requestPause();
        output<<"WobbleScript Debugger started. Type 'help' at the pause prompt.\n";
        try{static_cast<void>(machine.run());output<<"Program terminated.\n";}
        catch(const RuntimeError& error)
        {if(!debugger.restartRequested())output<<"Program stopped with runtime error: "<<error.description()<<'\n';}
        if(debugger.restartRequested())
        {debugger.resetForRestart();selectedFrame=0;output<<"Restarting program.\n";continue;}
        return debugger.state()==DebuggerState::Exception?1:0;
    }
}
} // namespace wobble
