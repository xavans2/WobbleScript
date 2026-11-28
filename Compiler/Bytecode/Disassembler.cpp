#include "Disassembler.hpp"

#include <iomanip>
#include <ostream>
#include <vector>

namespace wobble
{
namespace
{
void writeRange(const Bytecode& code,std::ostream& out,const std::size_t begin,const std::size_t end)
{
    std::vector<std::uint64_t> offsets(code.instructions.size());std::uint64_t offset=0;
    for(std::size_t i=0;i<code.instructions.size();++i)
    {offsets[i]=offset;offset+=14+8*code.instructions[i].operands.size();}
    for(std::size_t i=begin;i<end;++i)
    {
        const auto& in=code.instructions[i];out<<std::setw(6)<<std::setfill('0')<<offsets[i]<<"  "<<opcodeName(in.opcode);
        for(std::size_t j=0;j<in.operands.size();++j)
        {
            const auto v=in.operands[j];out<<(j?", ":" ");
            if((in.opcode==Opcode::PushInt||in.opcode==Opcode::PushFloat||in.opcode==Opcode::PushDouble||in.opcode==Opcode::PushBool||in.opcode==Opcode::PushString||in.opcode==Opcode::PushChar||in.opcode==Opcode::PushNull)&&v>=0&&static_cast<std::size_t>(v)<code.constants.size())
            {
                const auto& c=code.constants[static_cast<std::size_t>(v)];
                switch(c.kind){case ConstantKind::Integer:out<<std::get<std::int64_t>(c.value);break;case ConstantKind::Float:out<<std::get<float>(c.value);break;case ConstantKind::Double:out<<std::get<double>(c.value);break;case ConstantKind::Boolean:out<<(std::get<bool>(c.value)?"true":"false");break;case ConstantKind::String:case ConstantKind::Character:{const auto s=std::get<std::uint32_t>(c.value);out<<'"'<<(s<code.stringTable.size()?code.stringTable[s]:"<bad string>")<<'"';break;}case ConstantKind::Null:out<<"null";break;}
            }
            else if((in.opcode==Opcode::Jump||in.opcode==Opcode::JumpIfFalse||in.opcode==Opcode::JumpIfTrue)&&v>=0&&static_cast<std::size_t>(v)<offsets.size())out<<"@"<<offsets[static_cast<std::size_t>(v)];
            else if(in.opcode==Opcode::Call&&j==0&&v>=0&&static_cast<std::size_t>(v)<code.functions.size()){const auto& f=code.functions[static_cast<std::size_t>(v)];out<<(f.qualifiedName<code.stringTable.size()?code.stringTable[f.qualifiedName]:"<bad function>");}
            else if(in.opcode==Opcode::NewPointer&&j==0&&v>=0&&static_cast<std::size_t>(v)<code.stringTable.size())out<<code.stringTable[v];
            else out<<v;
        }
        if(in.sourceFile<code.stringTable.size())out<<"  ; "<<code.stringTable[in.sourceFile]<<":"<<in.line<<":"<<in.column;
        out<<'\n';
    }
}
} // namespace

void Disassembler::write(const Bytecode& code,std::ostream& out)
{ writeRange(code,out,0,code.instructions.size()); }

void Disassembler::writeFunction(const Bytecode& code,const std::uint32_t functionId,std::ostream& out)
{
    if(functionId>=code.functions.size()){out<<"<invalid function id>\n";return;}
    const auto& fn=code.functions[functionId];
    if(fn.qualifiedName<code.stringTable.size())out<<"Function "<<code.stringTable[fn.qualifiedName]<<" [id "<<functionId<<"]\n";
    if(fn.isNative){out<<"<native function>\n";return;}
    const auto begin=static_cast<std::size_t>(fn.startInstruction);
    const auto end=std::min(code.instructions.size(),begin+fn.instructionCount);
    writeRange(code,out,begin,end);
}
} // namespace wobble
