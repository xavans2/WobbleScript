#include "VM.hpp"
#include "Debugger/ExpressionEvaluator.hpp"

#include "../Compiler/Bytecode/Opcode.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <thread>
#include <type_traits>
#include <unordered_set>

namespace wobble
{
namespace
{
constexpr std::size_t MaxAllocationBytes=64U*1024U*1024U;
std::string executionContextSuffix(const std::uint64_t id)
{
    if(id==0)return {};
    std::ostringstream details;
    details<<"\nExecution context: "<<id<<"\nWorker thread: "<<std::this_thread::get_id();
    return details.str();
}
RuntimeValue defaultField(const std::string& type)
{
    if(type=="int")return RuntimeValue(std::int64_t{0});
    if(type=="float")return RuntimeValue(0.0F);
    if(type=="double")return RuntimeValue(0.0);
    if(type=="bool")return RuntimeValue(false);
    if(type=="string")return RuntimeValue(std::string{});
    if(type=="char")return RuntimeValue(std::string{});
    return RuntimeValue{};
}
bool isOrderedString(const RuntimeValue& value){return std::holds_alternative<std::string>(value.storage());}
}

VirtualMachine::VirtualMachine(Bytecode bytecode,VMOptions options)
    :VirtualMachine(std::move(bytecode),std::cin,std::cout,options){}

VirtualMachine::VirtualMachine(Bytecode bytecode,std::istream& input,std::ostream& output,VMOptions options)
    :VirtualMachine(std::make_shared<const Bytecode>(std::move(bytecode)),input,output,options)
{}

VirtualMachine::VirtualMachine(std::shared_ptr<const Bytecode> bytecode,std::istream& input,
                               std::ostream& output,VMOptions options)
    :bytecode_(std::move(bytecode)),options_(std::move(options)),stack_(options_.maximumStackSize),
     input_(&input),output_(&output),memory_(options_.managedCollectionThreshold),
     inputManager_(options_.enablePlatformBackend)
{
    if(!bytecode_)throw RuntimeError("Bytecode storage must not be null.");
    if(options_.maximumStackSize==0)throw RuntimeError("Maximum operand stack size must be greater than zero.");
    if(options_.maximumCallDepth==0)throw RuntimeError("Maximum call depth must be greater than zero.");
    if(bytecode_->entryFunctionId==NoFunction||bytecode_->entryFunctionId>=bytecode_->functions.size())
        throw RuntimeError("Bytecode has no valid entry function.");
    if(options_.enableProfiler)profiler_=std::make_unique<RuntimeProfiler>(*bytecode_);
    prepareQuickInstructions();
    std::size_t count=0;
    for(const auto& global:bytecode_->globals)
    {
        if(global.slot>=1'000'000U)throw RuntimeError("Global slot exceeds the VM safety limit.");
        count=std::max(count,static_cast<std::size_t>(global.slot)+1);
    }
    globals_.resize(count);
}

std::optional<ProfileReport> VirtualMachine::profilerReport() const
{
    if(!profiler_)return std::nullopt;
    return profiler_->snapshot(memory_.statistics());
}

SourceLocation VirtualMachine::location(const Instruction& instruction)const
{
    std::string file;
    if(instruction.sourceFile<bytecode_->stringTable.size())file=bytecode_->stringTable[instruction.sourceFile];
    return {std::move(file),instruction.line,instruction.column};
}

void VirtualMachine::setCurrentInstructionLocation(const Instruction& instruction)
{
    if(instruction.sourceFile!=currentInstructionSourceFile_)
    {
        currentInstructionLocation_.filename=instruction.sourceFile<bytecode_->stringTable.size()
            ?bytecode_->stringTable[instruction.sourceFile]:std::string{};
        currentInstructionSourceFile_=instruction.sourceFile;
    }
    currentInstructionLocation_.line=instruction.line;
    currentInstructionLocation_.column=instruction.column;
}

void VirtualMachine::prepareQuickInstructions()
{
    const auto& code=bytecode_->instructions;
    quickInstructions_.resize(code.size());
    std::vector<bool> branchTargets(code.size(),false);
    for(const auto& instruction:code)
    {
        if((instruction.opcode==Opcode::Jump||instruction.opcode==Opcode::JumpIfFalse||
            instruction.opcode==Opcode::JumpIfTrue)&&!instruction.operands.empty()&&
           instruction.operands[0]>=0&&static_cast<std::uint64_t>(instruction.operands[0])<code.size())
            branchTargets[static_cast<std::size_t>(instruction.operands[0])]=true;
    }

    const auto constantInteger=[&](const Instruction& instruction)->const std::int64_t*
    {
        if(instruction.opcode!=Opcode::PushInt||instruction.operands.size()!=1||instruction.operands[0]<0||
           static_cast<std::uint64_t>(instruction.operands[0])>=bytecode_->constants.size())return nullptr;
        const auto& constant=bytecode_->constants[static_cast<std::size_t>(instruction.operands[0])];
        return constant.kind==ConstantKind::Integer?std::get_if<std::int64_t>(&constant.value):nullptr;
    };
    const auto hasInteriorBranch=[&](const std::size_t start,const std::size_t length)
    {
        for(std::size_t index=start+1;index<start+length;++index)
            if(branchTargets[index])return true;
        return false;
    };

    for(const auto& function:bytecode_->functions)
    {
        if(function.isNative||function.startInstruction>code.size()||
           function.instructionCount>code.size()-function.startInstruction)continue;
        const std::size_t begin=function.startInstruction;
        const std::size_t end=begin+function.instructionCount;
        for(std::size_t index=begin;index<end;)
        {
            const auto& first=code[index];
            if(first.opcode!=Opcode::LoadLocal||first.operands.size()!=1||first.operands[0]<0||
               static_cast<std::uint64_t>(first.operands[0])>UINT32_MAX)
            {++index;continue;}
            const auto slot=static_cast<std::uint32_t>(first.operands[0]);

            // Fold local++ when the expression value is discarded.
            if(index+5<end&&code[index+1].opcode==Opcode::Dup&&
               constantInteger(code[index+2])&&*constantInteger(code[index+2])==1&&
               code[index+3].opcode==Opcode::Add&&code[index+4].opcode==Opcode::StoreLocal&&
               code[index+4].operands.size()==1&&code[index+4].operands[0]==slot&&
               code[index+5].opcode==Opcode::Pop&&!hasInteriorBranch(index,6))
            {
                auto& quick=quickInstructions_[index];quick.kind=QuickInstruction::Kind::AddLocalInt64;
                quick.slot=slot;quick.immediate=1;quick.skipCount=5;quick.errorInstruction=index+3;
                index+=6;continue;
            }

            // Fold: local +/- integerConstant, with the assignment result popped.
            if(index+5<end&&code[index+1].opcode==Opcode::PushInt&&
               (code[index+2].opcode==Opcode::Add||code[index+2].opcode==Opcode::Sub)&&
               code[index+3].opcode==Opcode::Dup&&code[index+4].opcode==Opcode::StoreLocal&&
               code[index+4].operands.size()==1&&code[index+4].operands[0]==slot&&
               code[index+5].opcode==Opcode::Pop&&!hasInteriorBranch(index,6))
            {
                const auto* value=constantInteger(code[index+1]);
                if(value)
                {
                    auto& quick=quickInstructions_[index];
                    quick.kind=code[index+2].opcode==Opcode::Add?QuickInstruction::Kind::AddLocalInt64:
                                                                     QuickInstruction::Kind::SubLocalInt64;
                    quick.slot=slot;quick.immediate=*value;quick.skipCount=5;quick.errorInstruction=index+2;
                    index+=6;continue;
                }
            }

            // Fold a local-vs-constant comparison directly into its conditional branch.
            if(index+3<end&&code[index+1].opcode==Opcode::PushInt&&
               (code[index+2].opcode==Opcode::Less||code[index+2].opcode==Opcode::LessEqual||
                code[index+2].opcode==Opcode::Greater||code[index+2].opcode==Opcode::GreaterEqual)&&
               code[index+3].opcode==Opcode::JumpIfFalse&&code[index+3].operands.size()==1&&
               code[index+3].operands[0]>=0&&!hasInteriorBranch(index,4))
            {
                const auto* value=constantInteger(code[index+1]);
                if(value)
                {
                    auto& quick=quickInstructions_[index];quick.kind=QuickInstruction::Kind::CompareLocalInt64Jump;
                    quick.slot=slot;quick.immediate=*value;quick.comparison=code[index+2].opcode;
                    quick.target=static_cast<std::size_t>(code[index+3].operands[0]);quick.skipCount=3;
                    quick.errorInstruction=index+2;index+=4;continue;
                }
            }
            ++index;
        }
    }
}

void VirtualMachine::executeQuickInstruction(const QuickInstruction& instruction,const std::size_t bytecodeIndex)
{
    const SourceLocation& loc=currentInstructionLocation_;
    if(frames_.empty())throw RuntimeError("Quickened instruction has no active frame.",loc);
    auto& frame=frames_.back();
    if(instruction.slot>=frame.locals.size())
    {execute(bytecode_->instructions[bytecodeIndex],loc);return;}
    const auto* local=std::get_if<std::int64_t>(&frame.locals[instruction.slot].storage());
    if(!local){execute(bytecode_->instructions[bytecodeIndex],loc);return;}
    const std::int64_t left=*local;
    if(instruction.kind==QuickInstruction::Kind::CompareLocalInt64Jump)
    {
        bool condition=false;
        switch(instruction.comparison)
        {
        case Opcode::Less:condition=left<instruction.immediate;break;
        case Opcode::LessEqual:condition=left<=instruction.immediate;break;
        case Opcode::Greater:condition=left>instruction.immediate;break;
        case Opcode::GreaterEqual:condition=left>=instruction.immediate;break;
        default:throw RuntimeError("Invalid quickened comparison.",loc);
        }
        if(!condition)
        {
            if(instruction.target<frame.instructionStart||instruction.target>=frame.instructionEnd)
                throw RuntimeError("Invalid jump target.",loc);
            frame.instructionPointer=instruction.target;
        }
        else frame.instructionPointer+=instruction.skipCount;
        return;
    }

    std::int64_t result=left;
    if(instruction.kind==QuickInstruction::Kind::AddLocalInt64)
    {
        const auto right=instruction.immediate;
        if((right>0&&left>INT64_MAX-right)||(right<0&&left<INT64_MIN-right))
            throw RuntimeError("Integer overflow.",location(bytecode_->instructions[instruction.errorInstruction]));
        result=left+right;
    }
    else if(instruction.kind==QuickInstruction::Kind::SubLocalInt64)
    {
        const auto right=instruction.immediate;
        if((right<0&&left>INT64_MAX+right)||(right>0&&left<INT64_MIN+right))
            throw RuntimeError("Integer overflow.",location(bytecode_->instructions[instruction.errorInstruction]));
        result=left-right;
    }
    else throw RuntimeError("Invalid quickened instruction.",loc);

    frame.locals[instruction.slot]=RuntimeValue(result);
    frame.instructionPointer+=instruction.skipCount;
}

void VirtualMachine::attachDebugger(DebuggerController* debugger)
{
    if(hasRun_)throw RuntimeError("A debugger must be attached before VM execution starts.");
    debugger_=debugger;
    if(debugger_)debugger_->setState(DebuggerState::Ready);
}

DebugSnapshot VirtualMachine::debugSnapshot(std::string runtimeError) const
{
    DebugSnapshot snapshot;
    snapshot.executionContextId=options_.executionContextId;
    {std::ostringstream threadId;threadId<<std::this_thread::get_id();snapshot.workerThreadId=threadId.str();}
    snapshot.state=runtimeError.empty()?DebuggerState::Paused:DebuggerState::Exception;
    snapshot.runtimeError=std::move(runtimeError);
    snapshot.memory=memory_.statistics();
    if(!frames_.empty())
    {
        const auto& top=frames_.back();
        if(top.instructionPointer<bytecode_->instructions.size())
        {
            const auto& instruction=bytecode_->instructions[top.instructionPointer];
            snapshot.instructionIndex=top.instructionPointer;snapshot.location=location(instruction);
            snapshot.opcode=instruction.opcode;
            for(const auto operand:instruction.operands)snapshot.operands.push_back(std::to_string(operand));
            for(std::size_t i=0;i<top.instructionPointer;++i)
                snapshot.instructionOffset+=14U+8U*bytecode_->instructions[i].operands.size();
        }
        else snapshot.location=lastLocation_;
        const auto& topFunction=metadata(top.functionId,snapshot.location);
        if(topFunction.qualifiedName<bytecode_->stringTable.size())snapshot.function=bytecode_->stringTable[topFunction.qualifiedName];
    }
    if(!snapshot.runtimeError.empty())snapshot.location=lastLocation_;
    for(const auto& value:stack_.values())
    {
        try{snapshot.operandStack.push_back(stringify(value,snapshot.location));}
        catch(...){snapshot.operandStack.push_back("<unavailable>");}
    }
    std::size_t visibleFrameIndex=0;
    for(std::size_t reverse=frames_.size();reverse>0;--reverse)
    {
        const std::size_t vmIndex=reverse-1;const auto& frame=frames_[vmIndex];
        const auto& fn=metadata(frame.functionId,snapshot.location);
        if(fn.name<bytecode_->stringTable.size()&&bytecode_->stringTable[fn.name]=="__entry")continue;
        DebugFrameSnapshot frameView;frameView.index=visibleFrameIndex++;frameView.functionId=frame.functionId;
        if(fn.qualifiedName<bytecode_->stringTable.size())frameView.function=bytecode_->stringTable[fn.qualifiedName];
        frameView.callSite=frame.callSite;
        const std::size_t activeInstruction=(vmIndex==frames_.size()-1&&frame.instructionPointer<bytecode_->instructions.size())?
            frame.instructionPointer:(frame.instructionPointer==0?0:frame.instructionPointer-1);
        frameView.location=(vmIndex==frames_.size()-1&&!snapshot.runtimeError.empty())?lastLocation_:
            (activeInstruction<bytecode_->instructions.size()?location(bytecode_->instructions[activeInstruction]):frame.callSite);
        if(bytecode_->debugInfoEnabled&&frame.functionId<bytecode_->functionVariables.size())
            for(const auto& variable:bytecode_->functionVariables[frame.functionId])
            {
                if(activeInstruction<variable.scopeStartInstruction||activeInstruction>=variable.scopeEndInstruction||variable.slot>=frame.locals.size())continue;
                DebugValueSnapshot view;
                view.name=variable.name<bytecode_->stringTable.size()?bytecode_->stringTable[variable.name]:"<invalid-name>";
                view.type=variable.type<bytecode_->stringTable.size()?bytecode_->stringTable[variable.type]:"<unknown>";
                view.scope=variable.isParameter?"parameter":variable.isReceiver?"receiver":"local";
                const auto& value=frame.locals[variable.slot];
                try{view.value=stringify(value,frameView.location);}catch(...){view.value="<invalid value>";}
                if(value.isHeapReference())
                {
                    const auto reference=std::get<HeapReference>(value.storage());view.address="handle:"+std::to_string(reference.id);
                    try{view.managed=memory_.get(reference.id).owner==AllocationOwner::Managed;}catch(...){view.address+=" (invalid/freed)";}
                }
                frameView.locals.push_back(std::move(view));
            }
        snapshot.callStack.push_back(std::move(frameView));
    }
    for(std::size_t i=0;i<bytecode_->globals.size()&&i<globals_.size();++i)
    {
        const auto& metadata=bytecode_->globals[i];DebugValueSnapshot view;
        view.name=metadata.qualifiedName<bytecode_->stringTable.size()?bytecode_->stringTable[metadata.qualifiedName]:"<invalid-global>";
        view.type=metadata.type<bytecode_->stringTable.size()?bytecode_->stringTable[metadata.type]:"<unknown>";
        try{view.value=stringify(globals_[i],snapshot.location);}catch(...){view.value="<invalid value>";}
        if(globals_[i].isHeapReference())
        {const auto reference=std::get<HeapReference>(globals_[i].storage());view.address="handle:"+std::to_string(reference.id);try{view.managed=memory_.get(reference.id).owner==AllocationOwner::Managed;}catch(...){view.address+=" (invalid/freed)";}}
        snapshot.globals.push_back(std::move(view));
    }
    for(const auto& allocation:memory_.activeAllocations())
        snapshot.allocations.push_back({allocation.id,allocation.sizeBytes,allocation.type,allocation.elementCount,
            allocation.owner,allocation.location});
    return snapshot;
}

RuntimeValue VirtualMachine::evaluateDebugExpression(const std::string& expression,const std::size_t frameIndex) const
{
    if(!bytecode_->debugInfoEnabled)throw RuntimeError("Variable inspection is unavailable: this bytecode has no debug metadata.",lastLocation_);
    std::size_t selectedVmFrame=SIZE_MAX,visibleFrame=0;
    for(std::size_t reverse=frames_.size();reverse>0;--reverse)
    {
        const auto vmIndex=reverse-1;const auto& fn=metadata(frames_[vmIndex].functionId,lastLocation_);
        if(fn.name<bytecode_->stringTable.size()&&bytecode_->stringTable[fn.name]=="__entry")continue;
        if(visibleFrame++==frameIndex){selectedVmFrame=vmIndex;break;}
    }
    if(selectedVmFrame==SIZE_MAX)throw RuntimeError("Selected debugger frame does not exist.",lastLocation_);
    const auto& frame=frames_[selectedVmFrame];
    const std::size_t instruction=frame.instructionPointer;
    const auto readIdentifier=[&](const std::string_view name)->RuntimeValue
    {
        if(frame.functionId<bytecode_->functionVariables.size())
            for(auto it=bytecode_->functionVariables[frame.functionId].rbegin();it!=bytecode_->functionVariables[frame.functionId].rend();++it)
                if(it->name<bytecode_->stringTable.size()&&bytecode_->stringTable[it->name]==name&&
                   instruction>=it->scopeStartInstruction&&instruction<it->scopeEndInstruction&&it->slot<frame.locals.size())
                    return frame.locals[it->slot];
        for(std::size_t i=0;i<bytecode_->globals.size()&&i<globals_.size();++i)
        {
            const auto& global=bytecode_->globals[i];
            if((global.name<bytecode_->stringTable.size()&&bytecode_->stringTable[global.name]==name)||
               (global.qualifiedName<bytecode_->stringTable.size()&&bytecode_->stringTable[global.qualifiedName]==name))return globals_[i];
        }
        throw RuntimeError("Debugger expression variable '"+std::string(name)+"' was not found in the selected frame.",lastLocation_);
    };
    const auto readMember=[&](const RuntimeValue& target,const std::string_view member)->RuntimeValue
    {
        if(target.isNull())throw RuntimeError("Cannot read a member from null.",lastLocation_);
        if(const auto* ref=std::get_if<HeapReference>(&target.storage()))
        {
            const auto& entry=heapEntry(target,ref->kind,lastLocation_);
            if(ref->kind==HeapKind::Array&&member=="Length")return RuntimeValue(static_cast<std::int64_t>(std::get<std::vector<RuntimeValue>>(entry.contents).size()));
            if(ref->kind==HeapKind::Object)
            {
                const auto& object=std::get<Object>(entry.contents);const auto& cls=bytecode_->classes.at(object.classId);
                for(const auto& field:cls.fields)if(field.name<bytecode_->stringTable.size()&&bytecode_->stringTable[field.name]==member)
                    return object.fields.at(field.index);
            }
            throw RuntimeError("Debugger member '"+std::string(member)+"' is unavailable on this value.",lastLocation_);
        }
        if(const auto* vector=std::get_if<VectorValue>(&target.storage()))
        {
            const std::string name(member);const auto index=name=="X"||name=="R"?0U:name=="Y"||name=="G"?1U:name=="Z"||name=="B"?2U:name=="W"||name=="A"?3U:UINT32_MAX;
            if(index<vector->components.size())return RuntimeValue(vector->components[index]);
        }
        throw RuntimeError("Debugger member '"+std::string(member)+"' is unavailable on this value.",lastLocation_);
    };
    const auto readIndex=[&](const RuntimeValue& target,const RuntimeValue& indexValue)->RuntimeValue
    {
        const auto* ref=std::get_if<HeapReference>(&target.storage());const auto* index=std::get_if<std::int64_t>(&indexValue.storage());
        if(!ref||ref->kind!=HeapKind::Array||!index||*index<0)throw RuntimeError("Debugger indexing requires an array and a non-negative integer.",lastLocation_);
        const auto& entry=heapEntry(target,HeapKind::Array,lastLocation_);const auto& values=std::get<std::vector<RuntimeValue>>(entry.contents);
        if(static_cast<std::uint64_t>(*index)>=values.size())throw RuntimeError("Debugger array index is out of bounds.",lastLocation_);
        return values[static_cast<std::size_t>(*index)];
    };
    try{return ExpressionEvaluator::evaluate(expression,readIdentifier,readMember,readIndex);}
    catch(const RuntimeError&){throw;}
    catch(const std::exception& error){throw RuntimeError(std::string("Debugger expression error: ")+error.what(),lastLocation_);}
}

std::string VirtualMachine::formatDebugValue(const RuntimeValue& value) const
{ return stringify(value,lastLocation_); }
const FunctionMetadata& VirtualMachine::metadata(const std::uint32_t id,const SourceLocation& loc)const
{
    if(id>=bytecode_->functions.size())throw RuntimeError("Invalid function ID.",loc);
    return bytecode_->functions[id];
}
RuntimeValue VirtualMachine::pop(const SourceLocation& loc){return stack_.pop(loc);}
std::uint32_t VirtualMachine::operandIndex(const Instruction& instruction,const std::size_t index,
                                           const SourceLocation& loc)const
{
    if(index>=instruction.operands.size()||instruction.operands[index]<0||
       static_cast<std::uint64_t>(instruction.operands[index])>UINT32_MAX)
        throw RuntimeError("Invalid instruction operand.",loc);
    return static_cast<std::uint32_t>(instruction.operands[index]);
}

VirtualMachine::HeapEntry& VirtualMachine::heapEntry(const RuntimeValue& value,const HeapKind expected,const SourceLocation& loc)
{
    if(value.isNull())throw RuntimeError("Null reference.",loc);
    if(!value.isHeapReference())throw RuntimeError("Expected "+std::string(expected==HeapKind::Array?"array":expected==HeapKind::Object?"object":"pointer")+" handle, received "+value.typeName()+".",loc);
    const auto ref=std::get<HeapReference>(value.storage());
    if(ref.kind!=expected)throw RuntimeError("Invalid "+value.typeName()+" handle for this operation.",loc);
    const auto found=heap_.find(ref.id);
    if(found==heap_.end())throw RuntimeError("Invalid or freed memory handle (use after free).",loc);
    if(found->second.kind!=expected)throw RuntimeError("Heap handle type mismatch.",loc);
    return found->second;
}
const VirtualMachine::HeapEntry& VirtualMachine::heapEntry(const RuntimeValue& value,const HeapKind expected,const SourceLocation& loc)const
{return const_cast<VirtualMachine*>(this)->heapEntry(value,expected,loc);}
RuntimeValue VirtualMachine::allocate(const HeapKind kind,HeapEntry entry,const SourceLocation& loc,
                                      const bool managed,std::string type,const std::size_t elementCount)
{
    if(nextHeapId_==0||nextHeapId_==UINT64_MAX)throw RuntimeError("Heap handle space exhausted.",loc);
    std::size_t bytes=sizeof(HeapEntry);
    if(const auto* values=std::get_if<std::vector<RuntimeValue>>(&entry.contents))bytes+=values->size()*sizeof(RuntimeValue);
    else if(const auto* raw=std::get_if<std::vector<std::uint8_t>>(&entry.contents))bytes+=raw->size();
    else if(const auto* object=std::get_if<Object>(&entry.contents))bytes+=object->fields.size()*sizeof(RuntimeValue);
    const auto id=nextHeapId_++;entry.kind=kind;heap_.emplace(id,std::move(entry));
    try { memory_.track(Allocation{id,bytes,std::move(type),elementCount,managed?AllocationOwner::Managed:AllocationOwner::Manual,false,loc}); }
    catch(const std::exception& e){heap_.erase(id);throw RuntimeError(std::string("Memory tracking failure: ")+e.what(),loc);}
    return RuntimeValue(HeapReference{id,kind});
}

std::vector<RuntimeValue> VirtualMachine::gcRoots() const
{
    std::vector<RuntimeValue> roots=stack_.values();roots.insert(roots.end(),globals_.begin(),globals_.end());
    for(const auto& frame:frames_)roots.insert(roots.end(),frame.locals.begin(),frame.locals.end());
    return roots;
}
std::vector<RuntimeValue> VirtualMachine::heapChildren(const std::uint64_t id) const
{
    const auto found=heap_.find(id);if(found==heap_.end())return {};
    if(const auto* values=std::get_if<std::vector<RuntimeValue>>(&found->second.contents))return *values;
    if(const auto* object=std::get_if<Object>(&found->second.contents))return object->fields;
    return {};
}
void VirtualMachine::collectGarbage(const SourceLocation& loc)
{
    try { for(const auto id:memory_.collect(gcRoots(),[this](const std::uint64_t id){return heapChildren(id);}))heap_.erase(id); }
    catch(const std::exception& e){throw RuntimeError(std::string("Garbage collector failure: ")+e.what(),loc);}
}

RuntimeValue VirtualMachine::readConstant(const std::uint32_t id,const SourceLocation& loc)const
{
    if(id>=bytecode_->constants.size())throw RuntimeError("Invalid constant pool reference.",loc);
    const auto& constant=bytecode_->constants[id];
    switch(constant.kind)
    {
    case ConstantKind::Integer:return RuntimeValue(std::get<std::int64_t>(constant.value));
    case ConstantKind::Float:return RuntimeValue(std::get<float>(constant.value));
    case ConstantKind::Double:return RuntimeValue(std::get<double>(constant.value));
    case ConstantKind::Boolean:return RuntimeValue(std::get<bool>(constant.value));
    case ConstantKind::String:case ConstantKind::Character:
    {
        const auto str=std::get<std::uint32_t>(constant.value);
        if(str>=bytecode_->stringTable.size())throw RuntimeError("Invalid string table reference.",loc);
        return RuntimeValue(bytecode_->stringTable[str]);
    }
    case ConstantKind::Null:return RuntimeValue{};
    }
    throw RuntimeError("Invalid constant kind.",loc);
}

long double VirtualMachine::number(const RuntimeValue& value,const SourceLocation& loc)const
{
    if(const auto* integer=std::get_if<std::int64_t>(&value.storage()))return static_cast<long double>(*integer);
    if(const auto* real=std::get_if<float>(&value.storage()))return static_cast<long double>(*real);
    if(const auto* real=std::get_if<double>(&value.storage()))return static_cast<long double>(*real);
    throw RuntimeError("Expected a numeric value, received "+value.typeName()+".",loc);
}
bool VirtualMachine::equal(const RuntimeValue& left,const RuntimeValue& right,const SourceLocation& loc)const
{
    if(left.isNumber()&&right.isNumber())return number(left,loc)==number(right,loc);
    if(left.storage().index()!=right.storage().index())return false;
    if(left.isNull())return true;
    if(left.isHeapReference())return std::get<HeapReference>(left.storage())==std::get<HeapReference>(right.storage());
    if(left.isBoolean())return std::get<bool>(left.storage())==std::get<bool>(right.storage());
    if(left.isString())return std::get<std::string>(left.storage())==std::get<std::string>(right.storage());
    if(const auto* vector=std::get_if<VectorValue>(&left.storage()))return *vector==std::get<VectorValue>(right.storage());
    if(const auto* binary=std::get_if<BinaryValue>(&left.storage()))return *binary==std::get<BinaryValue>(right.storage());
    return false;
}
bool VirtualMachine::isTruthy(const RuntimeValue& value,const SourceLocation& loc)const
{
    if(!value.isBoolean())throw RuntimeError("Conditional jump requires bool, received "+value.typeName()+".",loc);
    return std::get<bool>(value.storage());
}

RuntimeValue VirtualMachine::numericBinary(const Opcode opcode,const RuntimeValue& left,const RuntimeValue& right,const SourceLocation& loc)const
{
    const auto* leftInteger=std::get_if<std::int64_t>(&left.storage());
    const auto* rightInteger=std::get_if<std::int64_t>(&right.storage());
    if(leftInteger&&rightInteger)
    {
        const auto a=*leftInteger,b=*rightInteger;
        switch(opcode)
        {
        case Opcode::Add:
            if((b>0&&a>INT64_MAX-b)||(b<0&&a<INT64_MIN-b))throw RuntimeError("Integer overflow.",loc);
            return RuntimeValue(a+b);
        case Opcode::Sub:
            if((b<0&&a>INT64_MAX+b)||(b>0&&a<INT64_MIN+b))throw RuntimeError("Integer overflow.",loc);
            return RuntimeValue(a-b);
        case Opcode::Mul:
            if(a!=0&&b!=0&&((a==-1&&b==INT64_MIN)||(b==-1&&a==INT64_MIN)||
               (a>0?(b>0?a>INT64_MAX/b:b<INT64_MIN/a):(b>0?a<INT64_MIN/b:b<INT64_MAX/a))))
                throw RuntimeError("Integer overflow.",loc);
            return RuntimeValue(a*b);
        case Opcode::Div:
            if(b==0)throw RuntimeError("Division by zero.",loc);
            if(a==INT64_MIN&&b==-1)throw RuntimeError("Integer overflow.",loc);
            return RuntimeValue(a/b);
        case Opcode::Mod:
            if(b==0)throw RuntimeError("Division by zero in modulo operation.",loc);
            return RuntimeValue(a==INT64_MIN&&b==-1?std::int64_t{0}:a%b);
        default:throw RuntimeError("Invalid numeric operator.",loc);
        }
    }
    if((opcode==Opcode::Add||opcode==Opcode::Sub)&&std::holds_alternative<VectorValue>(left.storage())&&std::holds_alternative<VectorValue>(right.storage()))
    {
        auto a=std::get<VectorValue>(left.storage());const auto& b=std::get<VectorValue>(right.storage());
        if(a.kind!=b.kind||a.components.size()!=b.components.size())throw RuntimeError("Vector operands must have the same type.",loc);
        for(std::size_t i=0;i<a.components.size();++i)a.components[i]=opcode==Opcode::Add?a.components[i]+b.components[i]:a.components[i]-b.components[i];
        return RuntimeValue(std::move(a));
    }
    if(opcode==Opcode::Add&&left.isString()&&right.isString())
        return RuntimeValue(std::get<std::string>(left.storage())+std::get<std::string>(right.storage()));
    if(!left.isNumber()||!right.isNumber())throw RuntimeError(std::string(opcodeName(opcode))+" requires numeric operands.",loc);
    const bool asDouble=std::holds_alternative<double>(left.storage())||std::holds_alternative<double>(right.storage());
    const bool asFloat=!asDouble&&(std::holds_alternative<float>(left.storage())||std::holds_alternative<float>(right.storage()));
    if(asDouble)
    {
        const double a=static_cast<double>(number(left,loc)),b=static_cast<double>(number(right,loc));
        if(opcode==Opcode::Div&&b==0.0)throw RuntimeError("Division by zero.",loc);
        switch(opcode){case Opcode::Add:return a+b;case Opcode::Sub:return a-b;case Opcode::Mul:return a*b;case Opcode::Div:return a/b;default:throw RuntimeError("Operator is not supported for double values.",loc);}
    }
    if(asFloat)
    {
        const float a=static_cast<float>(number(left,loc)),b=static_cast<float>(number(right,loc));
        if(opcode==Opcode::Div&&b==0.0F)throw RuntimeError("Division by zero.",loc);
        switch(opcode){case Opcode::Add:return a+b;case Opcode::Sub:return a-b;case Opcode::Mul:return a*b;case Opcode::Div:return a/b;default:throw RuntimeError("Operator is not supported for float values.",loc);}
    }
    throw RuntimeError("Invalid numeric operator.",loc);
}

std::string VirtualMachine::stringify(const RuntimeValue& value,const SourceLocation& loc)const
{
    std::unordered_set<std::uint64_t> activeArrays;
    std::function<std::string(const RuntimeValue&)> render=[&](const RuntimeValue& item)->std::string
    {
        if(item.isNull())return "null";
        if(item.isString())return std::get<std::string>(item.storage());
        if(item.isBoolean())return std::get<bool>(item.storage())?"true":"false";
        if(const auto* vector=std::get_if<VectorValue>(&item.storage())){std::string result=vector->kind+"(";for(std::size_t i=0;i<vector->components.size();++i){if(i)result+=", ";result+=std::to_string(vector->components[i]);}return result+")";}
        if(const auto* binary=std::get_if<BinaryValue>(&item.storage()))return "0b"+binary->bits;
        if(const auto* integer=std::get_if<std::int64_t>(&item.storage()))return std::to_string(*integer);
        if(const auto* real=std::get_if<float>(&item.storage())){std::ostringstream out;out<<std::setprecision(std::numeric_limits<float>::max_digits10)<<*real;return out.str();}
        if(const auto* real=std::get_if<double>(&item.storage())){std::ostringstream out;out<<std::setprecision(std::numeric_limits<double>::max_digits10)<<*real;return out.str();}
        const auto ref=std::get<HeapReference>(item.storage());const auto& entry=heapEntry(item,ref.kind,loc);
        if(ref.kind==HeapKind::Pointer)return "<pointer:"+std::to_string(ref.id)+">";
        if(ref.kind==HeapKind::Array)
        {
            if(!activeArrays.insert(ref.id).second)return "[...]";
            const auto& array=std::get<std::vector<RuntimeValue>>(entry.contents);std::string result="[";
            for(std::size_t i=0;i<array.size();++i){if(i)result+=", ";result+=render(array[i]);}
            activeArrays.erase(ref.id);return result+"]";
        }
        const auto& object=std::get<Object>(entry.contents);const auto& cls=bytecode_->classes.at(object.classId);
        return "<"+bytecode_->stringTable.at(cls.name)+"#"+std::to_string(ref.id)+">";
    };
    return render(value);
}

void VirtualMachine::pushFrame(const std::uint32_t functionId,std::vector<RuntimeValue> arguments,
                               const std::size_t operandBase,const SourceLocation& loc)
{
    const auto& function=metadata(functionId,loc);
    if(function.isNative)throw RuntimeError("Native function cannot create a bytecode frame.",loc);
    if(frames_.size()>=options_.maximumCallDepth)throw RuntimeError("Maximum call depth exceeded.",loc);
    const std::size_t expected=function.parameterCount+(function.hasReceiver?1U:0U);
    if(arguments.size()!=expected)throw RuntimeError("Function argument count does not match metadata.",loc);
    if(function.startInstruction>bytecode_->instructions.size()||function.instructionCount>bytecode_->instructions.size()-function.startInstruction)
        throw RuntimeError("Function instruction range is invalid.",loc);
    CallFrame frame;frame.functionId=functionId;frame.instructionPointer=function.startInstruction;
    frame.instructionStart=function.startInstruction;
    frame.instructionEnd=static_cast<std::size_t>(function.startInstruction)+function.instructionCount;
    if(profiler_)frame.profileStartedAt=profiler_->beginFunction(functionId);
    frame.returnInstructionPointer=frames_.empty()?0:frames_.back().instructionPointer;
    frame.operandStackBase=operandBase;frame.locals.resize(function.localCount);frame.callSite=loc;
    if(arguments.size()>frame.locals.size())throw RuntimeError("Function parameters exceed local slot metadata.",loc);
    for(std::size_t i=0;i<arguments.size();++i)frame.locals[i]=std::move(arguments[i]);
    frames_.push_back(std::move(frame));
}

void VirtualMachine::pollInputEvents(const SourceLocation& loc)
{
    static_cast<void>(loc);
    inputManager_.update();
    dispatchInputEvents(loc);
}

void VirtualMachine::pumpInputEvents(const SourceLocation& loc)
{
    inputManager_.pump();
    dispatchInputEvents(loc);
}

void VirtualMachine::dispatchInputEvents(const SourceLocation& loc)
{
    static_cast<void>(loc);
    if(scrollCallbackId_!=NoFunction)
        for(const auto& event:inputManager_.takeScrollEvents())
            pendingCallbacks_.push_back({scrollCallbackId_,{
                RuntimeValue(static_cast<std::int64_t>(event.mouseX)),
                RuntimeValue(static_cast<std::int64_t>(event.mouseY)),
                RuntimeValue(event.scrollSpeed)}});
    else static_cast<void>(inputManager_.takeScrollEvents());
    if(inputManager_.takeQuitEvent())
        for(const auto callbackId:quitCallbackIds_)pendingCallbacks_.push_back({callbackId,{}});
}

void VirtualMachine::finishActiveProfileFrames() noexcept
{
    if(!profiler_)return;
    while(!frames_.empty())
    {
        const auto& active=frames_.back();
        const auto elapsed=profiler_->finishFunction(active.functionId,active.profileStartedAt,
                                                      active.profileChildNanoseconds);
        frames_.pop_back();
        if(!frames_.empty())frames_.back().profileChildNanoseconds+=elapsed;
    }
}

void VirtualMachine::invokeNative(const FunctionMetadata& function,std::vector<RuntimeValue> arguments,const SourceLocation& loc)
{
    const std::string name=bytecode_->stringTable.at(function.name);
    const std::string nameSpace=bytecode_->stringTable.at(function.nameSpace);
    if(nameSpace=="Wm")
    {
        if(name=="isAvailable")
        {
            if(!arguments.empty())throw RuntimeError("Wm.isAvailable expects no arguments.",loc);
            stack_.push(RuntimeValue(inputManager_.available()),loc);return;
        }
        if(name=="Open")
        {
            if(arguments.size()!=2||!arguments[0].isNumber()||!arguments[1].isNumber())throw RuntimeError("Wm.Open expects width and height integers.",loc);
            const auto width=number(arguments[0],loc),height=number(arguments[1],loc);
            if(std::trunc(width)!=width||std::trunc(height)!=height||width>INT32_MAX||height>INT32_MAX||width<=0||height<=0)throw RuntimeError("Wm.Open dimensions must be positive integers.",loc);
            if(!inputManager_.openWindow(static_cast<std::int32_t>(width),static_cast<std::int32_t>(height)))throw RuntimeError("Wm.Open could not create a window through the platform HDI.",loc);
            stack_.push(RuntimeValue(std::int64_t{1}),loc);return;
        }
        if(name=="isOpen")
        {
            if(!arguments.empty())throw RuntimeError("Wm.isOpen expects no arguments.",loc);
            pumpInputEvents(loc);
            stack_.push(RuntimeValue(inputManager_.isWindowOpen()),loc);return;
        }
        if(name=="Clear")
        {
            if(arguments.size()!=3)throw RuntimeError("Wm.Clear expects red, green, and blue values.",loc);
            const auto color=[&](const RuntimeValue& value){const auto n=number(value,loc);if(std::trunc(n)!=n||n<0||n>255)throw RuntimeError("Wm drawing color components must be integers from 0 to 255.",loc);return static_cast<std::int32_t>(n);};
            if(!inputManager_.clearWindow(color(arguments[0]),color(arguments[1]),color(arguments[2])))throw RuntimeError("Wm.Clear could not draw through the platform HDI.",loc);
            return;
        }
        if(name=="FillRect")
        {
            if(arguments.size()!=7)throw RuntimeError("Wm.FillRect expects x, y, width, height, red, green, and blue.",loc);
            const auto integer=[&](const RuntimeValue& value){const auto n=number(value,loc);if(std::trunc(n)!=n||n<INT32_MIN||n>INT32_MAX)throw RuntimeError("Wm.FillRect values must be integers.",loc);return static_cast<std::int32_t>(n);};
            const auto x=integer(arguments[0]),y=integer(arguments[1]),width=integer(arguments[2]),height=integer(arguments[3]);
            const auto red=integer(arguments[4]),green=integer(arguments[5]),blue=integer(arguments[6]);
            if(!inputManager_.fillRect(x,y,width,height,red,green,blue))throw RuntimeError("Wm.FillRect could not draw; dimensions must be positive and colors must be from 0 to 255.",loc);
            return;
        }
        if(name=="Present")
        {if(!arguments.empty())throw RuntimeError("Wm.Present expects no arguments.",loc);inputManager_.presentWindow();return;}
        if(name=="Delay")
        {if(arguments.size()!=1||!arguments[0].isNumber())throw RuntimeError("Wm.Delay expects one integer in milliseconds.",loc);const auto n=number(arguments[0],loc);if(std::trunc(n)!=n||n<0||n>INT32_MAX)throw RuntimeError("Wm.Delay expects a non-negative integer in milliseconds.",loc);inputManager_.delay(static_cast<std::int32_t>(n));return;}
        if(name=="OnQuit")
        {
            if(arguments.size()!=1||!arguments[0].isNumber())throw RuntimeError("Wm.OnQuit expects an event handler reference.",loc);
            const auto raw=number(arguments[0],loc);
            if(std::trunc(raw)!=raw||raw<0||raw>=bytecode_->functions.size())throw RuntimeError("Invalid Wm.OnQuit callback reference.",loc);
            const auto callbackId=static_cast<std::uint32_t>(raw);const auto& callback=metadata(callbackId,loc);
            if(callback.isNative||callback.returnType>=bytecode_->stringTable.size()||bytecode_->stringTable[callback.returnType]!="void"||callback.parameterCount!=0||callback.hasReceiver)
                throw RuntimeError("Invalid Wm.OnQuit callback signature; expected a void handler with no parameters.",loc);
            if(std::find(quitCallbackIds_.begin(),quitCallbackIds_.end(),callbackId)==quitCallbackIds_.end())quitCallbackIds_.push_back(callbackId);
            return;
        }
        if(name=="SetMode")
        {
            if(arguments.size()!=2||!arguments[1].isNumber())throw RuntimeError("Invalid Wm.Mode call.",loc);
            const auto mode=number(arguments[1],loc);if(std::trunc(mode)!=mode||mode<0||mode>2||!inputManager_.setWindowMode(static_cast<std::int32_t>(mode)))throw RuntimeError("Could not apply the requested Wm window mode.",loc);
            stack_.push(std::move(arguments[0]),loc);return;
        }
    }
    if(nameSpace=="UI"&&name=="OnScroll")
    {
        if(arguments.size()!=1||!arguments[0].isNumber())throw RuntimeError("UI.OnScroll expects a function reference.",loc);
        const auto id=number(arguments[0],loc);if(std::trunc(id)!=id||id<0||id>=bytecode_->functions.size())throw RuntimeError("Invalid UI.OnScroll callback reference.",loc);
        const auto& callback=metadata(static_cast<std::uint32_t>(id),loc);if(callback.isNative||callback.returnType>=bytecode_->stringTable.size()||bytecode_->stringTable[callback.returnType]!="void"||callback.parameterCount!=3)throw RuntimeError("Invalid UI.OnScroll callback signature.",loc);
        scrollCallbackId_=static_cast<std::uint32_t>(id);return;
    }
    if(nameSpace=="Mm")
    {
        if(!bytecode_->mmEnabled)throw RuntimeError("Mm API is unavailable because using Mm; is missing.",loc);
        if(!arguments.empty())throw RuntimeError("Mm API functions take no arguments.",loc);
        if(name=="collect"){collectGarbage(loc);return;}
        const auto& stats=memory_.statistics();
        if(name=="getAllocatedBytes")stack_.push(RuntimeValue(static_cast<std::int64_t>(stats.managedAllocatedBytes)),loc);
        else if(name=="getObjectCount")stack_.push(RuntimeValue(static_cast<std::int64_t>(stats.managedObjectCount)),loc);
        else if(name=="getCollectionCount")stack_.push(RuntimeValue(static_cast<std::int64_t>(stats.collectionCount)),loc);
        else throw RuntimeError("Unknown Mm API function '"+name+"'.",loc);
        return;
    }
    if(nameSpace=="Math")
    {
        const auto unary=[&](const auto& operation)
        {if(arguments.size()!=1)throw RuntimeError("Math."+name+" expects one number.",loc);stack_.push(RuntimeValue(static_cast<double>(operation(number(arguments[0],loc)))),loc);};
        const auto binary=[&](const auto& operation)
        {if(arguments.size()!=2)throw RuntimeError("Math."+name+" expects two numbers.",loc);stack_.push(RuntimeValue(static_cast<double>(operation(number(arguments[0],loc),number(arguments[1],loc)))),loc);};
        if(name=="Sin")unary([](const long double x){return std::sin(x);});
        else if(name=="Cos")unary([](const long double x){return std::cos(x);});
        else if(name=="Tan")unary([](const long double x){return std::tan(x);});
        else if(name=="Sqrt"||name=="sqrt")unary([&](const long double x){if(x<0)throw RuntimeError("Math.Sqrt requires a non-negative number.",loc);return std::sqrt(x);});
        else if(name=="Abs")unary([](const long double x){return std::fabs(x);});
        else if(name=="Floor")unary([](const long double x){return std::floor(x);});
        else if(name=="Ceil")unary([](const long double x){return std::ceil(x);});
        else if(name=="Round")unary([](const long double x){return std::round(x);});
        else if(name=="Log")unary([&](const long double x){if(x<=0)throw RuntimeError("Math.Log requires a positive number.",loc);return std::log(x);});
        else if(name=="Exp")unary([](const long double x){return std::exp(x);});
        else if(name=="Pow")binary([](const long double a,const long double b){return std::pow(a,b);});
        else if(name=="Min")binary([](const long double a,const long double b){return std::min(a,b);});
        else if(name=="Max")binary([](const long double a,const long double b){return std::max(a,b);});
        else if(name=="Random")
        {if(!arguments.empty())throw RuntimeError("Math.Random expects no arguments.",loc);stack_.push(RuntimeValue(std::generate_canonical<double,53>(randomEngine_)),loc);}
        else if(name=="RandomRange")
        {
            if(arguments.size()!=2)throw RuntimeError("Math.RandomRange expects a minimum and maximum.",loc);
            const auto minimum=number(arguments[0],loc),maximum=number(arguments[1],loc);
            if(!std::isfinite(minimum)||!std::isfinite(maximum)||minimum>maximum)throw RuntimeError("Math.RandomRange requires finite bounds with minimum <= maximum.",loc);
            if(minimum==maximum)stack_.push(RuntimeValue(static_cast<double>(minimum)),loc);
            else {std::uniform_real_distribution<double> distribution(static_cast<double>(minimum),static_cast<double>(maximum));stack_.push(RuntimeValue(distribution(randomEngine_)),loc);}
        }
        else throw RuntimeError("Unknown Math function '"+name+"'.",loc);
        return;
    }
    if(nameSpace=="InputManager"||nameSpace=="Input")
    {
        const auto integerArgument=[&](const std::size_t index)
        {
            if(index>=arguments.size()||!std::holds_alternative<std::int64_t>(arguments[index].storage()))
                throw RuntimeError("Input API expects integer arguments.",loc);
            return std::get<std::int64_t>(arguments[index].storage());
        };
        if(name=="Update")
        {if(!arguments.empty())throw RuntimeError("InputManager.Update expects no arguments.",loc);pollInputEvents(loc);return;}
        if(name=="WaitForInput")
        {
            if(!arguments.empty())throw RuntimeError("WaitForInput expects no arguments.",loc);
            try{stack_.push(RuntimeValue(static_cast<std::int64_t>(inputManager_.waitForInput())),loc);}
            catch(const std::exception& e){throw RuntimeError(e.what(),loc);}return;
        }
        if(name=="key"||name=="Stick")
        {if(arguments.size()!=1)throw RuntimeError(name+" expects one integer argument.",loc);stack_.push(RuntimeValue(integerArgument(0)),loc);return;}
        if(name=="isPressed"||name=="wasPressedThisFrame"||name=="isReleased")
        {
            if(arguments.size()!=1)throw RuntimeError("InputManager key state query expects one key code.",loc);
            const auto code=integerArgument(0);if(code<INT32_MIN||code>INT32_MAX)throw RuntimeError("Key code is outside the supported range.",loc);
            const bool pressed=name=="isPressed"?inputManager_.isPressed(static_cast<std::int32_t>(code)):
                name=="wasPressedThisFrame"?inputManager_.wasPressedThisFrame(static_cast<std::int32_t>(code)):
                inputManager_.isReleased(static_cast<std::int32_t>(code));stack_.push(RuntimeValue(pressed),loc);return;
        }
        if(name=="ReadX"||name=="ReadY")
        {
            if(arguments.size()!=1)throw RuntimeError("Input stick read expects one stick ID.",loc);
            const auto id=integerArgument(0);if(id<INT32_MIN||id>INT32_MAX)throw RuntimeError("Stick ID is outside the supported range.",loc);
            const float value=name=="ReadX"?inputManager_.stickX(static_cast<std::int32_t>(id)):
                inputManager_.stickY(static_cast<std::int32_t>(id));stack_.push(RuntimeValue(value),loc);return;
        }
        throw RuntimeError("Unknown input function '"+nameSpace+"."+name+"'.",loc);
    }
    if(nameSpace.empty()&&(name=="int8"||name=="int16"||name=="int32"||name=="int64"))
    {
        if(arguments.size()!=1)throw RuntimeError(name+" expects one value.",loc);
        const int width=name=="int8"?8:name=="int16"?16:name=="int32"?32:64;
        long double parsed=0;
        if(const auto* binary=std::get_if<BinaryValue>(&arguments[0].storage()))
        {
            if(binary->bits.empty()||binary->bits.size()>64)throw RuntimeError("Binary value is empty or too large to convert.",loc);
            std::uint64_t value=0;for(const char bit:binary->bits){if(bit!='0'&&bit!='1')throw RuntimeError("Binary values may contain only 0 and 1.",loc);if(value>(UINT64_MAX-static_cast<unsigned>(bit-'0'))/2)throw RuntimeError("Binary integer conversion overflow.",loc);value=value*2+static_cast<unsigned>(bit-'0');}parsed=value;
        }
        else if(const auto* text=std::get_if<std::string>(&arguments[0].storage()))
        {
            std::string bits=*text;if(bits.starts_with("0b"))bits.erase(0,2);
            if(bits.empty()||bits.size()>64)throw RuntimeError("Binary value is empty or too large to convert.",loc);
            std::uint64_t value=0;for(const char bit:bits){if(bit!='0'&&bit!='1')throw RuntimeError("Binary values may contain only 0 and 1.",loc);if(value>(UINT64_MAX-static_cast<unsigned>(bit-'0'))/2)throw RuntimeError("Binary integer conversion overflow.",loc);value=value*2+static_cast<unsigned>(bit-'0');}parsed=value;
        }
        else parsed=number(arguments[0],loc);
        const long double minimum=-std::ldexp(1.0L,width-1),maximum=std::ldexp(1.0L,width-1)-1;
        if(!std::isfinite(parsed)||std::trunc(parsed)!=parsed||parsed<minimum||parsed>maximum)throw RuntimeError(name+" conversion is outside its signed range.",loc);
        stack_.push(RuntimeValue(static_cast<std::int64_t>(parsed)),loc);return;
    }
    if(nameSpace.empty()&&name=="bin")
    {
        if(arguments.size()!=1)throw RuntimeError("bin expects one value.",loc);
        std::string bits;
        if(const auto* text=std::get_if<std::string>(&arguments[0].storage()))
        {bits=*text;if(bits.starts_with("0b"))bits.erase(0,2);if(bits.empty())throw RuntimeError("Binary value cannot be empty.",loc);for(const char bit:bits)if(bit!='0'&&bit!='1')throw RuntimeError("bin(string) accepts only 0 and 1.",loc);}
        else
        {const auto value=number(arguments[0],loc);if(value<0||std::trunc(value)!=value||value>static_cast<long double>(UINT64_MAX))throw RuntimeError("bin(number) requires an unsigned integer.",loc);auto n=static_cast<std::uint64_t>(value);if(n==0)bits="0";while(n){bits.insert(bits.begin(),static_cast<char>('0'+(n&1U)));n>>=1U;}}
        stack_.push(RuntimeValue(BinaryValue{std::move(bits)}),loc);return;
    }
    if(nameSpace.empty()&&(name=="Vector2"||name=="Vector3"||name=="Vector4"||name=="Color"))
    {
        const std::size_t dimensions=name=="Vector2"?2U:name=="Vector3"?3U:4U;
        if(arguments.size()!=dimensions)throw RuntimeError(name+" received an incorrect component count.",loc);
        VectorValue value;value.kind=name;for(const auto& component:arguments)value.components.push_back(static_cast<double>(number(component,loc)));
        stack_.push(RuntimeValue(std::move(value)),loc);return;
    }
    if(name=="print")
    {
        for(std::size_t i=0;i<arguments.size();++i){if(i)*output_<<' ';*output_<<stringify(arguments[i],loc);}
        *output_<<'\n';if(!*output_)throw RuntimeError("Failed to write print output.",loc);return;
    }
    if(name=="warn"||name=="err")
    {
        *output_<<(name=="warn"?"\033[33m":"\033[31m");
        for(std::size_t i=0;i<arguments.size();++i){if(i)*output_<<' ';*output_<<stringify(arguments[i],loc);}
        *output_<<"\033[0m\n";if(!*output_)throw RuntimeError("Failed to write diagnostic output.",loc);return;
    }
    if(name=="input")
    {
        if(arguments.size()!=1||!arguments[0].isString())throw RuntimeError("input expects one string prompt.",loc);
        *output_<<std::get<std::string>(arguments[0].storage());output_->flush();
        std::string line;if(!std::getline(*input_,line))line.clear();stack_.push(RuntimeValue(std::move(line)),loc);return;
    }
    if(name=="toString")
    {
        if(arguments.size()!=1)throw RuntimeError("toString expects one argument.",loc);
        stack_.push(RuntimeValue(stringify(arguments[0],loc)),loc);return;
    }
    if(name=="toInt")
    {
        if(arguments.size()!=1||!arguments[0].isString())throw RuntimeError("toInt expects one string.",loc);
        const auto& text=std::get<std::string>(arguments[0].storage());std::int64_t value=0;
        const auto [end,error]=std::from_chars(text.data(),text.data()+text.size(),value);
        if(error!=std::errc{}||end!=text.data()+text.size())throw RuntimeError("Cannot convert '"+text+"' to int.",loc);
        stack_.push(RuntimeValue(value),loc);return;
    }
    if(name=="toFloat")
    {
        if(arguments.size()!=1||!arguments[0].isString())throw RuntimeError("toFloat expects one string.",loc);
        const auto& text=std::get<std::string>(arguments[0].storage());char* end=nullptr;const float value=std::strtof(text.c_str(),&end);
        if(end!=text.c_str()+text.size()||end==text.c_str()||!std::isfinite(value))throw RuntimeError("Cannot convert '"+text+"' to float.",loc);
        stack_.push(RuntimeValue(value),loc);return;
    }
    throw RuntimeError("Unknown native function '"+name+"'.",loc);
}

void VirtualMachine::call(const Instruction& instruction,const SourceLocation& loc)
{
    const auto functionId=operandIndex(instruction,0,loc);
    if(instruction.operands.size()<2||instruction.operands[1]<0||
       static_cast<std::uint64_t>(instruction.operands[1])>stack_.size())
        throw RuntimeError("Invalid CALL argument count.",loc);
    const auto argumentCount=static_cast<std::size_t>(instruction.operands[1]);
    const auto& target=metadata(functionId,loc);
    const std::size_t expected=target.parameterCount+(target.hasReceiver?1U:0U);
    if((!target.variadic&&argumentCount!=expected)||(target.variadic&&argumentCount<target.parameterCount))
        throw RuntimeError("CALL argument count does not match function metadata.",loc);
    std::vector<RuntimeValue> args(argumentCount);
    for(std::size_t i=argumentCount;i>0;--i)args[i-1]=pop(loc);
    const std::size_t base=stack_.size();
    if(target.isNative)
    {
        if(!profiler_){invokeNative(target,std::move(args),loc);return;}
        const auto started=profiler_->beginFunction(functionId);
        try{invokeNative(target,std::move(args),loc);}
        catch(...){static_cast<void>(profiler_->finishFunction(functionId,started,0));throw;}
        static_cast<void>(profiler_->finishFunction(functionId,started,0));
    }
    else pushFrame(functionId,std::move(args),base,loc);
}

void VirtualMachine::returnFrom(const Instruction& instruction,const SourceLocation& loc)
{
    if(frames_.empty())throw RuntimeError("RETURN without an active frame.",loc);
    if(instruction.operands.size()!=1||(instruction.operands[0]!=0&&instruction.operands[0]!=1))
        throw RuntimeError("RETURN expects a 0 or 1 operand.",loc);
    const bool hasValue=instruction.operands[0]==1;
    const auto& function=metadata(frames_.back().functionId,loc);
    const std::string returnType=bytecode_->stringTable.at(function.returnType);
    if(hasValue&&returnType=="void")throw RuntimeError("Void function returned a value.",loc);
    if(!hasValue&&returnType!="void")throw RuntimeError("Non-void function returned without a value.",loc);
    RuntimeValue returned;if(hasValue)returned=pop(loc);
    if(frames_.back().functionId==activeEventCallbackId_)activeEventCallbackId_=NoFunction;
    if(profiler_)
    {
        auto& active=frames_.back();
        const auto elapsed=profiler_->finishFunction(active.functionId,active.profileStartedAt,active.profileChildNanoseconds);
        if(frames_.size()>1)frames_[frames_.size()-2].profileChildNanoseconds+=elapsed;
    }
    const std::size_t base=frames_.back().operandStackBase;
    stack_.discardTo(base,loc);frames_.pop_back();
    if(frames_.empty()){result_=std::move(returned);halted_=true;return;}
    if(hasValue)stack_.push(std::move(returned),loc);
}

void VirtualMachine::execute(const Instruction& instruction,const SourceLocation& loc)
{
    const auto arg=[&](std::size_t i){return operandIndex(instruction,i,loc);};
    switch(instruction.opcode)
    {
    case Opcode::PushInt:case Opcode::PushFloat:case Opcode::PushDouble:case Opcode::PushBool:
    case Opcode::PushString:case Opcode::PushNull:case Opcode::PushChar:
        stack_.push(readConstant(arg(0),loc),loc);return;
    case Opcode::Pop:static_cast<void>(pop(loc));return;
    case Opcode::Dup:{RuntimeValue value=stack_.peek(loc);stack_.push(std::move(value),loc);return;}
    case Opcode::LoadLocal:
    {
        const auto index=arg(0);auto& frame=frames_.back();if(index>=frame.locals.size())throw RuntimeError("Invalid local slot.",loc);
        stack_.push(frame.locals[index],loc);return;
    }
    case Opcode::StoreLocal:
    {
        const auto index=arg(0);auto& frame=frames_.back();if(index>=frame.locals.size())throw RuntimeError("Invalid local slot.",loc);
        frame.locals[index]=pop(loc);return;
    }
    case Opcode::LoadGlobal:{const auto index=arg(0);if(index>=globals_.size())throw RuntimeError("Invalid global slot.",loc);stack_.push(globals_[index],loc);return;}
    case Opcode::StoreGlobal:{const auto index=arg(0);if(index>=globals_.size())throw RuntimeError("Invalid global slot.",loc);globals_[index]=pop(loc);return;}
    case Opcode::Add:case Opcode::Sub:case Opcode::Mul:case Opcode::Div:case Opcode::Mod:
    {auto right=pop(loc),left=pop(loc);stack_.push(numericBinary(instruction.opcode,left,right,loc),loc);return;}
    case Opcode::Negate:
    {
        auto value=pop(loc);if(const auto* integer=std::get_if<std::int64_t>(&value.storage())){if(*integer==INT64_MIN)throw RuntimeError("Integer overflow in unary negation.",loc);stack_.push(RuntimeValue(-*integer),loc);return;}
        if(const auto* real=std::get_if<float>(&value.storage())){stack_.push(RuntimeValue(-*real),loc);return;}
        if(const auto* real=std::get_if<double>(&value.storage())){stack_.push(RuntimeValue(-*real),loc);return;}
        throw RuntimeError("NEGATE requires a numeric operand.",loc);
    }
    case Opcode::Equal:case Opcode::NotEqual:
    {
        auto right=pop(loc),left=pop(loc);const bool result=equal(left,right,loc);
        stack_.push(RuntimeValue(instruction.opcode==Opcode::Equal?result:!result),loc);return;
    }
    case Opcode::Less:case Opcode::LessEqual:case Opcode::Greater:case Opcode::GreaterEqual:
    {
        auto right=pop(loc),left=pop(loc);bool result=false;
        if(const auto* a=std::get_if<std::int64_t>(&left.storage());a&&std::holds_alternative<std::int64_t>(right.storage()))
        {const auto b=std::get<std::int64_t>(right.storage());switch(instruction.opcode){case Opcode::Less:result=*a<b;break;case Opcode::LessEqual:result=*a<=b;break;case Opcode::Greater:result=*a>b;break;case Opcode::GreaterEqual:result=*a>=b;break;default:break;}}
        else if(left.isNumber()&&right.isNumber()){const auto a=number(left,loc),b=number(right,loc);switch(instruction.opcode){case Opcode::Less:result=a<b;break;case Opcode::LessEqual:result=a<=b;break;case Opcode::Greater:result=a>b;break;case Opcode::GreaterEqual:result=a>=b;break;default:break;}}
        else if(isOrderedString(left)&&isOrderedString(right)){const auto& a=std::get<std::string>(left.storage());const auto& b=std::get<std::string>(right.storage());switch(instruction.opcode){case Opcode::Less:result=a<b;break;case Opcode::LessEqual:result=a<=b;break;case Opcode::Greater:result=a>b;break;case Opcode::GreaterEqual:result=a>=b;break;default:break;}}
        else throw RuntimeError("Ordered comparison requires two numbers or two strings.",loc);
        stack_.push(RuntimeValue(result),loc);return;
    }
    case Opcode::And:case Opcode::Or:
    {
        auto right=pop(loc),left=pop(loc);if(!left.isBoolean()||!right.isBoolean())throw RuntimeError("Logical operators require bool operands.",loc);
        const bool a=std::get<bool>(left.storage()),b=std::get<bool>(right.storage());stack_.push(RuntimeValue(instruction.opcode==Opcode::And?(a&&b):(a||b)),loc);return;
    }
    case Opcode::Not:{auto value=pop(loc);if(!value.isBoolean())throw RuntimeError("NOT requires a bool operand.",loc);stack_.push(RuntimeValue(!std::get<bool>(value.storage())),loc);return;}
    case Opcode::Jump:case Opcode::JumpIfFalse:case Opcode::JumpIfTrue:
    {
        const auto target=arg(0);const auto& frame=frames_.back();
        if(target<frame.instructionStart||target>=frame.instructionEnd)throw RuntimeError("Invalid jump target.",loc);
        bool take=true;if(instruction.opcode!=Opcode::Jump){const bool condition=isTruthy(pop(loc),loc);take=instruction.opcode==Opcode::JumpIfTrue?condition:!condition;}
        if(take)
        {
            if(profiler_&&target<=frame.instructionPointer-1)profiler_->recordLoopBackEdge(frame.functionId);
            frames_.back().instructionPointer=target;
        }
        return;
    }
    case Opcode::Call:call(instruction,loc);return;
    case Opcode::Return:returnFrom(instruction,loc);return;
    case Opcode::Halt:halted_=true;finishActiveProfileFrames();frames_.clear();return;
    case Opcode::NewObject:
    {
        const auto classId=arg(0);if(classId>=bytecode_->classes.size())throw RuntimeError("Invalid class ID.",loc);
        const auto& cls=bytecode_->classes[classId];Object object;object.classId=classId;object.fields.reserve(cls.fields.size());
        for(const auto& field:cls.fields){if(field.type>=bytecode_->stringTable.size())throw RuntimeError("Invalid field type metadata.",loc);object.fields.push_back(defaultField(bytecode_->stringTable[field.type]));}
        const bool managed=bytecode_->mmEnabled&&instruction.operands.size()>1&&instruction.operands[1]==1;
        stack_.push(allocate(HeapKind::Object,HeapEntry{HeapKind::Object,std::move(object)},loc,managed,
            bytecode_->stringTable.at(cls.name),cls.fields.size()),loc);
        if(memory_.shouldCollect())collectGarbage(loc);return;
    }
    case Opcode::GetField:
    {
        if(instruction.operands.size()!=2)throw RuntimeError("GET_FIELD expects class and field operands.",loc);
        const auto classId=arg(0),fieldId=arg(1);auto ref=pop(loc);auto& entry=heapEntry(ref,HeapKind::Object,loc);auto& object=std::get<Object>(entry.contents);
        if(object.classId!=classId||fieldId>=object.fields.size())throw RuntimeError("Invalid object field access.",loc);
        stack_.push(object.fields[fieldId],loc);return;
    }
    case Opcode::SetField:
    {
        if(instruction.operands.size()!=2)throw RuntimeError("SET_FIELD expects class and field operands.",loc);
        const auto classId=arg(0),fieldId=arg(1);auto value=pop(loc),ref=pop(loc);auto& entry=heapEntry(ref,HeapKind::Object,loc);auto& object=std::get<Object>(entry.contents);
        if(object.classId!=classId||fieldId>=object.fields.size())throw RuntimeError("Invalid object field access.",loc);
        object.fields[fieldId]=value;stack_.push(std::move(value),loc);return;
    }
    case Opcode::NewArray:
    {
        if(instruction.operands.empty()||instruction.operands[0]<0||static_cast<std::uint64_t>(instruction.operands[0])>stack_.size())throw RuntimeError("Invalid array element count.",loc);
        const auto count=static_cast<std::size_t>(instruction.operands[0]);std::vector<RuntimeValue> elements(count);
        for(std::size_t i=count;i>0;--i)elements[i-1]=pop(loc);
        stack_.push(allocate(HeapKind::Array,HeapEntry{HeapKind::Array,std::move(elements)},loc,bytecode_->mmEnabled,"array",count),loc);
        if(memory_.shouldCollect())collectGarbage(loc);return;
    }
    case Opcode::ArrayGet:
    {
        auto indexValue=pop(loc),arrayValue=pop(loc);if(!std::holds_alternative<std::int64_t>(indexValue.storage()))throw RuntimeError("Array index must be int.",loc);
        const auto signedIndex=std::get<std::int64_t>(indexValue.storage());if(!arrayValue.isHeapReference())throw RuntimeError("Expected an array or pointer handle.",loc);
        const auto ref=std::get<HeapReference>(arrayValue.storage());if(ref.kind!=HeapKind::Array&&ref.kind!=HeapKind::Pointer)throw RuntimeError("Expected an array or pointer handle.",loc);
        auto& contents=heapEntry(arrayValue,ref.kind,loc).contents;auto* array=std::get_if<std::vector<RuntimeValue>>(&contents);
        if(!array)throw RuntimeError("Raw byte allocation cannot be indexed as typed values.",loc);
        if(signedIndex<0||static_cast<std::uint64_t>(signedIndex)>=array->size())throw RuntimeError("Invalid array index.",loc);
        stack_.push((*array)[static_cast<std::size_t>(signedIndex)],loc);return;
    }
    case Opcode::ArraySet:
    {
        auto value=pop(loc),indexValue=pop(loc),arrayValue=pop(loc);if(!std::holds_alternative<std::int64_t>(indexValue.storage()))throw RuntimeError("Array index must be int.",loc);
        const auto signedIndex=std::get<std::int64_t>(indexValue.storage());if(!arrayValue.isHeapReference())throw RuntimeError("Expected an array or pointer handle.",loc);
        const auto ref=std::get<HeapReference>(arrayValue.storage());if(ref.kind!=HeapKind::Array&&ref.kind!=HeapKind::Pointer)throw RuntimeError("Expected an array or pointer handle.",loc);
        auto& contents=heapEntry(arrayValue,ref.kind,loc).contents;auto* array=std::get_if<std::vector<RuntimeValue>>(&contents);
        if(!array)throw RuntimeError("Raw byte allocation cannot be indexed as typed values.",loc);
        if(signedIndex<0||static_cast<std::uint64_t>(signedIndex)>=array->size())throw RuntimeError("Invalid array index.",loc);
        (*array)[static_cast<std::size_t>(signedIndex)]=value;stack_.push(std::move(value),loc);return;
    }
    case Opcode::ArrayLength:
    {
        auto arrayValue=pop(loc);if(!arrayValue.isHeapReference())throw RuntimeError("Expected an array or pointer handle.",loc);
        const auto ref=std::get<HeapReference>(arrayValue.storage());if(ref.kind!=HeapKind::Array&&ref.kind!=HeapKind::Pointer)throw RuntimeError("Expected an array or pointer handle.",loc);
        const auto& contents=heapEntry(arrayValue,ref.kind,loc).contents;const auto* array=std::get_if<std::vector<RuntimeValue>>(&contents);
        if(!array)throw RuntimeError("Raw byte allocation has no array length.",loc);
        if(array->size()>static_cast<std::size_t>(INT64_MAX))throw RuntimeError("Array length exceeds int range.",loc);
        stack_.push(RuntimeValue(static_cast<std::int64_t>(array->size())),loc);return;
    }
    case Opcode::Alloc:
    {
        auto sizeValue=pop(loc);if(!std::holds_alternative<std::int64_t>(sizeValue.storage()))throw RuntimeError("ALLOC requires an int byte count on the stack.",loc);
        const auto signedSize=std::get<std::int64_t>(sizeValue.storage());if(signedSize<0||static_cast<std::uint64_t>(signedSize)>MaxAllocationBytes)throw RuntimeError("Invalid or excessive allocation size.",loc);
        HeapEntry entry{HeapKind::Pointer,std::vector<std::uint8_t>(static_cast<std::size_t>(signedSize),0)};stack_.push(allocate(HeapKind::Pointer,std::move(entry),loc,false,"byte",static_cast<std::size_t>(signedSize)),loc);return;
    }
    case Opcode::NewPointer:
    {
        if(instruction.operands.size()!=2)throw RuntimeError("NEW_POINTER expects type and mode operands.",loc);
        const auto typeId=arg(0),mode=arg(1);if(typeId>=bytecode_->stringTable.size()||mode>1)throw RuntimeError("Invalid pointer allocation metadata.",loc);
        std::vector<RuntimeValue> cells;
        if(mode==1){auto object=pop(loc);static_cast<void>(heapEntry(object,HeapKind::Object,loc));cells.push_back(std::move(object));}
        else {auto countValue=pop(loc);if(!std::holds_alternative<std::int64_t>(countValue.storage()))throw RuntimeError("Pointer element count must be int.",loc);
            const auto count=std::get<std::int64_t>(countValue.storage());if(count<=0||static_cast<std::uint64_t>(count)>MaxAllocationBytes/sizeof(RuntimeValue))throw RuntimeError("Invalid or excessive pointer allocation size.",loc);
            cells.resize(static_cast<std::size_t>(count),defaultField(bytecode_->stringTable[typeId]));}
        const auto count=cells.size();stack_.push(allocate(HeapKind::Pointer,HeapEntry{HeapKind::Pointer,std::move(cells)},loc,false,bytecode_->stringTable[typeId],count),loc);return;
    }
    case Opcode::LoadPointer:case Opcode::Dereference:
    {
        auto pointer=pop(loc);auto& cells=std::get<std::vector<RuntimeValue>>(heapEntry(pointer,HeapKind::Pointer,loc).contents);
        if(cells.empty())throw RuntimeError("Invalid pointer allocation has no elements.",loc);stack_.push(cells[0],loc);return;
    }
    case Opcode::StorePointer:
    {
        auto value=pop(loc),pointer=pop(loc);auto& cells=std::get<std::vector<RuntimeValue>>(heapEntry(pointer,HeapKind::Pointer,loc).contents);
        if(cells.empty())throw RuntimeError("Invalid pointer allocation has no elements.",loc);cells[0]=value;stack_.push(std::move(value),loc);return;
    }
    case Opcode::PointerCompare:
    {
        const auto right=pop(loc),left=pop(loc);if((!left.isNull()&&!left.isHeapReference())||(!right.isNull()&&!right.isHeapReference()))throw RuntimeError("Pointer comparison requires pointers.",loc);
        stack_.push(RuntimeValue(equal(left,right,loc)),loc);return;
    }
    case Opcode::Free:
    {
        auto pointer=pop(loc);if(pointer.isNull())throw RuntimeError("Cannot free a null pointer.",loc);
        const auto ref=std::get_if<HeapReference>(&pointer.storage());if(!ref||ref->kind!=HeapKind::Pointer)throw RuntimeError("FREE requires a pointer handle.",loc);
        if(heap_.find(ref->id)==heap_.end())throw RuntimeError("Invalid or already freed pointer (use after free).",loc);
        try{if(memory_.get(ref->id).owner==AllocationOwner::Managed)throw RuntimeError("Cannot manually free managed memory.",loc);}
        catch(const std::out_of_range&){throw RuntimeError("Invalid or already freed pointer (use after free).",loc);}
        {const auto children=heapChildren(ref->id);memory_.deallocate(ref->id);heap_.erase(ref->id);
            for(const auto& child:children)if(child.isHeapReference()){const auto childRef=std::get<HeapReference>(child.storage());if(childRef.kind==HeapKind::Object){try{if(memory_.get(childRef.id).owner==AllocationOwner::Manual){memory_.deallocate(childRef.id);heap_.erase(childRef.id);}}catch(const std::out_of_range&){} }} }
        return;
    }
    case Opcode::ConvertFloat:case Opcode::ConvertDouble:
    {
        auto value=pop(loc);const auto n=number(value,loc);
        if(instruction.opcode==Opcode::ConvertFloat){const float converted=static_cast<float>(n);if(!std::isfinite(converted))throw RuntimeError("Float conversion overflow.",loc);stack_.push(RuntimeValue(converted),loc);}
        else {const double converted=static_cast<double>(n);if(!std::isfinite(converted))throw RuntimeError("Double conversion overflow.",loc);stack_.push(RuntimeValue(converted),loc);}return;
    }
    case Opcode::VectorComponent:
    {
        auto value=pop(loc);const auto* vector=std::get_if<VectorValue>(&value.storage());
        const auto index=arg(0);if(!vector||index>=vector->components.size())throw RuntimeError("Invalid vector component access.",loc);
        stack_.push(RuntimeValue(vector->components[index]),loc);return;
    }
    }
    throw RuntimeError("Invalid opcode.",loc);
}

template<bool Profiled>
void VirtualMachine::executeLoop()
{
    RuntimeProfiler* const activeProfiler=profiler_.get();
    if constexpr(Profiled)if(!activeProfiler)throw RuntimeError("Profiled execution path has no profiler.");
    while(!halted_)
    {
        if(options_.cancellationToken.stop_requested())
            throw RuntimeError("Execution context cancellation requested.",lastLocation_);
        if(activeEventCallbackId_==NoFunction&&!pendingCallbacks_.empty())
        {auto pending=std::move(pendingCallbacks_.front());pendingCallbacks_.pop_front();activeEventCallbackId_=pending.functionId;pushFrame(pending.functionId,std::move(pending.arguments),stack_.size(),lastLocation_);}
        if(frames_.empty())throw RuntimeError("VM stopped without returning from its entry function.");
        auto& frame=frames_.back();
        if(frame.instructionPointer<frame.instructionStart||frame.instructionPointer>=frame.instructionEnd)
            throw RuntimeError("Instruction pointer left function range.",lastLocation_);
        const std::size_t instructionIndex=frame.instructionPointer;
        const auto& instruction=bytecode_->instructions[instructionIndex];
        setCurrentInstructionLocation(instruction);
        if(debugger_)
        {
            lastLocation_=currentInstructionLocation_;
            lastDebugPoint_={instructionIndex,frames_.size(),frame.functionId,currentInstructionLocation_};
            if(debugger_->shouldPause(lastDebugPoint_,[this](const std::string& expression)
            {
                const auto value=evaluateDebugExpression(expression);
                if(!value.isBoolean())throw RuntimeError("Conditional breakpoint expression must evaluate to bool.",lastLocation_);
                return std::get<bool>(value.storage());
            }))
            {
                const auto action=debugger_->pause(debugSnapshot(),lastDebugPoint_);
                if(action==DebugAction::Stop||action==DebugAction::Restart)
                {
                    halted_=true;debuggerStop_=action==DebugAction::Stop;
                    if(action==DebugAction::Stop)
                    {finishActiveProfileFrames();frames_.clear();stack_.discardTo(0,lastLocation_);heap_.clear();}
                    break;
                }
            }
        }
        ++frame.instructionPointer;
        const auto& quick=quickInstructions_[instructionIndex];
        if constexpr(Profiled)
        {
            const auto started=RuntimeProfiler::timestamp();
            try{execute(instruction,currentInstructionLocation_);}
            catch(...)
            {
                activeProfiler->recordInstruction(instruction.opcode,RuntimeProfiler::timestamp()-started);
                throw;
            }
            activeProfiler->recordInstruction(instruction.opcode,RuntimeProfiler::timestamp()-started);
        }
        else if(!debugger_&&quick.kind!=QuickInstruction::Kind::None)
            executeQuickInstruction(quick,instructionIndex);
        else execute(instruction,currentInstructionLocation_);
    }
}

RuntimeValue VirtualMachine::run()
{
    if(hasRun_)throw RuntimeError("A VM instance can only run once.");hasRun_=true;
    const auto& entry=metadata(bytecode_->entryFunctionId,{});
    if(entry.isNative||entry.parameterCount!=0||entry.hasReceiver)throw RuntimeError("Invalid entry function metadata.");
    try
    {
        if(profiler_)profiler_->beginExecution();
        pushFrame(entry.id,{},0,{});
        if(debugger_)debugger_->setState(DebuggerState::Running);
        if(profiler_)executeLoop<true>();
        else executeLoop<false>();
    }
    catch(const RuntimeError& error)
    {
        halted_=true;lastLocation_=error.location();
        finishActiveProfileFrames();
        RuntimeError contextual(error.description()+executionContextSuffix(options_.executionContextId),error.location());
        if(debugger_)
        {
            auto snapshot=debugSnapshot(contextual.description());snapshot.state=DebuggerState::Exception;
            static_cast<void>(debugger_->pause(snapshot,lastDebugPoint_));debugger_->setState(DebuggerState::Exception);
        }
        else {frames_.clear();stack_.discardTo(0,lastLocation_);heap_.clear();}
        throw contextual;
    }
    catch(const std::exception& error)
    {
        lastLocation_=currentInstructionLocation_;
        halted_=true;RuntimeError wrapped(std::string("VM runtime failure: ")+error.what()+
            executionContextSuffix(options_.executionContextId),lastLocation_);
        finishActiveProfileFrames();
        if(debugger_)
        {
            auto snapshot=debugSnapshot(wrapped.description());snapshot.state=DebuggerState::Exception;
            static_cast<void>(debugger_->pause(snapshot,lastDebugPoint_));debugger_->setState(DebuggerState::Exception);
        }
        else {frames_.clear();stack_.discardTo(0,lastLocation_);heap_.clear();}
        throw wrapped;
    }
    finishActiveProfileFrames();
    lastLocation_=currentInstructionLocation_;
    if(bytecode_->mmEnabled&&!debuggerStop_)collectGarbage(lastLocation_);
    if(debugger_&&!debugger_->restartRequested()&&!debuggerStop_)debugger_->setState(DebuggerState::Terminated);
    if(profiler_)profiler_->endExecution();
    return result_;
}
}
