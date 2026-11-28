#include "BytecodeOptimizer.hpp"

#include "../Bytecode/BytecodeReader.hpp"
#include "../Bytecode/BytecodeWriter.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <limits>
#include <optional>
#include <set>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace wobble
{
namespace
{
struct Rewrite
{
    std::vector<Instruction> instructions;
    std::vector<std::size_t> boundaries;
    bool changed = false;
};

struct RewriteMatch
{
    std::size_t consumed = 1;
    std::vector<Instruction> replacement;
};

using Rule = std::function<std::optional<RewriteMatch>(Bytecode&,const std::vector<Instruction>&,
    std::size_t,std::uint32_t)>;
using FunctionPass = std::function<Rewrite(Bytecode&,const std::vector<Instruction>&,std::uint32_t)>;

std::size_t serializedSize(const Bytecode& bytecode)
{
    std::ostringstream stream(std::ios::out|std::ios::binary);
    BytecodeWriter::write(bytecode,stream);
    return stream.str().size();
}

void validateBytecode(const Bytecode& bytecode)
{
    std::stringstream stream(std::ios::in|std::ios::out|std::ios::binary);
    BytecodeWriter::write(bytecode,stream);
    stream.seekg(0);
    static_cast<void>(BytecodeReader::read(stream));
}

std::optional<std::pair<ConstantKind,ConstantValue>> constantAt(const Bytecode& bytecode,
                                                                  const Instruction& instruction)
{
    if(instruction.operands.size()!=1||instruction.operands[0]<0||
       static_cast<std::uint64_t>(instruction.operands[0])>=bytecode.constants.size())return std::nullopt;
    const auto& value=bytecode.constants[static_cast<std::size_t>(instruction.operands[0])];
    const auto opcode=instruction.opcode;
    if((opcode==Opcode::PushInt&&value.kind==ConstantKind::Integer)||
       (opcode==Opcode::PushBool&&value.kind==ConstantKind::Boolean)||
       (opcode==Opcode::PushFloat&&value.kind==ConstantKind::Float)||
       (opcode==Opcode::PushDouble&&value.kind==ConstantKind::Double)||
       (opcode==Opcode::PushString&&value.kind==ConstantKind::String)||
       (opcode==Opcode::PushChar&&value.kind==ConstantKind::Character)||
       (opcode==Opcode::PushNull&&value.kind==ConstantKind::Null))
        return std::pair{value.kind,value.value};
    return std::nullopt;
}

std::uint32_t internConstant(Bytecode& bytecode,const ConstantKind kind,const ConstantValue& value)
{
    for(std::size_t i=0;i<bytecode.constants.size();++i)
        if(bytecode.constants[i].kind==kind&&bytecode.constants[i].value==value)
            return static_cast<std::uint32_t>(i);
    if(bytecode.constants.size()>=UINT32_MAX)throw BytecodeError("Optimizer constant pool is full.");
    bytecode.constants.push_back({kind,value});
    return static_cast<std::uint32_t>(bytecode.constants.size()-1);
}

Instruction pushConstant(Bytecode& bytecode,const ConstantKind kind,const ConstantValue& value,
                         const Instruction& location)
{
    Instruction result=location;
    result.opcode=kind==ConstantKind::Integer?Opcode::PushInt:
        kind==ConstantKind::Boolean?Opcode::PushBool:Opcode::PushNull;
    result.operands={static_cast<std::int64_t>(internConstant(bytecode,kind,value))};
    return result;
}

bool checkedInteger(const Opcode op,const std::int64_t left,const std::int64_t right,
                    ConstantKind& resultKind,ConstantValue& result)
{
    if(op==Opcode::Equal||op==Opcode::NotEqual||op==Opcode::Less||op==Opcode::LessEqual||
       op==Opcode::Greater||op==Opcode::GreaterEqual)
    {
        resultKind=ConstantKind::Boolean;
        switch(op)
        {
        case Opcode::Equal: result=left==right;break;case Opcode::NotEqual:result=left!=right;break;
        case Opcode::Less:result=left<right;break;case Opcode::LessEqual:result=left<=right;break;
        case Opcode::Greater:result=left>right;break;case Opcode::GreaterEqual:result=left>=right;break;
        default:return false;
        }
        return true;
    }
    resultKind=ConstantKind::Integer;
    switch(op)
    {
    case Opcode::Add:
        if((right>0&&left>INT64_MAX-right)||(right<0&&left<INT64_MIN-right))return false;
        result=left+right;return true;
    case Opcode::Sub:
        if((right<0&&left>INT64_MAX+right)||(right>0&&left<INT64_MIN+right))return false;
        result=left-right;return true;
    case Opcode::Mul:
        if(left!=0&&right!=0&&((left==-1&&right==INT64_MIN)||(right==-1&&left==INT64_MIN)||
           (left>0?(right>0?left>INT64_MAX/right:right<INT64_MIN/left):
                     (right>0?left<INT64_MIN/right:right<INT64_MAX/left))))return false;
        result=left*right;return true;
    case Opcode::Div:
        if(right==0||(left==INT64_MIN&&right==-1))return false;
        result=left/right;return true;
    case Opcode::Mod:
        if(right==0)return false;
        result=(left==INT64_MIN&&right==-1)?std::int64_t{0}:left%right;return true;
    default:return false;
    }
}

bool checkedBoolean(const Opcode op,const bool left,const bool right,
                    ConstantKind& resultKind,ConstantValue& result)
{
    if(op==Opcode::And||op==Opcode::Or||op==Opcode::Equal||op==Opcode::NotEqual)
    {
        resultKind=ConstantKind::Boolean;
        result=op==Opcode::And?(left&&right):op==Opcode::Or?(left||right):
            op==Opcode::Equal?(left==right):(left!=right);
        return true;
    }
    return false;
}

Rewrite applyRules(Bytecode& bytecode,const std::vector<Instruction>& input,
                   const std::uint32_t absoluteStart,const Rule& rule)
{
    std::unordered_set<std::size_t> branchTargets;
    for(const auto& instruction:input)
        if((instruction.opcode==Opcode::Jump||instruction.opcode==Opcode::JumpIfFalse||
            instruction.opcode==Opcode::JumpIfTrue)&&!instruction.operands.empty()&&instruction.operands[0]>=0)
            branchTargets.insert(static_cast<std::size_t>(instruction.operands[0])-absoluteStart);
    Rewrite result;result.boundaries.resize(input.size()+1);
    std::size_t index=0;
    while(index<input.size())
    {
        auto match=rule(bytecode,input,index,absoluteStart);
        if(match&&match->consumed>0&&index+match->consumed<=input.size())
        {
            bool targetInside=false;
            for(std::size_t boundary=index+1;boundary<index+match->consumed;++boundary)
                if(branchTargets.contains(boundary)){targetInside=true;break;}
            if(!targetInside)
            {
                const auto outputStart=result.instructions.size();
                result.boundaries[index]=outputStart;
                result.instructions.insert(result.instructions.end(),match->replacement.begin(),match->replacement.end());
                for(std::size_t boundary=index+1;boundary<=index+match->consumed;++boundary)
                    result.boundaries[boundary]=result.instructions.size();
                result.changed=true;index+=match->consumed;continue;
            }
        }
        result.boundaries[index]=result.instructions.size();
        result.instructions.push_back(input[index]);
        result.boundaries[index+1]=result.instructions.size();
        ++index;
    }
    return result;
}

bool rewriteAll(Bytecode& bytecode,const FunctionPass& pass)
{
    const auto oldInstructions=bytecode.instructions;
    const auto oldFunctions=bytecode.functions;
    std::vector<std::size_t> oldToNew(oldInstructions.size()+1,0);
    std::vector<Instruction> rewritten;rewritten.reserve(oldInstructions.size());
    std::vector<std::size_t> functions;
    for(std::size_t i=0;i<oldFunctions.size();++i)if(!oldFunctions[i].isNative)functions.push_back(i);
    std::sort(functions.begin(),functions.end(),[&](const auto a,const auto b)
    {return oldFunctions[a].startInstruction<oldFunctions[b].startInstruction;});
    std::size_t cursor=0;bool changed=false;
    for(const auto functionIndex:functions)
    {
        const auto& function=oldFunctions[functionIndex];
        const std::size_t start=function.startInstruction;
        const std::size_t end=start+function.instructionCount;
        if(start<cursor||end>oldInstructions.size())throw BytecodeError("Optimizer found overlapping or invalid function ranges.");
        while(cursor<start)
        {oldToNew[cursor]=rewritten.size();rewritten.push_back(oldInstructions[cursor]);++cursor;oldToNew[cursor]=rewritten.size();}
        std::vector<Instruction> body(oldInstructions.begin()+static_cast<std::ptrdiff_t>(start),
                                      oldInstructions.begin()+static_cast<std::ptrdiff_t>(end));
        const auto result=pass(bytecode,body,static_cast<std::uint32_t>(start));
        const std::size_t base=rewritten.size();
        if(result.boundaries.size()!=body.size()+1)throw BytecodeError("Optimizer pass returned an invalid instruction mapping.");
        for(std::size_t boundary=0;boundary<=body.size();++boundary)
            oldToNew[start+boundary]=base+result.boundaries[boundary];
        rewritten.insert(rewritten.end(),result.instructions.begin(),result.instructions.end());
        changed=changed||result.changed;cursor=end;
    }
    while(cursor<oldInstructions.size())
    {oldToNew[cursor]=rewritten.size();rewritten.push_back(oldInstructions[cursor]);++cursor;oldToNew[cursor]=rewritten.size();}
    if(!changed)return false;

    for(auto& instruction:rewritten)
        if(instruction.opcode==Opcode::Jump||instruction.opcode==Opcode::JumpIfFalse||instruction.opcode==Opcode::JumpIfTrue)
        {
            if(instruction.operands.empty()||instruction.operands[0]<0||
               static_cast<std::uint64_t>(instruction.operands[0])>=oldToNew.size())
                throw BytecodeError("Optimizer encountered an invalid jump operand.");
            instruction.operands[0]=static_cast<std::int64_t>(oldToNew[static_cast<std::size_t>(instruction.operands[0])]);
        }
    for(std::size_t i=0;i<bytecode.functions.size();++i)
    {
        if(oldFunctions[i].isNative)continue;
        const auto start=oldFunctions[i].startInstruction;
        const auto end=start+oldFunctions[i].instructionCount;
        bytecode.functions[i].startInstruction=static_cast<std::uint32_t>(oldToNew[start]);
        bytecode.functions[i].instructionCount=static_cast<std::uint32_t>(oldToNew[end]-oldToNew[start]);
    }
    for(auto& variables:bytecode.functionVariables)
        for(auto& variable:variables)
        {
            if(variable.scopeStartInstruction>=oldToNew.size()||variable.scopeEndInstruction>=oldToNew.size())
                throw BytecodeError("Optimizer found an invalid debug scope boundary.");
            variable.scopeStartInstruction=static_cast<std::uint32_t>(oldToNew[variable.scopeStartInstruction]);
            variable.scopeEndInstruction=static_cast<std::uint32_t>(oldToNew[variable.scopeEndInstruction]);
        }
    bytecode.instructions=std::move(rewritten);
    return true;
}

bool passRules(Bytecode& bytecode,const Rule& rule)
{ return rewriteAll(bytecode,[&](Bytecode& code,const auto& body,const auto start){return applyRules(code,body,start,rule);}); }

bool constantFold(Bytecode& bytecode,OptimizationStatistics& stats)
{
    return passRules(bytecode,[&](Bytecode& code,const std::vector<Instruction>& body,const std::size_t i,
                                  const std::uint32_t)->std::optional<RewriteMatch>
    {
        if(i+1<body.size()&&body[i].opcode==Opcode::PushInt&&body[i+1].opcode==Opcode::Negate)
        {
            const auto value=constantAt(code,body[i]);
            if(value&&value->first==ConstantKind::Integer)
            {
                const auto integer=std::get<std::int64_t>(value->second);
                if(integer!=INT64_MIN)
                {++stats.constantsFolded;++stats.combinedInstructions;++stats.removedInstructions;return RewriteMatch{2,{pushConstant(code,ConstantKind::Integer,-integer,body[i+1])}};}
            }
        }
        if(i+1<body.size()&&body[i].opcode==Opcode::PushBool&&body[i+1].opcode==Opcode::Not)
        {
            const auto value=constantAt(code,body[i]);
            if(value&&value->first==ConstantKind::Boolean)
            {++stats.constantsFolded;++stats.combinedInstructions;++stats.removedInstructions;return RewriteMatch{2,{pushConstant(code,ConstantKind::Boolean,!std::get<bool>(value->second),body[i+1])}};}
        }
        if(i+2>=body.size())return std::nullopt;
        const auto left=constantAt(code,body[i]),right=constantAt(code,body[i+1]);
        if(!left||!right)return std::nullopt;
        const auto op=body[i+2].opcode;
        ConstantKind kind=ConstantKind::Null;ConstantValue value;
        const bool folded=left->first==ConstantKind::Integer&&right->first==ConstantKind::Integer&&
            checkedInteger(op,std::get<std::int64_t>(left->second),std::get<std::int64_t>(right->second),kind,value);
        const bool foldedBool=left->first==ConstantKind::Boolean&&right->first==ConstantKind::Boolean&&
            checkedBoolean(op,std::get<bool>(left->second),std::get<bool>(right->second),kind,value);
        if(!folded&&!foldedBool)return std::nullopt;
        ++stats.constantsFolded;++stats.combinedInstructions;stats.removedInstructions+=2;
        return RewriteMatch{3,{pushConstant(code,kind,value,body[i+2])}};
    });
}

bool foldConstantBranches(Bytecode& bytecode,OptimizationStatistics& stats)
{
    return passRules(bytecode,[&](Bytecode& code,const std::vector<Instruction>& body,const std::size_t i,
                                  const std::uint32_t)->std::optional<RewriteMatch>
    {
        if(i+1<body.size()&&body[i].opcode==Opcode::PushBool&&
           (body[i+1].opcode==Opcode::JumpIfFalse||body[i+1].opcode==Opcode::JumpIfTrue))
        {
            const auto value=constantAt(code,body[i]);
            if(!value||value->first!=ConstantKind::Boolean)return std::nullopt;
            const bool test=std::get<bool>(value->second);
            const bool take=body[i+1].opcode==Opcode::JumpIfTrue?test:!test;
            std::vector<Instruction> replacement;
            if(take)
            {auto jump=body[i+1];jump.opcode=Opcode::Jump;replacement.push_back(std::move(jump));}
            ++stats.branchesSimplified;
            if(replacement.empty())stats.removedInstructions+=2;
            else {++stats.combinedInstructions;++stats.removedInstructions;}
            return RewriteMatch{2,std::move(replacement)};
        }
        // Short-circuit expressions compile as value, DUP, conditional jump.
        // The retained original value becomes the expression result if taken.
        if(i+3<body.size()&&body[i].opcode==Opcode::PushBool&&body[i+1].opcode==Opcode::Dup&&
           (body[i+2].opcode==Opcode::JumpIfFalse||body[i+2].opcode==Opcode::JumpIfTrue))
        {
            const auto value=constantAt(code,body[i]);
            if(!value||value->first!=ConstantKind::Boolean||body[i+3].opcode!=Opcode::Pop)return std::nullopt;
            const bool test=std::get<bool>(value->second);
            const bool take=body[i+2].opcode==Opcode::JumpIfTrue?test:!test;
            std::vector<Instruction> replacement;
            if(take)
            {replacement.push_back(body[i]);auto jump=body[i+2];jump.opcode=Opcode::Jump;replacement.push_back(std::move(jump));}
            ++stats.branchesSimplified;
            if(take){++stats.combinedInstructions;++stats.removedInstructions;}
            else stats.removedInstructions+=4;
            return RewriteMatch{take?3U:4U,std::move(replacement)};
        }
        return std::nullopt;
    });
}

bool eliminateUnreachable(Bytecode& bytecode,OptimizationStatistics& stats)
{
    const auto oldSize=bytecode.instructions.size();
    const bool changed=rewriteAll(bytecode,[&](Bytecode&,const std::vector<Instruction>& body,const std::uint32_t start)
    {
        Rewrite result;result.boundaries.resize(body.size()+1);
        if(body.empty())return result;
        std::vector<bool> reachable(body.size(),false);std::vector<std::size_t> pending{0};
        while(!pending.empty())
        {
            const auto i=pending.back();pending.pop_back();if(i>=body.size()||reachable[i])continue;reachable[i]=true;
            const auto& instruction=body[i];
            const auto addTarget=[&]
            {
                if(instruction.operands.empty()||instruction.operands[0]<static_cast<std::int64_t>(start))return;
                const auto target=static_cast<std::size_t>(instruction.operands[0])-start;
                if(target<body.size())pending.push_back(target);
            };
            if(instruction.opcode==Opcode::Return||instruction.opcode==Opcode::Halt)continue;
            if(instruction.opcode==Opcode::Jump){addTarget();continue;}
            if(instruction.opcode==Opcode::JumpIfFalse||instruction.opcode==Opcode::JumpIfTrue)addTarget();
            if(i+1<body.size())pending.push_back(i+1);
        }
        for(std::size_t i=0;i<body.size();++i)
        {
            result.boundaries[i]=result.instructions.size();
            if(reachable[i])result.instructions.push_back(body[i]);
            else result.changed=true;
            result.boundaries[i+1]=result.instructions.size();
        }
        return result;
    });
    if(changed)
    {
        const auto removed=oldSize-bytecode.instructions.size();
        stats.removedInstructions+=removed;stats.deadInstructionsRemoved+=removed;
    }
    return changed;
}

bool simplifyJumps(Bytecode& bytecode,OptimizationStatistics& stats)
{
    return passRules(bytecode,[&](Bytecode&,const std::vector<Instruction>& body,const std::size_t i,
                                  const std::uint32_t start)->std::optional<RewriteMatch>
    {
        if(body[i].opcode!=Opcode::Jump||body[i].operands.size()!=1||body[i].operands[0]<0)return std::nullopt;
        const auto target=static_cast<std::size_t>(body[i].operands[0]);
        if(target==start+i+1)
        {++stats.branchesSimplified;++stats.removedInstructions;return RewriteMatch{1,{}};}
        std::size_t final=target;std::unordered_set<std::size_t> visited;
        while(final>=start&&final<static_cast<std::size_t>(start)+body.size()&&visited.insert(final).second)
        {
            const auto local=final-start;const auto& next=body[local];
            if(next.opcode!=Opcode::Jump||next.operands.size()!=1||next.operands[0]<0)break;
            final=static_cast<std::size_t>(next.operands[0]);
        }
        if(final==target)return std::nullopt;
        auto jump=body[i];jump.operands[0]=static_cast<std::int64_t>(final);
        ++stats.branchesSimplified;return RewriteMatch{1,{std::move(jump)}};
    });
}

bool propagateLocalConstants(Bytecode& bytecode,OptimizationStatistics& stats)
{
    return rewriteAll(bytecode,[&](Bytecode& code,const std::vector<Instruction>& body,const std::uint32_t start)
    {
        Rewrite result;result.boundaries.resize(body.size()+1);
        std::unordered_set<std::size_t> targets;
        for(const auto& instruction:body)
            if((instruction.opcode==Opcode::Jump||instruction.opcode==Opcode::JumpIfFalse||instruction.opcode==Opcode::JumpIfTrue)&&
               !instruction.operands.empty()&&instruction.operands[0]>=static_cast<std::int64_t>(start))
                targets.insert(static_cast<std::size_t>(instruction.operands[0])-start);
        std::unordered_map<std::int64_t,std::int64_t> known;
        std::optional<std::int64_t> immediatelyPushed;
        for(std::size_t i=0;i<body.size();++i)
        {
            result.boundaries[i]=result.instructions.size();
            if(targets.contains(i)){known.clear();immediatelyPushed.reset();}
            auto instruction=body[i];
            if(instruction.opcode==Opcode::LoadLocal&&instruction.operands.size()==1)
            {
                const auto found=known.find(instruction.operands[0]);
                if(found!=known.end())
                {
                    if(found->second>=0&&static_cast<std::uint64_t>(found->second)<code.constants.size())
                    {
                        const auto& value=code.constants[static_cast<std::size_t>(found->second)];
                        if(value.kind==ConstantKind::Integer||value.kind==ConstantKind::Boolean)
                        {instruction=pushConstant(code,value.kind,value.value,instruction);++stats.constantsPropagated;++stats.combinedInstructions;}
                    }
                }
                immediatelyPushed.reset();
            }
            else if(instruction.opcode==Opcode::StoreLocal&&instruction.operands.size()==1)
            {
                const auto slot=instruction.operands[0];
                if(immediatelyPushed)known[slot]=*immediatelyPushed;
                else known.erase(slot);
                immediatelyPushed.reset();
            }
            else if(instruction.opcode==Opcode::PushInt||instruction.opcode==Opcode::PushBool)
            {
                const auto constant=constantAt(code,instruction);
                immediatelyPushed=constant?std::optional<std::int64_t>(instruction.operands[0]):std::nullopt;
            }
            else
            {
                immediatelyPushed.reset();
                if(instruction.opcode==Opcode::Call||instruction.opcode==Opcode::Jump||
                   instruction.opcode==Opcode::JumpIfFalse||instruction.opcode==Opcode::JumpIfTrue||
                   instruction.opcode==Opcode::StoreGlobal||instruction.opcode==Opcode::ArraySet||
                   instruction.opcode==Opcode::SetField||instruction.opcode==Opcode::StorePointer||
                   instruction.opcode==Opcode::Free||instruction.opcode==Opcode::NewPointer||
                   instruction.opcode==Opcode::Alloc||instruction.opcode==Opcode::Return||instruction.opcode==Opcode::Halt)
                    known.clear();
            }
            result.instructions.push_back(std::move(instruction));result.boundaries[i+1]=result.instructions.size();
        }
        result.changed=false;
        for(std::size_t i=0;i<body.size();++i)
            if(result.instructions[i].opcode!=body[i].opcode||result.instructions[i].operands!=body[i].operands)
            {result.changed=true;break;}
        return result;
    });
}

bool peephole(Bytecode& bytecode,OptimizationStatistics& stats)
{
    return passRules(bytecode,[&](Bytecode& code,const std::vector<Instruction>& body,const std::size_t i,
                                  const std::uint32_t)->std::optional<RewriteMatch>
    {
        if(i+1<body.size()&&body[i+1].opcode==Opcode::Pop&&
           (body[i].opcode==Opcode::PushInt||body[i].opcode==Opcode::PushBool||
            body[i].opcode==Opcode::PushFloat||body[i].opcode==Opcode::PushDouble||
            body[i].opcode==Opcode::PushString||body[i].opcode==Opcode::PushChar||body[i].opcode==Opcode::PushNull)&&
           constantAt(code,body[i]))
        {stats.removedInstructions+=2;++stats.combinedInstructions;return RewriteMatch{2,{}};}
        if(i+1<body.size()&&body[i].opcode==Opcode::LoadLocal&&body[i+1].opcode==Opcode::StoreLocal&&
           body[i].operands==body[i+1].operands)
        {stats.removedInstructions+=2;++stats.combinedInstructions;return RewriteMatch{2,{}};}
        return std::nullopt;
    });
}

} // namespace

std::string BytecodeOptimizer::levelName(const OptimizationLevel level)
{ return "O"+std::to_string(static_cast<unsigned>(level)); }

OptimizationLevel BytecodeOptimizer::parseLevel(const std::string& value)
{
    if(value=="O0"||value=="0")return OptimizationLevel::O0;
    if(value=="O1"||value=="1")return OptimizationLevel::O1;
    if(value=="O2"||value=="2")return OptimizationLevel::O2;
    if(value=="O3"||value=="3")return OptimizationLevel::O3;
    throw BytecodeError("Optimization level must be O0, O1, O2, or O3.");
}

std::string BytecodeOptimizer::formatReport(const OptimizationStatistics& s,const bool verbose)
{
    std::ostringstream out;
    const double reduction=s.originalBytecodeBytes==0?0.0:
        100.0*(static_cast<double>(s.originalBytecodeBytes)-static_cast<double>(s.optimizedBytecodeBytes))/static_cast<double>(s.originalBytecodeBytes);
    out<<"Optimization Report ("<<levelName(s.level)<<")\n"
       <<"Instructions: "<<s.originalInstructions<<" -> "<<s.optimizedInstructions
       <<" ("<<s.removedInstructions<<" removed, "<<s.combinedInstructions<<" combined)\n"
       <<"Bytecode: "<<s.originalBytecodeBytes<<" -> "<<s.optimizedBytecodeBytes
       <<" bytes ("<<reduction<<"% change)\n"
       <<"Passes: "<<s.passesExecuted<<"; compile time: "<<s.compilationMilliseconds
       <<" ms; optimizer time: "<<s.optimizationMilliseconds<<" ms\n";
    if(verbose)out<<"  Constant expressions folded: "<<s.constantsFolded<<'\n'
                   <<"  Local constants propagated: "<<s.constantsPropagated<<'\n'
                   <<"  Branches simplified: "<<s.branchesSimplified<<'\n'
                   <<"  Dead instructions removed: "<<s.deadInstructionsRemoved<<'\n';
    return out.str();
}

OptimizationStatistics BytecodeOptimizer::optimize(Bytecode& bytecode,const OptimizationOptions options)
{
    OptimizationStatistics stats;stats.level=options.level;stats.originalInstructions=bytecode.instructions.size();
    stats.optimizedInstructions=stats.originalInstructions;
    const auto start=std::chrono::steady_clock::now();
    stats.originalBytecodeBytes=serializedSize(bytecode);
    if(options.level==OptimizationLevel::O0)
    {stats.optimizedBytecodeBytes=stats.originalBytecodeBytes;return stats;}
    validateBytecode(bytecode);
    const auto level=static_cast<unsigned>(options.level);
    const std::size_t maxIterations=std::max<std::size_t>(1,options.maximumIterations==0?
        (level>=3?12U:8U):options.maximumIterations);
    for(std::size_t iteration=0;iteration<maxIterations;++iteration)
    {
        bool changed=false;
        const auto execute=[&](const auto& pass){++stats.passesExecuted;changed=pass()||changed;};
        execute([&]{return constantFold(bytecode,stats);});
        execute([&]{return foldConstantBranches(bytecode,stats);});
        execute([&]{return eliminateUnreachable(bytecode,stats);});
        execute([&]{return simplifyJumps(bytecode,stats);});
        execute([&]{return propagateLocalConstants(bytecode,stats);});
        if(level>=2)
        {
            execute([&]{return peephole(bytecode,stats);});
            execute([&]{return foldConstantBranches(bytecode,stats);});
            execute([&]{return eliminateUnreachable(bytecode,stats);});
            execute([&]{return simplifyJumps(bytecode,stats);});
        }
        if(!changed)break;
    }
    stats.optimizedInstructions=bytecode.instructions.size();
    stats.optimizedBytecodeBytes=serializedSize(bytecode);
    validateBytecode(bytecode);
    stats.optimizationMilliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    return stats;
}
} // namespace wobble
