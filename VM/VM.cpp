#include "VM.hpp"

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
#include <type_traits>
#include <unordered_set>

namespace wobble
{
namespace
{
constexpr std::size_t MaxAllocationBytes=64U*1024U*1024U;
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
    :bytecode_(std::move(bytecode)),options_(options),stack_(options.maximumStackSize),input_(&input),output_(&output)
{
    if(options_.maximumStackSize==0)throw RuntimeError("Maximum operand stack size must be greater than zero.");
    if(options_.maximumCallDepth==0)throw RuntimeError("Maximum call depth must be greater than zero.");
    if(bytecode_.entryFunctionId==NoFunction||bytecode_.entryFunctionId>=bytecode_.functions.size())
        throw RuntimeError("Bytecode has no valid entry function.");
    std::size_t count=0;
    for(const auto& global:bytecode_.globals)
    {
        if(global.slot>=1'000'000U)throw RuntimeError("Global slot exceeds the VM safety limit.");
        count=std::max(count,static_cast<std::size_t>(global.slot)+1);
    }
    globals_.resize(count);
}

SourceLocation VirtualMachine::location(const Instruction& instruction)const
{
    std::string file;
    if(instruction.sourceFile<bytecode_.stringTable.size())file=bytecode_.stringTable[instruction.sourceFile];
    return {std::move(file),instruction.line,instruction.column};
}
const FunctionMetadata& VirtualMachine::metadata(const std::uint32_t id,const SourceLocation& loc)const
{
    if(id>=bytecode_.functions.size())throw RuntimeError("Invalid function ID.",loc);
    return bytecode_.functions[id];
}
RuntimeValue VirtualMachine::pop(const SourceLocation& loc){return stack_.pop(loc);}
std::uint32_t VirtualMachine::operandIndex(const Instruction& instruction,const std::size_t index)const
{
    const auto loc=location(instruction);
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
RuntimeValue VirtualMachine::allocate(const HeapKind kind,HeapEntry entry,const SourceLocation& loc)
{
    if(nextHeapId_==0||nextHeapId_==UINT64_MAX)throw RuntimeError("Heap handle space exhausted.",loc);
    const auto id=nextHeapId_++;entry.kind=kind;heap_.emplace(id,std::move(entry));return RuntimeValue(HeapReference{id,kind});
}

RuntimeValue VirtualMachine::readConstant(const std::uint32_t id,const SourceLocation& loc)const
{
    if(id>=bytecode_.constants.size())throw RuntimeError("Invalid constant pool reference.",loc);
    const auto& constant=bytecode_.constants[id];
    switch(constant.kind)
    {
    case ConstantKind::Integer:return RuntimeValue(std::get<std::int64_t>(constant.value));
    case ConstantKind::Float:return RuntimeValue(std::get<float>(constant.value));
    case ConstantKind::Double:return RuntimeValue(std::get<double>(constant.value));
    case ConstantKind::Boolean:return RuntimeValue(std::get<bool>(constant.value));
    case ConstantKind::String:case ConstantKind::Character:
    {
        const auto str=std::get<std::uint32_t>(constant.value);
        if(str>=bytecode_.stringTable.size())throw RuntimeError("Invalid string table reference.",loc);
        return RuntimeValue(bytecode_.stringTable[str]);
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
    return false;
}
bool VirtualMachine::isTruthy(const RuntimeValue& value,const SourceLocation& loc)const
{
    if(!value.isBoolean())throw RuntimeError("Conditional jump requires bool, received "+value.typeName()+".",loc);
    return std::get<bool>(value.storage());
}

RuntimeValue VirtualMachine::numericBinary(const Opcode opcode,const RuntimeValue& left,const RuntimeValue& right,const SourceLocation& loc)const
{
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
    const auto a=std::get<std::int64_t>(left.storage()),b=std::get<std::int64_t>(right.storage());
    switch(opcode)
    {
    case Opcode::Add:
        if((b>0&&a>INT64_MAX-b)||(b<0&&a<INT64_MIN-b))throw RuntimeError("Integer overflow.",loc);return RuntimeValue(a+b);
    case Opcode::Sub:
        if((b<0&&a>INT64_MAX+b)||(b>0&&a<INT64_MIN+b))throw RuntimeError("Integer overflow.",loc);return RuntimeValue(a-b);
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

std::string VirtualMachine::stringify(const RuntimeValue& value,const SourceLocation& loc)const
{
    std::unordered_set<std::uint64_t> activeArrays;
    std::function<std::string(const RuntimeValue&)> render=[&](const RuntimeValue& item)->std::string
    {
        if(item.isNull())return "null";
        if(item.isString())return std::get<std::string>(item.storage());
        if(item.isBoolean())return std::get<bool>(item.storage())?"true":"false";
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
        const auto& object=std::get<Object>(entry.contents);const auto& cls=bytecode_.classes.at(object.classId);
        return "<"+bytecode_.stringTable.at(cls.name)+"#"+std::to_string(ref.id)+">";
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
    if(function.startInstruction>bytecode_.instructions.size()||function.instructionCount>bytecode_.instructions.size()-function.startInstruction)
        throw RuntimeError("Function instruction range is invalid.",loc);
    CallFrame frame;frame.functionId=functionId;frame.instructionPointer=function.startInstruction;
    frame.returnInstructionPointer=frames_.empty()?0:frames_.back().instructionPointer;
    frame.operandStackBase=operandBase;frame.locals.resize(function.localCount);
    if(arguments.size()>frame.locals.size())throw RuntimeError("Function parameters exceed local slot metadata.",loc);
    for(std::size_t i=0;i<arguments.size();++i)frame.locals[i]=std::move(arguments[i]);
    frames_.push_back(std::move(frame));
}

void VirtualMachine::invokeNative(const FunctionMetadata& function,std::vector<RuntimeValue> arguments,const SourceLocation& loc)
{
    const std::string name=bytecode_.stringTable.at(function.name);
    if(name=="print")
    {
        for(std::size_t i=0;i<arguments.size();++i){if(i)*output_<<' ';*output_<<stringify(arguments[i],loc);}
        *output_<<'\n';if(!*output_)throw RuntimeError("Failed to write print output.",loc);return;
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

void VirtualMachine::call(const Instruction& instruction)
{
    const auto loc=location(instruction);const auto functionId=operandIndex(instruction,0);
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
    if(target.isNative)invokeNative(target,std::move(args),loc);
    else pushFrame(functionId,std::move(args),base,loc);
}

void VirtualMachine::returnFrom(const Instruction& instruction)
{
    const auto loc=location(instruction);if(frames_.empty())throw RuntimeError("RETURN without an active frame.",loc);
    if(instruction.operands.size()!=1||(instruction.operands[0]!=0&&instruction.operands[0]!=1))
        throw RuntimeError("RETURN expects a 0 or 1 operand.",loc);
    const bool hasValue=instruction.operands[0]==1;
    const auto& function=metadata(frames_.back().functionId,loc);
    const std::string returnType=bytecode_.stringTable.at(function.returnType);
    if(hasValue&&returnType=="void")throw RuntimeError("Void function returned a value.",loc);
    if(!hasValue&&returnType!="void")throw RuntimeError("Non-void function returned without a value.",loc);
    RuntimeValue returned;if(hasValue)returned=pop(loc);
    const std::size_t base=frames_.back().operandStackBase;
    stack_.discardTo(base,loc);frames_.pop_back();
    if(frames_.empty()){result_=std::move(returned);halted_=true;return;}
    if(hasValue)stack_.push(std::move(returned),loc);
}

void VirtualMachine::execute(const Instruction& instruction)
{
    const auto loc=location(instruction);const auto arg=[&](std::size_t i){return operandIndex(instruction,i);};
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
        if(left.isNumber()&&right.isNumber()){const auto a=number(left,loc),b=number(right,loc);switch(instruction.opcode){case Opcode::Less:result=a<b;break;case Opcode::LessEqual:result=a<=b;break;case Opcode::Greater:result=a>b;break;case Opcode::GreaterEqual:result=a>=b;break;default:break;}}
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
        const auto target=arg(0);const auto& fn=metadata(frames_.back().functionId,loc);
        const std::size_t end=static_cast<std::size_t>(fn.startInstruction)+fn.instructionCount;
        if(target<fn.startInstruction||target>=end)throw RuntimeError("Invalid jump target.",loc);
        bool take=true;if(instruction.opcode!=Opcode::Jump){const bool condition=isTruthy(pop(loc),loc);take=instruction.opcode==Opcode::JumpIfTrue?condition:!condition;}
        if(take)frames_.back().instructionPointer=target;return;
    }
    case Opcode::Call:call(instruction);return;
    case Opcode::Return:returnFrom(instruction);return;
    case Opcode::Halt:halted_=true;frames_.clear();return;
    case Opcode::NewObject:
    {
        const auto classId=arg(0);if(classId>=bytecode_.classes.size())throw RuntimeError("Invalid class ID.",loc);
        const auto& cls=bytecode_.classes[classId];Object object;object.classId=classId;object.fields.reserve(cls.fields.size());
        for(const auto& field:cls.fields){if(field.type>=bytecode_.stringTable.size())throw RuntimeError("Invalid field type metadata.",loc);object.fields.push_back(defaultField(bytecode_.stringTable[field.type]));}
        stack_.push(allocate(HeapKind::Object,HeapEntry{HeapKind::Object,std::move(object)},loc),loc);return;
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
        stack_.push(allocate(HeapKind::Array,HeapEntry{HeapKind::Array,std::move(elements)},loc),loc);return;
    }
    case Opcode::ArrayGet:
    {
        auto indexValue=pop(loc),arrayValue=pop(loc);if(!std::holds_alternative<std::int64_t>(indexValue.storage()))throw RuntimeError("Array index must be int.",loc);
        const auto signedIndex=std::get<std::int64_t>(indexValue.storage());auto& array=std::get<std::vector<RuntimeValue>>(heapEntry(arrayValue,HeapKind::Array,loc).contents);
        if(signedIndex<0||static_cast<std::uint64_t>(signedIndex)>=array.size())throw RuntimeError("Invalid array index.",loc);
        stack_.push(array[static_cast<std::size_t>(signedIndex)],loc);return;
    }
    case Opcode::ArraySet:
    {
        auto value=pop(loc),indexValue=pop(loc),arrayValue=pop(loc);if(!std::holds_alternative<std::int64_t>(indexValue.storage()))throw RuntimeError("Array index must be int.",loc);
        const auto signedIndex=std::get<std::int64_t>(indexValue.storage());auto& array=std::get<std::vector<RuntimeValue>>(heapEntry(arrayValue,HeapKind::Array,loc).contents);
        if(signedIndex<0||static_cast<std::uint64_t>(signedIndex)>=array.size())throw RuntimeError("Invalid array index.",loc);
        array[static_cast<std::size_t>(signedIndex)]=value;stack_.push(std::move(value),loc);return;
    }
    case Opcode::ArrayLength:
    {
        auto arrayValue=pop(loc);const auto& array=std::get<std::vector<RuntimeValue>>(heapEntry(arrayValue,HeapKind::Array,loc).contents);
        if(array.size()>static_cast<std::size_t>(INT64_MAX))throw RuntimeError("Array length exceeds int range.",loc);
        stack_.push(RuntimeValue(static_cast<std::int64_t>(array.size())),loc);return;
    }
    case Opcode::Alloc:
    {
        auto sizeValue=pop(loc);if(!std::holds_alternative<std::int64_t>(sizeValue.storage()))throw RuntimeError("ALLOC requires an int byte count on the stack.",loc);
        const auto signedSize=std::get<std::int64_t>(sizeValue.storage());if(signedSize<0||static_cast<std::uint64_t>(signedSize)>MaxAllocationBytes)throw RuntimeError("Invalid or excessive allocation size.",loc);
        HeapEntry entry{HeapKind::Pointer,std::vector<std::uint8_t>(static_cast<std::size_t>(signedSize),0)};stack_.push(allocate(HeapKind::Pointer,std::move(entry),loc),loc);return;
    }
    case Opcode::Free:
    {
        auto pointer=pop(loc);if(pointer.isNull())throw RuntimeError("Cannot free a null pointer.",loc);
        const auto ref=std::get_if<HeapReference>(&pointer.storage());if(!ref||ref->kind!=HeapKind::Pointer)throw RuntimeError("FREE requires a pointer handle.",loc);
        if(heap_.erase(ref->id)==0)throw RuntimeError("Invalid or already freed pointer (use after free).",loc);return;
    }
    case Opcode::ConvertFloat:case Opcode::ConvertDouble:
    {
        auto value=pop(loc);const auto n=number(value,loc);
        if(instruction.opcode==Opcode::ConvertFloat){const float converted=static_cast<float>(n);if(!std::isfinite(converted))throw RuntimeError("Float conversion overflow.",loc);stack_.push(RuntimeValue(converted),loc);}
        else {const double converted=static_cast<double>(n);if(!std::isfinite(converted))throw RuntimeError("Double conversion overflow.",loc);stack_.push(RuntimeValue(converted),loc);}return;
    }
    }
    throw RuntimeError("Invalid opcode.",loc);
}

RuntimeValue VirtualMachine::run()
{
    if(hasRun_)throw RuntimeError("A VM instance can only run once.");hasRun_=true;
    const auto& entry=metadata(bytecode_.entryFunctionId,{});
    if(entry.isNative||entry.parameterCount!=0||entry.hasReceiver)throw RuntimeError("Invalid entry function metadata.");
    try
    {
        pushFrame(entry.id,{},0,{});
        while(!halted_)
        {
            if(frames_.empty())throw RuntimeError("VM stopped without returning from its entry function.");
            auto& frame=frames_.back();const auto& fn=metadata(frame.functionId,{});
            const std::size_t end=static_cast<std::size_t>(fn.startInstruction)+fn.instructionCount;
            if(frame.instructionPointer<fn.startInstruction||frame.instructionPointer>=end)
                throw RuntimeError("Instruction pointer left function range.",lastLocation_);
            const Instruction& instruction=bytecode_.instructions[frame.instructionPointer++];
            lastLocation_=location(instruction);execute(instruction);
        }
    }
    catch(const RuntimeError&){halted_=true;frames_.clear();stack_.discardTo(0,lastLocation_);heap_.clear();throw;}
    catch(const std::exception& error){halted_=true;frames_.clear();stack_.discardTo(0,lastLocation_);heap_.clear();throw RuntimeError(std::string("VM runtime failure: ")+error.what(),lastLocation_);}
    return result_;
}
}
